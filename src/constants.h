#pragma once
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Deferred references let the renderer request values before physical layout is chosen.
class Constants {
public:
    Constants(std::string name, std::mt19937_64& random);
    std::string text(std::string_view value);
    std::string number(double value);
    // When the active state is known, address a record relative to that state.
    void bind(std::string_view tokens, const std::string& state, std::int32_t label);
    std::string finish(const std::string& header, const std::string& body);

private:
    std::string intern(std::string record);
    struct Reference {
        std::uint32_t record;
        std::string state;
        std::int32_t label;
    };
    std::vector<Reference> references;
    std::string name;
    std::mt19937_64& random;
    std::unordered_map<std::string, std::uint32_t> records;
};
