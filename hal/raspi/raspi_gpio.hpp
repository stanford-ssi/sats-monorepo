#pragma once
/**
 * RP2350 gpio
 * Author: Carson Lauer, Ayush Garg
 * Date: 31 October 2026
 */

#include "hal/gpio.hpp"
#include "hal/raspi/raspi_pin.hpp"

class RaspiDigitalOut final : public DigitalOut
{
public:
    RaspiDigitalOut(raspi::PinId pin, bool initial);

private:
    void do_set(bool value) override;

    raspi::PinId pin_;
};

/** Raspi-specific pull-up/pull-down settings for internal resistors. */
enum class Pull
{
    None,
    Up,
    Down,
};

class RaspiDigitalIn final : public DigitalIn
{
public:
    RaspiDigitalIn(raspi::PinId pin, Pull pull);

private:
    bool do_read() const override;

    raspi::PinId pin_;
};
