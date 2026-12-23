#include "mytoy/lexer.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {
void check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
void kinds(std::string_view source, std::string_view expected) {
    std::string actual;
    for (auto const& token : mytoy::lex(source)) {
        if (!actual.empty()) actual += ' ';
        actual += token.kind;
    }
    check(actual == expected, std::string("kinds for [") + std::string(source) + "]: " + actual);
}
void rejects(std::string_view source) {
    try {
        (void)mytoy::lex(source);
    } catch (std::runtime_error const& error) {
        check(std::string_view(error.what()).find("lex error at ") == 0, "diagnostic has location");
        return;
    }
    check(false, std::string("expected rejection: ") + std::string(source));
}
}

int main() {
    kinds("", "eof");
    kinds(" \t# comment\r\n\n", "eof");
    kinds("x = 1", "name op number newline eof");
    kinds("if x:\n    pass\n    # comment\n\n    if y:\n        pass\nz=0\n",
          "name name op newline indent name newline name name op newline indent name newline dedent dedent name op number newline eof");
    kinds("if x:\n\tpass\n\tpass", "name name op newline indent name newline name newline dedent eof");
    kinds("x = (\n    1, # comment\n  2\n)\ny=3\n",
          "name op op number op number op newline name op number newline eof");
    kinds("x = 1 + \\\r\n    2\n", "name op number op number newline eof");
    kinds("if x:\n    y = 1 + \\\n2\n    z = 3\n",
          "name name op newline indent name op number op number newline name op number newline dedent eof");
    kinds("[\n\t1,\n        2\n]\n", "op number op number op newline eof");

    auto const positions = mytoy::lex("# hi\r\nx = 1\r\n  y\r\nz");
    check(positions[0].line == 2 && positions[0].column == 1, "CRLF locations");
    check(positions[2].line == 2 && positions[2].column == 5, "number location");
    check(positions[4].kind == "indent" && positions[4].text == "  " && positions[4].line == 3,
          "indent text and location");
    check(positions[7].kind == "dedent" && positions[7].line == 4, "dedent location");

    std::string_view const numbers[] = {
        "0", "00", "0_0", "123_456", "0xff_FF", "0X_FF", "0b_101", "0o755", "0O_7",
        "1.", ".25", "1.2_5", "1e3", "1.e-2", ".5E+10", "1_2.3_4e5_6", "2j", "01j", "01.0", "00e0"};
    for (auto source : numbers) {
        auto const tokens = mytoy::lex(source);
        check(tokens[0].kind == "number" && tokens[0].text == source, "numeric spelling preserved");
        check(tokens.size() == 3, "single numeric token");
    }
    std::string_view const invalid_numbers[] = {
        "01", "0_1", "1_", "1__0", "0x", "0b2", "0o8", "0x_G", "0x1j", "123abc", "1e", "1e+", "1e_1", "1._2", ".1_"};
    for (auto source : invalid_numbers) rejects(source);

    std::string_view const strings[] = {
        "'hello'", "\"hello\"", "r'\\n'", "BR'bytes'", "u'word'", "fr'value'", "t'template'",
        "'''multi\nline'''", "\"\"\"multi\r\nline\"\"\"", "'escaped\\\'quote'", "'line\\\ncontinued'", "r'escaped\\\'quote'"};
    for (auto source : strings) {
        auto const tokens = mytoy::lex(source);
        check(tokens[0].kind == "string" && tokens[0].text == source, "string spelling preserved");
        check(tokens.size() == 3, "single string token");
    }
    kinds("'a' \"b\"", "string string newline eof");
    kinds("f'opaque {x}'", "string newline eof");
    auto const multiline = mytoy::lex("'''a\nb''' + x\n");
    check(multiline[1].line == 2 && multiline[1].column == 6, "location following multiline string");

    // Interpolation bodies stay opaque, including quotes matching the delimiter.
    for (auto prefix : {"f", "F", "t", "T", "fr", "rf", "Fr", "rF", "tr", "rt", "Tr", "rT"}) {
        std::string_view const bodies[] = {
            R"py("{d["key"]}")py",
            R"py('{d['key']}')py",
            "\"{\n    value +\n    other\n}\"",
            "\"{value # ignored } \\\" {\n}\"",
            R"py("{('quoted }', "quoted {", '''triple " }''')}")py",
            R"py("{f"{d["key"]}"}")py",
            R"py("{t"{value}"}")py",
            R"py("{{literal}} {{{value}}}")py",
            R"py("{value!r:>{width}.{precision}f}")py",
            R"py("{value:{{}}}")py",
            "\"\"\"{value:\n>10}\"\"\"",
            "\"{value:{\nwidth\n}}\"",
            R"py("{value:{width:{precision}}}")py",
            R"py("\{d["key"]}")py",
            R"py("{ {'key': [1, 2]} }")py",
            R"py("""literal
{d["key"]}
""")py"};
        for (auto body : bodies) {
            auto const literal = std::string(prefix) + std::string(body);
            auto const tokens = mytoy::lex(literal + " + tail\n");
            check(tokens.size() == 5, "opaque interpolation token count: " + literal);
            check(tokens[0].kind == "string" && tokens[0].text == literal,
                  "opaque interpolation spelling: " + literal);
            check(tokens[1].kind == "op" && tokens[1].text == "+" &&
                  tokens[2].kind == "name" && tokens[2].text == "tail" &&
                  tokens[3].kind == "newline" && tokens[4].kind == "eof",
                  "tokens following interpolation: " + literal);
        }

        auto const located = mytoy::lex(std::string("x = ") + prefix +
            "\"{\r\n d[\"key\"] # } \\\"\r\n}\" + tail\n");
        check(located[2].kind == "string" && located[2].line == 1 && located[2].column == 5,
              "interpolation starts at prefix");
        check(located[3].text == "+" && located[3].line == 3 && located[3].column == 4 &&
              located[4].text == "tail" && located[4].line == 3 && located[4].column == 6,
              "CRLF and comment locations following interpolation");

        for (auto body : {R"py("{value")py", R"py("{d["key"]")py",
                          R"py("{value:{width}")py", "\"{value # }\n\""})
            rejects(std::string(prefix) + body);

        rejects(std::string(prefix) + R"py("{a:{b:{c:{d}}}}")py");
        rejects(std::string(prefix) + R"py("stray }")py");
        rejects(std::string(prefix) + "\"{value:\n>10}\"");
        rejects(std::string(prefix) + "'{value:d\r\n}'");
        rejects(std::string(prefix) + R"py("{x[0)}")py");

        // Balanced input must hit a nesting guard rather than exhaust the stack.
        std::string deep;
        for (int i = 0; i < 1024; ++i) deep += std::string(prefix) + "\"{";
        deep += 'x';
        for (int i = 0; i < 1024; ++i) deep += "}\"";
        rejects(deep);
    }

    auto const operators = mytoy::lex("**= //= >>= <<= ... == != <= >= << >> ** // += -= *= /= %= &= |= ^= @= -> := + - * / % @ & | ^ ~ < > = : , ; . () [] {}");
    check(operators.size() == 49, "operator count");
    for (std::size_t i = 0; i + 2 < operators.size(); ++i)
        check(operators[i].kind == "op", "operator classification");
    check(operators[0].text == "**=" && operators[4].text == "..." && operators[23].text == ":=",
          "longest operator match");
    kinds("if True and match case None async await", "name name name name name name name name newline eof");

    std::string_view const malformed[] = {
        "if x:\n  y\n z", "if x:\n\ty\n        z", "if x:\n        y\n\tz",
        "([)]", ")", "[1", "'unterminated", "'''unterminated", "'line\nbreak'", "r'ends\\'",
        "x\\", "x\\ \n", "x\\\n", "?", "!", "`"};
    for (auto source : malformed) rejects(source);
    rejects(std::string_view("x\0y", 3));
    rejects(std::string_view("#\0", 2));
    rejects(std::string_view("'\0'", 3));
    // UTF-8 validity is independent of lexical context.
    std::string_view const invalid_utf8[] = {
        "\x80", "\xbf", "\xc0\x80", "\xc1\xbf", "\xc2", "\xc2x",
        "\xe0\x80\xaf", "\xe1\x80", "\xed\xa0\x80", "\xed\xbf\xbf",
        "\xf0\x80\x80\xaf", "\xf0\x90\x80", "\xf4\x90\x80\x80",
        "\xf5\x80\x80\x80", "\xff", "\xfe"};
    for (auto bad : invalid_utf8) {
        rejects(bad);
        rejects(std::string("# ") + std::string(bad));
        rejects(std::string("'") + std::string(bad) + "'");
        rejects(std::string("r'\\") + std::string(bad) + "'");
    }
    std::string const chinese = "\xe4\xb8\xad\xe6\x96\x87";
    auto const unicode = mytoy::lex(chinese + " = 1\n");
    check(unicode[0].kind == "name" && unicode[0].text == chinese,
          "Chinese identifier spelling preserved");
    check(unicode[1].column == 4, "Unicode columns count scalar values, not bytes");
    kinds("caf\xc3\xa9 e\xcc\x81", "name name newline eof");
    rejects("\xcc\x81name"); // Combining mark cannot start a name.
    std::string_view const non_identifiers[] = {
        "\xf0\x9f\x98\x80", // Emoji.
        "\xc2\xa0",         // Non-breaking space.
        "\xe2\x80\x8b",     // Zero-width space.
        "\xe2\x80\xa8",     // Unicode line separator.
        "\xe2\x98\x83",     // Snowman.
        "\xc3\x97",         // Multiplication sign.
        "\xe3\x80\x82"};    // Ideographic full stop.
    for (auto symbol : non_identifiers) {
        rejects(symbol);
        rejects(std::string("x") + std::string(symbol));
        kinds(std::string("'") + std::string(symbol) + "'", "string newline eof");
    }
    for (auto prefix : {"b", "B", "br", "rb", "Br", "rB"}) {
        rejects(std::string(prefix) + "'" + chinese + "'");
        rejects(std::string(prefix) + "'''" + chinese + "'''");
        rejects(std::string(prefix) + "'\\" + chinese + "'");
        kinds(std::string(prefix) + "'\\xff'", "string newline eof");
    }
    kinds("# \xf4\x8f\xbf\xbf\n'\xf0\x90\x80\x80'", "string newline eof");
    kinds("r'" + chinese + "'", "string newline eof");

    std::cout << "lexer tests passed\n";
}
