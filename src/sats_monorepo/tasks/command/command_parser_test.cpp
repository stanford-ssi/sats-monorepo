/**
 * Author: Saish Swamidurai
 * Date: 25 December 2026
 */

#include "src/sats_monorepo/tasks/command/command_parser.hpp"
#include <cstdint>
#include "gtest/gtest.h"

namespace
{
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

    static sats_uhf_Packet request(uint32_t id)
    {
        sats_uhf_Packet pkt = sats_uhf_Packet_init_zero;
        pkt.which_body = sats_uhf_Packet_request_tag;
        pkt.body.request.id = id;
        return pkt;
    }
    static sats_uhf_Packet command(uint32_t id, pb_size_t which_cmd)
    {
        sats_uhf_Packet pkt = request(id);
        pkt.body.request.which_op = sats_uhf_Request_command_tag;
        pkt.body.request.op.command.which_cmd = which_cmd;
        return pkt;
    }
    static void expect_response(const CommandResult &r, uint32_t id,
                                sats_uhf_ResultCode code)
    {
        ASSERT_TRUE(r.reply.has_value());
        ASSERT_EQ(r.reply->which_body, sats_uhf_Packet_response_tag);
        EXPECT_EQ(r.reply->body.response.id, id);
        EXPECT_EQ(r.reply->body.response.result, code);
    }
};
TEST_F(CommandParserTest, PingIsAnsweredOk)
{
    sats_uhf_Packet in = request(1);
    in.body.request.which_op = sats_uhf_Request_ping_tag;
    CommandResult r = parser.handle(in, slate);
    expect_response(r, 1, sats_uhf_ResultCode_RESULT_CODE_OK);
    EXPECT_EQ(r.action, CommandAction::None);
}
TEST_F(CommandParserTest, EmptyRequestIsUnsupported)
{
    sats_uhf_Packet in = request(2);
    CommandResult r = parser.handle(in, slate);
    expect_response(r, 2, sats_uhf_ResultCode_RESULT_CODE_UNSUPPORTED);
    EXPECT_EQ(r.action, CommandAction::None);
}
TEST_F(CommandParserTest, RebootRepliesOkAndAsksForAReboot)
{
    sats_uhf_Packet in = command(3, sats_uhf_Command_reboot_tag);
    CommandResult r = parser.handle(in, slate);
    expect_response(r, 3, sats_uhf_ResultCode_RESULT_CODE_OK);
    EXPECT_EQ(r.action, CommandAction::Reboot);
}
TEST_F(CommandParserTest, TransmitOffRepliesOk)
{
    sats_uhf_Packet in = command(4, sats_uhf_Command_transmit_off_tag);
    CommandResult r = parser.handle(in, slate);
    expect_response(r, 4, sats_uhf_ResultCode_RESULT_CODE_OK);
    EXPECT_EQ(r.action, CommandAction::TransmitOff);
}
TEST_F(CommandParserTest, TransmitOnCarriesItsDuration)
{
    sats_uhf_Packet in = command(5, sats_uhf_Command_transmit_on_tag);
    in.body.request.op.command.cmd.transmit_on.duration_s = 600u;
    CommandResult r = parser.handle(in, slate);
    expect_response(r, 5, sats_uhf_ResultCode_RESULT_CODE_OK);
    EXPECT_EQ(r.action, CommandAction::TransmitOn);
    EXPECT_EQ(r.transmit_on_duration_s, 600u);
}
TEST_F(CommandParserTest, EmptyCommandIsUnsupported)
{
    sats_uhf_Packet in = command(6, 0);
    CommandResult r = parser.handle(in, slate);
    expect_response(r, 6, sats_uhf_ResultCode_RESULT_CODE_UNSUPPORTED);
    EXPECT_EQ(r.action, CommandAction::None);
}
TEST_F(CommandParserTest, SatMsgWriteGoesToTheSlate)
{
    sats_uhf_Packet in = sats_uhf_Packet_init_zero;
    in.which_body = sats_uhf_Packet_sat_msg_tag;
    in.body.sat_msg.type = SatMsgType_SAT_MSG_TYPE_WRITE;
    in.body.sat_msg.width = Width_WIDTH_4_BYTES;
    in.body.sat_msg.offset = 0;
    in.body.sat_msg.value = 500;
    CommandResult r = parser.handle(in, slate);
    EXPECT_EQ(slate.sleep_ms, 500u);
    ASSERT_TRUE(r.reply.has_value());
    ASSERT_EQ(r.reply->which_body, sats_uhf_Packet_sat_msg_tag);
    EXPECT_EQ(r.reply->body.sat_msg.type,
              SatMsgType_SAT_MSG_TYPE_WRITE_RESPONSE);
    EXPECT_EQ(r.reply->body.sat_msg.status, Status_STATUS_OK);
    EXPECT_EQ(r.reply->body.sat_msg.value, 500u);
    EXPECT_EQ(r.action, CommandAction::None);
}
TEST_F(CommandParserTest, ResponsesAndBeaconsGetNoReply)
{
    sats_uhf_Packet response = sats_uhf_Packet_init_zero;
    response.which_body = sats_uhf_Packet_response_tag;
    EXPECT_FALSE(parser.handle(response, slate).reply.has_value());

    sats_uhf_Packet beacon = sats_uhf_Packet_init_zero;
    beacon.which_body = sats_uhf_Packet_beacon_tag;
    EXPECT_FALSE(parser.handle(beacon, slate).reply.has_value());
}
} // namespace