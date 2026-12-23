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
                  std::string_view diagnostic = {}) {
    std::ostringstream output;
    try {
        mytoy::run(source, output);
    } catch (std::runtime_error const& error) {
        auto const message = std::string_view{error.what()};
        if (!message.empty() && message.find(diagnostic) != std::string_view::npos)
            return;
        std::cerr << label << ": unexpected diagnostic: " << message << '\n';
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
    expect_output("append returns None and preserves aliases", R"(a = []
alias = a
print(a.append(1) is None, a.append(None) is None)
child = [2]
a.append(child)
child.append(3)
print(a, alias, a is alias, a[2] is child)
)", "True True\n[1, None, [2, 3]] [1, None, [2, 3]] True True\n");

    expect_output("get missing present and explicit defaults", R"(d = {'x': 7, 'none': None, True: 'bool'}
print(d.get('x'), d.get('missing'), d.get('missing', 9))
print(d.get('none', 9), d.get(1), d.get(1.0))
default = []
print(d.get('missing', default) is default)
print(d.get('missing', None) is None, len(d), 'missing' in d)
value = [1]
d['child'] = value
d.get('child').append(2)
print(value, d['child'] is value)
)", "7 None 9\nNone bool bool\nTrue\nTrue 3 False\n[1, 2] True\n");

    expect_output("set add returns None and deduplicates equal values", R"(s = set()
alias = s
print(s.add(1) is None, s.add(True) is None, s.add(1.0) is None)
print(len(s), alias is s, s == {1})
print(s.add(None) is None, s.add(None) is None)
s.add((2, 3))
print(len(alias), None in alias, (2, 3) in alias)
)", "True True True\n1 True True\nTrue True\n3 True True\n");

    expect_output("escaped bound methods retain original receivers", R"(a = []
d = {'x': 1}
s = set()
methods = [a.append, d.get, s.add]
old_a = a
old_d = d
old_s = s
a = []
d = {}
s = set()
print(methods[0](4), methods[1]('x'), methods[2](5))
old_d['x'] = 8
print(methods[1]('x'), methods[1]('absent', 6))
print(old_a, old_s == {5}, a, d, s)
def escape():
    return [].append
append = escape()
print(append(1), append(2))
)", "None 1 None\n8 6\n[4] True [] {} set()\nNone None\n");

    expect_output("receivers evaluated once before arguments", R"(a = []
d = {'key': 3}
s = set()
def receiver(label, value):
    print(label)
    return value
def argument(label, value):
    print(label)
    return value
print(receiver('list', a).append(argument('value', 1)))
print(receiver('dict', d).get(argument('key', 'key'), argument('default', 9)))
print(receiver('set', s).add(argument('item', 2)))
method = receiver('escape', a).append
method(4)
method(5)
print(a, s == {2})
)", "list\nvalue\nNone\ndict\nkey\ndefault\n3\nset\nitem\nNone\nescape\n[1, 4, 5] True\n");

    expect_output("method argument unpacking", R"(a = []
s = set()
d = {'x': 2}
print(a.append(*[1]), s.add(*(3,)), d.get(*['x']))
print(d.get(*['missing', 4]), d.get('x', **{}))
print(a, s == {3})
)", "None None 2\n4 2\n[1] True\n");

    expect_output("adding existing set element during iteration is allowed", R"(s = {1, 2, 3}
count = 0
for item in s:
    print(s.add(item) is None)
    count += 1
print(count, s == {1, 2, 3})
)", "True\nTrue\nTrue\n3 True\n");
    expect_error("set growth invalidates active iteration", R"(s = {1, 2}
for item in s:
    s.add(3)
)", "changed size");
    expect_error("escaped set mutator invalidates iteration", R"(s = {1}
add = s.add
for item in s:
    add(2)
)", "changed size");

    expect_error("append no arguments", "[].append()\n");
    expect_error("append too many arguments", "[].append(1, 2)\n");
    expect_error("append keyword argument", "[].append(value=1)\n");
    expect_error("get no arguments", "{}.get()\n");
    expect_error("get too many arguments", "{}.get(1, 2, 3)\n");
    expect_error("get key keyword", "{}.get(key=1)\n");
    expect_error("get default keyword", "{}.get(1, default=2)\n");
    expect_error("add no arguments", "set().add()\n");
    expect_error("add too many arguments", "set().add(1, 2)\n");
    expect_error("add keyword argument", "set().add(value=1)\n");
    expect_error("escaped append validates arguments", "f = [].append\nf()\n");
    expect_error("escaped get validates arguments", "f = {}.get\nf(1, 2, 3)\n");
    expect_error("escaped add validates arguments", "f = set().add\nf()\n");
    expect_error("get unhashable key", "{}.get([])\n", "unhashable");
    expect_error("get unhashable key with default", "{}.get({}, 1)\n", "unhashable");
    expect_error("add unhashable list", "set().add([])\n", "unhashable");
    expect_error("add unhashable dict", "set().add({})\n", "unhashable");
    expect_error("add unhashable set", "set().add(set())\n", "unhashable");
    expect_error("unsupported list attribute", "[].missing\n");
    expect_error("unsupported dictionary attribute", "{}.append\n");
    expect_error("unsupported set attribute", "set().get\n");
    expect_error("unsupported scalar attribute", "None.append\n");
    expect_error("unsupported string attribute", "'x'.get\n");

    expect_error("append rejects direct cycle", "a = []\na.append(a)\n", "cyclic");
    expect_error("append rejects cycle through bound receiver",
                 "a = []\na.append(a.append)\n", "cyclic");
    expect_error("append rejects nested bound receiver cycle",
                 "a = []\nf = a.append\na.append({'method': f})\n", "cyclic");
    expect_error("dictionary rejects cycle through bound get receiver",
                 "d = {}\nd['method'] = d.get\n", "cyclic");
    expect_error("append rejects cross-container bound receiver cycle",
                 "a = []\nd = {'items': a}\na.append(d.get)\n", "cyclic");

    expect_error("set rejects bound add receiver cycle", "s = set()\ns.add(s.add)\n", "cyclic");
    expect_output("method equality, identity and stable hash", R"(a = []
b = a.append
s = {b, a.append}
d = {b: a}
d.get(a.append).append(12)
print(a, b is b, b is a.append, b == a.append, b == [].append)
print(len(s), a.append in s)
)", "[12] True False True False\n1 True\n");

    if (failures != 0)
        std::cerr << failures << " container method check(s) failed\n";
    return failures ? 1 : 0;
}
