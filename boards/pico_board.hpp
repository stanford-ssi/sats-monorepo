#pragma once
/**
 * Raspberry Pi Pico 2 dev board.
 * Author: Ayush Garg
 * Date: 31 October 2026
 */

#include "hal/raspi/raspi_gpio.hpp"
#include "hal/raspi/raspi_pin.hpp"

#include "boards/board.hpp"

struct PicoPins
{
    static constexpr raspi::PinId kLed{25};
};

class PicoBoard final : public Board
{
public:
    PicoBoard() : led_(PicoPins::kLed, false) {}

    DigitalOut *led() override
    {
        /* The led has no driver to fail, so hide it if its pin is taken. */
        return led_.claimed() ? &led_ : nullptr;
    }

private:
    RaspiDigitalOut led_;
};
