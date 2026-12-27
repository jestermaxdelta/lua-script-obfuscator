#pragma once
#include <Luau/Lexer.h>
#include <Luau/ParseResult.h>
#include <algorithm>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace veil {
using std::string;
using Luau::AstNameTable;
using Luau::Lexer;
using Luau::Lexeme;
using Luau::ParseResult;
using Luau::Position;

struct Token {
    size_t begin, end;
    string text;
};

struct Source {
    std::vector<size_t> lines{0};
    std::vector<Token> tokens;
    std::unordered_set<string> used;
    string header;

    size_t offset(Position pos) const { return lines.at(pos.line) + pos.column; }
    size_t lower(Position pos) const
    {
        size_t key = offset(pos);
        auto i = std::lower_bound(tokens.begin(), tokens.end(), key,
            [](const Token& t, size_t k) { return t.begin < k; });
        return static_cast<size_t>(i - tokens.begin());
    }
    size_t index(Position pos) const
    {
        auto i = tokens.begin() + lower(pos);
        if (i == tokens.end() || i->begin != offset(pos))
            throw std::runtime_error("Unexpected token boundary");
        return static_cast<size_t>(i - tokens.begin());
    }
    Source(const string& source, const ParseResult& tree, AstNameTable& names)
    {
        for (size_t i = 0; i < source.size(); ++i)
            if (source[i] == '\n')
                lines.push_back(i + 1);
        for (const auto& comment : tree.hotcomments)
            if (comment.header)
                header += "--!" + comment.content + "\n";
        Lexer lexer(source.data(), source.size(), names);
        lexer.setSkipComments(true);
        for (;;) {
            auto token = lexer.next();
            if (token.type == Lexeme::Eof)
                break;
            auto a = offset(token.location.begin), b = offset(token.location.end);
            tokens.push_back({a, b, source.substr(a, b - a)});
            if (token.type == Lexeme::Name)
                used.insert(tokens.back().text);
        }
    }
    string fresh(std::mt19937_64& rng)
    {
        static constexpr std::string_view alphabet = "lI1O0o";
        string name;
        do {
            name = "_";
            for (int i = 0; i < 9; ++i)
                name += alphabet[rng() % alphabet.size()];
        } while (!used.insert(name).second);
        return name;
    }
};

} // namespace veil
