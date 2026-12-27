#include "mytoy/parser.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

void check(bool condition, std::string_view description) {
    if (!condition) throw std::runtime_error(std::string(description));
}

mytoy::Node expression(std::string_view source) {
    auto root = mytoy::parse(source);
    check(root.kind == "block" && root.children.size() == 1, "expression statement count");
    auto const& statement = root.children[0];
    check(statement.kind == "expr" && statement.children.size() == 1, "expression wrapper");
    return statement.children[0];
}

void rejects(std::string_view source) {
    try {
        (void)mytoy::parse(source);
    } catch (std::runtime_error const& error) {
        // Both lexer and parser diagnostics must carry a source location.
        std::string const message = error.what();
        check(message.find_first_of("0123456789") != std::string::npos, "error has a location");
        return;
    }
    throw std::runtime_error("unexpectedly accepted: " + std::string(source));
}

void expressions() {
    auto node = expression("1 + 2 * 3 ** 4 ** 5");
    check(node.kind == "binary" && node.token.text == "+", "sum precedence");
    auto const& product = node.children[1];
    check(product.token.text == "*", "product precedence");
    auto const& power = product.children[1];
    check(power.token.text == "**" && power.children[1].token.text == "**", "power right associative");

    node = expression("-2 ** -3");
    check(node.kind == "unary" && node.token.text == "-", "unary below power on left");
    check(node.children[0].token.text == "**", "unary wraps power");
    check(node.children[0].children[1].kind == "unary", "unary allowed on power right");
    node = expression("2 ** 3 * 4");
    check(node.token.text == "*" && node.children[0].token.text == "**", "power above product");
    node = expression("10 - 3 - 2");
    check(node.children[0].token.text == "-", "subtraction left associative");

    node = expression("not a == b or c and d");
    check(node.token.text == "or", "or below and");
    check(node.children[0].token.text == "not", "not below comparisons");
    check(node.children[0].children[0].kind == "compare", "not wraps comparison");
    check(node.children[1].token.text == "and", "and precedence");

    node = expression("a < b <= c not in d is not e in f is g != h == i >= j > k");
    check(node.kind == "compare" && node.children.size() == 21, "comparison chain");
    check(node.children[5].kind == "op" && node.children[5].token.text == "not in", "not in operator");
    check(node.children[7].token.text == "is not", "is not operator");

    node = expression("a | b ^ c & d << e + f * g");
    check(node.token.text == "|", "bitwise or");
    auto const& xor_node = node.children[1];
    check(xor_node.token.text == "^", "bitwise xor");
    auto const& and_node = xor_node.children[1];
    check(and_node.token.text == "&", "bitwise and");
    auto const& shift = and_node.children[1];
    check(shift.token.text == "<<" && shift.children[1].token.text == "+", "shift precedence");

    node = expression("a if b else c if d else e");
    check(node.kind == "conditional" && node.children[0].token.text == "a" &&
          node.children[1].token.text == "b" && node.children[2].kind == "conditional",
          "conditional shape and associativity");
    node = expression("(a if b else c) if d else e");
    check(node.children[0].kind == "conditional", "parenthesized conditional");

    node = expression("f(1, [True, False, None,],)[0](\"raw\\n\")");
    check(node.kind == "call" && node.children.size() == 2, "chained call");
    check(node.children[0].kind == "index", "chained index");
    auto const& call = node.children[0].children[0];
    check(call.kind == "call" && call.children.size() == 3, "callee followed by arguments");
    auto const& list = call.children[2];
    check(list.kind == "list" && list.children.size() == 3, "list items");
    check(list.children[0].kind == "name" && list.children[0].token.text == "True", "constants are names");
    check(node.children[1].kind == "string" && node.children[1].token.text == "\"raw\\n\"", "raw string token");
    check(expression("[]").children.empty(), "empty list");
    check(expression("f()").children.size() == 1, "empty call");
    check(expression("(1 + 2) * 3").children[0].token.text == "+", "parentheses");
    for (auto source : {"~a", "+a", "a // b", "a % b", "a / b", "a @ b", "a >> b"})
        (void)expression(source);
}

void tuples() {
    auto node = expression("()");
    check(node.kind == "tuple" && node.children.empty() && node.token.text == "(",
          "empty tuple display");
    node = expression("(x,)");
    check(node.kind == "tuple" && node.children.size() == 1 &&
          node.children[0].token.text == "x" && node.token.column == 1,
          "singleton tuple display");
    node = expression("x, y,");
    check(node.kind == "tuple" && node.children.size() == 2 &&
          node.token.text == "," && node.token.column == 2,
          "bare tuple uses first comma location");
    node = expression("(x, y)");
    check(node.kind == "tuple" && node.children.size() == 2 && node.token.text == "(",
          "parenthesized tuple uses opening location");
    node = expression("((x,))");
    check(node.kind == "tuple" && node.token.column == 2,
          "grouping preserves inner tuple location");
    check(expression("((x))").kind == "name", "grouping remains transparent");
    node = expression("(*items, 1, *more,)");
    check(node.kind == "tuple" && node.children.size() == 3 &&
          node.children[0].kind == "unpack" && node.children[0].token.text == "*" &&
          node.children[0].children[0].token.text == "items" &&
          node.children[1].kind == "number" && node.children[2].kind == "unpack",
          "tuple unpack children match list unpack contract");
    node = expression("a + b, c if flag else d");
    check(node.children[0].kind == "binary" && node.children[1].kind == "conditional",
          "commas bind below expressions");
    node = expression("f((a, b), c, (), (d,),)");
    check(node.kind == "call" && node.children.size() == 5 &&
          node.children[1].kind == "tuple" && node.children[1].children.size() == 2 &&
          node.children[2].kind == "name" && node.children[3].children.empty() &&
          node.children[4].children.size() == 1, "tuple displays preserve argument separators");
    node = expression("[(a, b), c, (*xs,)]");
    check(node.kind == "list" && node.children.size() == 3 &&
          node.children[0].kind == "tuple" && node.children[1].kind == "name" &&
          node.children[2].kind == "tuple", "list separators remain distinct");
    node = expression("a[(1, 2)]");
    check(node.kind == "index" && node.children[1].kind == "tuple",
          "explicit tuple index expression");

    auto root = mytoy::parse("a = b = 1, *xs,; x,; pass");
    check(root.children.size() == 3 && root.children[0].children.size() == 3 &&
          root.children[0].children[2].kind == "tuple" &&
          root.children[0].children[2].children.size() == 2 &&
          root.children[1].children[0].kind == "tuple", "bare tuples in assignments and statements");
    root = mytoy::parse("def f(): return x, *xs,; pass");
    auto const& returned = root.children[0].children[2].children[0];
    check(returned.kind == "return" && returned.children.size() == 1 &&
          returned.children[0].kind == "tuple" && returned.children[0].children.size() == 2,
          "return wraps one tuple expression");
    root = mytoy::parse("x += 1, 2");
    check(root.children[0].children[1].kind == "tuple", "augmented assignment tuple rhs");
    root = mytoy::parse("assert (a, b), (c, d)");
    check(root.children[0].children.size() == 2 &&
          root.children[0].children[0].kind == "tuple" &&
          root.children[0].children[1].kind == "tuple", "assert comma remains a separator");
    for (auto source : {"(*items,)", "*items,", "x, *items", "(\n x,\n y,\n)",
                        "(a, (b, c), ())", "(a,)[0]", "(f,)[0](1)",
                        "*(a if flag else b),", "(*xs | ys,)",
                        "(a, b) if flag else (c, d)", "[(x, y) for x in xs]"})
        (void)expression(source);
    for (auto source : {",", "(,)", "(x,,)", "x,,y", "x, ,", "(x y)", "(x,;)",
                        "(*)", "(*items)", "*items", "x, *items if flag else ys",
                        "(**items,)", "(**items)", "x, **items", "(*items if flag else ys,)",
                        "a, b += xs", "a = (*items)",
                        "def f(): return *items", "def f(): return x,,",
                        "(x, y for y in ys)", "(x,", "'doc',; from __future__ import annotations"})
        rejects(source);

    std::string wide = "(";
    for (int i = 0; i < 1000; ++i) wide += "1,";
    wide += ")";
    check(expression(wide).children.size() == 1000, "wide tuple remains shallow");
    std::string deep = "x";
    for (int i = 0; i < 300; ++i) deep = "(" + deep + ",)";
    rejects(deep);
}

void slicing() {
    struct Case {
        std::string_view source;
        bool start;
        bool stop;
        bool step;
    };
    for (auto const& test : {
             Case{"a[:]", false, false, false}, Case{"a[::]", false, false, false},
             Case{"a[1:]", true, false, false}, Case{"a[:2]", false, true, false},
             Case{"a[1:2]", true, true, false}, Case{"a[1:2:]", true, true, false},
             Case{"a[1::]", true, false, false}, Case{"a[:2:]", false, true, false},
             Case{"a[::3]", false, false, true}, Case{"a[1::3]", true, false, true},
             Case{"a[:2:3]", false, true, true}, Case{"a[1:2:3]", true, true, true}}) {
        auto node = expression(test.source);
        check(node.kind == "slice" && node.token.text == "[" && node.children.size() == 4,
              "slice AST contract");
        check(node.token.line == 1 && node.token.column == 2, "slice opening location");
        check(node.children[0].kind == "name" && node.children[0].token.text == "a",
              "slice base first");
        bool const present[] = {test.start, test.stop, test.step};
        for (std::size_t i = 0; i < 3; ++i) {
            check(node.children[i + 1].kind == (present[i] ? "number" : "missing"),
                  "slice omitted fields use missing nodes");
            check(node.children[i + 1].children.empty(), "slice leaf shape");
            if (present[i])
                check(node.children[i + 1].token.text == std::to_string(i + 1),
                      "slice field order");
        }
    }
    auto node = expression("a[None:None:None]");
    for (std::size_t i = 1; i < 4; ++i)
        check(node.children[i].kind == "name" && node.children[i].token.text == "None",
              "explicit None differs from omitted bounds");
    node = expression("a[-1:f(2): -3]");
    check(node.children[1].kind == "unary" && node.children[2].kind == "call" &&
          node.children[3].kind == "unary", "slice bounds are expressions");
    node = expression("a[x if p else y:z if q else w:s if r else t]");
    for (std::size_t i = 1; i < 4; ++i)
        check(node.children[i].kind == "conditional", "conditional slice bounds");
    node = expression("f()[1:][0][::-1](2)");
    check(node.kind == "call" && node.children[0].kind == "slice" &&
          node.children[0].children[0].kind == "index" &&
          node.children[0].children[0].children[0].kind == "slice",
          "slice index and call chaining");
    node = expression("a[1]");
    check(node.kind == "index" && node.children.size() == 2 &&
          node.children[1].kind == "number", "simple indexing unchanged");
    for (auto source : {"[1, 2, 3][:]", "'\\u00e9\\U0001f600'[:: -1]",
                        "a[\n :\n :\n -1\n]", "a[b[:]:c[::2]:d[0]]",
                        "a[::0]", "a[True:False:None]"})
        (void)expression(source);
    for (auto source : {"a[1,2]", "a[1,]", "a[*xs]", "a[1, *xs, y := 3,]", "a[*xs if b else ys]"}) {
        node = expression(source);
        check(node.kind == "index" && node.children[1].kind == "tuple", "tuple subscript key");
    }
    for (auto source : {"a[,]", "a[1,,2]", "a[*]", "a[*xs:]", "a[**xs]",
                        "a[]", "a[:::]", "a[1:2:3:4]", "a[:,]",
                        "a[1:,2]", "a[1:2,]", "a[:,:]", "a[::,]", "a[:+]",
                        "a[1:2:", "a[1:2"})
        rejects(source);
}

void list_comprehensions() {
    auto node = expression("[x*x for x in range(3) if x]");
    check(node.kind == "listcomp" && node.children.size() == 2, "list comprehension shape");
    check(node.token.text == "[" && node.children[0].kind == "binary", "comprehension head");
    auto const& clause = node.children[1];
    check(clause.kind == "compfor" && clause.token.text == "for" && clause.children.size() == 3,
          "comprehension clause shape");
    check(clause.children[0].kind == "name" && clause.children[0].token.text == "x" &&
          clause.children[1].kind == "call" && clause.children[2].token.text == "x",
          "target iterable and filter order");

    node = expression("[*xs for xs in groups]");
    check(node.children[0].kind == "unpack" && node.children[0].token.text == "*" &&
          node.children[0].children.size() == 1 &&
          node.children[0].children[0].token.text == "xs", "PEP 798 unpacked head");
    check(node.children[1].children.size() == 2, "unfiltered clause");
    node = expression("[x + y for x in xs if x if x > 1 for y in ys if y]");
    check(node.children.size() == 3 && node.children[1].children.size() == 4 &&
          node.children[2].children.size() == 3, "multiple clauses and filters");
    check(node.children[1].children[3].kind == "compare" &&
          node.children[2].children[0].token.text == "y", "clause association");

    node = expression("[*xs, 1, *ys,]");
    check(node.kind == "list" && node.children.size() == 3 &&
          node.children[0].kind == "unpack" && node.children[1].kind == "number" &&
          node.children[2].kind == "unpack", "ordinary list unpacking");
    for (auto source : {
             "[x for x in xs]", "[x if x else 0 for x in xs]",
             "[x for x in (xs if flag else ys) if (a if b else c)]",
             "[*xs + ys for xs in groups if xs or ys]",
             "[*(xs if flag else ys)]", "[*xs | ys, 1]",
             "[[y for y in x] for x in xs]", "[x for x in [y for y in ys]]",
             "[*[y for y in ys] for ys in groups]",
             "[x for x in xs if x in ys if not x == 2]",
             "[x\n for x in xs\n if x\n]"})
        (void)expression(source);

    for (auto source : {
             "[*]", "[**xs]", "[*xs if flag else ys]", "[x for]", "[x for x]",
             "[x for x in]", "[x for x in xs if]", "[x for x in xs if if x]",
             "[x for x in xs,]", "[x, for x in xs]", "[x, y for y in ys]",
             "[x for x in xs, y]", "[x for x in xs if y else z]",
             "[x for x in xs if y,]", "[x for x in xs for]",
             "[x for True in xs]", "[x for __debug__ in xs]",
             "[x for *x in xs]", "[x async for x in xs]"})
        rejects(source);
}

void for_targets() {
    auto root = mytoy::parse("for a, [b, *c], (d,), in rows: pass\nelse: pass");
    auto const& loop = root.children[0];
    auto const& target = loop.children[0];
    check(loop.kind == "for" && loop.children.size() == 4 &&
          loop.children[1].token.text == "rows", "unpacking preserves for layout and delimiter");
    check(target.kind == "tuple" && target.token.text == "," && target.token.column == 6 &&
          target.children.size() == 3, "bare target tuple uses first comma location");
    check(target.children[0].kind == "name" && target.children[0].token.text == "a" &&
          target.children[1].kind == "list" && target.children[1].token.text == "[" &&
          target.children[1].children[1].kind == "unpack" &&
          target.children[1].children[1].children[0].token.text == "c" &&
          target.children[2].kind == "tuple" && target.children[2].children.size() == 1,
          "nested targets use assignment list tuple and unpack contract");

    auto node = expression("[a for (a, [b, *c],) in rows if a in allowed for d, in c]");
    check(node.children.size() == 3 && node.children[1].children.size() == 3 &&
          node.children[1].children[0].kind == "tuple" &&
          node.children[1].children[0].token.text == "(" &&
          node.children[1].children[0].children[1].children[1].kind == "unpack" &&
          node.children[1].children[1].token.text == "rows" &&
          node.children[1].children[2].kind == "compare" &&
          node.children[2].children[0].kind == "tuple" &&
          node.children[2].children[0].children.size() == 1,
          "comprehension targets preserve clause and filter layout");

    for (auto target_text : {"x", "(x)", "((x))", "x,", "*x,", "[*x]", "(x,)",
                             "[a, (b, *c), *d,]", "*(a, b),", "[]", "()",
                             "a, [b,],", "[a, *[b, *c]]", "x[0]", "[x[0]]",
                             "x.y", "(x.y,)", "x[:]", "[x[0:1]]", "a[0][1], [b[(x in y)], *c[2]]"}) {
        auto const text = std::string(target_text);
        (void)mytoy::parse("for " + text + " in rows: pass");
        (void)expression("[0 for " + text + " in rows]");
    }
    for (auto target_text : {"*x", "(*x)", "a, *b, *c", "[a, *b, *c]",
                             "[a, (b, *c, *d)]", "True", "[None]", "(__debug__,)",
                             "x.__debug__", "(x.__debug__,)", "f()", "(1,)",
                             "a + b", "a if b else c", "[a for a in xs]", "**x,",
                             "a,,b", "(a b)", "[a,,]", ""}) {
        auto const text = std::string(target_text);
        rejects("for " + text + " in rows: pass");
        rejects("[0 for " + text + " in rows]");
    }
    root = mytoy::parse("for a[0], [b[1][2], *c[0]] in rows: pass");
    auto const& indexed = root.children[0].children[0];
    check(indexed.kind == "tuple" && indexed.children[0].kind == "index" &&
          indexed.children[1].children[0].children[0].kind == "index" &&
          indexed.children[1].children[1].children[0].kind == "index",
          "for targets retain nested index and unpack shapes");
    node = expression("[0 for a[x in allowed], [b[0]] in rows if ready]");
    auto const& indexed_clause = node.children[1];
    check(indexed_clause.children[0].children[0].kind == "index" &&
          indexed_clause.children[0].children[0].children[1].kind == "compare" &&
          indexed_clause.children[1].token.text == "rows" &&
          indexed_clause.children[2].token.text == "ready",
          "index expressions may consume in without consuming comprehension delimiter");

    auto const deep = std::string(300, '[') + "x" + std::string(300, ']');
    rejects("for " + deep + " in rows: pass");
    rejects("[0 for " + deep + " in rows]");
}

void statements() {
    check(mytoy::parse("").children.empty(), "empty module");
    check(mytoy::parse("\n# comment\n").children.empty(), "blank module");
    auto root = mytoy::parse("x = 1; y = x + 2; y; pass;\n");
    check(root.children.size() == 4, "semicolon statements");
    auto const& assign = root.children[0];
    check(assign.kind == "assign" && assign.children.size() == 2 &&
          assign.children[0].kind == "name" && assign.children[1].kind == "number", "assignment shape");
    check(root.children[2].kind == "expr" && root.children[3].kind == "pass", "simple statement shapes");

    root = mytoy::parse("del x[:]\n");
    check(root.children[0].children[0].kind == "slice", "delete slice target");
    root = mytoy::parse("del (a, [b, (c, d)]), items[0], ()\n");
    auto const& deletion = root.children[0];
    check(deletion.kind == "del" && deletion.children.size() == 5 &&
          deletion.children[0].token.text == "a" && deletion.children[1].token.text == "b" &&
          deletion.children[2].token.text == "c" && deletion.children[3].token.text == "d" &&
          deletion.children[4].kind == "index", "nested delete targets flatten in source order");
    (void)mytoy::parse("del (), []; del (a,), [b,];\n");

    root = mytoy::parse("if a:\n    x = 1\n    if b: pass\nelif c: x = 2; pass\nelse:\n    x = 3\n");
    auto const& branch = root.children[0];
    check(branch.kind == "if" && branch.children.size() == 3, "if shape");
    check(branch.children[1].kind == "block" && branch.children[1].children.size() == 2, "indented suite");
    auto const& elif = branch.children[2];
    check(elif.kind == "if" && elif.children.size() == 3, "elif represented by nested if");
    check(elif.children[1].children.size() == 2 && elif.children[2].kind == "block", "inline suite and else");

    root = mytoy::parse("while a:\n    if b: break\n    continue\nelse: pass\npass\n");
    auto const& loop = root.children[0];
    check(root.children.size() == 2 && loop.kind == "while" && loop.children.size() == 3, "while else shape");
    check(loop.children[1].children[0].children[1].children[0].kind == "break", "nested break");
    check(loop.children[1].children[1].kind == "continue", "continue in loop");
    (void)mytoy::parse("while a:\n    while b: pass\n    else: break\n");
    (void)mytoy::parse("while a: pass; break; continue\n");
    root = mytoy::parse("\n\nx = 1\n");
    check(root.children[0].children[0].token.line == 3 &&
          root.children[0].children[0].token.column == 1, "source location preserved");
    root = mytoy::parse("def f(a, b):\n    for x in range(3):\n        if x: return x\n    return\n");
    auto const& function = root.children[0];
    check(function.kind == "def" && function.children.size() == 3, "def shape");
    check(function.children[1].kind == "params" && function.children[1].children.size() == 2,
          "positional parameter shape");
    auto const& function_body = function.children[2];
    check(function_body.children[0].kind == "for" && function_body.children[0].children.size() == 3,
          "for shape");
    check(function_body.children[0].children[1].kind == "call", "for iterable expression");
    check(function_body.children[1].kind == "return" && function_body.children[1].children.empty(),
          "bare return shape");
    root = mytoy::parse("for x in xs:\n    x += 1\nelse:\n    pass\n");
    auto const& loop_with_else = root.children[0];
    check(loop_with_else.children.size() == 4 && loop_with_else.children[1].kind == "name" &&
          loop_with_else.children[2].children[0].kind == "augassign" &&
          loop_with_else.children[2].children[0].token.text == "+=", "for else and augassign shape");
    (void)mytoy::parse("match = 1; case = 2; type = 3");
    (void)mytoy::parse("x = [\n  1,\n  2,\n]\n");
    (void)mytoy::parse("def f(): pass\nfor x in xs: pass\n");
    (void)mytoy::parse("def f(n,):\n    if n: return f(n - 1)\n    return 0\n");
    (void)mytoy::parse("def outer(a):\n    def inner(b): return a + b\n    return inner(a)\n");
    (void)mytoy::parse("for x in [1, 2]:\n    for y in range(1, 3): continue\n    else: break\n");
    (void)mytoy::parse("for x in range(3, 0, -1): break\nelse: pass\n");
    (void)mytoy::parse("while True:\n    def f():\n        for x in [1]: break\n        return\n    continue\n");
    (void)mytoy::parse("def f(): return; pass\n");
    for (auto op : {"+=", "-=", "*=", "/=", "//=", "%=", "**=", "<<=", ">>=", "&=", "^=", "|=", "@="}) {
        auto statement = mytoy::parse(std::string("x ") + op + " 2").children[0];
        check(statement.kind == "augassign" && statement.token.text == op &&
              statement.children.size() == 2 && statement.children[0].kind == "name" &&
              statement.children[1].kind == "number", "augmented assignment contract");
    }
    root = mytoy::parse("a[0] = 1; a[1][2] += 3; x = a[0] = 4");
    check(root.children[0].kind == "assign" && root.children[0].children[0].kind == "index" &&
          root.children[1].kind == "augassign" && root.children[1].children[0].kind == "index" &&
          root.children[1].children[0].children[0].kind == "index" &&
          root.children[2].children.size() == 3 && root.children[2].children[1].kind == "index",
          "index assignment augmented assignment and chain shapes");
    (void)mytoy::parse("[a[0], (b[1], c), *rest[0]] = values");
    (void)mytoy::parse("a = x[:] = xs; x[1:2] += ys; [a[::2]] = xs\nfor x[:] in []: pass");
    (void)mytoy::parse("f()[0] = 1; (a if flag else b)[0] += 1; a[:][0] = 1; {1:2}[1] = value");
    for (auto op : {"+=", "-=", "*=", "/=", "//=", "%=", "**=", "<<=", ">>=", "&=", "^=", "|=", "@="})
        check(mytoy::parse(std::string("a[0] ") + op + " 1").children[0].children[0].kind == "index",
              "index accepted for every augmented operator");
    root = mytoy::parse("def f(): return 42");
    auto const& return_node = root.children[0].children[2].children[0];
    check(return_node.kind == "return" && return_node.children.size() == 1 &&
          return_node.children[0].kind == "number", "return value contract");
}

void import_statements() {
    auto root = mytoy::parse("import package.module as mod, other\n"
                             "from ..package import (item as renamed, other,)\n"
                             "lazy import slow as deferred\n"
                             "lazy from .package import item as lazy\n");
    check(root.children.size() == 4, "import statement count");
    auto const& plain = root.children[0];
    check(plain.kind == "import" && plain.children.size() == 2 &&
          plain.children[0].token.text == "package.module" &&
          plain.children[0].children[0].token.text == "mod", "import alias shape");
    auto const& from = root.children[1];
    check(from.kind == "from_import" && from.children[0].token.text == "..package" &&
          from.children[1].children[0].token.text == "renamed", "relative import shape");
    check(root.children[2].kind == "lazy_import" &&
          root.children[3].kind == "lazy_from_import", "lazy import kinds");
    check(root.children[2].token.text == "lazy" && root.children[2].token.line == 3,
          "lazy opening location");
    for (auto source : {
             "lazy = 1; lazy; lazy(1)", "def lazy(lazy): return lazy",
             "import lazy as lazy; from lazy import lazy as lazy",
             "if True: lazy import package", "while False: lazy from pkg import item",
             "def f(): import pkg; from .pkg import item",
             "from ... import item; from package import *",
             "# comment\n\nfrom __future__ import annotations\nimport pkg",
             "'doc'; from __future__ import annotations as feature",
             "('doc')\nfrom __future__ import (division, annotations,)\n",
             "from __future__ import annotations; from __future__ import division",
             "import __future__; from .__future__ import unknown"})
        (void)mytoy::parse(source);
    for (auto source : {
             "lazy import", "lazy from pkg import", "lazy from pkg import *",
             "lazy import pkg,", "lazy lazy import pkg", "lazy from import x",
             "lazy import pkg as", "lazy from pkg import (x,,y)",
             "def f(): lazy import pkg", "def f(): lazy from pkg import item",
             "def f():\n    if True: lazy import pkg\n",
             "from __future__ import unknown", "from __future__ import braces",
             "from __future__ import *", "lazy from __future__ import annotations",
             "pass; from __future__ import annotations",
             "import pkg\nfrom __future__ import annotations",
             "'first'; 'second'; from __future__ import annotations",
             "from __future__ import annotations; 'string'; from __future__ import division",
             "if True: from __future__ import annotations",
             "if False: pass\nfrom __future__ import annotations",
             "def f(): from __future__ import annotations",
             "def f(): pass\nfrom __future__ import annotations",
             "from pkg import item as class", "import class", "import pkg as __debug__"})
        rejects(source);

    // Only a string constant can be the optional docstring before future imports.
    for (auto prefix : {"", "r", "R", "u", "U"}) {
        for (auto literal : {"'doc'", "\"doc\"", "'''doc'''", "\"\"\"doc\"\"\""}) {
            auto const text = std::string(prefix) + literal;
            (void)mytoy::parse(text + "\nfrom __future__ import annotations");
            (void)mytoy::parse("(" + text + "); from __future__ import annotations");
        }
    }
    for (auto prefix : {"b", "B", "br", "bR", "Br", "BR", "rb", "rB", "Rb", "RB",
                        "f", "F", "fr", "fR", "Fr", "FR", "rf", "rF", "Rf", "RF",
                        "t", "T", "tr", "tR", "Tr", "TR", "rt", "rT", "Rt", "RT"}) {
        for (auto literal : {"'doc'", "\"doc\"", "'''doc'''", "\"\"\"doc\"\"\""}) {
            auto const text = std::string(prefix) + literal;
            (void)expression(text); // Still valid expressions, just not docstrings.
            rejects(text + "\nfrom __future__ import annotations");
            rejects("(" + text + "); from __future__ import annotations");
        }
    }
}

void barry_comparisons() {
    std::string const future = "from __future__ import barry_as_FLUFL";
    for (auto separator : {"; ", "\n"}) {
        auto root = mytoy::parse(future + separator + "a <> b <> c\n");
        auto const& comparison = root.children[1].children[0];
        check(comparison.kind == "compare" && comparison.children.size() == 5,
              "Barry comparison chain shape");
        check(comparison.children[1].token.text == "!=" &&
              comparison.children[3].token.text == "!=", "Barry operators normalize to !=");
        check(comparison.children[1].token.line == (separator[0] == ';' ? 1u : 2u),
              "Barry operator retains source line");
        rejects(future + separator + "a != b");
    }
    for (auto source : {
             "from __future__ import barry_as_FLUFL as feature; a <> b",
             "from __future__ import (annotations, barry_as_FLUFL,); a <> b\na <> c",
             "'doc'; from __future__ import barry_as_FLUFL\na <> b",
             "from __future__ import barry_as_FLUFL\ndef f(): return a <> b",
             "from __future__ import barry_as_FLUFL\nif a <> b: pass",
             "from __future__ import barry_as_FLUFL\na < b <= c <> d >= e > f == g",
             "from __future__ import barry_as_FLUFL\n[a <> b for a in xs if a <> c]"})
        (void)mytoy::parse(source);
    for (auto suffix : {"a < > b", "(a <\n> b)", "a <\\\n> b", "a <> b != c",
                        "def f(): return a != b", "a <>", "a <>> b"})
        rejects(future + "\n" + suffix);

    // Neither ordinary imports nor relative modules enable future features;
    // an alias spelling must not be mistaken for the imported feature name.
    for (auto prefix : {"", "import __future__; ",
                        "from .__future__ import barry_as_FLUFL; ",
                        "from ..__future__ import barry_as_FLUFL; ",
                        "from __future__.other import barry_as_FLUFL; ",
                        "from __future__ import annotations as barry_as_FLUFL; "}) {
        (void)mytoy::parse(std::string(prefix) + "a != b");
        rejects(std::string(prefix) + "a <> b");
    }
    // Feature flags belong to a single parse, not a process-wide setting.
    (void)mytoy::parse(future + "; a <> b");
    (void)expression("a != b");
    rejects("a <> b");
}

void nesting_limits() {
    auto rejects_nesting = [](std::string_view source) {
        try {
            (void)mytoy::parse(source);
        } catch (std::runtime_error const& error) {
            std::string const message = error.what();
            check(message.find("line ") != std::string::npos &&
                  message.find("column ") != std::string::npos &&
                  message.find("nesting limit exceeded") != std::string::npos,
                  "nesting failure has a located diagnostic");
            return;
        }
        throw std::runtime_error("unexpectedly accepted excessive AST depth");
    };
    for (auto suffix : {" + 1", " - 1", " * 1", " / 1", " // 1", " % 1", " @ 1",
                        " << 1", " >> 1", " & 1", " ^ 1", " | 1", " and x", " or x",
                        "()", "[0]", "[:]", "[::]", "[1:2:3]", "()[0]"}) {
        std::string source = "x";
        for (int i = 0; i < 40; ++i) source += suffix;
        (void)expression(source);
        for (int i = 0; i < 4000; ++i) source += suffix;
        rejects_nesting(source);
    }

    // Each recursive descent is shallow, but its iterative pieces add up in the AST.
    std::string mixed = "x";
    for (int i = 0; i < 40; ++i) {
        mixed = "(" + mixed + " + 1 + 1 + 1 + 1 + 1 + 1)[0]()";
        if (i == 9) (void)expression(mixed);
    }
    rejects_nesting(mixed);

    // Breadth does not consume the depth budget.
    std::string wide = "f(";
    for (int i = 0; i < 1000; ++i) wide += "1,";
    wide += ")";
    check(expression(wide).children.size() == 1001, "wide calls remain accepted");

    std::string comprehension = "x";
    for (int i = 0; i < 300; ++i) {
        comprehension = "[*" + comprehension + " for x in xs]";
        if (i == 9) (void)expression(comprehension);
    }
    rejects_nesting(comprehension);
    std::string deep_iterable = "x";
    for (int i = 0; i < 300; ++i) deep_iterable += "()";
    rejects_nesting("[x for x in " + deep_iterable + "]");
    rejects_nesting("[x for x in xs if " + deep_iterable + "]");

    std::string clauses = "[x";
    for (int i = 0; i < 1000; ++i) clauses += " for x in xs if x";
    clauses += "]";
    check(expression(clauses).children.size() == 1001, "wide comprehensions remain accepted");
}

void assignments_and_assertions() {
    auto root = mytoy::parse("a = b = c = f(1) + 2; assert a; assert b, 'message';\n");
    check(root.children.size() == 3, "assignment and assertion semicolon boundaries");
    auto const& assign = root.children[0];
    check(assign.kind == "assign" && assign.children.size() == 4,
          "chained assignment has flat targets followed by rhs");
    check(assign.token.text == "=" && assign.token.line == 1 && assign.token.column == 3,
          "assignment token is first equals");
    for (std::size_t i = 0; i < 3; ++i) {
        check(assign.children[i].kind == "name" &&
              assign.children[i].token.text == std::string(1, static_cast<char>('a' + i)),
              "assignment targets preserve source order");
    }
    check(assign.children[3].kind == "binary" && assign.children[3].token.text == "+" &&
          assign.children[3].children[0].kind == "call", "assignment rhs is one expression");
    auto const& bare = root.children[1];
    check(bare.kind == "assert" && bare.token.text == "assert" && bare.children.size() == 1 &&
          bare.children[0].token.text == "a", "assert without message shape");
    auto const& message = root.children[2];
    check(message.kind == "assert" && message.token.text == "assert" &&
          message.children.size() == 2 && message.children[0].token.text == "b" &&
          message.children[1].kind == "string", "assert condition then message shape");

    root = mytoy::parse("\nassert x > 0, f(x) if flag else 'bad'\n");
    auto const& assertion = root.children[0];
    check(assertion.token.line == 2 && assertion.token.column == 1 &&
          assertion.children[0].kind == "compare" && assertion.children[1].kind == "conditional",
          "assert retains location and full expressions");
    for (auto source : {"a = b = None", "a = a = []", "(a) = ((b)) = 1",
                        "lazy = match = case = type = 1", "a = b = __debug__",
                        "if True: a = b = 1; assert a, b",
                        "def f():\n    a = b = 1\n    assert a and b\n",
                        "assert (a), (b)", "assert a if b else c, d if e else f"})
        (void)mytoy::parse(source);

    // Many targets must increase breadth, not recursion or AST depth.
    std::string wide;
    for (int i = 0; i < 4000; ++i) wide += "a = ";
    root = mytoy::parse(wide + "1");
    check(root.children[0].children.size() == 4001 && root.children[0].depth == 2,
          "long assignment chain remains flat");

    for (auto source : {"a = b =", "a = = 1", "a = 1 = 2", "a = True = 1",
                        "a = False = 1", "a = None = 1", "a = __debug__ = 1",
                        "a = f() = 1",
                        "a = b + c = 1", "a = (b if c else d) = 1",
                        "a = *b = 1",
                        "a = b += 1", "a += b = 1", "a = b: int = 1",
                        "assert", "assert; pass", "assert , x", "assert x,",
                        "assert x,; pass", "assert x, y, z", "assert x, y,",
                        "assert x = y", "assert x, y = z", "assert x y"})
        rejects(source);
}

void unpack_assignments() {
    auto root = mytoy::parse("a, [b, *c], (d,) = values");
    auto const& assign = root.children[0];
    check(assign.kind == "assign" && assign.children.size() == 2 &&
          assign.token.text == "=" && assign.children[1].token.text == "values",
          "unpack assignment retains flat target then rhs contract");
    auto const& target = assign.children[0];
    check(target.kind == "tuple" && target.children.size() == 3 &&
          target.children[0].token.text == "a" && target.children[1].kind == "list" &&
          target.children[2].kind == "tuple", "nested assignment target containers");
    auto const& star = target.children[1].children[1];
    check(star.kind == "unpack" && star.children.size() == 1 &&
          star.children[0].kind == "name" && star.children[0].token.text == "c",
          "starred assignment target contract");

    root = mytoy::parse("whole = a, = [b, *rest] = source");
    auto const& chain = root.children[0];
    check(chain.children.size() == 4 && chain.children[0].token.text == "whole" &&
          chain.children[1].kind == "tuple" && chain.children[1].children.size() == 1 &&
          chain.children[2].kind == "list" && chain.children[3].token.text == "source",
          "chained unpack targets retain source order");
    root = mytoy::parse("[] = () = values; a, = xs; pass");
    check(root.children.size() == 3 && root.children[0].children[0].children.empty() &&
          root.children[0].children[1].children.empty() &&
          root.children[1].children[0].children.size() == 1,
          "empty targets and trailing commas preserve statement boundaries");

    for (auto source : {
             "(a, b) = xs", "a, b = 1", "[x] = [1]", "a = [x] = [1]",
             "a = b, c = xs", "(*items,) = xs", "*items, = xs", "[*items] = xs",
             "[a, *b, c] = xs", "[a, *b,] = xs", "(a) = xs",
             "[a, [b, *c], *d] = xs", "[*a, (*b,)] = xs",
             "*[a, b], = xs", "[*(a, *b)] = xs", "[[], (), *()] = xs",
             "[] = () = []", "[match, case, type, lazy] = xs",
             "if True: a, b = xs; c, = ys", "def f(): [a, *b] = xs",
             "a, b = 1, 2", "a, b = *xs, *ys", "a, = b, = 1,",
             "[\n a,\n *b,\n] = xs"})
        (void)mytoy::parse(source);

    for (auto source : {
             "*a = xs", "(*a) = xs", "a, *b, *c = xs", "[*a, *b] = xs",
             "[a, [*b, *c]] = xs", "[*(a, *b, *c)] = xs",
             "[1] = xs", "[True] = xs", "[None] = xs", "[False] = xs",
             "[a, (__debug__,)] = xs", "[a, [f()]] = xs", "[a[0], 1] = xs",
             "[a + b] = xs", "[a if flag else b] = xs",
             "[*a + b] = xs", "[*True] = xs", "[*__debug__] = xs",
             "[a for a in xs] = xs", "[*[a for a in xs]] = xs",
             "a = [b, 1] = xs", "a = [*b, *c] = xs", "a, =",
             "a, b += xs", "(a,) -= xs", "[a] *= xs", "[] += xs", "() += xs"})
        rejects(source);

    // The star budget belongs to targets, not RHS or other display expressions.
    (void)expression("[*a, *b]");
    (void)expression("(*a, *b)");
    std::string wide = "[";
    for (int i = 0; i < 1000; ++i) wide += "a,";
    root = mytoy::parse(wide + "] = xs");
    check(root.children[0].children[0].children.size() == 1000,
          "wide assignment target stays shallow");
    std::string nested = "a";
    for (int i = 0; i < 300; ++i) nested = "[" + nested + "]";
    rejects(nested + " = xs");
}

std::size_t verify_depth(mytoy::Node const& node) {
    std::size_t depth = 1;
    for (auto const& child : node.children) {
        auto const child_depth = verify_depth(child);
        if (depth <= child_depth) depth = child_depth + 1;
    }
    check(node.depth == depth, "cached AST depth matches children");
    return depth;
}

void lambdas() {
    auto node = expression("lambda a, /, b=2, *args, c, **kw: a if c else b");
    check(node.kind == "lambda" && node.children.at(1).children.size() == 5 &&
          node.children.at(2).children.at(0).children.at(0).kind == "conditional", "lambda body precedence");
    (void)verify_depth(node);
    (void)expression("{**{} if True else lambda a,b: 0 for x in xs}");
    (void)expression("(*[] if True else lambda a=lambda x,y: x,b=1: b for x in xs)");
    for (auto text : {"lambda", "lambda:", "lambda x,x:x", "lambda x=1,y:x", "lambda *:0",
                      "lambda *, **kw:0", "lambda (x):x", "lambda x: x = 1", "lambda x: x := 1",
                      "lambda /:0", "lambda x,/,/:0", "lambda *a=1:0", "lambda **k,x:0",
                      "[lambda y=(x:=1): y for x in xs]", "[x for x in (lambda: (y:=1))()]"})
        rejects(text);
}

void decorators() {
    auto root = mytoy::parse("@a.b\n@make(1)\ndef f(): pass\n");
    auto const& def = root.children.at(0);
    auto const& group = def.children.at(3);
    check(def.kind == "def" && group.kind == "decorators" && group.children.size() == 2 &&
          group.children[0].kind == "attribute" && group.children[1].kind == "call",
          "decorators preserve expression order");
    (void)verify_depth(root);
    for (auto text : {"@\ndef f(): pass", "@d def f(): pass", "@d\nx = 1", "@d\n",
                      "@d; x\ndef f(): pass", "@d\ndef f(): pass\nfrom __future__ import annotations",
                      "def outer():\n    @d\n    def f(): pass\n    global d"})
        rejects(text);
}

void attributes() {
    auto node = expression("obj.name");
    check(node.kind == "attribute" && node.token.kind == "name" &&
          node.token.text == "name" && node.token.line == 1 && node.token.column == 5 &&
          node.children.size() == 1 && node.children[0].kind == "name" &&
          node.children[0].token.text == "obj", "attribute token and receiver shape");
    check(verify_depth(node) == 2, "attribute contributes to AST depth");

    node = expression("obj.method(1)[i].value");
    check(node.kind == "attribute" && node.token.text == "value" &&
          node.children[0].kind == "index" &&
          node.children[0].children[0].kind == "call" &&
          node.children[0].children[0].children[0].kind == "attribute" &&
          node.children[0].children[0].children[0].token.text == "method",
          "attributes mix with calls and subscriptions in source order");
    (void)verify_depth(node);
    check(expression("obj.x ** 2").children[0].kind == "attribute",
          "attribute binds more tightly than power");
    for (auto source : {"obj.x.y", "f().x", "obj[:].x", "(1).real", "1 .real",
                        "obj.match", "obj.case", "obj.type", "obj.lazy", "obj.__debug__",
                        "(\nobj.\nname\n)"})
        (void)verify_depth(expression(source));
    for (auto source : {"obj.x[i] = value", "obj.x[i] += 1",
                        "for obj.x[i] in values: pass", "[obj.x[i], other] = values",
                        "obj.x = value", "obj.x += 1", "a = obj.x = value", "del x.attr",
                        "[obj.x] = values", "for obj.x in values: pass"})
        (void)verify_depth(mytoy::parse(source));
    for (auto source : {"obj.", "obj..x", "obj.1", "obj.()", "obj.[i]",
                        "obj.if", "obj.True", "obj.None", "obj.class", "obj.and",
                        "obj.__debug__ = value", "obj.__debug__ += 1", "del obj.__debug__"})
        rejects(source);

    std::string chain = "obj";
    for (int i = 0; i < 253; ++i) chain += ".x";
    check(verify_depth(mytoy::parse(chain)) == 256,
          "attribute depth includes expression statement and module");
    rejects(chain + ".x");
    for (int i = 0; i < 300; ++i) chain += ".x";
    rejects(chain);
}

void sets() {
    auto node = expression("{1, 2, *xs,}");
    check(node.kind == "set" && node.token.text == "{" && node.token.column == 1 &&
          node.children.size() == 3 && node.children[0].token.text == "1" &&
          node.children[1].token.text == "2" && node.children[2].kind == "unpack" &&
          node.children[2].token.text == "*" && node.children[2].token.column == 8 &&
          node.children[2].children.size() == 1 &&
          node.children[2].children[0].token.text == "xs", "set display and unpack shape");
    (void)verify_depth(node);
    node = expression("{x + y for x in xs if x if ready for y in ys if y}");
    check(node.kind == "setcomp" && node.children.size() == 3 &&
          node.children[0].kind == "binary" && node.children[1].kind == "compfor" &&
          node.children[1].children.size() == 4 &&
          node.children[1].children[0].token.text == "x" &&
          node.children[1].children[1].token.text == "xs" &&
          node.children[1].children[2].token.text == "x" &&
          node.children[1].children[3].token.text == "ready" &&
          node.children[2].children[0].token.text == "y" &&
          node.children[2].children[1].token.text == "ys" &&
          node.children[2].children[2].token.text == "y", "set comprehension clause layout");
    (void)verify_depth(node);
    node = expression("{*xs for xs in groups}");
    check(node.kind == "setcomp" && node.children.size() == 2 &&
          node.children[0].kind == "unpack" && node.children[0].token.text == "*" &&
          node.children[0].children.size() == 1 &&
          node.children[0].children[0].token.text == "xs" &&
          node.children[1].children.size() == 2, "PEP 798 set comprehension unpack");
    node = expression("{*xs | ys for xs in groups}");
    check(node.children[0].children[0].kind == "binary" &&
          node.children[0].children[0].token.text == "|", "starred set head accepts bitwise or");
    node = expression("{*(xs if flag else ys) for xs in groups}");
    check(node.children[0].children[0].kind == "conditional",
          "parenthesized full expression in starred set head");
    for (auto source : {"{1}", "{1,}", "{*xs}", "{*xs, *ys}", "{[]}", "{{}}",
                        "{x for x in xs}", "{x if flag else y for x in xs}",
                        "{x for a, *b in rows if a}", "{*xs + ys for xs in groups}",
                        "{*{x for x in xs}, 1}", "{{x for x in xs} for xs in groups}",
                        "{x for x in (xs if flag else ys) if (a if b else c)}",
                        "{\n1,\n*xs,\n}", "{x\nfor x in xs\nif x\n}"}) {
        node = expression(source);
        (void)verify_depth(node);
    }
    check(expression("{}").kind == "dict", "empty braces remain a dictionary");
    for (auto source : {"{*}", "{*xs if flag else ys}", "{*xs or ys}",
                        "{*xs if flag else ys for xs in groups}",
                        "{*xs or ys for xs in groups}", "{*xs < ys for xs in groups}",
                        "{1, **xs}", "{*xs: 1}", "{1: 2, *xs}", "{**d, 1}",
                        "{x, y for x in xs}", "{x, for x in xs}", "{x for}",
                        "{x for x in}", "{x for x in xs,}", "{x for x in xs if}",
                        "{x for x in xs if y else z}", "{x for *x in xs}",
                        "{x for True in xs}", "{x for __debug__ in xs}",
                        "{x async for x in xs}", "{*xs async for xs in groups}",
                        "{x for x in xs async for y in ys}", "{1} = xs", "{1} += xs"})
        rejects(source);
    std::string wide = "{";
    for (int i = 0; i < 1000; ++i) wide += "1,";
    node = expression(wide + "}");
    check(node.children.size() == 1000 && verify_depth(node) == 2,
          "wide set stays shallow");
    std::string deep = "x";
    for (int i = 0; i < 300; ++i) deep = "{" + deep + "}";
    rejects(deep);
    deep = "xs";
    for (int i = 0; i < 300; ++i) deep = "{*" + deep + "}";
    rejects(deep);
}

void dictionaries() {
    auto node = expression("{}");
    check(node.kind == "dict" && node.children.empty() && node.token.text == "{" &&
          node.depth == 1, "empty braces produce an empty dictionary");
    node = expression("{a: 1, b: f(2), a: 3,}");
    check(node.kind == "dict" && node.children.size() == 3 &&
          node.token.line == 1 && node.token.column == 1,
          "dictionary preserves source order and duplicate entries");
    for (auto const& pair : node.children)
        check(pair.kind == "pair" && pair.children.size() == 2 && pair.token.text == ":",
              "dictionary children are key/value pairs");
    check(node.children[0].children[0].token.text == "a" &&
          node.children[0].children[1].token.text == "1" &&
          node.children[0].token.column == 3 &&
          node.children[1].children[0].token.text == "b" &&
          node.children[1].children[1].kind == "call" &&
          node.children[2].children[0].token.text == "a" &&
          node.children[2].children[1].token.text == "3",
          "pair children retain key then value and colon location");
    (void)verify_depth(node);
    node = expression("{a if flag else b: c if other else d}");
    check(node.children[0].children[0].kind == "conditional" &&
          node.children[0].children[1].kind == "conditional",
          "dictionary key and value accept full expressions");
    node = expression("{(1, 2): {'nested': [3]}, []: 4, {}: 5}");
    check(node.children[0].children[0].kind == "tuple" &&
          node.children[0].children[1].kind == "dict" &&
          node.children[1].children[0].kind == "list" &&
          node.children[2].children[0].kind == "dict",
          "hashability is a runtime concern, not a parser restriction");
    (void)verify_depth(node);
    node = expression("{**left, x: y, **f(),}");
    check(node.children.size() == 3 && node.children[0].kind == "mapping_unpack" &&
          node.children[0].token.text == "**" && node.children[0].children.size() == 1 &&
          node.children[0].children[0].token.text == "left" && node.children[1].kind == "pair" &&
          node.children[2].children.at(0).kind == "call", "dictionary unpacking retains entry order");
    (void)verify_depth(node);
    node = expression("{k:v for k, v in pairs if v for x in xs}");
    check(node.kind == "dictcomp" && node.children.size() == 3 &&
          node.children[0].kind == "pair" && node.children[1].kind == "compfor" &&
          node.children[1].children.size() == 3 && node.children[2].kind == "compfor",
          "dictionary comprehension retains pairs, clauses and filters");
    (void)verify_depth(node);
    node = expression("{**a if x else b for x in xs}");
    check(node.kind == "dictcomp" && node.children[0].kind == "mapping_unpack" &&
          node.children[0].children.at(0).kind == "conditional",
          "mapping comprehension permits a full expression");
    (void)verify_depth(node);
    for (auto source : {"{**a or b for a in xs}", "{**f(a, b) for a,b in pairs}",
                        "{**{x:x for x in xs}, **b}", "{**mapping}", "{1:2, **mapping}", "{**a | b}",
                        "{**(a if cond else b)}", "{**{**a}, **b,}",
                        "{1: 2}", "{1: 2,}", "{\n # item\n 1:\n 2,\n}",
                        "{True: 1, 1: 2}", "f({1: 2}, x={})", "[{1: 2}, {}]",
                        "{1: 2}[1]", "{1: 2} == {1: 2}", "1 in {1: 2}",
                        "{f(): g(), h(): i()}", "{(): (), ([],): {}}"}) {
        node = expression(source);
        (void)verify_depth(node);
    }
    for (auto source : {"{,}", "{:}", "{:1}", "{1:}",
                        "{1:2,,}", "{1:2 3:4}", "{1:2,3}", "{1:2:3}",
                        "{1,2:3}", "{1:2, :3}", "{1:2", "{1 2}",
                        "{**}", "{**a: b}", "{**a if cond else b}", "{**a or b}",
                        "{**a, **}", "{**a **}",
                        "{*items: 1}", "{1: *items}", "{1: **items}",
                        "{k:v for k in xs,}", "{k:v async for k in xs}",
                        "{k:v, x:y for k in xs}", "{**a, **d for d in xs}",
                        "{**a or {x:x for x in xs}}", "{**d for d in xs,}",
                        "{**d for d in xs if}", "{**d async for d in xs}",
                        "{} = value", "{} += value",
                        "{1:2} = value"})
        rejects(source);

    std::string wide = "{";
    for (int i = 0; i < 1000; ++i) wide += "1:2,";
    node = expression(wide + "}");
    check(node.children.size() == 1000 && verify_depth(node) == 3,
          "wide dictionary stays shallow");
    std::string deep = "1";
    for (int i = 0; i < 251; ++i) deep += "+1";
    for (auto const key : {false, true}) {
        auto const source = key ? "{" + deep + ":0}" : "{0:" + deep + "}";
        auto const root = mytoy::parse(source);
        check(verify_depth(root) == 256,
              "dictionary depth includes pair, display, statement and module");
        rejects(key ? "{" + deep + "+1:0}" : "{0:" + deep + "+1}");
    }
    std::string nested = "0";
    for (int i = 0; i < 300; ++i) nested = "{0:" + nested + "}";
    rejects(nested);
    nested = "d";
    for (int i = 0; i < 300; ++i) nested = "{**" + nested + "}";
    rejects(nested);
}

void parameter_defaults() {
    auto root = mytoy::parse("def f(a, b=1, c=None,): return a");
    auto const& definition = root.children[0];
    auto const& params = definition.children[1];
    check(definition.kind == "def" && params.kind == "params" && params.children.size() == 3,
          "defaults preserve definition and params shape");
    for (auto const& parameter : params.children)
        check(parameter.kind == "name" && parameter.token.kind == "name",
              "each parameter remains a name node");
    check(params.children[0].token.text == "a" && params.children[0].children.empty(),
          "required parameter has no default child");
    check(params.children[1].token.text == "b" && params.children[1].children.size() == 1 &&
          params.children[1].children[0].kind == "number" &&
          params.children[1].children[0].token.text == "1" &&
          params.children[1].token.column == 10, "default child preserves parameter token");
    check(params.children[2].children.size() == 1 &&
          params.children[2].children[0].token.text == "None", "None is an explicit default");
    (void)verify_depth(root);

    root = mytoy::parse(
        "def nested(a=call(1, [2, (3, 4)],), b=x if flag else y, "
        "c=items[1:stop:step], d=[v + 1 for v in values if v],): pass");
    auto const& nested = root.children[0].children[1];
    check(nested.children.size() == 4 && nested.children[0].children[0].kind == "call" &&
          nested.children[1].children[0].kind == "conditional" &&
          nested.children[2].children[0].kind == "slice" &&
          nested.children[3].children[0].kind == "listcomp",
          "nested default expressions leave parameter separators intact");
    (void)verify_depth(root);

    for (auto source : {"def f(): pass", "def f(a,): pass", "def f(a=1): pass",
                        "def f(a=1, b=2): pass", "def f(a, b, c=()): pass",
                        "def f(a=(1, 2), b=[]): pass",
                        "def f(\n a,\n b=(1 + 2) * -3,\n):\n return b\n",
                        "def outer(a=1):\n def inner(b, c=a): return c\n return inner\n"}) {
        root = mytoy::parse(source);
        (void)verify_depth(root);
    }
    for (auto source : {"def f(a=1, b): pass", "def f(a=1, b,): pass",
                        "def f(a, b=1, c): pass", "def f(a=1, b=2, c): pass",
                        "def f(a=1, a=2): pass", "def f(a, a=2): pass",
                        "def f(a=1, a): pass", "def f(a=): pass",
                        "def f(a=,): pass", "def f(a=1,,): pass", "def f(a==1): pass",
                        "def f(a=1=2): pass", "def f(a=1 b=2): pass",
                        "def f(a=(1, 2): pass", "def f(a=call(1,)): pass extra",
                        "def f(a=1, True=2): pass",
                        "def f(a=1, __debug__=2): pass"})
        rejects(source);

    // Left-associated defaults exercise AST limits without recursive syntax nesting.
    std::string deep = "1";
    for (int i = 0; i < 251; ++i) deep += "+1";
    root = mytoy::parse("def f(a=" + deep + "): pass");
    check(verify_depth(root) == 256, "default depth includes name, params, def and block");
    rejects("def f(a=" + deep + "+1): pass");
}

void positional_only_and_keywords() {
    auto root = mytoy::parse("def f(a, b=2, /, c=3,): return a");
    auto const& params = root.children[0].children[1];
    check(params.children.size() == 3 && params.children[0].kind == "posonly" &&
          params.children[1].kind == "posonly" && params.children[2].kind == "name",
          "slash marks only preceding parameters positional-only");
    check(params.children[0].token.kind == "name" &&
          params.children[0].token.text == "a" && params.children[0].token.column == 7 &&
          params.children[0].children.empty() &&
          params.children[1].token.text == "b" && params.children[1].token.column == 10 &&
          params.children[1].children.size() == 1 &&
          params.children[1].children[0].token.text == "2" &&
          params.children[2].children[0].token.text == "3",
          "positional-only parameters preserve tokens and optional defaults");
    (void)verify_depth(root);

    for (auto source : {"def f(a, /): pass", "def f(a, /,): pass",
                        "def f(a=1, /): pass", "def f(a=1, /,): pass",
                        "def f(a, /, b): pass", "def f(a, /, b=2): pass",
                        "def f(a, b=1, /, c=2): pass",
                        "def f(\n a,\n /,\n b=call(x=1),\n): pass"}) {
        root = mytoy::parse(source);
        (void)verify_depth(root);
    }
    for (auto source : {"def f(/): pass", "def f(/, a): pass",
                        "def f(a /): pass", "def f(a, / b): pass",
                        "def f(a, / /): pass", "def f(a, /, /): pass",
                        "def f(a, /, b, /): pass", "def f(a, /,,): pass",
                        "def f(a=1, /, b): pass", "def f(a=1, b, /): pass",
                        "def f(a, b=1, /, c): pass", "def f(a, /, a): pass",
                        "def f(a, /, a=1): pass", "def f(a=1, /, a=2): pass",
                        "def f(a, /, __debug__): pass"})
        rejects(source);

    root = mytoy::parse("def f(a, b=1, *args, c, d=2): pass");
    auto const& variadic = root.children[0].children[1];
    check(variadic.children.size() == 5 && variadic.children[0].kind == "name" &&
          variadic.children[1].kind == "name" && variadic.children[2].kind == "vararg" &&
          variadic.children[2].token.text == "args" && variadic.children[2].children.empty() &&
          variadic.children[3].kind == "kwonly" && variadic.children[3].token.text == "c" &&
          variadic.children[3].children.empty() && variadic.children[4].kind == "kwonly" &&
          variadic.children[4].children.size() == 1 && variadic.children[4].children[0].token.text == "2",
          "variadic and keyword-only parameter AST shape");
    root = mytoy::parse("def f(a, *, required, optional=call(1)): pass");
    auto const& bare_star = root.children[0].children[1];
    check(bare_star.children.size() == 3 && bare_star.children[1].kind == "kwonly" &&
          bare_star.children[2].children.size() == 1 && bare_star.children[2].children[0].kind == "call",
          "bare star introduces keyword-only parameters without an AST node");
    for (auto source : {"def f(*args): pass", "def f(*args,): pass",
                        "def f(*, a): pass", "def f(a=1, *args): pass",
                        "def f(a, /, *, b=2): pass", "def f(*args, a, b=2,): pass"}) {
        root = mytoy::parse(source);
        (void)verify_depth(root);
    }
    for (auto source : {"def f(*): pass", "def f(*,): pass", "def f(*args=1): pass",
                        "def f(*args, /): pass", "def f(*, a, /): pass",
                        "def f(*, *args): pass", "def f(*args, args): pass",
                        "def f(*args, *more): pass", "def f(a, *,): pass",
                        "def f(a, *args, b, *more): pass", "def f(a, *args, a): pass"})
        rejects(source);

    auto call = expression("f(1, x=2, y=g(z=3),)");
    check(call.kind == "call" && call.children.size() == 4 &&
          call.children[0].token.text == "f" && call.children[1].kind == "number",
          "call keeps callee then positional arguments");
    auto const& keyword = call.children[2];
    check(keyword.kind == "keyword" && keyword.token.kind == "name" &&
          keyword.token.text == "x" && keyword.token.line == 1 && keyword.token.column == 6 &&
          keyword.children.size() == 1 && keyword.children[0].token.text == "2",
          "keyword node has original name token and one value child");
    check(call.children[3].kind == "keyword" && call.children[3].token.text == "y" &&
          call.children[3].children[0].kind == "call" &&
          call.children[3].children[0].children[1].kind == "keyword" &&
          call.children[3].children[0].children[1].token.text == "z",
          "nested calls have independent keyword arguments");
    (void)verify_depth(call);
    for (auto source : {"f()", "f(x=1)", "f(x=1,)", "f(x, x=1)",
                        "f(x=1, y=2)", "f(x=g(x=1), y=h(x=2))",
                        "f(*xs)", "f(x=1, *xs)", "f(*a, 2, *b, x=3, *c,)",
                        "f(*xs if flag else ys)",
                        "f(match=1, case=2, type=3, lazy=4)", "f(x=__debug__)",
                        "f(x=(1, 2), y=[v for v in xs], z=a if b else c)",
                        "f(1 == 1, x=a == b)", "f((x), y=2)",
                        "f(x=1)(x=2)", "len(obj=[1])", "f(\n x=1,\n y=2,\n)"}) {
        call = expression(source);
        (void)verify_depth(call);
    }
    for (auto source : {"f(x=1, 2)", "f(x=1, y)", "f(x=1, (y))",
                        "f(x=1, x=2)", "f(1, x=2, x=3)", "f(x=1, y=2, x=3)",
                        "f(__debug__=1)", "f(True=1)", "f(False=1)", "f(None=1)",
                        "f(if=1)", "f(class=1)", "f((x)=1)", "f(1=2)",
                        "f(x[0]=1)", "f(x+y=1)", "f(x=)", "f(x=,)",
                        "f(x=1=2)", "f(x=1 y=2)", "f(x=1,,)",
                        "f(*)", "f(*x=2)", "f(x=1, *xs, 2)"})
        rejects(source);

    std::string wide = "f(";
    for (int i = 0; i < 1000; ++i) wide += "x" + std::to_string(i) + "=1,";
    call = expression(wide + ")");
    check(call.children.size() == 1001 && verify_depth(call) == 3,
          "wide keyword calls stay shallow");
}

void mapping_arguments() {
    auto call = expression("f(1, *xs, x=2, **mapping, y=3, **g())");
    check(call.kind == "call" && call.children.size() == 7,
          "mapping arguments preserve argument order");
    auto const& unpack = call.children[4];
    check(unpack.kind == "mapping_unpack" && unpack.token.kind == "op" &&
          unpack.token.text == "**" && unpack.token.line == 1 && unpack.token.column == 16 &&
          unpack.children.size() == 1 && unpack.children[0].token.text == "mapping",
          "mapping unpack keeps operator token and one expression child");
    check(call.children[5].kind == "keyword" && call.children[6].kind == "mapping_unpack" &&
          call.children[6].children[0].kind == "call", "keywords and mappings may follow mappings");
    (void)verify_depth(call);
    for (auto source : {"f(**xs)", "f(**xs,)", "f(x=1, **xs)", "f(**xs, **ys)",
                        "f(**xs, x=1)", "f(**xs, x=1, **ys,)",
                        "f(**a if flag else b)", "f(**a or b)", "f(**a ** b)",
                        "f(**g(**xs))", "f(\n **xs,\n x=1,\n)", "f(**1)"}) {
        call = expression(source);
        (void)verify_depth(call);
    }
    for (auto source : {"f(**)", "f(**,)", "f(***xs)", "f(**xs=1)",
                        "f(**xs, 1)", "f(**xs, value)", "f(**xs, *ys)",
                        "f(**xs, x=1, *ys)", "f(**xs, x=1, 2)",
                        "f(x=1, **xs, x=2)", "f(**xs, x=1, x=2)",
                        "f(**xs,,)", "f(**xs **)", "f(**xs, **)", "f(**xs y=1)"})
        rejects(source);

    auto root = mytoy::parse("def f(a, /, b=1, *args, c, **kwargs): pass");
    auto const& params = root.children[0].children[1];
    auto const& kwarg = params.children.back();
    check(params.children.size() == 5 && params.children[0].kind == "posonly" &&
          params.children[2].kind == "vararg" && params.children[3].kind == "kwonly" &&
          kwarg.kind == "kwarg" && kwarg.token.kind == "name" && kwarg.token.text == "kwargs" &&
          kwarg.token.line == 1 && kwarg.token.column == 30 && kwarg.children.empty(),
          "final kwarg retains name token and has no children");
    (void)verify_depth(root);
    for (auto source : {"def f(**kwargs): pass", "def f(**kwargs,): pass",
                        "def f(a, **kwargs): pass", "def f(a=1, **rest): pass",
                        "def f(a, /, **kwargs): pass", "def f(*args, **kwargs): pass",
                        "def f(*, x, **kwargs): pass", "def f(*, x=1, **kwargs,): pass",
                        "def f(\n **kwargs,\n): pass", "def f(**match): pass"}) {
        root = mytoy::parse(source);
        (void)verify_depth(root);
    }
    for (auto source : {"def f(**): pass", "def f(**,): pass", "def f(***kw): pass",
                        "def f(**kw=1): pass", "def f(**kw, a): pass",
                        "def f(**kw, *args): pass", "def f(**kw, /): pass",
                        "def f(**kw, **more): pass", "def f(**kw,,): pass",
                        "def f(a, **a): pass", "def f(a, /, **a): pass",
                        "def f(*args, **args): pass", "def f(*, a, **a): pass",
                        "def f(*, **kw): pass", "def f(**True): pass",
                        "def f(**__debug__): pass", "def f(**kw a): pass"})
        rejects(source);
}

void classes() {
    auto root = mytoy::parse(R"(@first
@second(1)
class Derived(Base, *extra, metaclass=Meta, **options):
    value = 42
    class Inner: pass
    def method(self): return self.value
)");
    auto const& cls = root.children.at(0);
    check(cls.kind == "class" && cls.scope && cls.children.at(0).token.text == "Derived", "class binding");
    auto const& bases = cls.children.at(1).children;
    check(bases.size() == 4 && bases[0].kind == "name" && bases[1].kind == "unpack" &&
          bases[2].kind == "keyword" && bases[3].kind == "mapping_unpack", "class arguments");
    check(cls.children.at(2).children.at(1).kind == "class" && cls.children.at(3).children.size() == 2,
          "nested and decorated classes");
    (void)mytoy::parse("class Empty(): pass");
    (void)mytoy::parse("class C:\n    def f(self): nonlocal __class__");
    (void)mytoy::parse("class C:\n    __x__ = 1\n    global _C__x__");
    (void)mytoy::parse("class ___:\n    __x = 1\n    global ____x");
    rejects("class _C:\n    __x = 1\n    global _C__x");
    rejects("class C:\n    def f(self, __x): global _C__x");
    (void)mytoy::parse("def outer():\n    class A:\n        x = 2\n        def f(self): nonlocal x\n    x = 1\n    return A");
    (void)mytoy::parse("while True:\n    class A: pass\n    break");
    for (auto source : {"class True: pass", "class __debug__: pass", "class X", "class X():",
         "class X(metaclass=M, B): pass", "class X(a=1,a=2): pass", "class X(x for x in xs): pass",
         "def f():\n    class C: return 1", "while True:\n    class C: break", "while True:\n    class C: continue",
         "class A: from m import *", "class A: [(x := i) for i in items]", "class A: pass\nglobal A",
         "class A:\n    x = 1\n    def f(self): nonlocal x"}) rejects(source);
}

void errors() {
    for (auto source : {
             "break", "continue", "if True: break", "while True: pass\nelse: break",
             "while True: pass\ncontinue", "while True: pass\nbreak",
             "if True:", "if True:\npass", "if True:\n    # no statement\n",
             "if True: while True: pass", "else: pass", "elif True: pass",
             "if True: pass; else: pass", "pass pass", "pass 1", "break 1",
             "x =", "1 = x", "f() = 1",
             "True = 1", "False = 1", "None = 1", "__debug__ = 1", "x: int = 1",
             "def f(a, a): pass", "class : pass", "return 1", "return",
             "def f(x: lambda y=(z:=1): y): pass",
             "def f(a:): pass", "def f() -> : pass", "def f(a: (x:=1)): pass",
             "def True(): pass", "def __debug__(): pass", "def f(__debug__): pass",
             "def f(a,,b): pass", "def f(): pass\nreturn 1",
             "while True:\n    def f(): break\n", "for x in []:\n    def f(): continue\n",
             "def f():\n    for x in []:\n        def g(): break\n",
             "for x in []: pass\nelse: continue", "for x in []: pass\nbreak",
             "for True in []: pass", "for __debug__ in []: pass",
             "for x in: pass", "for x in []:",
             "1 += 2", "True += 2", "__debug__ += 2", "f() += 2",
             "x +=", "x += 1 = 2", "def f(): nonlocal x",
             "try: pass", "raise x",
             "del True", "del False", "del None", "del __debug__",
             "del (True)", "del (None)", "del [a, *b]", "del (a, b + 1)",
             "del [f()]", "del [x for x in xs]",
             "lambda: pass", "await f()", "yield 1", "async def f(): pass",
             "a[1:2,3]", "a[]",
             "f(*,)", "x := 1",
             "[1,,2]", "f(,)", "1 +", "not", "a not b", "a is not", "a if b",
             "a if else c", "a if b else", "if: pass", ";", "x;;y", "'a' 'b'"}) {
        rejects(source);
    }
    rejects(std::string(300, '-') + "1");
    rejects(std::string(300, '(') + "1" + std::string(300, ')'));
    std::string power = "1";
    for (int i = 0; i < 300; ++i) power += " ** 1";
    rejects(power);
}

} // namespace

int main() {
    try {
        expressions();
        lambdas();
        decorators();
        classes();
        attributes();
        tuples();
        dictionaries();
        sets();
        slicing();
        list_comprehensions();
        for_targets();
        statements();
        import_statements();
        barry_comparisons();
        nesting_limits();
        assignments_and_assertions();
        unpack_assignments();
        parameter_defaults();
        positional_only_and_keywords();
        mapping_arguments();
        errors();
        std::cout << "parser tests passed\n";
        return EXIT_SUCCESS;
    } catch (std::exception const& error) {
        std::cerr << "parser tests failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
