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
    expect_output("empty source", "", "");
    expect_output("comments and final line", "# comment\nx = 4 # trailing\nprint(x)",
                  "4\n");
    expect_output("print and len", R"(print()
print("hello", 'world', len("abc"), len([1, 2, 3]))
print(True, False, None)
)", "\nhello world 3 3\nTrue False None\n");
    expect_output("precedence", R"(print(2 + 3 * 4, (2 + 3) * 4)
print(2 ** 3 ** 2, -2 ** 2, (-2) ** 2)
print(not 1 == 1, 1 < 2 and 3 > 2 or False)
)", "14 20\n512 -4 4\nFalse True\n");
    expect_output("negative floor division and modulo", R"(print(-7 // 3, -7 % 3)
print(7 // -3, 7 % -3)
print(-7 // -3, -7 % -3)
)", "-3 2\n-3 -2\n2 -1\n");
    expect_output("short circuit returns operands", R"(print(0 and missing, 7 or missing)
print(False and (1 / 0), True or (1 / 0))
print([] or [4], [3] and 9)
)", "0 7\nFalse True\n[4] 9\n");
    expect_output("comparison chains", R"(print(1 < 2 <= 2 != 3, 3 > 2 > 1)
print(3 < 2 < missing, 1 == 2 == (1 / 0))
print(2 == 2, 2 != 2, 2 >= 3)
)", "True True\nFalse False\nTrue False False\n");
    expect_output("list and string indexing", R"(items = [10, 20, [30, 40]]
print(items[0], items[-1][1], len(items), len([]))
print("abc"[1], "abc"[-1])
)", "10 40 3 0\nb c\n");
    expect_output("conditional expressions", R"(print(10 if True else missing)
print(missing if False else 20)
print(1 if False else 2 if True else 3)
)", "10\n20\n2\n");
    expect_output("bare and starred tuple loop sources", R"(pairs = [(3, 4), (5, 6)]
for x, y in (1, 2), *pairs,:
    print(x + y)
for x in 7,:
    print(x)
for x in *range(2), 9:
    print(x)
print([x for x in (1, 2)])
)", "3\n7\n11\n7\n0\n1\n9\n[1, 2]\n");
    expect_error("bare tuple comprehension source", "[x for x in 1, 2]\n");
    expect_error("star without comma in loop source", "for x in *range(2): pass\n");
    expect_output("nested branches", R"(x = 2
if x == 1:
    print("wrong")
elif x == 2:
    if False:
        print("wrong")
    else:
        pass
        print("nested")
else:
    print("wrong")
print("done")
)", "nested\ndone\n");
    expect_output("continue and normal while else", R"(i = 0
total = 0
while i < 5:
    i = i + 1
    if i == 3:
        continue
    total = total + i
else:
    print(total)
while False:
    print("wrong")
else:
    print("empty loop")
)", "12\nempty loop\n");
    expect_output("break suppresses only inner else", R"(i = 0
while i < 2:
    i = i + 1
    j = 0
    while j < 3:
        j = j + 1
        if j == 2:
            break
        print(i, j)
    else:
        print("wrong inner else")
else:
    print("outer else")
while True:
    break
else:
    print("wrong outer else")
print("done")
)", "1 1\n2 1\nouter else\ndone\n");

    expect_error("missing colon", "if True\n    pass\n");
    expect_error("missing expression", "x =\n");
    expect_error("unclosed list", "print([1, 2)\n");
    expect_error("unterminated string", "print('oops)\n");
    expect_error("inconsistent indentation",
                 "if True:\n    pass\n  pass\n");
    expect_error("unknown name", "print(unknown_name)\n");
    expect_error("true division by zero", "print(1 / 0)\n");
    expect_error("floor division by zero", "print(1 // 0)\n");
    expect_error("modulo by zero", "print(1 % 0)\n");

    if (failures != 0) {
        std::cerr << failures << " integration test(s) failed\n";
        return 1;
    }
    std::cout << "Integration tests passed\n";
    return 0;
}
