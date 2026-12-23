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
    expect_output("update mapping pairs keywords and self", R"(d = {'b': 1, 'a': 2}
alias = d
print(d.update(), d.update({}), d.update([]))
print(d.update({'a': 3, 'c': 4}, a=5, z=6))
print(d, d is alias)
print(d.update([('b', 7), ['x', 8], ('b', 9)], x=10))
print(d)
print(d.update(d), d.update(d, b=11))
print(d)
e = {}
print(e.update(['ab', 'cd']), e)
f = {}
f.update([range(2)])
print(f)
g = {}
g.update(*[{'x': 1}], **{'not-an-identifier': 2})
print(g)
)", "None None None\nNone\n{'b': 1, 'a': 5, 'c': 4, 'z': 6} True\n"
    "None\n{'b': 9, 'a': 5, 'c': 4, 'z': 6, 'x': 10}\nNone None\n"
    "{'b': 11, 'a': 5, 'c': 4, 'z': 6, 'x': 10}\n"
    "None {'a': 'b', 'c': 'd'}\n{0: 1}\n{'x': 1, 'not-an-identifier': 2}\n");

    expect_output("setdefault identity equality and lazy insertion", R"(d = {'x': None, True: 'bool'}
child = []
print(d.setdefault('x', 7), d.setdefault(1, 9), d.setdefault(1.0))
print(d.setdefault('new'), d.setdefault('child', child) is child)
d.setdefault('child', [9]).append(3)
print(d, child, d['child'] is child)
print(d.setdefault('x', d), d.setdefault(True, d))
)", "None bool bool\nNone True\n"
    "{'x': None, True: 'bool', 'new': None, 'child': [3]} [3] True\nNone bool\n");

    expect_output("pop present and absent with defaults", R"(child = []
d = {'a': child, 'b': None, True: 'bool'}
alias = d
print(d.pop('a') is child, d.pop('b', 9), d.pop(1.0))
print(d.pop('missing', child) is child, d.pop('missing', None), d)
d.update(a=1, b=2)
print(d.pop('a'))
d.setdefault('a', 3)
print(alias, d is alias)
)", "True None bool\nTrue None {}\n1\n{'b': 2, 'a': 3} True\n");

    expect_output("union is fresh shallow ordered and right biased", R"(child = []
left = {'b': 1, 'a': child}
right = {'b': 2, 'c': child}
merged = left | right
print(merged, merged is left, merged is right)
print(merged['a'] is child, merged['c'] is child)
merged['b'] = 3
child.append(4)
print(left, right, merged)
print(left | {}, {} | left, left | left)
print({True: 1} | {1: 2})
)", "{'b': 2, 'a': [], 'c': []} False False\nTrue True\n"
    "{'b': 1, 'a': [4]} {'b': 2, 'c': [4]} {'b': 3, 'a': [4], 'c': [4]}\n"
    "{'b': 1, 'a': [4]} {'b': 1, 'a': [4]} {'b': 1, 'a': [4]}\n{True: 2}\n");

    expect_output("inplace union accepts mappings pairs and self", R"(d = {'b': 1, 'a': 2}
alias = d
d |= {'a': 3, 'c': 4}
d |= [('b', 5), ['z', 6], ('b', 7)]
d |= d
d |= []
print(d, d is alias)
e = {}
e |= ['ab', 'cd']
print(e)
f = {}
f |= [range(2)]
print(f)
)", "{'b': 7, 'a': 3, 'c': 4, 'z': 6} True\n{'a': 'b', 'c': 'd'}\n{0: 1}\n");

    expect_output("saved methods and live views retain receiver", R"(d = {'a': 1, 'b': 2}
original = d
update = d.update
setdefault = d.setdefault
pop = d.pop
keys = d.keys()
values = d.values()
items = d.items()
d = {}
print(update(c=3), setdefault('a', 9), pop('b'))
original |= [('a', 4), ('z', 5)]
print(list(keys), list(values), list(items), d)
print(pop(*['z']), setdefault(*['q', 6]), update(*[{'q': 7}], **{}))
print(original)
)", "None 1 2\n['a', 'c', 'z'] [4, 3, 5] [('a', 4), ('c', 3), ('z', 5)] {}\n"
    "5 6 None\n{'a': 4, 'c': 3, 'q': 7}\n");

    expect_output("nonstructural mutation during iteration", R"(d = {'a': 1, 'b': 2}
for key in d:
    d.update(d)
    d.update([(key, d[key] + 1)])
    d |= {key: d[key] + 1}
    d.setdefault(key, 99)
    d.pop('missing', None)
print(d)
for value in d.values():
    print(value)
    d.update(b=9)
)", "{'a': 3, 'b': 4}\n3\n9\n");

    for (auto source : {"d", "d.keys()", "d.items()", "d.values()"}) {
        auto loop = std::string{"d = {'a': 1}\nfor item in "} + source + ":\n    d.pop('a')\n";
        expect_error("same size via setdefault", loop + "    d.setdefault('b', 2)\n", "keys changed");
        expect_error("same size via merge", loop + "    d |= {'b': 2}\n", "keys changed");
    }
    expect_output("PEP 798 over grouped dictionary entries", R"(groups = {}
for k, xs in [('a', [1, 2]), ('b', [3]), ('a', [4])]:
    groups.setdefault(k, []).extend(xs)
print([*xs for key, xs in groups.items() if xs])
)", "[1, 2, 4, 3]\n");

    expect_error("pop missing without default", "{}.pop('missing')\n");
    expect_error("update excess positional arguments", "{}.update({}, {})\n");
    expect_error("update noniterable", "{}.update(1)\n");
    expect_error("update None", "{}.update(None)\n");
    expect_error("update duplicate keywords", "{}.update(a=1, **{'a': 2})\n");
    expect_error("update nonstring keyword", "{}.update(**{1: 2})\n");
    for (auto const source : {
             "{}.update([()])\n", "{}.update([('a',)])\n",
             "{}.update([('a', 1, 2)])\n", "{}.update([1])\n",
             "{}.update(['abc'])\n", "{}.update([('ok', 1), []])\n",
             "d = {}\nd |= [('a',)]\n", "d = {}\nd |= [1]\n",
             "d = {}\nd |= 1\n", "d = {}\nd |= None\n",
             "{} | [('a', 1)]\n", "[('a', 1)] | {}\n", "{} | 1\n",
             "{}.setdefault()\n", "{}.setdefault(1, 2, 3)\n",
             "{}.setdefault(key=1)\n", "{}.setdefault(1, default=2)\n",
             "{}.pop()\n", "{}.pop(1, 2, 3)\n", "{}.pop(key=1)\n",
             "{}.pop(1, default=2)\n", "f = {}.pop\nf()\n",
             "f = {}.setdefault\nf(1, 2, 3)\n"})
        expect_error("malformed mutation or union", source);
    for (auto const source : {
             "{}.update([([], 1)])\n", "d = {}\nd |= [([], 1)]\n",
             "{}.setdefault([], 1)\n", "{}.pop([], 1)\n"})
        expect_error("unhashable mutation key", source, "unhashable");
    for (auto const source : {
             "d = {'a': 1}\nfor k in d:\n    d.update(b=2)\n",
             "d = {'a': 1}\nfor k in d.keys():\n    d.setdefault('b', 2)\n",
             "d = {'a': 1}\nfor v in d.values():\n    d.pop('a')\n",
             "d = {'a': 1}\nfor item in d.items():\n    d |= {'b': 2}\n"})
        expect_error("structural mutation invalidates iteration", source, "changed size");
    for (auto const source : {
             "d = {}\nd.update(x=d)\n",
             "d = {}\nd.update([('x', [d])])\n",
             "d = {}\nd.setdefault('x', d)\n",
             "d = {}\nd |= {'x': d}\n",
             "d = {}\nd.update(x=d.update)\n",
             "d = {}\nd.setdefault('x', d.pop)\n",
             "d = {}\nd.update(x=d.keys())\n",
             "d = {}\nd |= [('x', d.values())]\n"})
        expect_error("mutation rejects receiver cycles", source, "cyclic");

    if (failures != 0)
        std::cerr << failures << " dict mutation check(s) failed\n";
    return failures ? 1 : 0;
}
