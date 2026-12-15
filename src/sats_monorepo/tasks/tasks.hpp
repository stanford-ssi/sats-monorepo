/**
 * @author Ethan Glenn
 * @date 2026-11-20
 *
 * Base class for all tasks in the system (e.g. ADCS, beacon). This abstract
 * class defines the interface for all tasks.
 *
 * init() is called once at the start of the task's lifetime.
 *
 * dispatch() is called periodically by the scheduler. It sets the task's LED
 * color, then calls do_dispatch() to do the task's main work.
 *
 * do_dispatch() must be implemented by derived classes.
 * 
 * Each task tracks its name, dispatch period, and next dispatch time.
 */
#pragma once

#include "slate.h"
#include <expected>
#include "neopixel.h"

class Task
{
public:
    virtual ~Task() =
        default; // Prevents undefined behavior if we ever decide to delete a
                 // task through a pointer to the base class
    Task(const char *name, uint32_t dispatch_period_ms, TaskColor color)
        : name(name), dispatch_period_ms(dispatch_period_ms), _color(color)
    {}

    [[nodiscard]] virtual std::expected<void, DriverError> init(Slate &slate)
    {
        return {};
    }
    [[nodiscard]] std::expected<void, DriverError> dispatch(Slate &slate)
    {
        neopixel_set_color_rgb(_color._r, _color._g, _color._b);
        return do_dispatch(slate);
    }

    const char *name;
    const uint32_t dispatch_period_ms;
    absolute_time_t next_dispatch = 0;

private:
    TaskColor _color;
    virtual std::expected<void, DriverError> do_dispatch(Slate &slate) = 0;
};