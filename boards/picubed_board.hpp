#pragma once
/**
 * PiCubed flight board. Temporary pin map from SAMWISE.
 * Author: Ayush Garg
 * Date: 31 October 2026
 */

#include <array>
#include "hal/raspi/raspi_clock.hpp"
#include "hal/raspi/raspi_gpio.hpp"
#include "hal/raspi/raspi_pin.hpp"

#include "boards/board.hpp"
#include "drivers/burn_wire/burn_wire.hpp"
#include "drivers/watchdog/watchdog.hpp"

struct PicubedPins
{
    static constexpr raspi::PinId kLed{25};
    static constexpr raspi::PinId kBurnA{36};
    static constexpr raspi::PinId kBurnB{35};
    static constexpr raspi::PinId kBurnRelay{44};

    /* Temporary, as the final pin isn't decided yet */
    static constexpr raspi::PinId kWatchdogFeed{6};
};

class PicubedBoard final : public Board
{
public:
    PicubedBoard()
        : burn_a_(PicubedPins::kBurnA, false),
          burn_b_(PicubedPins::kBurnB, false),
          burn_relay_(PicubedPins::kBurnRelay, false),
          burn_wire_(burn_a_, burn_b_, burn_relay_, clock_),
          led_(PicubedPins::kLed, false),
          watchdog_feed_(PicubedPins::kWatchdogFeed, false),
          watchdog_(watchdog_feed_, clock_)
    {}

    std::span<Driver *const> drivers() override
    {
        return drivers_;
    }

    DigitalOut *led() override
    {
        /* The led has no driver to fail, so hide it if its pin is taken. */
        return led_.claimed() ? &led_ : nullptr;
    }

    BurnWire *burn_wire() override
    {
        return &burn_wire_;
    }

    Watchdog *watchdog() override
    {
        return &watchdog_;
    }

private:
    RaspiClock clock_;

    RaspiDigitalOut burn_a_;
    RaspiDigitalOut burn_b_;
    RaspiDigitalOut burn_relay_;

    BurnWire burn_wire_;
    RaspiDigitalOut led_;

    RaspiDigitalOut watchdog_feed_;
    Watchdog watchdog_;

    std::array<Driver *, 2> drivers_{&burn_wire_, &watchdog_};
};
