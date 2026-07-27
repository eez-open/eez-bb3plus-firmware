/*
* EEZ Generic Firmware
* Copyright (C) 2019-present, Envox d.o.o.
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.

* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.

* You should have received a copy of the GNU General Public License
* along with this program.  If not, see http://www.gnu.org/licenses.
*/

#include <eez/conf-internal.h>

#include <bb3/scpi/scpi.h>
#include <bb3/psu/psu.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/scpi/psu.h>
#include <bb3/psu/serial_psu.h>
#if OPTION_ETHERNET
#include <bb3/psu/ethernet_scpi.h>
#endif
#include <scpi/scpi.h>
#include <bb3/scpi/sequencing.h>

using namespace eez::psu;

namespace eez {
namespace scpi {

void resetContext(scpi_t *context) {
    auto psuContext = (eez::psu::scpi::scpi_psu_t *)context->user_context;

    if (CH_NUM > 0) {
        auto &channel = PowerChannel::get(0);
        psuContext->selectedChannels.numChannels = 1;
        psuContext->selectedChannels.channels[0] = channel.channelAddress;
    } else {
        psuContext->selectedChannels.numChannels = 0;
    }

    psuContext->currentDirectory[0] = 0;
    SCPI_ErrorClear(context);
}

void resetContext() {
    // SYST:ERR:COUN? 0
    if (psu::serial::g_testResult == TEST_OK) {
        scpi::resetContext(&psu::serial::g_scpiContext);
    }

#if OPTION_ETHERNET
    if (psu::ethernet::g_testResult == TEST_OK) {
        scpi::resetContext(&psu::ethernet::g_scpiContext);
    }
#endif
}

void generateError(int error) {
    if (g_isBooted && !isLowPriorityThread()) {
        sendMessageToLowPriorityThread(THREAD_MESSAGE_GENERATE_ERROR, error);
    } else {
        // the contexts can be executing a command in another thread, the
        // error is pushed at their next input
        if (psu::serial::g_testResult == TEST_OK && psu::serial::isConnected()) {
            eez::scpi::queueError(&psu::serial::g_scpiContext, (int16_t)error);
        }

#if OPTION_ETHERNET
        if (psu::ethernet::g_testResult == TEST_OK && psu::ethernet::isConnected()) {
            eez::scpi::queueError(&psu::ethernet::g_scpiContext, (int16_t)error);
        }
#endif

        psu::event_queue::pushEvent(error);
    }
}

}
}
