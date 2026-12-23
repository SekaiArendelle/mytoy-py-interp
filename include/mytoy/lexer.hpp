#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mytoy {

struct Token {
    std::string kind, text;
    std::size_t line, column;
};

namespace lexer_detail {

class Lexer {
    std::string_view source_;
    std::vector<Token> tokens_;
    std::size_t pos_ = 0, line_ = 1, column_ = 1;
    bool beginning_ = true, logical_code_ = false;
    std::vector<std::pair<std::size_t, std::size_t>> indents_{{0, 0}};
    struct Opening { char character; std::size_t line, column; };
    std::vector<Opening> openings_;

    [[noreturn]] void fail(std::string const& message, std::size_t line,
                           std::size_t column) const {
        throw std::runtime_error("lex error at " + std::to_string(line) + ":" +
                                 std::to_string(column) + ": " + message);
    }
    [[noreturn]] void fail(std::string const& message) const {
        fail(message, line_, column_);
    }
    char peek(std::size_t offset = 0) const {
        return offset < source_.size() - pos_ ? source_[pos_ + offset] : '\0';
    }
    bool newline() const { return peek() == '\n' || peek() == '\r'; }
    void advance() {
        if (peek() == '\r') {
            ++pos_;
            if (peek() == '\n') ++pos_;
            ++line_;
            column_ = 1;
        } else if (peek() == '\n') {
            ++pos_;
            ++line_;
            column_ = 1;
        } else {
            ++pos_;
            ++column_;
        }
    }
    void emit(std::string kind, std::size_t start, std::size_t line,
              std::size_t column) {
        tokens_.push_back({std::move(kind), std::string(source_.substr(start, pos_ - start)),
                           line, column});
    }
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    static bool name_start(char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
               static_cast<unsigned char>(c) >= 128;
    }
    static bool name_continue(char c) { return name_start(c) || digit(c); }
    static int digit_value(char c) {
        if (digit(c)) return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }
    void digits(int base, bool prefix_underscore = false) {
        if (prefix_underscore && peek() == '_') advance();
        if (digit_value(peek()) < 0 || digit_value(peek()) >= base)
            fail("expected digit in numeric literal");
        while (true) {
            int value = digit_value(peek());
            if (value >= 0 && value < base) {
                advance();
            } else if (peek() == '_') {
                advance();
                value = digit_value(peek());
                if (value < 0 || value >= base) fail("invalid numeric separator");
            } else {
                return;
            }
        }
    }
    void number() {
        auto const start = pos_, line = line_, column = column_;
        bool floating = false, imaginary = false;
        if (peek() == '0' && (peek(1) == 'x' || peek(1) == 'X' ||
                              peek(1) == 'o' || peek(1) == 'O' ||
                              peek(1) == 'b' || peek(1) == 'B')) {
            char const marker = peek(1);
            advance();
            advance();
            digits(marker == 'x' || marker == 'X' ? 16 :
                   marker == 'o' || marker == 'O' ? 8 : 2, true);
        } else {
            if (peek() != '.') digits(10);
            if (peek() == '.') {
                floating = true;
                advance();
                if (digit(peek())) digits(10);
            }
            if (peek() == 'e' || peek() == 'E') {
                floating = true;
                advance();
                if (peek() == '+' || peek() == '-') advance();
                digits(10);
            }
            if (peek() == 'j' || peek() == 'J') {
                imaginary = true;
                advance();
            }
            if (!floating && !imaginary && source_[start] == '0') {
                for (auto i = start; i < pos_; ++i)
                    if (source_[i] >= '1' && source_[i] <= '9')
                        fail("leading zeros in decimal integer", line, column);
            }
        }
        if (name_continue(peek())) fail("invalid numeric literal");
        emit("number", start, line, column);
    }
    static bool string_prefix(std::string_view text) {
        std::string lower;
        for (char c : text) lower += c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
        return lower == "r" || lower == "u" || lower == "b" || lower == "f" ||
               lower == "t" || lower == "br" || lower == "rb" ||
               lower == "fr" || lower == "rf" || lower == "tr" || lower == "rt";
    }
    void string(std::size_t prefix_length) {
        auto const start = pos_, line = line_, column = column_;
        for (std::size_t i = 0; i < prefix_length; ++i) advance();
        char const quote = peek();
        bool const triple = peek(1) == quote && peek(2) == quote;
        advance();
        if (triple) { advance(); advance(); }
        while (pos_ < source_.size()) {
            if (peek() == '\0') fail("null character in source");
            if (peek() == quote && (!triple || (peek(1) == quote && peek(2) == quote))) {
                advance();
                if (triple) { advance(); advance(); }
                emit("string", start, line, column);
                return;
            }
            if (newline() && !triple) fail("unterminated string literal", line, column);
            if (peek() == '\\') {
                advance();
                if (pos_ == source_.size()) break;
                if (peek() == '\0') fail("null character in source");
            }
            advance();
        }
        fail("unterminated string literal", line, column);
    }
    void indentation() {
        auto const start = pos_, line = line_;
        std::size_t width = 0, alternate = 0;
        while (peek() == ' ' || peek() == '\t' || peek() == '\f') {
            if (peek() == '\t') { width = (width / 8 + 1) * 8; ++alternate; }
            else if (peek() == '\f') { width = 0; alternate = 0; }
            else { ++width; ++alternate; }
            advance();
        }
        beginning_ = false;
        if (newline() || peek() == '#' || pos_ == source_.size() || !openings_.empty()) return;
        if (width == indents_.back().first) {
            if (alternate != indents_.back().second) fail("inconsistent tabs and spaces");
        } else if (width > indents_.back().first) {
            if (alternate <= indents_.back().second) fail("inconsistent tabs and spaces");
            indents_.push_back({width, alternate});
            emit("indent", start, line, 1);
        } else {
            while (width < indents_.back().first) {
                indents_.pop_back();
                tokens_.push_back({"dedent", "", line_, column_});
            }
            if (width != indents_.back().first) fail("unmatched indentation");
            if (alternate != indents_.back().second) fail("inconsistent tabs and spaces");
        }
    }
    void op() {
        static constexpr std::string_view operators[] = {
            "**=", "//=", ">>=", "<<=", "...", "==", "!=", "<=", ">=", "<<", ">>",
            "**", "//", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "@=", "->", ":=",
            "+", "-", "*", "/", "%", "@", "&", "|", "^", "~", "<", ">", "=", ":", ",",
            ";", ".", "(", ")", "[", "]", "{", "}"};
        for (auto candidate : operators) {
            if (!source_.substr(pos_).starts_with(candidate)) continue;
            auto const start = pos_, line = line_, column = column_;
            char const c = peek();
            if (c == '(' || c == '[' || c == '{') openings_.push_back({c, line, column});
            if (c == ')' || c == ']' || c == '}') {
                char const expected = c == ')' ? '(' : c == ']' ? '[' : '{';
                if (openings_.empty() || openings_.back().character != expected)
                    fail("unmatched closing delimiter");
                openings_.pop_back();
            }
            for (std::size_t i = 0; i < candidate.size(); ++i) advance();
            emit("op", start, line, column);
            return;
        }
        fail("unexpected character");
    }
public:
    explicit Lexer(std::string_view source) : source_(source) {}
    std::vector<Token> run() {
        while (pos_ < source_.size()) {
            if (beginning_) indentation();
            if (pos_ == source_.size()) break;
            if (peek() == ' ' || peek() == '\t' || peek() == '\f') { advance(); continue; }
            if (peek() == '#') {
                while (pos_ < source_.size() && !newline()) {
                    if (peek() == '\0') fail("null character in source");
                    advance();
                }
                continue;
            }
            if (newline()) {
                auto const line = line_, column = column_;
                advance();
                beginning_ = true;
                if (openings_.empty() && logical_code_) {
                    tokens_.push_back({"newline", "\n", line, column});
                    logical_code_ = false;
                }
                continue;
            }
            if (peek() == '\\') {
                advance();
                if (!newline()) fail("expected newline after continuation");
                advance();
                if (pos_ == source_.size()) fail("unexpected end after continuation");
                continue;
            }
            logical_code_ = true;
            if (peek() == '\'' || peek() == '"') { string(0); continue; }
            if (digit(peek()) || (peek() == '.' && digit(peek(1)))) { number(); continue; }
            if (name_start(peek())) {
                auto const start = pos_, line = line_, column = column_;
                while (name_continue(peek())) advance();
                if ((peek() == '\'' || peek() == '"') && string_prefix(source_.substr(start, pos_ - start))) {
                    auto const length = pos_ - start;
                    pos_ = start;
                    column_ = column;
                    string(length);
                } else emit("name", start, line, column);
                continue;
            }
            op();
        }
        if (!openings_.empty()) {
            auto const opening = openings_.back();
            fail("unclosed delimiter", opening.line, opening.column);
        }
        if (logical_code_) tokens_.push_back({"newline", "\n", line_, column_});
        while (indents_.size() > 1) {
            indents_.pop_back();
            tokens_.push_back({"dedent", "", line_, column_});
        }
        tokens_.push_back({"eof", "", line_, column_});
        return std::move(tokens_);
    }
};

} // namespace lexer_detail

// Locations are one-based physical character columns; tabs expand only for indentation.
// String text retains prefixes, quotes, and escapes. Formatted strings are opaque tokens.
inline std::vector<Token> lex(std::string_view source) {
    return lexer_detail::Lexer(source).run();
}

} // namespace mytoy
