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
                  std::string_view diagnostic,
                  std::string_view expected_output = {}) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
    } catch (std::runtime_error const& error) {
        if (std::string_view{error.what()}.find(diagnostic) != std::string_view::npos &&
            output.str() == expected_output)
            return;
        std::cerr << label << ": expected diagnostic containing '" << diagnostic
                  << "' and output:\n" << expected_output
                  << "actual diagnostic: " << error.what()
                  << "\nactual output:\n" << output.str() << '\n';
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
    expect_output("ordinary dict comprehensions and empty results", R"(print({x: x * x for x in [3, 1, 2]})
print({x: x + 1 for x in range(3)})
print({missing: missing for x in []})
print({missing: missing for x in [1] if False})
)", "{3: 9, 1: 1, 2: 4}\n{0: 1, 1: 2, 2: 3}\n{}\n{}\n");

    expect_output("ordinary duplicate keys preserve insertion order", R"(print({x % 2: x for x in [1, 2, 3, 4]})
print({x: x for x in [True, 1, 1.0, False, 0]})
first = (True,)
second = (1,)
d = {key: value for key, value in [(first, 'old'), (second, 'new')]}
print(d)
for key in d:
    print(key is first, key is second)
)", "{1: 3, 0: 4}\n{True: 1.0, False: 0}\n{(True,): 'new'}\nTrue False\n");

    expect_output("ordinary evaluation order is filter then key then value", R"(def mark(label, value):
    print(label, value)
    return value
d = {mark('key', x % 2): mark('value', x) for x in [1, 2, 3] if mark('filter', x)}
print(d)
)", "filter 1\nkey 1\nvalue 1\nfilter 2\nkey 0\nvalue 2\n"
    "filter 3\nkey 1\nvalue 3\n{1: 3, 0: 2}\n");

    expect_output("dependent clauses filters and nested dict comprehensions", R"(print({x * 10 + y: x + y for x in range(4) if x > 1 for y in range(x) if y != 1})
print({x: {y: x + y for y in range(x)} for x in range(3)})
print({x: x if x > 1 else 0 for x in range(3)})
print({missing: missing for x in [1] if False for y in missing})
)", "{20: 2, 30: 3, 32: 5}\n{0: {}, 1: {0: 1}, 2: {0: 2, 1: 3}}\n"
    "{0: 0, 1: 0, 2: 2}\n{}\n");

    expect_output("PEP 798 mapping comprehensions merge in source order", R"(groups = [{'b': 1, 'a': 2}, {}, {'b': 3, 'c': 4}, {'a': 5}]
print({**part for part in groups})
print({**missing for part in []})
print({**missing for part in [1] if False})
print({**part for part in groups if len(part) > 1})
print({**{x: x + 10} for x in range(3)})
)", "{'b': 3, 'a': 5, 'c': 4}\n{}\n{}\n{'b': 3, 'a': 2, 'c': 4}\n"
    "{0: 10, 1: 11, 2: 12}\n");

    expect_output("PEP 798 unparenthesized conditional operand", R"(print({**{'even': x} if x % 2 == 0 else {'odd': x} for x in range(4)})
print({**{'yes': x} if x else {'no': x} for x in [0, 1, 2] if x < 2})
print({**{'first': x} if x == 1 else {'second': x} if x == 2 else {'last': x} for x in [1, 2, 3]})
print({**missing if False else {'ok': x} for x in [7]})
)", "{'even': 2, 'odd': 3}\n{'no': 0, 'yes': 1}\n"
    "{'first': 1, 'second': 2, 'last': 3}\n{'ok': 7}\n");

    expect_output("PEP 798 evaluates mappings once after each filter", R"(def mark(label, value):
    print(label, value)
    return value
def mapping(x):
    print('mapping', x)
    return {x % 2: x}
print({**mapping(x) for x in [1, 2, 3] if mark('filter', x != 2)})
)", "filter True\nmapping 1\nfilter False\nfilter True\nmapping 3\n{1: 3}\n");

    expect_output("PEP 798 dependent unpacking targets and nested results", R"(rows = [(1, [{'a': 1}, {'b': 2}]), (2, [{'a': 3}, {'c': 4}])]
print({**part for tag, parts in rows for part in parts if tag > 0 if 'c' not in part})
print({**{x: {y: x + y for y in range(x)}} for x in [1, 2]})
print({**{tag: rest} for tag, *rest in [(1, 2, 3), (4,)]})
)", "{'a': 3, 'b': 2}\n{1: {0: 1}, 2: {0: 2, 1: 3}}\n{1: [2, 3], 4: []}\n");

    expect_output("PEP 798 replacement keeps the original equal key object", R"(first = (True,)
second = (1,)
left = {'before': 0, first: 'old', 'tail': 2}
right = {second: 'new', 'last': 3}
d = {**part for part in [left, right]}
print(d)
for key in d:
    if key == first:
        print(key is first, key is second)
print({**part for part in [{True: 1}, {1: 2}, {1.0: 3}]})
)", "{'before': 0, (True,): 'new', 'tail': 2, 'last': 3}\nTrue False\n{True: 3}\n");

    expect_output("both forms preserve value aliases and make fresh dictionaries", R"(child = [1]
source = {'a': child, 'b': child}
ordinary = {key: source[key] for key in source}
merged = {**part for part in [source]}
child += [2]
print(ordinary, merged)
print(ordinary is source, merged is source, ordinary is merged)
print(ordinary['a'] is child, merged['a'] is child, merged['a'] is merged['b'])
print({x: child for x in []} is {x: child for x in []})
print({**part for part in []} is {**part for part in []})
)", "{'a': [1, 2], 'b': [1, 2]} {'a': [1, 2], 'b': [1, 2]}\n"
    "False False False\nTrue True True\nFalse\nFalse\n");

    expect_output("outer iterable and isolated comprehension bindings", R"(x = 99
y = 88
parts = [{'a': 1}, {'b': 2}]
print({x: y for x in [1, 2] for y in [3, 4]})
print(x, y)
print({**parts for parts in parts})
print(parts)
print({x: x for x in []}, x)
def collect(x, offset):
    print({x: x + offset for x in x})
    print(x)
    return {**x for x in [{'z': offset}]}
print(collect([2, 4], 10))
)", "{1: 4, 2: 4}\n99 88\n{'a': 1, 'b': 2}\n[{'a': 1}, {'b': 2}]\n"
    "{} 99\n{2: 12, 4: 14}\n[2, 4]\n{'z': 10}\n");

    expect_error("ordinary list key", "print({x: 1 for x in [[]]})\n", "unhashable");
    expect_error("ordinary dictionary key", "print({x: 1 for x in [{}]})\n", "unhashable");
    expect_error("ordinary nested unhashable tuple key",
                 "print({x: 1 for x in [(1, ([],))]})\n", "unhashable");
    expect_error("value is evaluated before key hash validation", R"(def value():
    print('value')
    return 1
print({x: value() for x in [[]]})
)", "unhashable", "value\n");
    expect_error("mapping operand integer", "print({**x for x in [1]})\n", "mapping");
    expect_error("mapping operand None", "print({**x for x in [None]})\n", "mapping");
    expect_error("mapping operand string", "print({**x for x in ['ab']})\n", "mapping");
    expect_error("pair iterable is not a mapping",
                 "print({**x for x in [[('a', 1)]]})\n", "mapping");
    expect_error("empty iterable is not a mapping",
                 "print({**x for x in [{} , []]})\n", "mapping");
    expect_error("conditional mapping operand is checked",
                 "print({**{} if x else [] for x in [0]})\n", "mapping");
    expect_error("mapping failure stops before the next operand", R"(def operand(x):
    print(x)
    return {'ok': 1} if x == 1 else x
print({**operand(x) for x in [1, 2, 3]})
)", "mapping", "1\n2\n");
    expect_error("ordinary target does not leak",
                 "d = {item: item for item in [1]}\nprint(item)\n", "item");
    expect_error("mapping target does not leak",
                 "d = {**part for part in [{'a': 1}]}\nprint(part)\n", "part");
    expect_error("later ordinary target is local before its clause",
                 "y = 9\nprint({x: y for x in [1] if y for y in [2]})\n", "unbound");
    expect_error("later mapping target is local before its clause",
                 "part = {'a': 1}\nprint({**part for x in [1] if part for part in [{}]})\n", "unbound");

    if (failures != 0)
        std::cerr << failures << " dict comprehension check(s) failed\n";
    return failures ? 1 : 0;
}
