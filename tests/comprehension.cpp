#if __has_include("mytoy/runtime.hpp")
#include "mytoy/runtime.hpp"
#else
#include "runtime.hpp"
#endif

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

void expect_error(std::string_view label, std::string_view source) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
        ++failures;
        std::cerr << label << ": expected std::runtime_error\n";
    } catch (std::runtime_error const& error) {
        if (std::string_view{error.what()}.empty()) {
            ++failures;
            std::cerr << label << ": empty diagnostic\n";
        }
    } catch (std::exception const& error) {
        ++failures;
        std::cerr << label << ": wrong exception type: " << error.what() << '\n';
    }
}

} // namespace

int main() {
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
                 "y = 9\nprint([y for x in [1] if y for y in [2]])\n");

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
