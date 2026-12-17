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

#include <string>
#include <vector>

#include <eez/core/sound.h>

// Where BB3+ plays its sounds (sound.cpp; eez/core/sound.h plays them, the
// files are in src/bb3/sounds). The settings are saved in the device settings
// (persist_conf soundOutput and soundAudioDevice).

namespace eez {
namespace sound {

enum Output {
    // The buzzer of the mainboard (platform::playBuzzer). It has one tone, so
    // a sound is only its rhythm there.
    OUTPUT_BUZZER,
    // An audio output of the OS (SDL): the one of getAudioDevice(), or the
    // default output when that is "" or not connected.
    OUTPUT_AUDIO
};

Output getOutput();
// From any thread.
void setOutput(Output output);

// The audio output of the settings, "" for the default output.
std::string getAudioDevice();
// From any thread; at most persist_conf::SOUND_AUDIO_DEVICE_MAX_LENGTH
// characters, a longer name is cut.
void setAudioDevice(const char *name);

// The names of the audio outputs the OS has now (HDMI, USB, ...), from any
// thread. Empty without audio (the web simulator).
std::vector<std::string> getAudioDevices();

// Before BB3+ ends (shutdown): starts the sound that is still to start and
// waits until the audio output has played it, at most timeoutMs. The end of
// the process, or of the audio of the OS at a power off, would cut it off.
// The buzzer plays a sound to its end by itself.
void finish(uint32_t timeoutMs);

#if defined(EEZ_PLATFORM_SIMULATOR)
// The sounds started on the audio output since the start, the file of the last
// one and how long it plays, for the tests (SIMUlator:AUDio?).
void getAudioPlayed(uint32_t &count, const char *&fileName, uint32_t &durationMs);
#endif

} // namespace sound
} // namespace eez
