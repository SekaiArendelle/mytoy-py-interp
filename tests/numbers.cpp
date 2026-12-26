#include "mytoy/runtime.hpp"

#include <exception>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
int failures = 0;

void output(std::string_view label, std::string_view source,
            std::string_view expected) {
    std::ostringstream out;
    try {
        mytoy::run(source, out);
        if (out.str() == expected)
            return;
        std::cerr << label << ": expected:\n" << expected
                  << "actual:\n" << out.str();
    } catch (std::exception const& error) {
        std::cerr << label << ": unexpected exception: " << error.what() << '\n';
    }
    ++failures;
}

void overflow(std::string_view source) {
    std::ostringstream out;
    try {
        mytoy::run(source, out);
    } catch (std::runtime_error const& error) {
        if (std::string_view{error.what()}.find("overflow") != std::string_view::npos)
            return;
        std::cerr << "Unexpected diagnostic: " << error.what() << '\n';
    } catch (std::exception const& error) {
        std::cerr << "Unexpected exception: " << error.what() << '\n';
    }
    ++failures;
    std::cerr << "Expected integer overflow: " << source;
}
} // namespace

int main() {
    output("float conversion", R"(x = 1.25
print(float, float(), float(True), float(-5), float(x) is x)
print(float('　+१_２.٣e-0_1　'), float('-.5'), float('1.E2'))
print(float('Inf'), float('-iNfINitY'), float('+NaN'))
print(float('-1e9999'), float('-1e-9999'), float('-0'))
def f(x: float) -> float: return x
print(f.__annotations__['x'] is float)
)", "<class 'float'> 0.0 1.0 -5.0 True\n1.23 -0.5 100.0\ninf -inf nan\n-inf -0.0 -0.0\nTrue\n");
    output("prefixes and non-BMP decimal digits", R"(print(int('0x0', 0), int('0b0', 0), int('0o_0', 0))
print(int(chr(0x1e5f1)), int(chr(0x1e5fa)), int(chr(0x1e950)))
)", "0 0 0\n0 9 0\n");
    // Non-BMP decimal runs from CPython v3.15.3 Objects/unicodetype_db.h.
    for (int zero : {0x104a0, 0x10d30, 0x10d40, 0x11066, 0x110f0, 0x11136, 0x111d0, 0x112f0,
                     0x11450, 0x114d0, 0x11650, 0x116c0, 0x116d0, 0x116da, 0x11730, 0x118e0,
                     0x11950, 0x11bf0, 0x11c50, 0x11d50, 0x11da0, 0x11de0, 0x11f50, 0x16130,
                     0x16a60, 0x16ac0, 0x16b50, 0x16d70, 0x1ccf0, 0x1d7ce, 0x1d7d8, 0x1d7e2,
                     0x1d7ec, 0x1d7f6, 0x1e140, 0x1e2f0, 0x1e4f0, 0x1e5f1, 0x1e950, 0x1fbf0}) {
        auto start = std::to_string(zero);
        output("non-BMP decimal run at " + start,
               "print([int(chr(" + start + " + d)) for d in range(10)])\n",
               "[0, 1, 2, 3, 4, 5, 6, 7, 8, 9]\n");
        output("non-BMP float run at " + start,
               "d = [chr(" + start + " + i) for i in range(10)]\n"
               "print(float(d[1] + '_' + d[2] + '.' + ''.join(d[3:]) + 'e+' + d[0] + '_' + d[1]))\n",
               "123.456789\n");
    }
    output("integer conversion", R"(print(int, int(), int(True), int(False), int(3.9), int(-3.9))
n = 12345
print(int(n) is n, list(map(int, ['01', ' -1_2 ', '+3'])))
print(int('0x_Ff', 0), int('0B11', base=2), int('-0o10', 0), int('Z', 36), int('0_0', 0))
print(int('0b', 16), int('0x10', 36), int('　१२٣４　'))
print(int('-8000000000000000', 16), int('9223372036854775807'))
def f(n: int) -> int: return n
print(f.__annotations__['n'] is int, f.__annotations__['return'] is int)
)", "<class 'int'> 0 1 0 3 -3\nTrue [1, -12, 3]\n255 3 -8 35 0\n11 42804 1234\n"
    "-9223372036854775808 9223372036854775807\nTrue True\n");
    for (auto source : {"int('')", "int('1.2')", "int('01', 0)", "int('1__2')", "int('_1')", "int('1_')",
                        "int('0x__1', 0)", "int('0x', 16)", "int('0b2', 0)", "int('1', 1)", "int('1', 37)",
                        "int('1', 2.0)", "int('1', 2, base=2)", "int(1, 2)", "int(x=1)", "int(base=0)",
                        "int(None)", "int([])", "int('+-2')", "int('0x-1', 16)", "int('1 2')", "int('²')", "int(chr(0x1e5f0))",
                        "int(chr(0x1e5fb))", "int(chr(0x1d7cd))", "int(chr(0x1d800))",
                        "float('1.' + chr(0x1e5f0))", "float('1e' + chr(0x1e5fb))",
                        "float(None)", "float(x=1)", "float(1, 2)", "float('')", "float('1e')", "float('1e_2')",
                        "float('1_.0')", "float('1._2')", "float('_1')", "float('1_')", "float('1__2')",
                        "float('+-1')", "float('nan(1)')", "float('0x10')", "float('1 2')", "int(float('nan'))"}) {
        std::ostringstream out;
        try {
            mytoy::run(source, out);
            ++failures;
            std::cerr << "Expected conversion error: " << source << '\n';
        } catch (std::runtime_error const&) {}
    }
    overflow("int('9223372036854775808')");
    overflow("int('-9223372036854775809')");
    output("float to int at signed 64-bit limits",
           "print(int(-9223372036854775808.0), int(9223372036854774784.0))\n",
           "-9223372036854775808 9223372036854774784\n");
    overflow("int(1e309)");
    overflow("int(-1e309)");
    overflow("int(-9223372036854777856.0)");
    overflow("int(9223372036854775808.0)");
    output("decimal exponents",
           "print(1e0, 1E+2, 125e-2, .5e1, 5.e-1)\n",
           "1.0 100.0 1.25 5.0 0.5\n");
    output("underflow preserves sign",
           "print(1e-324, -1e-324, +1e-9999, -1e-9999)\n"
           "print(1e-999999999999999999999999999999, "
           "-1e-999999999999999999999999999999)\n",
           "0.0 -0.0 0.0 -0.0\n0.0 -0.0\n");
    output("overflow preserves sign",
           "print(1e309, -1e309, +1e9999, -1e9999)\n"
           "print(1e999999999999999999999999999999, "
           "-1e999999999999999999999999999999)\n",
           "inf -inf inf -inf\ninf -inf\n");
    output("subnormal rounding",
           "print(2.4703282292062327e-324, -2.4703282292062327e-324)\n"
           "print(2.4703282292062328e-324 == 5e-324, 4e-324 == 5e-324)\n"
           "print(7e-324 == 5e-324, 8e-324 == 1e-323)\n"
           "print(-2.4703282292062328e-324 == -5e-324)\n",
           "0.0 -0.0\nTrue True\nTrue True\nTrue\n");
    output("finite overflow boundary",
           "print(1.7976931348623157e308 < 1e309)\n"
           "print(1.7976931348623159e308, -1.7976931348623159e308)\n",
           "True\ninf -inf\n");
    output("zero with huge exponent",
           "print(0e999999999999999999999999999999, "
           "-0e999999999999999999999999999999)\n"
           "print(0.000E-999999999999999999999999999999, "
           "-0.000E-999999999999999999999999999999)\n",
           "0.0 -0.0\n0.0 -0.0\n");

    std::string zeros(500, '0');
    output("significand outweighs exponent",
           "print(1" + zeros + "e-100, ." + zeros + "1e100)\n", "inf 0.0\n");
    output("NaN identity differs from numeric equality",
           "x = 1e400 - 1e400\ny = -x\n"
           "print(x, x is x, x == x, x is y)\n"
           "print(x in [x], x in (y,), [x] == [x], (x, 1) < (x, 2))\n",
           "nan True False False\nTrue False True True\n");
    output("integer limits unchanged",
           "print(9223372036854775807, -9223372036854775808)\n",
           "9223372036854775807 -9223372036854775808\n");
    overflow("print(9223372036854775808)\n");
    overflow("print(-9223372036854775809)\n");
    overflow("print(9223372036854775807 + 1)\n");
    overflow("print(-9223372036854775808 - 1)\n");
    return failures == 0 ? 0 : 1;
}
