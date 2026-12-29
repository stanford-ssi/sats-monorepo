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

TEST(WatchdogTest, StartsLow)
{
    FakeDigitalOut feed{PinId{6}};
    FakeClock clock{};
    Watchdog watchdog{feed, clock};

    ASSERT_TRUE(watchdog.init().has_value());
    EXPECT_TRUE(watchdog.ready());
    EXPECT_FALSE(feed.get());
}

TEST(WatchdogTest, PulsesOnTime)
{
    FakeDigitalOut feed{PinId{6}};
    FakeClock clock{};
    Watchdog watchdog{feed, clock};
    ASSERT_TRUE(watchdog.init().has_value());

    // Should still be low at 4,999 ms
    clock.advance_ms(4999);
    watchdog.update();
    EXPECT_FALSE(feed.get());

    // Goes high after 5,000 ms
    clock.advance_ms(1);
    watchdog.update();
    EXPECT_TRUE(feed.get());

    // After another 199 ms, still high
    clock.advance_ms(199);
    watchdog.update();
    EXPECT_TRUE(feed.get());

    // Goes low after 200 ms
    clock.advance_ms(1);
    watchdog.update();
    EXPECT_FALSE(feed.get());
}

TEST(WatchdogTest, FailsWhenPinIsTaken)
{
    FakeDigitalOut other{PinId{6}};
    FakeDigitalOut feed{PinId{6}};
    FakeClock clock{};
    Watchdog watchdog{feed, clock};

    // Setup fails with the right error
    EXPECT_EQ(watchdog.init().error(), DriverError::PinConflict);

    // The driver is not ready
    EXPECT_FALSE(watchdog.ready());
}

TEST(WatchdogTest, DoesNothingBeforeInit)
{
    FakeDigitalOut feed{PinId{6}};
    FakeClock clock{};
    Watchdog watchdog{feed, clock};

    // No init() here

    // Wait longer than 5 seconds, then update
    clock.advance_ms(5001);
    watchdog.update();

    // The pin never changed
    EXPECT_EQ(feed.times_changed(), 0u);
}
