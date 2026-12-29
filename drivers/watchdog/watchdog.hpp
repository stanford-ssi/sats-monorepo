#pragma once

#include <cstdint>
#include <expected>
#include <string_view>

#include "hal/clock.hpp"
#include "hal/gpio.hpp"

#include "drivers/driver/driver.hpp"
#include "drivers/driver/driver_error.hpp"

class Watchdog final : public Driver
{
public:
    Watchdog(DigitalOut &feed, Clock &clock) : feed_(feed), clock_(clock) {}

    std::string_view name() const override
    {
        return "watchdog";
    }

    void update()
    {
        // Leave if not set up yet
        if (!ready()) {
            return;
        }

        // How long since the last flip?
        const uint64_t now = clock_.now_us();
        const uint64_t elapsed = now - last_change_us_;

        // See which limit applies
        uint64_t limit;
        if (is_high_)
            limit = kHighUs;
        else
            limit = kLowUs;

        // Leave if elapsed time hasn't reached the limit yet
        if (elapsed < limit) {
            return;
        }

        // Toggle the pin
        is_high_ = !is_high_;
        feed_.set(is_high_);
        last_change_us_ = now;
    }

private:
    static constexpr uint64_t kLowUs = 5'000'000;
    static constexpr uint64_t kHighUs = 200'000;

    std::expected<void, DriverError> do_init() override
    {
        // Check if the pin is already taken
        if (!feed_.claimed()) {
            return std::unexpected(DriverError::PinConflict);
        }

        // Starting state
        feed_.set(false);
        is_high_ = false;
        last_change_us_ = clock_.now_us();
        return {};
    }

    DigitalOut &feed_;
    Clock &clock_;
    bool is_high_{};
    uint64_t last_change_us_{};
};
