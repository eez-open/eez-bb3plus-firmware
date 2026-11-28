/*
 * EEZ DIB DCP405+ firmware
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// The SIMUlator commands on the board. The module project has one command
// list for the firmware and the simulator, so the firmware has these handlers
// too, and they answer as for an unknown command. src/simulator/hw_sim.c
// implements the commands in the simulator.

#include "../module_scpi.h"

bb3_scpi_result_t scpi_cmd_simulatorLoad(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t resistance) {
    (void)channel;
    (void)resistance;
    return bb3_scpi_error(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
}

bb3_scpi_result_t scpi_cmd_simulatorLoadQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    (void)channel;
    (void)value;
    return bb3_scpi_error(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
}

bb3_scpi_result_t scpi_cmd_simulatorTemperature(bb3_scpi_req_t *req, bb3_scpi_number_t temperature, bb3_scpi_channel_list_t sensor) {
    (void)temperature;
    (void)sensor;
    return bb3_scpi_error(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
}

bb3_scpi_result_t scpi_cmd_simulatorTemperatureQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t sensor) {
    (void)sensor;
    return bb3_scpi_error(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
}

bb3_scpi_result_t scpi_cmd_simulatorPwrgood(bb3_scpi_req_t *req, uint8_t channel, bool state) {
    (void)channel;
    (void)state;
    return bb3_scpi_error(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
}

bb3_scpi_result_t scpi_cmd_simulatorPwrgoodQ(bb3_scpi_req_t *req, uint8_t channel) {
    (void)channel;
    return bb3_scpi_error(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
}

bb3_scpi_result_t scpi_cmd_simulatorExternalVoltage(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t voltage) {
    (void)channel;
    (void)voltage;
    return bb3_scpi_error(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
}

bb3_scpi_result_t scpi_cmd_simulatorExternalVoltageQ(bb3_scpi_req_t *req, uint8_t channel) {
    (void)channel;
    return bb3_scpi_error(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
}

bb3_scpi_result_t scpi_cmd_simulatorVoltageProgramExternal(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t voltage) {
    (void)channel;
    (void)voltage;
    return bb3_scpi_error(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
}

bb3_scpi_result_t scpi_cmd_simulatorVoltageProgramExternalQ(bb3_scpi_req_t *req, uint8_t channel) {
    (void)channel;
    return bb3_scpi_error(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
}
