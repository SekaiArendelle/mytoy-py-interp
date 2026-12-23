#include "mytoy/runtime.hpp"

#include <exception>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
int failures = 0;

void expect_output(std::string_view label, std::string_view source,
                   std::string_view expected) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
        if (output.str() == expected)
            return;
        std::cerr << label << ": output mismatch\nexpected:\n"
                  << expected << "actual:\n" << output.str() << '\n';
    } catch (std::exception const& error) {
        std::cerr << label << ": unexpected exception: " << error.what() << '\n';
    }
    ++failures;
}

void expect_error(std::string_view source, std::string_view diagnostic = {}) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
    } catch (std::runtime_error const& error) {
        auto const message = std::string_view{error.what()};
        if (!message.empty() && message.find(diagnostic) != std::string_view::npos)
            return;
        std::cerr << source << ": unexpected diagnostic: " << message << '\n';
        ++failures;
        return;
    } catch (std::exception const& error) {
        std::cerr << source << ": wrong exception type: " << error.what() << '\n';
        ++failures;
        return;
    }
    std::cerr << source << ": expected std::runtime_error\n";
    ++failures;
}
} // namespace

int main() {
    for (auto const rhs : {"[2, 2, 3, 3]", "(2, 3)", "{2, 3}", "range(2, 4)",
                           "{2: 0, 3: 0}", "{2: 0, 3: 0}.keys()",
                           "{'a': 2, 'b': 3}.values()"}) {
        expect_output("keys algebra accepts iterables in both directions",
                      std::string{"d = {1: 10, 2: 20}\nv = d.keys()\nr = "} + rhs + R"(
print((v | r) == {1, 2, 3}, (r | v) == {1, 2, 3})
print((v & r) == {2}, (r & v) == {2})
print((v - r) == {1}, (r - v) == {3})
print((v ^ r) == {1, 3}, (r ^ v) == {1, 3})
print(d == {1: 10, 2: 20})
)", "True True\nTrue True\nTrue True\nTrue True\nTrue\n");
    }
    for (auto const rhs : {"[(2, 20), (2, 20), (3, 30), (3, 30)]",
                           "((2, 20), (3, 30))", "{(2, 20), (3, 30)}",
                           "{(2, 20): 0, (3, 30): 0}",
                           "{2: 20, 3: 30}.items()",
                           "{(2, 20): 0, (3, 30): 0}.keys()",
                           "{'a': (2, 20), 'b': (3, 30)}.values()"}) {
        expect_output("items algebra accepts iterables in both directions",
                      std::string{"d = {1: 10, 2: 20}\nv = d.items()\nr = "} + rhs + R"(
print((v | r) == {(1, 10), (2, 20), (3, 30)}, (r | v) == {(1, 10), (2, 20), (3, 30)})
print((v & r) == {(2, 20)}, (r & v) == {(2, 20)})
print((v - r) == {(1, 10)}, (r - v) == {(3, 30)})
print((v ^ r) == {(1, 10), (3, 30)}, (r ^ v) == {(1, 10), (3, 30)})
print(d == {1: 10, 2: 20})
)", "True True\nTrue True\nTrue True\nTrue True\nTrue\n");
    }
    expect_output("string operands and fresh self results", R"(v = {'a': 1, 'b': 2}.keys()
print((v | 'bcc') == {'a', 'b', 'c'}, ('bcc' | v) == {'a', 'b', 'c'})
print((v & 'bcc') == {'b'}, ('bcc' & v) == {'b'})
print((v - 'bcc') == {'a'}, ('bcc' - v) == {'c'})
print((v ^ 'bcc') == {'a', 'c'}, ('bcc' ^ v) == {'a', 'c'})
for v in [{'a': 1}.keys(), {'a': 1}.items(), {}.keys(), {}.items()]:
    print((v | v) == set(v), (v & v) == set(v), v - v == set(), v ^ v == set())
    print((v | v) is v, (v & v) is v)
)", "True True\nTrue True\nTrue True\nTrue True\n"
    "True True True True\nFalse False\nTrue True True True\nFalse False\n"
    "True True True True\nFalse False\nTrue True True True\nFalse False\n");

    for (auto const view : {"keys", "items"}) {
        for (auto const op : {"|=", "&=", "-=", "^="}) {
            expect_output("augmented view target rebinds without mutating aliases",
                          std::string{"d = {1: 10, 2: 20}\nv = d."} + view +
                              "()\na = v\nv " + op + R"( []
print(v is a, v == set(a), d == {1: 10, 2: 20})
d[3] = 30
print(len(a), len(v))
)", std::string{op} == "&=" ? "False False True\n3 0\n"
                                            : "False True True\n3 2\n");
        }
    }

    expect_output("unhashable items cancel before symmetric difference hashes", R"(a = {'x': [1], 'y': {'z': 2}}.items()
b = {'y': {'z': 2}, 'x': [1]}.items()
print(a ^ b == set(), b ^ a == set(), a ^ a == set())
print(({'x': [1], 'n': 2}.items() ^ {'x': [1], 'm': 3}.items()) == {('n', 2), ('m', 3)})
print(a & [] == set(), [] & a == set())
print((a & [('missing', [])]) == set())
)", "True True True\nTrue\nTrue True\nTrue\n");

    for (auto const expr : {"a | []", "[] | a", "a - []", "[] ^ a", "a ^ []",
                            "a & [('x', [1])]", "[('x', [1])] & a",
                            "a ^ {'x': [2]}.items()", "a | a"})
        expect_error(std::string{"a = {'x': [1]}.items()\n"} + expr + "\n", "unhashable");

    for (auto const view : {"{1: 10}.keys()", "{1: 10}.items()"}) {
        for (auto const op : {"|", "&", "-", "^"}) {
            for (auto const other : {"1", "None"}) {
                expect_error(std::string{view} + " " + op + " " + other + "\n");
                expect_error(std::string{other} + " " + op + " " + view + "\n");
            }
            if (std::string_view{op} != "&" || std::string_view{view} == "{1: 10}.keys()") {
                expect_error(std::string{view} + " " + op + " [[]]\n", "unhashable");
                expect_error(std::string{"[[]] "} + op + " " + view + "\n", "unhashable");
            }
        }
    }

    expect_output("equal-sized views retain right-hand intersection elements", R"(a = {True: 0}.keys()
b = {1: 0}.keys()
print(list(a & b), list(b & a))
x = {True: 2}.items()
y = {1: 2.0}.items()
print(list(x & y), list(y & x))
)", "[1] [True]\n[(1, 2.0)] [(True, 2)]\n");

    expect_output("lazy ranges and numeric representatives", R"(k = {True: 0, 3.5: 0}.keys()
r = range(9223372036854775807)
print(list(k & r), list(r & k), k - r == {3.5})
print(list(k & [1]), list({1} & {True: 0}.keys()))
s = {3}
a = s
s |= k
print(s == {3, 1, 3.5}, a == {3}, s is a)
)", "[1] [1] True\n[1] [True]\nTrue True False\n");
    for (auto const expr : {"r | k", "k | r", "r ^ k", "k ^ r", "r - k"})
        expect_error(std::string{"r = range(1000001)\nk = {}.keys()\n"} + expr + "\n", "range too large");
    expect_error("{1: 0}.keys() & [1, []]\n", "unhashable");

    if (failures != 0)
        std::cerr << failures << " view algebra check(s) failed\n";
    return failures ? 1 : 0;
}
