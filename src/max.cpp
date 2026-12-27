#include "max.h"
#include "constants.h"
#include "locals.h"
#include "source.h"
#include "transform.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace veil {
namespace {
using namespace Luau;

constexpr size_t none = std::numeric_limits<size_t>::max();

struct Slice {
    size_t first;
    size_t stop;
};

struct Node {
    enum class Kind { Statement, Arm, Test, Return };
    Kind kind;
    Slice tokens;
    size_t next;
    size_t otherwise = none;
};

struct Region {
    Slice tokens;
    std::vector<Node> nodes;
    std::vector<string> locals;
    size_t entry = none;

    size_t add(Node node)
    {
        nodes.push_back(node);
        return nodes.size() - 1;
    }
};

// A jump must still target the original loop. A nested loop consumes its own
// jumps, and a function has an independent control-flow graph.
bool jumpsOutside(AstStat* statement)
{
    if (statement->is<AstStatBreak>() || statement->is<AstStatContinue>())
        return true;
    if (auto* block = statement->as<AstStatBlock>()) {
        for (auto* s : block->body)
            if (jumpsOutside(s)) return true;
    }
    if (auto* branch = statement->as<AstStatIf>())
        return jumpsOutside(branch->thenbody) || (branch->elsebody && jumpsOutside(branch->elsebody));
    return false;
}

bool canMove(AstStat* s)
{
    if (jumpsOutside(s)) return false;
    if (auto* decl = s->as<AstStatLocal>()) {
        if (decl->isConst || decl->isExported || !decl->values.size) return false;
        for (auto* v : decl->vars)
            if (v->annotation) return false;
        return true;
    }
    if (auto* fn = s->as<AstStatLocalFunction>())
        return !fn->isConst && !fn->name->isExported && fn->func->attributes.size == 0;
    if (auto* branch = s->as<AstStatIf>()) {
        size_t depth = 0;
        while (branch) {
            if (branch->conditionLocal || ++depth > 12) return false;
            branch = branch->elsebody ? branch->elsebody->as<AstStatIf>() : nullptr;
        }
        return true;
    }
    return s->is<AstStatAssign>() || s->is<AstStatCompoundAssign>() || s->is<AstStatExpr>()
        || s->is<AstStatFunction>() || s->is<AstStatReturn>() || s->is<AstStatBlock>()
        || s->is<AstStatFor>() || s->is<AstStatForIn>() || s->is<AstStatWhile>() || s->is<AstStatRepeat>();
}

struct Compiler final : AstVisitor {
    Source& src;
    std::mt19937_64& rng;
    Result& stats;
    Constants data;
    LocalPlan locals;
    bool retainTypes;
    std::unordered_map<AstLocal*, string> receivers;
    std::unordered_map<size_t, Region> regions;
    std::vector<Slice> loops;
    std::unordered_set<AstExpr*> keep;
    std::unordered_map<size_t, string> prefix, suffix;
    std::unordered_set<string> literals;
    std::vector<int> depth;
    string out;

    Compiler(Source& source, std::mt19937_64& gen, Result& result, bool typed)
        : src(source), rng(gen), stats(result), data(src.fresh(rng), rng), retainTypes(typed),
          depth(src.tokens.size() + 1) {}

    Slice slice(AstNode* node) const
    {
        return {src.index(node->location.begin), src.lower(node->location.end)};
    }

    // Each arm is a lexical block with a separate lifetime for its locals.
    size_t arm(Region& r, AstStatBlock* block, size_t next)
    {
        if (!block->body.size) return next;
        auto first = slice(block->body.data[0]).first;
        auto stop = slice(block->body.data[block->body.size - 1]).stop;
        return r.add({Node::Kind::Arm, {first, stop}, next});
    }

    size_t decision(Region& r, AstStatIf* s, size_t next)
    {
        size_t yes = arm(r, s->thenbody, next);
        size_t no = next;
        if (s->elsebody) {
            if (auto* nested = s->elsebody->as<AstStatIf>())
                no = decision(r, nested, next);
            else
                no = arm(r, s->elsebody->as<AstStatBlock>(), next);
        }
        ++stats.branches;
        return r.add({Node::Kind::Test, slice(s->condition), yes, no});
    }

    size_t lower(Region& r, AstStat* stat, size_t next)
    {
        auto span = slice(stat);
        if (auto* branch = stat->as<AstStatIf>())
            return decision(r, branch, next);
        if (stat->is<AstStatReturn>())
            return r.add({Node::Kind::Return, span, none});

        // Every declaration already has a unique name from the bytecode-checked
        // stage. Move storage, never the initializer or its evaluation order.
        if (auto* decl = stat->as<AstStatLocal>()) {
            for (auto* v : decl->vars)
                r.locals.emplace_back(v->name.value);
            span.first = src.index(decl->vars.data[0]->location.begin);
        }
        if (auto* fn = stat->as<AstStatLocalFunction>()) {
            r.locals.emplace_back(fn->name->name.value);
            size_t id = src.index(fn->name->location.begin);
            if (id != span.first + 2 || src.tokens[span.first].text != "local")
                throw std::runtime_error("Unexpected local function syntax");
            src.tokens[span.first].text = r.locals.back() + "=";
            src.tokens[id].text.clear();
        }
        return r.add({Node::Kind::Statement, span, next});
    }

    bool visit(AstStatBlock* block) override
    {
        auto& list = block->body;
        for (size_t i = 0; i < list.size;) {
            size_t first = i;
            const size_t limit = 7 + rng() % 7;
            while (i < list.size && i - first < limit && canMove(list.data[i]))
                ++i;
            if (first == i) { ++i; continue; }
            if (i - first == 1 && !list.data[first]->is<AstStatIf>()) continue;
            Region r;
            r.tokens = {slice(list.data[first]).first, slice(list.data[i - 1]).stop};
            for (size_t j = i; j > first; --j)
                r.entry = lower(r, list.data[j - 1], r.entry);
            stats.states += r.nodes.size();
            ++stats.groups;
            const size_t start = r.tokens.first;
            if (!regions.emplace(start, std::move(r)).second)
                throw std::runtime_error("Overlapping flow regions");
        }
        return true;
    }

    bool visit(AstExprFunction* fn) override
    {
        // A callback may execute after the enclosing dispatcher has moved on.
        // Never reference that dispatcher inside a nested function.
        auto& list = fn->body->body;
        if (list.size) {
            ++depth.at(slice(list.data[0]).first);
            --depth.at(slice(list.data[list.size - 1]).stop);
        }
        return true;
    }

    bool visit(AstStatFor* s) override { loops.push_back(slice(s)); return true; }
    bool visit(AstStatForIn* s) override { loops.push_back(slice(s)); return true; }
    bool visit(AstStatWhile* s) override { loops.push_back(slice(s)); return true; }
    bool visit(AstStatRepeat* s) override { loops.push_back(slice(s)); return true; }

    // A loop may reuse strings until it exits. Never capture this temporary
    // table in a nested callback that can outlive the loop.
    void cacheLoops()
    {
        std::unordered_map<int, size_t> covered;
        for (auto [first, stop] : loops) {
            int level = depth.at(first);
            if (first < covered[level]) continue;
            covered[level] = stop;
            auto cache = src.fresh(rng);
            bool needed = false;
            for (size_t i = first; i < stop; ++i)
                if (depth[i] == level)
                    needed |= data.cacheText(src.tokens[i].text, cache);
            if (needed) {
                prefix[first] = " do local " + cache + "=" + data.cacheFactory() + ";";
                suffix[stop - 1] += " end ";
            }
        }
    }

    bool visit(AstStatTypeAlias*) override { return false; }
    bool visit(AstStatTypeFunction*) override { return false; }
    void spread(const AstArray<AstExpr*>& values)
    {
        if (values.size < 128) return;
        // A table constructor batches evaluation instead of reserving a register
        // per expression. Preserve nil holes, including those in a multi-result tail.
        auto* last = values.data[values.size - 1];
        bool tail = last->is<AstExprCall>() || last->is<AstExprVarargs>();
        size_t first = src.index(values.data[0]->location.begin);
        size_t end = src.lower(last->location.end) - 1;
        prefix[first] += " " + data.unpack(tail) + "({";
        if (tail) {
            prefix[src.index(last->location.begin)] += data.pack() + "(";
            suffix[end] = ")}," + std::to_string(values.size - 1) + ")" + suffix[end];
        }
        else
            suffix[end] = "},1," + std::to_string(values.size) + ")" + suffix[end];
    }
    bool visit(AstStatReturn* stat) override
    {
        spread(stat->list);
        return true;
    }
    bool visit(AstExprCall* call) override
    {
        spread(call->args);
        // Keep standard library call sites eligible for the compiler's FASTCALL
        // and import lowering, especially in wide argument and return lists.
        if (auto* method = call->func->as<AstExprIndexName>()) {
            if (auto* owner = method->expr->as<AstExprGlobal>()) {
                std::string_view library = owner->name.value;
                if (library == "math" || library == "table" || library == "string" ||
                    library == "bit32" || library == "buffer" || library == "vector" ||
                    library == "utf8" || library == "coroutine")
                    keep.insert(method);
            }
        }
        if (auto* fn = call->func->as<AstExprGlobal>(); fn && !std::strcmp(fn->name.value, "require"))
            for (auto* arg : call->args) keep.insert(arg);
        return true;
    }

    string literal(const AstArray<char>& bytes)
    {
        std::string_view value(bytes.data ? bytes.data : "", bytes.size);
        literals.emplace(value);
        return data.text(value);
    }

    bool visit(AstExprLocal* ref) override
    {
        if (auto it = receivers.find(ref->local); it != receivers.end())
            src.tokens.at(src.index(ref->location.begin)).text = it->second;
        return false;
    }

    bool fold(AstExpr* expr, const string& value, size_t strings)
    {
        auto [first, stop] = slice(expr);
        src.tokens.at(first).text = "(" + value + ")";
        for (size_t i = first + 1; i < stop; ++i) src.tokens[i].text.clear();
        stats.removedStrings += strings;
        return false;
    }

    AstExprConstantString* constant(AstExpr* expr) const
    {
        if (auto* ref = expr->as<AstExprLocal>()) {
            auto it = locals.constants.find(ref->local);
            if (it != locals.constants.end()) return it->second;
        }
        return expr->as<AstExprConstantString>();
    }

    bool visit(AstExprUnary* expr) override
    {
        if (expr->op == AstExprUnary::Op::Len) {
            if (auto* s = constant(expr->expr))
                return fold(expr, data.number(static_cast<double>(s->value.size)), s == expr->expr ? 1 : 0);
        }
        return true;
    }

    bool visit(AstExprBinary* expr) override
    {
        if (expr->op != AstExprBinary::CompareEq && expr->op != AstExprBinary::CompareNe) return true;
        auto* a = constant(expr->left);
        auto* b = constant(expr->right);
        if (!a || !b) return true;
        bool same = a->value.size == b->value.size && (a->value.size == 0 ||
            std::memcmp(a->value.data, b->value.data, a->value.size) == 0);
        size_t count = (a == expr->left ? 1u : 0u) + (b == expr->right ? 1u : 0u);
        return fold(expr, same == (expr->op == AstExprBinary::CompareEq) ? "true" : "false", count);
    }

    bool visit(AstExprConstantString* s) override
    {
        if (keep.contains(s)) return false;
        auto& token = src.tokens.at(src.index(s->location.begin));
        if (locals.unused.contains(s)) {
            // Retain the declaration and its scope without retaining the string.
            token.text = "(nil)";
            ++stats.removedStrings;
        }
        else if (auto it = locals.slots.find(s); it != locals.slots.end()) {
            auto key = data.number(static_cast<double>(it->second));
            token.text = s->quoteStyle == AstExprConstantString::QuoteStyle::Unquoted
                ? "[" + key + "]" : "(" + key + ")";
            ++stats.fields;
        }
        else if (s->quoteStyle == AstExprConstantString::QuoteStyle::Unquoted) {
            token.text = "[" + data.text({s->value.data, s->value.size}) + "]";
            ++stats.fields;
        }
        else
            token.text = "(" + literal(s->value) + ")";
        return false;
    }

    bool visit(AstExprInterpString* s) override
    {
        size_t pos = src.index(s->location.begin);
        // Match Luau's interpolation format. Parenthesized holes contribute
        // exactly one result each, including a final call or vararg expression.
        string format;
        for (size_t i = 0; i < s->strings.size; ++i) {
            if (i) format += "%*";
            for (char c : s->strings.data[i]) {
                if (c == '%') format += '%';
                format += c;
            }
        }
        literals.insert(format);
        ++stats.templates;
        const bool wide = s->expressions.size >= 48;
        string call = "(" + data.text(format) + ":format(";
        if (wide) call += data.unpack() + "({";
        src.tokens.at(pos).text = call + "(";
        for (size_t i = 0; i < s->expressions.size; ++i) {
            pos = src.lower(s->expressions.data[i]->location.end);
            if (i + 1 < s->expressions.size)
                src.tokens.at(pos).text = "),(";
            else if (wide)
                src.tokens.at(pos).text = ")},1," + std::to_string(s->expressions.size) + ")))";
            else
                src.tokens.at(pos).text = ")))";
        }
        return true;
    }

    bool visit(AstExprConstantNumber* n) override
    {
        if (!keep.contains(n)) {
            src.tokens.at(src.index(n->location.begin)).text = "(" + data.number(n->value) + ")";
            ++stats.numbers;
        }
        return false;
    }

    void field(AstExprIndexName* n)
    {
        src.tokens.at(src.index(n->opPosition)).text = "[";
        auto it = locals.slots.find(n);
        string key = it == locals.slots.end() ? data.text(n->index.value)
                                              : data.number(static_cast<double>(it->second));
        src.tokens.at(src.index(n->indexLocation.begin)).text = key + "]";
        ++stats.fields;
    }

    bool visit(AstExprIndexName* n) override
    {
        // Userdata may implement a namecall without an equivalent indexed method.
        if (n->op == '.' && !keep.contains(n)) field(n);
        return true;
    }

    bool visit(AstStatFunction* s) override
    {
        auto* name = s->name->as<AstExprIndexName>();
        if (!name) return true;
        for (auto* part = name; part; part = part->expr->as<AstExprIndexName>())
            keep.insert(part);
        if (s->func->attributes.size || !s->func->argLocation) return true;
        auto& keyword = src.tokens.at(src.index(s->location.begin)).text;
        if (keyword != "function") return true;
        keyword.clear();
        for (auto* part = name; part; part = part->expr->as<AstExprIndexName>())
            field(part);
        src.tokens.at(src.index(name->indexLocation.begin)).text += "=function";
        if (s->func->self) {
            auto& paren = src.tokens.at(src.index(s->func->argLocation->begin)).text;
            if (paren != "(") throw std::runtime_error("Unexpected parameter list");
            string receiver = "self";
            if (!retainTypes) {
                receiver = src.fresh(rng);
                receivers.emplace(s->func->self, receiver);
                ++stats.receivers;
            }
            paren = "(" + receiver + (s->func->args.size || s->func->vararg ? "," : "");
        }
        return true;
    }

    struct Dispatch {
        string state;
        std::vector<std::int32_t> labels;
        std::vector<size_t> order;
    };

    void render(Slice tokens, size_t parent = none, const Dispatch* active = nullptr, size_t index = 0)
    {
        for (size_t i = tokens.first; i < tokens.stop;) {
            if (auto it = regions.find(i); i != parent && it != regions.end()) {
                const auto& r = it->second;
                if (r.tokens.stop > tokens.stop || r.tokens.stop <= i)
                    throw std::runtime_error("Invalid nested flow region");
                dispatch(r);
                i = r.tokens.stop;
            }
            else {
                if (i > tokens.first && src.tokens[i - 1].end < src.tokens[i].begin)
                    out += ' ';
                if (active && depth[i] == depth[tokens.first])
                    data.bind(src.tokens[i].text, active->state, active->labels[index]);
                if (auto p = prefix.find(i); p != prefix.end()) out += p->second;
                out += src.tokens[i].text;
                if (auto p = suffix.find(i); p != suffix.end()) out += p->second;
                ++i;
            }
        }
    }

    void emitNode(const Region& r, const Dispatch& d, size_t index)
    {
        auto& node = r.nodes[index];
        auto delta = [&](size_t target) {
            size_t destination = target == none ? r.nodes.size() : target;
            auto ref = data.number(d.labels.at(destination) - d.labels.at(index));
            data.bind(ref, d.state, d.labels[index]);
            return ref;
        };
        if (node.kind == Node::Kind::Test) {
            out += d.state + "+=(if (";
            render(node.tokens, none, &d, index);
            out += ") then " + delta(node.next);
            out += " else " + delta(node.otherwise) + ")";
        }
        else if (node.kind == Node::Kind::Return) {
            render(node.tokens, r.tokens.first, &d, index);
        }
        else {
            out += "do ";
            render(node.tokens, r.tokens.first, &d, index);
            out += " end;" + d.state + "+=" + delta(node.next);
        }
    }

    // Only live labels can reach the tree. A leaf therefore needs no equality
    // check. All differences are exact integers, including the edge to exit.
    void emitTree(const Region& r, const Dispatch& d, size_t lo, size_t hi)
    {
        if (hi - lo == 1) {
            emitNode(r, d, d.order[lo]);
            return;
        }
        const size_t mid = lo + (hi - lo) / 2;
        bool flip = (rng() & 1) != 0;
        auto pivot = data.number(d.labels[d.order[mid]]);
        out += "if " + d.state + (flip ? ">=" : "<") + pivot + " then ";
        emitTree(r, d, flip ? mid : lo, flip ? hi : mid);
        out += " else ";
        emitTree(r, d, flip ? lo : mid, flip ? mid : hi);
        out += " end";
    }

    void dispatch(const Region& r)
    {
        Dispatch d;
        d.state = src.fresh(rng);
        std::unordered_set<std::int32_t> unique;
        while (d.labels.size() <= r.nodes.size()) {
            auto label = static_cast<std::int32_t>(1 + rng() % 1000000000);
            if (unique.insert(label).second)
                d.labels.push_back(label);
        }
        d.order.resize(r.nodes.size());
        std::iota(d.order.begin(), d.order.end(), size_t{0});
        std::sort(d.order.begin(), d.order.end(), [&](size_t a, size_t b) { return d.labels[a] < d.labels[b]; });
        if (!r.locals.empty()) {
            out += " local ";
            for (const auto& local : r.locals)
                out += local + ",";
            out.back() = ';';
        }
        out += " do local " + d.state + "=" + data.number(d.labels.at(r.entry)) + " repeat ";
        emitTree(r, d, 0, d.order.size());
        out += " until " + d.state + "==" + data.number(d.labels.back()) + " end ";
    }
};
} // namespace

string maximum(Source& source, AstStatBlock* root, std::mt19937_64& rng, Result& result, bool retainTypes)
{
    Compiler pass(source, rng, result, retainTypes);
    if (!retainTypes) {
        pass.locals = analyzeLocals(root, rng);
        result.privateKeys = pass.locals.keys;
    }
    root->visit(&pass);
    std::partial_sum(pass.depth.begin(), pass.depth.end(), pass.depth.begin());
    pass.cacheLoops();
    pass.render({0, source.tokens.size()});
    result.strings = pass.literals.size();
    pass.out += '\n';
    return pass.data.finish(source.header, pass.out);
}
} // namespace veil
