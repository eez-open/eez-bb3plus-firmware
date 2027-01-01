/*
 * EEZ BB3+ Application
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

#pragma once

// The platform layer: the CM5 hardware (src/cm5/platform.cpp) or the simulator
// (src/bb3/platform/simulator/platform.cpp).

#include <stddef.h>
#include <stdint.h>
#include <string>

namespace eez {
namespace platform {

// At the start of the boot, before the configuration is loaded. CM5: SYSMCU
// (the first frame says which slots are empty), IO expander and touch.
// Simulator: the module libraries.
void init();

// The safe mode (the command line option --safe-mode): the modules are not
// started, profile 0 isn't recalled or saved and no script starts, only the
// system can be updated. The package starts BB3+ like this when it ended with an
// error several times (packaging/bb3-plus/bb3-plus-safe-mode.service).
bool isSafeMode();

// In tick() of the control thread. CM5: SYSMCU frames, the power switch and the
// user switches.
void tick();

// At the end of shutdown() when the instrument must be powered off (powerOff()
// in firmware.h), just before the process ends. CM5 (src/cm5/power.cpp): starts
// the power off of Linux, SYSMCU cuts the power when the CM5 is off. False if
// Linux keeps running, as in the simulator.
bool powerOff();

// At the end of shutdown() after reboot() in firmware.h, just before the process
// ends. CM5 (src/cm5/power.cpp): starts the reboot of Linux. False if Linux
// keeps running, as in the simulator.
bool reboot();

// The revision of the mainboard, e.g. "r1B3", "" if not known (and in the
// simulator). CM5: from SYSMCU, known after init().
const char *getBoardRevision();

// The version of the SYSMCU firmware, false if not known.
bool getSysmcuVersion(int &major, int &minor);

// The pins of the IO port (io_pins.h: DIN1 .. DIN3, DOUT1 .. DOUT3), 1 is
// high. CM5: the RP1 GPIOs (src/cm5/io_port.cpp). Simulator: the inputs are
// set with SIMUlator:PIN1 .. PIN3, the outputs are kept for the queries.
int readPin(int pin);
void writePin(int pin, int state);

// The GPIO line of the pin can be used. CM5: false if the line couldn't be
// requested at boot, e.g. GPIO2/GPIO3 (DIN1/DOUT1) while the rp1-pio-uart
// overlay has them; always true in the simulator.
bool isPinAvailable(int pin);

static const int NUM_DIN_SAMPLER_INPUTS = 3;

// The sampler of the digital inputs (DIN1 .. DIN3), the stream of the field din
// of BB3+ itself (bb3_fields.h): readings of the inputs at a fixed period,
// numbered from 0 at the start, a reading has one bit per sampled input (bit 0
// the first, 1 is high, the polarity of the pin is not applied). From the
// control thread. CM5: the RP1 PIO (src/cm5/din_sampler.cpp), the inputs on
// the GPIOs it reaches (not DIN3 of r1B2, not DIN2 of r1B3). Simulator: the
// states set with SIMUlator:PIN1 .. PIN3, or a binary counter incremented
// BB3PLUS_TEST_DIN_HZ times a second (the environment variable, for the
// tests), only the inputs of BB3PLUS_TEST_DIN_PINS ("1,3") if it is set.
// The inputs it samples (DIN1 ..) in the order of the bits, returns their
// count, 0 if there is no sampler.
int getDinSamplerInputs(uint8_t pins[NUM_DIN_SAMPLER_INPUTS]);
// readings per second it can take
float getDinSamplerMaxRate();
// Starts it again with the period (seconds, not shorter than 1 / the max
// rate), from reading 0. Returns the period it samples at (its clock rounds
// it, the CM5 samples at least every 250 us for the sync pulses), 0 if it
// can't. The period 0 stops it.
float startDinSampler(float period);
// The readings it took since the last call, at most maxCount. seq is the
// number of the first, the readings before it that were not taken are lost
// (it couldn't keep up). Returns the count, 0 if there is none or it is
// stopped.
uint32_t readDinSampler(uint8_t *readings, uint32_t maxCount, uint32_t &seq);
// The sync pulse of the modules (DIB_SYNC) for the SYNC record syncSeq has just
// risen (module.cpp).
void onDinSamplerSyncPulse(uint32_t syncSeq);
// Where the readings were at a sync pulse since the start: the reading in
// progress at the pulse (seq) and the part of its period before the pulse,
// as FIELD_SYNC of a module has it. A reading is taken in the middle of its
// period: the reading n spans the positions n to n + 1, taken at n + 0.5.
// One pulse per call, in their order, false if no more is known. A pulse
// whose position can't be found (its readings were lost) is left out. CM5:
// DIB_SYNC is sampled with the inputs, the position is known when the readings
// of the pulse are read (readDinSampler). Simulator: from the time of the
// pulse.
bool readDinSamplerSync(uint32_t &syncSeq, uint32_t &seq, float &fraction);

// The UART of the IO port: DIN1 is RX, DOUT1 is TX (uart.h). CM5: bit-banged
// on the GPIOs, the received bytes go to uart::onReceived from a thread of the
// platform. Simulator: the received bytes come from SIMUlator:UART, the
// transmitted bytes are kept for SIMUlator:UART?.
struct UartFormat {
    uint32_t baudRate;
    uint8_t dataBits; // 6 .. 8
    uint8_t parity;   // 0 - none, 1 - even, 2 - odd
    uint8_t stopBits; // 1 or 2
};
// False if the pins can't be used. Opening an open UART reopens it with the
// new format.
bool uartOpen(const UartFormat &format);
void uartClose();
// Queues the bytes for sending, false if the UART is closed or its queue full.
bool uartTransmit(const uint8_t *data, size_t size);

// The folder of the BB3+ files, without a trailing separator: ~/.bb3_plus on
// CM5, ~/.bb3_plus_sim_64bit in the simulator (~/.bb3_plus_sim for a 32-bit
// build), or the folder given with --state; /data for Emscripten. The storage
// is its folder "storage" (storage.h).
std::string getDataFolderPath();

// The TCP ports of the push protocol and the flow debugger: PUSH_PORT
// (push_protocol.h) and DEBUGGER_TCP_PORT (ethernet.h). The simulator changes
// them with --push-port and --debugger-port.
uint16_t getPushPort();
uint16_t getDebuggerPort();

// True if the TCP servers (SCPI, push, flow debugger) listen only on
// 127.0.0.1 (simulator --localhost), else they listen on all interfaces.
bool isLocalhostOnly();

// The coupling relays of the mainboard (COUPLING_RELAY_* of coupling_relays.h
// in eez-bb3plus-sysmcu-firmware/src), for the coupling service (coupling.h), from
// the control thread. CM5: SYSMCU switches them, through "all off" with a dead
// time, and refuses the forbidden combinations; simulator: the simulated
// board does the same.
// The board can switch them (false: e.g. SYSMCU firmware without the relay
// driver).
bool hasCouplingRelays();
// COUPLING_BOARD_* flags of the board, e.g. the swapped K3C contacts.
uint8_t getCouplingBoardFlags();
// The combination to switch to, switched in the background.
void requestCouplingRelays(uint8_t relays);
// The switched combination, false while switching or before the requested
// combination is switched.
bool getCouplingRelays(uint8_t &relays);

// The AC power of the modules: the mains to the power supplies of the modules
// through the soft start of the mainboard (ac_power.h in
// eez-bb3plus-sysmcu-firmware/src), switched by power_channels::tick and
// shutdown() in the control thread. CM5: SYSMCU switches it, the request goes
// in every frame; SYSMCU also switches it off when it resets the modules
// because BB3+ is lost (--watchdog). Simulator: the simulated board switches
// it with the same timing.
// The state to switch to, switched in the background.
void setAcPower(bool on);
// Switched on (the soft start is done): false while it switches, while it is
// off and on the CM5 when the state from SYSMCU is not known.
bool isAcPowerOn();
// Switches it off and waits until it is off, false after timeoutMs (CM5: no
// answer from SYSMCU). At the end of shutdown(), when the control thread
// doesn't exchange the SYSMCU frames any more.
bool switchAcPowerOff(uint32_t timeoutMs);
// Resets the MCUs of the modules in all slots, false after timeoutMs (CM5: no
// answer from SYSMCU). At the end of shutdown(), as switchAcPowerOff: BB3+
// doesn't communicate with the modules after it. Simulator: nothing, the
// simulated modules end with the process.
bool resetModules(uint32_t timeoutMs);

// The backlight of the display: on or off and the brightness in percent
// (0..100), set by gui/display-hooks.cpp from any thread. CM5: SYSMCU drives
// it (backlight.h in eez-bb3plus-sysmcu-firmware/src) and keeps a minimum
// backlight at the brightness 0; the request goes in every frame, so it is lit
// from the first frame of the control thread, when the welcome page is shown;
// SYSMCU keeps it as it is when the frames stop. Simulator: nothing.
void setBacklight(bool on, uint8_t brightness);
// Waits until SYSMCU has the last setBacklight, false after timeoutMs (no
// answer from SYSMCU). At the end of shutdown(), BB3+ quits then.
bool flushBacklight(uint32_t timeoutMs);

// The buzzer of the mainboard (buzzer.h in eez-bb3plus-sysmcu-firmware/src):
// one tone (2.7 kHz), only on or off, so a sound is a pattern of durations in
// ms, alternately on and off starting with on, at most BUZZER_PATTERN_SIZE of
// them (the rest is not played). A new pattern stops the one that plays. From
// any thread (sound.cpp plays the sounds with it). CM5: SYSMCU plays it, the
// pattern goes in the next frame. Simulator: the simulated board plays the
// tone through the default audio output of the PC (not in the web
// simulator).
void playBuzzer(const uint16_t *steps, int numSteps);

// The temperature sensors of BB3+ (temp_sensor.h: SYSMCU, CM5) in degrees
// Celsius, NAN if not known, from the control thread. CM5: SYSMCU sends its
// temperature in every frame (NAN without frames or with a SYSMCU firmware
// without it), the CPU temperature is /sys/class/thermal/thermal_zone0/temp.
// Simulator: SIMUlator:TEMPerature.
float readTemperature(int sensor);

// The fan (fan.h), from the control thread. CM5: SYSMCU drives it with the
// EMC2301 fan controller, the level goes in every frame; when the frames stop
// SYSMCU sets 50 % after 3 s. Simulator: the speed follows the level.
struct FanState {
    bool installed; // the fan controller answers (false: no frames from SYSMCU or its firmware has no fan control)
    bool stall;     // the fan doesn't turn while it is driven
    int level;      // the level the fan is driven at, in %
    int rpm;        // 0 when the fan doesn't turn
};
// 0 .. 100 %
void setFanLevel(int level);
FanState getFanState();

} // namespace platform
} // namespace eez
