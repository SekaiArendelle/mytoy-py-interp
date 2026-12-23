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
    expect_output("extend returns None and preserves aliases", R"(a = [0]
alias = a
child = [1]
print(a.extend([child, None]) is None)
child.append(2)
print(a, alias, a is alias, a[1] is child)
print(a.extend([]), a.extend(()), a.extend(''), a.extend({}))
print(a)
)", "True\n[0, [1, 2], None] [0, [1, 2], None] True True\nNone None None None\n[0, [1, 2], None]\n");

    expect_output("self extension snapshots once including aliases", R"(a = [1, 2]
alias = a
print(a.extend(a), a)
print(a.extend(alias), alias)
b = []
print(b.extend(b), b)
child = []
c = [child]
c.extend(c)
print(len(c), c[0] is child, c[1] is child)
)", "None [1, 2, 1, 2]\nNone [1, 2, 1, 2, 1, 2, 1, 2]\nNone []\n2 True True\n");

    expect_output("extend Unicode dict tuple range and set iterables", R"(a = []
a.extend('a\u03bb\U0001f600')
print(len(a), a == ['a', '\u03bb', '\U0001f600'])
a = []
a.extend({'first': 10, 'second': 20})
a.extend((3, None, True))
a.extend(range(5, -1, -2))
a.extend(range(0))
print(a)
a = []
a.extend({7})
print(a)
a = []
a.extend(range(-9223372036854775807 - 1, 9223372036854775807, 9223372036854775807))
print(a)
)", "3 True\n['first', 'second', 3, None, True, 5, 3, 1]\n[7]\n[-9223372036854775808, -1, 9223372036854775806]\n");

    expect_output("pop default positive negative and boolean indices", R"(a = [10, 20, 30, 40, 50, 60]
alias = a
print(a.pop(), a.pop(0), a.pop(-2))
print(a, alias, a is alias)
print(a.pop(True), a.pop(False), a.pop(-1), a)
b = [1, 2, 3]
print(b.pop(-3), b)
)", "60 10 40\n[20, 30, 50] [20, 30, 50] True\n30 20 50 []\n1 [2, 3]\n");

    expect_output("pop transfers nested object identity", R"(child = [1]
a = [child, None]
print(a.pop() is None)
removed = a.pop()
print(removed is child, a)
removed.extend((2, 3))
print(child)
)", "True\nTrue []\n[1, 2, 3]\n");

    expect_output("escaped methods retain and share original receiver", R"(a = [1, 2]
old = a
extend = a.extend
pop = a.pop
methods = [extend, pop]
a = [99]
print(methods[0]((3, 4)), methods[1](), old, a)
old.append(5)
print(pop(0), old)
def escape():
    items = [7]
    return (items.extend, items.pop)
f = escape()
print(f[0]([8]), f[1](), f[1]())
print(extend == old.extend, pop == old.pop, extend == pop)
)", "None 4 [1, 2, 3] [99]\n1 [2, 3, 5]\nNone 8 7\nTrue True False\n");

    expect_output("nested method calls and loops", R"(a = []
for i in range(3):
    a.extend((i, i + 10))
print(a)
b = []
while a:
    b.extend([a.pop()])
print(a, b)
a = [[1, 2], [3]]
a[0].extend(a.pop())
print(a, a[0].pop())
a.extend([a.pop()])
print(a)
)", "[0, 10, 1, 11, 2, 12]\n[] [12, 2, 11, 1, 10, 0]\n[[1, 2]] 3\n[[1, 2]]\n");

    expect_output("receiver and arguments evaluated once in order", R"(a = [1, 2]
def receiver():
    print('receiver')
    return a
def argument(value):
    print('argument')
    return value
print(receiver().extend(argument((3, 4))))
print(receiver().pop(argument(0)))
print(a)
)", "receiver\nargument\nNone\nreceiver\nargument\n1\n[2, 3, 4]\n");

    expect_output("argument unpacking", R"(a = [1]
print(a.extend(*[(2, 3)], **{}), a.pop(*[]), a.pop(*(0,), **{}))
print(a)
)", "None 3 1\n[2]\n");

    expect_error("extend missing iterable", "[].extend()\n");
    expect_error("extend too many arguments", "[].extend([], [])\n");
    expect_error("extend keyword rejected", "[].extend(iterable=[])\n");
    expect_error("extend noniterable integer", "[].extend(1)\n");
    expect_error("extend noniterable None", "[].extend(None)\n");
    expect_error("extend noniterable boolean", "[].extend(True)\n");
    expect_output("extension boundary and self alias", R"(a = []
a.extend(range(1000000))
print(len(a), a.pop())
b = [1, 2]
c = b
b += c
print(b is c, c)
)", "1000000 999999\nTrue [1, 2, 1, 2]\n");
    expect_error("descending excessive range", "[].extend(range(1000001, 0, -1))\n", "range too large");
    expect_error("extend excessive range", "[].extend(range(1000001))\n", "range too large");
    expect_error("augmented extension limit", "a = []\na += range(1000001)\n", "range too large");
    expect_error("extend extreme range", "[].extend(range(-9223372036854775807 - 1, 9223372036854775807))\n");
    expect_error("escaped extend validates arguments", "f = [].extend\nf()\n");
    expect_error("pop too many arguments", "[1].pop(0, 0)\n");
    expect_error("pop keyword rejected", "[1].pop(index=0)\n");
    expect_error("escaped pop validates arguments", "f = [1].pop\nf(0, 0)\n");
    expect_error("pop empty default", "[].pop()\n");
    expect_error("pop empty explicit", "[].pop(0)\n");
    expect_error("pop positive out of bounds", "[1, 2].pop(2)\n");
    expect_error("pop negative out of bounds", "[1, 2].pop(-3)\n");
    expect_error("pop maximum integer index", "[1].pop(9223372036854775807)\n");
    expect_error("pop minimum integer index", "[1].pop(-9223372036854775807 - 1)\n");
    expect_error("pop float index rejected", "[1].pop(0.0)\n");
    expect_error("pop string index rejected", "[1].pop('0')\n");
    expect_error("pop None index rejected", "[1].pop(None)\n");
    expect_error("pop list index rejected", "[1].pop([])\n");

    expect_error("extend direct cycle", "a = []\na.extend([a])\n", "cyclic");
    expect_error("extend nested cycle", "a = []\na.extend(({'child': a},))\n", "cyclic");
    expect_error("extend bound extend receiver cycle", "a = []\na.extend([a.extend])\n", "cyclic");
    expect_error("extend bound pop receiver cycle", "a = []\na.extend([a.pop])\n", "cyclic");
    expect_error("escaped extend rejects cycle", "a = []\nf = a.extend\nf((a,))\n", "cyclic");
    expect_error("extend cross container receiver cycle",
                 "a = []\nb = [a]\na.extend([b.pop])\n", "cyclic");

    if (failures != 0)
        std::cerr << failures << " list method check(s) failed\n";
    return failures ? 1 : 0;
}
