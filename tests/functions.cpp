#if __has_include("mytoy/runtime.hpp")
#include "mytoy/runtime.hpp"
#else
#include "runtime.hpp"
#endif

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
    expect_output("recursive positional function", R"(def factorial(n):
    if n <= 1:
        return 1
    return n * factorial(n - 1)
print(factorial(0), factorial(1), factorial(6))
def subtract(a, b):
    return a - b
print(subtract(9, 4), subtract(4, 9))
)", "1 1 720\n5 -5\n");

    expect_output("bare and implicit return", R"(def stop():
    print("before")
    return
    print("unreachable")
def fallthrough():
    pass
print(stop())
print(fallthrough())
)", "before\nNone\nNone\n");

    expect_output("nested function captures active enclosing frame", R"(def outer(x):
    offset = 3
    def inner(y):
        return x + offset + y
    print(inner(4))
    offset = 8
    return inner(1)
print(outer(10))
print(outer(20))
)", "17\n19\n27\n29\n");

    expect_output("locals do not overwrite globals", R"(x = 40
def read_global():
    return x
def local(x):
    x = x + 1
    temporary = 7
    print(x, temporary, read_global())
    return x
print(local(2), x)
print(local(9), x)
print(read_global())
)", "3 7 40\n3 40\n10 7 40\n10 40\n40\n");

    expect_output("range step continue augmented assignment and else", R"(total = 0
for x in range(1, 8, 2):
    if x == 3:
        continue
    total += x
else:
    print("finished", total, x)
print(total)
)", "finished 13 7\n13\n");

    expect_output("descending range break suppresses else", R"(total = 0
for x in range(8, 0, -2):
    if x == 4:
        break
    total += x
    print(x)
else:
    print("unreachable")
print(total, x)
)", "8\n6\n14 4\n");

    expect_output("list iteration including empty else", R"(total = 0
for item in [4, 1, 7]:
    total += item
    print(item)
else:
    print("sum", total)
for item in []:
    print("unreachable")
else:
    print("empty")
)", "4\n1\n7\nsum 12\nempty\n");

    expect_error("return outside function", "return 1\n");
    expect_error("bare return outside function", "return\n");
    expect_error("return in top-level conditional",
                 "if False:\n    return 1\n");
    expect_error("too few positional arguments",
                 "def add(a, b):\n    return a + b\nadd(1)\n");
    expect_error("too many positional arguments",
                 "def identity(x):\n    return x\nidentity(1, 2)\n");
    expect_error("argument to zero-parameter function",
                 "def empty():\n    pass\nempty(1)\n");

    if (failures != 0) {
        std::cerr << failures << " function/for test(s) failed\n";
        return 1;
    }
    std::cout << "Function and for-loop tests passed\n";
    return 0;
}
