#pragma once
/**
 * Hal abstraction over GPIO
 * Author: Carson Lauer, Ayush Garg
 * Date: 31 October 2026
 */

#include "hal/pin_id.hpp"
#include "hal/unique_pin.hpp"

/*
 * To enforce pins being in/out at compile time, we have two classes.
 * If we have the usecase of switching later, we can modify this architecture
 * to include a switchable pin.
 */

/**
 * A writable pin that can be set HIGH or LOW.
 */
class DigitalOut
{
public:
    DigitalOut(const DigitalOut &) = delete;
    DigitalOut &operator=(const DigitalOut &) = delete;

    /** Drives the pin; does nothing if the pin was not claimed. */
    void set(bool value)
    {
        if (claimed()) {
            do_set(value);
        }
    }

    /** Whether this pin was successfully claimed or not. */
    bool claimed() const
    {
        return pin_.claimed();
    }

protected:
    explicit DigitalOut(PinId pin) : pin_(pin) {}
    ~DigitalOut() = default;

private:
    virtual void do_set(bool value) = 0;

    UniquePin pin_;
};

/**
 * A readable pin that can be read HIGH or LOW.
 */
class DigitalIn
{
public:
    DigitalIn(const DigitalIn &) = delete;
    DigitalIn &operator=(const DigitalIn &) = delete;

    /** Reads the pin; returns false if the pin was not claimed. */
    bool read() const
    {
        return claimed() && do_read();
    }

    /** False only if this object's pin was taken by another object. */
    bool claimed() const
    {
        return pin_.claimed();
    }

protected:
    explicit DigitalIn(PinId pin) : pin_(pin) {}
    ~DigitalIn() = default;

private:
    virtual bool do_read() const = 0;

    UniquePin pin_;
};
