#pragma once
/**
 * Runtime ownership of a GPIO pin, so two objects never drive the same pin.
 * Author: Ayush Garg
 * Date: 11 December 2026
 */

#include <bitset>
#include <cstdint>
#include <cstdio>

#include "hal/pin_id.hpp"

/**
 * Owns the claim on one pin for its lifetime. Construction claims the pin
 * and destruction releases it. When a claim fails, it fails softly,
 * avoid a panic but keeping a flag (claimed()) to indicate the failure.
 */
class UniquePin
{
public:
    explicit UniquePin(PinId id) : index_(pin_index(id))
    {
        if (index_ >= kPinCount) {
            printf("GPIO: pin %s out of range\n", pin_name(index_).data());
            return;
        }
        /* operator[] rather than test()/set(), which throw. */
        if (registry_[index_]) {
            printf("GPIO: pin %s already claimed\n", pin_name(index_).data());
            return;
        }
        registry_[index_] = true;
        claimed_ = true;
    }

    ~UniquePin()
    {
        if (claimed_) {
            registry_[index_] = false;
        }
    }

    UniquePin(const UniquePin &) = delete;
    UniquePin &operator=(const UniquePin &) = delete;

    /** True if this object holds the pin; false if the claim failed. */
    bool claimed() const
    {
        return claimed_;
    }

    uint16_t index() const
    {
        return index_;
    }

private:
    inline static std::bitset<kPinCount> registry_{};

    uint16_t index_;
    bool claimed_ = false;
};
