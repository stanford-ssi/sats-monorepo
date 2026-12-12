/**
 * Author: Carson Lauer, Ayush Garg
 * Date: 31 October 2026
 */

#include "hal/raspi/raspi_gpio.hpp"

#include "hardware/gpio.h"

RaspiDigitalOut::RaspiDigitalOut(raspi::PinId pin, bool initial)
    : DigitalOut(pin), pin_(pin)
{
    /* Another object owns this pin; leave its configuration alone. */
    if (!claimed()) {
        return;
    }
    gpio_init(pin.gpio);
    /* Set the level before the direction so the pin doesn't grab a random
     * state. */
    gpio_put(pin.gpio, initial);
    gpio_set_dir(pin.gpio, GPIO_OUT);
}

void RaspiDigitalOut::do_set(bool value)
{
    gpio_put(pin_.gpio, value);
}

RaspiDigitalIn::RaspiDigitalIn(raspi::PinId pin, Pull pull)
    : DigitalIn(pin), pin_(pin)
{
    /* Another object owns this pin; leave its configuration alone. */
    if (!claimed()) {
        return;
    }
    /* gpio_init leaves the pin an input. */
    gpio_init(pin.gpio);
    gpio_set_pulls(pin.gpio, pull == Pull::Up, pull == Pull::Down);
}

bool RaspiDigitalIn::do_read() const
{
    return gpio_get(pin_.gpio);
}
