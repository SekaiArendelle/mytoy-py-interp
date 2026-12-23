#include "mytoy/runtime.hpp"

#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
int failures = 0;

void output(std::string_view source, std::string_view expected) {
  std::ostringstream out;
  try {
    mytoy::run(source, out);
    if (out.str() == expected)
      return;
    std::cerr << "Output mismatch:\n"
              << source << "Expected: " << expected << "Actual: " << out.str()
              << '\n';
  } catch (std::exception const &ex) {
    std::cerr << "Unexpected exception: " << ex.what() << "\n" << source;
  }
  ++failures;
}

void error(std::string_view source, std::string_view diagnostic) {
  std::ostringstream out;
  try {
    mytoy::run(source, out);
  } catch (std::runtime_error const &ex) {
    if (std::string_view(ex.what()).find(diagnostic) != std::string_view::npos)
      return;
    std::cerr << "Unexpected diagnostic: " << ex.what() << '\n';
  }
  std::cerr << "Expected error: " << diagnostic << "\n" << source;
  ++failures;
}
} // namespace

int main() {
  output("print(True & True, True & False, False | True, False | False)\n"
         "print(True ^ True, True ^ False, False ^ False)\n"
         "print(True & 3, 2 | False, True ^ 2, True << True)\n"
         "a = True\na &= False\nb = False\nb |= True\nb ^= True\nprint(a, b)\n",
         "True False True False\nFalse True False\n1 2 3 2\nFalse False\n");
  output("print(4 in range(0, 7, 2), 3 not in range(0, 7, 2))\n"
         "print(4.0 in range(0, 7, 2), 4.5 in range(7), True in range(2))\n"
         "print(2 in range(8, -1, -3), 3 in range(8, -1, -3))\n"
         "print('1' in range(3), [] not in range(3), 0 in range(0))\n"
         "print(9223372036854775808.0 in range(-9223372036854775808, "
         "9223372036854775807))\n"
         "print(-9223372036854775808.0 in range(-9223372036854775808, 0))\n"
         "print(9007199254740992.0 in range(9007199254740993, "
         "9007199254740994))\n",
         "True True\nTrue False True\nTrue False\nFalse True "
         "False\nFalse\nTrue\nFalse\n");
  output(
      "print(range(0) == range(2, 1), range(2, 3) == range(2, 4, 2))\n"
      "print(range(0, 4, 2) == range(0, 3, 2), range(0, 4, 2) != range(0, 4))\n"
      "print(range(3) == [0, 1, 2], range(3) == range(1, 4))\n"
      "print(len(range(0)), len(range(8, -2, -3)), len(range(2, 1)))\n"
      "r = range(8, -1, -3)\nprint(r[0], r[True], r[-1], r[-3])\n"
      "print(range(-9223372036854775808, 9223372036854775807)[-1])\n"
      "print(range(-9223372036854775808, "
      "9223372036854775807)[-9223372036854775808])\n"
      "print(range(9223372036854775807, -9223372036854775808, "
      "-9223372036854775808)[-1])\n",
      "True True\nTrue True\nFalse False\n0 4 0\n8 5 2 8\n"
      "9223372036854775806\n-1\n-1\n");
  error("print(len(range(-9223372036854775808, 9223372036854775807)))\n",
        "length overflows");
  error("print(range(0)[0])\n", "index out of range");
  error("print(range(3)[-4])\n", "index out of range");
  error("print(range(3)[3])\n", "index out of range");
  error("print(range(3)[1.0])\n", "expected an integer");
  output("a = [1, 2]\nb = a\na += a\nprint(a, b, a is b)\n"
         "a *= 2\nprint(a, b, a is b)\na *= 0\nprint(a, b, a is b)\n"
         "a += range(3)\na += 'xy'\nprint(b)\na *= -2\nprint(b)\n",
         "[1, 2, 1, 2] [1, 2, 1, 2] True\n"
         "[1, 2, 1, 2, 1, 2, 1, 2] [1, 2, 1, 2, 1, 2, 1, 2] True\n"
         "[] [] True\n[0, 1, 2, 'x', 'y']\n[]\n");
  output("a = [1]\nb = a\na *= True\nprint(a is b, b)\n"
         "a += [a[0]]\nprint(b)\na *= False\nprint(b)\n"
         "a = [1]\nb = a\na = a + [2]\nprint(a, b, a is b)\n",
         "True [1]\n[1, 1]\n[]\n[1, 2] [1] False\n");
  output("a = [1]\nb = [a]\nc = b\nb *= 2\na += [2]\nprint(c, b is c)\n",
         "[[1, 2], [1, 2]] True\n");
  error("a = []\na += [a]\n", "cyclic lists");
  error("a = []\ndef f(x=a): pass\na += [f]\n", "cyclic lists");
  error("a = []\ndef f(x=(a,)): pass\ndef g(y=f): pass\na += [(g,)]\n",
        "cyclic lists");
  error("a = []\nb = [a]\na += [b]\n", "cyclic lists");
  error("a = []\nb = [a]\nc = [b]\na += c\n", "cyclic lists");
  error("a = []\na += 1\n", "not iterable");
  error("a = []\na *= 2.0\n", "invalid operands");

  // Also cover nonfinite doubles, which need not have a source literal.
  using namespace mytoy::runtime_detail;
  mytoy::Token token{};
  Value range(Range{-3, 4, 1});
  for (double number : {std::numeric_limits<double>::infinity(),
                        -std::numeric_limits<double>::infinity(),
                        std::numeric_limits<double>::quiet_NaN()}) {
    if (comparison("in", Value(number), range, token))
      ++failures;
  }
  return failures == 0 ? 0 : 1;
}
