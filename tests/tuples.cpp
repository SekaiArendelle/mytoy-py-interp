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
    expect_output("displays and nested formatting", R"(print((), (1,), (1, 2), (1, 2,))
print(('hello',), (None, True, False), ((1,), (), [2, (3,)]))
print([(1, 2), (), ('x',)], ([1, 2], ['x']))
print(len(()), len((8,)), len((1, 2, 3)))
)", "() (1,) (1, 2) (1, 2)\n"
    "('hello',) (None, True, False) ((1,), (), [2, (3,)])\n"
    "[(1, 2), (), ('x',)] ([1, 2], ['x'])\n0 1 3\n");

    expect_output("grouping singleton and argument separators", R"(def pair(a, b):
    return [a, b]
print((7), ((7)), (7,), ((7,),))
print((1 + 2) * 3, (1 + 2,) * 3)
print(pair(1, 2), pair((1, 2), (3,)))
print([1, 2], [(1, 2)], [1, (2,), 3])
print(len(('ab')), len(('ab',)))
)", "7 7 (7,) ((7,),)\n9 (3, 3, 3)\n"
    "[1, 2] [(1, 2), (3,)]\n[1, 2] [(1, 2)] [1, (2,), 3]\n2 1\n");

    expect_output("bare comma assignment and return", R"(a = 1,
b = 1, 2
c = 1, 2,
print(a, b, c)
def empty():
    return ()
def single(x):
    return x,
def pair(x):
    return x, x + 1
def trailing(x):
    return x, x + 1,
print(empty(), single(4), pair(4), trailing(4))
def mark(x):
    print(x)
    return x
mark(1), mark(2),
(mark(3), mark(4))
print('done')
)", "(1,) (1, 2) (1, 2)\n() (4,) (4, 5) (4, 5)\n1\n2\n3\n4\ndone\n");

    expect_output("membership and structural equality", R"(print(2 in (1, 2, 3), 4 not in (1, 2, 3), 1 in ())
print((1, 2) in ((1, 2), (3,)), [1] in ([1],))
print(() == (), (1,) == (1,), (1, 2) != (2, 1), (1,) != (1, 2))
print((1,) == [1], () == [], ([1],) == ([1],))
print((True, 2) == (1, 2.0), ((1,),) == ((1,),))
)", "True True False\nTrue True\nTrue True True True\nFalse False True\nTrue True\n");

    expect_output("truth and lexicographic ordering", R"(print(not (), not (False,))
print((1,) < (1, 0), (2, 1) > (1, 9), () <= ())
)", "True False\nTrue True True\n");

    expect_output("indexing and slicing retain tuple type", R"(a = 0, 1, 2, 3, 4
print(a[0], a[-1], a[1:4], a[2:3], a[2:2])
print(a[:], a[::-1], a[::2], a[4:0:-2])
print(a[-100:100], a[100:], ()[:], ()[::-1])
print(a[None:None:-1], a[1:][0], ((7,),)[0][0])
print(a[:2] == (0, 1), a[:2] == [0, 1])
)", "0 4 (1, 2, 3) (2,) ()\n"
    "(0, 1, 2, 3, 4) (4, 3, 2, 1, 0) (0, 2, 4) (4, 2)\n"
    "(0, 1, 2, 3, 4) () () ()\n(4, 3, 2, 1, 0) 1 7\nTrue False\n");

    expect_output("tuple subscription keys", R"(d = {}
d[1, 2] = 7
d[1,] = 3
d[*[]] = 5
keys = [1, 2]
d[*keys] += 10
print(d[1, 2,], d[(1,)], d[()], d[a := 1, a + 1])
del d[1, *[2]]
print(len(d), (1, 2) in d)
)", "17 3 5 17\n2 False\n");
    expect_error("sequence rejects tuple key", "print([1][0,])\n");
    expect_output("concatenation repetition and rebinding", R"(a = (1,)
b = a
print(a + (2, 3), () + a, a + ())
print(a * 3, 3 * a, a * 0, a * -2, () * 5)
print((1, 2) * 2, (1,) * True, (1,) * False)
a += (2,)
print(a, b)
a *= 2
print(a, b)
)", "(1, 2, 3) (1,) (1,)\n(1, 1, 1) (1, 1, 1) () () ()\n"
    "(1, 2, 1, 2) (1,) ()\n(1, 2) (1,)\n(1, 2, 1, 2) (1,)\n");

    expect_output("iteration and unpacked displays", R"(total = 0
for item in (2, 3, 4):
    total += item
print(total)
for item in ():
    print('unreachable')
else:
    print('empty')
items = [1, 2]
print((*items,), (*(),), (0, *items, 3, *(4, 5)))
print((*range(3),), (*'ab',), [*(1, 2), 3])
a = *items,
print(a)
def expanded():
    return *items, 3
print(expanded())
)", "9\nempty\n(1, 2) () (0, 1, 2, 3, 4, 5)\n"
    "(0, 1, 2) ('a', 'b') [1, 2, 3]\n(1, 2)\n(1, 2, 3)\n");

    expect_output("display evaluation order and shallow elements", R"(def mark(x):
    print(x)
    return x
print((mark(1), *[mark(2), mark(3)], mark(4)))
child = [7]
a = (child,)
b = a * 2
c = a[:]
child += [8]
print(a, b, c)
print(a[0] is b[0], b[0] is b[1], c[0] is child)
)", "1\n2\n3\n4\n(1, 2, 3, 4)\n"
    "([7, 8],) ([7, 8], [7, 8]) ([7, 8],)\nTrue True True\n");

    expect_output("tuple comprehension sources and starred heads", R"(pairs = ((1, 2), (), (3,))
print([*pair for pair in pairs], [(x, x*x) for x in (2, 3)])
)", "[1, 2, 3] [(2, 4), (3, 9)]\n");
    expect_error("cycle through tuple", "a = []\na += [(a,)]\n");
    expect_error("positive out of bounds", "print((1,)[1])\n");
    expect_error("negative out of bounds", "print((1,)[-2])\n");
    expect_error("empty indexing", "print(()[0])\n");
    expect_error("noninteger index", "print((1,)['0'])\n");
    expect_error("zero slice step", "print((1,)[::0])\n");
    expect_error("mixed concatenation", "print((1,) + [2])\n");
    expect_error("reverse mixed concatenation", "print([1] + (2,))\n");
    expect_error("noninteger repetition", "print((1,) * 1.5)\n");
    expect_error("noniterable unpack", "print((*1,))\n");
    expect_error("star without comma", "print((*[1]))\n");
    expect_output("tuple assignment targets", R"(a, b = (1, 2)
print(a, b)
(a, b) = (3, 4)
print(a, b)
)", "1 2\n3 4\n");

    if (failures != 0)
        std::cerr << failures << " tuple check(s) failed\n";
    return failures ? 1 : 0;
}
