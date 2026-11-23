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

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include <bb3-protocol.h>

#include <bb3/module/module.h>
#include <bb3/function-generator/function_generator.h>
#include <bb3/power_channels.h>
#include <bb3/tracking/tracking.h>
#include <bb3/coupling/coupling.h>

#include <bb3/scpi/scpi.h>

#include <bb3/module/module-scpi-client.h>

using eez::modules::ScpiArg;
using eez::modules::ScpiClient;
using eez::modules::ScpiResult;

namespace eez {
namespace function_generator {

////////////////////////////////////////////////////////////////////////////////
// The SCPI commands of a resource

// The SCPI mnemonics BB3+ uses for the enums of the modules (the values
// differ by module, the names don't)

// by bb3_waveform_shape_t
static const char *const WAVEFORM_MNEMONICS[] = {
	"NONE", // BB3_WAVEFORM_NONE
	"DC",   // BB3_WAVEFORM_DC
	"SIN",  // BB3_WAVEFORM_SINE
	"HALF", // BB3_WAVEFORM_HALF_RECTIFIED
	"FULL", // BB3_WAVEFORM_FULL_RECTIFIED
	"TRI",  // BB3_WAVEFORM_TRIANGLE
	"SQU",  // BB3_WAVEFORM_SQUARE
	"PULS", // BB3_WAVEFORM_PULSE
	"SAWT", // BB3_WAVEFORM_SAWTOOTH
	"ARB"   // BB3_WAVEFORM_ARBITRARY
};
static const int NUM_WAVEFORMS = sizeof(WAVEFORM_MNEMONICS) / sizeof(WAVEFORM_MNEMONICS[0]);
static_assert(BB3_WAVEFORM_NONE == 0 && BB3_WAVEFORM_ARBITRARY == NUM_WAVEFORMS - 1, "a mnemonic for each BB3_WAVEFORM_...");

// SOURce:FUNCtion, by ResourceType U and I
static const char *const SOURCE_FUNCTIONS[] = { "VOLT", "CURR" };

enum Parameter {
	PARAMETER_FREQUENCY,
	PARAMETER_PHASE_SHIFT,
	PARAMETER_AMPLITUDE,
	PARAMETER_OFFSET,
	PARAMETER_DUTY
};

// by Parameter
static const char *const PARAMETER_COMMANDS[] = { "FUNC:FREQ", "FUNC:PHAS", "FUNC:AMPL", "FUNC:OFFS", "FUNC:DUTY" };

// {VOLTage|CURRent}:... of the channel, for a digital resource
// SOURce:DIGital:... with the pin as the first parameter
class ResourceScpi {
public:
	explicit ResourceScpi(const Resource &resource) : m_scpi(resource.getChannelAddress()) {
		if (resource.type == RESOURCE_TYPE_DIGITAL) {
			m_prefix = "SOUR:DIG";
			m_pin = resource.resourceIndex + 1;
		} else {
			m_prefix = resource.activeType == RESOURCE_TYPE_I ? "CURR" : "VOLT";
			m_pin = 0;
		}
	}

	int set(const char *command, ScpiArg value) const {
		char header[32];
		getHeader(command, header, sizeof(header));
		if (m_pin) {
			return m_scpi.command(header, { m_pin, value });
		}
		return m_scpi.command(header, { value });
	}

	int query(const char *command, const ScpiArg *special, ScpiResult &result) const {
		char header[32];
		getHeader(command, header, sizeof(header));
		if (m_pin) {
			return special ? m_scpi.query(header, { m_pin, *special }, result) : m_scpi.query(header, { m_pin }, result);
		}
		return special ? m_scpi.query(header, { *special }, result) : m_scpi.query(header, result);
	}

	int setParameter(Parameter parameter, float value) const {
		return set(PARAMETER_COMMANDS[parameter], value);
	}

	int getParameter(Parameter parameter, float &value, const ScpiArg *special = nullptr) const {
		char command[32];
		snprintf(command, sizeof(command), "%s?", PARAMETER_COMMANDS[parameter]);
		ScpiResult result;
		int err = query(command, special, result);
		if (err) {
			return err;
		}
		return result.getNumber(0, value) ? 0 : SCPI_ERROR_HARDWARE_ERROR;
	}

	int getLimit(Parameter parameter, bb3_scpi_special_number_t special, float &value) const {
		ScpiArg arg(special);
		return getParameter(parameter, value, &arg);
	}

	int getChoice(const char *command, const char *const *mnemonics, int count, int &value) const {
		ScpiResult result;
		int err = query(command, nullptr, result);
		if (err) {
			return err;
		}
		return result.getChoice(0, mnemonics, count, value) ? 0 : SCPI_ERROR_HARDWARE_ERROR;
	}

private:
	ScpiClient m_scpi;
	const char *m_prefix;
	int m_pin;

	void getHeader(const char *command, char *header, size_t size) const {
		snprintf(header, size, "%s:%s", m_prefix, command);
	}
};

////////////////////////////////////////////////////////////////////////////////
// The resources, written by the threads of the module clients and the thread
// that changes them, read by all

static std::vector<Resource> g_resources;
static std::mutex g_resourcesMutex;
static std::atomic<uint32_t> g_stateVersion{0};

// One read of the state of a resource and a change of a resource at a time for
// a module: a read started before the change would store the old values.
static std::mutex g_moduleMutexes[NUM_SLOTS];

bool isInFunctionGenerator(const Resource &resource) {
	return resource.triggerMode == BB3_TRIGGER_MODE_FUNCGEN;
}

// the follower of a coupling has no resources: the leader is the coupled
// channel (coupling.h)
static bool isHidden(const Resource &resource) {
	return coupling::isFollower(resource.slotIndex);
}

int getNumResources() {
	std::lock_guard<std::mutex> lock(g_resourcesMutex);
	int count = 0;
	for (const auto &resource : g_resources) {
		if (!isHidden(resource)) {
			count++;
		}
	}
	return count;
}

bool getResource(int index, Resource &resource) {
	std::lock_guard<std::mutex> lock(g_resourcesMutex);
	for (const auto &stored : g_resources) {
		if (!isHidden(stored) && index-- == 0) {
			resource = stored;
			return true;
		}
	}
	return false;
}

int getNumFuncgenResources() {
	std::lock_guard<std::mutex> lock(g_resourcesMutex);
	int count = 0;
	for (const auto &resource : g_resources) {
		if (isInFunctionGenerator(resource) && !isHidden(resource) && count < MAX_NUM_FUNCGEN_RESOURCES) {
			count++;
		}
	}
	return count;
}

bool getFuncgenResource(int index, Resource &resource) {
	if (index < 0 || index >= MAX_NUM_FUNCGEN_RESOURCES) {
		return false;
	}
	std::lock_guard<std::mutex> lock(g_resourcesMutex);
	for (const auto &stored : g_resources) {
		if (isInFunctionGenerator(stored) && !isHidden(stored) && index-- == 0) {
			resource = stored;
			return true;
		}
	}
	return false;
}

uint32_t getStateVersion() {
	return g_stateVersion;
}

static Resource *findStored(const Resource &resource) {
	for (auto &stored : g_resources) {
		if (stored.slotIndex == resource.slotIndex && stored.channelIndex == resource.channelIndex && stored.resourceIndex == resource.resourceIndex) {
			return &stored;
		}
	}
	return nullptr;
}

static bool getStored(const Resource &resource, Resource &stored) {
	std::lock_guard<std::mutex> lock(g_resourcesMutex);
	auto found = findStored(resource);
	if (!found) {
		return false;
	}
	stored = *found;
	return true;
}

static void store(const Resource &resource) {
	std::lock_guard<std::mutex> lock(g_resourcesMutex);
	auto stored = findStored(resource);
	if (stored && memcmp(stored, &resource, sizeof(Resource)) != 0) {
		*stored = resource;
		g_stateVersion++;
	}
}

////////////////////////////////////////////////////////////////////////////////
// Reading the resources from the modules

// the names of the ResourceType values in SYSTem:CHANnel:FUNCtion?
static const char *const RESOURCE_TYPE_NAMES[] = { "U", "I", "UI", "DIG" };

const char *getResourceTypeName(ResourceType type) {
	return RESOURCE_TYPE_NAMES[type];
}

static bool getResourceType(const std::string &name, ResourceType &type) {
	for (int i = 0; i < (int)(sizeof(RESOURCE_TYPE_NAMES) / sizeof(RESOURCE_TYPE_NAMES[0])); i++) {
		if (name == RESOURCE_TYPE_NAMES[i]) {
			type = (ResourceType)i;
			return true;
		}
	}
	return false;
}

// how often the state of the resources is read while nothing changed
static const uint32_t STATE_READ_PERIOD_MS = 2000;

void init() {
	modules::addModuleReader({ STATE_READ_PERIOD_MS, readCatalog, readState });
}

void readCatalog(int slotIndex) {
	std::vector<Resource> resources;

	int numChannels = (int)g_slots[slotIndex]->numChannels;
	for (int channelIndex = 0; channelIndex < numChannels; channelIndex++) {
		ScpiClient scpi(ChannelAddress(slotIndex, channelIndex));

		ScpiResult catalog;
		if (!scpi.has("SYST:CHAN:FUNC?") || scpi.query("SYST:CHAN:FUNC?", catalog)) {
			continue;
		}

		int resourceIndex = 0;
		for (size_t i = 0; i + 1 < catalog.count(); i += 2) {
			std::string type, label;
			catalog.getText(i, type);
			catalog.getText(i + 1, label);

			Resource resource;
			memset(&resource, 0, sizeof(resource));
			if (!getResourceType(type, resource.type)) {
				continue;
			}
			resource.slotIndex = (uint8_t)slotIndex;
			resource.channelIndex = (uint8_t)channelIndex;
			resource.resourceIndex = (uint8_t)resourceIndex++;
			snprintf(resource.label, sizeof(resource.label), "%s", label.c_str());
			resource.activeType = resource.type == RESOURCE_TYPE_U_AND_I ? RESOURCE_TYPE_U : resource.type;
			resource.triggerMode = BB3_TRIGGER_MODE_FIXED;
			resources.push_back(resource);
		}
	}

	std::lock_guard<std::mutex> lock(g_resourcesMutex);

	std::vector<Resource> merged;
	for (const auto &resource : g_resources) {
		if (resource.slotIndex < slotIndex) {
			merged.push_back(resource);
		}
	}
	merged.insert(merged.end(), resources.begin(), resources.end());
	for (const auto &resource : g_resources) {
		if (resource.slotIndex > slotIndex) {
			merged.push_back(resource);
		}
	}
	if (merged.size() > (size_t)MAX_NUM_RESOURCES) {
		merged.resize(MAX_NUM_RESOURCES);
	}
	g_resources = merged;

	g_stateVersion++;
}

static bool readParameters(const ResourceScpi &scpi, Resource &resource) {
	int waveform;
	if (
		scpi.getChoice("FUNC:SHAP?", WAVEFORM_MNEMONICS, NUM_WAVEFORMS, waveform) ||
		scpi.getParameter(PARAMETER_FREQUENCY, resource.frequency) ||
		scpi.getParameter(PARAMETER_PHASE_SHIFT, resource.phaseShift) ||
		scpi.getParameter(PARAMETER_DUTY, resource.dutyCycle)
	) {
		return false;
	}
	// an index of WAVEFORM_MNEMONICS
	resource.waveform = static_cast<bb3_waveform_shape_t>(waveform);

	if (resource.type == RESOURCE_TYPE_DIGITAL) {
		// low and high
		resource.amplitude = 1.0f;
		resource.offset = 0.5f;
		return true;
	}

	return !scpi.getParameter(PARAMETER_AMPLITUDE, resource.amplitude) && !scpi.getParameter(PARAMETER_OFFSET, resource.offset);
}

static bool readLimits(const ResourceScpi &scpi, Resource &resource) {
	if (
		scpi.getLimit(PARAMETER_FREQUENCY, BB3_SCPI_NUMBER_MIN, resource.frequencyMin) ||
		scpi.getLimit(PARAMETER_FREQUENCY, BB3_SCPI_NUMBER_MAX, resource.frequencyMax)
	) {
		return false;
	}

	if (resource.type == RESOURCE_TYPE_DIGITAL) {
		// low and high
		resource.amplitudeMin = 0;
		resource.amplitudeMax = 1.0f;
		return true;
	}

	return !scpi.getLimit(PARAMETER_AMPLITUDE, BB3_SCPI_NUMBER_MIN, resource.amplitudeMin) && !scpi.getLimit(PARAMETER_AMPLITUDE, BB3_SCPI_NUMBER_MAX, resource.amplitudeMax);
}

// Returns false if the state couldn't be read.
static bool readResource(Resource &resource, bool withLimits) {
	if (resource.type == RESOURCE_TYPE_U_AND_I) {
		// voltage or current by the source mode of the channel
		ScpiResult result;
		int sourceFunction;
		if (ScpiClient(resource.getChannelAddress()).query("SOUR:FUNC?", result) || !result.getChoice(0, SOURCE_FUNCTIONS, 2, sourceFunction)) {
			return false;
		}
		if ((ResourceType)sourceFunction != resource.activeType) {
			resource.activeType = (ResourceType)sourceFunction;
			// the limits of the other mode
			withLimits = true;
		}
	}

	ResourceScpi scpi(resource);

	int triggerMode;
	if (scpi.getChoice("MODE?", TRIGGER_MODE_MNEMONICS, sizeof(TRIGGER_MODE_MNEMONICS) / sizeof(TRIGGER_MODE_MNEMONICS[0]), triggerMode)) {
		return false;
	}
	resource.triggerMode = (bb3_trigger_mode_t)triggerMode;

	// a limit is 0 only until it is read
	if (withLimits || resource.frequencyMax == 0) {
		if (!readLimits(scpi, resource)) {
			return false;
		}
		withLimits = true;
	}

	// the parameters while the resource is in the function generator, and
	// with the limits (they are there when the resource is added)
	if (isInFunctionGenerator(resource) || withLimits) {
		return readParameters(scpi, resource);
	}

	return true;
}

// With the mutex of the module locked.
static void refreshResource(const Resource &resource, bool withLimits) {
	Resource stored;
	if (getStored(resource, stored) && readResource(stored, withLimits)) {
		store(stored);
	}
}

void readState(int slotIndex, bool withLimits, const std::function<void()> &betweenResources) {
	std::vector<Resource> resources;
	{
		std::lock_guard<std::mutex> lock(g_resourcesMutex);
		for (const auto &resource : g_resources) {
			if (resource.slotIndex == slotIndex) {
				resources.push_back(resource);
			}
		}
	}

	for (const auto &resource : resources) {
		{
			std::lock_guard<std::mutex> lock(g_moduleMutexes[slotIndex]);
			refreshResource(resource, withLimits);
		}
		betweenResources();
	}
}

////////////////////////////////////////////////////////////////////////////////
// Changing the resources in the modules

static int doSetInFunctionGenerator(const Resource &resource, bool inFunctionGenerator) {
	std::lock_guard<std::mutex> lock(g_moduleMutexes[resource.slotIndex]);

	Resource stored;
	if (!getStored(resource, stored)) {
		return SCPI_ERROR_HARDWARE_MISSING;
	}

	int err = ResourceScpi(stored).set("MODE", TRIGGER_MODE_MNEMONICS[inFunctionGenerator ? BB3_TRIGGER_MODE_FUNCGEN : BB3_TRIGGER_MODE_FIXED]);

	// what the module took, on error too
	refreshResource(resource, true);

	return err;
}

static int doSetWaveform(const Resource &resource, bb3_waveform_shape_t waveform) {
	if ((int)waveform < 0 || (int)waveform >= NUM_WAVEFORMS) {
		return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
	}

	std::lock_guard<std::mutex> lock(g_moduleMutexes[resource.slotIndex]);

	Resource stored;
	if (!getStored(resource, stored)) {
		return SCPI_ERROR_HARDWARE_MISSING;
	}

	int err = ResourceScpi(stored).set("FUNC:SHAP", WAVEFORM_MNEMONICS[waveform]);

	refreshResource(resource, true);

	return err;
}

static int doSetParameters(const Resource &resource) {
	std::lock_guard<std::mutex> lock(g_moduleMutexes[resource.slotIndex]);

	Resource stored;
	if (!getStored(resource, stored)) {
		return SCPI_ERROR_HARDWARE_MISSING;
	}

	ResourceScpi scpi(stored);

	int err = 0;

	if (resource.frequency != stored.frequency) {
		err = scpi.setParameter(PARAMETER_FREQUENCY, resource.frequency);
	}
	if (!err && resource.phaseShift != stored.phaseShift) {
		err = scpi.setParameter(PARAMETER_PHASE_SHIFT, resource.phaseShift);
	}
	if (!err && resource.dutyCycle != stored.dutyCycle) {
		err = scpi.setParameter(PARAMETER_DUTY, resource.dutyCycle);
	}

	if (!err && stored.type != RESOURCE_TYPE_DIGITAL) {
		bool setAmplitude = resource.amplitude != stored.amplitude;
		// no offset in DC
		bool setOffset = stored.waveform != BB3_WAVEFORM_DC && resource.offset != stored.offset;
		// the waveform stays within the limits on the way: a smaller
		// amplitude first, a larger one after the offset
		if (resource.amplitude < stored.amplitude) {
			if (setAmplitude) {
				err = scpi.setParameter(PARAMETER_AMPLITUDE, resource.amplitude);
			}
			if (!err && setOffset) {
				err = scpi.setParameter(PARAMETER_OFFSET, resource.offset);
			}
		} else {
			if (setOffset) {
				err = scpi.setParameter(PARAMETER_OFFSET, resource.offset);
			}
			if (!err && setAmplitude) {
				err = scpi.setParameter(PARAMETER_AMPLITUDE, resource.amplitude);
			}
		}
	}

	refreshResource(resource, true);

	return err;
}

static int doSetActiveType(const Resource &resource, ResourceType activeType) {
	std::lock_guard<std::mutex> lock(g_moduleMutexes[resource.slotIndex]);

	int err = ScpiClient(resource.getChannelAddress()).command("SOUR:FUNC", { SOURCE_FUNCTIONS[activeType] });

	refreshResource(resource, true);

	return err;
}

// The same resource (type and index) of the other power channels of the
// tracking group of the channel of the resource (tracking.h), with the values
// of the resource: a change goes to all of them.
static std::vector<Resource> getTrackingGroupResources(const Resource &resource) {
	std::vector<Resource> resources;
	if (resource.type == RESOURCE_TYPE_DIGITAL) {
		return resources;
	}
	int powerChannelIndex = power_channels::getPowerChannelIndex(resource.getChannelAddress());
	if (!tracking::isTracked(powerChannelIndex)) {
		return resources;
	}
	std::lock_guard<std::mutex> lock(g_resourcesMutex);
	for (const auto &stored : g_resources) {
		int otherPowerChannelIndex = power_channels::getPowerChannelIndex(stored.getChannelAddress());
		if (otherPowerChannelIndex != powerChannelIndex && tracking::isTracked(otherPowerChannelIndex) && stored.type == resource.type && stored.resourceIndex == resource.resourceIndex) {
			Resource other = resource;
			other.slotIndex = stored.slotIndex;
			other.channelIndex = stored.channelIndex;
			resources.push_back(other);
		}
	}
	return resources;
}

// Calls the change for the resource, then for its tracking group if that
// worked (the others even if one fails), the first error
template <typename Change>
static int changeWithTrackingGroup(const Resource &resource, Change change) {
	int err = change(resource);
	if (err) {
		return err;
	}
	for (const auto &other : getTrackingGroupResources(resource)) {
		int otherErr = change(other);
		if (!err) {
			err = otherErr;
		}
	}
	return err;
}

// The new frequency and amplitude of the resource are in the range of every
// resource of its tracking group (they can be of different module types),
// checked before anything is changed, as bb3/scpi/dispatch.cpp does for the
// SCPI commands. 0 or SCPI_ERROR_DATA_OUT_OF_RANGE.
static int checkTrackingGroupRange(const Resource &resource) {
	std::vector<Resource> group = getTrackingGroupResources(resource);
	if (group.empty()) {
		return 0;
	}

	Resource current;
	if (!getStored(resource, current)) {
		return 0;
	}
	bool checkFrequency = resource.frequency != current.frequency;
	bool checkAmplitude = resource.type != RESOURCE_TYPE_DIGITAL && resource.amplitude != current.amplitude;

	group.push_back(resource);
	for (const auto &member : group) {
		Resource stored;
		if (!getStored(member, stored)) {
			continue;
		}
		if (checkFrequency && (resource.frequency < stored.frequencyMin * (1 - 1E-6f) || resource.frequency > stored.frequencyMax * (1 + 1E-6f))) {
			return SCPI_ERROR_DATA_OUT_OF_RANGE;
		}
		float tolerance = 1E-6f * (fabsf(stored.amplitudeMax) > 1 ? fabsf(stored.amplitudeMax) : 1);
		if (checkAmplitude && (resource.amplitude < stored.amplitudeMin - tolerance || resource.amplitude > stored.amplitudeMax + tolerance)) {
			return SCPI_ERROR_DATA_OUT_OF_RANGE;
		}
	}
	return 0;
}

int setInFunctionGenerator(const Resource &resource, bool inFunctionGenerator) {
	return changeWithTrackingGroup(resource, [&](const Resource &r) { return doSetInFunctionGenerator(r, inFunctionGenerator); });
}

int setWaveform(const Resource &resource, bb3_waveform_shape_t waveform) {
	return changeWithTrackingGroup(resource, [&](const Resource &r) { return doSetWaveform(r, waveform); });
}

int setParameters(const Resource &resource) {
	int err = checkTrackingGroupRange(resource);
	if (err) {
		return err;
	}
	return changeWithTrackingGroup(resource, [&](const Resource &r) { return doSetParameters(r); });
}

int setActiveType(const Resource &resource, ResourceType activeType) {
	return changeWithTrackingGroup(resource, [&](const Resource &r) { return doSetActiveType(r, activeType); });
}

////////////////////////////////////////////////////////////////////////////////

static bool g_active;

bool isActive() {
	return g_active;
}

void executionStart() {
	if (getNumFuncgenResources() > 0) {
		g_active = true;
	}
}

void abort() {
	g_active = false;
}

} // namespace function_generator
} // namespace eez
