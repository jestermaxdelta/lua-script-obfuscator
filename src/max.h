#pragma once
#include <random>
#include <string>

struct Result;
namespace Luau { class AstStatBlock; }

namespace veil {
struct Source;
std::string maximum(Source& source, Luau::AstStatBlock* root, std::mt19937_64& rng, Result& result, bool retainTypes);
} // namespace veil
