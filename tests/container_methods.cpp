#include "mytoy/runtime.hpp"
#include "../src/interpreter.hpp"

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
    expect_output("iteration protocol bound methods", R"(a = [1, 2]
make = a.__iter__
i = make()
pull = i.__next__
print(callable(make), callable(pull), i.__iter__() is i, i is make())
print(pull(), next(i), next(make()))
a.append(3)
i = None
a = None
print(pull(), list(make()), list(iter(pull, 0)))
)", "True True True False\n1 2 1\n3 [1, 2, 3] []\n");
    expect_output("protocol supported iterables", R"(d = {'a': 1}
for a in ['猫', (1,), range(1), {1}, d, d.keys(), d.items(), d.values()]:
    print(list(a.__iter__()) == list(a))
for i in [enumerate('a'), zip('a'), map(len, ['a']), filter(None, 'a'), reversed('a'), iter([0, 1].pop, 0)]:
    print(i.__iter__() is i, i.__next__(), next(i, None))
)", "True\nTrue\nTrue\nTrue\nTrue\nTrue\nTrue\nTrue\nTrue (0, 'a') None\nTrue ('a',) None\nTrue 1 None\nTrue a None\nTrue a None\nTrue 1 None\n");
    expect_output("bound next sentinel", "i = iter([1, 0, 2])\nprint(list(iter(i.__next__, 0)), i.__next__())\n", "[1] 2\n");
    expect_output("protocol saved method exhaustion and keys", R"(a = []
i = iter(a)
pull = i.__next__
print(list(iter(pull, None)))
a.append(1)
print(list(iter(pull, None)), next(i, 'done'))
d = {pull: 1, i.__iter__: 2}
print(d[i.__next__], d[i.__iter__], pull == iter(a).__next__)
)", "[]\n[] done\n1 2 False\n");
    expect_error("protocol exhaustion", "iter([]).__next__()\n", "StopIteration");
    expect_error("protocol mutation", "d = {}\nf = iter(d).__next__\nd[0] = 1\nf()\n", "changed size");
    expect_error("protocol next default forbidden", "iter([]).__next__(0)\n", "expects no arguments");
    expect_error("protocol iter args", "[].__iter__(1)\n", "expects no arguments");
    expect_error("protocol next keywords", "iter([]).__next__(default=0)\n", "keyword");
    expect_error("protocol noniterator", "[].__next__\n", "no attribute");
    expect_error("protocol noniterable", "None.__iter__\n", "no attribute");
    expect_error("protocol iter cycle", "a = []\na.append(a.__iter__)\n", "cyclic lists");
    expect_error("protocol next cycle", "a = []\na.append(iter(a).__next__)\n", "cyclic lists");
    expect_output("filter identity and truth", R"(a = [2]
f = filter(None, [0, False, '', [], (), {}, None, a, 3, 'ok'])
print(filter, callable(filter), f, iter(f) is f, next(f) is a)
print(list(f), next(f, 'end'))
print(list(filter(bool, [0.0, -1, 2])), list(filter(len, ['', '猫'])))
print(list(filter(42, [])))
)", "<class 'filter'> True <filter object> True True\n[3, 'ok'] end\n[-1, 2] ['猫']\n[]\n");
    expect_output("filter lazy closure and shared progress", R"(calls = []
def make(i, n):
    def keep(x):
        calls.append(x)
        return x % n
    return filter(keep, i)
i = iter(range(6))
f = make(i, 2)
print(calls)
print(next(f), calls, next(i))
print(list(f), calls)
print(list(zip(filter(None, range(9223372036854775807)), 'ab')))
print(list(enumerate(filter(None, map(len, ['', 'hi', 'a'])))))
)", "[]\n1 [0, 1] 2\n[3, 5] [0, 1, 3, 4, 5]\n[(1, 'a'), (2, 'b')]\n[(0, 2), (1, 1)]\n");
    expect_output("filter reentry, mutation and StopIteration", R"(def keep(x):
    if x == 1:
        return next(f)
    return x
f = filter(keep, [1, 2, 3])
print(list(f))
i = iter([1])
f = filter(next, [iter([]), i])
print(next(f, None), next(f) is i)
a = [1, 0, 2]
f = filter(None, a)
print(next(f))
a.append(3)
print(list(f))
)", "[1, 3]\nNone True\n1\n[2, 3]\n");
    expect_output("filter depth", "f = [1]\nfor i in range(128):\n    f = filter(None, f)\nprint(next(f))\n", "1\n");
    expect_error("filter depth limit", "f = [1]\nfor i in range(129):\n    f = filter(None, f)\n", "nesting too deep");
    expect_output("filter counts accepted rows only", "print(list(filter(None, [0] * 1000000 + [7])))\n", "[7]\n");
    expect_error("filter accepted row limit", "list(filter(None, range(1, 1000002)))\n", "too many iterator rows");
    expect_error("filter missing", "filter(None)\n", "exactly two");
    expect_error("filter extra", "filter(None, [], [])\n", "exactly two");
    expect_error("filter keyword", "filter(None, iterable=[])\n", "keyword");
    expect_error("filter invalid input", "filter(None, 0)\n", "not iterable");
    expect_error("filter deferred callback", "next(filter(0, [1]), None)\n", "not callable");
    expect_error("filter predicate error", "next(filter(len, [0]), False)\n", "len");
    expect_error("filter input mutation", "s = {1}\nf = filter(None, s)\ns.add(2)\nnext(f, None)\n", "set changed size");
    expect_error("filter predicate cycle", "a = []\na.append(filter(a.append, []))\n", "cyclic lists");
    expect_error("filter input cycle", "a = []\na.append(filter(None, a))\n", "cyclic lists");
    expect_error("filter recursion", "def keep(x):\n    return next(f)\nf = filter(keep, range(100))\nnext(f)\n", "recursion depth");
    expect_output("map lazy callbacks and alias progress", R"(calls = []
def square(x):
    calls.append(x)
    return x * x
f = map
m = f(square, range(1, 4))
print(f, callable(f), m, iter(m) is m, calls)
print(next(m), calls)
print(list(m), calls, next(m, 'done'))
print(list(map(len, ['猫', 'abc'])), list(map(None, [])))
a = []
print(list(map(a.append, 'ab')), a)
)", "<class 'map'> True <map object> True []\n1 [1]\n[4, 9] [1, 2, 3] done\n[1, 3] []\n[None, None] ['a', 'b']\n");
    expect_output("map multi inputs, aliases, strict and nesting", R"(def pair(x, y):
    return (x, y)
i = iter(range(6))
print(list(map(pair, i, i, **{'strict': 1})))
print(dict(map(pair, 'ab', range(9223372036854775807))))
print(list(enumerate(map(len, zip('ab', 'cd')))))
print(list(map(pow, [2, 3], [3, 2], strict=True)))
a = iter(range(4))
print(list(map(pair, a, 'x', strict=[])), next(a))
)", "[(0, 1), (2, 3), (4, 5)]\n{'a': 0, 'b': 1}\n[(0, 2), (1, 2)]\n[8, 9]\n[(0, 'x')] 2\n");
    expect_output("map closure and callback StopIteration", R"(def make(n):
    def add(x):
        return x + n
    return map(add, range(3))
print(list(make(4)))
m = map(next, [iter([]), iter([7])])
print(next(m, None), next(m), next(m, None))
)", "[4, 5, 6]\nNone 7 None\n");
    expect_output("map callback reentry and live growth", R"(def pull(x):
    if x == 1:
        return next(m) + 10
    return x
m = map(pull, [1, 2, 3])
print(list(m))
a = [0]
def grow(x, y):
    if x < 3:
        a.append(x + 1)
    return y
print(list(map(grow, range(1000001), a)))
)", "[12, 3]\n[0, 1, 2, 3]\n");
    expect_error("map positional only", "map(function=len, iterable=[])\n", "unexpected keyword");
    expect_error("map missing input", "map(len)\n", "at least two");
    expect_error("map keyword", "map(len, [], other=1)\n", "unexpected keyword");
    expect_error("map invalid iterable", "map(len, [], 1)\n", "not iterable");
    expect_error("map invalid callback", "next(map(None, [1]), 0)\n", "not callable");
    expect_error("map callback error", "next(map(len, [1]), 0)\n", "len");
    expect_error("map shorter", "list(map(pow, [2, 3], [2], strict=True))\n", "map() argument 2 is shorter than argument 1");
    expect_error("map longer", "next(map(pow, [], [], [1], strict=True), 0)\n", "map() argument 3 is longer than arguments 1-2");
    expect_error("map strict mutation", "d = {}\nm = map(pow, [], d, strict=True)\nd[1] = 1\nnext(m, 0)\n", "changed size");
    expect_error("map callback cycle", "a = []\na.append(map(a.append, []))\n", "cyclic lists");
    expect_error("map source cycle", "a = []\na.append(map(len, a))\n", "cyclic lists");
    expect_error("map materialization", "list(map(str, range(1000001)))\n", "range too large");
    expect_error("map nested bound", "list(zip(map(len, zip(range(1000001)))))\n", "range too large");
    expect_error("map recursion", "def f(x):\n    return next(m)\nm = map(f, range(100))\nnext(m)\n", "recursion depth");
    expect_output("reversed sequences and shared progress", R"(f = reversed
r = f('a猫🙂')
print(f, callable(f), iter(r) is r, next(r), list(r), next(r, None))
print(tuple(f((1, 2, 3))), list(f('')), list(f([])), list(f(range(2, 2))))
print(list(zip(reversed('a猫'), reversed(range(2)))))
print(list(enumerate(reversed(range(8, -2, -3)))))
)", "<class 'reversed'> True True 🙂 ['猫', 'a'] None\n(3, 2, 1) [] [] []\n[('猫', 1), ('a', 0)]\n[(0, -1), (1, 2), (2, 5), (3, 8)]\n");
    expect_output("reversed live list slots and permanent exhaustion", R"(a = [1, 2]
r = reversed(a)
a.append(3)
a[1] = 4
print(next(r), list(r))
r = reversed(a)
a.pop()
print(next(r, None))
a.append(5)
print(list(r))
b = []
print(next(reversed([b])) is b)
)", "4 [1]\nNone\n[]\nTrue\n");
    expect_output("reversed dictionary insertion order and live values", R"(d = {'x': 1, 'y': 2, 'z': 3}
del d['y']
r = reversed(d.items())
d['x'] = 4
print(list(reversed(d)), list(reversed(d.keys())), list(reversed(d.values())), list(r))
)", "['z', 'x'] ['z', 'x'] [3, 4] [('z', 3), ('x', 4)]\n");
    expect_output("reversed range extremes", R"(lo = -9223372036854775808
hi = 9223372036854775807
r = reversed(range(lo, hi))
print(next(r), next(r))
print(list(reversed(range(hi, lo, lo))))
)", "9223372036854775806 9223372036854775805\n[-1, 9223372036854775807]\n");
    expect_output("reversed zip remaining lengths and shared cursor", R"(r = reversed('猫ab🙂')
print(next(r), list(zip(r, range(1000001))))
r = reversed(range(6))
print(list(zip(r, r, strict=True)))
a = [1, 2]
r = reversed(a)
a.append(3)
print(list(zip(r, range(1000001))))
r = reversed(a)
a.pop()
print(list(zip(r, range(1000001))))
)", "🙂 [('b', 0), ('a', 1), ('猫', 2)]\n[(5, 4), (3, 2), (1, 0)]\n[(2, 0), (1, 1)]\n[]\n");
    expect_output("reverse method saved receiver and independent cursors", R"(a = [1, 2]
make = a.__reversed__
a.append(3)
r = make()
a[2] = 9
a.append(4)
a = None
print(callable(make), r.__iter__() is r, r.__next__(), list(r))
print(list(make()), make() is make())
print(list(range(8, 0, -3).__reversed__()), list(range(0).__reversed__()))
)", "True True 9 [2, 1]\n[4, 9, 2, 1] False\n[2, 5, 8] []\n");
    expect_output("reverse method dictionary and live views", R"(d = {'a': 1, 'b': 2}
f = d.items().__reversed__
d['c'] = 3
r = f()
d['c'] = 4
print(list(d.__reversed__()), list(d.keys().__reversed__()))
print(list(d.values().__reversed__()), list(r))
print(list(reversed('猫🙂')), list(reversed((1, 2))))
)", "['c', 'b', 'a'] ['c', 'b', 'a']\n[4, 2, 1] [('c', 4), ('b', 2), ('a', 1)]\n['🙂', '猫'] [2, 1]\n");
    expect_error("reverse method mutation", "d = {1: 2}\nr = d.values().__reversed__()\nd[2] = 3\nnext(r, None)\n", "changed size");
    expect_error("reverse method args", "[].__reversed__(1)\n", "expects no arguments");
    expect_error("reverse method keyword", "range(1).__reversed__(x=1)\n", "keyword");
    expect_error("reverse method string fallback", "'abc'.__reversed__\n", "no attribute");
    expect_error("reverse method tuple fallback", "().__reversed__\n", "no attribute");
    expect_error("reverse method set", "{1}.__reversed__\n", "no attribute");
    expect_error("reverse method iterator", "iter([]).__reversed__\n", "no attribute");
    expect_error("reverse method cycle", "a = []\na.append(a.__reversed__)\n", "cyclic lists");
    expect_error("reverse method view cycle", "d = {}\nf = d.items().__reversed__\nd[0] = f\n", "cyclic dictionaries");
    expect_error("reverse method limit", "list(range(1000001).__reversed__())\n", "range too large");
    expect_error("reversed no arg", "reversed()\n", "one argument");
    expect_error("reversed extra", "reversed([], [])\n", "one argument");
    expect_error("reversed keyword", "reversed(object=[])\n", "keyword");
    expect_error("reversed set", "reversed({1})\n", "not reversible");
    expect_error("reversed iterator", "reversed(iter([1]))\n", "not reversible");
    expect_error("reversed cycle", "a = []\na.append(reversed(a))\n", "cyclic lists");
    expect_error("reversed dict mutation", "d = {}\nr = reversed(d)\nd[1] = 2\nnext(r, 0)\n", "changed size");
    expect_error("reversed view mutation", "d = {1: 0}\nr = reversed(d.keys())\ndel d[1]\nd[2] = 0\nnext(r)\n", "keys changed");
    expect_error("reversed range limit", "list(reversed(range(1000001)))\n", "range too large");
    expect_output("zip signatures and tuple rows", R"(f = zip
z = f('a猫', [1, 2], strict=True)
print(f, callable(f), f is zip, z, iter(z) is z)
print(next(z), list(z), next(z, 'end'), list(zip()), tuple(zip('xy')))
print(list(zip(*[(1, 2), (3, 4)], **{'strict': 1})), dict(zip('ab', range(5))))
print(list(zip([], [], strict=True)), list(zip(range(9223372036854775807), 'x')))
)", "<class 'zip'> True True <zip object> True\n('a', 1) [('猫', 2)] end [] (('x',), ('y',))\n[(1, 3), (2, 4)] {'a': 0, 'b': 1}\n[] [(0, 'x')]\n");
    expect_output("zip left to right, repeat input and exhaustion", R"(a = iter(range(5))
b = iter(range(5))
z = zip(a, [0], b, strict=[])
print(list(z), next(z, None), next(a), next(b))
i = iter(range(5))
print(list(zip(i, i)), list(i))
i = iter(range(4))
print(list(zip(*[i] * 2, strict=True)))
a = []
z = zip(a, 'ab')
a.append(1)
print(next(z), next(z, 0))
a.append(2)
print(list(z))
)", "[(0, 0, 0)] None 3 1\n[(0, 1), (2, 3)] []\n[(0, 1), (2, 3)]\n(1, 'a') 0\n[]\n");
    expect_output("zip nested aliases and deferred strict checks", R"(a = []
z = zip([a, a], 'ab')
p = next(z)
q = next(z)
print(p is q, p[0] is a, q[0] is a)
print(next(zip('ab', [1], strict=True)))
print(list(enumerate(zip(range(3), 'abc'))))
i = iter(range(6))
z = zip(enumerate(i), i, strict=True)
print(list(z))
)", "False True True\n('a', 1)\n[(0, (0, 'a')), (1, (1, 'b')), (2, (2, 'c'))]\n[((0, 0), 1), ((1, 2), 3), ((2, 4), 5)]\n");
    expect_error("zip keyword", "zip([], other=1)\n", "unexpected keyword");
    expect_error("zip validates immediately", "zip([], 1)\n", "not iterable");
    expect_error("zip shorter", "list(zip('ab', 'x', strict=True))\n", "argument 2 is shorter than argument 1");
    expect_error("zip longer", "next(zip([], 'x', strict=1), None)\n", "argument 2 is longer than argument 1");
    expect_error("zip third shorter", "list(zip('ab', 'ab', 'x', strict=True))\n", "argument 3 is shorter than arguments 1-2");
    expect_error("zip third longer", "list(zip('a', 'a', 'xy', strict=True))\n", "argument 3 is longer than arguments 1-2");
    expect_error("zip strict mutation", "d = {}\nz = zip([], d, strict=True)\nd[1] = 2\nnext(z, 0)\n", "changed size");
    expect_error("zip cycle", "a = []\na.append(enumerate(zip([], iter(a))))\n", "cyclic lists");
    expect_output("zip depth boundary", R"(e = [0]
for x in range(64):
    e = enumerate(zip(e))
print(next(e)[0], next(e, None))
)", "0 None\n");
    expect_error("zip mixed limit", "list(zip(range(1000001), 'x' * 1000001))\n", "range too large");
    expect_error("zip odd shared strict", "i = iter(range(5))\nlist(zip(i, i, strict=True))\n", "argument 2 is shorter");
    expect_error("zip depth", "e = []\nfor x in range(64):\n    e = enumerate(zip(e))\nzip(e)\n", "nesting too deep");
    expect_error("zip range bound", "list(zip(range(1000001)))\n", "range too large");
    expect_error("zip dict range bound", "i = iter(range(2000002))\ndict(zip(i, i))\n", "range too large");
    expect_error("zip nested range bound", "list(enumerate(zip(enumerate(range(1000001)), range(2000000))))\n", "range too large");
    expect_output("enumerate signatures and tuple identity", R"(f = enumerate
print(f, callable(f), f is enumerate, list(f('a猫')))
print(list(f(['x', 'y'], -2)), tuple(f(start=True, iterable='ab')))
print(list(f(**{'iterable': range(2), 'start': 5})), list(f([])))
a = []
e = f([a, a])
p = next(e)
q = next(e)
print(e, iter(e) is e, p, q, p is q, p[1] is a, next(e, None))
)", "<class 'enumerate'> True True [(0, 'a'), (1, '猫')]\n[(-2, 'x'), (-1, 'y')] ((1, 'a'), (2, 'b'))\n[(5, 0), (6, 1)] []\n<enumerate object> True (0, []) (1, []) False True None\n");
    expect_output("enumerate shares input but not counts", R"(i = iter('abcd')
e = enumerate(i, start=10)
f = enumerate(i)
print(next(i), next(e), next(f), next(e), list(f), list(e))
print(list(enumerate(enumerate('xy'), -1)))
a = [20]
e = enumerate(a)
a.append(30)
print([i + x for i, x in e])
a.append(40)
print(list(e), dict(enumerate('xy', 1)))
)", "a (10, 'b') (0, 'c') (11, 'd') [] []\n[(-1, (0, 'x')), (0, (1, 'y'))]\n[20, 31]\n[] {1: 'x', 2: 'y'}\n");
    expect_output("enumerate signed endpoints and lazy input", R"(hi = 9223372036854775807
e = enumerate(range(hi), -9223372036854775808)
print(next(e), next(e))
print(list(enumerate('a', hi)), list(enumerate([], hi)))
i = iter(range(1000002))
e = enumerate(i)
print(999999 in i, list(e))
)", "(-9223372036854775808, 0) (-9223372036854775807, 1)\n[(9223372036854775807, 'a')] []\nTrue [(0, 1000000), (1, 1000001)]\n");
    expect_output("enumerate depth boundary and nested range suffix", R"(e = [1]
for x in range(128):
    e = enumerate(e)
print(next(e)[0], next(e, None))
i = iter(range(1000002))
e = enumerate(enumerate(i))
print(999999 in i, dict(e))
)", "0 None\nTrue {0: (0, 1000000), 1: (1, 1000001)}\n");
    expect_error("enumerate dict bound", "dict(enumerate(range(1000001)))\n", "range too large");
    expect_error("enumerate update bound", "d = {}\nd.update(enumerate(iter(range(1000001))))\n", "range too large");
    expect_error("enumerate missing", "enumerate(start=0)\n", "requires an iterable");
    expect_error("enumerate extra", "enumerate([], 0, 0)\n", "at most two");
    expect_error("enumerate duplicate iterable", "enumerate([], iterable=[])\n", "multiple values");
    expect_error("enumerate duplicate start", "enumerate([], 0, start=1)\n", "multiple values");
    expect_error("enumerate unknown keyword", "enumerate([], bad=0)\n", "unexpected keyword");
    expect_error("enumerate noniterable", "enumerate(4)\n", "not iterable");
    expect_error("enumerate float start", "enumerate([], 1.0)\n", "expected an integer");
    expect_error("enumerate overflow", "list(enumerate('ab', 9223372036854775807))\n", "index overflow");
    expect_error("enumerate nested range bound", "list(enumerate(enumerate(iter(range(1000001)))))\n", "range too large");
    expect_error("enumerate nested cycle", "a = []\na.append(enumerate(enumerate(iter(a))))\n", "cyclic lists");
    expect_error("enumerate mutation", "d = {}\ne = enumerate(d.items())\nd[1] = 2\nnext(e, 0)\n", "changed size");
    expect_error("enumerate depth", "e = []\nfor x in range(129):\n    e = enumerate(e)\n", "nesting too deep");
    expect_output("next advances aliases and preserves defaults", R"(f = next
i = iter(range(2))
a = []
print(f, f is next, callable(f), f(i), next(iter(i)), next(i, a) is a)
print(next(i, None), next(i, False) is False, next(i, i) is i)
i = iter([None, a, 3])
print(next(i, 42), next(i) is a, list(i))
)", "<built-in function next> True True 0 1 True\nNone True True\nNone True [3]\n");
    expect_output("next live and exhausted sources", R"(a = [1]
i = iter(a)
print(next(i))
a.append(2)
print(next(i), next(i, 99))
a.append(3)
print(next(i, 100))
i = iter('熊猫')
print(next(i), next(i), next(i, 'done'))
d = {'x': 1}
i = iter(d.values())
d['x'] = 7
print(next(i), next(i, 0))
d['y'] = 9
print(next(i, 0))
i = iter(range(-9223372036854775808, 9223372036854775807))
print(next(i), next(i))
)", "1\n2 99\n100\n熊 猫 done\n7 0\n0\n-9223372036854775808 -9223372036854775807\n");
    expect_error("next exhausted", "next(iter([]))\n", "StopIteration");
    expect_error("next still exhausted", "i = iter(())\nnext(i, 1)\nnext(i)\n", "StopIteration");
    expect_error("next list not iterator", "next([], 0)\n", "not an iterator");
    expect_error("next range not iterator", "next(range(2))\n", "not an iterator");
    expect_error("next mutation not masked", "d = {}\ni = iter(d)\nd[1] = 2\nnext(i, None)\n", "changed size");
    expect_error("next set mutation not masked", "s = {1}\ni = iter(s)\ns.add(2)\nnext(i, 0)\n", "set changed size");
    expect_error("next missing", "next()\n", "expects one or two");
    expect_error("next extra", "next(iter([]), 1, 2)\n", "expects one or two");
    expect_error("next positional default", "next(iter([]), default=0)\n", "keyword");
    expect_output("iter aliases and independent traversal", R"(a = [1, 2, 3]
i = iter(a)
j = iter(i)
print(iter, callable(iter), i, i is j, i is iter(a), bool(i), callable(i))
print(2 in j, list(i), list(j), tuple(iter(a)))
print(len({i, j}), i == j, i == iter(a), bool(i))
)", "<built-in function iter> True <iterator> True False True False\nTrue [3] [] (1, 2, 3)\n1 True False True\n");
    expect_output("iter live list and permanent exhaustion", R"(a = [1]
i = iter(a)
for x in i:
    break
a.append(2)
print(list(i))
a.append(3)
print(list(i), list(iter(a)))
a.append(i)
print(a[-1] is i)
)", "[2]\n[] [1, 2, 3]\nTrue\n");
    expect_output("iter consumers", R"(i = iter([0, 1, 2, 3])
print(any(i), sum(i), list(i))
a, *b, c = iter(range(5))
print(a, b, c, [*iter('a猫')], sorted(iter((3, 1, 2))))
d = {'a': 1, 'b': 2}
i = iter(d.values())
d['b'] = 5
print(list(i), list(iter(d)), dict(iter(d.items())) == d)
a = []
a.extend(iter((1, 2)))
a[:] = iter('xy')
print(a, ''.join(iter(a)), [x for x in iter(range(3))])
print(any(iter(range(9223372036854775807))))
)", "True 5 []\n0 [1, 2, 3] 4 ['a', '猫'] [1, 2, 3]\n[1, 5] ['a', 'b'] True\n['x', 'y'] xy [0, 1, 2]\nTrue\n");
    expect_output("iter retains source, nested consumers and star calls", R"(a = [1, 2, 3]
i = iter(a)
a = []
for x in i:
    print(x, sum(i))
print(max(*iter([5, 3])), dict.fromkeys(iter('aba'), 1))
i = iter(range(1000002))
print(999999 in i, list(i))
)", "1 5\n5 {'a': 1, 'b': 1}\nTrue [1000000, 1000001]\n");
    expect_output("callable iter lazy, equality and sticky exhaustion", R"(a = [9, False, 2, 1]
i = iter(a.pop, 0)
print(a, iter(i) is i)
print(next(i), list(i), next(i, 'end'), a)
print(list(iter(list, [])))
print(iter(len, 0))
)", "[9, False, 2, 1] True\n1 [2] end [9]\n[]\n<iterator>\n");
    expect_output("callable iter closure survives return and nested next", R"(def make():
    data = iter([3, 4, 5])
    def pull():
        return next(data)
    return iter(pull, -1)
i = make()
print(list(enumerate(i)), next(i, None))
a = [0, 3, 2, 1]
print(list(zip(iter(a.pop, 0), range(1000001))))
)", "[(0, 3), (1, 4), (2, 5)] None\n[(1, 0), (2, 1), (3, 2)]\n");
    expect_output("callable iter reentrant exhaustion and owner release", R"(a = [0, 1]
def pull():
    if a.pop():
        next(i, None)
        return 42
    return 0
i = iter(pull, 0)
print(next(i, 'end'), list(i))
b = [0]
j = iter(b.pop, 0)
print(list(j))
b.append(j)
print(b[0] is j)
)", "end []\n[]\nTrue\n");
    expect_output("callable iter resizes slice destination", R"(a = [1, 2, 3]
b = [0, 8]
def pull():
    a.clear()
    return b.pop()
a[1:3] = iter(pull, 0)
print(a)
)", "[8]\n");
    expect_output("callable iter shrinks reverse extended slice", R"(a = [1, 2, 3, 4, 5]
b = [0, 8, 9]
def pull():
    del a[3:]
    return b.pop()
a[::-2] = iter(pull, 0)
print(a)
)", "[8, 2, 9]\n");
    expect_error("callable iter invalidates extended slice length", R"(a = [1, 2, 3]
b = [0, 8, 9]
def pull():
    a.clear()
    return b.pop()
a[::2] = iter(pull, 0)
)", "replacement length does not match extended slice");
    expect_output("callable iter reorders subset receiver without resizing", R"(s = {1, 2}
b = [0, 2, 1, 1]
def pull():
    x = b.pop()
    if len(b) == 2:
        s.remove(1)
        s.add(1)
    return x
print(s.issubset(iter(pull, 0)), b)
)", "True [0]\n");
    expect_output("callable iter grows subset receiver", R"(s = {1}
b = [0, 1, 2]
def pull():
    s.add(2)
    return b.pop()
print(s.issubset(iter(pull, 0)), b)
)", "True [0]\n");
    expect_output("callable iter shrinks subset receiver after a match", R"(s = {1, 2}
b = [0, 1]
def pull():
    x = b.pop()
    if not x:
        s.remove(1)
    return x
print(s.issubset(iter(pull, 0)), s)
)", "True {2}\n");
    expect_output("callable iter shrinks below intersection size", R"(s = {1, 2, 3}
b = [0, 3, 2, 1]
def pull():
    x = b.pop()
    if x == 3:
        s.remove(1)
        s.remove(2)
    return x
print(s.issubset(iter(pull, 0)), b)
)", "False [0]\n");
    expect_error("iter callback type", "iter([], None)\n", "must be callable");
    expect_error("iter callback arity delayed", "next(iter(len, 0), None)\n", "len expects");
    expect_error("iter callback error", "next(iter([].pop, None), 0)\n", "pop from empty");
    expect_error("iter sentinel keyword", "iter(len, sentinel=0)\n", "keyword");
    expect_error("iter extra", "iter(len, 0, 1)\n", "one or two");
    expect_error("iter callable cycle", "a = []\na.append(iter(a.pop, None))\n", "cyclic lists");
    expect_error("iter sentinel cycle", "a = []\na.append(iter(list, a))\n", "cyclic lists");
    expect_error("iter recursive callback", "def pull():\n    return next(i)\ni = iter(pull, 0)\nnext(i)\n", "recursion depth");
    expect_error("iter indirect cycle", "a = []\nb = [iter(a)]\na.append(b)\n", "cyclic lists");
    expect_error("iter starred bound", "a, *b = iter(range(9223372036854775807))\n", "too large");
    expect_error("iter comprehension bound", "[*iter(range(1000001)) for x in [0]]\n", "range too large");
    expect_error("range comprehension bound", "[*range(1000001) for x in [0]]\n", "range too large");
    expect_error("iter missing", "iter()\n", "expects one");
    expect_error("iter keyword", "iter(iterable=[])\n", "keyword");
    expect_error("iter noniterable", "iter(42)\n", "not iterable");
    expect_error("iter list cycle", "a = []\na.append(iter(a))\n", "cyclic lists");
    expect_error("iter view cycle", "d = {}\nd[1] = iter(d.values())\n", "cyclic dictionaries");
    expect_error("iter set cycle", "s = set()\ns.add(iter(s))\n", "cyclic sets");
    expect_error("iter dict mutation", "d = {}\ni = iter(d)\nd[1] = 2\nlist(i)\n", "changed size");
    expect_error("iter set mutation", "s = set()\ni = iter(s)\ns.add(1)\nlist(i)\n", "changed size");
    expect_error("iter range list bound", "list(iter(range(1000001)))\n", "range too large");
    expect_error("iter range set bound", "set(iter(range(1000001)))\n", "range too large");
    expect_error("iter unpack early stop", "a, b = iter(range(9223372036854775807))\n", "too many");
    expect_output("sum forms and iterable inputs", R"(f = sum
print(f, callable(f), f is sum, f([]), f([True, False, True]), f((2, 3), 10))
print(f(range(10), start=1000), f(range(5, -3, -2)), f({1, 3}), f({1: 5, 2: 6}))
print(f(*[[1, 2]], **{'start': 5}), f({'a': 2, 'b': 4}.values()), f(range(1000001)))
print(f([], False) is False, f([], start=None), f([], -0.0))
)", "<built-in function sum> True True 0 2 15\n1045 8 4 3\n8 6 500000500000\nTrue None -0.0\n");
    expect_output("sum floating precision, cancellation and special values", R"(print(sum([0.1] * 10) == 1.0, sum([1e16, 1.0, -1e16]), sum([1.0, 1e16, -1e16]))
print(sum([0.5, 1]), sum([1, 0.5]), sum([1, 2], start=0.25))
print(sum([-0.0]), sum([-0.0], -0.0), sum([1e308, 1e308]))
inf = 1e308 * 2
n = sum([inf, -inf])
print(sum([inf, inf]) == inf, n != n)
)", "True 1.0 1.0\n1.5 1.5 3.25\n0.0 -0.0 inf\nTrue True\n");
    expect_output("sum numeric transitions", R"(print(sum([1, 1e16, -1e16]), sum([1e16, -1e16], start=1))
print(sum([1e16, 1, -1e16]), sum([1e16, True, -1e16]), sum([1e16, 1, -1e16], False))
print(sum([1e16, 1, -1e16, True]), sum([0.0, False, 1e16, 1, -1e16]))
)", "0.0 0.0\n1.0 0.0 0.0\n2.0 0.0\n");
    expect_output("sum uses non-mutating sequence addition", R"(a = [0]
b = [1]
r = sum([[b], [2]], start=a)
print(a, r, r[1] is b, r is a, sum([], a) is a)
print(sum([(1,), (2, 3)], ()))
)", "[0] [0, [1], 2] True False True\n(1, 2, 3)\n");
    expect_error("sum missing", "sum()\n", "positional");
    expect_error("sum extra", "sum([], 1, 2)\n", "positional");
    expect_error("sum positional only", "sum(iterable=[])\n", "positional");
    expect_error("sum duplicate start", "sum([], 0, start=1)\n", "multiple values");
    expect_error("sum bad keyword", "sum([], bad=1)\n", "unexpected keyword");
    expect_error("sum noniterable", "sum(1)\n", "not iterable");
    expect_error("sum string start", "sum([], '')\n", "can't sum strings");
    expect_error("sum strings", "sum(['x'])\n", "invalid operands");
    expect_error("sum incompatible item", "sum([0.1, 'x'])\n", "invalid operands");
    expect_error("sum overflow", "sum([9223372036854775807, 1, -1])\n", "integer overflow");
    expect_error("sum underflow", "sum([-1], start=-9223372036854775808)\n", "integer overflow");
    expect_output("max forms, first tie and defaults", R"(f = max
print(f, f is max, f is min, callable(f), f(3, 5.0, 4), f('abc'), f({3, 2}))
a = [1, 2]
b = [3, 4]
print(f(a, b, key=len) is a, f([a, b], key=len) is a, f(True, 1))
print(f([], default=a, key=0) is a, f((), default=None), f(*[3, 4], **{'key': None}))
d = {'a': 3, 'b': 1}
print(f(d), f(d.values()), f(d, key=d.get), f([None], default=1))
)", "<built-in function max> True False True 5.0 c 3\nTrue True True\nTrue None 4\nb 3 a None\n");
    expect_output("max range endpoints and key order", R"(lo = -9223372036854775808
hi = 9223372036854775807
print(max(range(lo, hi)), max(range(hi, lo, -1)), max(range(lo, hi, hi)), max(range(0), default=0))
seen = []
def score(x):
    seen.append(x)
    return -abs(x)
print(max(range(3, -4, -2), key=score), seen)
)", "9223372036854775806 9223372036854775807 9223372036854775806 0\n1 [3, 1, -1, -3]\n");
    expect_output("max keeps first incomparable set and visits appended items", R"(first = {1}
print(max(first, {2, 3}) is first)
a = [2, 1]
seen = []
def score(x):
    seen.append(x)
    if x == 2: a.append(3)
    return x
print(max(a, key=score), seen)
)", "True\n3 [2, 1, 3]\n");
    expect_error("max missing", "max()\n", "max expected at least 1");
    expect_error("max empty", "max([])\n", "max() iterable argument is empty");
    expect_error("max noniterable", "max(1, default=0)\n", "not iterable");
    expect_error("max multiple default", "max(1, 2, default=None)\n", "multiple arguments");
    expect_error("max unknown keyword", "max([], bad=1)\n", "max got an unexpected keyword");
    expect_error("max incomparable", "max(1, 'a')\n", "cannot be ordered");
    expect_error("max callback failure", "max([1], key=len)\n", "no length");
    expect_output("min forms and first tie", R"(f = min
print(f, callable(f), f is min, f(3, 1, 2.5), f('cba'), f({3, 1}), f((2, 1)))
a = [2]
b = [1]
print(min(a, b, key=len) is a, min([a, b], key=len) is a, min(True, 1), min([None], default=1))
print(min([], default=a, key=0) is a, min('', default=None), min(*[2, 3], **{'key': None}))
d = {'b': 2, 'a': 3}
print(min(d), min(d.values()), min(d, key=d.get))
)", "<built-in function min> True True 1 a 1 1\nTrue True True None\nTrue None 2\na 2 b\n");
    expect_output("min live iteration and key order", R"(a = [2, 1]
seen = []
def score(x):
    seen.append(x)
    if x == 2: a.append(3)
    return -x
print(min(a, key=score), seen)
)", "3 [2, 1, 3]\n");
    expect_output("min visits descending range in order", R"(seen = []
def score(x):
    seen.append(x)
    return abs(x)
print(min(range(3, -4, -2), key=score), seen)
)", "1 [3, 1, -1, -3]\n");
    expect_output("min lazy ranges", R"(lo = -9223372036854775808
hi = 9223372036854775807
print(min(range(lo, hi)), min(range(hi, lo, -1), key=None), min(range(hi, lo, lo)))
print(min(range(-3, 2), key=abs), min(range(0), default=42))
)", "-9223372036854775808 -9223372036854775807 -1\n0 42\n");
    expect_error("min missing", "min(default=1)\n", "at least 1");
    expect_error("min empty", "min([])\n", "iterable argument is empty");
    expect_error("min noniterable", "min(1, default=0)\n", "not iterable");
    expect_error("min default with multiple", "min(1, 2, default=None)\n", "multiple arguments");
    expect_error("min unexpected keyword", "min([], bad=1)\n", "unexpected keyword");
    expect_error("min incomparable", "min(1, 'a')\n", "cannot be ordered");
    expect_error("min single key failure", "min([1], key=len)\n", "no length");
    expect_error("min dictionary mutation", "d = {1: 2}\nmin(d, key=d.pop)\n", "changed size");
    expect_output("range index is relative to the first element", R"(f = range(5, -6, -2).index
print(f(5), f(True), f(-3.0), f(-5), range(-2, 3).index(False))
lo = -9223372036854775808
hi = 9223372036854775807
print(range(lo, hi).index(-1), range(hi, lo, lo).index(-1), range(lo, hi, hi).index(hi - 1))
)", "0 2 4 5 2\n9223372036854775807 1 2\n");
    expect_error("range index overflow", "range(-9223372036854775808, 1).index(0)\n", "index too large");
    expect_error("descending range index overflow", "range(9223372036854775807, -2, -1).index(-1)\n", "index too large");
    expect_output("range index lower float boundary", "print(range(-9223372036854775808, 0).index(-9223372036854775808.0))\n", "0\n");
    expect_error("range index upper float boundary", "range(-9223372036854775808, 0).index(9223372036854775808.0)\n", "not in range");
    expect_error("range index empty", "range(0).index(0)\n", "not in range");
    expect_error("range index stride miss", "range(5, -6, -2).index(2)\n", "not in range");
    expect_error("range index fraction", "range(3).index(1.5)\n", "not in range");
    expect_error("range index nonnumeric", "range(3).index([])\n", "not in range");
    expect_error("range index missing", "range(3).index()\n", "exactly one");
    expect_error("range index extra", "range(3).index(1, 0)\n", "exactly one");
    expect_error("range index keyword", "range(3).index(value=1)\n", "keyword");
    expect_output("range count uses numeric membership", R"(r = range(5, -4, -2)
f = r.count
print(f(5), f(-3), f(-4), f(2), f(True), f(False), f(1.0), f(1.5), f('1'), f([]))
print(range(0).count(0), range(3).count(False), range(3).count(3))
lo = -9223372036854775808
hi = 9223372036854775807
print(range(lo, hi).count(hi - 1), range(hi, lo, lo).count(-1), range(lo, hi).count(9223372036854775808.0))
)", "1 1 0 0 1 0 1 0 0 0\n0 1 0\n1 1 0\n");
    expect_error("range count missing", "range(3).count()\n", "exactly one");
    expect_error("range count extra", "range(3).count(1, 2)\n", "exactly one");
    expect_error("range count keyword", "range(3).count(value=1)\n", "keyword");
    expect_output("sorted creates an independent shallow list", R"(child = [2]
a = [child, [1]]
b = sorted(a)
print(a, b, a is b, b[1] is child)
b.clear()
print(a, b, sorted([]) is sorted([]))
)", "[[2], [1]] [[1], [2]] False True\n[[2], [1]] [] False\n");
    expect_output("sorted snapshots before running key callbacks", R"(a = ['bb', 'a', 'cc']
seen = []
def measure(x):
    seen.append(x)
    a.append('z')
    return len(x)
print(sorted(a, key=measure, reverse=True))
print(seen, a)
)", "['bb', 'cc', 'a']\n['bb', 'a', 'cc'] ['bb', 'a', 'cc', 'z', 'z', 'z']\n");
    expect_output("sorted iterable sources and builtin identity", R"(f = sorted
print(f, f is sorted, callable(f))
print(f(range(5, 0, -2)), f({3, 2, 1}), f((3, 1, 2), key=None))
d = {'b': 1, 'a': 3}
print(f(d), f(d.values(), reverse=True), f(d.items()))
print(f(*[('b', 'ccc', 'aa')], **{'key': len, 'reverse': True}))
print(''.join(f('\U0001f600a\xe9')) == 'a\xe9\U0001f600')
)", "<built-in function sorted> True True\n[1, 3, 5] [1, 2, 3] [1, 2, 3]\n"
    "['a', 'b'] [3, 1] [('a', 3), ('b', 1)]\n['ccc', 'aa', 'b']\nTrue\n");
    expect_output("sorted ignores shadowed list", "list = None\nprint(sorted([3, 1, 2]))\n", "[1, 2, 3]\n");
    expect_error("sorted missing iterable", "sorted()\n", "one positional");
    expect_error("sorted positional key", "sorted([], len)\n", "one positional");
    expect_error("sorted keyword iterable", "sorted(iterable=[])\n", "one positional");
    expect_error("sorted unknown keyword", "sorted([], bad=True)\n", "unexpected keyword");
    expect_error("sorted invalid reverse", "sorted([], reverse=None)\n", "expected an integer");
    expect_error("sorted key failure", "sorted([1], key=len)\n", "no length");
    expect_error("sorted incomparable", "sorted([1, 'a'])\n", "cannot be ordered");
    expect_error("sorted non-iterable", "sorted(1)\n", "not iterable");
    expect_error("sorted large range", "sorted(range(1000001))\n", "range too large");

    expect_output("keys see empty receiver through comparisons", R"(a = [2, 1]
keys = {2: a, 1: []}
a.sort(key=keys.get)
print(a)
)", "[2, 1]\n");
    expect_output("nested sorts preserve outer state", R"(a = [[2, 1], [0]]
def prepare(x):
    x.sort()
    return x
a.sort(key=prepare)
print(a)
)", "[[0], [1, 2]]\n");
    // The language subset cannot catch exceptions yet. Inspect the same
    // interpreter after a failed callback to verify restoration through aliases.
    {
        std::ostringstream out;
        mytoy::runtime_detail::Interpreter interpreter(out);
        auto program = mytoy::parse("a = [2, 1]\nalias = a\ndef bad(x):\n    a.append(x)\n    return len(x)\na.sort(key=bad)\n");
        try {
            interpreter.execute(program);
            ++failures;
        } catch (std::runtime_error const &error) {
            if (std::string_view(error.what()).find("no length") == std::string_view::npos) ++failures;
        }
        interpreter.execute(mytoy::parse("print(alias, alias is a)\na.sort()\nprint(alias)\n"));
        if (out.str() != "[2, 1] True\n[1, 2]\n") {
            std::cerr << "sort failed to restore receiver: " << out.str();
            ++failures;
        }
    }
    expect_error("sort detects slice assignment", "a = [1]\ndef change(x): a[:] = [x]\na.sort(key=change)\n", "modified during sort");
    expect_error("sort detects augmented extension", "a = [1]\ndef change(x): global a; a += [x]\na.sort(key=change)\n", "modified during sort");
    expect_error("nested sorts retain hidden ownership", R"(a = [[[]]]
def inner(x): x.append(a)
def outer(x): x.sort(key=inner)
a.sort(key=outer)
)", "cyclic");
    expect_error("sort detects storage release", "a = [1]\ndef change(x): global a; a.append(x); a *= 0\na.sort(key=change)\n", "modified during sort");
    expect_output("sort in place and preserve identities", R"(child = [2]
a = [child, [3], [1]]
alias = a
sort = a.sort
a = []
print(sort(), alias, alias[1] is child, a)
print(sort(key=None, reverse=1), alias)
print([].sort(key=42))
)", "None [[1], [2], [3]] True []\nNone [[3], [2], [1]]\nNone\n");
    expect_output("stable reverse and key evaluation order", R"(a = ['bb', 'a', 'cc', 'ddd', 'e']
seen = []
def measure(x):
    seen.append((x, len(a)))
    return len(x)
a.sort(**{'key': measure, 'reverse': True})
print(a, seen)
a.sort(key=len)
print(a)
)", "['ddd', 'bb', 'cc', 'a', 'e'] [('bb', 0), ('a', 0), ('cc', 0), ('ddd', 0), ('e', 0)]\n"
    "['a', 'e', 'bb', 'cc', 'ddd']\n");
    expect_output("bound key and singleton", R"(a = [1, 3, 2]
a.sort(key=[2, 1, 3].index)
print(a)
seen = []
[7].sort(key=seen.append)
print(seen)
)", "[2, 1, 3]\n[7]\n");
    expect_output("numeric ties and partial order", R"(a = [1, -1, True, 1.0, 0]
a.sort()
print(a)
b = [{1, 2}, {1}]
b.sort()
print(b[0] == {1})
)", "[-1, 0, 1, True, 1.0]\nTrue\n");
    expect_error("sort positional", "[].sort(None)\n", "positional");
    expect_error("sort unknown option", "[].sort(foo=1)\n", "unexpected keyword");
    expect_error("sort invalid reverse", "[].sort(reverse=None)\n", "expected an integer");
    expect_error("sort invalid key", "[1].sort(key=1)\n", "not callable");
    expect_error("sort key failure", "[1].sort(key=len)\n", "no length");
    expect_error("sort incomparable", "[1, 'a'].sort()\n", "cannot be ordered");
    expect_error("sort detects mutation", "a = [1]\na.sort(key=a.append)\n", "modified during sort");
    expect_error("sort detects transient mutation", R"(a = [1]
def change(x):
    a.append(x)
    return a.pop()
a.sort(key=change)
)", "modified during sort");
    expect_error("sort rejects cycle on restore", "a = [[]]\ndef link(x): x.append(a)\na.sort(key=link)\n", "cyclic");
    expect_error("tuple has no sort", "().sort()\n", "no attribute");

    expect_output("sequence index uses original positions and clipped bounds", R"(for a in [[True, 0, 1.0, 1], (True, 0, 1.0, 1)]:
    print(a.index(1), a.index(1, True), a.index(1, -1), a.index(1, -3, -1))
    print(a.index(0, -9223372036854775808, 9223372036854775807))
)", "0 2 3 2\n1\n0 2 3 2\n1\n");
    expect_output("bound index and nested equality", R"(a = [[1], {'x': 2}]
find = a.index
a.insert(0, None)
a = []
print(find(*[[True], 1]), find({'x': 2}), ('ab', 'b').index('b'), 'abc'.index('bc'))
inf = 1e308 * 2.0
nan = inf - inf
print((0, nan).index(nan))
)", "1 2 1 1\n1\n");
    expect_error("index distinct NaN", "inf = 1e308 * 2.0\n[inf - inf].index(inf - inf)\n", "not in list");
    expect_error("index empty", "[].index(1)\n", "not in list");
    expect_error("index missing", "(1, 2).index('1')\n", "not in tuple");
    expect_error("index exclusive stop", "[0, 1].index(1, 0, 1)\n", "not in list");
    expect_error("index reversed bounds", "(0, 1).index(1, 2, 0)\n", "not in tuple");
    expect_error("index past end", "[1].index(1, 9)\n", "not in list");
    expect_error("index negative stop", "(1,).index(1, 0, -10)\n", "not in tuple");
    expect_error("index missing argument", "[].index()\n", "one to three");
    expect_error("index extra argument", "().index(1, 2, 3, 4)\n", "one to three");
    expect_error("index None start", "[].index(1, None)\n", "expected an integer");
    expect_error("index float stop", "().index(1, 0, 1.0)\n", "expected an integer");
    expect_error("index keyword", "[1].index(1, start=0)\n", "keyword");
    expect_error("tuple index keyword", "(1,).index(value=1)\n", "keyword");

    expect_output("list count follows bound receiver and numeric equality", R"(a = [True, 1, 1.0, '1']
count = a.count
print(count(1), count('1'), count(None), a)
a.append(True)
a = []
print(count(*[1.0]), a.count(1))
)", "3 1 0 [True, 1, 1.0, '1']\n4 0\n");
    expect_output("tuple count and nested equality", R"(a = ([1], [True], (1,), {'x': 1})
count = a.count
print(count([1]), count((1,)), count({'x': True}), count(0), ().count(None))
print(['aa', 'a'].count('a'), ('aa', 'a').count('a'), 'aaa'.count('a'))
)", "2 1 1 0 0\n1 1 3\n");
    expect_output("count uses identity before equality", R"(inf = 1e308 * 2.0
nan = inf - inf
print([nan, nan, inf - inf].count(nan), (nan,).count(inf - inf))
)", "2 0\n");
    expect_error("list count missing argument", "[].count()\n", "one argument");
    expect_error("tuple count extra argument", "().count(1, 2)\n", "one argument");
    expect_error("list count keyword", "[].count(value=1)\n", "keyword");
    expect_error("tuple count keyword", "().count(value=1)\n", "keyword");
    expect_error("set has no count", "{1}.count(1)\n", "no attribute");

    expect_output("remove first equal item through saved method", R"(a = [True, 1, 2, 1]
alias = a
drop = a.remove
a = []
print(drop(1.0), alias)
print(drop(*[True]), alias, a)
)", "None [1, 2, 1]\nNone [2, 1] []\n");
    expect_output("remove equal nested values without hashing", R"(first = [{'x': 1}]
second = [{'x': 1}]
a = [first, second]
a.remove(second)
print(len(a), a[0] is second, first)
)", "1 True [{'x': 1}]\n");
    expect_output("remove by identity even for NaN", R"(inf = 1e308 * 2.0
nan = inf - inf
a = [nan, None]
a.remove(nan)
print(a)
a.remove(None)
print(a)
)", "[None]\n[]\n");
    expect_error("remove distinct NaN", "inf = 1e308 * 2.0\n[inf - inf].remove(inf - inf)\n", "not in list");
    expect_error("remove empty", "[].remove(0)\n", "not in list");
    expect_error("remove missing", "[1, 2].remove('1')\n", "not in list");
    expect_error("remove missing argument", "[].remove()\n", "one argument");
    expect_error("remove extra argument", "[].remove(1, 2)\n", "one argument");
    expect_error("remove keyword", "[1].remove(value=1)\n", "keyword");
    expect_error("tuple has no remove", "().remove(1)\n", "no attribute");

    expect_output("insert clips indices and preserves aliases", R"(a = []
put = a.insert
alias = a
a = [9]
print(put(10, 2), put(0, 0), put(True, 1))
child = []
put(*(-1, child))
child.append(3)
print(alias, alias[2] is child, a)
put(-9223372036854775808, 'left')
put(9223372036854775807, 'right')
print(alias)
)", "None None None\n[0, 1, [3], 2] True [9]\n['left', 0, 1, [3], 2, 'right']\n");
    expect_output("insert exact endpoints and repeated references", R"(a = [0]
child = []
a.insert(-len(a), child)
a.insert(len(a), child)
child.append(1)
print(a, a[0] is a[-1])
)", "[[1], 0, [1]] True\n");
    expect_error("insert missing value", "[].insert(0)\n", "two arguments");
    expect_error("insert extra value", "[].insert(0, 1, 2)\n", "two arguments");
    expect_error("insert keyword", "[].insert(0, value=1)\n", "keyword");
    expect_error("insert None index", "[].insert(None, 1)\n", "expected an integer");
    expect_error("insert float index", "[].insert(1.0, 1)\n", "expected an integer");
    expect_error("insert direct cycle", "a = []\na.insert(0, a)\n", "cyclic");
    expect_error("insert indirect cycle", "a = []\na.insert(0, [a.insert])\n", "cyclic");
    expect_error("tuple has no insert", "().insert(0, 1)\n", "no attribute");

    expect_output("append returns None and preserves aliases", R"(a = []
alias = a
print(a.append(1) is None, a.append(None) is None)
child = [2]
a.append(child)
child.append(3)
print(a, alias, a is alias, a[2] is child)
)", "True True\n[1, None, [2, 3]] [1, None, [2, 3]] True True\n");

    expect_output("get missing present and explicit defaults", R"(d = {'x': 7, 'none': None, True: 'bool'}
print(d.get('x'), d.get('missing'), d.get('missing', 9))
print(d.get('none', 9), d.get(1), d.get(1.0))
default = []
print(d.get('missing', default) is default)
print(d.get('missing', None) is None, len(d), 'missing' in d)
value = [1]
d['child'] = value
d.get('child').append(2)
print(value, d['child'] is value)
)", "7 None 9\nNone bool bool\nTrue\nTrue 3 False\n[1, 2] True\n");

    expect_output("set add returns None and deduplicates equal values", R"(s = set()
alias = s
print(s.add(1) is None, s.add(True) is None, s.add(1.0) is None)
print(len(s), alias is s, s == {1})
print(s.add(None) is None, s.add(None) is None)
s.add((2, 3))
print(len(alias), None in alias, (2, 3) in alias)
)", "True True True\n1 True True\nTrue True\n3 True True\n");

    expect_output("escaped bound methods retain original receivers", R"(a = []
d = {'x': 1}
s = set()
methods = [a.append, d.get, s.add]
old_a = a
old_d = d
old_s = s
a = []
d = {}
s = set()
print(methods[0](4), methods[1]('x'), methods[2](5))
old_d['x'] = 8
print(methods[1]('x'), methods[1]('absent', 6))
print(old_a, old_s == {5}, a, d, s)
def escape():
    return [].append
append = escape()
print(append(1), append(2))
)", "None 1 None\n8 6\n[4] True [] {} set()\nNone None\n");

    expect_output("receivers evaluated once before arguments", R"(a = []
d = {'key': 3}
s = set()
def receiver(label, value):
    print(label)
    return value
def argument(label, value):
    print(label)
    return value
print(receiver('list', a).append(argument('value', 1)))
print(receiver('dict', d).get(argument('key', 'key'), argument('default', 9)))
print(receiver('set', s).add(argument('item', 2)))
method = receiver('escape', a).append
method(4)
method(5)
print(a, s == {2})
)", "list\nvalue\nNone\ndict\nkey\ndefault\n3\nset\nitem\nNone\nescape\n[1, 4, 5] True\n");

    expect_output("method argument unpacking", R"(a = []
s = set()
d = {'x': 2}
print(a.append(*[1]), s.add(*(3,)), d.get(*['x']))
print(d.get(*['missing', 4]), d.get('x', **{}))
print(a, s == {3})
)", "None None 2\n4 2\n[1] True\n");

    expect_output("adding existing set element during iteration is allowed", R"(s = {1, 2, 3}
count = 0
for item in s:
    print(s.add(item) is None)
    count += 1
print(count, s == {1, 2, 3})
)", "True\nTrue\nTrue\n3 True\n");
    expect_error("set growth invalidates active iteration", R"(s = {1, 2}
for item in s:
    s.add(3)
)", "changed size");
    expect_error("escaped set mutator invalidates iteration", R"(s = {1}
add = s.add
for item in s:
    add(2)
)", "changed size");

    expect_error("append no arguments", "[].append()\n");
    expect_error("append too many arguments", "[].append(1, 2)\n");
    expect_error("append keyword argument", "[].append(value=1)\n");
    expect_error("get no arguments", "{}.get()\n");
    expect_error("get too many arguments", "{}.get(1, 2, 3)\n");
    expect_error("get key keyword", "{}.get(key=1)\n");
    expect_error("get default keyword", "{}.get(1, default=2)\n");
    expect_error("add no arguments", "set().add()\n");
    expect_error("add too many arguments", "set().add(1, 2)\n");
    expect_error("add keyword argument", "set().add(value=1)\n");
    expect_error("escaped append validates arguments", "f = [].append\nf()\n");
    expect_error("escaped get validates arguments", "f = {}.get\nf(1, 2, 3)\n");
    expect_error("escaped add validates arguments", "f = set().add\nf()\n");
    expect_error("get unhashable key", "{}.get([])\n", "unhashable");
    expect_error("get unhashable key with default", "{}.get({}, 1)\n", "unhashable");
    expect_error("add unhashable list", "set().add([])\n", "unhashable");
    expect_error("add unhashable dict", "set().add({})\n", "unhashable");
    expect_error("add unhashable set", "set().add(set())\n", "unhashable");
    expect_error("unsupported list attribute", "[].missing\n");
    expect_error("unsupported dictionary attribute", "{}.append\n");
    expect_error("unsupported set attribute", "set().get\n");
    expect_error("unsupported scalar attribute", "None.append\n");
    expect_error("unsupported string attribute", "'x'.get\n");

    expect_error("append rejects direct cycle", "a = []\na.append(a)\n", "cyclic");
    expect_error("append rejects cycle through bound receiver",
                 "a = []\na.append(a.append)\n", "cyclic");
    expect_error("append rejects nested bound receiver cycle",
                 "a = []\nf = a.append\na.append({'method': f})\n", "cyclic");
    expect_error("dictionary rejects cycle through bound get receiver",
                 "d = {}\nd['method'] = d.get\n", "cyclic");
    expect_error("append rejects cross-container bound receiver cycle",
                 "a = []\nd = {'items': a}\na.append(d.get)\n", "cyclic");

    expect_error("set rejects bound add receiver cycle", "s = set()\ns.add(s.add)\n", "cyclic");
    expect_output("method equality, identity and stable hash", R"(a = []
b = a.append
s = {b, a.append}
d = {b: a}
d.get(a.append).append(12)
print(a, b is b, b is a.append, b == a.append, b == [].append)
print(len(s), a.append in s)
)", "[12] True False True False\n1 True\n");

    if (failures != 0)
        std::cerr << failures << " container method check(s) failed\n";
    return failures ? 1 : 0;
}
