#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

enum class VeilMode { Max, Strong, Compact };

struct Result {
    std::string source;
    std::size_t bindings = 0;
    std::size_t strings = 0;
    std::size_t numbers = 0;
    std::size_t branches = 0;
    std::size_t groups = 0;
    std::size_t typeEdits = 0;
    bool nativeTypes = false;
    std::size_t fields = 0;
    std::size_t states = 0;
    std::size_t privateKeys = 0;
    std::size_t removedStrings = 0;
    std::size_t receivers = 0;
    std::size_t templates = 0;
};

void initializeLuau();
Result transform(const std::string& source, std::uint64_t seed, VeilMode mode, bool keepTypes);
