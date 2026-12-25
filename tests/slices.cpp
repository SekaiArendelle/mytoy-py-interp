#include "mytoy/runtime.hpp"

#include <exception>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {
int failures = 0;

void output(std::string_view source, std::string_view expected) {
    std::ostringstream out;
    try {
        mytoy::run(source, out);
        if (out.str() == expected)
            return;
        std::cerr << "Slice output mismatch:\n" << source
                  << "Expected: " << expected << "Actual: " << out.str() << '\n';
    } catch (std::exception const& ex) {
        std::cerr << "Unexpected slice exception: " << ex.what() << '\n' << source;
    }
    ++failures;
}

void error(std::string_view source, std::string_view message = {},
           std::string_view expected_output = {}) {
    std::ostringstream out;
    try {
        mytoy::run(source, out);
    } catch (std::runtime_error const& ex) {
        if (out.str() == expected_output &&
            std::string_view(ex.what()).find(message) != std::string_view::npos)
            return;
        std::cerr << "Unexpected slice diagnostic: " << ex.what() << '\n';
    } catch (std::exception const& ex) {
        std::cerr << "Wrong slice exception type: " << ex.what() << '\n';
    }
    std::cerr << "Expected slice error: " << message << '\n' << source;
    ++failures;
}
} // namespace

int main() {
    // All optional-field combinations, plus unchanged single-index behavior.
    output("a = [0, 1, 2, 3, 4, 5]\n"
           "print(a[:], a[2:], a[:3], a[1:4])\n"
           "print(a[::2], a[1::2], a[:5:2], a[1:5:2])\n"
           "print(a[::], a[2:4:], a[-1], 'abc'[1])\n"
           "print(a[1:][::2], a[:][2])\n",
           "[0, 1, 2, 3, 4, 5] [2, 3, 4, 5] [0, 1, 2] [1, 2, 3]\n"
           "[0, 2, 4] [1, 3, 5] [0, 2, 4] [1, 3]\n"
           "[0, 1, 2, 3, 4, 5] [2, 3] 5 b\n"
           "[1, 3, 5] 2\n");

    // Explicit None and a variable containing None have the omitted-field meaning.
    output("a = [0, 1, 2, 3, 4]\nn = None\n"
           "print(a[None:None:None], a[n:n:n], a[None:3], a[2:None])\n"
           "print(a[None:None:-1], a[n:n:-2], 'abc'[n:n:n])\n"
           "print(a[False:True], a[True::True])\n",
           "[0, 1, 2, 3, 4] [0, 1, 2, 3, 4] [0, 1, 2] [2, 3, 4]\n"
           "[4, 3, 2, 1, 0] [4, 2, 0] abc\n"
           "[0] [1, 2, 3, 4]\n");

    // Negative stop -1 is not the sentinel used by an omitted reverse stop.
    output("a = [0, 1, 2, 3, 4, 5]\n"
           "print(a[::-1], a[4:1:-1], a[-2::-2], a[:1:-2])\n"
           "print(a[:-1:-1], a[5:-1:-1], a[-1:None:-1])\n"
           "print(a[-5:-1], a[4:1], a[1:4:-1], a[2:2:-1])\n",
           "[5, 4, 3, 2, 1, 0] [4, 3, 2] [4, 2, 0] [5, 3]\n"
           "[] [] [5, 4, 3, 2, 1, 0]\n"
           "[1, 2, 3, 4] [] [] []\n");

    output("a = [0, 1, 2, 3, 4]\n"
           "print(a[-100:100], a[100:], a[:-100], a[100:200])\n"
           "print(a[100:-100:-1], a[-100:100:-1], a[-100::-1])\n"
           "print([][:], [][::-1], [][100:-100:-2])\n"
           "print(''[:] == '', ''[::-1] == '')\n",
           "[0, 1, 2, 3, 4] [] [] []\n"
           "[4, 3, 2, 1, 0] [] []\n"
           "[] [] []\nTrue True\n");

    // Copies own their outer list, but retain references to nested elements.
    output("a = [1, 2]\nb = a[:]\nprint(a is b, b)\n"
           "a += [3]\nprint(a, b)\nb += [4]\nprint(a, b)\n"
           "e = []\nprint(e is e[:])\n"
           "child = [7]\na = [child]\nb = a[::-1]\n"
           "print(a is b, a[0] is b[0])\nchild += [8]\nprint(a, b)\n",
           "False [1, 2]\n[1, 2, 3] [1, 2]\n[1, 2, 3] [1, 2, 4]\n"
           "False\nFalse True\n[[7, 8]] [[7, 8]]\n");

    // Slice by Unicode code points, not UTF-8 bytes or grapheme clusters.
    output("s = 'A\\u00e9\\U0001f600e\\u0301Z'\n"
           "print(len(s), s[1:3], s[::-1], s[::2])\n"
           "print(s[-5:-3], s[100:-100:-2], s[2:3][0])\n"
           "print(s[:None], s[None:None:-1])\n"
           "print('a\\x00b'[::-1] == 'b\\x00a')\n",
           "6 \xc3\xa9\xf0\x9f\x98\x80 Z\xcc\x81" "e\xf0\x9f\x98\x80\xc3\xa9" "A A\xf0\x9f\x98\x80\xcc\x81\n"
           "\xc3\xa9\xf0\x9f\x98\x80 Z" "e\xc3\xa9 \xf0\x9f\x98\x80\n"
           "A\xc3\xa9\xf0\x9f\x98\x80" "e\xcc\x81Z Z\xcc\x81" "e\xf0\x9f\x98\x80\xc3\xa9" "A\n"
           "True\n");

    // Avoid negating INT64_MIN or overflowing an index after the first element.
    output("a = [0, 1, 2, 3, 4]\n"
           "lo = -9223372036854775808\nhi = 9223372036854775807\n"
           "print(a[::hi], a[::lo], a[1::hi], a[3::lo])\n"
           "print(a[lo:hi], a[hi:lo:-1], a[lo:hi:-1], a[hi:lo])\n"
           "print(a[hi:lo:lo], a[lo:hi:hi], [][::lo])\n"
           "print('abc'[::hi], 'abc'[::lo], 'abc'[hi:lo:lo])\n",
           "[0] [4] [1] [3]\n"
           "[0, 1, 2, 3, 4] [4, 3, 2, 1, 0] [] []\n"
           "[4] [0] []\na c c\n");

    // Preserve mapped endpoints, not a stop reconstructed from the slice length.
    output("r = range(2, 12, 3)\n"
           "print(r[:], r[::2], r[::-1], r[1:3])\n"
           "print(r[3:1], r[1:3:-1], r[2:2:-2])\n"
           "print(range(7, 2)[:], range(7, 2)[::-1])\n"
           "print(range(10, -1, -3)[:], range(10, -1, -3)[::-1])\n",
           "range(2, 14, 3) range(2, 14, 6) range(11, -1, -3) range(5, 11, 3)\n"
           "range(11, 5, 3) range(5, 11, -3) range(8, 8, -6)\n"
           "range(7, 7) range(6, 6, -1)\n"
           "range(10, -2, -3) range(1, 13, 3)\n");

    output("r = range(10)\n"
           "print(r[None:None:None], r[False:True], r[True::True])\n"
           "print(r[-100:100:3], r[100:-100:-3], r[:-1:-1])\n"
           "print(r[::-1][1::3], r[1:9:2][::-1][1:])\n"
           "s = r[1:9:2]\nprint([*s], len(s), s[0], s[-1], 5 in s, 6 in s)\n"
           "print(s == range(1, 8, 2), [*range(0)[::-1]])\n",
           "range(0, 10) range(0, 1) range(1, 10)\n"
           "range(0, 10, 3) range(9, -1, -3) range(9, 9, -1)\n"
           "range(8, -1, -3) range(5, -1, -2)\n"
           "[1, 3, 5, 7] 4 1 7 True False\n"
           "True []\n");

    // These slices must remain lazy even when their length exceeds INT64_MAX.
    output("lo = -9223372036854775808\nhi = 9223372036854775807\n"
           "r = range(lo, hi)\ns = r[::2]\n"
           "print(r[:], s, s[0], s[-1])\n"
           "print(r[hi:], r[lo:hi], r[-3:])\n"
           "print(r[-3:][::-1], [*r[-3:]])\n"
           "print(range(hi, lo, -1)[::2])\n"
           "print(range(5)[::hi], range(5)[::lo])\n"
           "print(range(5)[lo:hi], range(5)[hi:lo:-1])\n",
           "range(-9223372036854775808, 9223372036854775807) "
           "range(-9223372036854775808, 9223372036854775807, 2) "
           "-9223372036854775808 9223372036854775806\n"
           "range(-1, 9223372036854775807) "
           "range(-1, -1) range(9223372036854775804, 9223372036854775807)\n"
           "range(9223372036854775806, 9223372036854775803, -1) "
           "[9223372036854775804, 9223372036854775805, 9223372036854775806]\n"
           "range(9223372036854775807, -9223372036854775808, -2)\n"
           "range(0, 5, 9223372036854775807) range(4, -1, -9223372036854775808)\n"
           "range(0, 5) range(4, -1, -1)\n");

    error("print(range(5)[::0])\n", "zero");
    error("print(range(0)[::False])\n", "zero");
    error("print(range(5)[1.0:])\n");
    error("print(range(5)[:'2'])\n");
    error("print(range(5)[::[]])\n");
    error("print(range(5)[:][5])\n");
    // Start, stop, and step arithmetic is checked even for empty slices.
    error("print(range(9223372036854775806, 9223372036854775807, 2)[1:0])\n",
          "overflow");
    error("print(range(9223372036854775806, 9223372036854775807, 2)[:])\n",
          "overflow");
    error("print(range(-9223372036854775808, 0)[::-1])\n", "overflow");
    error("print(range(0, 1, 9223372036854775807)[::2])\n", "overflow");
    error("print(range(0, -1, -9223372036854775808)[0:0:-1])\n", "overflow");
    error("print(range(0, 0, 9223372036854775807)[::2])\n", "overflow");

    // Each expression is evaluated exactly once, from base through step.
    output("def mark(label, value):\n    print(label)\n    return value\n"
           "print(mark('base', [0, 1, 2, 3])[mark('start', 1):"
           "mark('stop', 4):mark('step', 2)])\n",
           "base\nstart\nstop\nstep\n[1, 3]\n");

    output(R"(a = [0, 3, 4]
b = a
a[1:0] = [1, 2]
print(b)
a[3:4] = range(5, 8)
print(b)
a[1:-1] = [9]
print(b)
a[1:2] = a
print(b)
)", "[0, 1, 2, 3, 4]\n[0, 1, 2, 5, 6, 7, 4]\n[0, 9, 4]\n[0, 0, 9, 4, 4]\n");

    output(R"(a = list(range(5))
a[::-1] = a
print(a)
a[1::2] = [7, 8]
print(a)
)", "[4, 3, 2, 1, 0]\n[4, 7, 2, 8, 0]\n");
    output(R"(a = list(range(6))
b = a
a[:] = a
a[99:-1:-2] = []
print(b)
a[99:-99:-2] = (10, 11, 12)
print(b)
a[-2::-2] = range(20, 23)
print(b)
del a[99:-1:-2]
print(b)
del a[-2:-99:-2]
print(b)
)", "[0, 1, 2, 3, 4, 5]\n[0, 12, 2, 11, 4, 10]\n[22, 12, 21, 11, 20, 10]\n"
    "[22, 12, 21, 11, 20, 10]\n[12, 11, 10]\n");
    error("a = [1, 2, 3]\na[::2] = a\n", "replacement length");
    error("a = [1]\na[::0] = [2]\n");
    error("a = [1, 2, 3]\na[::2] = [4]\n");
    error("a = [1, 2]\na[::-1] = [3, 4, 5]\n");
    error("a = []\na[:] = [a]\n");
    error("a = [1]\na[:] = range(-9223372036854775808, 9223372036854775807)\n");

    // Read the old tail, then resolve the negative bound again for writeback.
    output(R"(a = [0, 1, 2]
def resize():
    a.append(3)
    return [4]
a[-1:] += resize()
print(a)
a[1:3] *= 2
print(a)
)", "[0, 1, 2, 2, 4]\n[0, 1, 2, 1, 2, 2, 4]\n");

    output(R"(a = [0, 1, 2]
def mark(label, value):
    print(label)
    return value
mark('base', a)[mark('start', 1):mark('stop', 2):mark('step', 1)] = mark('rhs', [3])
mark('base', a)[mark('start', 1):mark('stop', 2):mark('step', 1)] += mark('rhs', [4])
print(a)
)", "rhs\nbase\nstart\nstop\nstep\nbase\nstart\nstop\nstep\nrhs\n[0, 3, 4, 2]\n");

    output(R"(a = list(range(10))
b = a
del a[8:1:-3]
print(b)
del [a[1:3], a[::2]]
print(b)
del a[9:1], a[1:9:-1]
print(a)
del a[::-9223372036854775808]
print(a)
del a[:]
print(b)
)", "[0, 1, 3, 4, 6, 7, 9]\n[4, 7]\n[4, 7]\n[4]\n[]\n");
    output(R"(a = [1, 2, 3]
def mark(label, value):
    print(label)
    return value
del mark('base', a)[mark('start', 0):mark('stop', 3):mark('step', 2)]
print(a)
)", "base\nstart\nstop\nstep\n[2]\n");
    // Compare reverse compaction with filtering the original indices, without slicing.
    output(R"(original = [[i] for i in range(10)]
for start in range(10):
    for stop in range(-1, 10):
        for step in range(-12, 0):
            a = list(original)
            bound = None if stop == -1 else stop
            del a[start:bound:step]
            expected = [[i] for i in range(10) if i not in range(start, stop, step)]
            if a != expected:
                print(start, stop, step, a, expected)
)", "");
    // Pair raw bounds with their expected reverse indices for length 5.
    // None defaults to 4 for start but -1 for stop; explicit -1 always means 4.
    output(R"(bounds = [(-99, -1), (-6, -1), (-5, 0), (-3, 2), (-1, 4), (0, 0), (5, 4), (99, 4)]
for start, first in [(None, 4)] + bounds:
    for stop, limit in [(None, -1)] + bounds:
        for step in [-1, -2, -5, -9223372036854775808]:
            # Walk the expected indices directly, without slice or range membership.
            written = [0, 1, 2, 3, 4]
            expected_write = [0, 1, 2, 3, 4]
            replacement = []
            index = first
            while index > limit:
                value = 10 + len(replacement)
                replacement.append(value)
                expected_write[index] = value
                index += step
            written[start:stop:step] = replacement
            if written != expected_write:
                print('write', start, stop, step, written, expected_write)
            a = [[0], [1], [2], [3], [4]]
            del a[start:stop:step]
            expected = [[i] for i in [0, 1, 2, 3, 4] if expected_write[i] == i]
            if a != expected:
                print('delete', start, stop, step, a, expected)
)", "");
    error("del [1, 2][::0]\n", "zero");
    error("del (1, 2)[:]\n", "slice deletion");
    error("del [1, 2][1.0:]\n");
    error("print([1, 2][::0])\n", "zero");
    error("print('abc'[::0])\n", "zero");
    error("print([][::0])\n", "zero");
    error("print(''[::False])\n", "zero");
    error("print([1][1.0:])\n");
    error("[1][1.0:print('stop'):print('step')]\n", "", "stop\nstep\n");
    error("print([1][:1.0])\n");
    error("print([1][::1.0])\n");
    error("print('abc'['1':])\n");
    error("print('abc'[:[]])\n");
    error("print('abc'[::'1'])\n");
    error("print(1[:])\n");
    error("print([1][None])\n");
    error("print([1][1:2:3:4])\n");

    if (failures)
        std::cerr << failures << " slice checks failed\n";
    return failures ? 1 : 0;
}
