#pragma once
#include <cstddef>
#include <random>
#include <unordered_map>
#include <unordered_set>

namespace Luau { class AstExpr; class AstExprConstantString; class AstStatBlock; struct AstLocal; }

namespace veil {
struct LocalPlan {
    std::unordered_map<Luau::AstExpr*, std::size_t> slots;
    std::unordered_set<Luau::AstExpr*> unused;
    std::unordered_map<Luau::AstLocal*, Luau::AstExprConstantString*> constants;
    std::size_t keys = 0;
};

LocalPlan analyzeLocals(Luau::AstStatBlock* root, std::mt19937_64& rng);
} // namespace veil
