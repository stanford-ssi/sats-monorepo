#pragma once

/**
 * Author: Saish Swamidurai
 * Date: 20 December 2026
 *
 * The command parser:
 * Decides how to answer each decoded uplink Packet (docs/uhf_protocol.md,
 * section 6, step 6).
 *
 *   SatMsg               -> SlateServer (memory read/write), its reply wrapped
 *                           in a Packet
 *   Request.ping         -> RESULT_CODE_OK
 *   Request.command      -> RESULT_CODE_OK plus the action to take, for
 *                           Reboot, TransmitOff and TransmitOn
 *   any other request    -> RESULT_CODE_UNSUPPORTED (an unknown or empty op
 *                           or command, and files for now)
 *   Response / Beacon    -> no reply
 *
 * Templated on the slate and free of hardware headers, like SlateServer, so
 * it is host-testable (see command_parser_test.cpp). The slate is passed to
 * handle() on each call, the one CommandTask receives from the scheduler, so
 * the parser holds no state of its own.
 */

#include <cstdint>
#include <optional>

#include "proto/uhf_packet.pb.h"
#include "common/slate/slate_server.hpp"

enum class CommandAction
{
    None,
    Reboot,
    TransmitOn,
    TransmitOff,
};

struct CommandResult
{
    std::optional<sats_uhf_Packet> reply{};
    CommandAction action{CommandAction::None};
    uint32_t transmit_on_duration_s{};
};

template <typename SlateT>
class CommandParser
{
public:
    CommandResult handle(const sats_uhf_Packet &in, SlateT &slate)
    {
        switch (in.which_body) {
        case sats_uhf_Packet_sat_msg_tag:
            return handle_sat_msg(in.body.sat_msg, slate);
        case sats_uhf_Packet_request_tag:
            return handle_request(in.body.request);
        default: return {};
        }
    }

private:
    // TODO: check Header.build_id first and reply RESULT_CODE_WRONG_BUILD on a
    // mismatch (docs/uhf_protocol.md, section 6, step 5).
    CommandResult handle_sat_msg(const SatMsg &msg, SlateT &slate)
    {
        CommandResult out{};

        SlateServer<SlateT> server{slate};
        std::optional<SatMsg> rsp = server.handle(msg);
        if (rsp) {
            sats_uhf_Packet pkt = sats_uhf_Packet_init_zero;
            pkt.which_body = sats_uhf_Packet_sat_msg_tag;
            pkt.body.sat_msg = *rsp;
            out.reply = pkt;
        }

        return out;
    }
    CommandResult handle_request(const sats_uhf_Request &req)
    {
        CommandResult out{};
        sats_uhf_ResultCode result =
            sats_uhf_ResultCode_RESULT_CODE_UNSUPPORTED;
        switch (req.which_op) {
        case sats_uhf_Request_ping_tag:
            result = sats_uhf_ResultCode_RESULT_CODE_OK;
            break;
        case sats_uhf_Request_command_tag:
            out = handle_command(req.op.command);
            if (out.action != CommandAction::None) {
                result = sats_uhf_ResultCode_RESULT_CODE_OK;
            }
            break;
        default: break;
        }
        out.reply = make_response(req.id, result);
        return out;
    }
    static CommandResult handle_command(const sats_uhf_Command &cmd)
    {
        CommandResult out{};
        switch (cmd.which_cmd) {
        case sats_uhf_Command_reboot_tag:
            out.action = CommandAction::Reboot;
            break;
        case sats_uhf_Command_transmit_off_tag:
            out.action = CommandAction::TransmitOff;
            break;
        case sats_uhf_Command_transmit_on_tag:
            out.action = CommandAction::TransmitOn;
            out.transmit_on_duration_s = cmd.cmd.transmit_on.duration_s;
            break;
        default: break;
        }
        return out;
    }

    static sats_uhf_Packet make_response(uint32_t id, sats_uhf_ResultCode code)
    {
        sats_uhf_Packet pkt = sats_uhf_Packet_init_zero;
        pkt.which_body = sats_uhf_Packet_response_tag;
        pkt.body.response.id = id;
        pkt.body.response.result = code;
        return pkt;
    }
};