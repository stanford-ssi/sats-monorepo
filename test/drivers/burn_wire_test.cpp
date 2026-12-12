#include <gtest/gtest.h>

#include "drivers/burn_wire/burn_wire.hpp"
#include "hal/fake/fake_clock.hpp"
#include "hal/fake/fake_gpio.hpp"

namespace
{

/* TODO: Write real tests. */
TEST(BurnWireStubTest, InitFailsAndLeavesDriverNotReady)
{
    FakeDigitalOut a{PinId{36}};
    FakeDigitalOut b{PinId{35}};
    FakeDigitalOut relay{PinId{44}};
    FakeClock clock{};
    BurnWire burn{a, b, relay, clock};

    EXPECT_EQ(burn.init().error(), DriverError::NotReady);
    EXPECT_FALSE(burn.ready());
    /* The stub never switches anything on. */
    EXPECT_EQ(a.times_changed(), 0u);
    EXPECT_EQ(b.times_changed(), 0u);
    EXPECT_EQ(relay.times_changed(), 0u);
}

TEST(BurnWireStubTest, InitFailsWhenAPinIsTaken)
{
    FakeDigitalOut led{PinId{25}};
    FakeDigitalOut a{PinId{36}};
    FakeDigitalOut b{PinId{35}};
    FakeDigitalOut relay{PinId{25}}; /* collides with led */
    FakeClock clock{};
    BurnWire burn{a, b, relay, clock};

    EXPECT_EQ(burn.init().error(), DriverError::PinConflict);
    EXPECT_FALSE(burn.ready());
}

} // namespace
