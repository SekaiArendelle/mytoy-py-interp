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
    expect_output("multi-iterable algebra is nonmutating", R"(s = {1, 2, 3}
print(s.union([3, 4, 4], (5,), range(2)) == {0, 1, 2, 3, 4, 5})
print(s.intersection([1, 2, 2, 4], (2, 3), range(4)) == {2})
print(s.difference([1, 1], (3,), range(5, 7)) == {2})
print(s.symmetric_difference([2, 2, 4, 4]) == {1, 3, 4})
print(s == {1, 2, 3})
print({'a'}.union('abb', {'c': 0}) == {'a', 'b', 'c'})
print({'a', 'b'}.intersection('abba', {'b': 0}) == {'b'})
print({'a', 'b', 'c'}.difference('aa', {'c': 0}) == {'b'})
print({'a'}.symmetric_difference('abb') == {'b'})
d = {1: 10, 2: 20}
print(set().union(d.keys(), d.values(), d.items()) == {1, 2, 10, 20, (1, 10), (2, 20)})
print({10, 20, 30}.intersection(d.values()) == {10, 20})
print({(1, 10), (3, 30)}.difference(d.items()) == {(3, 30)})
print({1, 3}.symmetric_difference(d.keys()) == {2, 3})
)", "True\nTrue\nTrue\nTrue\nTrue\nTrue\nTrue\nTrue\nTrue\nTrue\nTrue\nTrue\nTrue\n");

    expect_output("mutating algebra preserves aliases and returns None", R"(s = {1, 2, 3}
a = s
print(s.update([3, 4, 4], (5,), range(2)), a == {0, 1, 2, 3, 4, 5}, a is s)
print(s.intersection_update([1, 2, 3, 4], (2, 3, 5), range(4)), a == {2, 3}, a is s)
print(s.difference_update([2, 2], (8,), range(9, 11)), a == {3}, a is s)
print(s.symmetric_difference_update([3, 3, 4, 4]), a == {4}, a is s)
print(s.update('ab', {'c': 9}), a == {4, 'a', 'b', 'c'})
print(s.intersection_update({'a': 1, 'b': 2}.keys()), a == {'a', 'b'})
print(s.difference_update({'a': 1}.keys()), a == {'b'})
print(s.symmetric_difference_update({'b': 1, 'c': 2}.keys()), a == {'c'})
)", "None True True\nNone True True\nNone True True\nNone True True\n"
    "None True\nNone True\nNone True\nNone True\n");

    expect_output("zero arguments and self operands", R"(s = {1, 2}
a = s
for c in [s.union(), s.intersection(), s.difference(), s.union(s), s.intersection(s)]:
    print(c == s, c is s)
print(s.difference(s) == set(), s.symmetric_difference(s) == set())
print(s.update(), s.intersection_update(), s.difference_update(), s == {1, 2})
print(s.update(a, [3], a), a == {1, 2, 3})
print(s.intersection_update(a, [2, 3], a), a == {2, 3})
print(s.difference_update(a, [9]), a == set(), a is s)
s.update([1, 2])
print(s.symmetric_difference_update(a), a == set(), a is s)
e = set()
print(e.union() == e, e.union() is e, e.intersection() is e, e.difference() is e)
print(e.symmetric_difference([]) == e, e.symmetric_difference([]) is e)
)", "True False\nTrue False\nTrue False\nTrue False\nTrue False\n"
    "True True\nNone None None True\nNone True\nNone True\nNone True True\n"
    "None True True\nTrue False False False\nTrue False\n");

    expect_output("saved methods retain live receiver", R"(s = {1, 2}
a = s
union = s.union
update = s.update
intersection = s.intersection
intersection_update = s.intersection_update
difference = s.difference
difference_update = s.difference_update
symmetric_difference = s.symmetric_difference
symmetric_difference_update = s.symmetric_difference_update
s = {99}
print(update(*[[3], (4,)], **{}), a == {1, 2, 3, 4})
print(union([5]) == {1, 2, 3, 4, 5}, intersection([2, 3]) == {2, 3})
print(difference([1]) == {2, 3, 4}, symmetric_difference([4, 5]) == {1, 2, 3, 5})
print(intersection_update(*[[2, 3, 4]], **{}), a == {2, 3, 4})
print(difference_update([2]), a == {3, 4})
print(symmetric_difference_update(*[[4, 5]], **{}), a == {3, 5}, s == {99})
)", "None True\nTrue True\nTrue True\nNone True\nNone True\nNone True True\n");

    expect_output("collisions numeric equality and NaN identity", R"(a = 9007199254740992
b = 9007199254740993
s = {a, b, 7}
print(s.union([a, b, 8]) == {a, b, 7, 8})
print(s.intersection([b, 7]) == {b, 7}, s.difference([a]) == {b, 7})
print(s.symmetric_difference([a, 8, 8]) == {b, 7, 8})
s.difference_update([a])
s.update([a])
s.intersection_update([a, b])
s.symmetric_difference_update([a, 9, 9])
print(s == {b, 9}, b in s, a not in s)
print({True, 2}.union([1.0, 2.0]) == {1, 2})
print({True, 2}.intersection([1.0]) == {1}, {True, 2}.difference([1.0]) == {2})
print({True, 2}.symmetric_difference([1.0, 1, 3]) == {2, 3})
n = 1e500 - 1e500
print(len({n}.union([n])), n in {n}.intersection([n]))
print({n}.difference([n]) == set(), {n}.symmetric_difference([n]) == set())
)", "True\nTrue True\nTrue\nTrue True True\nTrue\nTrue True\nTrue\n1 True\nTrue True\n");

    expect_output("intersection stops after distinct matches", R"(s = {1, 2}
print(s.intersection([0, 1, True, 2, []]) == s)
print(s.intersection([1, 2, {}], (2, 1, [])) == s)
print(s.intersection_update([1, True, 2, []]), s == {1, 2})
print(s.intersection_update([1, 2, {}], (2, 1, [])), s == {1, 2})
)", "True\nTrue\nNone True\nNone True\n");
    for (auto const method : {"intersection", "intersection_update"})
        expect_error("duplicate matches must not short circuit",
                     std::string{"{1, 2}."} + method + "([1, True, []])\n", "unhashable");

    expect_output("lazy range algebra and retained representatives", R"(r = range(9223372036854775807, -1, -2)
s = {True, 3.0, 4, 'x'}
t = s.intersection(r)
print(t == {1, 3}, True in t, list({True}.intersection(r)))
print(s.difference(r) == {4, 'x'})
a = s
print(s.difference_update(r, a), a == set())
print({1, 2}.intersection(range(10), [1]) == {1})
)", "True True [1]\nTrue\nNone True\nTrue\n");
    for (auto const method : {"union", "update", "symmetric_difference", "symmetric_difference_update"})
        expect_error("bounded range materialization",
                     std::string{"{1}."} + method + "(range(1000001))\n", "range too large");

    expect_output("nonstructural calls permit iteration", R"(s = {1, 2}
count = 0
for item in s:
    s.union([3])
    s.intersection([])
    s.difference(s)
    s.symmetric_difference(s)
    s.update(s, [1, 2])
    s.intersection_update(s, [1, 2])
    s.difference_update([99])
    s.symmetric_difference_update([])
    count += 1
print(count, s == {1, 2})
)", "2 True\n");
    for (auto const mutation : {"update([3])", "intersection_update([])",
                                "difference_update([1, 2])", "symmetric_difference_update([3])"}) {
        auto const call = std::string{"a."} + mutation;
        expect_error("size-changing method invalidates iteration",
                     "s = {1, 2}\na = s\nfor item in s:\n    " + call + "\n", "changed size");
        expect_error("size-changing method invalidates comprehension",
                     "s = {1, 2}\na = s\ndef f(x):\n    " + call +
                         "\n    return x\n[f(x) for x in s]\n", "changed size");
    }

    for (auto const method : {"union", "update", "intersection", "intersection_update",
                              "difference", "difference_update", "symmetric_difference",
                              "symmetric_difference_update"}) {
        for (auto const args : {"1", "None", "[1], 1", "other=[1]", "[1], other=[2]"}) {
            auto const source = std::string{"s = {1, 2}\nf = s."} + method + "\nf(" + args + ")\n";
            expect_error("invalid algebra arguments", source);
        }
        for (auto const iterable : {"[[]]", "[{}]", "[(1, [])]", "{'x': []}.values()"})
            expect_error("encountered unhashable member",
                         std::string{"{1, 2}."} + method + "(" + iterable + ")\n", "unhashable");
    }
    for (auto const method : {"symmetric_difference", "symmetric_difference_update"}) {
        expect_error("symmetric difference requires one operand",
                     std::string{"{1}."} + method + "()\n");
        expect_error("symmetric difference rejects multiple operands",
                     std::string{"{1}."} + method + "([], [])\n");
    }
    for (auto const method : {"union", "update"})
        expect_error("union consumes tail even after all original members match",
                     std::string{"{1}."} + method + "([1, []])\n", "unhashable");

    for (auto const method : {"update", "symmetric_difference_update"}) {
        expect_error("reject direct function cycle",
                     std::string{"s = set()\ndef f(x=s): pass\ns."} + method + "([f])\n", "cyclic sets");
        expect_error("reject tuple-wrapped function cycle",
                     std::string{"s = set()\ndef f(x=s): pass\ns."} + method + "([(f,)])\n", "cyclic sets");
    }
    expect_output("fresh results may contain functions referring to source", R"(s = set()
def f(x=s): pass
print(f in s.union([f]), f in s.symmetric_difference([f]), s == set())
)", "True True True\n");

    if (failures != 0)
        std::cerr << failures << " set algebra method check(s) failed\n";
    return failures ? 1 : 0;
}
