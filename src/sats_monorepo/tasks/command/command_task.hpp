#pragma once

/**
 * Author: Saish Swamidurai
 * Date: 23 December 2026
 * 
 * Subclass of Task. SAMWISE: the scheduler calls the task at most every 100ms and keeps the color orange.
 * Switched slate out of parser.
 */

#include "slate.h"

#include "common/util/queue.hpp"
#include "src/sats_monorepo/tasks/command/command_parser.hpp"
#include "src/sats_monorepo/tasks/tasks.hpp"

class CommandTask : public Task{
public:
    CommandTask(Queue<sats_uhf_Packet> &rx, Queue<sats_uh_Packet> &tx) : Task("command", 100, TaskColor{255, 165, 0}), parser_(slate), rx_(rx), tx_(tx) {}
private:
    CommandParser<Slate> parser_;
    Queue<sats_uhf_Packet> &rx_;
    Queue<sats_uhf_Packet> &tx_;
    
    std::expected<void, DriverError> do_dispatch(Slate &slate) override{
        sats_uhf_Packet pkt = sats_uhf_Packet_init_zero;
        while(rx_.pop(pkt)){
            CommandResult result = parser_.handle(pkt, slate);
            if (result.reply){
                tx_.push(*result.reply);
            }
            perform(result);
        }
    }

    void perform(const CommandResult &result){
        switch(result.action){
            case CommandAction::reboot:
                // TODO: Function doesn't exist
                break;
            case CommandAction::TransmitOff:
                // TODO: Function doesn't exist
                break;
            case CommandAction::TransmitOn:
                // TODO: Function doesn't exist
                break;
            case CommandAction::None:
                // TODO: Function doesn't exist
                break;
        }
    }
}