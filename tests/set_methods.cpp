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
    expect_output("remove discard and aliases", R"(s = {1, 2, 3}
alias = s
print(s.remove(2), s == {1, 3}, alias == {1, 3}, alias is s)
print(s.discard(9), s == {1, 3})
print(alias.discard(1), s == {3})
print(s.remove(3), s == set(), alias == set())
print(s.discard(3), set().discard(0))
)", "None True True True\nNone True\nNone True\nNone True True\nNone None\n");

    expect_output("numeric equality for removal", R"(s = {True, False, 2}
print(s.remove(1.0), s == {0, 2})
print(s.discard(-0.0), s == {2})
print(s.discard(2.0), len(s))
s = {(1, 2), 3}
print(s.remove((True, 2.0)), s == {3})
)", "None True\nNone True\nNone 0\nNone True\n");

    expect_output("repair positions even for colliding hashes", R"(a = 9007199254740992
b = 9007199254740993
s = {a, 42, b}
s.remove(a)
print(b in s, a not in s, s == {42, b})
s.add(a)
s.remove(42)
s.discard(b)
print(s == {a}, s.pop() == a, len(s))
s.add(1)
print(s.discard(s), s == {1})
)", "True True True\nTrue True 0\nNone True\n");
    expect_error("missing set argument", "{1}.remove({1})\n", "not found");

    expect_output("clear mutates aliases and is repeatable", R"(s = {1, 2, 3}
alias = s
print(s.clear(), s == set(), alias == set(), alias is s)
print(s.clear(), set().clear())
)", "None True True True\nNone None\n");

    expect_output("copy is fresh shallow and independent", R"(key = ('key', 1)
s = {key, 2}
c = s.copy()
print(c == s, c is s)
c.remove(2)
print(c.pop() is key, c == set(), s == {key, 2})
c = s.copy()
s.clear()
print(c == {key, 2}, s == set())
c.clear()
print(c == set())
e = set()
print(e.copy() == e, e.copy() is e)
)", "True False\nTrue True True\nTrue True\nTrue\nTrue False\n");

    expect_output("pop is order independent and removes returned member", R"(s = {1, 2, 3}
alias = s
before = s.copy()
x = s.pop()
print(x in before, x not in s, len(s), alias is s)
y = alias.pop()
z = s.pop()
print({x, y, z} == before, len({x, y, z}), s == set(), alias == set())
key = ('key', 1)
print({key}.pop() is key)
)", "True True 2 True\nTrue 3 True True\nTrue\n");

    expect_output("saved methods retain original receiver", R"(s = {1, 2, 3}
original = s
remove = s.remove
discard = s.discard
clear = s.clear
copy = s.copy
pop = s.pop
s = {9}
print(remove(1), discard(2), copy() == {3})
print(pop(), original == set(), s == {9})
original |= {4, 5}
print(clear(), original == set(), s == {9})
print(copy() == set(), discard(99))
)", "None None True\n3 True True\nNone True True\nTrue None\n");

    expect_output("nonmutating calls permit iteration", R"(s = {1, 2, 3}
count = 0
for item in s:
    s.discard(99)
    c = s.copy()
    print(c == s, c is s)
    count += 1
print(count, s == {1, 2, 3})
print(s.remove(*[1]), s.discard(*[2], **{}))
print(s.copy(*[], **{}) == {3}, s.pop(*[], **{}))
print(s.clear(*[], **{}))
)", "True False\nTrue False\nTrue False\n3 True\nNone None\nTrue 3\nNone\n");

    for (auto const mutation : {"s.remove(item)", "s.discard(item)",
                                "s.clear()", "s.pop()"}) {
        auto const source = std::string{"s = {1, 2, 3}\nfor item in s:\n    "}
                          + mutation + "\n";
        expect_error("size-changing mutation invalidates iteration", source, "changed size");
    }
    expect_error("mutation through alias invalidates iteration",
                 "s = {1}\na = s\nfor item in s:\n    a.clear()\n", "changed size");

    for (auto const source : {
             "{1}.remove(9)\n", "set().remove(1)\n",
             "set().pop()\n", "s = {1}\ns.pop()\ns.pop()\n",
             "f = set().pop\nf()\n"})
        expect_error("missing member or empty pop", source);

    for (auto const method : {"remove", "discard"}) {
        for (auto const key : {"[]", "{}", "(1, [])"}) {
            auto const source = std::string{"s = {1}\ns."} + method + "(" + key + ")\n";
            expect_error("unhashable removal key", source, "unhashable");
            auto const empty = std::string{"s = set()\ns."} + method + "(" + key + ")\n";
            expect_error("unhashable key in empty set", empty, "unhashable");
        }
        for (auto const args : {"", "1, 2", "key=1", "1, key=2"}) {
            auto const source = std::string{"s = {1}\ns."} + method + "(" + args + ")\n";
            expect_error("remove or discard argument error", source);
        }
    }
    for (auto const method : {"clear", "copy", "pop"}) {
        for (auto const args : {"1", "1, 2", "key=1"}) {
            auto const source = std::string{"s = {1}\ns."} + method + "(" + args + ")\n";
            expect_error("zero-argument method argument error", source);
            auto const saved = std::string{"s = {1}\nf = s."} + method + "\nf(" + args + ")\n";
            expect_error("saved zero-argument method argument error", saved);
        }
    }

    expect_output("set predicates accept arbitrary iterables and duplicates", R"(s = {1, 2}
print(s.issubset([2, 1, 1, 3]), s.issubset((1, 1)), s.issubset(range(3)))
print(s.issuperset([1, 1, 2]), s.issuperset((1, 3)), s.issuperset(range(2)), s.issuperset(range(1, 3)))
print(s.isdisjoint([3, 3]), s.isdisjoint((3, 2)), s.isdisjoint(range(3, 5)))
print({'a', 'b'}.issubset('abba'), {'a', 'b'}.issuperset('aaa'), {'a'}.isdisjoint('bc'))
print({True, 2}.issubset([1.0, 2.0]), {1, 2}.issuperset([True, 2.0]), {1}.isdisjoint([True]))
print(s == {1, 2})
)", "True False True\nTrue False False True\nTrue False True\nTrue True True\nTrue True False\nTrue\n");

    expect_output("set predicates on lazy ranges", R"(r = range(9223372036854775807, -1, -2)
s = {True, 3.0, 9223372036854775807}
print(s.issubset(r), s.issuperset(r), s.isdisjoint(r))
print({0, 2, 3.5}.isdisjoint(r), {1.5}.issubset(r), s.issuperset(range(3, 0, -2)))
print(s.isdisjoint(range(0)), s.isdisjoint(range(1, 2)))
)", "True False False\nTrue False True\nTrue False\n");

    expect_output("set predicates accept dictionaries and live views", R"(d = {1: 10, 2: 20}
keys = d.keys()
values = d.values()
items = d.items()
print({1, 2}.issubset(d), {1, 2, 3}.issuperset(d), {10, 20}.isdisjoint(d))
print({1, 2}.issubset(keys), {10, 20}.issuperset(values), {(1, 10)}.isdisjoint(items))
print({(1, 10), (2, 20)}.issubset(items), {1, 2}.issuperset(keys), {1, 2}.isdisjoint(values))
d[3] = 30
print({3}.issubset(keys), {10, 20}.issuperset(values), {(3, 30)}.isdisjoint(items))
)", "True True True\nTrue True False\nTrue True True\nTrue False False\n");

    expect_output("set predicate empty and self cases", R"(s = {1, 2}
e = set()
print(e.issubset([]), s.issubset([]), e.issubset(s))
print(e.issuperset(()), s.issuperset(()), e.issuperset([1]))
print(e.isdisjoint([]), s.isdisjoint([]), e.isdisjoint(s))
print(s.issubset(s), s.issuperset(s), s.isdisjoint(s))
print(e.issubset(e), e.issuperset(e), e.isdisjoint(e))
)", "True False True\nTrue True False\nTrue True True\nTrue True False\nTrue True True\n");

    expect_output("set predicates short circuit before unhashable tail", R"(print({1}.issuperset([2, []]), {1}.isdisjoint([1, []]))
print(set().issuperset([1, []]), {1}.isdisjoint((1, {})))
)", "False False\nFalse False\n");

    expect_output("saved set predicates retain live original receiver", R"(s = {1, 2}
original = s
subset = s.issubset
superset = s.issuperset
disjoint = s.isdisjoint
s = {9}
print(subset([1, 2]), superset([1]), disjoint([9]))
original.add(3)
print(subset([1, 2]), superset([3]), disjoint([3]), s == {9})
print(subset(*[[1, 2, 3]], **{}), superset(*[[]]), disjoint(*[[]], **{}))
)", "True True True\nFalse True False True\nTrue True True\n");

    for (auto const method : {"issubset", "issuperset", "isdisjoint"}) {
        for (auto const args : {"", "[], []", "other=[]", "[], other=[]", "1", "None"}) {
            auto const source = std::string{"s = {1}\ns."} + method + "(" + args + ")\n";
            expect_error("set predicate malformed arguments", source);
            auto const saved = std::string{"s = {1}\nf = s."} + method + "\nf(" + args + ")\n";
            expect_error("saved set predicate malformed arguments", saved);
        }
        for (auto const iterable : {"[[]]", "[{}]", "[(1, [])]", "{'x': []}.values()"}) {
            auto const source = std::string{"s = {1}\ns."} + method + "(" + iterable + ")\n";
            expect_error("set predicate rejects encountered unhashable elements", source, "unhashable");
        }
    }
    expect_output("issubset stops after distinct matches", R"(print({1}.issubset([1, []]))
print({1, 2}.issubset([0, 1, True, 2, []]), {1, 2}.issubset([1, 1]))
)", "True\nTrue False\n");
    expect_error("duplicate matches do not stop issubset",
                 "{1, 2}.issubset([1, True, []])\n", "unhashable");
    expect_error("empty issubset still consumes iterable",
                 "set().issubset([[]])\n", "unhashable");

    if (failures != 0)
        std::cerr << failures << " set method check(s) failed\n";
    return failures ? 1 : 0;
}
