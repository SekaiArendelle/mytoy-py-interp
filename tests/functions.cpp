#include "mytoy/runtime.hpp"
#include "../src/interpreter.hpp"

#include <exception>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace mytoy::runtime_detail {
struct ComprehensionLifetimeProbe {
    static std::weak_ptr<Environment> latest(Interpreter const& interpreter) {
        return interpreter.comprehensions_.at(interpreter.comprehensions_.size() - 1);
    }
};
} // namespace mytoy::runtime_detail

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

void expect_error(std::string_view label, std::string_view source,
                  std::string_view diagnostic = {}) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
        ++failures;
        std::cerr << label << ": expected std::runtime_error\n";
    } catch (std::runtime_error const& error) {
        if (std::string_view{error.what()}.empty()) {
            ++failures;
            std::cerr << label << ": empty diagnostic\n";
        } else if (std::string_view{error.what()}.find(diagnostic) == std::string_view::npos) {
            ++failures;
            std::cerr << label << ": expected diagnostic containing " << diagnostic
                      << ", got: " << error.what() << '\n';
        }
    } catch (std::exception const& error) {
        ++failures;
        std::cerr << label << ": wrong exception type: " << error.what() << '\n';
    }
}

} // namespace

int main() {
    {
        using mytoy::runtime_detail::ComprehensionLifetimeProbe;
        std::ostringstream output;
        mytoy::runtime_detail::Interpreter interpreter(output);
        interpreter.execute(mytoy::parse("f = [lambda: i for i in [42]][0]\nf()\n"));
        auto called = ComprehensionLifetimeProbe::latest(interpreter);
        if (called.expired()) throw std::runtime_error("live lambda lost its comprehension");
        interpreter.execute(mytoy::parse("del f"));
        if (!called.expired()) throw std::runtime_error("call frame retained discarded lambda's comprehension");

        interpreter.execute(mytoy::parse("g = [lambda: lambda: i for i in [7]][0]()"));
        auto escaped = ComprehensionLifetimeProbe::latest(interpreter);
        if (escaped.expired()) throw std::runtime_error("escaped closure lost its comprehension");
        interpreter.execute(mytoy::parse("print(g())\ndel g\n"));
        if (output.str() != "7\n" || !escaped.expired())
            throw std::runtime_error("incorrect escaped closure lifetime");
    }
    expect_output("deferred annotations cache and evaluation order", R"(events = []
def mark(x):
    events.append(x)
    return x
def f(a: mark('a'), /, b: mark('b')=mark(2), *args: mark('args'), c: mark('c')=3, **kw: mark('kw')) -> later:
    return a + b + c
print(f(1), events)
later = 42
annotations = getattr(f, '__annotations__')
print(annotations, events)
later = 99
print(f.__annotations__ is annotations, annotations['return'], f.__annotate__(1)['return'])
)", "6 [2]\n{'a': 'a', 'b': 'b', 'args': 'args', 'c': 'c', 'kw': 'kw', 'return': 42} [2, 'a', 'b', 'args', 'c', 'kw']\nTrue 42 99\n");
    expect_output("annotation scope is outside function parameters", R"(def outer():
    def f(x: x, *, y: 'forward') -> str: pass
    x = 4
    return f
f = outer()
print(f.__annotations__['x'], f.__annotations__['y'], f.__annotations__['return'] is str)
@lambda fn: fn.__annotations__
def g() -> 5: pass
print(g)
)", "4 forward True\n{'return': 5}\n");
    expect_output("annotation hook and cache replacement", R"(f = lambda: None
print(f.__annotations__, f.__annotate__)
f.__annotate__ = lambda fmt: {'format': fmt}
a = f.__annotations__
f.__annotate__ = None
print(a, a is f.__annotations__)
def install(fmt):
    f.__annotations__ = {'inner': 1}
    return {}
f.__annotate__ = install
print(f.__annotations__, f.__annotate__)
del f.__annotations__
print(f.__annotations__, a is f.__annotations__)
)", "{} None\n{'format': 1} True\n{'inner': 1} None\n{} False\n");
    expect_output("named expressions in annotation lambda bodies", R"(def f(x: lambda: (z:=1)): pass
print(f.__annotations__['x']())
)", "1\n");
    expect_output("nested default inside annotation lambda body", R"(z = 0
def f(x: lambda: (lambda y=(z:=3): y)): pass
print(f.__annotations__['x']()(), z)
)", "3 0\n");
    expect_error("walrus in keyword-only annotation lambda default",
                 "def f(x: lambda *, y=(z:=1): y): pass", "assignment expression in annotation");
    expect_error("walrus in nested return annotation lambda default",
                 "def f() -> (lambda g=(lambda y=(z:=1): y): g): pass", "assignment expression in annotation");
    expect_output("annotation lambda defaults respect scope and deferred evaluation", R"(events = []
z = 0
def mark():
    events.append('default')
    return 7
def f() -> (lambda *, y=mark(), g=(lambda v: (z:=v)): g(y)): pass
print(events)
h = f.__annotations__['return']
print(events, h(), h(y=9), z)
print(f.__annotations__['return'] is h, events)
)", "[]\n['default'] 7 9 0\nTrue ['default']\n");
    expect_error("annotation dictionary cycle", "def f(): pass\nf.__annotations__['x'] = f", "cyclic");
    expect_error("annotation hook cycle", "def f(): pass\nf.__annotate__ = f", "cyclic");
    expect_error("missing annotation", "def f(x: unknown): pass\nprint(f.__annotations__)", "unknown");
    expect_error("invalid annotation", "def f(): pass\nf.__annotations__ = []", "dict object");
    expect_error("invalid annotate hook", "def f(): pass\nf.__annotate__ = 2", "callable or None");
    expect_error("delete annotate hook", "def f(): pass\ndel f.__annotate__", "cannot be deleted");
    expect_error("bad hook result", "def f(): pass\nf.__annotate__ = lambda x: 1\nf.__annotations__", "must return a dict");
    expect_error("unsupported format", "def f() -> 42: pass\nf.__annotate__(3)", "unsupported annotation format");
    expect_output("lambda signatures and nested defaults", R"(f = lambda a, /, b=2, *args, c=3, **kw: (a, b, args, c, kw)
print(f(1), f(4, 5, 6, c=7, a=8))
print((lambda x=lambda y=lambda z=1: z: y(): x())())
print(f.__name__, f.__qualname__, f.__doc__, (lambda: 'text')())
print(sorted([3, 1, 4], key=lambda x: -x))
)", "(1, 2, (), 3, {}) (4, 5, (6,), 7, {'a': 8})\n1\n<lambda> <lambda> None text\n[4, 3, 1]\n");
    expect_output("lambda captures and local named expressions", R"(def outer(x):
    return lambda y: lambda z: x + y + z
f = outer(1)(2)
print(f(3), f.__qualname__)
x = 10
print((lambda: (x := 4))(), x)
print([(lambda: (i := 9))() for i in range(2)])
@lambda f: f()
def answer(): return 42
print(answer)
)", "6 outer.<locals>.<lambda>.<locals>.<lambda>\n4 10\n[9, 9]\n42\n");
    expect_output("lambdas retain shared comprehension cells", R"(late = [lambda: i for i in range(3)]
early = [lambda i=i: i for i in range(3)]
print([f() for f in late], [f() for f in early])
g = (lambda: x for x in [7, 8])
f = next(g)
print(f(), f.__qualname__)
next(g)
g.close()
print(f())
)", "[2, 2, 2] [0, 1, 2]\n7 <genexpr>.<lambda>\n8\n");
    expect_output("nested closure outlives temporary lambda and comprehension", R"(f = [lambda: lambda: i for i in [42]][0]()
print(f())
for n in range(100):
    discarded = [lambda: x for x in [n]]
    discarded[0]()
    del discarded
print(f())
g = [lambda: (i for _ in range(2)) for i in [7]][0]()
print(list(g))
)", "42\n42\n[7, 7]\n");
    expect_error("lambda required argument", "(lambda a: a)()", "missing required argument");
    expect_output("definition names survive aliasing and rebinding", R"(def outer():
    def inner():
        def leaf(): pass
        return leaf
    return inner
alias = outer
outer = None
f = alias()
print(alias.__name__, alias.__qualname__)
print(f.__name__, f.__qualname__, f().__qualname__)
)", "outer outer\ninner outer.<locals>.inner outer.<locals>.inner.<locals>.leaf\n");
    expect_output("explicit global and nonlocal definition names", R"(def outer():
    local = None
    def install():
        global exported
        nonlocal local
        def exported(): pass
        def local(): pass
    install()
    return local
f = outer()
print(exported.__name__, exported.__qualname__)
print(f.__name__, f.__qualname__)
)", "exported exported\nlocal outer.<locals>.install.<locals>.local\n");
    expect_error("functions reject generator attributes", "def f(): pass\nf.gi_state\n", "no attribute");
    expect_output("positional default tuple excludes keyword-only defaults", R"(def required(a, *, flag=True): pass
def mixed(a=1, /, b=None, c=3, *args, d=4, e=5): return a, b, c, d, e
print(required.__defaults__, mixed.__defaults__, mixed.__defaults__ is mixed.__defaults__)
print(mixed(7, c=8, d=9), mixed())
)", "None (1, None, 3) True\n(7, None, 8, 9, 5) (1, None, 3, 4, 5)\n");
    expect_output("defaults share definition-time objects with calls", R"(def make():
    def f(items=[]): return items
    return f
f = make()
g = make()
f.__defaults__[0].append(1)
f().append(2)
print(f.__defaults__, f() is f.__defaults__[0], g.__defaults__)
)", "([1, 2],) True ([],)\n");
    expect_output("replace, extend and clear live function defaults", R"(def f(a, /, b=2, *args, c, **kw): return a, b, args, c, kw
alias = f
values = (3, 4)
opts = {'c': 5}
f.__defaults__ = values
alias.__kwdefaults__ = opts
print(alias.__defaults__ is values, f.__kwdefaults__ is opts, f())
opts['c'] = 6
f.__defaults__ += (7,)
print(f(), f(1, b=8, c=9))
f.__defaults__ = (10,)
print(f(11))
del alias.__defaults__, f.__kwdefaults__
print(f.__defaults__, alias.__kwdefaults__, f(1, 2, c=3))
f.__defaults__ = f.__kwdefaults__ = None
del f.__defaults__, f.__kwdefaults__
)", "True True (3, 4, (), 5, {})\n(4, 7, (), 6, {}) (1, 8, (), 9, {})\n(11, 10, (), 6, {})\nNone None (1, 2, (), 3, {})\n");
    expect_error("wrong positional defaults", "def f(): pass\nf.__defaults__ = []", "tuple object");
    expect_error("wrong keyword defaults", "def f(): pass\nf.__kwdefaults__ = ()", "dict object");
    expect_error("removed default", "def f(x=1): pass\nf.__defaults__ = None\nf()", "missing required argument");
    expect_error("removed kw default", "def f(*, x=1): pass\ndel f.__kwdefaults__\nf()", "missing required keyword-only");
    expect_error("circular defaults", "def f(): pass\nf.__defaults__ = (f,)", "cyclic function");
    expect_error("circular keyword defaults", "def f(): pass\nf.__kwdefaults__ = {'x': [f]}", "cyclic function");
    expect_error("mutual default cycle", "def f(): pass\ndef g(): pass\nf.__defaults__ = (g,)\ng.__kwdefaults__ = {'x': f}", "cyclic function");
    expect_error("late replacement cycle", "def f(): pass\na = []\nf.__defaults__ = (a,)\na.append(f)", "cyclic lists");
    expect_error("cycle via exposed defaults", "a = []\ndef f(x=a): pass\na.append(f.__defaults__)\n", "cyclic lists");
    expect_error("cycle via keyword default", "a = []\ndef f(x=1, *, y=a): pass\na.append(f)\n", "cyclic lists");
    expect_output("live keyword defaults and explicit overrides", R"(def required(a=1, *, b): pass
def f(a=1, *args, b=[], c, d=None, **kw): return a, b, c, d, kw
opts = f.__kwdefaults__
print(required.__kwdefaults__, opts, opts is f.__kwdefaults__)
opts['b'].append(2)
opts['c'] = 3
opts['d'] = 4
opts['a'] = 9
opts['unknown'] = 10
opts[42] = 11
print(f(), f(**{'b': 5, 'c': 6}))
del opts['b']
print(f(b=7))
opts.clear()
print(f.__kwdefaults__, f(b=1, c=2, d=3))
)", "None {'b': [], 'd': None} True\n(1, [2], 3, 4, {}) (1, 5, 6, 4, {})\n(1, 7, 3, 4, {})\n{} (1, 1, 2, 3, {})\n");
    expect_error("deleted keyword default becomes required",
                 "def f(*, x=1): pass\ndel f.__kwdefaults__['x']\nf()\n", "missing required keyword-only argument 'x'");
    expect_error("keyword defaults dictionary inside its own default list",
                 "def f(*, x=[]): pass\nf.__kwdefaults__['x'].append(f.__kwdefaults__)\n", "cyclic lists");
    expect_error("function in own keyword defaults",
                 "def f(*, x=1): pass\nf.__kwdefaults__['x'] = f\n", "cyclic dictionaries");
    expect_output("function docstrings are definition metadata", R"py(def outer():
    ('  title  ')
    'not the docstring'
    def inner():
        r'raw\ntext'
        return 42
    return inner
f = outer()
print(repr(outer.__doc__), repr(f.__doc__), f.__doc__ is f.__doc__, f())
def empty(): ''
def late():
    pass
    'too late'
def computed(): 'a' + 'b'
print(repr(empty.__doc__), empty(), late.__doc__, computed.__doc__)
)py", "'title  ' 'raw\\\\ntext' True 42\n'' None None None\n");
    expect_output("docstring tab stops, margins and blank lines", R"py(def f():
    """  Heading
        first
          second

        last
    """
def g(): '\n\tone\n\t  two\n'
def h(): '   a\n   \n  '
print(repr(f.__doc__), repr(g.__doc__), repr(h.__doc__))
)py", "'Heading\\nfirst\\n  second\\n\\nlast\\n' '\\none\\n  two\\n' 'a\\n   \\n  '\n");
    expect_output("docstrings normalize physical newlines before decoding",
                  "def f(): '''title\r\n    a\r\n\r\n    b\\r'''\n"
                  "def g(): r'''title\r    a\r    b'''\n"
                  "print(repr(f.__doc__), repr(g.__doc__))\n",
                  "'title\\na\\n\\nb\\r' 'title\\na\\nb'\n");
    expect_output("docstring prefixes", R"(def lower(): u'one'
def upper(): U'two'
def binary(): b'bytes'
def formatted(): f'text'
print(lower.__doc__, upper.__doc__, binary.__doc__, formatted.__doc__)
)", "one two None None\n");
    expect_output("function module captures the global name at definition", R"(def outer(__name__):
    def inner(): pass
    return inner
if __name__ == '__main__':
    print(outer.__module__, outer.__module__ is __name__)
__name__ = 'package.example'
f = outer('local')
del __name__
g = outer('local')
print(outer.__module__, f.__module__, g.__module__)
)", "__main__ True\n__main__ package.example None\n");
    expect_output("function captures module before rebinding its name", R"(def __name__(): pass
print(__name__.__module__)
)", "__main__\n");
    expect_output("function module follows default evaluation and shares objects", R"(def rename():
    global __name__
    __name__ = []
def f(x=rename()): pass
alias = __name__
__name__ = 'later'
alias.append(42)
print(f.__module__ is alias, f.__module__)
)", "True [42]\n");
    expect_error("function in its own module list",
                 "__name__ = []\ndef f(): pass\n__name__.append(f)\n", "cyclic lists");
    expect_output("function attribute dictionaries are live and per definition", R"(def factory():
    def inner(): pass
    return inner
f = factory()
g = factory()
d = f.__dict__
print(d, d is f.__dict__, d is g.__dict__)
d['payload'] = []
f.payload.append(3)
d['other'] = g
print(f.payload is d['payload'], d['payload'], f.other(), g.__dict__)
d['__name__'] = 'hidden'
d['__dict__'] = 1
d[42] = 'unrelated'
print(f.__name__, f.__dict__ is d, d['__name__'], d[42])
)", "{} True False\nTrue [3] None {}\ninner True hidden unrelated\n");
    expect_error("deleted custom function attribute",
                 "def f(): pass\nf.__dict__['x'] = 1\ndel f.__dict__['x']\nf.x\n", "no attribute");
    expect_error("function in its own attributes",
                 "def f(): pass\nf.__dict__['self'] = f\n", "cyclic dictionaries");
    expect_error("indirect function attributes cycle",
                 "def f(): pass\nf.__dict__['xs'] = []\nf.xs.append(f)\n", "cyclic lists");
    expect_output("function attribute assignment and deletion", R"(def f(): pass
def receiver():
    print('receiver')
    return f
def rhs():
    print('rhs')
    return 3
receiver().x = rhs()
receiver().x += rhs()
f.y = f.z = f.x
f.a, *f.b = [1, 2, 3]
del f.y, f.a
print(f.__dict__)
)", "rhs\nreceiver\nreceiver\nrhs\n{'x': 6, 'z': 6, 'b': [2, 3]}\n");
    expect_error("missing augmented function attribute", "def f(): pass\nf.x += 1\n", "no attribute");
    expect_output("dynamic attributes distinguish absent values from None", R"(def f(): pass
key = 'not an identifier'
fallback = []
print(hasattr(f, key), getattr(f, key, fallback) is fallback)
print(setattr(f, key, None), hasattr(f, key), getattr(f, key, 42))
print(delattr(f, key), hasattr(f, key), f.__dict__)
setattr(f, '__defaults__', (1,))
print(f.__defaults__, delattr(f, '__defaults__'), getattr(f, '__defaults__', 7))
getattr(fallback, 'append')(3)
print(fallback, getattr(range(5), 'stop'), hasattr(None, 'missing'))
g = (i for i in [])
setattr(g, '__name__', 'renamed')
print(g.__name__, hasattr(g, 'gi_yieldfrom'), getattr(g, 'gi_yieldfrom', 8))
)", "False True\nNone True None\nNone False {}\n(1,) None None\n[3] 5 False\nrenamed True None\n");
    expect_error("dynamic missing attribute", "getattr([], 'abc')", "no attribute");
    expect_error("dynamic dictionary deletion", "def f(): pass\ndelattr(f, '__dict__')", "cannot delete __dict__");
    expect_error("dynamic read-only deletion", "delattr(range(3), 'stop')", "assignment target");
    expect_error("dynamic missing deletion", "def f(): pass\ndelattr(f, 'abc')", "no attribute");
    expect_error("dynamic cycle", "def f(): pass\nsetattr(f, 'self', f)", "cyclic dictionaries");
    expect_error("dynamic invalid name", "getattr([], 1, None)", "attribute name must be string");
    expect_error("hasattr invalid name", "hasattr([], None)", "attribute name must be string");
    expect_error("dynamic keyword", "getattr([], name='abc')", "keyword");
    expect_error("dynamic setter arity", "setattr([], 'a')", "three arguments");
    expect_error("dynamic deletion arity", "delattr()", "two arguments");
    expect_output("mutable function metadata does not change lexical nesting", R"(def f():
    def inner(): pass
    return inner
alias = f
f.__name__ += '_new'
f.__qualname__ = 'other'
print(alias.__name__, alias.__qualname__, f().__qualname__)
obj = []
f.__doc__ = alias.__module__ = obj
print(alias.__doc__ is obj, f.__module__ is obj)
del f.__doc__, alias.__module__
print(f.__doc__, f.__module__)
)", "f_new other f.<locals>.inner\nTrue True\nNone None\n");
    expect_output("replace and share function dictionaries", R"(def f(): pass
def g(): pass
f.item = 1
old = f.__dict__
d = {'item': 2, '__name__': 'hidden'}
f.__dict__ = g.__dict__ = d
print(f.__dict__ is d, old['item'], f.item, f.__name__)
g.item += 3
print(f.item, d['item'])
)", "True 1 2 f\n5 5\n");
    expect_error("function name type", "def f(): pass\nf.__name__ = 1\n", "string object");
    expect_error("function qualname deletion", "def f(): pass\ndel f.__qualname__", "string object");
    expect_error("cannot delete function dictionary", "def f(): pass\ndel f.__dict__\n", "cannot delete __dict__");
    expect_error("function dictionary type", "def f(): pass\nf.__dict__ = None", "dictionary");
    expect_error("function dictionary cycle", "def f(): pass\nf.__dict__ = {'f': f}", "cyclic function");
    expect_error("doc cycle", "def f(): pass\na = []\nf.__doc__ = a\na.append(f)", "cyclic lists");
    expect_error("cross-function metadata cycle",
                 "def f(): pass\ndef g(): pass\nf.__doc__ = g\ng.__module__ = [f]", "cyclic function");
    expect_output("cleared metadata no longer blocks container writes", R"(def f(): pass
a = []
f.__module__ = f.__doc__ = a
del f.__doc__
f.__module__ = 'new'
a.append(f)
print(a[0] is f)
)", "True\n");
    expect_error("module cycle", "def f(): pass\nf.__module__ = f", "cyclic function");
    expect_error("missing function attribute deletion", "def f(): pass\ndel f.x\n", "no attribute");
    expect_error("direct attribute cycle", "def f(): pass\nf.x = f\n", "cyclic dictionaries");
    expect_output("decorator evaluation, application and binding order", R"(f = 'old'
def make(label):
    print('evaluate', label)
    def decorate(fn):
        print('apply', label, f)
        def wrapper(): return label + fn()
        return wrapper
    return decorate
def default():
    print('default')
    return '!'
@make('a')
@make('b')
def f(x=default()): return x
print(f())
)", "evaluate a\nevaluate b\ndefault\napply b old\napply a old\nab!\n");
    expect_output("nested decorators and named expressions", R"(def outer():
    def mark(fn):
        fn.label = fn.__doc__
        return fn
    @saved := mark
    def f(): 'ok'
    print(saved is mark, f.label, f.__qualname__)
outer()
@callable
def replaced(): pass
print(replaced)
)", "True ok outer.<locals>.f\nTrue\n");
    expect_output("capture decorator before defaults rebind it", R"(def change():
    global deco
    deco = 0
deco = callable
@deco
def f(x=change()): pass
print(f, deco)
)", "True 0\n");
    expect_output("nonlocal decorator and recursion through global wrapper", R"(def outer():
    def deco(fn):
        def wrapped(n): return 1 + fn(n)
        return wrapped
    def install():
        nonlocal deco
        global count
        @deco
        def count(n): return count(n - 1) if n else 0
    install()
outer()
print(count(3))
)", "4\n");
    {
        std::ostringstream output;
        mytoy::runtime_detail::Interpreter interpreter(output);
        auto tree = mytoy::parse(R"(f = 'old'
def outer(fn): print('unexpected')
def inner(fn):
    print(f)
    return missing_result
@outer
@inner
def f(): pass
)");
        bool failed = false;
        try {
            interpreter.execute(tree);
        } catch (std::runtime_error const& error) {
            failed = std::string_view(error.what()).find("missing_result") != std::string_view::npos;
        }
        interpreter.execute(mytoy::parse("print(f)"));
        if (!failed || output.str() != "old\nold\n") {
            ++failures;
            std::cerr << "failed decorator must stop application and preserve the old binding\n";
        }
    }
    expect_error("decorator expression fails before defaults",
                 "@missing_decorator\ndef f(x=missing_default): pass\n", "missing_decorator");
    expect_error("non-callable decorator", "@42\ndef f(): pass\n", "not callable");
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

    expect_output("trailing defaults and positional overrides", R"(def combine(a, b=20, c=30):
    print(a, b, c)
combine(1)
combine(1, 2)
combine(1, 2, 3)
def optional(x=7):
    return x
print(optional(), optional(9))
)", "1 20 30\n1 2 30\n1 2 3\n7 9\n");

    expect_output("defaults evaluate once at definition time left to right", R"(def mark(x):
    print(x)
    return x
seed = 10
def capture(seed=mark(seed), second=mark(seed + 1)):
    print(seed, second)
print("defined")
seed = 99
capture()
capture()
)", "10\n11\ndefined\n10 11\n10 11\n");

    expect_output("defaults see previous function name binding", R"(def target():
    return 42
def target(previous=target):
    return previous()
print(target(), target())
)", "42 42\n");

    expect_output("nested defaults capture enclosing definition-time values", R"(def outer(value):
    def inner(value=value + 1):
        return value
    value = 100
    print(inner(), inner(7))
outer(10)
outer(20)
)", "11 7\n21 7\n");

    expect_output("defaults survive an enclosing call", R"(def factory(seed):
    def collect(value=None, items=[seed]):
        items += [value]
        return items
    return collect
a = factory(1)
b = factory(2)
print(a())
print(a(3), b())
)", "[1, None]\n[1, None, 3] [2, None]\n");

    expect_output("mutable defaults are shared but overrides are independent", R"(def collect(value, items=[]):
    items += [value]
    return items
first = collect(1)
print(first)
print(collect(2), first)
other = [8]
print(collect(3, other), other)
print(collect(4), first)
)", "[1]\n[1, 2] [1, 2]\n[8, 3] [8, 3]\n[1, 2, 4] [1, 2, 4]\n");

    expect_output("separate definitions own distinct mutable defaults", R"(def collect(value, items=[]):
    items += [value]
    return items
old = collect
def collect(value, items=[]):
    items += [value]
    return items
print(old(1), collect(2))
print(old(3), collect(4))
)", "[1] [2]\n[1, 3] [2, 4]\n");

    expect_output("reordered and mixed keyword arguments", R"(def combine(a, b, c):
    print(a, b, c)
combine(c=3, a=1, b=2)
combine(4, c=6, b=5)
combine(7, 8, c=9)
)", "1 2 3\n4 5 6\n7 8 9\n");

    expect_output("keywords override selected defaults", R"(def combine(a=1, b=2, c=3):
    print(a, b, c)
combine(c=9)
combine(b=8, a=7)
combine(4, c=6)
combine()
)", "1 2 9\n7 8 3\n4 2 6\n1 2 3\n");

    expect_output("positional-only parameters and defaults across slash", R"(def combine(a, b=2, /, c=3):
    print(a, b, c)
combine(1)
combine(4, c=6)
combine(7, 8, c=9)
combine(10, 11, 12)
def identity(value, /):
    return value
print(identity(13))
def optional(value=14, /):
    return value
print(optional(), optional(15))
)", "1 2 3\n4 2 6\n7 8 9\n10 11 12\n13\n14 15\n");

    expect_output("variadic positional arguments are tuples", R"(def capture(*args):
    print(args)
capture()
capture(1)
capture(1, 2, 3)
def mixed(first, *rest, flag=4):
    print(first, rest, flag)
mixed(1)
mixed(1, 2, 3, flag=5)
)", "()\n(1,)\n(1, 2, 3)\n1 () 4\n1 (2, 3) 5\n");

    expect_output("keyword-only defaults and required parameters in mixed order", R"(def mixed(*args, before=10, required, after=20, last):
    print(args, before, required, after, last)
mixed(last=4, required=2)
mixed(7, 8, last=4, after=3, required=2, before=1)
def bare(*, before=10, required, after=20):
    print(before, required, after)
bare(required=2)
bare(before=1, required=2)
bare(after=3, required=2, before=1)
)", "() 10 2 20 4\n(7, 8) 1 2 3 4\n10 2 20\n1 2 20\n1 2 3\n");

    expect_output("escaped closure retains varargs and keyword-only aliases", R"(def outer(*items, marker):
    def inner():
        print(items, items[0] is marker)
    return inner
shared = []
show = outer(shared, marker=shared)
shared += [3]
show()
)", "([3],) True\n");

    expect_output("slash combines with variadic and bare star parameters", R"(def variadic(first, /, second=2, *rest, required, optional=4):
    print(first, second, rest, required, optional)
variadic(1, required=3)
variadic(1, 2, 5, 6, optional=7, required=3)
def bare(first, /, second=2, *, required, optional=4):
    print(first, second, required, optional)
bare(1, required=3)
bare(1, second=5, optional=6, required=3)
)", "1 2 () 3 4\n1 2 (5, 6) 3 7\n1 2 3 4\n1 5 3 6\n");

    expect_output("keyword-only defaults evaluate once and share mutable values", R"(def mark(value):
    print(value)
    return value
seed = 10
def collect(value, *args, items=mark([]), snapshot=mark(seed)):
    items += [value]
    print(args, items, snapshot)
print("defined")
seed = 99
collect(1)
collect(2, 7)
collect(3, items=[8], snapshot=20)
collect(4)
def bare(*, items=[]):
    items += [1]
    print(items)
bare()
bare()
)", "[]\n10\ndefined\n() [1] 10\n(7,) [1, 2] 10\n() [8, 3] 20\n() [1, 2, 4] 10\n[1]\n[1, 1]\n");

    expect_output("nested keyword calls preserve source evaluation order", R"(def mark(value):
    print(value)
    return value
def combine(a, b, c):
    print(a, b, c)
def choose():
    print("callee")
    return combine
choose()(mark(1), c=mark(value=mark(3)), b=mark(2))
)", "callee\n1\n3\n3\n2\n1 2 3\n");

    expect_output("call unpacking accepts supported iterables and multiple stars", R"(def capture(*args):
    print(args)
capture(*[])
capture(*[1, 2], 3, *(4, 5), *[], 6)
capture(*"ab", *range(2))
)", "()\n(1, 2, 3, 4, 5, 6)\n('a', 'b', 0, 1)\n");

    expect_output("builtins accept unpacked positional arguments", R"(print(*[1, 2], *(3, 4))
print(len(*[[1, 2, 3]]))
print(*range(*[1, 6, 2]))
print(*[])
)", "1 2 3 4\n3\n1 3 5\n\n");

    expect_output("star expressions precede keywords regardless of textual order", R"(def mark(label, value):
    print(label)
    return value
def capture(*args, first, second):
    print(args, first, second)
def choose():
    print("callee")
    return capture
choose()(first=mark("keyword one", 10), *mark("star one", [1]), second=mark("keyword two", 20), *mark("star two", [2, 3]))
)", "callee\nstar one\nstar two\nkeyword one\nkeyword two\n(1, 2, 3) 10 20\n");

    expect_output("unpacking preserves callable and mutable argument aliases", R"(def capture(value, *rest):
    value += [7]
    print(value is rest[0])
alias = capture
shared = []
alias(*[shared], *(shared,))
print(shared)
emit = print
emit(*[8, 9])
)", "True\n[7]\n8 9\n");

    expect_output("sole star is consumed after keyword side effects", R"(def mutate(xs):
    xs += [2]
def capture(*args, flag):
    print(args)
xs = [1]
capture(*xs, flag=mutate(xs))
capture(*xs, *[], flag=mutate(xs))
print(xs)
)", "(1, 2)\n(1, 2)\n[1, 2, 2]\n");
    expect_error("sole star checks iterability after keyword evaluation",
                 "print(*42, flag=1/0)\n", "division by zero");
    expect_error("aggregate call unpacking limit", "print(*[0], *range(1000000))\n",
                 "too many unpacked arguments");
    expect_error("builtin keyword before empty expansion", "print(x=1, *[])\n",
                 "unexpected keyword argument 'x'");
    expect_error("noniterable starred argument", "print(*42)\n", "value is not iterable");
    expect_error("noniterable star after valid unpacking",
                 "print(*[1], *None)\n", "value is not iterable");
    expect_error("unpacking duplicates a keyword value",
                 "def capture(value):\n    pass\ncapture(*[1], value=2)\n",
                 "multiple values");
    expect_error("keyword before star still duplicates positional value",
                 "def capture(value):\n    pass\ncapture(value=2, *[1])\n",
                 "multiple values");
    expect_error("multiple stars exceed fixed positional arity",
                 "def capture(value):\n    pass\ncapture(*[1], *[2])\n");

    expect_error("vararg name is not a keyword parameter",
                 "def capture(*args):\n    return args\ncapture(args=1)\n");
    expect_error("populated vararg rejects its name as a keyword",
                 "def capture(*args):\n    return args\ncapture(1, args=2)\n");
    expect_error("missing required keyword-only argument after vararg",
                 "def capture(*args, optional=1, required):\n    pass\ncapture(2, 3)\n");
    expect_error("missing required keyword-only argument after bare star",
                 "def capture(*, optional=1, required):\n    pass\ncapture()\n");
    expect_error("bare star rejects positional arguments",
                 "def capture(*, value=1):\n    pass\ncapture(2)\n");
    expect_error("keyword-only argument cannot consume excess positional",
                 "def capture(first, /, *, required):\n    pass\ncapture(1, 2, required=3)\n");
    expect_error("slash still rejects keywords with varargs",
                 "def capture(first, /, *args):\n    pass\ncapture(1, first=2)\n");
    expect_error("keyword-only default evaluates even without a call",
                 "def unused(*, value=missing_default):\n    pass\n");

    expect_error("unexpected keyword argument",
                 "def identity(value):\n    return value\nidentity(other=1)\n");
    expect_error("keyword call missing required argument",
                 "def add(a, b):\n    return a + b\nadd(b=2)\n");
    expect_error("positional-only argument passed by keyword",
                 "def identity(value, /):\n    return value\nidentity(value=1)\n");
    expect_error("defaulted positional-only argument passed by keyword",
                 "def optional(value=1, /):\n    return value\noptional(value=2)\n");
    expect_error("argument assigned positionally and by keyword",
                 "def add(a, b=2):\n    return a + b\nadd(1, a=3)\n");
    expect_error("print rejects unknown keywords", "print(value=1)\n");
    expect_error("len rejects keywords", "len(obj=[1])\n");
    expect_error("range rejects keywords", "range(stop=3)\n");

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

    expect_error("missing required argument before defaults",
                 "def add(a, b=2):\n    return a + b\nadd()\n");
    expect_error("excess arguments with defaults",
                 "def add(a, b=2):\n    return a + b\nadd(1, 2, 3)\n");
    expect_error("excess arguments with all parameters defaulted",
                 "def optional(x=1):\n    return x\noptional(2, 3)\n");
    expect_error("required parameter after default",
                 "def invalid(a=1, b):\n    pass\n");
    expect_error("unused default still evaluates at definition time",
                 "def unused(x=missing_default):\n    pass\n");

    if (failures != 0) {
        std::cerr << failures << " function/for test(s) failed\n";
        return 1;
    }
    std::cout << "Function and for-loop tests passed\n";
    return 0;
}
