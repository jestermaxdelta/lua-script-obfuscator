#include "release.h"
#include "source.h"
#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

namespace veil {
using namespace Luau;

string releaseHeader(const ParseResult& tree)
{
    string result;
    for (const auto& comment : tree.hotcomments) {
        if (!comment.header) continue;
        const auto& value = comment.content;
        if (value == "native" || value == "strict" || value == "nonstrict" || value == "nocheck")
            result += "--!" + value + "\n";
        // Match Luau 0.751's optimization selection without copying trailing notes.
        if (value.starts_with("optimize ")) {
            auto level = std::clamp(std::atoi(value.c_str() + 9), 0, 2);
            result += "--!optimize " + std::to_string(level) + "\n";
        }
    }
    return result;
}

namespace {
struct Erase final : AstVisitor {
    Source& source;
    size_t edits = 0;
    bool typeExport = false;
    bool removeTypes;
    Erase(Source& s, bool remove) : source(s), removeTypes(remove) {}

    void erase(size_t begin, size_t end)
    {
        if (!removeTypes) return;
        if (begin >= end || end > source.tokens.size())
            throw std::runtime_error("Unexpected type boundary");
        for (size_t i = begin; i < end; ++i)
            source.tokens[i].text.clear();
        ++edits;
    }

    bool declaration(AstStat* s)
    {
        auto begin = source.index(s->location.begin);
        auto end = source.lower(s->location.end);
        erase(begin, end);
        return false;
    }
    bool visit(AstStatTypeAlias* s) override
    {
        typeExport |= s->exported;
        return declaration(s);
    }
    bool visit(AstStatTypeFunction* s) override { return declaration(s); }

    // Don't descend into a type expression. In particular, typeof expressions
    // there describe types only, even if they contain calls.
    bool annotation(AstNode* node)
    {
        if (!removeTypes) return false;
        auto begin = source.index(node->location.begin);
        if (begin == 0 || source.tokens[begin - 1].text != ":")
            throw std::runtime_error("Unexpected annotation syntax");
        erase(begin - 1, source.lower(node->location.end));
        return false;
    }
    bool visit(AstType* type) override { return annotation(type); }
    bool visit(AstTypePack* pack) override { return annotation(pack); }

    bool visit(AstExprTypeAssertion* cast) override
    {
        if (!removeTypes) return true;
        // A cast truncates a call or varargs to one result.
        auto first = source.index(cast->expr->location.begin);
        auto op = source.lower(cast->expr->location.end);
        erase(op, source.lower(cast->location.end));
        source.tokens.at(first).text.insert(0, "(");
        source.tokens.at(op).text = ")";
        cast->expr->visit(this);
        return false;
    }
    bool visit(AstExprFunction* fn) override
    {
        if (removeTypes && (fn->generics.size || fn->genericPacks.size)) {
            auto first = fn->generics.size ? fn->generics.data[0]->location.begin
                                           : fn->genericPacks.data[0]->location.begin;
            auto i = source.index(first);
            if (i == 0 || source.tokens[i - 1].text != "<" || !fn->argLocation)
                throw std::runtime_error("Unexpected generic function syntax");
            erase(i - 1, source.index(fn->argLocation->begin));
        }
        return true;
    }
    bool visit(AstExprInstantiate* expr) override
    {
        erase(source.lower(expr->expr->location.end), source.lower(expr->location.end));
        expr->expr->visit(this);
        return false;
    }
    bool visit(AstExprCall* call) override
    {
        if (removeTypes && call->typeArguments.size) {
            // A method can also take a single quoted string or table without parentheses.
            auto end = call->args.size ? source.index(call->args.data[0]->location.begin)
                                       : source.lower(call->argLocation.begin);
            if (end && source.tokens[end - 1].text == "(") --end;
            erase(source.lower(call->func->location.end), end);
        }
        return true;
    }
    bool visit(AstStatBlock* block) override
    {
        // A removed type declaration can also remove a statement terminator.
        bool preceding = false;
        for (auto* stat : block->body) {
            if (removeTypes && (stat->is<AstStatTypeAlias>() || stat->is<AstStatTypeFunction>())) continue;
            if (preceding)
                separators.push_back(source.index(stat->location.begin));
            preceding = !stat->hasSemicolon;
        }
        return true;
    }
    std::vector<size_t> separators;
};
} // namespace

size_t stripTypes(Source& source, const ParseResult& tree, bool removeTypes)
{
    Erase pass(source, removeTypes);
    tree.root->visit(&pass);
    for (auto i : pass.separators) {
        auto& text = source.tokens.at(i).text;
        if (text.starts_with('(')) text.insert(0, ";");
    }
    if (pass.edits) {
        std::erase_if(source.tokens, [](const auto& t) { return t.text.empty(); });
        // In Luau 0.751 a type-only module with no return yields a frozen table.
        // Keep the export marker without publishing the original type schema.
        const auto& body = tree.root->body;
        if (pass.typeExport && body.size && !body.data[body.size - 1]->is<AstStatReturn>())
            source.header += "export type _=any;";
    }
    return pass.edits;
}
} // namespace veil
