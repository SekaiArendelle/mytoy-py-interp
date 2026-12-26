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
        auto message = std::string_view{error.what()};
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
    expect_output("Unicode iteration and expression unpacking", R"(print([*"a\u03bbz"])
for x in "a\u03bbz":
    print(x)
print([*[1, 2], *range(2)])
)", "['a', '\xce\xbb', 'z']\na\n\xce\xbb\nz\n[1, 2, 0, 1]\n");

    expect_output("for target spellings and trailing commas", R"(for a, b in [(1, 2), [3, 4]]:
    print(a, b)
for (a, b,) in [[5, 6]]:
    print(a, b)
for [a, b,] in [(7, 8)]:
    print(a, b)
for a, in [[9]]:
    print(a)
for ((a)) in [10]:
    print(a)
print(a, b)
)", "1 2\n3 4\n5 6\n7 8\n9\n10\n10 8\n");

    expect_output("nested stars at independent target levels", R"(for a, [b, *c], *d in [(1, [2, 3, 4], 5, 6), (7, [8])]:
    print(a, b, c, d)
for [(a, *b), *c, (d, *e)] in [[(1, 2), 3, 4, (5, 6, 7)]]:
    print(a, b, c, d, e)
for *[a, b], in [(8, 9)]:
    print(a, b)
for *(a, b), in [(10, 11)]:
    print(a, b)
)", "1 2 [3, 4] [5, 6]\n7 8 [] []\n1 [2] [3, 4] 5 [6, 7]\n8 9\n10 11\n");

    expect_output("star positions and fresh list captures", R"(rows = [(1, 2, 3), (4,)]
for *head, last in rows:
    print(head, last)
for first, *tail in rows:
    print(first, tail)
for first, *middle, last in [(1, 2, 3, 4), (5, 6)]:
    print(first, middle, last)
for *items, in rows:
    print(items is rows[0], items)
    items += [9]
print(rows)
for first, *rest in ['a\u03bbz', 'b']:
    print(first, rest)
)", "[1, 2] 3\n[] 4\n1 [2, 3]\n4 []\n1 [2, 3] 4\n5 [] 6\n"
    "False [1, 2, 3]\nFalse [4]\n[(1, 2, 3), (4,)]\na ['\xce\xbb', 'z']\nb []\n");

    expect_output("empty and duplicate targets", R"(for (), [] in [((), [])]:
    print('empty')
for a, [a] in [(1, [2])]:
    print(a)
for [*items] in [(), (3, 4)]:
    print(items)
)", "empty\n2\n[]\n[3, 4]\n");

    expect_output("nested target break continue and else", R"(for a, [b, *rest] in [(1, [2]), (3, [4, 5])]:
    if a == 1:
        continue
    print(a, b, rest)
else:
    print('complete')
for a, b in [(6, 7), (8, 9)]:
    print(a, b)
    break
else:
    print('unexpected')
print(a, b)
for a, b in []:
    print('unexpected')
else:
    print('empty', a, b)
)", "3 4 [5]\ncomplete\n6 7\n6 7\nempty 6 7\n");

    expect_output("loop targets are function locals and captured", R"(a = 90
rest = 80
def collect():
    for a, [b, *rest] in [(1, [2, 3, 4])]:
        pass
    def read():
        return a, b, rest
    return read
print(collect()())
print(a, rest)
)", "(1, 2, [3, 4])\n90 80\n");

    expect_error("nested loop target is local before loop",
                 "x = 9\ndef f():\n    print(x)\n    for a, [x] in []:\n        pass\nf()\n", "unbound");
    expect_error("starred loop target is local in unreachable loop",
                 "x = 9\ndef f():\n    if False:\n        for a, *x in []:\n            pass\n    return x\nf()\n", "unbound");
    expect_error("unbound target in loop iterable",
                 "x = [[1, 2]]\ndef f():\n    for a, *x in x:\n        pass\nf()\n", "unbound");

    expect_error("for too few", "for a, b in [[1]]:\n    pass\n");
    expect_error("for too many", "for a, b in [(1, 2, 3)]:\n    pass\n");
    expect_error("for singleton empty source", "for a, in [[]]:\n    pass\n");
    expect_error("for empty target nonempty source", "for [] in [[1]]:\n    pass\n");
    expect_error("for star minimum", "for a, *b, c in [[1]]:\n    pass\n");
    expect_error("for nested too few", "for a, [b, c] in [(1, [2])]:\n    pass\n");
    expect_error("for nested too many", "for a, [b] in [(1, [2, 3])]:\n    pass\n");
    expect_error("for nested star minimum", "for a, [b, *c, d] in [(1, [])]:\n    pass\n");
    expect_error("for noniterable element", "for a, b in [1]:\n    pass\n");
    expect_error("for nested noniterable", "for a, [b] in [(1, 2)]:\n    pass\n");
    expect_error("for bare star", "for *a in []:\n    pass\n");
    expect_error("for parenthesized bare star", "for (*a) in []:\n    pass\n");
    expect_error("for duplicate tuple stars", "for *a, *b in []:\n    pass\n");
    expect_error("for duplicate nested stars", "for a, [*b, *c] in []:\n    pass\n");
    expect_error("for literal target", "for a, 1 in []:\n    pass\n");
    expect_error("for expression target", "for [a + b] in []:\n    pass\n");
    expect_output("for attribute target", R"(def f(): pass
for f.x in [1, 2]: print(f.x)
for a.b in []: pass
)", "1\n2\n");
    expect_output("for index target", "a = [0]\nfor [a[0]] in [[1],[2]]:\n    print(a)\n", "[1]\n[2]\n");
    expect_output("for starred index target", "a = [0]\nfor *a[0], in [(1,2)]:\n    print(a)\n", "[[1, 2]]\n");

    if (failures != 0)
        std::cerr << failures << " iteration test(s) failed\n";
    else
        std::cout << "Iteration tests passed\n";
    return failures ? 1 : 0;
}
