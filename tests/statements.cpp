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
        std::cerr << label << ": expected output:\n" << expected
                  << "actual output:\n" << output.str();
    } catch (std::exception const& error) {
        std::cerr << label << ": unexpected exception: " << error.what() << '\n';
    }
    ++failures;
}

void expect_error(std::string_view label, std::string_view source,
                  std::string_view diagnostic, std::string_view expected_output = "") {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
        std::cerr << label << ": expected std::runtime_error\n";
    } catch (std::runtime_error const& error) {
        if (std::string_view{error.what()}.find(diagnostic) != std::string_view::npos &&
            output.str() == expected_output)
            return;
        std::cerr << label << ": diagnostic: " << error.what()
                  << "\nexpected diagnostic fragment: " << diagnostic
                  << "\nexpected output:\n" << expected_output
                  << "actual output:\n" << output.str();
    } catch (std::exception const& error) {
        std::cerr << label << ": wrong exception type: " << error.what() << '\n';
    }
    ++failures;
}

} // namespace

int main() {
    expect_output("delete names", R"(len = 1
list = 2
del len, list
print(len(list((1, 2))))
)", "2\n");
    expect_error("delete nested name targets", R"(a = 1
b = 2
c = 3
d = 4
del (a, [b, (c, d)]), (), []
print(a)
)", "undefined name");
    expect_output("empty delete targets are no-ops", "del (), []\n", "");
    expect_error("delete missing name", "del missing\n", "is not defined");
    expect_error("delete unbound function local", "def f():\n    del missing\nf()\n", "unbound");
    expect_error("deleted function local is unbound", R"(def f():
    a = 2
    del a
    print(a)
f()
)", "unbound");
    expect_error("delete makes local name statically local", R"(a = 1
def f():
    print(a)
    del a
f()
)", "unbound");
    expect_error("nested delete makes local name statically local", R"(a = 1
def f():
    print(a)
    del [a]
f()
)", "unbound");

    expect_output("chained assignment aliases one list", R"(a = b = c = [1]
print(a is b, b is c)
b += [2]
print(a, b, c)
a = [9]
print(a, b, c, a is b)
)", "True True\n[1, 2] [1, 2] [1, 2]\n[9] [1, 2] [1, 2] False\n");

    expect_output("chained right hand side evaluated once", R"(def make():
    print("called")
    return [7]
a = b = c = make()
print(a is b, b is c, a)
)", "called\nTrue True [7]\n");

    expect_output("right hand side precedes all stores and repeated targets", R"(x = 4
y = 8
x = y = x + y
print(x, y)
x = x = x + 1
print(x)
)", "12 12\n13\n");

    expect_output("chain binds every name in function locals", R"(a = 10
b = 20
c = 30
def local():
    a = b = c = [3]
    b += [4]
    print(a, b, c, a is c)
local()
print(a, b, c)
)", "[3, 4] [3, 4] [3, 4] True\n10 20 30\n");

    expect_error("first chain target statically local", R"(a = 10
def local():
    print(a)
    a = b = 1
local()
)", "unbound");
    expect_error("middle chain target statically local", R"(b = 20
def local():
    print(b)
    a = b = c = 1
local()
)", "unbound");
    expect_error("last chain target statically local even in dead branch", R"(c = 30
def local():
    if False:
        a = b = c = 1
    return c
local()
)", "unbound");

    expect_output("assert accepts truthy values and skips message", R"(assert True
assert 1
assert [0]
assert "text"
assert True, missing_message
assert True, 1 / 0
def message():
    print("unreachable")
    return "bad"
assert 42, message()
print("passed")
)", "passed\n");

    expect_output("assert condition evaluated once", R"(def condition():
    print("condition")
    return True
assert condition()
print("after")
)", "condition\nafter\n");

    expect_error("bare assertion failure stops execution",
                 "print('before')\nassert False\nprint('after')\n",
                 "AssertionError", "before\n");
    expect_error("zero is false", "assert 0\n", "AssertionError");
    expect_error("None is false", "assert None\n", "AssertionError");
    expect_error("empty list is false", "assert []\n", "AssertionError");
    expect_error("empty string is false", "assert ''\n", "AssertionError");
    expect_error("assertion includes message", "assert False, 'failure detail'\n",
                 "failure detail");
    expect_error("assertion with message retains exception name",
                 "assert False, 'failure detail'\n", "AssertionError");
    expect_error("failing condition and message each run once in order", R"(def condition():
    print("condition")
    return False
def message():
    print("message")
    return "detail"
assert condition(), message()
print("after")
)", "AssertionError", "condition\nmessage\n");

    expect_output("assert boolean and comparison short circuit", R"(assert True or missing
assert not (False and missing)
assert not (3 < 2 < missing)
assert 1 < 2 < 3, missing_message
print("short circuit")
)", "short circuit\n");
    expect_error("false short circuit reaches AssertionError without rhs", R"(assert False and missing, "short circuit"
)", "AssertionError");
    expect_error("condition exception skips message", R"(def condition():
    print("condition")
    return missing_condition
def message():
    print("message")
    return "detail"
assert condition(), message()
)", "missing_condition", "condition\n");

    if (failures != 0)
        std::cerr << failures << " statement test(s) failed\n";
    return failures == 0 ? 0 : 1;
}
