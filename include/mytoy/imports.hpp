#pragma once

#include "lexer.hpp"

#include <cstddef>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mytoy {

// Node must support {kind, Token, vector<Node>} and expose children. If it has
// a depth member, that cache is maintained too. No parser.hpp dependency.
//
// import/lazy_import: children are aliases.
// from_import/lazy_from_import: first child is a module, then aliases.
// A module token's text includes its relative-dot prefix (possibly dots only).
// An alias token holds the imported name (possibly dotted, or "*"); its sole
// optional child is a "name" containing the explicit `as` binding.
// Root tokens retain the opening import/from/lazy source location.
//
// The caller must enforce future-import placement and reject lazy statements
// in class bodies and try/except/finally regions: this interface only receives
// function context. Unicode identifier coverage is that of lexer.hpp.
namespace import_detail {

template<class Node>
class Reader {
    std::vector<Token> const& tokens_;
    std::size_t& pos_;
    bool inside_function_;

    [[nodiscard]] Token const& current() const {
        if (pos_ < tokens_.size()) return tokens_[pos_];
        static Token const end{"eof", "", 0, 0};
        return end;
    }
    [[nodiscard]] bool at(std::string_view text) const {
        return (current().kind == "name" || current().kind == "op") &&
               current().text == text;
    }
    [[noreturn]] void fail(std::string const& message) const {
        throw std::runtime_error("line " + std::to_string(current().line) +
                                 ", column " + std::to_string(current().column) +
                                 ": " + message);
    }
    bool accept(std::string_view text) {
        if (!at(text)) return false;
        ++pos_;
        return true;
    }
    Token expect(std::string_view text) {
        if (!at(text)) fail("expected '" + std::string(text) + "'");
        return tokens_[pos_++];
    }
    [[nodiscard]] static bool reserved(std::string_view text) {
        // match, case, type, lazy and _ are soft keywords, hence legal here.
        for (auto word : {"False", "None", "True", "and", "as", "assert", "async",
                          "await", "break", "class", "continue", "def", "del", "elif",
                          "else", "except", "finally", "for", "from", "global", "if",
                          "import", "in", "is", "lambda", "nonlocal", "not", "or",
                          "pass", "raise", "return", "try", "while", "with", "yield"})
            if (text == word) return true;
        return false;
    }
    [[nodiscard]] Token name() {
        if (current().kind != "name" || reserved(current().text))
            fail("expected import identifier");
        return tokens_[pos_++];
    }
    [[nodiscard]] Token dotted_name() {
        auto token = name();
        while (accept(".")) {
            token.text += ".";
            token.text += name().text;
        }
        return token;
    }
    [[nodiscard]] static Node make(std::string kind, Token token,
                                   std::vector<Node> children = {}) {
        Node node{std::move(kind), std::move(token), std::move(children)};
        if constexpr (requires { node.depth; }) {
            node.depth = 1;
            for (auto const& child : node.children)
                if (node.depth <= child.depth) node.depth = child.depth + 1;
        }
        return node;
    }
    [[nodiscard]] Node alias(bool dotted) {
        auto token = dotted ? dotted_name() : name();
        std::vector<Node> binding;
        std::string bound = dotted ? token.text.substr(0, token.text.find('.')) : token.text;
        if (accept("as")) {
            auto target = name();
            bound = target.text;
            binding.push_back(make("name", std::move(target)));
        }
        if (bound == "__debug__") fail("cannot bind __debug__ in an import");
        return make("alias", std::move(token), std::move(binding));
    }
    [[nodiscard]] static bool future_feature(std::string_view text) {
        for (auto feature : {"nested_scopes", "generators", "division", "absolute_import",
                             "with_statement", "print_function", "unicode_literals",
                             "barry_as_FLUFL", "generator_stop", "annotations"})
            if (text == feature) return true;
        return false;
    }
    void finish() const {
        if (pos_ == tokens_.size() || current().kind == "newline" ||
            current().kind == "eof" || at(";")) return;
        fail("unexpected token after import statement");
    }

public:
    Reader(std::vector<Token> const& tokens, std::size_t& pos, bool inside_function)
        : tokens_(tokens), pos_(pos), inside_function_(inside_function) {}

    [[nodiscard]] Node parse() {
        if (pos_ > tokens_.size()) fail("invalid import token position");
        auto start = current();
        bool const lazy = accept("lazy");
        if (lazy && inside_function_) fail("lazy imports are not allowed in functions");
        if (accept("import")) {
            std::vector<Node> children;
            do {
                children.push_back(alias(true));
            } while (accept(","));
            finish();
            return make(lazy ? "lazy_import" : "import", std::move(start),
                        std::move(children));
        }
        (void)expect("from");
        auto module = current();
        module.kind = "name";
        module.text.clear();
        while (at(".") || at("...")) {
            module.text += current().text;
            ++pos_;
        }
        if (!at("import")) module.text += dotted_name().text;
        else if (module.text.empty()) fail("expected module name or relative dots");
        (void)expect("import");
        bool const future = module.text == "__future__";
        if (future && lazy) fail("future imports cannot be lazy");
        if (future && inside_function_) fail("future imports must be at module scope");
        std::vector<Node> children;
        children.push_back(make("module", std::move(module)));
        if (at("*")) {
            if (lazy) fail("star imports cannot be lazy");
            if (future) fail("future feature * is not defined");
            if (inside_function_) fail("star imports are only allowed at module scope");
            children.push_back(make("alias", expect("*")));
        } else {
            bool const parenthesized = accept("(");
            while (true) {
                auto item = alias(false);
                if (future && !future_feature(item.token.text))
                    fail("future feature '" + item.token.text + "' is not defined");
                children.push_back(std::move(item));
                if (!accept(",")) break;
                if (parenthesized && at(")")) break;
            }
            if (parenthesized) (void)expect(")");
        }
        finish();
        return make(lazy ? "lazy_from_import" : "from_import", std::move(start),
                    std::move(children));
    }
};

} // namespace import_detail

// Consumes exactly one import statement; leaves newline, semicolon or EOF
// unconsumed. Errors throw std::runtime_error; pos may be advanced on failure.
template<class Node>
[[nodiscard]] Node parse_import(std::vector<Token> const& tokens, std::size_t& pos,
                                bool inside_function) {
    return import_detail::Reader<Node>{tokens, pos, inside_function}.parse();
}

} // namespace mytoy
