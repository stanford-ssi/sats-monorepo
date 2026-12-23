#pragma once

/**
 * Author: Saish Swamidurai
 * Date: 20 December 2026
 */

#include <cstdint>
#include <optional>

#include "proto/uhf_packet.pb.h"
#include "common/slate/slate_server.hpp"

enum class CommandAction{
    None, 
    Reboot,
    TransmitOn,
    TransmitOff,
};

struct CommandResult{
    std::optional<sats_uhf_Packet> reply{};
    CommandAction action{CommandAction::None};
    uint32_t transmit_on_duration_s{};
};

template <typename SlateT>
class CommandParser {
public:
    explicit CommandParser(SlateT &slate) : slate_server_(slate) {}
    CommandResult handle(const sats_uhf_Packet &in){
        switch(in.which_body) {
        case sats_uhf_Packet_sat_msg_tag:
            return handle_sat_msg(in.body.sat_msg);
        case sats_uhf_Packet_request_tag:
            return handle_request(in.body.request);
        default: 
            return {}; 
        }
    }

private:
    SlateServer<SlateT> slate_server_;

    CommandResult handle_sat_msg(const SatMsg &msg) {(void)msg; return {};}
    CommandResult handle_request(const sats_uhf_Request &req) {
        CommandResult out{}
        sats_uhf_ResultCode result = sats_uhf_ResultCode_RESULT_CODE_UNSUPPORTED;
        switch(req.which_op){
            case sats_uhf_Request_ping_tag:
                result = sats_uhf_ResultCode_RESULT_CODE_OK;
                break;
            default:
                break;
        }
        out.reply = make_response(req.id, result);
        return out;


    }
    static sats_uhf_Packet make_response(uint32_t id, sats_uhf_ResultCode code){
        sats_uhf_Packet pkt = sats_uhf_Packet_init_zero;
        pkt.which_body = sats_uhf_Packet_response_tag;
        pkt.body.response.id = id;
        pkt.body.response.result = code;
        return pkt;
    }
    
};