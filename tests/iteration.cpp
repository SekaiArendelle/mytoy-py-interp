#if __has_include("mytoy/runtime.hpp")
#include "mytoy/runtime.hpp"
#else
#include "runtime.hpp"
#endif

#include <iostream>
#include <sstream>
#include <string_view>

int main() {
    std::ostringstream output;
    mytoy::run(R"(print([*"a\u03bbz"])
for x in "a\u03bbz":
    print(x)
print([*[1, 2], *range(2)])
)", output);
    constexpr std::string_view expected = "['a', '\xce\xbb', 'z']\na\n\xce\xbb\nz\n[1, 2, 0, 1]\n";
    if (output.str() != expected) {
        std::cerr << "iteration output mismatch\n" << output.str();
        return 1;
    }
    std::cout << "Iteration tests passed\n";
}
