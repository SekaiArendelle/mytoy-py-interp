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
        if (output.str() != expected) {
            ++failures;
            std::cerr << label << ": output mismatch\nexpected:\n"
                      << expected << "actual:\n" << output.str() << '\n';
        }
    } catch (std::exception const& error) {
        ++failures;
        std::cerr << label << ": unexpected exception: " << error.what() << '\n';
    }
}

void expect_error(std::string_view label, std::string_view source,
                  std::string_view diagnostic = {}) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
        ++failures;
        std::cerr << label << ": expected std::runtime_error\n";
    } catch (std::runtime_error const& error) {
        auto message = std::string_view{error.what()};
        if (message.empty() || message.find(diagnostic) == std::string_view::npos) {
            ++failures;
            std::cerr << label << ": unexpected diagnostic: " << message << '\n';
        }
    } catch (std::exception const& error) {
        ++failures;
        std::cerr << label << ": wrong exception type: " << error.what() << '\n';
    }
}

} // namespace

int main() {
    expect_output("lazy generator protocol and calls", R"(g = (x*x for x in range(10) if x % 2)
print(iter(g) is g, next(g), g.__next__(), list(g), next(g, None))
print(sum(x*x for x in range(5)), list((x for x in ())))
print(list(zip((x for x in '猫🙂'), range(5))))
)", "True 1 9 [25, 49, 81] None\n30 []\n[('猫', 0), ('🙂', 1)]\n");
    expect_output("generator early outer and late inner binding", R"(events = []
def rows():
    events.append('outer')
    return [(1, 2), (3, 4)]
x = 30
limit = 0
g = ((x, y, z) for x, y in rows() if x > limit for z in range(n) if z)
print(events, x)
n = 3
print(next(g))
limit = 1
n = 2
print(list(g), x)
)", "['outer'] 30\n(1, 2, 1)\n[(1, 2, 2), (3, 4, 1)] 30\n");
    expect_output("escaped generator scopes", R"(def make(n):
    g = (i + n for i in range(n))
    n = 10
    return g
print(list(make(3)))
a = [(i + j for j in range(i)) for i in [1, 2]]
print(list(a[0]), list(a[1]))
b = list((i for j in [0]) for i in [3, 4])
print(next(b[0]), next(b[1]))
)", "[10, 11, 12]\n[2] [2, 3]\n4 4\n");
    expect_output("generator walrus and starred head", R"(def f():
    x = 10
    g = (x := i for i in range(3))
    print(x, next(g), x, list(g), x)
f()
r = iter(range(3))
g = (*row for row in [[], r, '猫🙂'])
print(next(g), next(r), list(g))
print(next(i for i in range(2000000)))
)", "10 0 0 [1, 2] 2\n0 1 [2, '猫', '🙂']\n0\n");
    expect_output("generator escapes aborted eager comprehension", R"(saved = []
def f(x):
    return [(saved.append((i for j in [0])), next(iter([]))) for i in [42]]
print(list(map(f, [0])), next(saved[0]))
)", "[] 42\n");
    expect_output("starred conditional generator heads", R"(print(list(*[x] if x else [] for x in range(3)))
print(list((*[x] if x else [] for x in range(3))))
)", "[1, 2]\n[1, 2]\n");
    expect_error("generator mixed nesting", "r = range(1)\nfor i in range(128): r = zip(r)\ng = (x for x in r)\n", "nesting too deep");
    expect_error("generator inner nesting", "r = range(1)\nfor i in range(128): r = zip(r)\nnext(x for i in [0] for x in r)\n", "nesting too deep");
    expect_error("generator cycle through outer cursor", "a = []\ng = (x for x in a)\na.append(g)\n", "cyclic lists");
    expect_error("generator cycle through expanded cursor", "a = [1]\ng = (*a for x in [0])\nnext(g)\na.append(g.__next__)\n", "cyclic lists");
    expect_error("generator cycle through captured target", "a = []\ng = [(x for i in [0]) for x in [a]][0]\na.append(g)\n", "cyclic lists");
    expect_output("generator nested ownership release", "g = None\nfor i in range(3000): g = (x for x in [g])\ng = None\nprint(g)\n", "None\n");
    expect_output("generator names survive frame release", R"(g = (x for x in [])
print(g.__name__, g.__qualname__)
list(g)
print(g.__name__, g.__qualname__)
def outer():
    def make():
        return [((x for x in [i]) for i in [1]) for j in [0]][0]
    return make
alias = outer()
g = alias()
child = next(g)
g.close()
print(g.__name__, g.__qualname__)
print(child.__qualname__, list(child))
)", "<genexpr> <genexpr>\n<genexpr> <genexpr>\n<genexpr> outer.<locals>.make.<locals>.<genexpr>\nouter.<locals>.make.<locals>.<genexpr>.<genexpr> [1]\n");
    expect_output("generator names in defaults and global definitions", R"(def outer():
    global make
    def make(g=(x for x in [])):
        return g.__qualname__, (x for x in []).__qualname__
outer()
print(make())
)", "('outer.<locals>.<genexpr>', 'make.<locals>.<genexpr>')\n");
    expect_output("nonlocal definition retains lexical generator names", R"(def outer():
    make = None
    def install():
        nonlocal make
        def make():
            return ((g.__qualname__, (i for i in []).__qualname__) for g in [(j for j in [])])
    install()
    return make
print(next(outer()()))
)", "('outer.<locals>.install.<locals>.make.<locals>.<genexpr>', 'outer.<locals>.install.<locals>.make.<locals>.<genexpr>.<genexpr>')\n");
    expect_error("plain iterator has no generator name", "iter([]).__name__\n", "no attribute");
    expect_output("generator names stay writable independently of lexical scope", R"(g = ((j for j in [i]) for i in [1])
a = g
label = 'changed'
g.__name__ = label
a.__qualname__ = 'public'
print(a.__name__ is label, repr(g))
child = next(a)
print(child.__qualname__, list(child))
g.close()
g.__qualname__ += '.done'
print(a.__name__, a.__qualname__, list(g))
empty = (i for i in [])
list(empty)
empty.__name__ = 'empty'
print(empty.__name__, empty.__qualname__)
)", "True <generator object public>\n<genexpr>.<genexpr> [1]\nchanged public.done []\nempty <genexpr>\n");
    expect_error("invalid generator name", "g = (x for x in [])\ng.__name__ = 1", "string object");
    expect_error("cannot delete generator qualname", "g = (x for x in [])\ndel g.__qualname__", "string object");
    expect_error("ordinary iterator name write", "iter([]).__name__ = 'x'", "assignment target");
    expect_error("plain iterator has no generator qualname", "iter([]).__qualname__\n", "no attribute");
    expect_output("generator expression never delegates", R"(g = (g.gi_yieldfrom for i in [1])
print(g.gi_yieldfrom, next(g) is None, g.gi_yieldfrom)
print(next(g, 'done'), g.gi_yieldfrom)
r = (i for i in range(3))
g = (*row for row in [r])
print(next(g), g.gi_yieldfrom, g.send(42), g.gi_yieldfrom)
print(g.close(), g.gi_yieldfrom, next(r))
)", "None True None\ndone None\n0 None 1 None\nNone None 2\n");
    expect_error("generator delegation read only", "g = (x for x in [])\ng.gi_yieldfrom = None\n", "assignment target");
    expect_error("iterator has no generator delegation", "iter([]).gi_yieldfrom\n", "no attribute");
    expect_output("generator state across send and exhaustion", R"(def show(g):
    print(g.gi_state, g.gi_running, g.gi_suspended)
    return 7
g = (show(g) for i in range(2))
show(g)
print(g.send(None))
show(g)
print(next(g))
show(g)
print(next(g, None))
show(g)
)", "GEN_CREATED False False\nGEN_RUNNING True False\n7\nGEN_SUSPENDED False True\nGEN_RUNNING True False\n7\nGEN_SUSPENDED False True\nNone\nGEN_CLOSED False False\n");
    expect_output("generator state after close", R"(g = (x for x in [])
g.close()
print(g.gi_state, g.gi_running, g.gi_suspended)
g = (*row for row in [[1, 2]])
print(next(g), g.gi_state, g.send(42), g.gi_suspended, g.close(), g.gi_state, g.gi_suspended)
print(next(g, None), next(g, None), g.gi_state)
)", "GEN_CLOSED False False\n1 GEN_SUSPENDED 2 True None GEN_CLOSED False\nNone None GEN_CLOSED\n");
    expect_error("generator running read only", "g = (x for x in [])\ng.gi_running = False\n", "assignment target");
    expect_error("generator suspended read only", "g = (x for x in [])\ng.gi_suspended = True\n", "assignment target");
    expect_error("iterator has no running flag", "iter([]).gi_running\n", "no attribute");
    expect_error("iterator has no suspended flag", "iter([]).gi_suspended\n", "no attribute");
    expect_error("generator state read only", "g = (x for x in [])\ng.gi_state = 1\n", "assignment target");
    expect_error("iterator has no generator state", "iter([]).gi_state\n", "no attribute");
    expect_output("generator send shares progress", R"(g = (x for x in range(8) if x % 2)
push = g.send
print(push(None), next(g), push(42), g.send(g), list(g))
g = (*row for row in [[1, 2], [], [3]])
print(next(g), g.send('ignored'), g.send(False), list(g))
)", "1 3 5 7 []\n1 2 3 []\n");
    expect_output("saved send retains generator", R"(push = (x for x in range(3)).send
print(list(map(push, [None, 0, False, 1])))
)", "[0, 1, 2]\n");
    expect_output("saved send stops after close without consuming input", R"(r = iter([1, 2])
g = (x for x in r)
push = g.send
print(push(None), g.close(), list(map(push, [42])), next(r))
)", "1 None [] 2\n");
    expect_error("saved send after close", "g = (x for x in [1, 2])\npush = g.send\npush(None)\ng.close()\npush(42)\n", "StopIteration");
    expect_error("generator send before start", "(x for x in []).send(False)\n", "just-started generator");
    expect_error("generator send closed", "g = (x for x in [1])\ng.close()\ng.send(1)\n", "StopIteration");
    expect_error("generator send exhausted", "g = (x for x in [])\nlist(g)\ng.send(None)\n", "StopIteration");
    expect_error("generator send running", "g = (g.send(1) for x in [1])\nnext(g)\n", "already executing");
    expect_error("generator send missing", "(x for x in []).send()\n", "one argument");
    expect_error("generator send extra", "(x for x in []).send(None, None)\n", "one argument");
    expect_error("generator send keyword", "(x for x in []).send(value=None)\n", "keyword");
    expect_error("plain iterator send", "iter([]).send\n", "no attribute");
    expect_error("generator send cycle", "a = []\na.append((x for x in a).send)\n", "cyclic lists");
    expect_output("generator close before start and after exhaustion", R"(r = iter([1, 2])
g = (missing for x in r)
print(g.close(), g.close(), next(g, 'done'), next(r))
g = (x for x in r)
print(list(g), g.close(), list(g), iter(g) is g)
)", "None None done 1\n[2] None [] True\n");
    expect_output("saved close releases cursor but not shared input", R"(r = (x for x in range(4))
g = (*row for row in [r])
stop = g.close
pull = g.__next__
g = None
print(pull(), stop(), stop(), list(iter(pull, None)), list(r))
a = [1, 2]
g = (x for x in a)
print(next(g), g.close())
a.append(g)
print(len(a), list(g))
)", "0 None None [] [1, 2, 3]\n1 None\n3 []\n");
    expect_output("generator close preserves escaped scopes", R"(g = ((i + j for j in range(2)) for i in [10, 20])
child = next(g)
print(g.close(), list(child), list(g))
)", "None [10, 11] []\n");
    expect_output("closed parent releases captured targets after last child", R"(a = []
g = ((x for i in [0]) for x in [a])
child = next(g)
g.close()
child.close()
a.append(g)
b = []
h = ((x for i in [0]) for x in [b])
child = next(h)
print(next(h, None), list(child))
b.append(h)
print(len(a), len(b))
)", "None [[]]\n1 1\n");
    expect_output("child closes suspended parent and reads target", R"(g = (((g.close(), x) for j in range(2)) for x in [7, 8])
child = next(g)
print(list(child), list(g))
)", "[(None, 7), (None, 7)] []\n");
    expect_error("generator close reentry", "g = (g.close() for x in [1])\nnext(g)\n", "already executing");
    expect_error("generator close args", "(x for x in []).close(1)\n", "no arguments");
    expect_error("generator close keyword", "(x for x in []).close(x=1)\n", "keyword");
    expect_error("plain iterator close", "iter([]).close()\n", "no attribute");
    expect_error("generator close method cycle", "a = []\ng = (x for x in a)\na.append(g.close)\n", "cyclic lists");
    expect_error("generator eager iterable", "g = (x for x in 1)\n", "not iterable");
    expect_error("generator body stop", "next((next(iter([])) for x in [1]), 9)\n", "generator raised StopIteration");
    expect_error("generator reentry", "g = (next(g) for i in [1])\nnext(g)\n", "already executing");
    expect_error("generator target rebind", "g = (i := 1 for i in [1])\n", "cannot rebind");
    expect_error("generator argument comma", "sum(x for x in [1], 0)\n");
    expect_error("generator argument second", "print(1, x for x in [1])\n");
    expect_output("list and range comprehensions", R"(print([x * x for x in [3, 1, 2]])
print([x + 1 for x in range(4)])
print([x for x in range(5, 0, -2)])
print([missing for x in []])
print([x for x in range(0)])
)", "[9, 1, 4]\n[1, 2, 3, 4]\n[5, 3, 1]\n[]\n[]\n");

    expect_output("filters and short circuit", R"(print([x for x in range(7) if x % 2 == 0 if x > 1])
print([10 // x for x in [0, 1, 2] if x != 0])
print([missing for x in [1, 2] if False])
print([x for x in [0, 1, 2, 3] if x and x < 3])
)", "[2, 4, 6]\n[10, 5]\n[]\n[1, 2]\n");

    expect_output("dependent clauses preserve nesting order", R"(print([x * 10 + y for x in [1, 2] for y in range(x)])
print([x * 10 + y for x in range(4) if x > 1 for y in range(x) if y != 1])
print([missing for x in [1] if False for y in missing])
print([x for x in [1, 2] for y in []])
)", "[10, 20, 21]\n[20, 30, 32]\n[]\n[]\n");

    expect_output("nested and conditional result expressions", R"(print([[y + x for y in range(2)] for x in range(3)])
print([x if x > 1 else 0 for x in range(4)])
)", "[[0, 1], [1, 2], [2, 3]]\n[0, 0, 2, 3]\n");

    expect_output("comprehension bindings are isolated", R"(x = 99
y = 88
print([x + y for x in [1, 2] for y in [3, 4]])
print(x, y)
print([x for x in []])
print(x)
xs = [2, 4]
print([xs + 1 for xs in xs])
print(xs)
)", "[4, 5, 5, 6]\n99 88\n[]\n99\n[3, 5]\n[2, 4]\n");

    expect_output("comprehension sees function locals", R"(def collect(offset):
    x = 50
    result = [x + offset for x in range(3)]
    print(x)
    return result
print(collect(10))
)", "50\n[10, 11, 12]\n");

    expect_output("PEP 798 unpacking comprehension", R"(groups = [[1, 2], [], [3], [4, 5]]
print([*xs for xs in groups])
print([*xs for xs in []])
print([*xs for xs in groups if len(xs) > 1])
print([*range(x) for x in [0, 3, 2]])
print([*[x, x + 10] for x in range(3)])
)", "[1, 2, 3, 4, 5]\n[]\n[1, 2, 4, 5]\n[0, 1, 2, 0, 1]\n[0, 10, 1, 11, 2, 12]\n");

    expect_output("unpacking with dependent clauses and filters", R"(print([*[x, y] for x in [1, 2] for y in range(x) if y == 0])
print([*missing for x in [1] if False])
xs = [9]
print([*xs for xs in [[1], [2, 3]]])
print(xs)
)", "[1, 0, 2, 0]\n[]\n[1, 2, 3]\n[9]\n");

    expect_output("unpacking target spellings", R"(print([a + b for a, b in [(1, 2), [3, 4]]])
print([a + b for (a, b,) in [[5, 6]]])
print([a + b for [a, b,] in [(7, 8)]])
print([a for a, in [[9], [10]]])
print([a for ((a)) in [11]])
print([a for a, [a] in [(1, [2])]])
print([1 for (), [] in [((), [])]])
)", "[3, 7]\n[11]\n[15]\n[9, 10]\n[11]\n[2]\n[1]\n");

    expect_output("nested starred targets and filters", R"(rows = [(1, [2, 3, 4], 5), (6, [7]), (8, [9, 10], 11, 12)]
print([(a, b, c, d) for a, [b, *c], *d in rows if c if a < 8])
print([(a, b, c, d, e) for [(a, *b), *c, (d, *e)] in [[(1, 2), 3, 4, (5, 6)]]])
print([(a, b) for *[a, b], in [(7, 8)]])
print([(a, b) for *(a, b), in [(9, 10)]])
print([(head, last) for *head, last in [(1, 2), (3,)]])
print([(a, middle, b) for a, *middle, b in [(1, 2), (3, 4, 5)]])
print([rest for a, *rest in ['a\u03bbz', 'b']])
)", "[(1, 2, [3, 4], [5])]\n[(1, [2], [3, 4], 5, [6])]\n"
    "[(7, 8)]\n[(9, 10)]\n[([1], 2), ([], 3)]\n[(1, [], 2), (3, [4], 5)]\n"
    "[['\xce\xbb', 'z'], []]\n");

    expect_output("PEP 798 result unpacking with target unpacking", R"(print([*rest for tag, *rest in [(0, 1, 2), (1,), (2, 3)]])
print([*rest for tag, [first, *rest] in [(1, [2, 3, 4]), (0, [5, 6])] if tag])
print([*rest for a, *rows in [(1, [2, 3], [4]), (5, [6, 7])] for b, *rest in rows if a < b])
print([*missing for a, [b] in [(1, [2])] if False])
)", "[1, 2, 3]\n[3, 4]\n[3, 7]\n[]\n");

    expect_output("dependent unpacking clauses preserve order", R"(print([(a, b, rest) for a, rows in [(1, [(2, 3), (4,)]), (5, [(6, 7, 8)])] for b, *rest in rows if b > a])
print([a + b + c for a, [b] in [(1, [2]), (3, [4])] if a < 3 for c, in [(b,), (b + 1,)]])
print([missing for a, b in [(1, 2)] if False for c, [d] in missing])
)", "[(1, 2, [3]), (1, 4, []), (5, 6, [7, 8])]\n[5, 6]\n[]\n");

    expect_output("all nested comprehension bindings are isolated", R"(a = 90
b = 80
rest = [70]
print([(a, b, rest) for a, [b, *rest] in [(1, [2, 3])]])
print(a, b, rest)
print([a for a, [b, *rest] in []])
print(a, b, rest)
rows = [(4, 5)]
print([rows + b for rows, b in rows])
print(rows)
def collect(rows):
    a = 60
    result = [(a, rest) for a, *rest in rows]
    print(a)
    return result
print(collect([(6, 7, 8)]))
)", "[(1, 2, [3])]\n90 80 [70]\n[]\n90 80 [70]\n[9]\n[(4, 5)]\n60\n[(6, [7, 8])]\n");

    expect_output("comprehension target does not make enclosing function local", R"(x = 9
def collect():
    print(x)
    result = [x for a, [x] in [(1, [2])]]
    print(x)
    return result
print(collect())
)", "9\n9\n[2]\n");

    expect_error("later nested comprehension target is unbound local",
                 "y = 9\nprint([y for a, b in [(1, 2)] if y for c, [y] in [(3, [4])]])\n", "unbound");
    expect_error("later starred comprehension target is unbound local",
                 "rest = [9]\nprint([rest for a, in [(1,)] if rest for b, *rest in [(2, 3)]])\n", "unbound");
    expect_error("nested local unbound in later iterable",
                 "y = [(2,)]\nprint([y for a, in [(1,)] for [y] in y])\n", "unbound");
    expect_error("nested target does not leak",
                 "result = [a for a, [b] in [(1, [2])]]\nprint(b)\n");
    expect_error("starred target does not leak",
                 "result = [a for a, *rest in [(1, 2)]]\nprint(rest)\n");
    expect_error("comprehension too few", "print([a for a, b in [[1]]])\n");
    expect_error("comprehension too many", "print([a for a, b in [(1, 2, 3)]])\n");
    expect_error("singleton target empty value", "print([a for a, in [[]]])\n");
    expect_error("empty target nonempty value", "print([1 for [] in [[1]]])\n");
    expect_error("comprehension star minimum", "print([a for a, *b, c in [[1]]])\n");
    expect_error("nested target too few", "print([a for a, [b, c] in [(1, [2])]])\n");
    expect_error("nested target too many", "print([a for a, [b] in [(1, [2, 3])]])\n");
    expect_error("nested star minimum", "print([a for a, [b, *c, d] in [(1, [])]])\n");
    expect_error("noniterable target value", "print([a for a, b in [1]])\n");
    expect_error("nested noniterable target value", "print([a for a, [b] in [(1, 2)]])\n");
    expect_error("unpacking precedes filter", "print([a for a, b in [[1]] if False])\n");
    expect_error("later generator wrong count", "print([a for a, in [(1,)] for b, c in [[2]]])\n");
    expect_error("bare starred comprehension target", "print([a for *a in []])\n");
    expect_error("parenthesized bare star target", "print([a for (*a) in []])\n");
    expect_error("duplicate tuple stars", "print([a for *a, *b in []])\n");
    expect_error("duplicate nested stars", "print([a for a, [*b, *c] in []])\n");
    expect_error("literal comprehension target", "print([a for a, 1 in []])\n");
    expect_error("expression comprehension target", "print([a for [a + b] in []])\n");
    expect_output("attribute comprehension target", R"(def f(): pass
print([f.x for f.x in [1, 2]], f.x, [a for a.b in []])
)", "[1, 2] 2 []\n");
    expect_output("index comprehension target", "a = [0]\nprint([a[0] for [a[0]] in [[1],[2]]])\n", "[1, 2]\n");
    expect_output("starred index comprehension target", "a = [0]\nprint([a[0] for *a[0], in [(1,2)]])\n", "[[1, 2]]\n");

    std::string deep_comprehension = "print([x";
    for (int clause = 0; clause < 4000; ++clause) {
        deep_comprehension += " for x in [0]";
    }
    deep_comprehension += "])\n";
    expect_output("4000 consecutive clauses execute iteratively",
                  deep_comprehension, "[0]\n");

    expect_output("outer iterable uses enclosing scope", R"(y = [1, 2]
print([y for x in y for y in [x + 10]])
print(y)
def collect(x):
    return [x for x in x]
print(collect([3, 4]))
)", "[11, 12]\n[1, 2]\n[3, 4]\n");

    expect_output("list iterator observes append through augmented assignment", R"(xs = [1, 2]
def grow(items):
    items += [3]
    return True
print([x for x in xs if x != 1 or grow(xs)])
print(xs)
)", "[1, 2, 3]\n[1, 2, 3]\n");

    expect_error("later target is local even before its clause",
                 "y = 9\nprint([y for x in [1] if y for y in [2]])\n", "unbound");

    expect_error("new target does not leak",
                 "result = [item for item in [1]]\nprint(item)\n");
    expect_error("empty target does not leak",
                 "result = [item for item in []]\nprint(item)\n");
    expect_error("invalid outer iterable", "print([x for x in 42])\n");
    expect_error("invalid inner iterable",
                 "print([y for x in [1] for y in x])\n");
    expect_error("invalid unpacked iterable",
                 "print([*xs for xs in [[1], 2]])\n");
    expect_error("missing comprehension result", "print([for x in []])\n");
    expect_error("missing target", "print([x for in []])\n");
    expect_error("missing in", "print([x for x [1]])\n");
    expect_error("missing iterable", "print([x for x in ])\n");
    expect_error("missing filter", "print([x for x in [1] if])\n");
    expect_error("incomplete second clause",
                 "print([x for x in [1] for])\n");
    expect_error("missing closing bracket", "print([x for x in [1])\n");
    expect_error("mixed list items and comprehension",
                 "print([0, x for x in [1]])\n");
    expect_error("comprehension trailing comma",
                 "print([x for x in [1],])\n");
    expect_error("missing unpacked expression", "print([* for x in []])\n");
    expect_error("double star list comprehension",
                 "print([**x for x in []])\n");

    if (failures != 0) {
        std::cerr << failures << " comprehension test(s) failed\n";
        return 1;
    }
    std::cout << "Comprehension tests passed\n";
    return 0;
}
