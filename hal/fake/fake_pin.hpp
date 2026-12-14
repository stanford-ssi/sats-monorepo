#pragma once
/**
 * Host pin identifiers for tests and simulation. Implements the chip pin
 * contract in hal/include/pin_id.hpp.
 * Author: Ayush Garg
 * Date: 11 December 2026
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace fake
{

/** A host pin; just a registry index. */
struct PinId
{
    uint16_t index;
};

/** Larger than any real chip, so tests can claim high indices. */
inline constexpr std::size_t kPinCount = 256;

constexpr uint16_t pin_index(PinId pin)
{
    return pin.index;
}

/** NUL-terminated name for logs. */
inline std::array<char, 8> pin_name(uint16_t index)
{
    std::array<char, 8> name{};
    snprintf(name.data(), name.size(), "P%u", static_cast<unsigned>(index));
    return name;
}

} // namespace fake
