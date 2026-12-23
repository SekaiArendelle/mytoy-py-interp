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
    expect_output("live views, repr, length and truth", R"(d = {}
k = d.keys()
v = d.values()
i = d.items()
print(k, v, i)
print(len(k), len(v), len(i), not not k, not not v, not not i)
d['a'] = 1
d['b'] = 2
d['a'] = 3
print(k, v, i)
print(len(k), len(v), len(i), not not k, not not v, not not i)
d = {}
print(list(k), list(v), list(i))
)", "dict_keys([]) dict_values([]) dict_items([])\n0 0 0 False False False\n"
    "dict_keys(['a', 'b']) dict_values([3, 2]) dict_items([('a', 3), ('b', 2)])\n"
    "2 2 2 True True True\n['a', 'b'] [3, 2] [('a', 3), ('b', 2)]\n");

    expect_output("iteration, destructuring and comprehensions", R"(d = {'a': 1, 'b': 2}
for key in d.keys():
    print(key)
for value in d.values():
    print(value)
for key, value in d.items():
    print(key, value)
a, b = d.keys()
x, y = d.values()
(first, one), (second, two) = d.items()
print(a, b, x, y, first, one, second, two)
print([key for key in d.keys()], [value + 1 for value in d.values()])
print([(key, value + 1) for key, value in d.items()])
print({key: value + 1 for key, value in d.items()})
print({key for key in d.keys()} == {'a', 'b'})
)", "a\nb\n1\n2\na 1\nb 2\na b 1 2 a 1 b 2\n"
    "['a', 'b'] [2, 3]\n[('a', 2), ('b', 3)]\n{'a': 2, 'b': 3}\nTrue\n");

    expect_output("constructors consume all view kinds", R"(d = {'ab': ('x', 1), 'cd': ('y', 2)}
print(list(d.keys()), tuple(d.keys()), dict(d.keys()))
print(list(d.values()), tuple(d.values()), dict(d.values()))
print(list(d.items()), tuple(d.items()), dict(d.items()))
print(dict({}.items()), list({}.values()), tuple({}.keys()))
)", "['ab', 'cd'] ('ab', 'cd') {'a': 'b', 'c': 'd'}\n"
    "[('x', 1), ('y', 2)] (('x', 1), ('y', 2)) {'x': 1, 'y': 2}\n"
    "[('ab', ('x', 1)), ('cd', ('y', 2))] (('ab', ('x', 1)), ('cd', ('y', 2))) {'ab': ('x', 1), 'cd': ('y', 2)}\n"
    "{} [] ()\n");

    expect_output("membership including unhashable values and malformed items", R"(d = {'a': [1], 'b': 2}
print('a' in d.keys(), 'missing' not in d.keys())
print([1] in d.values(), 2 in d.values(), 3 not in d.values())
print(('a', [1]) in d.items(), ('a', [2]) in d.items())
print(['a', [1]] in d.items(), ('a',) in d.items(), ('a', 1, 2) in d.items())
print('a' in d.items(), 1 in d.items(), ('missing', []) in d.items())
d['a'] = [3]
print([1] in d.values(), [3] in d.values(), ('a', [3]) in d.items())
)", "True True\nTrue True True\nTrue False\nFalse False False\nFalse False False\nFalse True True\n");

    expect_output("keys and items compare as sets, values retain identity", R"(d = {'a': 1, 'b': 2}
e = {'b': 2, 'a': 1}
k = d.keys()
i = d.items()
v = d.values()
print(k == e.keys(), k == {'b', 'a'}, {'a', 'b'} == k)
print(i == e.items(), i == {('b', 2), ('a', 1)}, {('a', 1), ('b', 2)} == i)
print(k != {'a'}, i != {('a', 1)}, k == ['a', 'b'], i == [('a', 1), ('b', 2)])
print({}.keys() == set(), {}.items() == set(), k == e.items())
print(v == v, v is v, v == d.values(), v == e.values(), v == [1, 2])
print(k is d.keys(), i is d.items(), v is d.values())
d['c'] = 3
print(k == e.keys(), i == e.items(), v == v)
)", "True True True\nTrue True True\nTrue True False False\nTrue True False\n"
    "True True False False False\nFalse False False\nFalse False True\n");

    for (auto const setup : {
             "a = {'a': 1}.keys()\nb = {'a', 'b'}\n",
             "a = {'a': 1}.keys()\nb = {'a': 2, 'b': 3}.keys()\n",
             "a = {'a': 1}.items()\nb = {('a', 1), ('b', 2)}\n",
             "a = {'a': 1}.items()\nb = {'a': 1, 'b': 2}.items()\n",
             "a = {('a', 1): 0}.keys()\nb = {'a': 1, 'b': 2}.items()\n"}) {
        expect_output("view ordering proper subset in both directions",
                      std::string{setup} +
                          "print(a < b, a <= b, a > b, a >= b)\n"
                          "print(b < a, b <= a, b > a, b >= a)\n",
                      "True True False False\nFalse False True True\n");
    }

    for (auto const setup : {
             "a = {}.keys()\nb = set()\n",
             "a = {}.items()\nb = set()\n",
             "a = {}.keys()\nb = {}.items()\n",
             "a = {'a': 1}.keys()\nb = {'a': 2}.keys()\n",
             "a = {'a': 1}.items()\nb = {('a', 1)}\n"}) {
        expect_output("equal and empty view ordering in both directions",
                      std::string{setup} +
                          "print(a < b, a <= b, a > b, a >= b)\n"
                          "print(b < a, b <= a, b > a, b >= a)\n",
                      "False True False True\nFalse True False True\n");
    }

    for (auto const setup : {
             "a = {'a': 1}.keys()\nb = {'b'}\n",
             "a = {'a': 1}.keys()\nb = {'b': 1, 'c': 2}.keys()\n",
             "a = {'a': 1}.items()\nb = {('a', 2)}\n",
             "a = {'a': 1}.items()\nb = {'a': 2, 'b': 3}.items()\n"}) {
        expect_output("incomparable view ordering in both directions",
                      std::string{setup} +
                          "print(a < b, a <= b, a > b, a >= b)\n"
                          "print(b < a, b <= a, b > a, b >= a)\n",
                      "False False False False\nFalse False False False\n");
    }

    expect_output("items ordering permits unhashable values", R"(a = {'x': [1]}.items()
b = {'x': [1], 'y': {'z': 2}}.items()
c = {'x': [1]}.items()
d = {'x': [2]}.items()
print(a < b, a <= b, a > b, a >= b)
print(b < a, b <= a, b > a, b >= a)
print(a < c, a <= c, a > c, a >= c)
print(a < d, a <= d, a > d, a >= d)
)", "True True False False\nFalse False True True\n"
    "False True False True\nFalse False False False\n");

    for (auto const op : {" < ", " <= ", " > ", " >= "}) {
        for (auto const view : {"{}.keys()", "{}.items()"}) {
            for (auto const other : {"{}.values()", "[]", "{}"}) {
                expect_error("view ordering rejects non-set operand",
                             std::string{view} + op + other + "\n");
                expect_error("reflected view ordering rejects non-set operand",
                             std::string{other} + op + view + "\n");
            }
        }
    }

    expect_output("view comparisons check size before probing", R"(i = {'x': []}.items()
s = {('x', 0)}
print(i < s, s > i, i <= set(), set() >= i)
print(i >= s, s <= i, i > s)
d = {1: 2}
k = d.keys()
print(set() < k < {1, 2}, [k] < [{1, 2}])
d[2] = 3
print(k < {1, 2}, k >= {1, 2})
)", "False False False False\nFalse False False\nTrue True\nFalse True\n");
    for (auto const expr : {"i <= s", "s >= i", "i == s", "s != i"})
        expect_error("items probing set requires hashable pairs",
                     std::string{"i = {'x': []}.items()\ns = {('x', 0)}\n"} + expr + "\n", "unhashable");

    expect_output("items equality permits unhashable values", R"(a = {'x': [1], 'y': {'z': 2}}
b = {'y': {'z': 2}, 'x': [1]}
print(a.items() == b.items(), a.items() != b.items())
b['x'] = [3]
print(a.items() == b.items(), a.items() != b.items())
)", "True False\nFalse True\n");

    expect_output("replacement during iteration and escaped methods", R"(d = {'a': 1, 'b': 2}
keys = d.keys
values = d.values
items = d.items
for key in keys():
    d[key] = d[key] + 10
print(list(values()), list(items()))
d = {}
print(list(keys(*(), **{})))
)", "[11, 12] [('a', 11), ('b', 12)]\n['a', 'b']\n");

    expect_output("live iteration and snapshot unpacking", R"(d = {'a': 1, 'b': 2}
v = d.values()
i = d.items()
copy = [*i]
for x in v:
    print(x)
    d['b'] = 3
for k, x in i:
    print(k, x)
    d['b'] = 4
print(copy, [*v], (*i,))
print(len({v, v, d.values()}), {v: 42}[v])
print({('a', 1): 0}.keys() == {'a': 1}.items())
)", "1\n3\na 1\nb 4\n[('a', 1), ('b', 2)] [1, 4] (('a', 1), ('b', 4))\n2 42\nTrue\n");
    expect_error("keys view unhashable", "{{}.keys()}\n", "unhashable");
    expect_error("items view unhashable", "{{}.items(): 1}\n", "unhashable");
    expect_error("values view cycle via key", "d = {}\nd[d.values()] = 1\n", "cyclic");
    for (auto const method : {"keys", "values", "items"}) {
        auto const call = std::string{"d."} + method + "()";
        expect_error("view positional argument", std::string{"{}."} + method + "(1)\n");
        expect_error("view keyword argument", std::string{"{}."} + method + "(value=1)\n");
        expect_error("escaped view method arity",
                     std::string{"f = {}."} + method + "\nf(*[1])\n");
        expect_error("view growth invalidates iteration",
                     "d = {'a': 1}\nfor item in " + call + ":\n    d['b'] = 2\n",
                     "changed size");
        expect_error("view cycle in dictionary", "d = {}\nd['view'] = " + call + "\n", "cyclic");
        expect_error("view cycle through list",
                     "d = {}\na = [" + call + "]\nd['nested'] = a\n", "cyclic");
        expect_error("view cycle through list mutation",
                     "a = []\nd = {'a': a}\na.append(" + call + ")\n", "cyclic");
    }
    expect_error("keys membership rejects unhashable key", "[] in {}.keys()\n", "unhashable");
    expect_error("items membership rejects unhashable key",
                 "([], 1) in {'a': 1}.items()\n", "unhashable");
    expect_error("dict from non-pair keys", "dict({'a': 1}.keys())\n");
    expect_error("dict from noniterable values", "dict({'a': 1}.values())\n");

    if (failures != 0)
        std::cerr << failures << " dict view check(s) failed\n";
    return failures ? 1 : 0;
}
