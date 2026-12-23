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
    expect_output("binary algebra leaves operands unchanged", R"(a = {1, 2}
b = {2, 3}
print((a | b) == {1, 2, 3}, (a & b) == {2})
print((a - b) == {1}, (b - a) == {3}, (a ^ b) == {1, 3})
print(a == {1, 2}, b == {2, 3})
print((a | a) == a, (a & a) == a, a - a == set(), a ^ a == set())
print((a | set()) == a, a & set() == set())
print((a - set()) == a, (a ^ set()) == a)
print((set() | a) == a, set() & a == set())
print(set() - a == set(), (set() ^ a) == a)
print((a | b) is a, (a & a) is a, (a - set()) is a, (a ^ set()) is a)
print(({True, 2} & {1.0, 3}) == {1}, ({True} | {1.0}) == {1})
)", "True True\nTrue True True\nTrue True\nTrue True True True\n"
    "True True\nTrue True\nTrue True\nTrue True\nFalse False False False\nTrue True\n");

    expect_output("subset and superset are partial orders", R"(a = {1}
b = {1, 2}
c = {2, 3}
print(a < b, a <= b, b > a, b >= a)
print(b < a, b <= a, a > b, a >= b)
print(a < a, a <= a, a > a, a >= a)
print(b < c, b <= c, b > c, b >= c)
print(c < b, c <= b, c > b, c >= b)
print(set() < a, set() <= a, a > set(), a >= set())
print(set() < set(), set() <= set(), set() > set(), set() >= set())
print({True} <= {1.0}, {1.0} >= {True}, {True} < {1.0})
)", "True True True True\nFalse False False False\nFalse True False True\n"
    "False False False False\nFalse False False False\nTrue True True True\n"
    "False True False True\nTrue True False\n");

    expect_output("in-place operations preserve aliases and RHS", R"(s = {1, 2}
a = s
r = {2, 3}
s |= r
print(s is a, a == {1, 2, 3}, r == {2, 3})
s &= r
print(s is a, a == {2, 3}, r == {2, 3})
s -= {2}
print(s is a, a == {3})
s ^= {3, 4}
print(s is a, a == {4})
s |= s
print(s is a, a == {4})
s &= s
print(s is a, a == {4})
s -= s
print(s is a, a == set())
s |= {1, 2}
s ^= s
print(s is a, a == set())
)", "True True True\nTrue True True\nTrue True\nTrue True\n"
    "True True\nTrue True\nTrue True\nTrue True\n");

    expect_output("list and dictionary indexed augmented targets", R"(s = {1, 2}
a = [s]
d = {'s': s}
a[0] |= {3}
print(a[0] is s, d['s'] is s, s == {1, 2, 3})
d['s'] &= {2, 3}
print(d['s'] is s, s == {2, 3})
a[-1] -= {2}
print(a[0] is s, s == {3})
d['s'] ^= {3, 4}
print(d['s'] is s, s == {4})
a[0] ^= a[0]
print(s == set(), a[0] is d['s'])
)", "True True True\nTrue True\nTrue True\nTrue True\nTrue True\n");

    expect_output("indexed target is evaluated once before RHS", R"(s = {1}
a = [s]
def container():
    print('container')
    return a
def index():
    print('index')
    return 0
def rhs():
    print('rhs')
    return {2}
container()[index()] |= rhs()
print(a[0] is s, s == {1, 2})
)", "container\nindex\nrhs\nTrue True\n");

    expect_output("no size change and rebinding do not invalidate iteration", R"(s = {1, 2}
n = 0
for x in s:
    s |= {1, 2}
    s &= {1, 2}
    s -= set()
    s ^= set()
    n += 1
print(n, s == {1, 2})
s = {1, 2}
n = 0
for x in s:
    s = s | {3}
    n += 1
print(n, s == {1, 2, 3})
)", "2 True\n2 True\n");

    for (auto const operation : {"|= {3}", "&= set()", "-= {1, 2}", "^= {3}"}) {
        auto const mutation = std::string{"s "} + operation;
        expect_error("s = {1, 2}\nfor x in s:\n    " + mutation + "\n",
                     "set changed size");
        auto const prelude = "s = {1, 2}\ndef mutate(x, s=s):\n    " + mutation +
                             "\n    return x\n";
        for (auto const expression : {
                 "[mutate(x) for x in s]", "{mutate(x) for x in s}",
                 "{x: mutate(x) for x in s}",
                 "[x for x in s if mutate(x)]",
                 "{*[mutate(x)] for x in s}"})
            expect_error(prelude + expression + "\n", "set changed size");
    }

    for (auto const operation : {"|", "&", "-", "^", "<", "<=", ">", ">="}) {
        for (auto const other : {"[1]", "(1,)", "{1: 2}", "'a'", "1", "None"}) {
            expect_error(std::string{"{1} "} + operation + " " + other + "\n");
            expect_error(std::string{other} + " " + operation + " {1}\n");
        }
    }
    for (auto const operation : {"|=", "&=", "-=", "^="}) {
        for (auto const other : {"[1]", "(1,)", "{1: 2}", "'a'", "1", "None"}) {
            expect_error(std::string{"s = {1}\ns "} + operation + " " + other + "\n");
            expect_error(std::string{"a = [{1}]\na[0] "} + operation + " " + other + "\n");
        }
    }

    expect_error("s = set()\ndef f(x=s): pass\ns |= {f}\n", "cyclic sets");
    expect_error("s = set()\ndef f(x=s): pass\ns ^= {(f,)}\n", "cyclic sets");
    expect_output("nested partial order and NaN identity", R"(n = 1e500 - 1e500
print([set()] < [{1}], [{1}] <= [{2}], ({1},) > (set(),))
print({n} <= {n}, {n} ^ {n}, n in ({n} & {n}))
)", "True False True\nTrue set() True\n");

    if (failures != 0)
        std::cerr << failures << " set operation check(s) failed\n";
    return failures ? 1 : 0;
}
