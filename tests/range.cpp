#include "mytoy/range.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

namespace {
using mytoy::runtime_detail::Range;
constexpr auto lo = std::numeric_limits<std::int64_t>::min();
constexpr auto hi = std::numeric_limits<std::int64_t>::max();
constexpr auto umax = std::numeric_limits<std::uint64_t>::max();

static_assert(std::is_aggregate_v<Range> && std::is_standard_layout_v<Range>);
static_assert(sizeof(Range) == 3 * sizeof(std::int64_t));
static_assert(Range{lo, hi, 1}.size() == umax);
static_assert(Range{hi, lo, -1}.size() == umax);
static_assert(Range{lo, hi, hi}.size() == 3);
static_assert(Range{hi, lo, lo}.size() == 2);
static_assert(Range{lo, hi, 2}.size() == (std::uint64_t{1} << 63));
static_assert(Range{lo, hi, 1}.at(hi) == -1);
static_assert(Range{lo, hi, 1}.at(lo) == -1);
static_assert(Range{lo, hi, 1}.at(-1) == hi - 1);
static_assert(Range{hi, lo, -1}.at(lo) == 0);
static_assert(Range{hi, lo, -1}.at(-1) == lo + 1);
static_assert(Range{lo, hi, hi}.at(2) == hi - 1);
static_assert(Range{hi, lo, lo}.at(1) == -1);
static_assert(Range{hi, lo, lo}.at(-2) == hi);
static_assert(!Range{hi, lo, lo}.at(2));
static_assert(!Range{hi, lo, lo}.at(-3));
static_assert(!Range{0, hi, 1}.at(lo));
static_assert(Range{lo, hi, 2}.at(lo) == lo);
static_assert(Range{lo, hi, 2}.at(hi) == hi - 1);
static_assert(Range{hi, lo, -2}.at(lo) == hi);
static_assert(Range{hi, lo, -2}.at(hi) == lo + 1);
static_assert(Range{lo, hi, hi}.contains(hi - 1));
static_assert(!Range{lo, hi, hi}.contains(hi));
static_assert(Range{hi, lo, lo}.contains(-1));
static_assert(!Range{hi, lo, lo}.contains(lo));
static_assert(Range{lo, hi, 1}.contains(lo));
static_assert(!Range{lo, hi, 1}.contains(hi));
static_assert(Range{hi, lo, -1}.contains(hi));
static_assert(!Range{hi, lo, -1}.contains(lo));
static_assert(Range{lo, lo, lo} == Range{hi, hi, hi});
static_assert(Range{lo, lo + 1, hi} == Range{lo, -1, hi});
static_assert(Range{hi, hi - 1, lo} == Range{hi, 0, lo});
static_assert(Range{0, 3, 2} == Range{0, 4, 2});
static_assert(Range{3, 0, -2} == Range{3, -1, -2});
static_assert(Range{0, 3, 1} != Range{0, 6, 2});
static_assert(Range{lo, hi, 1} != Range{hi, lo, -1});
static_assert(!Range{0, 0, 1}.at(0));
static_assert(!Range{0, 0, -1}.at(-1));
static_assert(!Range{lo, hi, -1}.contains(0));
static_assert(!Range{hi, lo, 1}.contains(0));

void check(bool condition) {
    if (!condition) {
        std::cerr << "Range test failed\n";
        std::abort();
    }
}

std::vector<std::int64_t> sequence(Range range) {
    std::vector<std::int64_t> values;
    for (auto value = range.start; range.step > 0 ? value < range.stop : value > range.stop;
         value += range.step)
        values.push_back(value);
    return values;
}
} // namespace

int main() {
    // Independently enumerate small ranges; no range helpers build the oracle.
    std::vector<Range> ranges;
    std::vector<std::vector<std::int64_t>> sequences;
    for (std::int64_t start = -5; start <= 5; ++start) {
        for (std::int64_t stop = -5; stop <= 5; ++stop) {
            for (std::int64_t step = -5; step <= 5; ++step) {
                if (step == 0)
                    continue;
                Range range{start, stop, step};
                auto expected = sequence(range);
                check(range.size() == expected.size());
                for (std::int64_t value = -8; value <= 8; ++value) {
                    auto found = std::find(expected.begin(), expected.end(), value);
                    check(range.contains(value) == (found != expected.end()));
                }
                auto length = static_cast<std::int64_t>(expected.size());
                for (std::int64_t index = -length - 2; index <= length + 2; ++index) {
                    auto normalized = index < 0 ? length + index : index;
                    std::optional<std::int64_t> element;
                    if (normalized >= 0 && normalized < length)
                        element = expected[static_cast<std::size_t>(normalized)];
                    check(range.at(index) == element);
                }
                ranges.push_back(range);
                sequences.push_back(expected);
            }
        }
    }
    for (std::size_t i = 0; i < ranges.size(); ++i) {
        for (std::size_t j = 0; j < ranges.size(); ++j)
            check((ranges[i] == ranges[j]) == (sequences[i] == sequences[j]));
    }
    std::cout << "Range tests passed\n";
}
