#include "mytoy/parser.hpp"
#include "mytoy/runtime.hpp"

#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

void print_usage(std::ostream& out) {
    out << "Usage: mytoy-py [--check] [-c code | file | -]\n"
           "Run Python source from a file or standard input (the default).\n"
           "  --check  Validate syntax without executing source\n"
           "  -c code  Run the supplied source string\n"
           "  -        Read source from standard input\n"
           "  --help   Show this help\n";
}

std::string read_source(std::istream& in) {
    std::string source{std::istreambuf_iterator<char>{in},
                       std::istreambuf_iterator<char>{}};
    if (in.bad()) {
        throw std::runtime_error{"failed to read source"};
    }
    return source;
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        std::string source;
        int selector = 1;
        bool const check_only = argc > 1 && std::string_view{argv[1]} == "--check";
        if (check_only) {
            ++selector;
        }
        if (argc == selector) {
            source = read_source(std::cin);
        } else {
            std::string_view const option{argv[selector]};
            if (option == "--help" && argc == selector + 1) {
                print_usage(std::cout);
                return 0;
            }
            if (option == "-c") {
                if (argc != selector + 2) {
                    throw std::runtime_error{"-c requires exactly one source argument"};
                }
                source = argv[selector + 1];
            } else {
                if (argc != selector + 1) {
                    throw std::runtime_error{"expected a single source file or -c code"};
                }
                if (option == "-") {
                    source = read_source(std::cin);
                } else {
                    if (option.starts_with('-')) {
                        throw std::runtime_error{"unknown option: " + std::string{option}};
                    }
                    std::ifstream file{argv[selector], std::ios::binary};
                    if (!file.is_open() || file.fail()) {
                        throw std::runtime_error{"cannot open source file: " + std::string{option}};
                    }
                    source = read_source(file);
                }
            }
        }
        if (check_only) {
            [[maybe_unused]] auto const syntax = mytoy::parse(source);
            return 0;
        }
        mytoy::run(source, std::cout);
        std::cout.flush();
        if (!std::cout) {
            throw std::runtime_error{"failed to write output"};
        }
        return 0;
    } catch (std::exception const& error) {
        std::cerr << "mytoy-py: " << error.what() << '\n';
        return 1;
    }
}
