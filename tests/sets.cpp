#include "mytoy/runtime.hpp"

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
        auto const message = std::string_view{error.what()};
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
} // namespace

int main() {
    expect_output("constructors and fresh copies", R"(print(set(), set([]), set(()), set(''))
print(set([7, 7]), set((7,)), set('aaa'))
print(set(range(4)) == {0, 1, 2, 3})
print(set({'a': 1, 'b': 2}) == {'a', 'b'})
a = {1, 2}
b = set(a)
print(a == b, a is b, set() is set())
print(set(*()), set(*[[7, 7]]), set(**{}))
)", "set() set() set() set()\n{7} {7} {'a'}\nTrue\nTrue\nTrue False False\nset() {7} set()\n");

    expect_output("displays starred inputs and numeric deduplication", R"(print({7}, {7, 7}, {*[]})
print({0, *[1, 2, 1], *(2, 3), *range(2)} == {0, 1, 2, 3})
print({*'aba', *{'c': 1}} == {'a', 'b', 'c'})
print(len({True, 1, 1.0, False, 0, 0.0}))
print({True, False} == {0, 1}, {(1, 2), (1, 2)} == {(1, 2)})
print({} == set(), set() == {}, {1, 2} == [1, 2], {1} == (1,))
)", "{7} {7} set()\nTrue\nTrue\n2\nTrue True\nFalse False False False\n");

    expect_output("equality membership length and unordered iteration", R"(s = {3, 1, 2, 1}
print(s == {2, 3, 1}, s != {1, 2}, len(s), len(set()))
print(2 in s, 9 not in s, 9 in s, 2 not in s)
print(True in {1}, 1.0 in {1}, (1, 2) in {(1, 2)})
total = 0
count = 0
for value in s:
    total += value
    count += 1
print(total, count, set(list(s)) == s, set(tuple(s)) == s)
for value in set():
    print('unreachable')
for value in {7}:
    print(value)
)", "True True 3 0\nTrue True False False\nTrue True True\n6 3 True True\n7\n");

    expect_output("ordinary comprehensions nesting and filters", R"(print({x % 2 for x in range(6)} == {0, 1})
print({missing for x in []}, {missing for x in [1] if False})
print({x * 10 + y for x in range(4) if x > 1 for y in range(x) if y != 1 if y < 3} == {20, 30, 32})
print({x + y for x, y in [(1, 2), (2, 3)]} == {3, 5})
print({x if x > 1 else 0 for x in range(4)} == {0, 2, 3})
print({(x, y) for x in range(3) for y in {z for z in range(x)}} == {(1, 0), (2, 0), (2, 1)})
print({missing for x in [1] if False for y in missing})
x = 99
print({x for x in [1, 2]} == {1, 2}, x)
)", "True\nset() set()\nTrue\nTrue\nTrue\nTrue\nset()\nTrue 99\n");

    expect_output("PEP 798 unpacking comprehensions and nested filters", R"(print({*part for part in [[1, 2], [], (2, 3)]} == {1, 2, 3})
print({*part for part in ['aba', {'c': 0}]} == {'a', 'b', 'c'})
print({*missing for x in []}, {*missing for x in [1] if False})
print({*range(y) for x in range(4) if x > 1 for y in range(x) if y != 1 if y < 3} == {0, 1})
print({*([x] if x else [9]) for x in [0, 1, 2] if x < 2} == {9, 1})
print({*{y for y in range(x)} for x in [1, 3]} == {0, 1, 2})
print({*part for tag, part in [(0, [9]), (1, [2, 3])] if tag} == {2, 3})
print({*missing for x in [1] if False for y in missing})
part = [8]
print({*part for part in [[1], [2]]} == {1, 2}, part)
)", "True\nTrue\nset() set()\nTrue\nTrue\nTrue\nTrue\nset()\nTrue [8]\n");

    expect_output("filters precede element evaluation and unpack once", R"(def mark(label, value):
    print(label, value)
    return value
s = {mark('element', x) for x in [1, 2] if mark('filter', x == 2)}
print(s)
def items(x):
    print('items', x)
    return [x, x]
s = {*items(x) for x in [1, 2] if mark('filter', x == 2)}
print(s)
)", "filter False\nfilter True\nelement 2\n{2}\nfilter False\nfilter True\nitems 2\n{2}\n");

    expect_output("equal values and hash collisions", R"(print(len({9007199254740992, 9007199254740993, 9007199254740992.0}))
print(len({range(0), range(4,4), range(1), range(0,1,8)}))
print((True, range(0,3,2)) in {(1.0, range(0,4,2))})
nan = 1e500 - 1e500
print(nan in {nan}, len({nan, nan}), len({nan, 1e500 - 1e500}))
print({1} in {1}, not set(), not {1}, 0 in {-0.0})
)", "2\n2\nTrue\nTrue 1 2\nFalse True False True\n");
    expect_error("set as dictionary key", "{{1}: 2}\n", "unhashable");
    expect_error("cycle through function held by set",
                 "a = []\ndef f(x=a): pass\na += [{f}]\n", "cyclic");
    expect_error("oversized lazy unpack", "{*range(9223372036854775807)}\n", "too large");
    expect_error("unhashable display list", "{[]}\n", "unhashable");
    expect_error("unhashable display dictionary", "{{}}\n", "unhashable");
    expect_error("unhashable display set", "{{1}}\n", "unhashable");
    expect_error("nested unhashable tuple", "{(1, ([],))}\n", "unhashable");
    expect_error("unhashable constructor element", "set([[]])\n", "unhashable");
    expect_error("unhashable starred element", "{*[[]]}\n", "unhashable");
    expect_error("unhashable comprehension element", "{x for x in [[]]}\n", "unhashable");
    expect_error("unhashable PEP 798 element", "{*x for x in [[[]]]}\n", "unhashable");
    expect_error("unhashable membership", "[] in {1}\n", "unhashable");
    expect_error("constructor noniterable", "set(1)\n");
    expect_error("constructor None", "set(None)\n");
    expect_error("constructor excess arguments", "set([], [])\n");
    expect_error("constructor keyword", "set(iterable=[])\n");
    expect_error("starred noniterable", "{*1}\n");
    expect_error("comprehension noniterable", "{x for x in 1}\n");
    expect_error("PEP 798 noniterable operand", "{*x for x in [1]}\n");
    expect_error("ordinary comprehension binding does not leak",
                 "s = {item for item in [1]}\nprint(item)\n", "item");
    expect_error("PEP 798 comprehension binding does not leak",
                 "s = {*part for part in [[1]]}\nprint(part)\n", "part");
    expect_error("later target is local before its clause",
                 "y = 9\ns = {x for x in [1] if y for y in [2]}\n", "unbound");

    if (failures != 0)
        std::cerr << failures << " set check(s) failed\n";
    return failures ? 1 : 0;
}
