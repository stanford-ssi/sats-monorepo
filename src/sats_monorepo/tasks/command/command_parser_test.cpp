/**
 * Author: Saish Swamidurai
 * Date: 25 December 2026
 */

#include "src/sats_monorepo/tasks/command/command_parser.hpp"
#include <cstdint>
#include "gtest/gtest.h" 

namespace{
/* Just enough slate to show a SatMsg reaches SlateServer */
struct TestSlate
{
    uint32_t sleep_ms{250};
    uint32_t counter{};
};
class CommandParserTest : public ::testing::Test
{
protected:
    TestSlate slate{};
    CommandParser<TestSlate> parser{};
};
} // namespace