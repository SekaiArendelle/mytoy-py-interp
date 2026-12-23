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
                  std::string_view expected = {}) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
    } catch (std::runtime_error const& error) {
        auto const message = std::string_view{error.what()};
        if (!message.empty() && message.find(expected) != std::string_view::npos)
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
    expect_output("empty inputs and fresh identity", R"(print(dict(), dict({}), dict([]), dict(()))
print(dict(''), dict(range(0)))
a = dict()
b = dict()
print(a == b, a is b)
print(dict(*()), dict(**{}), dict(*[{}]))
)", "{} {} {} {}\n{} {}\nTrue False\n{} {} {}\n");

    expect_output("mapping copy preserves keys and shallow values", R"(child = [1]
key = ('key',)
source = {key: child, 'tail': child}
copy = dict(source)
print(copy, copy == source, copy is source)
print(list(copy)[0] is key, copy[key] is child, copy['tail'] is child)
child += [2]
copy['new'] = 3
print(source, copy)
)", "{('key',): [1], 'tail': [1]} True False\nTrue True True\n"
    "{('key',): [1, 2], 'tail': [1, 2]} {('key',): [1, 2], 'tail': [1, 2], 'new': 3}\n");

    expect_output("iterable pairs and replacement order", R"(print(dict([('b', 1), ['a', 2], ('b', 3)]))
print(dict((('x', 4), ['y', 5])))
print(dict(['ab', 'cd']))
print(dict([range(2)]))
print(dict([('key', value) for value in range(3)]))
print(dict([(True, 'old'), (1, 'new'), (1.0, 'last')]))
child = []
key = ('key',)
d = dict([(key, child)])
print(list(d)[0] is key, d[key] is child)
)", "{'b': 3, 'a': 2}\n{'x': 4, 'y': 5}\n{'a': 'b', 'c': 'd'}\n"
    "{0: 1}\n{'key': 2}\n{True: 'last'}\nTrue True\n");

    expect_output("keyword overlay keeps existing positions", R"(source = {'b': 1, 'a': 2}
print(dict(source, b=3, c=4))
print(source)
print(dict([('b', 1), ('a', 2)], b=3, c=4))
print(dict(z=1, a=2))
print(dict(**{'not-an-identifier': 3, '': 4}))
print(dict({'a': 1}, **{'a': 2}, b=3))
print(dict(mapping=1, iterable=2))
)", "{'b': 3, 'a': 2, 'c': 4}\n{'b': 1, 'a': 2}\n"
    "{'b': 3, 'a': 2, 'c': 4}\n{'z': 1, 'a': 2}\n"
    "{'not-an-identifier': 3, '': 4}\n{'a': 2, 'b': 3}\n"
    "{'mapping': 1, 'iterable': 2}\n");

    expect_output("builtin aliases identity repr and shadowing", R"(make = dict
print(dict, [dict], make is dict, dict is list)
def echo(value):
    return value
print(echo(dict) is dict)
def local(dict):
    print(dict)
local(7)
dict = 9
print(dict, make, make(a=1), make([('b', 2)]))
)", "<class 'dict'> [<class 'dict'>] True False\nTrue\n7\n"
    "9 <class 'dict'> {'a': 1} {'b': 2}\n");

    expect_error("huge lazy row", "dict([range(9223372036854775807)])\n", "exactly two");
    expect_error("empty pair", "dict([()])\n");
    expect_error("short pair", "dict([('a',)])\n");
    expect_error("long pair", "dict([('a', 1, 2)])\n");
    expect_error("bad later pair", "dict([('a', 1), []])\n");
    expect_error("short string pair", "dict(['a'])\n");
    expect_error("long string pair", "dict(['abc'])\n");
    expect_error("noniterable pair", "dict([1])\n");
    expect_error("noniterable argument", "dict(1)\n");
    expect_error("None argument", "dict(None)\n");
    expect_error("list key", "dict([([], 1)])\n", "unhashable");
    expect_error("mapping key", "dict([({}, 1)])\n", "unhashable");
    expect_error("nested unhashable key", "dict([((1, []), 2)])\n", "unhashable");
    expect_error("two positional arguments", "dict({}, {})\n");
    expect_error("unpacked excess arguments", "dict(*[[], []])\n");
    expect_error("alias arity", "make = dict\nmake({}, {}, a=1)\n");
    expect_error("repeated explicit keyword", "dict(a=1, a=2)\n");
    expect_error("mapping duplicates keyword", "dict(a=1, **{'a': 2})\n", "multiple values");
    expect_error("keyword duplicates mapping", "dict(**{'a': 1}, a=2)\n", "multiple values");
    expect_error("duplicate across mappings", "dict(**{'a': 1}, **{'a': 2})\n", "multiple values");
    expect_error("nonstring keyword", "dict(**{1: 2})\n", "keywords must be strings");

    if (failures != 0)
        std::cerr << failures << " dict constructor check(s) failed\n";
    return failures ? 1 : 0;
}
