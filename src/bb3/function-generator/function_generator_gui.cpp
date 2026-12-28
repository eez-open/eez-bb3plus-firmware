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

// The pages of the function generator, the modules are in
// function_generator.cpp.
//
// The function generator page lists the funcgen resources (the resources in
// the function generator). One item of the list is the current item: the page
// shows and edits the parameters of its resource, and the preview draws it on
// top. The select channels page lists all the resources with a check box, the
// module, the kind and the limits of each one; Set puts the checked resources
// in the function generator and takes the others out.

#include <eez/conf-internal.h>

#include <memory.h>
#include <float.h>
#include <math.h>

#include <string>

#include <bb3-protocol.h>
#include <bb3-waveform.h>

#include <bb3/coupling/coupling.h>
#include <bb3/function-generator/function_generator.h>
#include <bb3/labels-and-colors/labels-and-colors.h>

#include <bb3/module/module.h>
#include <bb3/module/module-channel.h>
#include <bb3/hmi.h>
#include <eez/core/util.h>
#include <bb3/system.h>
#include <eez/gui/gui.h>
#include <bb3/firmware.h>
#include <bb3/power_channels.h>
#include <bb3/profile.h>
#include <bb3/trigger.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/edit_mode.h>
#include <bb3/gui/settings_page.h>

#include <bb3/scpi/scpi.h>

#include <bb3/gui/document.h>
#include <bb3/gui/icon_fonts.h>

using namespace eez::function_generator;
using namespace eez::gui;
using namespace eez::profile;

namespace eez {
namespace function_generator {

////////////////////////////////////////////////////////////////////////////////

// waveform (bb3_waveform_shape_t, without BB3_WAVEFORM_NONE), icon, name
#define WAVEFORMS(WAVEFORM) \
	WAVEFORM(BB3_WAVEFORM_DC, "\u00c9", "DC") \
	WAVEFORM(BB3_WAVEFORM_SINE, "\u00c3", "Sine") \
	WAVEFORM(BB3_WAVEFORM_HALF_RECTIFIED, "\u00ca", "Half rectified") \
	WAVEFORM(BB3_WAVEFORM_FULL_RECTIFIED, "\u00cb", "Full rectified") \
	WAVEFORM(BB3_WAVEFORM_TRIANGLE, "\u00c4", "Triangle") \
	WAVEFORM(BB3_WAVEFORM_SQUARE, "\u00c5", "Square") \
	WAVEFORM(BB3_WAVEFORM_PULSE, "\u00c6", "Pulse") \
	WAVEFORM(BB3_WAVEFORM_SAWTOOTH, "\u00c7", "Sawtooth") \
	WAVEFORM(BB3_WAVEFORM_ARBITRARY, "\u00c8", "Arbitrary")

// The label of a waveform is its icon and its name, the icon from
// Icons_WaveformM (the waveform dropdowns and their lists).
struct WaveformLabel {
	bb3_waveform_shape_t waveform;
	const char *label;
};

#define WAVEFORM_LABEL(waveform, icon, name) { waveform, FONT_TAG_ICONS_WAVEFORM_M icon FONT_TAG_END " " name },

static const WaveformLabel WAVEFORM_LABELS[] = {
	WAVEFORMS(WAVEFORM_LABEL)
};

static const int NUM_WAVEFORMS = (int)(sizeof(WAVEFORM_LABELS) / sizeof(WAVEFORM_LABELS[0]));

////////////////////////////////////////////////////////////////////////////////

static FunctionGeneratorOptions g_options = {
	1, /* isFreq */
	1, /* isAmpl */
};

static const float PREVIEW_PERIOD_MAX = 100.0f;
static const float PREVIEW_PERIOD_MIN = 0.000001f;
static const float PREVIEW_PERIOD_DEF = 0.2f;
static float g_previewPeriod = PREVIEW_PERIOD_DEF;


////////////////////////////////////////////////////////////////////////////////
// The waveforms and their rules are the ones of the modules (bb3_waveform_...
// in bb3-waveform.h), so the preview shows what the module outputs once the
// trigger starts.

static bb3_waveform_params_t getWaveformParams(const Resource &resource) {
	bb3_waveform_params_t params;
	params.waveform = resource.waveform;
	params.frequency = resource.frequency;
	params.phase_shift = resource.phaseShift;
	params.amplitude = resource.amplitude;
	params.offset = resource.offset;
	params.duty = resource.dutyCycle;
	return params;
}

// The minimum or the maximum edited instead of the amplitude and the offset
// (g_options.isAmpl is 0)
static void getMinMax(const Resource &resource, float &min, float &max) {
	auto params = getWaveformParams(resource);
	bb3_waveform_get_range(&params, &min, &max);
}

static void setMinMax(Resource &resource, float min, float max) {
	auto params = getWaveformParams(resource);
	bb3_waveform_set_range(&params, min, max);
	resource.amplitude = params.amplitude;
	resource.offset = params.offset;
}

// The waveform goes from offset + amplitude * low to offset + amplitude * high,
// for the limits of the amplitude and the offset
static void getRangeFactors(const Resource &resource, float &low, float &high) {
	auto params = getWaveformParams(resource);
	params.amplitude = 1.0f;
	params.offset = 0;
	bb3_waveform_get_range(&params, &low, &high);
}

////////////////////////////////////////////////////////////////////////////////

static const char *getResourceLabel(const Resource &resource) {
	static char g_label[20];

	auto channelAddress = resource.getChannelAddress();
	int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);

	if (powerChannelIndex != -1) {
		// e.g. "Ch1 U"
		snprintf(g_label, sizeof(g_label), "%s %s", labels_and_colors::getChannelLabelOrDefault(channelAddress), resource.label);
	} else if (resource.type == RESOURCE_TYPE_DIGITAL) {
		int pin = resource.resourceIndex + 1;
		const char *label = "";
		if (labels_and_colors::getChannelPinLabel(channelAddress, pin, label)) {
			// a channel with one output and without pins, e.g. a switch
			label = labels_and_colors::getChannelLabelOrDefault(channelAddress);
		} else if (!*label) {
			label = labels_and_colors::getChannelPinDefaultLabel(channelAddress, pin);
		}
		snprintf(g_label, sizeof(g_label), "%s", label);
	} else {
		snprintf(g_label, sizeof(g_label), "%s", labels_and_colors::getChannelLabelOrDefault(channelAddress));
	}

	return g_label;
}

// The module of the resource with its slot, e.g. "MIO168+ #2", after the label
// of the slot if it has one: "Sensors (MIO168+ #2)". A coupled channel belongs
// to two modules, the second one only with its slot: "DCP405+ #1 + #2".
static std::string getResourceModule(const Resource &resource) {
	std::string module = labels_and_colors::getSlotDefaultLabel(resource.slotIndex);
	const char *label = labels_and_colors::getSlotLabel(resource.slotIndex);
	if (*label) {
		module = std::string(label) + " (" + module + ")";
	}
	int partnerSlotIndex = coupling::getPartnerSlot(resource.slotIndex);
	if (partnerSlotIndex != -1) {
		module += " + #" + std::to_string(partnerSlotIndex + 1);
	}
	return module;
}

// a digital resource that is a switch (a relay channel), not an output pin
static bool isSwitch(const Resource &resource) {
	auto module = modules::getModule(resource.slotIndex);
	auto channel = module ? module->getChannel(resource.channelIndex) : nullptr;
	return channel && channel->channelType == BB3_CHANNEL_TYPE_RELAY;
}

static const char *getResourceKind(const Resource &resource) {
	switch (resource.type) {
	case RESOURCE_TYPE_U: return "Voltage";
	case RESOURCE_TYPE_I: return "Current";
	case RESOURCE_TYPE_U_AND_I: return "Voltage or current";
	default: return isSwitch(resource) ? "Switch" : "Digital output";
	}
}

// The limits are 0 until they are read from the module.
static bool hasLimits(const Resource &resource) {
	return resource.frequencyMax > 0;
}

// The values the waveform can have, in the active type: "-10 to 10 V",
// "0 to 24 mA", or the two levels of a digital resource. Empty if not known yet.
static std::string getResourceRange(const Resource &resource) {
	if (!hasLimits(resource)) {
		return "";
	}
	if (resource.type == RESOURCE_TYPE_DIGITAL) {
		return isSwitch(resource) ? "Off / on" : "Low / high";
	}
	// both limits in the unit of the larger one
	Unit unit = findDerivedUnit(
		MAX(fabsf(resource.amplitudeMin), fabsf(resource.amplitudeMax)),
		resource.activeType == RESOURCE_TYPE_I ? UNIT_AMPER : UNIT_VOLT
	);
	float factor = getUnitFactor(unit);
	char text[48];
	snprintf(text, sizeof(text), "%g to %g %s", resource.amplitudeMin / factor, resource.amplitudeMax / factor, getUnitName(unit));
	return text;
}

// "Up to 200 Hz", empty if not known yet
static std::string getResourceMaxFrequency(const Resource &resource) {
	if (!hasLimits(resource)) {
		return "";
	}
	char text[32];
	Value(resource.frequencyMax, UNIT_HERTZ).toText(text, sizeof(text));
	return std::string("Up to ") + text;
}

static void showError(int err) {
	if (err) {
		scpiErrorMessage(err);
	}
}

// with the channel of the resource if it is a power channel ("Ch2: Fault
// detected"), when the error can be of any of several resources
static void showError(int err, const Resource &resource) {
	if (err) {
		scpiErrorMessage(err, power_channels::getPowerChannelIndex(resource.getChannelAddress()));
	}
}

// The color of the channel of the resource. COLOR_ID_CHANNEL1 is the color of
// the selected slot and channel (transformColorHook in app_context.cpp), so the
// channel of the resource is selected while the color is read.
static display::Color getResourceColor(const Resource &resource) {
	auto savedSlotIndex = hmi::g_selectedSlotIndex;
	auto savedChannelIndex = hmi::g_selectedChannelIndex;
	hmi::g_selectedSlotIndex = resource.slotIndex;
	hmi::g_selectedChannelIndex = resource.channelIndex;

	auto color = display::getColorFromIndex(COLOR_ID_CHANNEL1);

	hmi::g_selectedSlotIndex = savedSlotIndex;
	hmi::g_selectedChannelIndex = savedChannelIndex;

	return color;
}

// The gap between two digital lanes, a part of the preview height (4 of the 118
// pixels of the BB3 preview).
static const float DIGITAL_LANE_GAP = 4.0f / 118.0f;

// The digital resources are drawn from 0 to 1, each in a lane of its own, the
// first one at the top. Returns the resource with the amplitude and the offset
// of its lane.
static Resource getDigitalLaneResource(const Resource &resource, int laneIndex, int numLanes) {
	Resource lane = resource;

	lane.offset = ((numLanes - laneIndex - 1) + 0.5f) / numLanes;
	lane.amplitude = 1.0f / numLanes - DIGITAL_LANE_GAP;

	if (resource.waveform == BB3_WAVEFORM_DC) {
		// the level, low or high, at the bottom or the top of the lane
		if (resource.amplitude == 0) {
			lane.amplitude = lane.offset - lane.amplitude / 2.0f;
		} else {
			lane.amplitude = lane.offset + lane.amplitude / 2.0f;
		}
		lane.offset = 0;
	}

	return lane;
}

class FunctionGeneratorPage : public SetPage {
public:
    static const int ITEMS_PER_PAGE = 4;

	// No slot is selected on this page. The app context selects the slot of the
	// page that is shown next (DeviceAppContext::setPageContext).
	void pageAlloc() override {
		hmi::selectSlot(-1);
	}

	// every change goes to the module at once
	void set() override {
		popPage();
	}

	void refresh() {
		m_version++;
	}

	static void drawStatic(const WidgetCursor &widgetCursor);

	void draw(const WidgetCursor &widgetCursor) {
		const Widget *widget = widgetCursor.widget;
		const Style* style = getStyle(widget->style);
		drawRectangle(widgetCursor.x, widgetCursor.y, widgetCursor.w, widgetCursor.h, style);

		Resource resources[MAX_NUM_FUNCGEN_RESOURCES];
		int numResources = 0;
		while (numResources < MAX_NUM_FUNCGEN_RESOURCES && getFuncgenResource(numResources, resources[numResources])) {
			numResources++;
		}
		if (m_currentItem >= numResources) {
			return;
		}

		int D;
		if (numResources <= 2) {
			D = 20;
		} else if (numResources <= 4) {
			D = 10;
		} else {
			D = 5;
		}

		float minU = FLT_MAX;
		float maxU = -FLT_MAX;

		float minI = FLT_MAX;
		float maxI = -FLT_MAX;

		// the lane of each digital resource, in the order of the list
		int laneIndexes[MAX_NUM_FUNCGEN_RESOURCES];
		int numDigital = 0;

		for (int i = 0; i < numResources; i++) {
			auto &resource = resources[i];

			if (resource.activeType == RESOURCE_TYPE_DIGITAL) {
				laneIndexes[i] = numDigital++;
			} else {
				float lower = resource.amplitudeMin;
				float upper = resource.amplitudeMax;

				if (resource.activeType == RESOURCE_TYPE_U) {
					if (lower < minU) {
						minU = lower;
					}
					if (upper > maxU) {
						maxU = upper;
					}
				} else {
					if (lower < minI) {
						minI = lower;
					}
					if (upper > maxI) {
						maxI = upper;
					}
				}
			}
		}

		float dU = maxU - minU;
		if (dU == 0) {
			dU = 1.0f;
		}
		minU = minU - dU * 0.05f;
		maxU = maxU + dU * 0.05f;

		float dI = maxI - minI;
		if (dI == 0) {
			dI = 1.0f;
		}
		minI = minI - dI * 0.05f;
		maxI = maxI + dI * 0.05f;

		auto drawResource = [&](int i) {
			auto &resource = resources[i];
			auto color = getResourceColor(resource);
			bool isCurrentItem = i == m_currentItem;

			if (resource.activeType == RESOURCE_TYPE_DIGITAL) {
				auto lane = getDigitalLaneResource(resource, laneIndexes[i], numDigital);
				drawWaveform(widgetCursor, lane, color, g_previewPeriod, 0, 1.0f, D);
				if (isCurrentItem) {
					// two pixels thick, with the label
					drawWaveform(widgetCursor, lane, color, g_previewPeriod, 0, 1.0f, D, 1, true);
				}
			} else {
				float min = resource.activeType == RESOURCE_TYPE_U ? minU : minI;
				float max = resource.activeType == RESOURCE_TYPE_U ? maxU : maxI;
				drawWaveform(widgetCursor, resource, color, g_previewPeriod, min, max, D);
				if (isCurrentItem) {
					drawWaveform(widgetCursor, resource, color, g_previewPeriod, min, max, D, 1, true);
				}
			}
		};

		// the current item last, on top of the others
		for (int i = 0; i < numResources; i++) {
			if (i != m_currentItem) {
				drawResource(i);
			}
		}
		drawResource(m_currentItem);
	}

	static void drawWaveform(const WidgetCursor &widgetCursor, const Resource &resource, display::Color color, float T, float min, float max, int D, int yOffset = 0, bool withLabel = false) {
		const Widget *widget = widgetCursor.widget;
		const Style* style = getStyle(widget->style);
		font::Font font = styleGetFont(style);
		int textHeight = font.getHeight();

		float lower = resource.amplitudeMin;
		float upper = resource.amplitudeMax;

		display::setColorByValue(color);

		// the waveform of the module, with D samples in each column, the first
		// one at the trigger start
		auto params = getWaveformParams(resource);
		bb3_waveform_t waveform;
		bb3_waveform_init(&waveform, &params, widgetCursor.w * D / T);

		float ytMin, ytMax;
		bb3_waveform_get_range(&params, &ytMin, &ytMax);

		// a period or more in a column: the whole range
		bool wholeRange = resource.waveform != BB3_WAVEFORM_DC && resource.frequency * T / widgetCursor.w >= 1.0f;

		float range = max - min;

		int xLeft = widgetCursor.x;
		int yBottom = widgetCursor.y + widgetCursor.h - 1;

		int yPrev1 = 0;
		int yPrev2 = 0;

		for (int xOffset = 0; xOffset < widgetCursor.w; xOffset++) {
			float yt1 = ytMax;
			float yt2 = ytMin;

			if (!wholeRange) {
				for (int i = 0; i < D; i++) {
					float yt = bb3_waveform_get_value(&waveform, (uint32_t)(xOffset * D + i));
					if (yt < lower) {
						yt = lower;
					} else if (yt > upper) {
						yt = upper;
					}

					if (yt < yt1) {
						yt1 = yt;
					}
					if (yt > yt2) {
						yt2 = yt;
					}
				}
			}

			int xNext = xLeft + xOffset;

			int yNext1 = yBottom - roundf((yt1 - min) / range * widgetCursor.h) - yOffset;
			int yNext2 = yBottom - roundf((yt2 - min) / range * widgetCursor.h) - yOffset;

			if (yNext1 > yNext2) {
				auto temp = yNext2;
				yNext2 = yNext1;
				yNext1 = temp;
			}

			if (xOffset > 0) {
				if (yPrev2 < yNext1) {
					yNext1 = yPrev2;
				} else if (yPrev1 > yNext2) {
					yNext2 = yPrev1;
				}
			}

			if (abs(yNext2 - yNext1) <= 1) {
				display::drawPixel(xNext, yNext1);
			} else {
				if (yNext1 < yNext2) {
					display::drawVLine(xNext, yNext1, yNext2 - yNext1 - 1);
				} else {
					display::drawVLine(xNext, yNext2, yNext1 - yNext2 - 1);
				}
			}

			yPrev1 = yNext1;
			yPrev2 = yNext2;
		}

		if (withLabel) {
			const char *label = getResourceLabel(resource);
			int textWidth = display::measureStr(label, -1, font, 0);

			int yText = yBottom - roundf(((ytMin + ytMax) / 2 - min) / range * widgetCursor.h) - yOffset;

			int x1 = xLeft + widgetCursor.w - textWidth;
			int y1 = yText - textHeight > widgetCursor.y ? yText - textHeight : yText;
			int x2 = x1 + textWidth - 1;
			int y2 = y1 + textHeight - 1;

			display::setColor(style->backgroundColor);
			display::fillRect(x1, y1, x2, y2);

			display::setColorByValue(color);
			display::drawStr(label, -1,
				x1, y1,
				widgetCursor.x, widgetCursor.y, widgetCursor.x + widgetCursor.w - 1, widgetCursor.y + widgetCursor.h - 1,
				font, -1
			);
		}
	}

	int getScrollPosition() {
		return m_scrollPosition;
	}

	void setScrollPosition(int scrollPosition) {
		int numResources = getNumFuncgenResources();
		if (numResources <= ITEMS_PER_PAGE) {
			return;
		}

		if (scrollPosition < 0) {
			scrollPosition = 0;
		} else if (scrollPosition > numResources - ITEMS_PER_PAGE) {
			scrollPosition = numResources - ITEMS_PER_PAGE;
		}
		
		if (scrollPosition != m_scrollPosition) {
			m_scrollPosition = scrollPosition;
			//refreshScreen();
		}
	}

	int getRefreshState() {
		return m_version + getStateVersion();
	}

	// the index of the current item in the funcgen resources
	int m_currentItem;
	uint32_t m_version;

private:
	int m_scrollPosition;
};

static FunctionGeneratorPage g_functionGeneratorPage;
eez::gui::SetPage *g_pFunctionGeneratorPage = &g_functionGeneratorPage;

void FunctionGeneratorPage::drawStatic(const WidgetCursor &widgetCursor) {
	g_functionGeneratorPage.draw(widgetCursor);
}

////////////////////////////////////////////////////////////////////////////////

class FunctionGeneratorSelectChannelsPage : public SettingsPage {
public:
    static const int ITEMS_PER_PAGE = 7;

    void readSettings() override {
		m_checkedResourcesOrig = 0;
		Resource resource;
		for (int i = 0; getResource(i, resource); i++) {
			if (isInFunctionGenerator(resource)) {
				m_checkedResourcesOrig |= (uint64_t)1 << i;
			}
		}
		m_checkedResources = m_checkedResourcesOrig;
	}

    int getDirty() override {
		return m_checkedResources != m_checkedResourcesOrig;
	}

	void apply() {
		// out of the function generator first
		bool triggerAborted = false;
		apply(false, triggerAborted);
		apply(true, triggerAborted);

		g_functionGeneratorPage.m_currentItem = 0;
		g_functionGeneratorPage.setScrollPosition(0);
		g_functionGeneratorPage.refresh();
	}

    void set() override {
		popPage();
		apply();
	}

	int getNumCheckedResources() {
		int numChecked = 0;
		for (int i = 0; i < getNumResources(); i++) {
			if (m_checkedResources & ((uint64_t)1 << i)) {
				numChecked++;
			}
		}
		return numChecked;
	}

	int getScrollPosition() {
		return m_scrollPosition;
	}

	void setScrollPosition(int scrollPosition) {
		if (getNumResources() <= ITEMS_PER_PAGE) {
			return;
		}

		if (scrollPosition < 0) {
			scrollPosition = 0;
		} else if (scrollPosition > getNumResources() - ITEMS_PER_PAGE) {
			scrollPosition = getNumResources() - ITEMS_PER_PAGE;
		}
		
		if (scrollPosition != m_scrollPosition) {
			m_scrollPosition = scrollPosition;
			refreshScreen();
		}
	}

	// a bit for each resource, by the index in getResource
	uint64_t m_checkedResources;

private:
	uint64_t m_checkedResourcesOrig;
	int m_scrollPosition;

	// The checked resources not in the function generator go in it
	// (inFunctionGenerator true), or the unchecked ones in it go out of it
	// (false).
	void apply(bool inFunctionGenerator, bool &triggerAborted) {
		Resource resource;
		for (int i = 0; getResource(i, resource); i++) {
			bool checked = (m_checkedResources & ((uint64_t)1 << i)) != 0;
			if (checked != inFunctionGenerator || checked == isInFunctionGenerator(resource)) {
				continue;
			}

			if (!triggerAborted) {
				triggerAborted = true;
				trigger::abort();
			}

			showError(setInFunctionGenerator(resource, inFunctionGenerator), resource);
		}
	}
};

static FunctionGeneratorSelectChannelsPage g_functionGeneratorSelectChannelsPage;
eez::gui::SetPage *g_pFunctionGeneratorSelectChannelsPage = &g_functionGeneratorSelectChannelsPage;

////////////////////////////////////////////////////////////////////////////////
// The options of the pages, the modules keep the resources (the persistent
// fields of the module profile)

void resetProfileParameters(profile::Parameters &profileParams) {
	profileParams.functionGeneratorParameters.options.isAmpl = 1;
	profileParams.functionGeneratorParameters.options.isFreq = 1;
	profileParams.functionGeneratorParameters.previewPeriod = PREVIEW_PERIOD_DEF;
}

void getProfileParameters(profile::Parameters &profileParams) {
	profileParams.functionGeneratorParameters.options = g_options;
	profileParams.functionGeneratorParameters.previewPeriod = g_previewPeriod;
}

void setProfileParameters(const profile::Parameters &profileParams) {
	g_options = profileParams.functionGeneratorParameters.options;
	g_previewPeriod = profileParams.functionGeneratorParameters.previewPeriod;
}

bool writeProfileProperties(profile::WriteContext &ctx, const profile::Parameters &profileParams) {
	ctx.group("funcgen_options");
	WRITE_PROPERTY("isFreq", profileParams.functionGeneratorParameters.options.isFreq);
	WRITE_PROPERTY("isAmpl", profileParams.functionGeneratorParameters.options.isAmpl);
	WRITE_PROPERTY("previewPeriod", profileParams.functionGeneratorParameters.previewPeriod);

	return true;
}

bool readProfileProperties(profile::ReadContext &ctx, profile::Parameters &profileParams) {
	if (ctx.matchGroup("funcgen_options")) {
		READ_FLAG("isFreq", profileParams.functionGeneratorParameters.options.isFreq);
		READ_FLAG("isAmpl", profileParams.functionGeneratorParameters.options.isAmpl);
		READ_PROPERTY("previewPeriod", profileParams.functionGeneratorParameters.previewPeriod);
	}

	return false;
}

void reset() {
	g_options.isFreq = 1;
	g_options.isAmpl = 1;
	g_previewPeriod = PREVIEW_PERIOD_DEF;
}

void tick() {
	static uint32_t version;
	uint32_t stateVersion = getStateVersion();
	if (stateVersion != version) {
		version = stateVersion;
		gui::refreshScreen();
	}
}

} // namespace function_generator
} // namespace eez

////////////////////////////////////////////////////////////////////////////////

namespace eez {
namespace gui {

void action_show_sys_settings_function_generator() {
	pushPage(PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR);
}

// The resource of the list item: on the function generator page the list has
// the funcgen resources, on the select channels page all the resources.
static bool getItemResource(int cursor, Resource &resource) {
	if (getActivePageId() == PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR) {
		return getFuncgenResource(cursor, resource);
	}
	return getResource(cursor, resource);
}

// the resource of the current item of the function generator page
static bool getCurrentItemResource(Resource &resource) {
	return getFuncgenResource(g_functionGeneratorPage.m_currentItem, resource);
}

// the function generator page with the resource of the first channel of the
// selected slot as the current item (e.g. from the trigger settings of a
// module)
void action_show_sys_settings_function_generator_select_channel() {
	// before the page deselects the slot
	int slotIndex = hmi::g_selectedSlotIndex;

	pushPage(PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR);

	Resource resource;
	for (int i = 0; getFuncgenResource(i, resource); i++) {
		if (resource.slotIndex == slotIndex && resource.channelIndex == 0) {
			g_functionGeneratorPage.m_currentItem = i;

			if (i >= FunctionGeneratorPage::ITEMS_PER_PAGE) {
				g_functionGeneratorPage.setScrollPosition(i - FunctionGeneratorPage::ITEMS_PER_PAGE + 1);
			}

			break;
		}
	}
}

static void selectItemChannel(int cursor, Value &value) {
	Resource resource;
	if (getItemResource(cursor, resource)) {
		// the slot and the channel for deselectItemChannel
		value.type = VALUE_TYPE_UINT32;
		value.pairOfUint16Value.first = resource.slotIndex;
		value.pairOfUint16Value.second = resource.channelIndex;

		hmi::g_selectedSlotIndex = resource.slotIndex;
		hmi::g_selectedChannelIndex = resource.channelIndex;
	}
}

static void deselectItemChannel(Value &value) {
	if (value.getType() == VALUE_TYPE_UINT32) {
		hmi::g_selectedSlotIndex = value.pairOfUint16Value.first;
		hmi::g_selectedChannelIndex = value.pairOfUint16Value.second;
	}
}

void data_function_generator_channels(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (getActivePageId() == PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR) {
		if (operation == DATA_OPERATION_COUNT) {
			value = getNumFuncgenResources();
		}  else if (operation == DATA_OPERATION_SELECT) {
			selectItemChannel(cursor, value);
		} else if (operation == DATA_OPERATION_DESELECT) {
			deselectItemChannel(value);
		} else if (operation == DATA_OPERATION_SCROLL_GET_SIZE) {
			value = Value(getNumFuncgenResources(), VALUE_TYPE_UINT32);
		} else if (operation == DATA_OPERATION_SCROLL_GET_POSITION) {
			value = Value(g_functionGeneratorPage.getScrollPosition(), VALUE_TYPE_UINT32);
		} else if (operation == DATA_OPERATION_SCROLL_SET_POSITION) {
			g_functionGeneratorPage.setScrollPosition((int)value.getUInt32());
		} else if (operation == DATA_OPERATION_SCROLL_GET_POSITION_INCREMENT) {
			value = 1;
		} else if (operation == DATA_OPERATION_SCROLL_GET_PAGE_SIZE) {
			value = FunctionGeneratorPage::ITEMS_PER_PAGE;
		}
		// scrollbar encoder support
		else if (operation == DATA_OPERATION_GET) {
			value = Value(1.0f * g_functionGeneratorPage.getScrollPosition(), UNIT_NONE);
		} else if (operation == DATA_OPERATION_GET_MIN) {
			value = Value(0, UNIT_NONE);
		} else if (operation == DATA_OPERATION_GET_MAX) {
			value = Value(1.0f * (getNumFuncgenResources() - FunctionGeneratorPage::ITEMS_PER_PAGE), UNIT_NONE);
		} else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
			auto stepValues = getStepValues(value);

			static float values[] = { 1.0f, 1.0f * FunctionGeneratorPage::ITEMS_PER_PAGE, 2.0f * FunctionGeneratorPage::ITEMS_PER_PAGE, 5.0f * FunctionGeneratorPage::ITEMS_PER_PAGE, 10.0f * FunctionGeneratorPage::ITEMS_PER_PAGE };

			stepValues->values = values;
			stepValues->count = sizeof(values) / sizeof(float);
			stepValues->unit = UNIT_NONE;

			stepValues->encoderSettings.accelerationEnabled = true;
			stepValues->encoderSettings.range = 10.0f * FunctionGeneratorPage::ITEMS_PER_PAGE;
			stepValues->encoderSettings.step = 1.0f;
			stepValues->encoderSettings.mode = edit_mode_step::g_scrollBarEncoderMode;

			value = 1;
		} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
			gui::edit_mode_step::g_scrollBarEncoderMode = (EncoderMode)value.getInt();
		} else if (operation == DATA_OPERATION_SET) {
			g_functionGeneratorPage.setScrollPosition((uint32_t)value.getFloat());
		}
	} else if (getActivePageId() == PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNELS) {
		if (operation == DATA_OPERATION_COUNT) {
			value = getNumResources();
		}  else if (operation == DATA_OPERATION_SELECT) {
			selectItemChannel(cursor, value);
		} else if (operation == DATA_OPERATION_DESELECT) {
			deselectItemChannel(value);
		} else if (operation == DATA_OPERATION_SCROLL_GET_SIZE) {
			value = Value(getNumResources(), VALUE_TYPE_UINT32);
		} else if (operation == DATA_OPERATION_SCROLL_GET_POSITION) {
			value = Value(g_functionGeneratorSelectChannelsPage.getScrollPosition(), VALUE_TYPE_UINT32);
		} else if (operation == DATA_OPERATION_SCROLL_SET_POSITION) {
			g_functionGeneratorSelectChannelsPage.setScrollPosition((int)value.getUInt32());
		} else if (operation == DATA_OPERATION_SCROLL_GET_POSITION_INCREMENT) {
			value = 1;
		} else if (operation == DATA_OPERATION_SCROLL_GET_PAGE_SIZE) {
			value = FunctionGeneratorSelectChannelsPage::ITEMS_PER_PAGE;
		}
	}
}

void data_function_generator_canvas(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = Value((void *)FunctionGeneratorPage::drawStatic, VALUE_TYPE_POINTER);
	} else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
		value = g_functionGeneratorPage.getRefreshState();
	} 
}

void data_function_generator_channel(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		if (getItemResource(widgetCursor.cursor, resource)) {
			// "<slot number><channel number, 2 digits>", e.g. 101
			static char text[16];
			snprintf(text, sizeof(text), "%d%02d", (int)resource.slotIndex + 1, (int)resource.channelIndex + 1);
			value = text;
		}
	}
}

// there is a current item
void data_function_generator_has_current_item(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (getActivePageId() == PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR) {
		if (operation == DATA_OPERATION_GET) {
			Resource resource;
			value = getCurrentItemResource(resource);
		}
	}
}

void data_function_generator_item_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		if (getItemResource(widgetCursor.cursor, resource)) {
			value = getResourceLabel(resource);
		}
	}
}

static Value makeText(const std::string &text, uint32_t id) {
	return Value::makeStringRef(text.c_str(), (int)text.length(), id);
}

void data_function_generator_item_module(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	Resource resource;
	if (operation == DATA_OPERATION_GET && getItemResource(widgetCursor.cursor, resource)) {
		value = makeText(getResourceModule(resource), 0x3f9c51a2);
	}
}

void data_function_generator_item_kind(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	Resource resource;
	if (operation == DATA_OPERATION_GET && getItemResource(widgetCursor.cursor, resource)) {
		value = getResourceKind(resource);
	}
}

void data_function_generator_item_range(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	Resource resource;
	if (operation == DATA_OPERATION_GET && getItemResource(widgetCursor.cursor, resource)) {
		value = makeText(getResourceRange(resource), 0x3f9c51a3);
	}
}

void data_function_generator_item_max_frequency(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	Resource resource;
	if (operation == DATA_OPERATION_GET && getItemResource(widgetCursor.cursor, resource)) {
		value = makeText(getResourceMaxFrequency(resource), 0x3f9c51a4);
	}
}

// the list item is the current item
void data_function_generator_item_is_current(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (operation == DATA_OPERATION_GET) {
		value = g_functionGeneratorPage.m_currentItem == cursor;
	}
}

// the touched list item becomes the current item
void action_function_generator_set_current_item() {
	g_functionGeneratorPage.m_currentItem = getFoundWidgetAtDown().cursor;
	g_functionGeneratorPage.refresh();
}

void data_function_generator_item_is_checked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (operation == DATA_OPERATION_GET) {
		value = g_functionGeneratorSelectChannelsPage.m_checkedResources & ((uint64_t)1 << cursor) ? 1 : 0;
	}
}

// no more resources can be checked: the check box of the list item is
// disabled (U and I of a power channel are checked together)
void data_function_generator_is_max_checked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		if (getResource(widgetCursor.cursor, resource)) {
			if (power_channels::isPowerChannel(resource.getChannelAddress())) {
				value = g_functionGeneratorSelectChannelsPage.getNumCheckedResources() >= MAX_NUM_FUNCGEN_RESOURCES - 1;
			} else {
				value = g_functionGeneratorSelectChannelsPage.getNumCheckedResources() == MAX_NUM_FUNCGEN_RESOURCES;
			}
		}
	}
}

// "<checked> of <max> selected", the number of the checked resources, of at
// most MAX_NUM_FUNCGEN_RESOURCES
void data_function_generator_num_checked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		static char text[32];
		snprintf(text, sizeof(text), "%d of %d selected", (int)g_functionGeneratorSelectChannelsPage.getNumCheckedResources(), (int)MIN(MAX_NUM_FUNCGEN_RESOURCES, getNumResources()));
		value = text;
	}
}

void action_function_generator_item_toggle_checked() {
	auto absoluteResourceIndex = getFoundWidgetAtDown().cursor;
	g_functionGeneratorSelectChannelsPage.m_checkedResources ^= (uint64_t)1 << absoluteResourceIndex;

	bool isChecked = g_functionGeneratorSelectChannelsPage.m_checkedResources & (uint64_t)1 << absoluteResourceIndex;

	// U and I of a power channel go together, if the channel has both
	Resource resource;
	if (getResource(absoluteResourceIndex, resource) && power_channels::isPowerChannel(resource.getChannelAddress())) {
		int otherIndex = resource.resourceIndex == 0 ? absoluteResourceIndex + 1 : absoluteResourceIndex - 1;

		Resource other;
		if (getResource(otherIndex, other) && other.slotIndex == resource.slotIndex && other.channelIndex == resource.channelIndex) {
			if (isChecked) {
				g_functionGeneratorSelectChannelsPage.m_checkedResources |= (uint64_t)1 << otherIndex;
			} else {
				g_functionGeneratorSelectChannelsPage.m_checkedResources &= ~((uint64_t)1 << otherIndex);
			}
		}
	}
}

// The waveforms of the resource: a digital resource has only those of two
// levels, no resource has an arbitrary waveform yet.
static bool isWaveformOfResource(const Resource &resource, bb3_waveform_shape_t waveform) {
	if (waveform == BB3_WAVEFORM_ARBITRARY) {
		return false;
	}
	if (resource.activeType == RESOURCE_TYPE_DIGITAL) {
		return waveform == BB3_WAVEFORM_DC || waveform == BB3_WAVEFORM_SQUARE || waveform == BB3_WAVEFORM_PULSE;
	}
	return true;
}

// the waveforms of the resource in the order of WAVEFORM_LABELS (the indexes
// into it), the options of its waveform dropdown
static int getWaveformsOfResource(const Resource &resource, int *waveformLabelIndexes) {
	int numWaveforms = 0;
	for (int i = 0; i < NUM_WAVEFORMS; i++) {
		if (isWaveformOfResource(resource, WAVEFORM_LABELS[i].waveform)) {
			waveformLabelIndexes[numWaveforms++] = i;
		}
	}
	return numWaveforms;
}

// the waveform dropdown of the current item: the index of its waveform in
// function_generator_waveforms (none for BB3_WAVEFORM_NONE)
void data_function_generator_waveform(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	Resource resource;
	if (!getCurrentItemResource(resource)) {
		return;
	}
	int waveformLabelIndexes[NUM_WAVEFORMS];
	int numWaveforms = getWaveformsOfResource(resource, waveformLabelIndexes);
	if (operation == DATA_OPERATION_GET) {
		value = -1;
		for (int i = 0; i < numWaveforms; i++) {
			if (WAVEFORM_LABELS[waveformLabelIndexes[i]].waveform == resource.waveform) {
				value = i;
			}
		}
	} else if (operation == DATA_OPERATION_SET) {
		int index = value.getInt();
		if (index >= 0 && index < numWaveforms) {
			auto waveform = WAVEFORM_LABELS[waveformLabelIndexes[index]].waveform;
			if (resource.waveform != waveform) {
				showError(function_generator::setWaveform(resource, waveform));
				g_functionGeneratorPage.refresh();
			}
		}
	}
}

// the labels of the waveforms of the current item, the options of its
// waveform dropdown
void data_function_generator_waveforms(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		if (getCurrentItemResource(resource)) {
			int waveformLabelIndexes[NUM_WAVEFORMS];
			int numWaveforms = getWaveformsOfResource(resource, waveformLabelIndexes);
			value = makeOptions(numWaveforms, [&](int i) { return Value(WAVEFORM_LABELS[waveformLabelIndexes[i]].label); });
		}
	}
}

// the changed parameters to the module
static void sendParameters(const Resource &resource) {
	showError(setParameters(resource));
	g_functionGeneratorPage.refresh();
}

// A resource with this or a higher maximum frequency has larger steps of the
// frequency and smaller ones of the period
static const float FAST_FREQUENCY = 50000.0f;

// The encoder step of a value with a range of many decades: the given digit of
// the value (1 is the first one), at least min
static float getDigitStep(float value, int digit, float min) {
	return value > 0 ? MAX(powf(10.0f, floorf(log10f(value) + 1E-4f) - (digit - 1)), min) : min;
}

static void getFrequencyStepValues(const Resource &resource, StepValues *stepValues) {
	static float g_values[] = { 0.01f, 0.1f, 1.0f, 10.0f, 100.0f };
	static float g_fastValues[] = { 1.0f, 10.0f, 100.0f, 1000.0f, 10000.0f };
	stepValues->values = resource.frequencyMax < FAST_FREQUENCY ? g_values : g_fastValues;
	stepValues->count = sizeof(g_values) / sizeof(float);
	stepValues->unit = UNIT_HERTZ;
}

static void getAmplitudeStepValues(const Resource &resource, StepValues *stepValues) {
	bool isAmpere = resource.activeType == RESOURCE_TYPE_I;
	static float voltageValues[] = { 0.005f, 0.025f, 0.1f, 0.5f, 1.0f };
	static float currentValues[] = { 0.0005f, 0.0025f, 0.01f, 0.05f, 0.1f };
	stepValues->values = isAmpere ? currentValues : voltageValues;
	stepValues->count = 5;
	stepValues->unit = resource.activeType == RESOURCE_TYPE_DIGITAL ? UNIT_NONE : isAmpere ? UNIT_AMPER : UNIT_VOLT;
}

static void getDurationStepValues(const Resource &resource, StepValues *stepValues) {
	static float g_values1[] = { 0.001f, 0.01f, 0.1f, 1.0f };
	static float g_values2[] = { 0.0001f, 0.001f, 0.01f, 0.1f };
	static float g_fastValues[] = { 0.000001f, 0.00001f, 0.0001f, 0.001f };

	float *values = resource.frequencyMax < 1000.0f ? g_values1 : resource.frequencyMax < FAST_FREQUENCY ? g_values2 : g_fastValues;

	stepValues->values = values;
	stepValues->count = sizeof(g_values1) / sizeof(float);
	stepValues->unit = UNIT_SECOND;

	stepValues->encoderSettings.accelerationEnabled = true;

	stepValues->encoderSettings.range = g_values1[stepValues->count - 1];
	stepValues->encoderSettings.step = getDigitStep(1.0f / resource.frequency, 4, 1E-8f);
}

static void getPhaseShiftStepValues(StepValues *stepValues) {
	Resource resource;
	float range = getCurrentItemResource(resource) ? 1.0f / resource.frequency : 1.0f;

	// of the resource of the current item, set on every call
	static float g_values[4];
	g_values[0] = 0.01f * range;
	g_values[1] = 0.02f * range;
	g_values[2] = 0.05f * range;
	g_values[3] = 0.1f * range;

	stepValues->values = g_values;
	stepValues->count = sizeof(g_values) / sizeof(float);
	stepValues->unit = UNIT_SECOND;

	stepValues->encoderSettings.accelerationEnabled = true;

	stepValues->encoderSettings.range = range;
	stepValues->encoderSettings.step = stepValues->values[0];
}

void data_function_generator_frequency(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	Resource resource;
	if (!getCurrentItemResource(resource)) {
		return;
	}

	float minFreq = resource.frequencyMin;
	float maxFreq = resource.frequencyMax;

	Unit unit = UNIT_HERTZ;

	float min;
	float max;
	if (g_options.isFreq) {
		min = minFreq;
		max = maxFreq;
	} else {
		unit = UNIT_SECOND;
		min = 1.0f / maxFreq;
		max = 1.0f / minFreq;
	}

	if (operation == DATA_OPERATION_GET) {
        if (!getFocusedEditValue(widgetCursor, DATA_ID_FUNCTION_GENERATOR_FREQUENCY, value)) {
            value = Value(g_options.isFreq ? resource.frequency : (1.0f / resource.frequency), unit);
        }
    } else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
        value = 0;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(min, unit);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(max, unit);
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = g_options.isFreq ? "Frequency" : "Duration";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = unit;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
		StepValues *stepValues = getStepValues(value);
		if (g_options.isFreq) {
			getFrequencyStepValues(resource, stepValues);

			stepValues->encoderSettings.accelerationEnabled = true;

			stepValues->encoderSettings.range = resource.frequencyMax - resource.frequencyMin;
			stepValues->encoderSettings.step = getDigitStep(resource.frequency, 4, 0.01f);
		} else {
			getDurationStepValues(resource, stepValues);
		}
		stepValues->encoderSettings.mode = eez::gui::edit_mode_step::g_functionGeneratorFrequencyEncoderMode;
		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::gui::edit_mode_step::g_functionGeneratorFrequencyEncoderMode = (EncoderMode)value.getInt();
    } else if (operation == DATA_OPERATION_SET) {
		if (g_options.isFreq) {
			resource.frequency = value.getFloat();
		} else {
			float pulseWidth = resource.dutyCycle / 100.0f / resource.frequency; 
			resource.frequency = 1.0f / value.getFloat();
			resource.dutyCycle = MIN(pulseWidth * 100.0f * resource.frequency, 100.0f);
		}
		sendParameters(resource);
    }
}

void data_function_generator_phase_shift(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	Resource resource;
	if (!getCurrentItemResource(resource)) {
		return;
	}

	float max;
	Unit unit;

	if (g_options.isFreq) {
		max = 360.0f;
		unit = UNIT_DEGREE;
	} else {
		max = 1.0f / resource.frequency;
		unit = UNIT_SECOND;
	}

	if (operation == DATA_OPERATION_GET) {
		if (!getFocusedEditValue(widgetCursor, DATA_ID_FUNCTION_GENERATOR_PHASE_SHIFT, value)) {
			value = Value(g_options.isFreq ? resource.phaseShift : (resource.phaseShift * max / 360.0f), unit);
		}
	} else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
		value = 1;
	} else if (operation == DATA_OPERATION_GET_MIN) {
		value = Value(0, unit);
	} else if (operation == DATA_OPERATION_GET_MAX) {
		value = Value(max, unit);
	} else if (operation == DATA_OPERATION_GET_NAME) {
		value = "Phase shift";
	} else if (operation == DATA_OPERATION_GET_UNIT) {
		value = unit;
	} else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
		StepValues *stepValues = getStepValues(value);

		if (g_options.isFreq) {
			static float g_values[] = { 1.0f, 5.0f, 10.0f, 20.0f };

			stepValues->values = g_values;
			stepValues->count = sizeof(g_values) / sizeof(float);
			stepValues->unit = unit;

			stepValues->encoderSettings.accelerationEnabled = true;

			stepValues->encoderSettings.range = 360.0f;
			stepValues->encoderSettings.step = 1.0f;
		} else {
			getPhaseShiftStepValues(stepValues);
		}

		stepValues->encoderSettings.mode = eez::gui::edit_mode_step::g_functionGeneratorPhaseShiftEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::gui::edit_mode_step::g_functionGeneratorPhaseShiftEncoderMode = (EncoderMode)value.getInt();
	} else if (operation == DATA_OPERATION_SET) {
		if (g_options.isFreq) {
			resource.phaseShift = value.getFloat();
		} else {
			resource.phaseShift = 360.0f * value.getFloat() / max;
		}
		sendParameters(resource);
	}
}

void data_function_generator_amplitude(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	// ... or minimum
	Resource resource;
	if (!getCurrentItemResource(resource)) {
		return;
	}

	float min = resource.amplitudeMin;
	float max = resource.amplitudeMax;
	StepValues stepValues;
	getAmplitudeStepValues(resource, &stepValues);

	float range = max - min;

	Unit unit = resource.activeType == RESOURCE_TYPE_U ? UNIT_VOLT : 
		resource.activeType == RESOURCE_TYPE_I ? UNIT_AMPER : UNIT_NONE;

	if (g_options.isAmpl) {
		if (resource.waveform != BB3_WAVEFORM_DC) {
			unit = unit == UNIT_VOLT ? UNIT_VOLT_PP : UNIT_AMPER_PP;
		}
	}

	if (operation == DATA_OPERATION_GET) {
		if (!getFocusedEditValue(widgetCursor, DATA_ID_FUNCTION_GENERATOR_AMPLITUDE, value)) {
			if (g_options.isAmpl || resource.waveform == BB3_WAVEFORM_DC) {
				value = Value(resource.amplitude, unit);
			} else {
				float min, max;
				getMinMax(resource, min, max);
				value = Value(min, unit);
			}
			value.floatValue = roundPrec(value.floatValue, stepValues.values[0]);
		}
	} else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
		value = 0;
	} else if (operation == DATA_OPERATION_GET_MIN) {
		value = Value(g_options.isAmpl && resource.waveform != BB3_WAVEFORM_DC ? 0 : min, unit);
	} else if (operation == DATA_OPERATION_GET_MAX) {
		if (resource.waveform == BB3_WAVEFORM_DC) {
			value = Value(max, unit);
		} else if (g_options.isAmpl) {
			// the largest amplitude with this offset
			float low, high;
			getRangeFactors(resource, low, high);
			float amplitudeMax = (max - resource.offset) / high;
			if (low < 0) {
				amplitudeMax = MIN(amplitudeMax, (min - resource.offset) / low);
			}
			value = Value(amplitudeMax, unit);
		} else {
			// the minimum goes up to the maximum
			float rangeMin, rangeMax;
			getMinMax(resource, rangeMin, rangeMax);
			value = Value(rangeMax, unit);
		}
	} else if (operation == DATA_OPERATION_GET_NAME) {
		value = g_options.isAmpl ? "Amplitude" : "Minimum";
	} else if (operation == DATA_OPERATION_GET_UNIT) {
		value = unit;
	} else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
		StepValues *pStepValues = getStepValues(value);

		memcpy(pStepValues, &stepValues, sizeof(stepValues));

		pStepValues->encoderSettings.accelerationEnabled = true;

		pStepValues->encoderSettings.range = range;
		pStepValues->encoderSettings.step = pStepValues->values[0];

		pStepValues->encoderSettings.mode = eez::gui::edit_mode_step::g_functionGeneratorAmplitudeEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::gui::edit_mode_step::g_functionGeneratorAmplitudeEncoderMode = (EncoderMode)value.getInt();
	} else if (operation == DATA_OPERATION_SET) {
		float amplitude = roundPrec(value.getFloat(), stepValues.values[0]);
		if (g_options.isAmpl || resource.waveform == BB3_WAVEFORM_DC) {
			resource.amplitude = amplitude;
		} else {
			// the new minimum, the maximum stays
			float min, max;
			getMinMax(resource, min, max);
			setMinMax(resource, amplitude, max);
		}
		sendParameters(resource);
	}
}

void data_function_generator_offset(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	// ... or maximum
	Resource resource;
	if (!getCurrentItemResource(resource)) {
		return;
	}

	float min = resource.amplitudeMin;
	float max = resource.amplitudeMax;
	StepValues stepValues;
	getAmplitudeStepValues(resource, &stepValues);

	float range = max - min;

	Unit unit = resource.activeType == RESOURCE_TYPE_U ? UNIT_VOLT: UNIT_AMPER;

	if (operation == DATA_OPERATION_GET) {
		if (!getFocusedEditValue(widgetCursor, DATA_ID_FUNCTION_GENERATOR_OFFSET, value)) {
			if (g_options.isAmpl) {
				value = Value(resource.offset, unit);
			} else {
				float min, max;
				getMinMax(resource, min, max);
				value = Value(max, unit);
			}
			value.floatValue = roundPrec(value.floatValue, stepValues.values[0]);
		}
	} else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
		value = 0;
	} else if (operation == DATA_OPERATION_GET_MIN) {
		if (g_options.isAmpl) {
			// the lowest offset with this amplitude
			float low, high;
			getRangeFactors(resource, low, high);
			value = Value(min - resource.amplitude * low, unit);
		} else {
			// the maximum goes down to the minimum
			float rangeMin, rangeMax;
			getMinMax(resource, rangeMin, rangeMax);
			value = Value(rangeMin, unit);
		}
	} else if (operation == DATA_OPERATION_GET_MAX) {
		if (g_options.isAmpl) {
			// the highest offset with this amplitude
			float low, high;
			getRangeFactors(resource, low, high);
			value = Value(max - resource.amplitude * high, unit);
		} else {
			value = Value(max, unit);
		}
	} else if (operation == DATA_OPERATION_GET_NAME) {
		value = g_options.isAmpl ? "Offset" : "Maximum";
	} else if (operation == DATA_OPERATION_GET_UNIT) {
		value = unit;
	} else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
		StepValues *pStepValues = getStepValues(value);

		memcpy(pStepValues, &stepValues, sizeof(stepValues));

		pStepValues->encoderSettings.accelerationEnabled = true;

		pStepValues->encoderSettings.range = range;
		pStepValues->encoderSettings.step = pStepValues->values[0];

		pStepValues->encoderSettings.mode = eez::gui::edit_mode_step::g_functionGeneratorOffsetEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::gui::edit_mode_step::g_functionGeneratorOffsetEncoderMode = (EncoderMode)value.getInt();
	} else if (operation == DATA_OPERATION_SET) {
		float offset = roundPrec(value.getFloat(), stepValues.values[0]);
		if (g_options.isAmpl) {
			resource.offset = offset;
		} else {
			// the new maximum, the minimum stays
			float min, max;
			getMinMax(resource, min, max);
			setMinMax(resource, min, offset);
		}
		sendParameters(resource);
	}
}

void data_function_generator_duty_cycle(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	Resource resource;
	if (!getCurrentItemResource(resource)) {
		return;
	}

	float max;
	Unit unit;

	if (g_options.isFreq) {
		max = 100.0f;
		unit = UNIT_PERCENT;
	} else {
		max = 1.0f / resource.frequency;
		unit = UNIT_SECOND;
	}

	if (operation == DATA_OPERATION_GET) {
		if (!getFocusedEditValue(widgetCursor, DATA_ID_FUNCTION_GENERATOR_DUTY_CYCLE, value)) {
			value = Value(g_options.isFreq ? resource.dutyCycle : (resource.dutyCycle * max / 100.0f), unit);
		}
	} else if (operation == DATA_OPERATION_GET_MIN) {
		value = Value(0.0f, unit);
	} else if (operation == DATA_OPERATION_GET_MAX) {
		value = Value(max, unit);
	} else if (operation == DATA_OPERATION_GET_NAME) {
		value = g_options.isFreq ? "Duty cycle" : "Pulse width";
	} else if (operation == DATA_OPERATION_GET_UNIT) {
		value = unit;
	} else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
		StepValues *stepValues = getStepValues(value);

		if (g_options.isFreq) {
			static float values[] = { 0.1f, 0.5f, 1.0f, 5.0f };

			stepValues->values = values;
			stepValues->count = sizeof(values) / sizeof(float);
			stepValues->unit = unit;

			stepValues->encoderSettings.accelerationEnabled = false;
			stepValues->encoderSettings.range = 100.0f;
			stepValues->encoderSettings.step = 1.0f;
		} else {
			getPhaseShiftStepValues(stepValues);
		}

		stepValues->encoderSettings.mode = eez::gui::edit_mode_step::g_functionGeneratorDutyCycleEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::gui::edit_mode_step::g_functionGeneratorDutyCycleEncoderMode = (EncoderMode)value.getInt();
	} else if (operation == DATA_OPERATION_SET) {
		if (g_options.isFreq) {
			resource.dutyCycle = value.getFloat();
		} else {
			resource.dutyCycle = 100.0f * value.getFloat() / max;
		}
		sendParameters(resource);
	}
}

void action_function_generator_select_channels() {
	pushPage(PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNELS);
}

void data_function_generator_has_mode_select(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		value = getCurrentItemResource(resource) && resource.type == RESOURCE_TYPE_U_AND_I;
	}
}

void data_function_generator_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		value = getCurrentItemResource(resource) && resource.activeType == RESOURCE_TYPE_I ? "Current" : "Voltage";
	}
}

void action_function_generator_mode_select_mode() {
	Resource resource;
	if (!getCurrentItemResource(resource)) {
		return;
	}

	int err = setActiveType(resource, resource.activeType == RESOURCE_TYPE_U ? RESOURCE_TYPE_I : RESOURCE_TYPE_U);
	if (err) {
		showError(err);
		return;
	}

	// with the limits of the new mode
	if (getCurrentItemResource(resource)) {
		resource.frequency = 10.0f;
		resource.amplitude = resource.amplitudeMax - resource.amplitudeMin;
		resource.offset = (resource.amplitudeMin + resource.amplitudeMax) / 2.0f;
		sendParameters(resource);
	}
}

void data_function_generator_has_amplitude_and_offset(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		value = getCurrentItemResource(resource) && resource.activeType != RESOURCE_TYPE_DIGITAL;
	}
}

void data_function_generator_has_duty_cycle(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		value = getCurrentItemResource(resource) && resource.waveform == BB3_WAVEFORM_PULSE;
	}
}

void data_function_generator_is_freq(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = g_options.isFreq ? 1 : 0;
	}
}

void action_function_generator_toggle_freq() {
	g_options.isFreq = !g_options.isFreq;
}

void data_function_generator_is_ampl(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = g_options.isAmpl ? 1 : 0;
	}
}

void action_function_generator_toggle_ampl() {
	g_options.isAmpl = !g_options.isAmpl;
}

void data_function_generator_is_dc(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		value = getCurrentItemResource(resource) && resource.waveform == BB3_WAVEFORM_DC;
	}
}

// a resource is checked (select channels page)
void data_function_generator_any_checked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = g_functionGeneratorSelectChannelsPage.m_checkedResources != 0;
	}
}

// there are funcgen resources
void data_function_generator_has_funcgen_resources(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = getNumFuncgenResources() > 0;
	}
}

void action_function_generator_trigger() {
	action_trigger_manually();
}

// unchecks all the resources
void action_function_generator_uncheck_all() {
	g_functionGeneratorSelectChannelsPage.m_checkedResources = 0;
}

void data_function_generator_preview_period(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		if (!getFocusedEditValue(widgetCursor, DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD, value)) {
			value = Value(g_previewPeriod, UNIT_SECOND);
		}
	} else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
		value = 0;
	} else if (operation == DATA_OPERATION_GET_MIN) {
		value = Value(PREVIEW_PERIOD_MIN, UNIT_SECOND);
	} else if (operation == DATA_OPERATION_GET_MAX) {
		value = Value(PREVIEW_PERIOD_MAX, UNIT_SECOND);
	} else if (operation == DATA_OPERATION_GET_NAME) {
		value = "Preview period";
	} else if (operation == DATA_OPERATION_GET_UNIT) {
		value = UNIT_SECOND;
	} else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
		StepValues *stepValues = getStepValues(value);

		if (g_options.isFreq) {
			static float g_values[] = { 0.000001f, 0.0001f, 0.001f, 0.01f, 0.1f };

			stepValues->values = g_values;
			stepValues->count = sizeof(g_values) / sizeof(float);
			stepValues->unit = UNIT_SECOND;

			stepValues->encoderSettings.accelerationEnabled = true;

			stepValues->encoderSettings.range = PREVIEW_PERIOD_MAX - PREVIEW_PERIOD_MIN;
			stepValues->encoderSettings.step = getDigitStep(g_previewPeriod, 3, 1E-8f);
		} else {
			getPhaseShiftStepValues(stepValues);
		}

		stepValues->encoderSettings.mode = eez::gui::edit_mode_step::g_functionGeneratorPreviewPeriodEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::gui::edit_mode_step::g_functionGeneratorPreviewPeriodEncoderMode = (EncoderMode)value.getInt();
	} else if (operation == DATA_OPERATION_SET) {
		g_previewPeriod = value.getFloat();
		refreshScreen();
	}
}

static const float g_previewPeriodZoomLevels[] = {
	0.000001f, 0.000002f, 0.000005f,
	0.00001f, 0.00002f, 0.00005f,
	0.0001f, 0.0002f, 0.0005f,
	0.001f, 0.002f, 0.005f,
	0.01f, 0.02f, 0.05f,
	0.1f, 0.2f, 0.5f,
	1.0f, 2.0f, 5.0f,
	10.0f, 20.0f, 50.0f, 100.0f
};

void data_function_generator_preview_period_zoom_in_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = g_previewPeriod > g_previewPeriodZoomLevels[0];
	}
}

void data_function_generator_preview_period_zoom_out_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = g_previewPeriod  < g_previewPeriodZoomLevels[sizeof(g_previewPeriodZoomLevels) / sizeof(float) - 1];
	}
}

void action_function_generator_preview_period_zoom_in() {
	for (int i = (int)(sizeof(g_previewPeriodZoomLevels) / sizeof(float)) - 1; i >= 0; i--) {
		if (g_previewPeriod > g_previewPeriodZoomLevels[i]) {
			g_previewPeriod = g_previewPeriodZoomLevels[i];
			refreshScreen();
			break;
		}
	}
}

void action_function_generator_preview_period_zoom_out() {
	for (unsigned i = 0; i < sizeof(g_previewPeriodZoomLevels) / sizeof(float); i++) {
		if (g_previewPeriod < g_previewPeriodZoomLevels[i]) {
			g_previewPeriod = g_previewPeriodZoomLevels[i];
			refreshScreen();
			break;
		}
	}
}

} // namespace gui
} // namespace eez
