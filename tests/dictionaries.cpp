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
                  std::string_view expected) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
    } catch (std::runtime_error const& error) {
        if (std::string_view{error.what()}.find(expected) != std::string_view::npos)
            return;
        std::cerr << label << ": expected diagnostic containing '" << expected
                  << "', got: " << error.what() << '\n';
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
    expect_output("displays trailing commas and nested repr", R"(print({})
print({'a': 1}, {'a': 1,})
print({
    'first': [1, 2],
    'second': {'inner': (3,)},
})
print([{}, {'x': 'hello'}], ({None: True},))
)", "{}\n{'a': 1} {'a': 1}\n"
    "{'first': [1, 2], 'second': {'inner': (3,)}}\n"
    "[{}, {'x': 'hello'}] ({None: True},)\n");

    expect_output("lookup membership length and truth", R"(d = {'zero': 0, 'empty': [], 'none': None}
print(d['zero'], d['empty'], d['none'])
print('zero' in d, 'missing' in d, 'missing' not in d, 0 in d)
print(len({}), len(d), not {}, not d)
if {}:
    print('unreachable')
else:
    print('empty')
if {'x': False}:
    print('nonempty')
print({} or 'fallback', {'x': 0} and 'present')
)", "0 [] None\nTrue False True False\n0 3 True False\nempty\nnonempty\nfallback present\n");

    expect_output("insertion order and duplicate replacement", R"(d = {'b': 1, 'a': 2, 'b': 3, 'c': 4, 'a': 5}
print(d, len(d), d['a'], d['b'])
for key in d:
    print(key, d[key])
print([key for key in d], [*d], (*d,))
for key in {}:
    print('unreachable')
else:
    print('empty iteration')
)", "{'b': 3, 'a': 5, 'c': 4} 3 5 3\nb 3\na 5\nc 4\n"
    "['b', 'a', 'c'] ['b', 'a', 'c'] ('b', 'a', 'c')\nempty iteration\n");

    expect_output("equal numeric keys retain first key", R"(a = {True: 'first', 1: 'second', 1.0: 'last'}
b = {1: 'first', True: 'last'}
c = {1.0: 'first', 1: 'last'}
print(a, b, c)
print(len(a), a[True], a[1], a[1.0])
print({False: 1, 0: 2, 0.0: 3})
first = (True,)
second = (1,)
d = {first: 'old', second: 'new'}
for key in d:
    print(key is first, key is second, d[key])
)", "{True: 'last'} {1: 'last'} {1.0: 'last'}\n1 last last last\n"
    "{False: 3}\nTrue False new\n");

    expect_output("immutable keys and nested lookup", R"(d = {None: 'none', (): 'empty', ('a', (2,)): {'x': [7]}, -1: 'negative'}
print(d[None], d[()], d[('a', (2.0,))]['x'][0], d[-1])
print(('a', (2,)) in d, () in d, None in d, 'none' in d)
print({(True,): 'old', (1.0,): 'new'})
)", "none empty 7 negative\nTrue True True False\n{(True,): 'new'}\n");

    expect_output("equality ignores order and compares values structurally", R"(print({} == {}, {} != {'a': 1})
print({'a': 1, 'b': [2]} == {'b': [2.0], 'a': True})
print({True: 'x'} == {1.0: 'x'}, {(True,): 2} == {(1,): 2.0})
print({'a': 1} == {'b': 1}, {'a': 1} == {'a': 2})
print({'a': 1} == {'a': 1, 'b': 2}, {'a': 1} != {'a': 2})
print({} == [], {} == (), {'a': 1} == [('a', 1)])
print({'x': {'a': [1]}} == {'x': {'a': [1.0]}})
)", "True True\nTrue\nTrue True\nFalse False\nFalse True\nFalse False False\nTrue\n");

    expect_output("evaluation order includes overwritten values", R"(def mark(value):
    print(value)
    return value
d = {mark('b'): mark(1), mark('a'): mark(2), mark('b'): mark(3)}
print(d)
)", "b\n1\na\n2\nb\n3\n{'b': 3, 'a': 2}\n");

    expect_output("values retain aliases without creating cycles", R"(child = [1]
d = {'a': child, 'b': child}
alias = d
child += [2]
print(d, alias is d, d['a'] is child, d['a'] is d['b'])
print({'left': d, 'right': d})
d = {}
print(alias['a'], d)
)", "{'a': [1, 2], 'b': [1, 2]} True True True\n"
    "{'left': {'a': [1, 2], 'b': [1, 2]}, 'right': {'a': [1, 2], 'b': [1, 2]}}\n"
    "[1, 2] {}\n");

    expect_output("unpacking iterates over keys, not values", R"(d = {'b': 2, 'a': 1}
first, *rest = d
print(first, rest)
print(*d)
xs = []
xs += d
print(xs)
)", "b ['a']\nb a\n['b', 'a']\n");
    expect_output("mapping displays overwrite without moving or replacing keys", R"(first = (True,)
second = (1,)
d = {'before': 0, **{first: 'old', 'tail': 2}, **{second: 'new', 'last': 3}, 'tail': 4}
print(d)
for key in d:
    if key == first:
        print(key is first, key is second)
print({**{}}, {**{}, 'x': 1, **{}})
)", "{'before': 0, (True,): 'new', 'tail': 4, 'last': 3}\nTrue False\n{} {'x': 1}\n");

    expect_output("mapping displays make shallow copies and retain value aliases", R"(child = [1]
source = {'a': child, 'b': child}
alias = source
copy = {**source}
merged = {**source, 'extra': 3}
child += [2]
print(copy is source, alias is source, copy['a'] is child, copy['a'] is copy['b'])
print(source, copy, merged)
source = {}
print(copy, alias)
)", "False True True True\n"
    "{'a': [1, 2], 'b': [1, 2]} {'a': [1, 2], 'b': [1, 2]} {'a': [1, 2], 'b': [1, 2], 'extra': 3}\n"
    "{'a': [1, 2], 'b': [1, 2]} {'a': [1, 2], 'b': [1, 2]}\n");

    expect_output("mapping displays evaluate entries and operands left to right", R"(def mark(label, value):
    print(label)
    return value
d = {mark('key1', 'x'): mark('value1', 1), **mark('map1', {'x': 2, 'y': 3}), mark('key2', 'x'): mark('value2', 4), **mark('map2', {'y': 5})}
print(d)
)", "key1\nvalue1\nmap1\nkey2\nvalue2\nmap2\n{'x': 4, 'y': 5}\n");

    expect_error("mapping display rejects integer", "print({**1})\n", "mapping");
    expect_error("mapping display rejects None", "print({**None})\n", "mapping");
    expect_error("mapping display rejects string", "print({**'ab'})\n", "mapping");
    expect_error("mapping display rejects pair iterable",
                 "print({'a': 0, **[('b', 1)]})\n", "mapping");
    expect_error("mapping display rejects empty iterable after mapping",
                 "print({**{'a': 1}, **[]})\n", "mapping");

    expect_error("cycle through defaults of a dictionary key",
                 "xs = []\ndef f(a=xs): pass\nxs += [{f: 1}]\n", "cyclic");
    expect_error("list key", "print({[]: 1})\n", "unhashable");
    expect_error("dictionary key", "print({{}: 1})\n", "unhashable");
    expect_error("tuple containing list key", "print({(1, []): 1})\n", "unhashable");
    expect_error("deep tuple containing dictionary key",
                 "print({(1, (2, {})): 1})\n", "unhashable");
    expect_error("unhashable lookup", "print({}[[]])\n", "unhashable");
    expect_error("nested unhashable lookup", "print({}[((), ([],))])\n", "unhashable");
    expect_error("unhashable membership", "print([] in {})\n", "unhashable");
    expect_error("unhashable negated membership", "print({} not in {'a': 1})\n", "unhashable");
    expect_error("nested unhashable membership", "print((1, ({},)) in {})\n", "unhashable");
    expect_error("missing key", "print({'a': 1}['b'])\n", "key not found");
    expect_error("missing integer is not positional index", "print({'a': 1}[0])\n", "key not found");
    expect_error("missing tuple key", "print({}[(1,)])\n", "key not found");
    expect_error("cycle through dictionary value",
                 "a = []\nd = {'x': a}\na += [d]\n", "cyclic");
    expect_error("cycle through nested dictionary and tuple",
                 "a = []\nd = {'x': {'y': (a,)}}\na += [(d,)]\n", "cyclic");

    if (failures != 0)
        std::cerr << failures << " dictionary check(s) failed\n";
    return failures ? 1 : 0;
}
