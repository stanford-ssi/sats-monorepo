#include <gtest/gtest.h>

#include <optional>
#include <string>

#include "hal/fake/fake_gpio.hpp"
#include "hal/unique_pin.hpp"

namespace
{

/* Every object here is destroyed at the end of its test, which releases its
 * pin, so tests can reuse pin numbers. */

TEST(UniquePinTest, FirstClaimWinsSecondFails)
{
    UniquePin first{PinId{3}};
    UniquePin second{PinId{3}};

    EXPECT_TRUE(first.claimed());
    EXPECT_FALSE(second.claimed());
    EXPECT_EQ(second.index(), 3u);
}

TEST(UniquePinTest, DistinctPinsBothClaim)
{
    UniquePin a{PinId{0}};
    UniquePin b{PinId{63}};

    EXPECT_TRUE(a.claimed());
    EXPECT_TRUE(b.claimed());
}

TEST(UniquePinTest, ClaimsPastSixtyFour)
{
    {
        UniquePin high{PinId{200}};
        EXPECT_TRUE(high.claimed());
        UniquePin dup{PinId{200}};
        EXPECT_FALSE(dup.claimed());
    }
    UniquePin again{PinId{200}};
    EXPECT_TRUE(again.claimed());
}

TEST(UniquePinTest, DestroyingOwnerReleasesPin)
{
    std::optional<UniquePin> owner{std::in_place, PinId{5}};
    ASSERT_TRUE(owner->claimed());
    owner.reset();

    UniquePin again{PinId{5}};
    EXPECT_TRUE(again.claimed());
}

TEST(UniquePinTest, FailedClaimDoesNotReleaseOwner)
{
    UniquePin owner{PinId{6}};
    {
        UniquePin loser{PinId{6}};
        EXPECT_FALSE(loser.claimed());
    }
    /* The loser going away must not free the owner's pin. */
    UniquePin third{PinId{6}};
    EXPECT_FALSE(third.claimed());
}

TEST(UniquePinTest, OutOfRangeFails)
{
    UniquePin pin{PinId{kPinCount}};
    EXPECT_FALSE(pin.claimed());
}

TEST(UniquePinTest, LogsConflict)
{
    UniquePin owner{PinId{7}};

    testing::internal::CaptureStdout();
    UniquePin loser{PinId{7}};
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_EQ(out, "GPIO: pin P7 already claimed\n");
}

TEST(UniquePinTest, LogsOutOfRange)
{
    testing::internal::CaptureStdout();
    UniquePin pin{PinId{300}};
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_EQ(out, "GPIO: pin P300 out of range\n");
}

TEST(GpioClaimTest, InAndOutShareOnePinSpace)
{
    FakeDigitalOut out{PinId{9}};
    FakeDigitalIn in{PinId{9}};

    EXPECT_TRUE(out.claimed());
    EXPECT_FALSE(in.claimed());
}

TEST(GpioClaimTest, UnclaimedOutputNeverWrites)
{
    FakeDigitalOut owner{PinId{10}};
    FakeDigitalOut loser{PinId{10}};
    ASSERT_FALSE(loser.claimed());

    loser.set(true);
    EXPECT_FALSE(loser.get());
    EXPECT_EQ(loser.times_changed(), 0u);

    owner.set(true);
    EXPECT_TRUE(owner.get());
    EXPECT_EQ(owner.times_changed(), 1u);
}

TEST(GpioClaimTest, UnclaimedInputReadsLow)
{
    FakeDigitalIn owner{PinId{11}};
    FakeDigitalIn loser{PinId{11}};
    ASSERT_FALSE(loser.claimed());

    owner.drive(true);
    loser.drive(true);
    EXPECT_TRUE(owner.read());
    EXPECT_FALSE(loser.read());
}

} // namespace
