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

#include <eez/conf-internal.h>

#include <string.h>

#if !defined(__EMSCRIPTEN__)
#include <SDL.h>
#include <bb3/sounds/sounds.h>
#endif

#include <atomic>
#include <mutex>
#include <vector>

#include <eez/core/os.h>

#include <bb3/debug_log.h>
#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/platform/platform.h>
#include <bb3/sound.h>
#include <bb3/tasks.h>

namespace eez {
namespace sound {

////////////////////////////////////////////////////////////////////////////////
// The sounds. One with a higher index stops one with a lower index.

enum {
	CLICK_SOUND,
	SHUTTER_SOUND,
	BEEP_SOUND,
	POWER_UP_SOUND,
	POWER_DOWN_SOUND
};

static const int MAX_BUZZER_STEPS = 8;

struct Sound {
	// OUTPUT_AUDIO: a WAV file of src/bb3/sounds, built into the program
	// (sounds.cmake)
	const char *fileName;
	// OUTPUT_BUZZER (platform::playBuzzer): the buzzer has one tone, so a sound
	// is its rhythm there, durations in ms, alternately on and off starting
	// with on. The notes and the silences between them are as long as in the
	// file, the click and the shutter are short ticks.
	int numBuzzerSteps;
	uint16_t buzzerSteps[MAX_BUZZER_STEPS];
};

static const Sound g_sounds[] = {
	{ "click.wav", 1, { 10 } },
	{ "shutter.wav", 3, { 15, 50, 15 } },
	{ "beep.wav", 1, { 250 } },
	{ "power-up.wav", 3, { 125, 163, 500 } },
	{ "power-down.wav", 5, { 100, 75, 100, 75, 200 } }
};

static const int NUM_SOUNDS = sizeof(g_sounds) / sizeof(g_sounds[0]);

#if !defined(__EMSCRIPTEN__)

// The format the audio device is opened in, init() converts the files to it.
static const int SAMPLE_RATE = 48000;
static const SDL_AudioFormat SAMPLE_FORMAT = AUDIO_S16SYS;
static const int CHANNELS = 1;

// The samples of g_sounds, empty if the file can't be read. Made by init(),
// not changed after it.
static std::vector<int16_t> g_samples[NUM_SOUNDS];

static const BB3SoundFile *findSoundFile(const char *fileName) {
	for (int i = 0; i < bb3_numSoundFiles; i++) {
		if (strcmp(bb3_soundFiles[i].fileName, fileName) == 0) {
			return &bb3_soundFiles[i];
		}
	}
	return nullptr;
}

static bool loadSound(const BB3SoundFile &file, std::vector<int16_t> &samples) {
	SDL_AudioSpec spec;
	Uint8 *buffer;
	Uint32 length;
	if (!SDL_LoadWAV_RW(SDL_RWFromConstMem(file.data, (int)file.size), 1, &spec, &buffer, &length)) {
		return false;
	}

	bool loaded = false;
	SDL_AudioStream *stream = SDL_NewAudioStream(spec.format, spec.channels, spec.freq, SAMPLE_FORMAT, CHANNELS, SAMPLE_RATE);
	if (stream) {
		if (SDL_AudioStreamPut(stream, buffer, (int)length) == 0 && SDL_AudioStreamFlush(stream) == 0) {
			int available = SDL_AudioStreamAvailable(stream);
			samples.resize(available / sizeof(int16_t));
			loaded = available > 0 && SDL_AudioStreamGet(stream, samples.data(), available) == available;
		}
		SDL_FreeAudioStream(stream);
	}

	SDL_FreeWAV(buffer);

	if (!loaded) {
		samples.clear();
	}
	return loaded;
}

static void loadSounds() {
	for (int i = 0; i < NUM_SOUNDS; i++) {
		const char *fileName = g_sounds[i].fileName;
		const BB3SoundFile *file = findSoundFile(fileName);
		if (!file) {
			DebugLogError(debug_log::LEVEL_BASIC, "sound", "The sound file %s is not in the program", fileName);
		} else if (!loadSound(*file, g_samples[i])) {
			DebugLogError(debug_log::LEVEL_BASIC, "sound", "The sound file %s can't be read: %s", fileName, SDL_GetError());
		}
	}
}

#endif

////////////////////////////////////////////////////////////////////////////////

// The sound that plays and the one to play next. tick() runs in the background
// thread and, for the sounds played there, in the control thread. Held only
// shortly: never while an audio device opens.
static std::mutex g_mutex;
static int g_playNextSoundIndex = -1;
static int g_currentSoundIndex = -1;
static uint32_t g_currentSoundStartPlayTime;
static uint32_t g_currentSoundDuration; // ms

// The last sound started on the audio output, for finish(): it is heard until
// so long after its start, under g_mutex.
static bool g_audioStarted;
static uint32_t g_audioStartTime;
static uint32_t g_audioDuration; // ms

// The end of a sound is heard so long after the time of its last sample: the
// buffer of the device (2048 samples, 43 ms) and the latency of the OS.
static const uint32_t AUDIO_OUTPUT_LATENCY_MS = 150;

#if defined(EEZ_PLATFORM_SIMULATOR)
// the sounds started on the audio output, for the tests (SIMUlator:AUDio?),
// under g_mutex
static uint32_t g_audioCount;
static int g_audioLastSoundIndex = -1;
static uint32_t g_audioLastDuration;
#endif

// persist_conf soundAudioDevice, changed and read in any thread. Not g_mutex:
// that is held while an audio device opens, which can take long.
static std::mutex g_settingsMutex;

// setOutput or setAudioDevice changed the settings: the audio device is
// opened for them, or closed for the buzzer, in the next tick.
static std::atomic<bool> g_outputChanged;

// The audio device and the output a sound starts on. Taken before g_mutex.
// Opening a device can take long (PipeWire): only the background thread, and
// the boot, wait for it, other threads leave the tick to the background thread
// while it is held.
static std::mutex g_outputMutex;

#if !defined(__EMSCRIPTEN__)
// The names SDL gives are valid until the next call that lists the devices:
// the lists are made under it.
static std::mutex g_devicesMutex;
#endif

////////////////////////////////////////////////////////////////////////////////
// The audio device of OUTPUT_AUDIO, all under g_outputMutex

#if !defined(__EMSCRIPTEN__)

static SDL_AudioDeviceID g_audioDevice;
// the setting (persist_conf soundAudioDevice) the device is opened for
static std::string g_audioDeviceSetting;
// the setting names an output which is not connected: the default output is
// opened, the named one when it is connected again
static bool g_audioDeviceFallback;
// opening failed (no output), tried again after AUDIO_DEVICE_RETRY_MS
static bool g_audioDeviceFailed;
static uint32_t g_audioDeviceFailedTime;
static const uint32_t AUDIO_DEVICE_RETRY_MS = 5000;

static bool isAudioDeviceConnected(const char *name) {
	std::lock_guard<std::mutex> lock(g_devicesMutex);
	int numDevices = SDL_GetNumAudioDevices(0);
	for (int i = 0; i < numDevices; i++) {
		const char *deviceName = SDL_GetAudioDeviceName(i, 0);
		if (deviceName && strcmp(deviceName, name) == 0) {
			return true;
		}
	}
	return false;
}

static void closeAudioDevice() {
	if (g_audioDevice) {
		SDL_CloseAudioDevice(g_audioDevice);
		g_audioDevice = 0;
	}
}

// The audio device is not what the settings ask for: open for the buzzer, for
// another output, lost (unplugged), open as the fallback while the output of
// the settings is connected now, or not open yet.
static bool audioDeviceNeedsUpdate() {
	if (persist_conf::devConf.soundOutput != OUTPUT_AUDIO) {
		return g_audioDevice != 0;
	}
	if (!g_audioDevice) {
		return !g_audioDeviceFailed || millis() - g_audioDeviceFailedTime >= AUDIO_DEVICE_RETRY_MS;
	}
	return g_audioDeviceSetting != getAudioDevice() ||
		SDL_GetAudioDeviceStatus(g_audioDevice) == SDL_AUDIO_STOPPED ||
		(g_audioDeviceFallback && isAudioDeviceConnected(g_audioDeviceSetting.c_str()));
}

// Opening can take long (PipeWire): only in the background thread after the
// boot.
static void updateAudioDevice() {
	closeAudioDevice();
	g_audioDeviceFailed = false;

	if (persist_conf::devConf.soundOutput != OUTPUT_AUDIO) {
		return;
	}

	g_audioDeviceSetting = getAudioDevice();
	g_audioDeviceFallback = !g_audioDeviceSetting.empty() && !isAudioDeviceConnected(g_audioDeviceSetting.c_str());

	SDL_AudioSpec desiredSpec;
	SDL_memset(&desiredSpec, 0, sizeof(desiredSpec));
	desiredSpec.freq = SAMPLE_RATE;
	desiredSpec.format = SAMPLE_FORMAT;
	desiredSpec.channels = CHANNELS;
	desiredSpec.samples = 2048;

	SDL_AudioSpec obtainedSpec;

	// no changes allowed: SDL converts to the format of the output
	const char *name = g_audioDeviceSetting.empty() || g_audioDeviceFallback ? nullptr : g_audioDeviceSetting.c_str();
	g_audioDevice = SDL_OpenAudioDevice(name, 0, &desiredSpec, &obtainedSpec, 0);
	if (g_audioDevice == 0) {
		g_audioDeviceFailed = true;
		g_audioDeviceFailedTime = millis();
		DebugLogError(debug_log::LEVEL_BASIC, "sound", "Failed to open audio: %s", SDL_GetError());
	} else if (g_audioDeviceFallback) {
		DebugLogInfo(debug_log::LEVEL_BASIC, "sound", "Audio output \"%s\" is not connected, the default output plays the sounds", g_audioDeviceSetting.c_str());
	}
}

#endif

////////////////////////////////////////////////////////////////////////////////

void init() {
#if !defined(__EMSCRIPTEN__)
	SDL_InitSubSystem(SDL_INIT_AUDIO);

	loadSounds();

	std::lock_guard<std::mutex> lock(g_outputMutex);
	updateAudioDevice();
#endif
}

// Under g_outputMutex and g_mutex, returns how long the sound plays (ms).
static uint32_t startPlay(int iSound) {
	if (persist_conf::devConf.soundOutput == OUTPUT_BUZZER) {
		const Sound &soundDef = g_sounds[iSound];
		platform::playBuzzer(soundDef.buzzerSteps, soundDef.numBuzzerSteps);
		uint32_t duration = 0;
		for (int i = 0; i < soundDef.numBuzzerSteps; i++) {
			duration += soundDef.buzzerSteps[i];
		}
		return duration;
	}

#if !defined(__EMSCRIPTEN__)
	const std::vector<int16_t> &samples = g_samples[iSound];
	if (!g_audioDevice || samples.empty()) {
		return 0;
	}
	// stops the sound that plays, as the buzzer does
	SDL_ClearQueuedAudio(g_audioDevice);
	if (SDL_QueueAudio(g_audioDevice, samples.data(), (Uint32)(samples.size() * sizeof(int16_t))) != 0) {
		return 0;
	}
	SDL_PauseAudioDevice(g_audioDevice, 0);

	uint32_t duration = (uint32_t)(samples.size() / CHANNELS * 1000 / SAMPLE_RATE);
	g_audioStarted = true;
	g_audioStartTime = millis();
	g_audioDuration = duration;
#if defined(EEZ_PLATFORM_SIMULATOR)
	g_audioCount++;
	g_audioLastSoundIndex = iSound;
	g_audioLastDuration = duration;
#endif
	return duration;
#else
	return 0;
#endif
}

// mayWait: for the audio output and the open of the device, else that is left
// to the background thread
static void doTick(bool mayWait) {
	bool outputChanged;
	{
		std::lock_guard<std::mutex> lock(g_mutex);

		if (g_currentSoundIndex != -1 && millis() - g_currentSoundStartPlayTime > g_currentSoundDuration) {
			g_currentSoundIndex = -1;
		}

		outputChanged = g_outputChanged.exchange(false);
		if (g_playNextSoundIndex == -1 && !outputChanged) {
			return;
		}
	}

	std::unique_lock<std::mutex> outputLock(g_outputMutex, std::defer_lock);
	bool leaveToBackgroundThread = false;
	if (mayWait) {
		outputLock.lock();
	} else {
		leaveToBackgroundThread = !outputLock.try_lock();
	}

#if !defined(__EMSCRIPTEN__)
	if (!leaveToBackgroundThread) {
		if (outputChanged) {
			// the new settings are tried at once
			g_audioDeviceFailed = false;
		}
		if (audioDeviceNeedsUpdate()) {
			if (mayWait) {
				updateAudioDevice();
			} else {
				leaveToBackgroundThread = true;
			}
		}
	}
#endif

	if (leaveToBackgroundThread) {
		if (outputChanged) {
			g_outputChanged = true;
		}
		sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SOUND_TICK);
		return;
	}

	std::lock_guard<std::mutex> lock(g_mutex);
	if (g_playNextSoundIndex != -1) {
		g_currentSoundIndex = g_playNextSoundIndex;
		g_playNextSoundIndex = -1;

		g_currentSoundDuration = startPlay(g_currentSoundIndex);
		g_currentSoundStartPlayTime = millis();
	}
}

void tick() {
	doTick(isBackgroundThread() || !g_isBooted);
}

void finish(uint32_t timeoutMs) {
	uint32_t start = millis();

	// the sound that is still to start: the background thread may have ended
	doTick(true);

	for (;;) {
		{
			std::lock_guard<std::mutex> lock(g_mutex);
			if (!g_audioStarted || millis() - g_audioStartTime >= g_audioDuration + AUDIO_OUTPUT_LATENCY_MS) {
				return;
			}
		}
		if (millis() - start >= timeoutMs) {
			return;
		}
		sleepMs(10);
	}
}

static void playSound(int iSound) {
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		if (iSound <= g_playNextSoundIndex || iSound <= g_currentSoundIndex) {
			return;
		}
		g_playNextSoundIndex = iSound;
	}

	if (
		isBackgroundThread() ||
		isControlThread() ||
		iSound == POWER_UP_SOUND ||
		(iSound == BEEP_SOUND && !g_isBooted)
	) {
		tick();
	} else {
		sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SOUND_TICK);
	}
}

void playPowerUp(PlayPowerUpCondition condition) {
	static PlayPowerUpCondition g_playPowerUpCondition;
	if (
		(condition == PLAY_POWER_UP_CONDITION_WELCOME_PAGE_IS_ACTIVE && g_playPowerUpCondition == PLAY_POWER_UP_CONDITION_TEST_SUCCESSFUL) ||
		(condition == PLAY_POWER_UP_CONDITION_TEST_SUCCESSFUL && g_playPowerUpCondition == PLAY_POWER_UP_CONDITION_WELCOME_PAGE_IS_ACTIVE)
	) {
		g_playPowerUpCondition = PLAY_POWER_UP_CONDITION_NONE;
		if (persist_conf::isSoundEnabled()) {
			playSound(POWER_UP_SOUND);
		}
	} else {
		g_playPowerUpCondition = condition;
	}
}

void playPowerDown() {
	if (persist_conf::isSoundEnabled()) {
		playSound(POWER_DOWN_SOUND);
	}
}

void playBeep(bool force) {
	if (force || persist_conf::isSoundEnabled()) {
		playSound(BEEP_SOUND);
	}
}

void playClick() {
	if (persist_conf::isClickSoundEnabled()) {
		playSound(CLICK_SOUND);
	}
}

void playShutter() {
	if (persist_conf::isSoundEnabled()) {
		playSound(SHUTTER_SOUND);
	}
}

////////////////////////////////////////////////////////////////////////////////

Output getOutput() {
	return persist_conf::devConf.soundOutput == OUTPUT_AUDIO ? OUTPUT_AUDIO : OUTPUT_BUZZER;
}

static void onOutputChanged() {
	g_outputChanged = true;
	sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SOUND_TICK);
}

void setOutput(Output output) {
	if (persist_conf::devConf.soundOutput == output) {
		return;
	}
	persist_conf::setSoundOutput((uint8_t)output);
	onOutputChanged();
}

std::string getAudioDevice() {
	std::lock_guard<std::mutex> lock(g_settingsMutex);
	return persist_conf::devConf.soundAudioDevice;
}

void setAudioDevice(const char *name) {
	{
		std::lock_guard<std::mutex> lock(g_settingsMutex);
		if (strncmp(persist_conf::devConf.soundAudioDevice, name, persist_conf::SOUND_AUDIO_DEVICE_MAX_LENGTH) == 0) {
			return;
		}
		persist_conf::setSoundAudioDevice(name);
	}
	onOutputChanged();
}

std::vector<std::string> getAudioDevices() {
	std::vector<std::string> devices;
#if !defined(__EMSCRIPTEN__)
	std::lock_guard<std::mutex> lock(g_devicesMutex);
	int numDevices = SDL_GetNumAudioDevices(0);
	for (int i = 0; i < numDevices; i++) {
		const char *name = SDL_GetAudioDeviceName(i, 0);
		if (name && *name) {
			devices.push_back(name);
		}
	}
#endif
	return devices;
}

#if defined(EEZ_PLATFORM_SIMULATOR)
void getAudioPlayed(uint32_t &count, const char *&fileName, uint32_t &durationMs) {
	std::lock_guard<std::mutex> lock(g_mutex);
	count = g_audioCount;
	fileName = g_audioLastSoundIndex != -1 ? g_sounds[g_audioLastSoundIndex].fileName : "";
	durationMs = g_audioLastDuration;
}
#endif

} // namespace sound
} // namespace eez
