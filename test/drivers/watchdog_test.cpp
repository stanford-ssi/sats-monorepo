#include <gtest/gtest.h>

#include "drivers/watchdog/watchdog.hpp"
#include "hal/fake/fake_clock.hpp"
#include "hal/fake/fake_gpio.hpp"

TEST(WatchdogTest, HasAName)
{
    FakeDigitalOut feed{PinId{6}};
    FakeClock clock{};
    Watchdog watchdog{feed, clock};

    EXPECT_EQ(watchdog.name(), "watchdog");
}
