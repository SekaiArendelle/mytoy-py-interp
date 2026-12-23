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

void expect_error(std::string_view label, std::string_view source) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
    } catch (std::runtime_error const& error) {
        if (!std::string_view{error.what()}.empty())
            return;
        std::cerr << label << ": empty diagnostic\n";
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
    expect_output("empty and sequence inputs", R"(print(list(), tuple())
print(list([]), list(()), tuple([]), tuple(()))
print(list([1, 2]), list((3,)), tuple([4]), tuple((5, 6)))
print(list(''), tuple(''), list('ab'), tuple('ab'))
a = list()
b = list()
print(a is not b, a == b)
)", "[] ()\n[] [] () ()\n[1, 2] [3] (4,) (5, 6)\n"
    "[] () ['a', 'b'] ('a', 'b')\nTrue True\n");

    expect_output("fresh outer lists and shallow shared elements", R"(child = [1]
source = [child]
copy = list(source)
from_tuple = list((child,))
packed = tuple(source)
print(copy == source, copy is source, from_tuple is source)
print(copy[0] is child, from_tuple[0] is child, packed[0] is child)
child += [2]
print(source, copy, from_tuple, packed)
copy += [3]
source += [4]
print(source, copy, from_tuple, packed)
)", "True False False\nTrue True True\n"
    "[[1, 2]] [[1, 2]] [[1, 2]] ([1, 2],)\n"
    "[[1, 2], 4] [[1, 2], 3] [[1, 2]] ([1, 2],)\n");

    expect_output("tuple conversion preserves tuple identity", R"(child = []
t = (child, 7)
converted = tuple(t)
print(converted is t, tuple(converted) is t)
print(converted[0] is child, list(t) is not t)
empty = ()
print(tuple(empty) is empty)
source = [child]
a = tuple(source)
b = tuple(source)
print(a == b, a is not b, a[0] is b[0])
source += [8]
print(a, b, source)
)", "True True\nTrue True\nTrue\nTrue True True\n([],) ([],) [[], 8]\n");

    expect_output("dictionaries yield keys in insertion order", R"(mapping = {'b': 2, 'a': 1, 7: 0}
print(list(mapping), tuple(mapping))
print(list({}), tuple({}))
key = ('key',)
items = {key: 9}
print(list(items)[0] is key, tuple(items)[0] is key)
)", "['b', 'a', 7] ('b', 'a', 7)\n[] ()\nTrue True\n");

    expect_output("Unicode iteration uses code points",
        "s = 'A\xc3\xa9\xf0\x9f\x98\x80'\n"
        "print(list(s), tuple(s))\n"
        "print(len(list(s)), len(tuple(s)))\n"
        "print(list(s)[1] == s[1], tuple(s)[2] == s[2])\n",
        "['A', '\xc3\xa9', '\xf0\x9f\x98\x80'] ('A', '\xc3\xa9', '\xf0\x9f\x98\x80')\n"
        "3 3\nTrue True\n");

    expect_output("range inputs", R"(print(list(range(4)), tuple(range(4)))
print(list(range(5, -2, -2)), tuple(range(5, -2, -2)))
print(list(range(2, 2)), tuple(range(0)))
print(list(range(1, 7, 2)), tuple(range(1, 7, 2)))
)", "[0, 1, 2, 3] (0, 1, 2, 3)\n[5, 3, 1, -1] (5, 3, 1, -1)\n"
    "[] ()\n[1, 3, 5] (1, 3, 5)\n");

    expect_output("builtin aliases identity repr and shadowing", R"(make_list = list
make_tuple = tuple
print(list, tuple)
print(make_list is list, make_tuple is tuple, list is not tuple)
print([list, tuple])
def echo(value):
    return value
print(echo(list) is list, echo(tuple) is tuple)
def local(list, tuple):
    print(list, tuple)
local(10, 20)
print(make_list is list, make_tuple is tuple)
list = 11
tuple = 22
print(list, tuple, make_list((1, 2)), make_tuple([3]))
print(make_list, make_tuple)
)", "<class 'list'> <class 'tuple'>\nTrue True True\n"
    "[<class 'list'>, <class 'tuple'>]\nTrue True\n10 20\nTrue True\n"
    "11 22 [1, 2] (3,)\n<class 'list'> <class 'tuple'>\n");

    expect_output("unpacked constructor calls", R"(print(list(*()), tuple(*()))
print(list(*[(1, 2)]), tuple(*[[3, 4]]))
print(list(**{}), tuple(**{}))
)", "[] ()\n[1, 2] (3, 4)\n[] ()\n");

    expect_error("list rejects two arguments", "list([], [])\n");
    expect_error("tuple rejects two arguments", "tuple((), ())\n");
    expect_error("list rejects unpacked excess arguments", "list(*[[], []])\n");
    expect_error("tuple rejects unpacked excess arguments", "tuple(*[(), ()])\n");
    expect_error("list positional-only iterable", "list(iterable=[])\n");
    expect_error("tuple positional-only iterable", "tuple(iterable=[])\n");
    expect_error("list rejects unknown keyword", "list([], extra=1)\n");
    expect_error("tuple rejects unknown keyword", "tuple((), extra=1)\n");
    expect_error("list rejects mapping keyword", "list(**{'iterable': []})\n");
    expect_error("tuple rejects mapping keyword", "tuple(**{'iterable': []})\n");
    expect_error("oversized list range", "list(range(1000001))\n");
    expect_error("oversized descending tuple range", "tuple(range(0, -1000001, -1))\n");
    expect_error("list rejects integer", "list(1)\n");
    expect_error("tuple rejects integer", "tuple(1)\n");
    expect_error("list rejects None", "list(None)\n");
    expect_error("tuple rejects None", "tuple(None)\n");
    expect_error("list rejects boolean", "list(False)\n");
    expect_error("tuple rejects float", "tuple(1.5)\n");
    expect_error("aliased list validates arity", "make = list\nmake([], [])\n");
    expect_error("aliased tuple validates keywords", "make = tuple\nmake(iterable=[])\n");

    if (failures != 0)
        std::cerr << failures << " sequence constructor check(s) failed\n";
    return failures ? 1 : 0;
}
