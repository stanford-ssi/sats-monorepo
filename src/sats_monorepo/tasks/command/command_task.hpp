#pragma once

/**
 * Author: Saish Swamidurai
 * Date: 23 December 2026
 *
 * The command task.
 * Each dispatch:
 *  1. drains the rx queue
 *  2. Asks CommandParser how to answer
 *  3. Queue's the reply on tx.
 *  4. Carries out the action.
 *
 * Name, 100 ms dispatch period, and orange LED color carried from SAMWISE.
 * Follows tasks.hpp: uses Slate from slate.h.
 *
 * Follows tasks.hpp: depends on headers that don't exist yet, and is not in
 * the build until they do:
 *   slate.h, neopixel.h
 *   radio.h:   radio_transmit_off()
 *              radio_transmit_on(uint32_t duration_s)
 *   system.h:  system_reboot_after_tx(), which reboots only once queued
 *              replies have actually been transmitted
 */

#include "slate.h"
#include <expected>
#include "radio.h"
#include "system.h"
#include "drivers/driver/driver_error.hpp"

#include "common/util/queue.hpp"
#include "src/sats_monorepo/tasks/command/command_parser.hpp"
#include "src/sats_monorepo/tasks/tasks.hpp"

class CommandTask : public Task
{
public:
    CommandTask(Queue<sats_uhf_Packet> &rx, Queue<sats_uhf_Packet> &tx)
        : Task("command", 100, TaskColor{255, 165, 0}), rx_(rx), tx_(tx)
    {}

private:
    CommandParser<Slate> parser_;
    Queue<sats_uhf_Packet> &rx_;
    Queue<sats_uhf_Packet> &tx_;

    std::expected<void, DriverError> do_dispatch(Slate &slate) override
    {
        sats_uhf_Packet pkt = sats_uhf_Packet_init_zero;
        while (rx_.pop(pkt)) {
            CommandResult result = parser_.handle(pkt, slate);
            if (result.reply) {
                tx_.push(*result.reply);
            }
            perform(result);
        }
        return {};
    }

    void perform(const CommandResult &result)
    {
        switch (result.action) {
        case CommandAction::Reboot: system_reboot_after_tx(); break;
        case CommandAction::TransmitOff: radio_transmit_off(); break;
        case CommandAction::TransmitOn:
            radio_transmit_on(result.transmit_on_duration_s);
            break;
        case CommandAction::None: break;
        }
    }
}