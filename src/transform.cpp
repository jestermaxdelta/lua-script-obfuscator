#include "transform.h"
#include "source.h"
#include "max.h"
#include "release.h"
#include <Luau/Ast.h>
#include <Luau/BytecodeBuilder.h>
#include <Luau/Compiler.h>
#include <Luau/ExperimentalFlags.h>
#include <Luau/Lexer.h>
#include <Luau/Parser.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace Luau;
using veil::Source;
using veil::Token;
using std::string;
using std::string_view;

void initializeLuau()
{
    // Same defaults as the pinned Luau command-line interpreter.
    for (auto* flag = FValue<bool>::list; flag; flag = flag->next)
        if (std::strncmp(flag->name, "Luau", 4) == 0 && !isAnalysisFlagExperimental(flag->name))
            flag->value = true;
}

namespace {
struct Unit {
    Allocator arena;
    AstNameTable names{arena};
    ParseResult tree;
    explicit Unit(const string& source) : tree(Parser::parse(source.data(), source.size(), names, arena))
    {
        if (!tree.errors.empty()) {
            const auto& e = tree.errors.front();
            auto where = e.getLocation().begin;
            throw std::runtime_error(std::to_string(where.line + 1) + ":" +
                                     std::to_string(where.column + 1) + " " + e.what());
        }
    }
    string bytecode(bool omitTypeFunctions = false)
    {
        // Even debug level 0 stores function definition lines. Normalize them on
        // the comparison AST after the source locations have been used.
        struct Normalize : AstVisitor {
            bool removeTypeFunctions = false;
            bool visit(AstStatBlock* block) override
            {
                // Type functions do not execute. The pinned compiler counts
                // them in its serialized inlining-cost metadata anyway.
                auto& list = block->body;
                if (removeTypeFunctions && list.size) {
                    auto* end = std::remove_if(list.data, list.data + list.size, [](AstStat* s) {
                        return s->is<AstStatTypeFunction>();
                    });
                    list.size = static_cast<size_t>(end - list.data);
                }
                return true;
            }
            bool visit(AstExprFunction* node) override
            {
                node->location.begin.line = 0;
                return true;
            }
        } normalize;
        normalize.removeTypeFunctions = omitTypeFunctions;
        tree.root->visit(&normalize);
        BytecodeBuilder builder;
        CompileOptions options;
        options.debugLevel = 0;
        compileOrThrow(builder, tree, names, options);
        return builder.getBytecode();
    }
};

string escaped(string_view input)
{
    static constexpr char hex[] = "0123456789abcdef";
    string out;
    out.reserve(4 * input.size());
    for (unsigned char c : input) {
        out += "\\x";
        out += hex[c >> 4];
        out += hex[c & 15];
    }
    return out;
}

struct Bindings final : AstVisitor {
    Source& src;
    std::mt19937_64& rng;
    std::unordered_map<AstLocal*, string> names;
    bool erasing = false;
    bool hasNative = false;

    Bindings(Source& source, std::mt19937_64& rng) : src(source), rng(rng) {}
    void declare(AstLocal* var)
    {
        if (!var || var->isExported || names.contains(var))
            return;
        auto& token = src.tokens.at(src.index(var->location.begin));
        if (token.text != var->name.value)
            throw std::runtime_error("Unexpected declaration location");
        token.text = src.fresh(rng);
        names.emplace(var, token.text);
    }
    void reference(AstLocal* var, Position pos)
    {
        if (auto it = names.find(var); it != names.end())
            src.tokens.at(src.index(pos)).text = it->second;
    }
    bool visit(AstStatBlock* n) override
    {
        if (erasing) return true;
        // A literal followed by a separate (call) can become a callable
        // expression after rewriting. Keep the statement boundary explicit.
        for (size_t i = 1; i < n->body.size; ++i) {
            auto& start = src.tokens.at(src.index(n->body.data[i]->location.begin));
            if (start.text == "(" && !n->body.data[i - 1]->hasSemicolon)
                start.text = ";(";
        }
        return true;
    }
    bool visit(AstStatLocal* n) override { for (auto* v : n->vars) declare(v); return true; }
    bool visit(AstStatLocalFunction* n) override { declare(n->name); return true; }
    bool visit(AstStatFor* n) override { declare(n->var); return true; }
    bool visit(AstStatForIn* n) override { for (auto* v : n->vars) declare(v); return true; }
    bool visit(AstStatIf* n) override { declare(n->conditionLocal); return true; }
    bool visit(AstStatWhile* n) override { declare(n->conditionLocal); return true; }
    bool visit(AstExprIfElse* n) override { declare(n->conditionLocal); return true; }
    bool visit(AstStatTryCatch* n) override { declare(n->catchVar); return true; }
    bool visit(AstExprFunction* n) override
    {
        hasNative |= n->hasNativeAttribute();
        // Method syntax supplies an implicit self with no declaration token.
        for (auto* v : n->args) declare(v);
        for (auto* g : n->generics) g->visit(this);
        for (auto* g : n->genericPacks) g->visit(this);
        return true;
    }
    bool visit(AstExprLocal* n) override { reference(n->local, n->location.begin); return false; }
    bool visit(AstType*) override { return true; }
    bool visit(AstTypePack*) override { return true; }
    bool visit(AstTypeReference* n) override
    {
        if (n->prefixLocal && n->prefixLocation)
            reference(n->prefixLocal, n->prefixLocation->begin);
        return true;
    }
    bool visit(AstExprCall* n) override
    {
        for (auto& arg : n->typeArguments) {
            if (arg.type) arg.type->visit(this);
            if (arg.typePack) arg.typePack->visit(this);
        }
        return true;
    }
    bool visit(AstExprConstantString* n) override
    {
        if (n->quoteStyle != AstExprConstantString::QuoteStyle::Unquoted)
            src.tokens.at(src.index(n->location.begin)).text = "\"" + escaped({n->value.data, n->value.size}) + "\"";
        return false;
    }
    bool visit(AstExprInterpString* n) override
    {
        size_t i = src.index(n->location.begin);
        for (size_t j = 0; j < n->strings.size; ++j) {
            const auto& part = n->strings.data[j];
            auto& token = src.tokens.at(i).text;
            token = token.front() + escaped({part.data, part.size}) + token.back();
            if (j < n->expressions.size) {
                auto end = src.offset(n->expressions.data[j]->location.end);
                while (i < src.tokens.size() && src.tokens[i].begin < end) ++i;
            }
        }
        return true;
    }
};

// Preserve token separation without ever separating an existing compound token.
bool needsSpace(char a, char b)
{
    auto word = [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    };
    if ((word(a) && word(b)) || (a == '.' && word(b)) || (word(a) && b == '.'))
        return true;
    if (a == '[' && (b == '[' || b == '=')) return true;
    if (a == '{' && b == '{') return true;
    return string_view("+-*/%=<>:~.^@").find(a) != string_view::npos &&
           string_view("+-*/%=<>:~.^[").find(b) != string_view::npos;
}

struct Branch { size_t thenPos, elsePos, endPos; };
struct Group {
    string state;
    std::vector<size_t> bounds, order, labels;
};
struct Flow {
    std::unordered_map<size_t, Branch> branches;
    std::unordered_map<size_t, Group> groups;
};

void emit(string& out, const Source& src, const Flow& flow, size_t start, size_t stop, bool insideGroup = false)
{
    for (size_t i = start; i < stop; ++i) {
        if (auto it = flow.groups.find(i); it != flow.groups.end() && !(insideGroup && i == start)) {
            const auto& g = it->second;
            if (g.bounds.back() > stop)
                throw std::runtime_error("Invalid statement group");
            out += " do local " + g.state + "=" + std::to_string(g.labels[0]) + " repeat ";
            bool first = true;
            for (auto j : g.order) {
                out += first ? "if " : " elseif ";
                first = false;
                out += g.state + "==" + std::to_string(g.labels[j]) + " then ";
                emit(out, src, flow, g.bounds[j], g.bounds[j + 1], true);
                if (out.back() != ';') out += ';';
                out += g.state + "=" + std::to_string(g.labels[j + 1]);
            }
            out += " end until " + g.state + "==" + std::to_string(g.labels.back()) + " end ";
            i = g.bounds.back() - 1;
            continue;
        }
        const auto& token = src.tokens[i];
        if (i != start && src.tokens[i - 1].end < token.begin && needsSpace(out.back(), token.text.front()))
            out += ' ';
        out += token.text;
        if (auto it = flow.branches.find(i); it != flow.branches.end()) {
            auto [t, e, z] = it->second;
            if (!(i < t && t < e && e < z && z < stop))
                throw std::runtime_error("Invalid branch span");
            out += " not(";
            emit(out, src, flow, i + 1, t);
            out += ")then ";
            emit(out, src, flow, e + 1, z);
            out += " else ";
            emit(out, src, flow, t + 1, e);
            out += " end";
            i = z;
        }
    }
}

struct Strong final : AstVisitor {
    Source& src;
    std::mt19937_64& rng;
    Result& stats;
    Flow flow;
    std::unordered_set<AstExpr*> literalArgs;
    std::unordered_map<string, size_t> ids;
    std::vector<string> values;
    std::vector<std::pair<size_t, size_t>> uses;

    Strong(Source& src, std::mt19937_64& rng, Result& stats) : src(src), rng(rng), stats(stats) {}
    bool visit(AstStatBlock* block) override
    {
        // Only reorder the physical layout of straight-line code. Declarations,
        // jumps and loop boundaries must retain their original lexical scope.
        auto eligible = [](AstStat* s) {
            return s->is<AstStatAssign>() || s->is<AstStatCompoundAssign>() || s->is<AstStatExpr>();
        };
        const auto& body = block->body;
        for (size_t i = 0; i < body.size;) {
            if (!eligible(body.data[i])) { ++i; continue; }
            size_t first = i;
            while (i < body.size && i - first < 6 && eligible(body.data[i])) ++i;
            const size_t count = i - first;
            if (count < 3) continue;

            Group g;
            g.state = src.fresh(rng);
            g.order = permutation(count);
            if (std::is_sorted(g.order.begin(), g.order.end()))
                std::swap(g.order[0], g.order[1]);
            g.labels = permutation(count + 1);
            const size_t base = 100 + rng() % 900000;
            for (auto& label : g.labels) label = base + label * 37;
            for (size_t j = first; j < i; ++j)
                g.bounds.push_back(src.index(body.data[j]->location.begin));
            size_t end = src.offset(body.data[i - 1]->location.end);
            auto after = std::lower_bound(src.tokens.begin(), src.tokens.end(), end,
                [](const Token& t, size_t pos) { return t.begin < pos; });
            g.bounds.push_back(static_cast<size_t>(after - src.tokens.begin()));
            size_t start = g.bounds.front();
            flow.groups.emplace(start, std::move(g));
        }
        return true;
    }
    bool visit(AstStatTypeFunction*) override { return false; }
    bool visit(AstStatTypeAlias*) override { return false; }
    bool visit(AstExprCall* n) override
    {
        if (auto* global = n->func->as<AstExprGlobal>(); global && !std::strcmp(global->name.value, "require"))
            for (auto* arg : n->args)
                literalArgs.insert(arg);
        return true;
    }
    bool visit(AstExprConstantString* n) override
    {
        if (n->quoteStyle == AstExprConstantString::QuoteStyle::Unquoted || literalArgs.contains(n) || !n->value.size)
            return false;
        string value(n->value.data, n->value.size);
        auto [it, added] = ids.emplace(value, values.size());
        if (added)
            values.push_back(std::move(value));
        uses.emplace_back(src.index(n->location.begin), it->second);
        return false;
    }
    string integer(std::uint64_t v)
    {
        // Both operands and the result are integers exactly representable by a double.
        auto shift = 257 + rng() % 65521;
        return "(" + std::to_string(v + shift) + "-" + std::to_string(shift) + ")";
    }
    bool visit(AstExprConstantNumber* n) override
    {
        if (n->value >= 0 && n->value <= 4294967295.0 && n->value == std::floor(n->value)) {
            src.tokens.at(src.index(n->location.begin)).text = integer(static_cast<std::uint64_t>(n->value));
            ++stats.numbers;
        }
        return false;
    }
    bool visit(AstStatIf* n) override
    {
        if (!n->conditionLocal && n->thenLocation && n->elseLocation && n->elsebody && n->elsebody->is<AstStatBlock>()) {
            auto i = src.index(n->location.begin);
            auto t = src.index(n->thenLocation->begin);
            auto e = src.index(n->elseLocation->begin);
            size_t end = src.offset(n->location.end);
            auto after = std::lower_bound(src.tokens.begin(), src.tokens.end(), end,
                [](const Token& token, size_t pos) { return token.begin < pos; });
            auto z = static_cast<size_t>(after - src.tokens.begin()) - 1;
            if (src.tokens[i].text == "if" && src.tokens[t].text == "then" &&
                src.tokens[e].text == "else" && src.tokens.at(z).text == "end")
                flow.branches.emplace(i, Branch{t, e, z});
        }
        return true;
    }

    std::vector<size_t> permutation(size_t count)
    {
        std::vector<size_t> order(count);
        std::iota(order.begin(), order.end(), size_t{0});
        for (size_t i = count; i > 1; --i)
            std::swap(order[i - 1], order[rng() % i]);
        return order;
    }

    string pool()
    {
        if (values.empty()) return {};
        const string parts = src.fresh(rng), poolName = src.fresh(rng);
        std::vector<string_view> pieces;
        std::vector<std::vector<size_t>> recipes(values.size());
        for (size_t id = 0; id < values.size(); ++id) {
            string_view rest = values[id];
            // Bound the concatenation chain even for long embedded data.
            size_t minimum = (rest.size() + 14) / 15;
            while (!rest.empty()) {
                size_t take = std::min(rest.size(), minimum + rng() % 5);
                if (rest.size() == values[id].size() && rest.size() > 1)
                    take = std::min(take, rest.size() - 1);
                recipes[id].push_back(pieces.size());
                pieces.push_back(rest.substr(0, take));
                rest.remove_prefix(take);
            }
        }
        auto order = permutation(pieces.size());
        std::vector<size_t> slot(order.size());
        string out = "local " + poolName + "={} do local " + parts + "={";
        for (size_t i = 0; i < order.size(); ++i) {
            slot[order[i]] = i + 1;
            out += "\"" + escaped(pieces[order[i]]) + "\",";
        }
        out += "};";
        auto keys = permutation(values.size());
        for (size_t id : permutation(values.size())) {
            out += poolName + "[" + std::to_string(keys[id] + 1) + "]=";
            bool first = true;
            for (size_t p : recipes[id]) {
                if (!first) out += "..";
                out += parts + "[" + std::to_string(slot[p]) + "]";
                first = false;
            }
            out += ";";
        }
        out += "end;";
        // Parentheses also convert f"literal" into a single ordinary call.
        for (auto [token, id] : uses)
            src.tokens.at(token).text = "(" + poolName + "[" + integer(keys[id] + 1) + "])";
        stats.strings = values.size();
        return out;
    }
};

string compactSource(const string& input, std::mt19937_64& rng, Result& stats, bool maxMode, bool keepTypes)
{
    Unit unit(input);
    Source src(input, unit.tree, unit.names);
    Bindings bindings(src, rng);
    if (maxMode) src.header = veil::releaseHeader(unit.tree);
    bindings.erasing = maxMode && !keepTypes;
    unit.tree.root->visit(&bindings);
    if (bindings.erasing) {
        stats.nativeTypes = bindings.hasNative || src.header.find("--!native\n") != string::npos;
        stats.typeEdits = veil::stripTypes(src, unit.tree, !stats.nativeTypes);
    }
    stats.bindings = bindings.names.size();
    string code = src.header;
    emit(code, src, {}, 0, src.tokens.size());
    code += "\n";
    auto before = unit.bytecode(stats.typeEdits != 0);
    try {
        if (Unit(code).bytecode() != before)
            throw std::runtime_error("Bytecode changed during compaction. No output published");
    }
    catch (const std::exception& e) {
        if (stats.typeEdits)
            throw std::runtime_error(string(e.what()) + " Retry with --keep-types.");
        throw;
    }
    return code;
}
} // namespace

Result transform(const string& source, std::uint64_t seed, VeilMode mode, bool keepTypes)
{
    std::mt19937_64 rng(seed);
    Result result;
    result.source = compactSource(source, rng, result, mode == VeilMode::Max, keepTypes);
    if (mode == VeilMode::Max) {
        Unit unit(result.source);
        Source src(result.source, unit.tree, unit.names);
        result.source = veil::maximum(src, unit.tree.root, rng, result, keepTypes || result.nativeTypes);
    }
    else if (mode == VeilMode::Strong) {
        Unit unit(result.source);
        Source src(result.source, unit.tree, unit.names);
        Strong pass(src, rng, result);
        unit.tree.root->visit(&pass);
        result.branches = pass.flow.branches.size();
        result.groups = pass.flow.groups.size();
        string code = src.header + pass.pool();
        emit(code, src, pass.flow, 0, src.tokens.size());
        result.source = std::move(code);
        result.source += "\n";
    }
    auto compiled = Luau::compile(result.source);
    if (compiled.empty() || compiled[0] == 0)
        throw std::runtime_error("Generated script did not compile. Try --compact. " +
                                 (compiled.empty() ? string{} : compiled.substr(1)));
    return result;
}
