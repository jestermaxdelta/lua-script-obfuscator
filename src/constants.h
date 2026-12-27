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
    std::string unpack(bool tail = false);
    std::string pack() const { return name + ".p"; }
    std::string cacheFactory() const { return name + ".c()"; }
    bool cacheText(std::string_view token, const std::string& cache);
    // When the active state is known, address a record relative to that state.
    void bind(std::string_view tokens, const std::string& state, std::int32_t label);
    std::string finish(const std::string& header, const std::string& body);

private:
    std::string intern(std::string record);
    struct Reference {
        std::uint32_t record;
        std::string state;
        std::int32_t label;
        bool isText = false;
    };
    std::vector<Reference> references;
    std::unordered_map<std::uint32_t, std::string> loopCaches;
    bool wide = false;
    bool wideTail = false;
    std::string name;
    std::mt19937_64& random;
    std::unordered_map<std::string, std::uint32_t> records;
};
