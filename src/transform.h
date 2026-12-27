#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

struct Result {
    std::string source;
    std::size_t bindings = 0;
    std::size_t strings = 0;
    std::size_t numbers = 0;
    std::size_t branches = 0;
    std::size_t groups = 0;
};

void initializeLuau();
Result transform(const std::string& source, std::uint64_t seed, bool compact);
