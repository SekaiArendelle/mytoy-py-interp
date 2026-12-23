#include "mytoy/runtime.hpp"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {
int failures = 0;
void output(std::string_view source, std::string_view expected) {
  std::ostringstream stream;
  try {
    mytoy::run(source, stream);
    if (stream.str() == expected)
      return;
    std::cerr << "expected: " << expected << "actual: " << stream.str() << '\n';
  } catch (std::exception const &error) {
    std::cerr << error.what() << '\n';
  }
  ++failures;
}
void error(std::string_view source, std::string_view diagnostic) {
  std::ostringstream stream;
  try {
    mytoy::run(source, stream);
  } catch (std::runtime_error const &exception) {
    if (std::string_view(exception.what()).find(diagnostic) !=
        std::string_view::npos)
      return;
    std::cerr << "unexpected diagnostic: " << exception.what() << '\n';
  }
  ++failures;
}
} // namespace

int main() {
  output(R"(def outer(x):
    def inner(y):
        return x + y
    x += 1
    return inner
f = outer(10)
g = outer(20)
print(f(2), g(2), f(3))
)",
         "13 23 14\n");
  output(R"(x = 100
def read():
    return x
def caller():
    x = 7
    return read()
print(caller())
x = 101
print(caller())
)",
         "100\n101\n");
  output(R"(def outer():
    def recur(n):
        if n:
            return n + recur(n - 1)
        return 0
    return recur
print(outer()(5))
)",
         "15\n");
  output(R"(def first():
    for x in range(10):
        while True:
            return x + 7
    return 0
print(first())
for x in range(0):
    pass
else:
    print('empty')
print(len(range(9, 0, -2)), len(range(1, 1)), len(range(4)))
)",
         "7\nempty\n5 0 4\n");
  output(
      R"(for x in range(9223372036854775806, 9223372036854775807, 2):
    print(x)
for x in range(-9223372036854775807, -9223372036854775808, -2):
    print(x)
for x in range(1, -9223372036854775808, -9223372036854775808):
    print(x)
)",
      "9223372036854775806\n-9223372036854775807\n1\n-9223372036854775807\n");
  output(R"(def identity(x):
    return x
n = 4
n *= identity(3)
n //= 2
n **= 3
print(n)
)",
         "216\n");
  error("x = 1\ndef f():\n    print(x)\n    x = 2\nf()\n", "unbound");
  error("x = 1\ndef f():\n    if False:\n        x = 2\n    return x\nf()\n",
        "unbound");
  error("x = 1\ndef f():\n    x += 1\nf()\n", "unbound");
  error("x = 1\ndef f():\n    for x in []:\n        pass\n    return x\nf()\n",
        "unbound");
  error("def f():\n    return x\n    def x():\n        pass\nf()\n", "unbound");
  error("def outer():\n    def inner():\n        return x\n    inner()\n    x "
        "= 2\nouter()\n",
        "unbound");
  error("def f():\n    return f()\nf()\n", "recursion depth");
  error("range()\n", "one to three");
  error("range(1, 2, 0)\n", "zero");
  error("range(1.5)\n", "integer");
  error("for x in 4:\n    pass\n", "iterable");
  if (failures)
    std::cerr << failures << " scope test(s) failed\n";
  return failures ? 1 : 0;
}
