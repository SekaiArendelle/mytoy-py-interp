#include "mytoy/parser.hpp"
#include "mytoy/runtime.hpp"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
void expect_reject(std::string_view source) {
    try {
        (void)mytoy::parse(source);
    } catch (std::runtime_error const&) {
        return;
    }
    throw std::runtime_error("unexpectedly accepted: " + std::string(source));
}
}

int main() {
    auto node = mytoy::parse("if (saved := 4):\n    print(saved)\n");
    if (node.children.at(0).children.at(0).kind != "namedexpr")
        throw std::runtime_error("walrus condition AST");

    std::ostringstream output;
    mytoy::run("if (saved := 4):\n    print(saved)\nprint(saved)\n", output);
    if (output.str() != "4\n4\n") throw std::runtime_error("walrus binding/runtime");
    output.str("");
    mytoy::run("print([last := n for n in [2, 5]])\nprint(last)\n", output);
    if (output.str() != "[2, 5]\n5\n") throw std::runtime_error("walrus comprehension binding");

    for (auto source : {"x := 1\n", "def f():\n    x := 1\n",
                        "[(x := 2) for x in [1]]\n",
                        "[x for x in (items := [1, 2])]\n",
                        "if False:\n    [i := 1 for i in [1]]\n",
                        "[0 for a[(k := 0)] in [1]]\n",
                        "[x for x in [(y := i) for i in [1]]]\n",
                        "[k for i in [1] if (k := 1) for k in [2]]\n",
                        "[0 for i in [1] if (k := 1) for a[k] in [2]]\n",
                        "[0 for i in [1] if (k := 1) for (k, j) in [(2, 3)]]\n",
                        "a = [0]\n[0 for i in [1] if (k := [0]) for a[[j for j in k][0]] in [2]]\n",
                        "{x := 1: 2}\n", "[1, 2][x := 0:1]\n"})
        expect_reject(source);

    (void)mytoy::parse("{(key := 1): 2}\n{x := 1}\n[1, 2][(index := 0):1]\n");
    (void)mytoy::parse("[k for i in [1] if [(k := 0) for j in [1]] for k in [2]]\n");
    (void)mytoy::parse("[k for i in [1] if [(k := 0) for j in [1] if j] for k in [2]]\n");
    (void)mytoy::parse("(x := 1)\nprint([x for x in [2]])\n");
    (void)mytoy::parse("print([0 for i in [1] if [0 for j in [1] if (k := 1)] for k in [2]])\n");

    std::ostringstream scope_output;
    try {
        mytoy::run("x = 7\ndef f():\n    print(x)\n    (x := 2)\nf()\n", scope_output);
        throw std::runtime_error("walrus local was not classified statically");
    } catch (std::runtime_error const& error) {
        if (std::string(error.what()).find("unbound local") == std::string::npos) throw;
        if (!scope_output.str().empty()) throw std::runtime_error("walrus local was not classified statically");
    }

    std::ostringstream untouched;
    try {
        mytoy::run("print(42)\n[x for x in (items := [1])]\n", untouched);
    } catch (std::runtime_error const&) {
        if (!untouched.str().empty()) throw std::runtime_error("invalid comprehension executed prefix");
        return 0;
    }
    throw std::runtime_error("invalid comprehension executed");
}
