#include <gtest/gtest.h>

#include "hal/raspi/raspi_pin.hpp"

namespace
{

static_assert(raspi::pin_index({0}) == 0);
static_assert(raspi::pin_index({25}) == 25);
static_assert(raspi::kPinCount == 48);

TEST(RaspiPinTest, NamesUseSdkNumbering)
{
    EXPECT_STREQ(raspi::pin_name(0).data(), "GP0");
    EXPECT_STREQ(raspi::pin_name(25).data(), "GP25");
    EXPECT_STREQ(raspi::pin_name(47).data(), "GP47");
}

} // namespace
