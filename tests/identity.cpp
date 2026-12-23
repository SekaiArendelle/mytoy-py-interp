#include "mytoy/runtime.hpp"

#include <exception>
#include <iostream>
#include <sstream>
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
} // namespace

int main() {
    expect_output("aliases survive assignments calls and containers", R"(def echo(value):
    return value
item = [1]
alias = item
items = [item]
pair = (item, items)
print(item is alias, item is not alias, echo(item) is item)
print(items[0] is item, pair[0] is item, pair[1] is items)
print(item == [1], item is not [1], items is not [item])
alias = [1]
print(alias == item, alias is item, alias is not item)
)", "True False True\nTrue True True\nTrue True True\nTrue False True\n");

    expect_output("tuple aliases survive calls and indexing", R"(def echo(value):
    return value
item = []
pair = (item, 1)
alias = pair
print(alias is pair, echo(pair) is pair, [pair][0] is pair)
print(pair[0] is item, pair == (item, 1), pair is not (item, 1))
)", "True True True\nTrue True True\n");

    expect_output("defaults retain definition time identity", R"(seed = []
def capture(value=seed):
    return value
first = capture()
print(first is seed, capture() is first, capture(value=first) is first)
seed = []
print(capture() is first, capture() is not seed, capture(seed) is seed)
def factory():
    def capture(value=[]):
        return value
    return capture
left = factory()
right = factory()
print(left() is left(), left() == right(), left() is not right())
)", "True True True\nTrue True True\nTrue True True\n");

    expect_output("float arithmetic creates a distinct equal object", R"(def echo(value):
    return value
value = 1.25
alias = value
fresh = value + 0.0
print(alias is value, echo(value) is value, [value][0] is value)
print(fresh == value, fresh is value, fresh is not value)
zero = -0.0
fresh_zero = zero + 0.0
print(fresh_zero == zero, fresh_zero is zero, fresh_zero is not zero)
)", "True True True\nTrue False True\nTrue False True\n");

    expect_output("equal range objects have separate identities", R"(def echo(value):
    return value
left = range(0, 4, 2)
alias = left
right = range(0, 3, 2)
print(left == right, left is right, left is not right)
print(alias is left, echo(left) is left, (left,)[0] is left)
empty = range(0)
other = range(2, 1)
print(empty == other, empty is not other)
)", "True False True\nTrue True True\nTrue True\n");

    expect_output("large integer arithmetic does not reuse operand identity", R"(def echo(value):
    return value
seed = 1000000
value = seed * seed
alias = value
fresh = value + 0
second = seed * seed
print(alias is value, echo(value) is value, (value,)[0] is value)
print(fresh == value, fresh is value, fresh is not value)
print(second == value, second is not value)
)", "True True True\nTrue False True\nTrue True\n");

    expect_output("runtime string concatenation and aliases", R"(def echo(value):
    return value
prefix = 'identity-'
suffix = 'test'
value = prefix + suffix
alias = value
fresh = prefix + suffix
print(alias is value, echo(value) is value, [value][0] is value)
print(fresh == value, fresh is value, fresh is not value)
)", "True True True\nTrue False True\n");

    expect_output("boolean and None singletons", R"(def nothing():
    pass
def echo(value):
    return value
yes = True
no = False
missing = None
print(yes is True, no is False, yes is not no)
print((1 == 1) is yes, (1 == 2) is no, (not no) is yes)
print(yes == 1, yes is not 1, no == 0, no is not 0)
print(missing is None, nothing() is missing, echo(None) is missing)
print([yes, no, missing][0] is yes, (missing,)[0] is None)
)", "True True True\nTrue True True\nTrue True True True\nTrue True True\nTrue True\n");

    expect_output("function and builtin identities", R"(def echo(value):
    return value
def factory():
    def function():
        pass
    return function
function = factory()
alias = function
other = factory()
print(alias is function, echo(function) is function, [function][0] is function)
print(function is not other, function is not echo)
builtin = len
print(builtin is len, echo(len) is len, (len,)[0] is len)
print(len is not print, len is not function)
)", "True True True\nTrue True\nTrue True True\nTrue True\n");

    return failures == 0 ? 0 : 1;
}
