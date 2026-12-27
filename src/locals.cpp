#include "locals.h"
#include <Luau/Ast.h>
#include <algorithm>
#include <numeric>
#include <string_view>
#include <utility>
#include <vector>

namespace veil {
namespace {
using namespace Luau;

struct Record {
    std::unordered_map<std::string_view, size_t> keys;
    std::vector<std::pair<AstExpr*, size_t>> uses;
    bool escapes = false;

    void add(AstExpr* expr, std::string_view key)
    {
        auto i = keys.try_emplace(key, keys.size()).first;
        uses.emplace_back(expr, i->second);
    }

    void add(AstExprConstantString* key)
    {
        add(key, std::string_view(key->value.data ? key->value.data : "", key->value.size));
    }
};

struct Analysis final : AstVisitor {
    // Keep declaration order stable across builds. AST pointers are for lookup only.
    std::vector<Record> records;
    std::unordered_map<AstLocal*, size_t> candidates;
    std::unordered_map<AstLocal*, AstExprConstantString*> constants;

    Record* record(AstExpr* expr)
    {
        if (auto* ref = expr->as<AstExprLocal>()) {
            auto it = candidates.find(ref->local);
            if (it != candidates.end()) return &records[it->second];
        }
        return nullptr;
    }

    bool visit(AstStatLocal* s) override
    {
        if (s->isExported || s->vars.size != 1 || s->values.size != 1) return true;
        auto* binding = s->vars.data[0];
        auto* value = s->values.data[0];
        if (binding->isExported || binding->annotation) return true;
        if (auto* literal = value->as<AstExprConstantString>())
            constants.emplace(binding, literal);
        if (auto* table = value->as<AstExprTable>()) {
            Record candidate;
            for (const auto& item : table->items) {
                auto* key = item.key ? item.key->as<AstExprConstantString>() : nullptr;
                if (!key) return true;
                candidate.add(key);
            }
            candidates.emplace(binding, records.size());
            records.push_back(std::move(candidate));
        }
        return true;
    }

    // Only consume direct, statically known accesses here. A colon call
    // passes the entire receiver to the callee, so it must visit the local.
    bool visit(AstExprIndexName* e) override
    {
        if (e->op == '.' && !e->privateAccess) {
            if (auto* r = record(e->expr)) {
                r->add(e, e->index.value);
                return false;
            }
        }
        return true;
    }

    bool visit(AstExprIndexExpr* e) override
    {
        if (auto* key = e->index->as<AstExprConstantString>()) {
            if (auto* r = record(e->expr)) {
                r->add(key);
                return false;
            }
        }
        return true;
    }

    bool visit(AstStatFunction* s) override
    {
        // An attributed function can require the original declaration syntax.
        if (s->func->attributes.size || !s->func->argLocation) {
            AstExpr* base = s->name;
            while (auto* part = base->as<AstExprIndexName>()) base = part->expr;
            if (auto* r = record(base)) r->escapes = true;
        }
        return true;
    }

    // A local can disappear only if every use can be resolved here. Leave
    // captures alone since removing an upvalue can affect closure sharing.
    bool constant(AstExpr* expr) const
    {
        auto* ref = expr->as<AstExprLocal>();
        return ref && !ref->upvalue && constants.contains(ref->local);
    }

    bool visit(AstExprUnary* e) override
    {
        return e->op != AstExprUnary::Op::Len || !constant(e->expr);
    }

    bool visit(AstExprBinary* e) override
    {
        if (e->op != AstExprBinary::CompareEq && e->op != AstExprBinary::CompareNe) return true;
        if (constant(e->left) && e->right->is<AstExprConstantString>()) return false;
        if (constant(e->right) && e->left->is<AstExprConstantString>()) return false;
        return true;
    }

    bool visit(AstExprLocal* e) override
    {
        // Includes aliases, assignment to the binding, iteration, dynamic
        // indexing, metatable operations, argument passing and returns.
        if (auto* r = record(e)) r->escapes = true;
        constants.erase(e->local);
        return false;
    }
};
} // namespace

LocalPlan analyzeLocals(Luau::AstStatBlock* root, std::mt19937_64& rng)
{
    Analysis analysis;
    root->visit(&analysis);
    LocalPlan plan;
    for (const auto& r : analysis.records) {
        if (r.escapes || r.keys.empty()) continue;
        std::vector<size_t> slots(r.keys.size());
        std::iota(slots.begin(), slots.end(), size_t{1});
        for (size_t i = slots.size(); i > 1; --i)
            std::swap(slots[i - 1], slots[rng() % i]);
        for (const auto& [expr, index] : r.uses)
            plan.slots.emplace(expr, slots[index]);
        plan.keys += slots.size();
    }
    plan.constants = std::move(analysis.constants);
    for (const auto& entry : plan.constants) plan.unused.insert(entry.second);
    return plan;
}
} // namespace veil
