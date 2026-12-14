#pragma once
/**
 * RP2350 pin identifiers. Implements the chip pin contract in
 * hal/include/pin_id.hpp.
 * Author: Ayush Garg
 * Date: 11 December 2026
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace raspi
{

/** An RP2350 GPIO, by its SDK number (GP0, GP1, ...). */
struct PinId
{
    uint8_t gpio;
};

/** RP2350B has 48 GPIOs. */
inline constexpr std::size_t kPinCount = 48;

constexpr uint16_t pin_index(PinId pin)
{
    return pin.gpio;
}

/** NUL-terminated name for logs. */
inline std::array<char, 8> pin_name(uint16_t index)
{
    std::array<char, 8> name{};
    snprintf(name.data(), name.size(), "GP%u", static_cast<unsigned>(index));
    return name;
}

} // namespace raspi
