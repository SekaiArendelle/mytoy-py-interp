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
        std::cerr << label << ": output mismatch\nexpected:\n"
                  << expected << "actual:\n" << output.str() << '\n';
    } catch (std::exception const& error) {
        std::cerr << label << ": unexpected exception: " << error.what() << '\n';
    }
    ++failures;
}

void expect_error(std::string_view label, std::string_view source,
                  std::string_view expected) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
    } catch (std::runtime_error const& error) {
        if (std::string_view{error.what()}.find(expected) != std::string_view::npos)
            return;
        std::cerr << label << ": expected diagnostic containing '" << expected
                  << "', got: " << error.what() << '\n';
        ++failures;
        return;
    } catch (std::exception const& error) {
        std::cerr << label << ": wrong exception type: " << error.what() << '\n';
        ++failures;
        return;
    }
    std::cerr << label << ": expected std::runtime_error\n";
    ++failures;
}
} // namespace

int main() {
    expect_output("mapping arguments bind ordinary parameters", R"(def f(a, b=2):
    print(a, b)
f(**{'a': 1})
f(**{'b': 4, 'a': 3})
f(5, **{'b': 6})
f(a=7, **{})
f(**{}, **{'a': 8}, **{'b': 9})
)", "1 2\n3 4\n5 6\n7 2\n8 9\n");

    expect_output("kwargs preserves keyword order across mappings", R"(def f(**kwargs):
    print(kwargs)
f()
f(**{})
f(z=1, **{'b': 2, 'a': 3}, last=4, **{'tail': 5})
f(**{'not-an-identifier': 6, '': 7, 'class': 8})
)", "{}\n{}\n{'z': 1, 'b': 2, 'a': 3, 'last': 4, 'tail': 5}\n"
    "{'not-an-identifier': 6, '': 7, 'class': 8}\n");

    expect_output("positional-only vararg and kwargs names can be captured", R"(def f(a, /, *args, **kwargs):
    print(a, args, kwargs)
f(1, a=2, args=3, kwargs=4)
f(5, 6, 7, **{'a': 8, 'args': 9, 'kwargs': 10})
def g(a=11, /, **kwargs):
    print(a, kwargs)
g(a=12)
)", "1 () {'a': 2, 'args': 3, 'kwargs': 4}\n"
    "5 (6, 7) {'a': 8, 'args': 9, 'kwargs': 10}\n11 {'a': 12}\n");

    expect_output("keyword-only parameters and defaults precede extras", R"(def f(a=1, *args, required, optional=4, **kwargs):
    print(a, args, required, optional, kwargs)
f(required=3)
f(5, 6, 7, **{'extra': 10, 'optional': 9, 'required': 8})
def g(*, a=11, **kwargs):
    print(a, kwargs)
g()
g(**{'a': 12, 'b': 13})
)", "1 () 3 4 {}\n5 (6, 7) 8 9 {'extra': 10}\n11 {}\n12 {'b': 13}\n");

    expect_output("kwargs is a fresh shallow dictionary", R"(def f(**kwargs):
    print(kwargs is source, kwargs['child'] is child)
    return kwargs
child = [1]
source = {'child': child}
first = f(**source)
second = f(**source)
print(first is second, source)
child += [2]
print(first, second)
def empty(**kwargs):
    return kwargs
print(empty() is empty())
)", "False True\nFalse True\nFalse {'child': [1]}\n"
    "{'child': [1, 2]} {'child': [1, 2]}\nFalse\n");

    expect_output("call operands evaluate left to right once", R"(def mark(label, value):
    print(label)
    return value
def f(*args, **kwargs):
    print(args, kwargs)
def target():
    print('target')
    return f
target()(mark('pos', 1), *mark('star', [2, 3]), key=mark('keyword', 4), **mark('map1', {'a': 5}), tail=mark('tail', 6), **mark('map2', {'b': 7}))
)", "target\npos\nstar\nkeyword\nmap1\ntail\nmap2\n"
    "(1, 2, 3) {'key': 4, 'a': 5, 'tail': 6, 'b': 7}\n");

    expect_output("sole star plus empty mapping evaluates each operand once", R"(def star():
    print('star')
    return [1, 2]
def mapping():
    print('mapping')
    return {}
def f(*args, **kwargs):
    print(args, kwargs)
f(*star(), **mapping())
)", "star\nmapping\n(1, 2) {}\n");

    expect_output("star operands precede keywords even when written later", R"(def mark(label, value):
    print(label)
    return value
def f(*args, **kwargs):
    print(args, kwargs)
f(key=mark('keyword', 2), *mark('star', [1]), **mark('mapping', {'last': 3}))
)", "star\nkeyword\nmapping\n(1,) {'key': 2, 'last': 3}\n");

    expect_output("keyword-only default evaluated at definition not call", R"(def default():
    print('default')
    return [1]
def f(*, value=default(), **kwargs):
    print(value, kwargs)
f()
f(**{'extra': 2})
f(value=[3])
)", "default\n[1] {}\n[1] {'extra': 2}\n[3] {}\n");

    expect_output("nested closures retain kwargs and forward mappings", R"(def outer(a, /, *args, flag=3, **kwargs):
    def middle(**more):
        def inner(*, extra=4, **rest):
            print(a, args, flag, kwargs, more, extra, rest)
        return inner
    return middle
middle = outer(1, 2, flag=5, a=6, args=7)
inner = middle(token=8)
inner(**{'extra': 9, 'tail': 10})
inner()
def wrap(**kwargs):
    def invoke(f):
        return f(**kwargs)
    return invoke
def target(*, value):
    return value
print(wrap(value=11)(target))
)", "1 (2,) 5 {'a': 6, 'args': 7} {'token': 8} 9 {'tail': 10}\n"
    "1 (2,) 5 {'a': 6, 'args': 7} {'token': 8} 4 {}\n11\n");

    expect_error("duplicate stops before the next mapping",
                 "def f(**kw): pass\nf(**{'a': 1}, a=2, **missing)\n", "multiple values");
    expect_error("evaluate the whole named group before merging",
                 "def f(**kw): pass\nf(**{'a': 1}, a=2, b=missing)\n", "undefined name");
    expect_error("mapping duplicates explicit keyword",
                 "def f(**kwargs): pass\nf(a=1, **{'a': 2})\n", "multiple values");
    expect_error("explicit keyword duplicates mapping",
                 "def f(**kwargs): pass\nf(**{'a': 1}, a=2)\n", "multiple values");
    expect_error("duplicate across mappings",
                 "def f(**kwargs): pass\nf(**{'a': 1}, **{}, **{'a': 2})\n", "multiple values");
    expect_error("keyword duplicates positional parameter",
                 "def f(a, **kwargs): pass\nf(1, **{'a': 2})\n", "multiple values");
    expect_error("keyword duplicates unpacked positional parameter",
                 "def f(a, **kwargs): pass\nf(*[1], **{'a': 2})\n", "multiple values");
    expect_error("duplicate keyword-only parameter",
                 "def f(*, a=0, **kwargs): pass\nf(a=1, **{'a': 2})\n", "multiple values");
    expect_error("duplicate captured positional-only name",
                 "def f(a, /, **kwargs): pass\nf(0, a=1, **{'a': 2})\n", "multiple values");
    expect_error("integer is not a mapping",
                 "def f(**kwargs): pass\nf(**1)\n", "mapping");
    expect_error("None is not a mapping",
                 "def f(**kwargs): pass\nf(**None)\n", "mapping");
    expect_error("string is not a mapping",
                 "def f(**kwargs): pass\nf(**'ab')\n", "mapping");
    expect_error("pair iterable is not a mapping",
                 "def f(**kwargs): pass\nf(**[('a', 1)])\n", "mapping");
    expect_error("empty iterable is not an empty mapping",
                 "def f(**kwargs): pass\nf(**{}, **[])\n", "mapping");
    expect_error("equal non-string keys stop before the next operand",
                 "def f(**kw): pass\nf(**{1: 0}, **{True: 1}, **missing)\n", "multiple values");
    expect_error("unique non-string key is checked after merging",
                 "def f(**kw): pass\nf(**{1: 0}, **missing)\n", "undefined name");
    expect_error("integer keyword key",
                 "def f(**kwargs): pass\nf(**{1: 2})\n", "keywords must be strings");
    expect_error("None keyword key",
                 "def f(**kwargs): pass\nf(**{None: 2})\n", "keywords must be strings");
    expect_error("tuple keyword key after valid keyword",
                 "def f(**kwargs): pass\nf(**{'a': 1, ('b',): 2})\n", "keywords must be strings");
    expect_error("nonstring keys rejected without kwargs parameter",
                 "def f(a=0): pass\nf(**{False: 2})\n", "keywords must be strings");

    if (failures != 0)
        std::cerr << failures << " kwargs check(s) failed\n";
    return failures ? 1 : 0;
}
