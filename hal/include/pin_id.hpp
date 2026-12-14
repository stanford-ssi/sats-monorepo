#pragma once
/**
 * Picks the pin identifiers for the chip this image is built for.
 * hal/BUILD.bazel defines SATS_CHIP_* from the chip platform; host builds
 * (tests, simulation) define none and get the fake chip.
 *
 * Every chip provides hal/<chip>/<chip>_pin.hpp with, in namespace <chip>:
 *   struct PinId                       the chip's native pin type
 *   constexpr std::size_t kPinCount    pin registry size
 *   constexpr uint16_t pin_index(PinId)  dense index, below kPinCount
 *   std::array<char, 8> pin_name(uint16_t index)  NUL-terminated name for logs
 *
 * This header brings the selected chip's names into the global namespace,
 * so chip-agnostic code (UniquePin, DigitalOut, DigitalIn) can use them.
 * Author: Ayush Garg
 * Date: 11 December 2026
 */

#include <cstddef>

#if defined(SATS_CHIP_RP2350)
#include "hal/raspi/raspi_pin.hpp"
using PinId = raspi::PinId;
using raspi::kPinCount;
using raspi::pin_index;
using raspi::pin_name;
#else
#include "hal/fake/fake_pin.hpp"
using PinId = fake::PinId;
using fake::kPinCount;
using fake::pin_index;
using fake::pin_name;
#endif

static_assert(kPinCount <= 65536, "pin indices must fit in uint16_t");
