#pragma once

#include <cstddef>
#include <cstdint>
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
    // Decode strictly: only shortest-form UTF-8 encodings of Unicode scalar values.
    std::pair<std::uint32_t, std::size_t> decode() const {
        auto const first = static_cast<unsigned char>(peek());
        if (first < 0x80) return {first, 1};
        std::size_t const length = first >= 0xc2 && first <= 0xdf ? 2 :
                                   first >= 0xe0 && first <= 0xef ? 3 :
                                   first >= 0xf0 && first <= 0xf4 ? 4 : 0;
        if (length == 0 || length > source_.size() - pos_) fail("invalid UTF-8 source");
        std::uint32_t value = first & (0x7f >> length);
        for (std::size_t i = 1; i < length; ++i) {
            auto const next = static_cast<unsigned char>(peek(i));
            if ((next & 0xc0) != 0x80) fail("invalid UTF-8 source");
            value = (value << 6) | (next & 0x3f);
        }
        if ((length == 2 && value < 0x80) || (length == 3 && value < 0x800) ||
            (length == 4 && value < 0x10000) || value > 0x10ffff ||
            (value >= 0xd800 && value <= 0xdfff)) fail("invalid UTF-8 source");
        return {value, length};
    }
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
            pos_ += decode().second;
            ++column_;
        }
    }
    void emit(std::string kind, std::size_t start, std::size_t line,
              std::size_t column) {
        tokens_.push_back({std::move(kind), std::string(source_.substr(start, pos_ - start)),
                           line, column});
    }
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    // Conservative, table-free approximation of XID, not full Unicode XID or
    // NFKC normalization. Support selected Latin/Greek/Cyrillic letters, CJK,
    // kana and Hangul; deliberately reject other scripts until tables exist.
    static bool name_start(std::uint32_t c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
               (c >= 0xc0 && c <= 0xd6) || (c >= 0xd8 && c <= 0xf6) ||
               (c >= 0xf8 && c <= 0x2c1) || (c >= 0x370 && c <= 0x373) ||
               (c >= 0x376 && c <= 0x377) || (c >= 0x37b && c <= 0x37d) ||
               c == 0x37f || c == 0x386 || (c >= 0x388 && c <= 0x38a) ||
               c == 0x38c || (c >= 0x38e && c <= 0x3a1) ||
               (c >= 0x3a3 && c <= 0x3f5) || (c >= 0x3f7 && c <= 0x481) ||
               (c >= 0x48a && c <= 0x52f) || (c >= 0x3041 && c <= 0x3096) ||
               (c >= 0x309d && c <= 0x309f) || (c >= 0x30a1 && c <= 0x30fa) ||
               (c >= 0x30fc && c <= 0x30ff) || (c >= 0x3400 && c <= 0x4dbf) ||
               (c >= 0x4e00 && c <= 0x9fff) || (c >= 0xac00 && c <= 0xd7a3) ||
               (c >= 0x20000 && c <= 0x2a6df);
    }
    static bool name_continue(std::uint32_t c) {
        return name_start(c) || (c >= '0' && c <= '9') ||
               (c >= 0x300 && c <= 0x36f) || c == 0x3099 || c == 0x309a;
    }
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
        if (name_continue(decode().first)) fail("invalid numeric literal");
        emit("number", start, line, column);
    }
    static bool string_prefix(std::string_view text) {
        std::string lower;
        for (char c : text) lower += c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
        return lower == "r" || lower == "u" || lower == "b" || lower == "f" ||
               lower == "t" || lower == "br" || lower == "rb" ||
               lower == "fr" || lower == "rf" || lower == "tr" || lower == "rt";
    }
    bool quote() const { return peek() == '\'' || peek() == '"'; }

    // The surrounding literal owns the token. Only scan enough of a field to
    // distinguish expression syntax from literal text and format specifications.
    void field(std::string_view delimiter, bool raw, std::size_t depth, int level) {
        if (level > 3) fail("formatted string nesting limit exceeded");
        advance(); // opening brace
        std::string closers;
        bool format = false;
        while (pos_ < source_.size()) {
            char const c = peek();
            if (c == '}' && closers.empty()) { advance(); return; }
            if (format) {
                if (delimiter.size() == 1 && newline())
                    fail("newline in single-quoted format specification");
                if (source_.substr(pos_).starts_with(delimiter)) fail("unterminated format specification");
                if (c == '{') field(delimiter, raw, depth, level + 1);
                else if (c == '\\') literal_escape(raw, true, false);
                else advance();
                continue;
            }
            if (c == '#') {
                while (pos_ < source_.size() && !newline()) advance();
                continue;
            }
            if (quote()) {
                scan_string({}, depth + 1);
                continue;
            }
            if (name_start(decode().first)) {
                auto const start = pos_;
                while (name_continue(decode().first)) advance();
                auto const prefix = source_.substr(start, pos_ - start);
                if (quote() && string_prefix(prefix)) scan_string(prefix, depth + 1);
                continue;
            }
            if (c == ':' && closers.empty()) format = true;
            else if (c == '(') closers += ')';
            else if (c == '[') closers += ']';
            else if (c == '{') closers += '}';
            else if (c == ')' || c == ']' || c == '}') {
                if (closers.empty() || c != closers.back()) fail("mismatched field delimiter");
                closers.pop_back();
            }
            if (closers.size() > 200) fail("field bracket nesting limit exceeded");
            advance();
        }
        fail("unterminated replacement field");
    }
    void literal_escape(bool raw, bool formatted, bool bytes) {
        advance();
        if (pos_ == source_.size()) return;
        if (bytes && static_cast<unsigned char>(peek()) >= 0x80)
            fail("non-ASCII character in bytes literal");
        if (formatted) {
            // A backslash does not escape a field brace. A named Unicode
            // escape, however, owns both of its braces in non-raw text.
            if (peek() == '{' || peek() == '}') return;
            if (!raw && peek() == 'N' && peek(1) == '{') {
                while (pos_ < source_.size() && peek() != '}' && !newline()) advance();
                if (peek() != '}') fail("unterminated Unicode name escape");
            }
        }
        advance();
    }
    void scan_string(std::string_view prefix, std::size_t depth) {
        auto const line = line_, column = column_;
        bool const bytes = prefix.find_first_of("bB") != std::string_view::npos;
        bool const formatted = prefix.find_first_of("fFtT") != std::string_view::npos;
        bool const raw = prefix.find_first_of("rR") != std::string_view::npos;
        if (formatted && depth >= 149) fail("formatted string nesting limit exceeded");
        bool const triple = peek(1) == peek() && peek(2) == peek();
        auto const delimiter = source_.substr(pos_, triple ? 3 : 1);
        advance();
        if (triple) { advance(); advance(); }
        while (pos_ < source_.size()) {
            if (source_.substr(pos_).starts_with(delimiter)) {
                advance();
                if (triple) { advance(); advance(); }
                return;
            }
            if (bytes && static_cast<unsigned char>(peek()) >= 0x80)
                fail("non-ASCII character in bytes literal");
            if (newline() && !triple) fail("unterminated string literal", line, column);
            if (formatted && (peek() == '{' || peek() == '}')) {
                if (peek(1) == peek()) { advance(); advance(); }
                else if (peek() == '{') field(delimiter, raw, depth, 1);
                else fail("unmatched closing brace in formatted string");
            } else if (peek() == '\\') literal_escape(raw, formatted, bytes);
            else advance();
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
        // Validate all source, including comments and string bodies, before lexing.
        while (pos_ < source_.size()) {
            if (peek() == '\0') fail("null character in source");
            advance();
        }
        pos_ = 0;
        line_ = column_ = 1;
        while (pos_ < source_.size()) {
            if (beginning_) indentation();
            if (pos_ == source_.size()) break;
            if (peek() == ' ' || peek() == '\t' || peek() == '\f') { advance(); continue; }
            if (peek() == '#') {
                while (pos_ < source_.size() && !newline()) advance();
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
            if (digit(peek()) || (peek() == '.' && digit(peek(1)))) { number(); continue; }
            if (quote() || name_start(decode().first)) {
                auto const start = pos_, line = line_, column = column_;
                while (name_continue(decode().first)) advance();
                auto const prefix = source_.substr(start, pos_ - start);
                if (quote() && (prefix.empty() || string_prefix(prefix))) {
                    scan_string(prefix, 0);
                    emit("string", start, line, column);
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
