#pragma once
#include <cstddef>
#include <string>

namespace Luau { struct ParseResult; }
namespace veil {
struct Source;
std::string releaseHeader(const Luau::ParseResult& tree);
std::size_t stripTypes(Source& source, const Luau::ParseResult& tree, bool removeTypes);
} // namespace veil
