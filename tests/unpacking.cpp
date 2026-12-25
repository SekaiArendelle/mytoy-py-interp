#include "mytoy/runtime.hpp"
#include "../src/interpreter.hpp"

#include <exception>
#include <iostream>
#include <sstream>
#include <stdexcept>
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

void expect_error(std::string_view label, std::string_view source,
                  std::string_view diagnostic = {}) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
    } catch (std::runtime_error const& error) {
        auto message = std::string_view{error.what()};
        if (!message.empty() && message.find(diagnostic) != std::string_view::npos)
            return;
        std::cerr << label << ": unexpected diagnostic: " << message << '\n';
        ++failures;
        return;
    } catch (std::exception const& error) {
        std::cerr << label << ": wrong exception type: " << error.what() << '\n';
        ++failures;
        return;
    }
    std::cerr << label << ": expected std::runtime_error\n";
    ++failures;
}

void check_partial_assignment(std::string_view assignment, std::string_view expected) {
    std::ostringstream output;
    mytoy::runtime_detail::Interpreter interpreter(output);
    interpreter.execute(mytoy::parse("a = b = c = whole = 0\n"));
    auto tree = mytoy::parse(assignment);
    try {
        interpreter.execute(tree);
    } catch (std::runtime_error const&) {
        interpreter.execute(mytoy::parse("print(a, b, c, whole)\n"));
        if (output.str() == expected) return;
    }
    std::cerr << "unexpected bindings after failure: " << assignment;
    ++failures;
}
} // namespace

int main() {
    check_partial_assignment("a, (b, c) = [1, [2]]\n", "1 0 0 0\n");
    check_partial_assignment("whole = a, b = [1]\n", "0 0 0 [1]\n");
    check_partial_assignment("a, b = [1]\n", "0 0 0 0\n");
    expect_output("swap and target spellings", R"(a = 1
b = 2
a, b = b, a
print(a, b)
(a, b) = [3, 4]
print(a, b)
[a, b] = (5, 6)
print(a, b)
a, = [7]
[b] = (8,)
((c)) = 9
print(a, b, c)
a, a = 10, 11
print(a)
)", "2 1\n3 4\n5 6\n7 8 9\n11\n");

    expect_output("nested mixed targets", R"(a, [b, (c, d)] = (1, [2, (3, 4)])
print(a, b, c, d)
[a, (b, [c])] = [5, (6, [7])]
print(a, b, c)
)", "1 2 3 4\n5 6 7\n");

    expect_output("star positions and list results", R"(*head, last = (1, 2, 3)
first, *middle, last = range(5)
start, *tail = 'ab'
print(head, first, middle, last, start, tail)
first, *middle, last = [6, 7]
*empty, only = [8]
only, *also_empty = [9]
*all_items, = (10, 11)
print(first, middle, last, empty, also_empty, all_items)
all_items += [12]
print(all_items)
)", "[1, 2] 0 [1, 2, 3] 4 a ['b']\n"
    "6 [] 7 [] [] [10, 11]\n[10, 11, 12]\n");

    expect_output("nested stars at independent levels", R"(a, (b, *c), *d = [1, (2, 3, 4), 5, 6]
print(a, b, c, d)
[(a, *b), *c, (d, *e)] = [(7, 8), 9, 10, (11, 12, 13)]
print(a, b, c, d, e)
*[a, b], = range(2)
print(a, b)
*(a, b), = [3, 4]
print(a, b)
)", "1 2 [3, 4] [5, 6]\n7 [8] [9, 10] 11 [12, 13]\n0 1\n3 4\n");

    expect_output("empty targets and empty star captures", R"(() = []
[] = ()
(), [], [*items] = [[], (), ()]
print(items)
*items, = ''
print(items)
[] = range(0)
print('empty')
)", "[]\n[]\nempty\n");

    expect_output("Unicode string iteration",
        "a, b, c = '\xc3\xa9\xf0\x9f\x98\x80z'\n"
        "print(a, b, c)\n"
        "first, *middle, last = 'a\xc3\xa9\xf0\x9f\x98\x80z'\n"
        "print(first, middle, last)\n",
        "\xc3\xa9 \xf0\x9f\x98\x80 z\na ['\xc3\xa9', '\xf0\x9f\x98\x80'] z\n");

    expect_output("shallow aliases and fresh star capture", R"(child = [1]
source = [child, 2]
first, *rest = source
print(first is child, rest is source)
first += [3]
rest += [4]
print(source, rest)
*copy, = source
print(copy is source, copy[0] is child)
copy += [5]
print(source, copy)
)", "True False\n[[1, 3], 2] [2, 4]\nFalse True\n"
    "[[1, 3], 2] [[1, 3], 2, 5]\n");

    expect_output("chained targets evaluate RHS once", R"(def make():
    print('once')
    return [[1], 2, 3]
whole = a, *rest = other = make()
print(whole, a, rest, other)
print(whole is other, a is whole[0], rest is whole)
a += [4]
print(whole, other, rest)
x, y = [p, q] = (5, 6)
print(x, y, p, q)
)", "once\n[[1], 2, 3] [1] [2, 3] [[1], 2, 3]\n"
    "True True False\n[[1, 4], 2, 3] [[1, 4], 2, 3] [2, 3]\n5 6 5 6\n");

    expect_output("target order in chains", R"(a = 0
a, b = a = (1, 2)
print(a, b)
a = a, b = (3, 4)
print(a, b)
)", "(1, 2) 2\n3 4\n");

    expect_output("function locals and captured names", R"(a = 100
rest = 200
def outer():
    a, [b, *rest] = (1, [2, 3, 4])
    def read():
        return a, b, rest
    return read
print(outer()())
print(a, rest)
)", "(1, 2, [3, 4])\n100 200\n");

    expect_error("unbound nested target local",
                 "x = 9\ndef f():\n    print(x)\n    a, [x] = 1, [2]\nf()\n", "unbound");
    expect_error("unreachable starred target local",
                 "x = 9\ndef f():\n    if False:\n        a, *x = [1]\n    return x\nf()\n", "unbound");
    expect_error("chained target local",
                 "x = 9\ndef f():\n    print(x)\n    whole = [x] = [1]\nf()\n", "unbound");

    expect_error("too few", "a, b = [1]\n");
    expect_error("too many", "a, b = (1, 2, 3)\n");
    expect_error("empty source", "a, = []\n");
    expect_error("nonempty to empty tuple", "() = [1]\n");
    expect_error("nonempty to empty list", "[] = 'x'\n");
    expect_error("star minimum", "a, *b, c = [1]\n");
    expect_error("nested too few", "a, (b, c) = [1, [2]]\n");
    expect_error("nested too many", "a, [b] = [1, [2, 3]]\n");
    expect_error("nested star minimum", "a, [b, *c, d] = [1, []]\n");
    expect_error("nested noniterable", "a, [b] = [1, 2]\n");
    expect_error("noniterable integer", "a, b = 2\n");
    expect_error("noniterable None", "[] = None\n");
    expect_error("noniterable starred", "*a, = True\n");
    expect_error("chain later mismatch", "all_items = a, b = [1]\n");

    // These must fail without materializing or traversing the entire range.
    expect_error("oversized starred capture", "first, *tail = range(9223372036854775807)\n");
    expect_error("huge positive range mismatch", "a, b = range(9223372036854775807)\n");
    expect_error("huge descending range mismatch",
                 "a, b = range(9223372036854775807, -9223372036854775808, -1)\n");
    expect_error("huge range empty target",
                 "[] = range(-9223372036854775808, 9223372036854775807)\n");

    expect_error("bare star", "*a = [1]\n");
    expect_error("parenthesized bare star", "(*a) = [1]\n");
    expect_error("two tuple stars", "*a, *b = [1, 2]\n");
    expect_error("two list stars", "[a, *b, *c] = [1, 2]\n");
    expect_error("two nested stars", "a, [*b, *c] = [1, [2]]\n");
    expect_error("literal target", "a, 1 = [1, 2]\n");
    expect_error("constant target", "[a, None] = [1, 2]\n");
    expect_error("binary target", "[a + b] = [1]\n");
    expect_error("call target", "[print()] = [1]\n");
    expect_output("index target", "a = [0]\n[a[0]] = [1]\nprint(a)\n", "[1]\n");
    expect_output("slice target", "a = [0]\n[a[:]] = [[1]]\nprint(a)\n", "[1]\n");
    expect_error("starred expression target", "[*a + b] = [1]\n");
    expect_error("starred literal target", "[*1] = [1]\n");
    expect_error("invalid later chain target", "a = [b, 1] = [1, 2]\n");
    expect_error("invalid target in dead code", "if False:\n    [1] = [2]\n");
    expect_error("augmented tuple target", "a, b += [1, 2]\n");
    expect_error("augmented list target", "[a, b] += [1, 2]\n");
    expect_error("augmented starred target", "a, *b *= 2\n");
    expect_error("augmented empty target", "[] += []\n");

    if (failures != 0)
        std::cerr << failures << " unpacking check(s) failed\n";
    return failures ? 1 : 0;
}
