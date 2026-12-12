#pragma once
/**
 * Burn wire implementation.
 * Author: Ayush Garg
 * Date: 31 October 2026
 */

#include <expected>
#include <string_view>

#include "hal/clock.hpp"
#include "hal/gpio.hpp"

#include "drivers/driver/driver.hpp"
#include "drivers/driver/driver_error.hpp"

/**
 * STUB: not implemented yet. init() fails with PinConflict if any of its
 * pins was not claimed, and otherwise always fails, so the driver never
 * becomes ready and the board's init() counts it as a failure.
 */
class BurnWire final : public Driver
{
public:
    BurnWire(DigitalOut &a, DigitalOut &b, DigitalOut &relay, Clock &clock)
        : a_(a), b_(b), relay_(relay), clock_(clock)
    {}

    std::string_view name() const override
    {
        return "burn_wire";
    }

private:
    std::expected<void, DriverError> do_init() override
    {
        if (!a_.claimed() || !b_.claimed() || !relay_.claimed()) {
            return std::unexpected(DriverError::PinConflict);
        }
        return std::unexpected(DriverError::NotReady);
    }

    /* Unused until the driver is implemented. */
    [[maybe_unused]] DigitalOut &a_;
    [[maybe_unused]] DigitalOut &b_;
    [[maybe_unused]] DigitalOut &relay_;
    [[maybe_unused]] Clock &clock_;
};
