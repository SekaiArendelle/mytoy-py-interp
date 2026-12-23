#pragma once

#include <bit>
#include <cstdint>
#include <optional>

namespace mytoy::runtime_detail {

// Valid ranges have a nonzero step. Keep this aggregate's three-field layout.
struct Range {
    std::int64_t start, stop, step;

    [[nodiscard]] constexpr std::uint64_t size() const noexcept {
        if (step > 0 ? start >= stop : start <= stop)
            return 0;
        // Unsigned subtraction also represents distances across the signed boundary.
        auto distance = step > 0 ? static_cast<std::uint64_t>(stop) -
                                       static_cast<std::uint64_t>(start)
                                 : static_cast<std::uint64_t>(start) -
                                       static_cast<std::uint64_t>(stop);
        auto stride = step > 0 ? static_cast<std::uint64_t>(step)
                               : std::uint64_t{0} - static_cast<std::uint64_t>(step);
        return 1 + (distance - 1) / stride;
    }

    [[nodiscard]] constexpr bool contains(std::int64_t value) const noexcept {
        if (step > 0 ? value < start || value >= stop : value > start || value <= stop)
            return false;
        auto distance = step > 0 ? static_cast<std::uint64_t>(value) -
                                       static_cast<std::uint64_t>(start)
                                 : static_cast<std::uint64_t>(start) -
                                       static_cast<std::uint64_t>(value);
        auto stride = step > 0 ? static_cast<std::uint64_t>(step)
                               : std::uint64_t{0} - static_cast<std::uint64_t>(step);
        return distance % stride == 0;
    }

    [[nodiscard]] constexpr std::optional<std::int64_t> at(std::int64_t index) const noexcept {
        auto length = size();
        std::uint64_t position;
        if (index < 0) {
            auto magnitude = std::uint64_t{0} - static_cast<std::uint64_t>(index);
            if (magnitude > length)
                return std::nullopt;
            position = length - magnitude;
        } else {
            position = static_cast<std::uint64_t>(index);
            if (position >= length)
                return std::nullopt;
        }
        // The selected element is representable; modular arithmetic avoids signed
        // overflow even when its distance from start exceeds INT64_MAX.
        auto bits = static_cast<std::uint64_t>(start) +
                    position * static_cast<std::uint64_t>(step);
        return std::bit_cast<std::int64_t>(bits);
    }

    [[nodiscard]] constexpr bool operator==(Range const &other) const noexcept {
        auto length = size();
        if (length != other.size())
            return false;
        return length == 0 || (start == other.start && (length == 1 || step == other.step));
    }
};

} // namespace mytoy::runtime_detail
