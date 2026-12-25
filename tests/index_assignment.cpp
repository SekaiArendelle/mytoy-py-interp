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
                  std::string_view diagnostic,
                  std::string_view expected_output = {}) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
    } catch (std::runtime_error const& error) {
        if (std::string_view{error.what()}.find(diagnostic) != std::string_view::npos &&
            output.str() == expected_output)
            return;
        std::cerr << label << ": expected diagnostic containing '" << diagnostic
                  << "' and output:\n" << expected_output
                  << "actual diagnostic: " << error.what()
                  << "\nactual output:\n" << output.str() << '\n';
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
    expect_output("delete list and dictionary items", R"(items = [1, 2, 3]
alias = items
del items[-2]
mapping = {'a': 1, 'b': 2, 'c': 3}
del mapping['b']
print(items, alias, mapping)
)", "[1, 3] [1, 3] {'a': 1, 'c': 3}\n");
    expect_error("delete missing list item", "items = []\ndel items[0]\n", "out of range");
    expect_error("delete missing dictionary item", "mapping = {}\ndel mapping['x']\n", "key not found");
    expect_error("delete immutable item", "items = (1,)\ndel items[0]\n", "item deletion");
    expect_error("dictionary deletion invalidates iteration", R"(mapping = {'a': 1, 'b': 2}
for key in mapping:
    del mapping[key]
)", "dictionary changed size");
    expect_output("nested delete targets preserve left-to-right order", R"(items = [10, 20, 30]
del [items[0], (items[1],)]
print(items)
)", "[20]\n");
    expect_output("delete target expressions evaluate left to right", R"(items = [1]
def container(label, value):
    print(label)
    return value
def index():
    print("index")
    return 0
del container("first", items)[index()]
print(items)
)", "first\nindex\n[]\n");
    expect_output("slice expression used as a dictionary deletion key", R"(mapping = {'a': 1}
del mapping['ab'[:1]]
print(mapping)
)", "{}\n");
    expect_output("delete indexed targets sequentially in function", R"(items = [1, 2, 3]
def remove_first_two():
    del items[0], items[0]
remove_first_two()
print(items)
)", "[3]\n");

    expect_output("list replacement negative and bool indices", R"(a = [1, 2, 3]
alias = a
a[0] = 10
a[-1] = 30
a[-3] = 11
a[True] = 20
a[False] += 1
print(a, alias, a is alias, len(a))
)", "[12, 20, 30] [12, 20, 30] True 3\n");

    expect_output("dictionary insertion replacement and equal keys", R"(d = {'b': 1, 'a': 2}
alias = d
d['b'] = 3
d['c'] = 4
d[-1] = 5
d[True] = 'old'
d[1.0] = 'new'
print(d, len(d), alias is d)
first = (True,)
second = (1,)
e = {first: 1}
e[second] = 2
for key in e:
    print(key is first, key is second, e[key])
)", "{'b': 3, 'a': 2, 'c': 4, -1: 5, True: 'new'} 5 True\nTrue False 2\n");

    expect_output("nested assignments preserve shallow aliases", R"(child = [0, 1]
d = {'child': child}
a = [d, child]
a[0]['child'][-1] = 9
a[1][0] += 2
d['extra'] = child
print(a, d['extra'] is child, a[1] is child)
a[1] = [7]
print(child, a[1], d['child'])
)", "[{'child': [2, 9], 'extra': [2, 9]}, [2, 9]] True True\n[2, 9] [7] [2, 9]\n");

    expect_output("assignment evaluates RHS before target once", R"(a = [0]
def rhs():
    print('rhs')
    return 7
def container():
    print('container')
    return a
def index():
    print('index')
    return 0
container()[index()] = rhs()
print(a)
)", "rhs\ncontainer\nindex\n[7]\n");

    expect_output("chained targets run left to right with shared RHS", R"(a = [None]
d = {}
def rhs():
    print('rhs')
    return [4]
def target(label, value):
    print(label)
    return value
target('list', a)[0] = target('dict', d)['x'] = rhs()
print(a[0] is d['x'])
a[0][0] = 8
print(a, d)
)", "rhs\nlist\ndict\nTrue\n[[8]] {'x': [8]}\n");

    expect_output("nested unpacking and starred index targets", R"(a = [0, 0]
d = {}
a[0], (d['x'], a[1]) = [1, (2, 3)]
print(a, d)
a[0], *d['rest'], a[1] = range(5)
print(a, d)
whole = a[0], d['pair'] = [6, 7]
print(whole, a, d)
)", "[1, 3] {'x': 2}\n[0, 4] {'x': 2, 'rest': [1, 2, 3]}\n"
    "[6, 7] [6, 4] {'x': 2, 'rest': [1, 2, 3], 'pair': 7}\n");

    expect_output("unpacking targets observe earlier writes", R"(i = 0
a = [0, 0]
i, a[i] = 1, 9
print(i, a)
a[0], a[a[0]] = 1, 8
print(a)
a[0] = a[a[0]] = 0
print(a)
)", "1 [0, 9]\n[1, 8]\n[0, 8]\n");

    expect_output("augmented target evaluates container index RHS once in order", R"(a = [10]
def container():
    print('container')
    return a
def index():
    print('index')
    return 0
def rhs():
    print('rhs')
    a[0] = 100
    return 3
container()[index()] += rhs()
print(a)
)", "container\nindex\nrhs\n[13]\n");

    expect_output("negative index is resolved again after the RHS resizes the list", R"(a = [4]
def grow(items):
    items += [10]
    return 3
a[-1] += grow(a)
print(a)
)", "[4, 7]\n");
    expect_output("loop target can index a call result", R"(a = [0]
def container():
    return a
for container()[0] in range(3):
    print(a)
)", "[0]\n[1]\n[2]\n");
    expect_output("augmented target retains original container after rebind", R"(a = [4]
holder = [a]
def rhs():
    holder[0] = [100]
    return 3
holder[0][0] *= rhs()
print(a, holder[0])
)", "[12] [100]\n");

    expect_output("augmented list items mutate aliases in place", R"(child = [1]
a = [child]
d = {'x': child}
a[0] += [2]
d['x'] *= 2
print(child, a, d, a[0] is child, d['x'] is child)
d['n'] = 20
d['n'] -= 2
d['n'] //= 3
d['n'] %= 4
d['n'] **= 3
print(d['n'])
a[0] = [9]
print(child, a)
)", "[1, 2, 1, 2] [[1, 2, 1, 2]] {'x': [1, 2, 1, 2]} True True\n"
    "8\n[1, 2, 1, 2] [[9]]\n");

    expect_output("index mutation is not a local binding", R"(a = [1]
d = {'n': 2}
def update():
    a[0] += 3
    d['n'] = a[0]
update()
print(a, d)
def outer():
    items = [10]
    mapping = {'n': 1}
    def mutate():
        items[-1] += mapping['n']
        mapping['n'] += 1
        return items[0]
    return mutate
f = outer()
print(f(), f())
print(a, d)
)", "[4] {'n': 4}\n11 13\n[4] {'n': 4}\n");

    expect_output("outer container replacement followed by indexed mutation", R"(a = [[1]]
def update():
    a[0] = [5]
    a[0][0] += 2
update()
print(a[0])
)", "[7]\n");

    expect_output("dictionary value replacement during iteration is allowed", R"(d = {'a': 1, 'b': 2}
for key in d:
    d[key] += 10
print(d)
def replace(key):
    d[key] += 1
    return d[key]
print([replace(key) for key in d])
print({key: replace(key) for key in d})
print(d)
)", "{'a': 11, 'b': 12}\n[12, 13]\n{'a': 13, 'b': 14}\n{'a': 13, 'b': 14}\n");

    expect_error("positive index bounds", "a = [0]\na[1] = 2\n", "out of range");
    expect_error("negative index bounds", "a = [0]\na[-2] = 2\n", "out of range");
    expect_error("empty list bounds", "a = []\na[0] = 2\n", "out of range");
    expect_error("augmented index bounds", "a = [0]\na[1] += 2\n", "out of range");
    expect_error("tuple assignment", "a = (1,)\na[0] = 2\n", "item assignment");
    expect_error("string assignment", "a = 'a'\na[0] = 'b'\n", "item assignment");
    expect_error("range assignment", "a = range(2)\na[0] = 2\n", "item assignment");
    expect_error("integer assignment", "a = 1\na[0] = 2\n", "item assignment");
    expect_error("augmented tuple assignment", "a = (1,)\na[0] += 2\n", "item assignment");
    expect_error("list key assignment", "d = {}\nd[[]] = 1\n", "unhashable");
    expect_error("dict key assignment", "d = {}\nd[{}] = 1\n", "unhashable");
    expect_error("nested unhashable assignment", "d = {}\nd[(1, ([],))] = 1\n", "unhashable");
    expect_error("unhashable augmented key", "d = {}\nd[[]] += 1\n", "unhashable");
    expect_error("missing augmented key", "d = {}\nd['missing'] += 1\n", "key not found");

    expect_error("failed augmented lookup skips RHS", R"(a = []
def rhs():
    print('unexpected')
    return 1
a[0] += rhs()
)", "out of range");
    expect_error("failed dict augmented lookup skips RHS", R"(d = {}
def rhs():
    print('unexpected')
    return 1
d['missing'] += rhs()
)", "key not found");
    expect_error("ordinary assignment evaluates RHS even for invalid target", R"(a = []
def rhs():
    print('rhs')
    return 1
a[0] = rhs()
)", "out of range", "rhs\n");

    expect_error("cycle through dictionary key defaults",
                 "d = {}\ndef f(x=d): pass\nd[f] = 1\n", "cyclic");
    expect_error("direct list cycle", "a = [None]\na[0] = a\n", "cyclic");
    expect_error("direct dictionary cycle", "d = {}\nd['self'] = d\n", "cyclic");
    expect_error("indirect list dictionary cycle",
                 "a = [None]\nd = {'a': a}\na[0] = d\n", "cyclic");
    expect_error("cycle through tuple",
                 "a = [None]\na[0] = (a,)\n", "cyclic");
    expect_error("augmented item cycle",
                 "child = []\na = [child]\na[0] += [a]\n", "cyclic");

    expect_error("dict grows during for", R"(d = {'a': 1, 'b': 2}
for key in d:
    d['new'] = 3
)", "dictionary changed size");
    expect_error("dict grows on last for iteration", R"(d = {'a': 1}
for key in d:
    d['new'] = 2
)", "dictionary changed size");
    expect_error("alias grows during for", R"(d = {'a': 1}
alias = d
for key in d:
    alias['new'] = 2
)", "dictionary changed size");
    expect_error("dict grows during list comprehension", R"(d = {'a': 1}
def grow(key):
    d['new'] = 2
    return key
print([grow(key) for key in d])
)", "dictionary changed size");
    expect_error("dict grows during comprehension filter", R"(d = {'a': 1}
def grow(key):
    d['new'] = 2
    return False
print([key for key in d if grow(key)])
)", "dictionary changed size");
    expect_error("dict grows during dict comprehension", R"(d = {'a': 1}
def grow(key):
    d['new'] = 2
    return key
print({key: grow(key) for key in d})
)", "dictionary changed size");
    expect_error("dict grows during mapping comprehension", R"(d = {'a': 1}
def grow(key):
    d['new'] = 2
    return {key: 0}
print({**grow(key) for key in d})
)", "dictionary changed size");

    if (failures != 0)
        std::cerr << failures << " index assignment check(s) failed\n";
    return failures ? 1 : 0;
}
