#include "mytoy/parser.hpp"
#include "mytoy/runtime.hpp"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

void reject_parse(std::string_view source) {
    try {
        (void)mytoy::parse(source);
    } catch (std::runtime_error const&) {
        return;
    }
    throw std::runtime_error("declaration was accepted: " + std::string(source));
}

void expect_output(std::string_view source, std::string_view expected) {
    std::ostringstream output;
    mytoy::run(source, output);
    if (output.str() != expected)
        throw std::runtime_error("unexpected declaration output: expected " +
                                 std::string(expected) + "got " + output.str());
}

void expect_unbound(std::string_view source) {
    try {
        std::ostringstream output;
        mytoy::run(source, output);
    } catch (std::runtime_error const& error) {
        if (std::string_view(error.what()).find("unbound") != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("unbound declaration case succeeded");
}

void static_errors() {
    for (auto source : {
             "def f():\n    print(x)\n    global x\n",
             "def f():\n    x = 1\n    global x\n",
             "def f(x):\n    global x\n",
             "def f():\n    print(x)\n    nonlocal x\n",
             "def f():\n    x = 1\n    nonlocal x\n",
             "def f(x):\n    nonlocal x\n",
             "nonlocal x\n",
             "def f():\n    global x\n    nonlocal x\n",
             "def f():\n    nonlocal x\n    global x\n",
             "def outer():\n    global x\n    def inner():\n        nonlocal x\n"})
        reject_parse(source);

    // A nested declaration may precede the statement that creates its enclosing
    // function's local binding.
    (void)mytoy::parse("def outer():\n"
                       "    def inner():\n"
                       "        nonlocal value\n"
                       "        value += 1\n"
                       "        return value\n"
                       "    value = 4\n"
                       "    return inner\n");

    // Repeated declarations are legal when they agree.
    (void)mytoy::parse("def f():\n    global value\n    global value\n    value = 1\n");
    (void)mytoy::parse("def outer(value):\n    def f(): nonlocal value; nonlocal value; value = 1\n");
    (void)mytoy::parse("global match, case, lazy, type\n");
    for (auto source : {"global", "global x,", "global (x)", "global a.b", "global return",
                        "x = 1; global x", "def f(): nonlocal value", "def f(*args): global args",
                        "def f(): del x; global x", "def f(): a[x] = 1; global x",
                        "def f(): [i for i in x]; global x",
                        "def outer(x):\n    def mid():\n        global x\n        def inner(): nonlocal x\n"})
        reject_parse(source);
}

void global_bindings() {
    expect_output("[x := i for i in [1]]\nglobal x\nprint(x)\n", "1\n");
    expect_output(R"(def outer(x):
    def f():
        if False: import a as x
        nonlocal x
        x += 1
    f()
    return x
print(outer(3))
)", "4\n");
    expect_output(R"(value = 1
def change():
    global value
    value = 2
    value += 3
    for value in [4, 5]:
        pass
    value = (value := 6)
    return value
print(change(), value)
)",
                  "6 6\n");

    // A declaration redirects a function definition as well as ordinary names.
    expect_output(R"(def install():
    global worker
    captured = 17
    def worker():
        return captured
install()
print(worker())
)",
                  "17\n");

    // A walrus in a comprehension binds the containing function scope. With a
    // global declaration that containing scope is the module namespace.
    expect_output(R"(value = 0
def collect():
    global value
    result = [value := item for item in [2, 5, 8]]
    return result, value
print(collect(), value)
)",
                  "([2, 5, 8], 8) 8\n");

    // Deletion and a later assignment must both address the module binding.
    expect_output(R"(value = 1
def replace():
    global value
    del value
    value = 9
    return value
print(replace(), value)
)",
                  "9 9\n");
}

void nonlocal_bindings() {
    expect_output(R"(def make_counter():
    value = 0
    def counter():
        nonlocal value
        value += 1
        for value in [value + 10]:
            pass
        value = (value := value + 1)
        return value
    return counter
counter = make_counter()
print(counter(), counter())
)",
                  "12 24\n");

    expect_output(R"(x = 100
def outer(x):
    def mid():
        nonlocal x
        def inner():
            nonlocal x
            global y
            x, y = x + 1, 7
            [x := i for i in [x + 2]]
        inner()
    mid()
    return x
print(outer(3), x, y)
)", "6 100 7\n");
    expect_output(R"(x = 20
def outer(x):
    def middle():
        if False: global x
        def inner(): return x
        return inner
    return middle()
print(outer(10)())
)", "20\n");

    // The cell remains redirected after the closure escapes its creator.
    expect_output(R"(def make_writer():
    value = 3
    def write():
        nonlocal value
        del value
        value = 11
        return value
    return write
write = make_writer()
print(write(), write())
)",
                  "11 11\n");

    expect_output(R"(def make_values():
    value = 0
    def values():
        nonlocal value
        return [value := item for item in [4, 7]]
    return values
values = make_values()
print(values())
print(values())
)",
                  "[4, 7]\n[4, 7]\n");
}

void unbound_cases() {
    expect_unbound(R"(def outer():
    if False: value = 10
    def inner():
        nonlocal value
        return value
    return inner
inner = outer()
inner()
)");

    expect_unbound(R"(def outer():
    value = 1
    def inner():
        nonlocal value
        del value
        return value
    return inner
outer()()
)");
}

} // namespace

int main() {
    try {
        static_errors();
        global_bindings();
        nonlocal_bindings();
        unbound_cases();
        std::cout << "declaration tests passed\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << "declaration tests failed: " << error.what() << '\n';
        return 1;
    }
}
