/*
* EEZ PSU Firmware
* Copyright (C) 2015-present, Envox d.o.o.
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
* along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// The pages of the function generator, the modules are in
// function_generator.cpp.

#include <eez/conf-internal.h>

#include <memory.h>
#include <float.h>
#define _USE_MATH_DEFINES
#include <math.h>

#include <bb3/function_generator.h>

#include <bb3/index.h>
#include <bb3/hmi.h>
#include <eez/core/util.h>
#include <bb3/system.h>
#include <eez/gui/gui.h>
#include <bb3/psu/psu.h>
#include <bb3/psu/power_channels.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/trigger.h>
#include <bb3/psu/gui/psu.h>
#include <bb3/psu/gui/edit_mode.h>

#include <bb3/psu/scpi/psu.h>

#include <bb3/gui/document.h>

#define M_PI_F ((float)M_PI)

using namespace eez::function_generator;
using namespace eez::gui;
using namespace eez::psu;
using namespace eez::psu::gui;
using namespace eez::psu::profile;

namespace eez {
namespace function_generator {

////////////////////////////////////////////////////////////////////////////////

static EnumItem g_waveformEnumDefinition[] = {
	{ WAVEFORM_DC, "\u00c9 DC" },
	{ WAVEFORM_SINE, "\u00c3 Sine" },
	{ WAVEFORM_HALF_RECTIFIED, "\u00ca Half rectified" },
	{ WAVEFORM_FULL_RECTIFIED, "\u00cb Full rectified" },
	{ WAVEFORM_TRIANGLE, "\u00c4 Triangle" },
	{ WAVEFORM_SQUARE, "\u00c5 Square" },
	{ WAVEFORM_PULSE, "\u00c6 Pulse" },
	{ WAVEFORM_SAWTOOTH, "\u00c7 Sawtooth" },
	{ WAVEFORM_ARBITRARY, "\u00c8 Arbitrary" },
	{ 0, 0 }
};

////////////////////////////////////////////////////////////////////////////////

typedef float(*WaveformFunction)(float);

FunctionGeneratorOptions g_options = {
	1, /* isFreq */
	1, /* isAmpl */
};

static const float PREVIEW_PERIOD_MAX = 100.0f;
static const float PREVIEW_PERIOD_MIN = 0.001f;
static const float PREVIEW_PERIOD_DEF = 0.2f;
float g_previewPeriod = PREVIEW_PERIOD_DEF;


////////////////////////////////////////////////////////////////////////////////

float dcf(float t) {
	return 0.0f;
}

float sineHalfRectifiedf(float t) {
	if (t < M_PI_F) {
		return 2.0f * sinf(t);
	}

	return 0.0f;
}

float sineFullRectifiedf(float t) {
	return 2.0f * sinf(t / 2.0f);
}

float trianglef(float t) {
	float a, b, c;

	if (t < M_PI_F / 2.0f) {
		a = 0;
		b = 1;
		c = 0;
	} else if (t < 3.0f * M_PI_F / 2.0f) {
		a = 1;
		b = -1;
		c = M_PI_F / 2.0f;
	} else {
		a = -1;
		b = 1;
		c = 3.0f * M_PI_F / 2.0f;
	}

	return a + b * (t - c) / (M_PI_F / 2.0f);
}

float squaref(float t) {
	if (t < M_PI_F) {
		return 1.0f;
	}
	return -1.0f;
}

static float g_dutyCycle;

float pulsef(float t) {
	if (t < g_dutyCycle * 2.0f * M_PI_F / 100.0f) {
		return 1.0f;
	}
	return -1.0f;
}

float sawtoothf(float t) {
	return -1.0f + t / M_PI_F;
}

float arbitraryf(float t) {
	return 0.0f;
}

WaveformFunction getWaveformFunction(Resource &resource) {
	if (resource.waveform == WAVEFORM_DC) {
		return dcf;
	} else if (resource.waveform == WAVEFORM_SINE) {
		return sinf;
	} else if (resource.waveform == WAVEFORM_HALF_RECTIFIED) {
		return sineHalfRectifiedf;
	} else if (resource.waveform == WAVEFORM_FULL_RECTIFIED) {
		return sineFullRectifiedf;
	} else if (resource.waveform == WAVEFORM_TRIANGLE) {
		return trianglef;
	} else if (resource.waveform == WAVEFORM_SQUARE) {
		return squaref;
	} else if (resource.waveform == WAVEFORM_PULSE) {
		g_dutyCycle = resource.dutyCycle;
		return pulsef;
	} else if (resource.waveform == WAVEFORM_SAWTOOTH) {
		return sawtoothf;
	} else {
		return arbitraryf;
	}
}

float getMin(Resource &resource) {
	if (resource.waveform == WAVEFORM_DC) {
		return resource.amplitude;
	}

	if (resource.waveform == WAVEFORM_HALF_RECTIFIED || resource.waveform == WAVEFORM_FULL_RECTIFIED) {
		return resource.offset;
	}

	return resource.offset - resource.amplitude / 2.0f;
}

float getMax(Resource &resource) {
	if (resource.waveform == WAVEFORM_DC) {
		return resource.amplitude;
	}

	if (resource.waveform == WAVEFORM_HALF_RECTIFIED || resource.waveform == WAVEFORM_FULL_RECTIFIED) {
		return resource.offset + resource.amplitude;
	}

	return resource.offset + resource.amplitude / 2.0f;
}

////////////////////////////////////////////////////////////////////////////////

static const char *getResourceLabel(const Resource &resource) {
	static char g_label[20];

	auto channelAddress = resource.getChannelAddress();
	int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);

	if (powerChannelIndex != -1) {
		// e.g. "Ch1 U"
		snprintf(g_label, sizeof(g_label), "%s %s", power_channels::getLabelOrDefault(powerChannelIndex), resource.label);
	} else if (resource.type == RESOURCE_TYPE_DIGITAL) {
		int pin = resource.resourceIndex + 1;
		const char *label = "";
		channel_dispatcher::getChannelPinLabel(channelAddress, pin, label);
		snprintf(g_label, sizeof(g_label), "%s", *label ? label : channel_dispatcher::getDefaultChannelPinLabel(channelAddress, pin));
	} else {
		snprintf(g_label, sizeof(g_label), "%s", channel_dispatcher::getChannelLabelOrDefault(channelAddress));
	}

	return g_label;
}

class FunctionGeneratorPage : public SetPage {
public:
    static const int ITEMS_PER_PAGE = 4;

	int m_savedSlotIndex;
	int m_savedSubchannelIndex;

	void pageAlloc() {
		m_savedSlotIndex = hmi::g_selectedSlotIndex;
		m_savedSubchannelIndex = hmi::g_selectedSubchannelIndex;

		hmi::selectSlot(-1);
	}

	void restoreSlotIndex() {
		hmi::selectSlot(m_savedSlotIndex);
		hmi::g_selectedSubchannelIndex = m_savedSubchannelIndex;
	}

	// every change goes to the module at once
	void set() {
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

		Resource resources[MAX_NUM_WAVEFORMS];
		int numResources = 0;
		while (numResources < MAX_NUM_WAVEFORMS && getSelectedResource(numResources, resources[numResources])) {
			numResources++;
		}
		if (m_selectedItem >= numResources) {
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

		int numDigital = 0;

		for (int i = 0; i < numResources; i++) {
			auto &resource = resources[i];

			if (resource.currentType == RESOURCE_TYPE_DIGITAL) {
				++numDigital;
			} else {
				float lower = resource.amplitudeMin;
				float upper = resource.amplitudeMax;

				if (resource.currentType == RESOURCE_TYPE_U) {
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

		int digitalIndex = 0;
		int selectedItemDigitalIndex = 0;

		for (int i = 0; i < numResources; i++) {
			auto &resource = resources[i];

			if (i == m_selectedItem) {
				selectedItemDigitalIndex = digitalIndex;
				if (resource.currentType == RESOURCE_TYPE_DIGITAL) {
					digitalIndex++;
				}
				continue;
			}

			if (resource.currentType == RESOURCE_TYPE_DIGITAL) {
				auto digitalResource = resource;


				digitalResource.offset = ((numDigital - digitalIndex - 1) + 0.5f) / numDigital;
				digitalResource.amplitude = 1.0f / numDigital - 4.0f / 118.0f;

				if (resource.waveform == WAVEFORM_DC) {
					if (resource.amplitude == 0) {
						digitalResource.amplitude = digitalResource.offset - digitalResource.amplitude / 2.0f;
					} else {
						digitalResource.amplitude = digitalResource.offset + digitalResource.amplitude / 2.0f;
					}
					digitalResource.offset = 0;
				}

				drawWaveform(widgetCursor, digitalResource, g_previewPeriod, 0, 1.0f, D);

				digitalIndex++;
			} else {
				float min = resource.currentType == RESOURCE_TYPE_U ? minU : minI;
				float max = resource.currentType == RESOURCE_TYPE_U ? maxU : maxI;

				drawWaveform(widgetCursor, resource, g_previewPeriod, min, max, D);
			}
		}

		auto &resource = resources[m_selectedItem];

		if (resource.currentType == RESOURCE_TYPE_DIGITAL) {
			auto digitalResource = resource;

			digitalResource.offset = ((numDigital - selectedItemDigitalIndex - 1) + 0.5f) / numDigital;
			digitalResource.amplitude = 1.0f / numDigital - 4.0f / 118.0f;

			if (resource.waveform == WAVEFORM_DC) {
				if (resource.amplitude == 0) {
					digitalResource.amplitude = digitalResource.offset - digitalResource.amplitude / 2.0f;
				} else {
					digitalResource.amplitude = digitalResource.offset + digitalResource.amplitude / 2.0f;
				}
				digitalResource.offset = 0;
			}

			drawWaveform(widgetCursor, digitalResource, g_previewPeriod, 0, 1.0f, D, true);
			drawWaveform(widgetCursor, digitalResource, g_previewPeriod, 0, 1.0f, D, true, 1);
		} else {
			float min = resource.currentType == RESOURCE_TYPE_U ? minU : minI;
			float max = resource.currentType == RESOURCE_TYPE_U ? maxU : maxI;
			drawWaveform(widgetCursor, resource, g_previewPeriod, min, max, D, true);
			drawWaveform(widgetCursor, resource, g_previewPeriod, min, max, D, true, 1);
		}
	}

	static void drawWaveform(const WidgetCursor &widgetCursor, Resource &resource, float T, float min, float max, int D, bool selected = false, int yOffset = 0) {
		const Widget *widget = widgetCursor.widget;
		const Style* style = getStyle(widget->style);
		font::Font font = styleGetFont(style);
		int textHeight = font.getHeight();

		float frequency = resource.frequency;
		float phaseShift = resource.phaseShift;
		float amplitude = resource.amplitude;
		float offset = resource.offset;

		if (resource.waveform == WAVEFORM_DC) {
			offset = amplitude;
			amplitude = 0;
		}

		float lower = resource.amplitudeMin;
		float upper = resource.amplitudeMax;

		auto tmpSlotIndex = hmi::g_selectedSlotIndex;
		auto tmpSubchannelIndex = hmi::g_selectedSubchannelIndex;
		hmi::g_selectedSlotIndex = resource.slotIndex;
		hmi::g_selectedSubchannelIndex = resource.subchannelIndex;
		display::setColor(COLOR_ID_CHANNEL1);
		hmi::g_selectedSlotIndex = tmpSlotIndex;
		hmi::g_selectedSubchannelIndex = tmpSubchannelIndex;

		auto func = getWaveformFunction(resource);

		float range = max - min;

		int xLeft = widgetCursor.x;
		int yBottom = widgetCursor.y + widgetCursor.h - 1;

		int yPrev1 = 0;
		int yPrev2 = 0;

		float ytMin = getMin(resource);
		float ytMax = getMax(resource);

		for (int xOffset = 0; xOffset < widgetCursor.w; xOffset++) {
			float t1 = xOffset * T / widgetCursor.w;
			float t2 = (xOffset + 1) * T / widgetCursor.w;

			float fi1 = (2 * frequency * t1 + phaseShift / 180.0f) * M_PI_F;
			float fi2 = (2 * frequency * t2 + phaseShift / 180.0f) * M_PI_F;
				
			float yt1 = ytMax;
			float yt2 = ytMin;

			if (fi2 - fi1 < 2 * M_PI || resource.waveform == WAVEFORM_DC) {
				float dfi = (fi2 - fi1) / D;
				for (int i = 0; i < D; i++) {
					float fi = fi1 + dfi * i;
					int k = floorf(fi / (2 * M_PI));
					fi = fi - k * (2 * M_PI);

					float yt = offset + amplitude * func(fi) / 2.0f;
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

		if (selected && yOffset == 1) {
			const char *label = getResourceLabel(resource);
			int textWidth = display::measureStr(label, -1, font, 0);

			int yText = yBottom - roundf(((ytMin + ytMax) / 2 - min) / range * widgetCursor.h) - yOffset;
			
			int x1 = xLeft + widgetCursor.w - textWidth;
			int y1 = yText - textHeight > widgetCursor.y ? yText - textHeight : yText;
			int x2 = x1 + textWidth - 1;
			int y2 = y1 + textHeight - 1;

			display::setColor(style->backgroundColor);
			display::fillRect(x1, y1, x2, y2);

			display::setColor(COLOR_ID_CHANNEL1);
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
		int numResources = getNumSelectedResources();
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

	int m_selectedItem;
	uint32_t m_version;

private:
	int m_scrollPosition;
};

FunctionGeneratorPage g_functionGeneratorPage;
eez::gui::SetPage *g_pFunctionGeneratorPage = &g_functionGeneratorPage;

void FunctionGeneratorPage::drawStatic(const WidgetCursor &widgetCursor) {
	g_functionGeneratorPage.draw(widgetCursor);
}

////////////////////////////////////////////////////////////////////////////////

class FunctionGeneratorSelectChannelsPage : public SetPage {
public:
    static const int ITEMS_PER_PAGE = 7;

    void pageAlloc() {
		m_selectedChannelsOrig = 0;
		Resource resource;
		for (int i = 0; getResource(i, resource); i++) {
			if (resource.triggerMode == TRIGGER_MODE_FUNCTION_GENERATOR) {
				m_selectedChannelsOrig |= (uint64_t)1 << i;
			}
		}
		m_selectedChannels = m_selectedChannelsOrig;
	}

    int getDirty() {
		return m_selectedChannels != m_selectedChannelsOrig;
	}

	void apply() {
		// out of the function generator first
		bool triggerAborted = false;
		apply(false, triggerAborted);
		apply(true, triggerAborted);

		g_functionGeneratorPage.m_selectedItem = 0;
		g_functionGeneratorPage.setScrollPosition(0);
		g_functionGeneratorPage.refresh();
	}

    void set() {
		apply();
		popPage();
	}

	int getNumCheckedResources() {
		int numChecked = 0;
		for (int i = 0; i < getNumResources(); i++) {
			if (m_selectedChannels & ((uint64_t)1 << i)) {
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

    void onEncoder(int counter)  {
#if defined(EEZ_PLATFORM_SIMULATOR)
		counter = -counter;
#endif
		setScrollPosition(m_scrollPosition + counter);
	}

	uint64_t m_selectedChannels;

private:
	uint64_t m_selectedChannelsOrig;
	int m_scrollPosition;

	void apply(bool selected, bool &triggerAborted) {
		Resource resource;
		for (int i = 0; getResource(i, resource); i++) {
			bool checked = (m_selectedChannels & ((uint64_t)1 << i)) != 0;
			if (checked != selected || checked == (resource.triggerMode == TRIGGER_MODE_FUNCTION_GENERATOR)) {
				continue;
			}

			if (!triggerAborted) {
				triggerAborted = true;
				trigger::abort();
			}

			int err = setSelected(resource, selected);
			if (err) {
				psuErrorMessage(0, MakeScpiErrorValue(err));
			}
		}
	}
};

FunctionGeneratorSelectChannelsPage g_functionGeneratorSelectChannelsPage;
eez::gui::SetPage *g_pFunctionGeneratorSelectChannelsPage = &g_functionGeneratorSelectChannelsPage;

////////////////////////////////////////////////////////////////////////////////
// The options of the pages, the modules keep the resources (the persistent
// fields of the module profile)

void resetProfileParameters(psu::profile::Parameters &profileParams) {
	profileParams.functionGeneratorParameters.options.isAmpl = 1;
	profileParams.functionGeneratorParameters.options.isFreq = 1;
	profileParams.functionGeneratorParameters.previewPeriod = PREVIEW_PERIOD_DEF;
}

void getProfileParameters(psu::profile::Parameters &profileParams) {
	profileParams.functionGeneratorParameters.options = g_options;
	profileParams.functionGeneratorParameters.previewPeriod = g_previewPeriod;
}

void setProfileParameters(const psu::profile::Parameters &profileParams) {
	g_options = profileParams.functionGeneratorParameters.options;
	g_previewPeriod = profileParams.functionGeneratorParameters.previewPeriod;
}

bool writeProfileProperties(psu::profile::WriteContext &ctx, const psu::profile::Parameters &profileParams) {
	ctx.group("funcgen_options");
	WRITE_PROPERTY("isFreq", profileParams.functionGeneratorParameters.options.isFreq);
	WRITE_PROPERTY("isAmpl", profileParams.functionGeneratorParameters.options.isAmpl);
	WRITE_PROPERTY("previewPeriod", profileParams.functionGeneratorParameters.previewPeriod);

	return true;
}

bool readProfileProperties(psu::profile::ReadContext &ctx, psu::profile::Parameters &profileParams) {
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

// The resource on the page: of the list item, on the page of the function
// generator the resources in it, on the select channels page all of them.
static bool getItemResource(int cursor, Resource &resource) {
	if (getActivePageId() == PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR) {
		return getSelectedResource(cursor, resource);
	}
	return getResource(cursor, resource);
}

// the resource selected on the page of the function generator
static bool getSelectedItem(Resource &resource) {
	return getSelectedResource(g_functionGeneratorPage.m_selectedItem, resource);
}

// the function generator with the power channel of the selected slot selected
// (e.g. from the trigger settings of a DIB module)
void action_show_sys_settings_function_generator_select_channel() {
	pushPage(PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR);

	int slotIndex = (uint8_t)hmi::g_selectedSlotIndex;

	Resource resource;
	for (int i = 0; getSelectedResource(i, resource); i++) {
		if (resource.slotIndex == slotIndex && resource.subchannelIndex == 0) {
			g_functionGeneratorPage.m_selectedItem = i;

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
		value.type = VALUE_TYPE_CHANNEL_ID;
		value.pairOfUint16Value.first = resource.slotIndex;
		value.pairOfUint16Value.second = resource.subchannelIndex;

		hmi::g_selectedSlotIndex = resource.slotIndex;
		hmi::g_selectedSubchannelIndex = resource.subchannelIndex;
	}
}

static void deselectItemChannel(Value &value) {
	if (value.getType() == VALUE_TYPE_CHANNEL_ID) {
		hmi::g_selectedSlotIndex = value.pairOfUint16Value.first;
		hmi::g_selectedSubchannelIndex = value.pairOfUint16Value.second;
	}
}

void data_function_generator_channels(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (getActivePageId() == PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR) {
		if (operation == DATA_OPERATION_COUNT) {
			value = getNumSelectedResources();
		}  else if (operation == DATA_OPERATION_SELECT) {
			selectItemChannel(cursor, value);
		} else if (operation == DATA_OPERATION_DESELECT) {
			deselectItemChannel(value);
		} else if (operation == DATA_OPERATION_YT_DATA_GET_SIZE) {
			value = Value(getNumSelectedResources(), VALUE_TYPE_UINT32);
		} else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION) {
			value = Value(g_functionGeneratorPage.getScrollPosition(), VALUE_TYPE_UINT32);
		} else if (operation == DATA_OPERATION_YT_DATA_SET_POSITION) {
			g_functionGeneratorPage.setScrollPosition((int)value.getUInt32());
		} else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION_INCREMENT) {
			value = 1;
		} else if (operation == DATA_OPERATION_YT_DATA_GET_PAGE_SIZE) {
			value = FunctionGeneratorPage::ITEMS_PER_PAGE;
		}
		// scrollbar encoder support
		else if (operation == DATA_OPERATION_GET) {
			value = MakeValue(1.0f * g_functionGeneratorPage.getScrollPosition(), UNIT_NONE);
		} else if (operation == DATA_OPERATION_GET_MIN) {
			value = MakeValue(0, UNIT_NONE);
		} else if (operation == DATA_OPERATION_GET_MAX) {
			value = MakeValue(1.0f * (getNumSelectedResources() - FunctionGeneratorPage::ITEMS_PER_PAGE), UNIT_NONE);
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
			psu::gui::edit_mode_step::g_scrollBarEncoderMode = (EncoderMode)value.getInt();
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
		} else if (operation == DATA_OPERATION_YT_DATA_GET_SIZE) {
			value = Value(getNumResources(), VALUE_TYPE_UINT32);
		} else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION) {
			value = Value(g_functionGeneratorSelectChannelsPage.getScrollPosition(), VALUE_TYPE_UINT32);
		} else if (operation == DATA_OPERATION_YT_DATA_SET_POSITION) {
			g_functionGeneratorSelectChannelsPage.setScrollPosition((int)value.getUInt32());
		} else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION_INCREMENT) {
			value = 1;
		} else if (operation == DATA_OPERATION_YT_DATA_GET_PAGE_SIZE) {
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
			value.type = VALUE_TYPE_CHANNEL_ID;
			value.pairOfUint16Value.first = resource.slotIndex;
			value.pairOfUint16Value.second = resource.subchannelIndex;
		}
	}
}

void data_function_generator_any_channel_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (getActivePageId() == PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR) {
		if (operation == DATA_OPERATION_GET) {
			Resource resource;
			value = getSelectedItem(resource);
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

void data_function_generator_selected_item_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		if (getSelectedItem(resource)) {
			value = Value(getResourceLabel(resource));
		}
	}
}

void data_function_generator_item_is_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (operation == DATA_OPERATION_GET) {
		value = g_functionGeneratorPage.m_selectedItem == cursor;
	}
}

void action_function_generator_item_toggle_selected() {
	g_functionGeneratorPage.m_selectedItem = getFoundWidgetAtDown().cursor;
	g_functionGeneratorPage.refresh();
}

void action_function_generator_toggle_selected_item() {
	int numResources = getNumSelectedResources();
	if (numResources > 0) {
		g_functionGeneratorPage.m_selectedItem = (g_functionGeneratorPage.m_selectedItem + 1) % numResources;
		g_functionGeneratorPage.refresh();
	}
}

void data_function_generator_item_is_checked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (operation == DATA_OPERATION_GET) {
		value = g_functionGeneratorSelectChannelsPage.m_selectedChannels & ((uint64_t)1 << cursor) ? 1 : 0;
	}
}

void data_function_generator_is_max_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		if (getResource(widgetCursor.cursor, resource)) {
			if (power_channels::isPowerChannel(resource.getChannelAddress())) {
				value = g_functionGeneratorSelectChannelsPage.getNumCheckedResources() >= MAX_NUM_WAVEFORMS - 1;
			} else {
				value = g_functionGeneratorSelectChannelsPage.getNumCheckedResources() == MAX_NUM_WAVEFORMS;
			}
		}
	}
}

void data_function_generator_num_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value.type = VALUE_TYPE_NUM_SELECTED;
		value.pairOfUint16Value.first = g_functionGeneratorSelectChannelsPage.getNumCheckedResources();
		value.pairOfUint16Value.second = MIN(MAX_NUM_WAVEFORMS, getNumResources());
	}
}

void action_function_generator_item_toggle_checked() {
	auto absoluteResourceIndex = getFoundWidgetAtDown().cursor;
	g_functionGeneratorSelectChannelsPage.m_selectedChannels ^= (uint64_t)1 << absoluteResourceIndex;

	bool isSelected = g_functionGeneratorSelectChannelsPage.m_selectedChannels & (uint64_t)1 << absoluteResourceIndex;

	Resource resource;
	if (getResource(absoluteResourceIndex, resource) && power_channels::isPowerChannel(resource.getChannelAddress())) {
		if (resource.resourceIndex == 0) {
			if (isSelected) {
				g_functionGeneratorSelectChannelsPage.m_selectedChannels |= (uint64_t)1 << (absoluteResourceIndex + 1);
			} else {
				g_functionGeneratorSelectChannelsPage.m_selectedChannels &= ~((uint64_t)1 << (absoluteResourceIndex + 1));
			}
		} else {
			if (isSelected) {
				g_functionGeneratorSelectChannelsPage.m_selectedChannels |= (uint64_t)1 << (absoluteResourceIndex - 1);
			} else {
				g_functionGeneratorSelectChannelsPage.m_selectedChannels &= ~((uint64_t)1 << (absoluteResourceIndex - 1));
			}
		}
	}
}

void data_function_generator_waveform_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		if (getSelectedItem(resource)) {
			value = g_waveformEnumDefinition[resource.waveform - 1].menuLabel;
		}
	}
}

static void showError(int err) {
	if (err) {
		psuErrorMessage(0, MakeScpiErrorValue(err));
	}
}

// the changed parameters to the module
static void sendParameters(const Resource &resource) {
	showError(setParameters(resource));
	g_functionGeneratorPage.refresh();
}

static void onWaveformSelected(uint16_t value) {
	popPage();

	Resource resource;
	if (getSelectedItem(resource) && resource.waveform != (Waveform)value) {
		showError(function_generator::setWaveform(resource, (Waveform)value));
		g_functionGeneratorPage.refresh();
	}
}

bool disabledCallback(uint16_t value) {
	Resource resource;
	if (getSelectedItem(resource) && resource.currentType == RESOURCE_TYPE_DIGITAL) {
		return value == WAVEFORM_SINE || value == WAVEFORM_HALF_RECTIFIED || value == WAVEFORM_FULL_RECTIFIED || value == WAVEFORM_TRIANGLE || value == WAVEFORM_SAWTOOTH || value == WAVEFORM_ARBITRARY;
	}
	return value == WAVEFORM_ARBITRARY;
}

void action_function_generator_select_waveform() {
	Resource resource;
	if (getSelectedItem(resource)) {
		pushSelectFromEnumPage(g_waveformEnumDefinition, resource.waveform, disabledCallback, onWaveformSelected, true);
	}
}

static void getFrequencyStepValues(StepValues *stepValues) {
	static float values[] = { 0.01f, 0.1f, 1.0f, 10.0f, 100.0f };
	stepValues->values = values;
	stepValues->count = sizeof(values) / sizeof(float);
	stepValues->unit = UNIT_HERTZ;
}

static void getAmplitudeStepValues(const Resource &resource, StepValues *stepValues) {
	bool isCurrent = resource.currentType == RESOURCE_TYPE_I;
	static float voltageValues[] = { 0.005f, 0.025f, 0.1f, 0.5f, 1.0f };
	static float currentValues[] = { 0.0005f, 0.0025f, 0.01f, 0.05f, 0.1f };
	stepValues->values = isCurrent ? currentValues : voltageValues;
	stepValues->count = 5;
	stepValues->unit = resource.currentType == RESOURCE_TYPE_DIGITAL ? UNIT_NONE : isCurrent ? UNIT_AMPER : UNIT_VOLT;
}

void getDurationStepValues(const Resource &resource, StepValues *stepValues) {
	static float g_values1[] = { 0.001f, 0.01f, 0.1f, 1.0f };
	static float g_values2[] = { 0.0001f, 0.001f, 0.01f, 0.1f };

	static float *values = resource.frequencyMax < 1000.0f ? g_values1 : g_values2;

	stepValues->values = values;
	stepValues->count = sizeof(g_values1) / sizeof(float);
	stepValues->unit = UNIT_SECOND;

	stepValues->encoderSettings.accelerationEnabled = true;

	stepValues->encoderSettings.range = g_values1[stepValues->count - 1];
	stepValues->encoderSettings.step = stepValues->values[0];
}

void getPhaseShiftStepValues(StepValues *stepValues) {
	Resource resource;
	float range = getSelectedItem(resource) ? 1.0f / resource.frequency : 1.0f;

	static float g_values[] = { 0.01f * range, 0.02f * range, 0.05f * range, 0.1f * range };

	stepValues->values = g_values;
	stepValues->count = sizeof(g_values) / sizeof(float);
	stepValues->unit = UNIT_SECOND;

	stepValues->encoderSettings.accelerationEnabled = true;

	stepValues->encoderSettings.range = range;
	stepValues->encoderSettings.step = stepValues->values[0];
}

void data_function_generator_frequency(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	Resource resource;
	if (!getSelectedItem(resource)) {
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
        bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_FUNCTION_GENERATOR_FREQUENCY;
        if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
            value = g_focusEditValue;
        } else if (focused && getActivePageId() == PAGE_ID_NUMERIC_KEYPAD && g_numericKeypad.isEditing()) {
            data_keypad_text(operation, widgetCursor, value);
        } else {
            value = MakeValue(g_options.isFreq ? resource.frequency : (1.0f / resource.frequency), unit);
        }
    } else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
        value = 0;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(min, unit);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(max, unit);
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = g_options.isFreq ? "Frequency" : "Duration";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = unit;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
		StepValues *stepValues = getStepValues(value);
		if (g_options.isFreq) {
			getFrequencyStepValues(stepValues);

			stepValues->encoderSettings.accelerationEnabled = true;

			stepValues->encoderSettings.range = stepValues->values[0] * 100.0f;
			stepValues->encoderSettings.step = stepValues->values[0];
		} else {
			getDurationStepValues(resource, stepValues);
		}
		stepValues->encoderSettings.mode = eez::psu::gui::edit_mode_step::g_functionGeneratorFrequencyEncoderMode;
		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::psu::gui::edit_mode_step::g_functionGeneratorFrequencyEncoderMode = (EncoderMode)value.getInt();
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
	if (!getSelectedItem(resource)) {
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
		bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_FUNCTION_GENERATOR_PHASE_SHIFT;
		if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
			value = g_focusEditValue;
		} else if (focused && getActivePageId() == PAGE_ID_NUMERIC_KEYPAD && g_numericKeypad.isEditing()) {
			data_keypad_text(operation, widgetCursor, value);
		} else {
			value = MakeValue(g_options.isFreq ? resource.phaseShift : (resource.phaseShift * max / 360.0f), unit);
		}
	} else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
		value = 1;
	} else if (operation == DATA_OPERATION_GET_MIN) {
		value = MakeValue(0, unit);
	} else if (operation == DATA_OPERATION_GET_MAX) {
		value = MakeValue(max, unit);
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

		stepValues->encoderSettings.mode = eez::psu::gui::edit_mode_step::g_functionGeneratorPhaseShiftEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::psu::gui::edit_mode_step::g_functionGeneratorPhaseShiftEncoderMode = (EncoderMode)value.getInt();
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
	if (!getSelectedItem(resource)) {
		return;
	}

	float min = resource.amplitudeMin;
	float max = resource.amplitudeMax;
	StepValues stepValues;
	getAmplitudeStepValues(resource, &stepValues);

	float range = max - min;

	Unit unit = resource.currentType == RESOURCE_TYPE_U ? UNIT_VOLT : 
		resource.currentType == RESOURCE_TYPE_I ? UNIT_AMPER : UNIT_NONE;

	if (g_options.isAmpl) {
		if (resource.waveform != WAVEFORM_DC) {
			unit = unit == UNIT_VOLT ? UNIT_VOLT_PP : UNIT_AMPER_PP;
		}
	}

	if (operation == DATA_OPERATION_GET) {
		bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_FUNCTION_GENERATOR_AMPLITUDE;
		if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
			value = g_focusEditValue;
		} else if (focused && getActivePageId() == PAGE_ID_NUMERIC_KEYPAD && g_numericKeypad.isEditing()) {
			data_keypad_text(operation, widgetCursor, value);
		} else {
			if (resource.waveform == WAVEFORM_DC) {
				value = MakeValue(resource.amplitude, unit);
			} else if (resource.waveform == WAVEFORM_HALF_RECTIFIED || resource.waveform == WAVEFORM_FULL_RECTIFIED) {
				value = MakeValue(g_options.isAmpl ? resource.amplitude : resource.offset, unit);
			} else {
				value = MakeValue(g_options.isAmpl ? resource.amplitude : (resource.offset - resource.amplitude / 2.0f), unit);
			}
			value.floatValue = roundPrec(value.floatValue, stepValues.values[0]);
		}
	} else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
		value = 0;
	} else if (operation == DATA_OPERATION_GET_MIN) {
		if (resource.waveform == WAVEFORM_DC) {
			value = MakeValue(min, unit);
		} else if (resource.waveform == WAVEFORM_HALF_RECTIFIED || resource.waveform == WAVEFORM_FULL_RECTIFIED) {
			value = MakeValue(g_options.isAmpl ? 0 : min, unit);
		} else {
			value = MakeValue(g_options.isAmpl ? 0 : min, unit);
		}
	} else if (operation == DATA_OPERATION_GET_MAX) {
		if (resource.waveform == WAVEFORM_DC) {
			value = MakeValue(max, unit);
		} else if (resource.waveform == WAVEFORM_HALF_RECTIFIED || resource.waveform == WAVEFORM_FULL_RECTIFIED) {
			value = MakeValue(
				g_options.isAmpl ?
					max - resource.offset : 
					resource.offset + resource.amplitude,
				unit
			);
		} else {
			value = MakeValue(
				g_options.isAmpl ? 
					2.0f * MIN(resource.offset - min, max - resource.offset) : 
					resource.offset + resource.amplitude / 2,
				unit
			);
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

		pStepValues->encoderSettings.mode = eez::psu::gui::edit_mode_step::g_functionGeneratorAmplitudeEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::psu::gui::edit_mode_step::g_functionGeneratorAmplitudeEncoderMode = (EncoderMode)value.getInt();
	} else if (operation == DATA_OPERATION_SET) {
		float amplitude = roundPrec(value.getFloat(), stepValues.values[0]);
		if (g_options.isAmpl || resource.waveform == WAVEFORM_DC) {
			resource.amplitude = amplitude;
		} else {
			if (resource.waveform == WAVEFORM_HALF_RECTIFIED || resource.waveform == WAVEFORM_FULL_RECTIFIED) {
				float min = amplitude;
				float max = resource.offset + resource.amplitude;
				resource.offset = min;
				resource.amplitude = max - min;
			} else {
				float min = amplitude;
				float max = resource.offset + resource.amplitude / 2.0f;
				resource.amplitude = max - min;
				resource.offset = (min + max) / 2.0f;
			}
		}
		sendParameters(resource);
	}
}

void data_function_generator_offset(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	// ... or maximum
	Resource resource;
	if (!getSelectedItem(resource)) {
		return;
	}

	float min = resource.amplitudeMin;
	float max = resource.amplitudeMax;
	StepValues stepValues;
	getAmplitudeStepValues(resource, &stepValues);

	float range = max - min;

	Unit unit = resource.currentType == RESOURCE_TYPE_U ? UNIT_VOLT: UNIT_AMPER;

	if (operation == DATA_OPERATION_GET) {
		bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_FUNCTION_GENERATOR_OFFSET;
		if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
			value = g_focusEditValue;
		} else if (focused && getActivePageId() == PAGE_ID_NUMERIC_KEYPAD && g_numericKeypad.isEditing()) {
			data_keypad_text(operation, widgetCursor, value);
		} else {
			if (resource.waveform == WAVEFORM_HALF_RECTIFIED || resource.waveform == WAVEFORM_FULL_RECTIFIED) {
				value = MakeValue(g_options.isAmpl ? resource.offset : resource.offset + resource.amplitude, unit);
			} else {
				value = MakeValue(g_options.isAmpl ? resource.offset : (resource.offset + resource.amplitude / 2.0f), unit);
			}
			value.floatValue = roundPrec(value.floatValue, stepValues.values[0]);
		}
	} else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
		value = 0;
	} else if (operation == DATA_OPERATION_GET_MIN) {
		if (resource.waveform == WAVEFORM_HALF_RECTIFIED || resource.waveform == WAVEFORM_FULL_RECTIFIED) {
			value = MakeValue(g_options.isAmpl ? min : resource.offset, unit);
		} else {
			value = MakeValue(
				g_options.isAmpl ? 
					min + resource.amplitude / 2.0f : 
					resource.offset - resource.amplitude / 2,
				unit
			);
		}
	} else if (operation == DATA_OPERATION_GET_MAX) {
		if (resource.waveform == WAVEFORM_HALF_RECTIFIED || resource.waveform == WAVEFORM_FULL_RECTIFIED) {
			value = MakeValue(
				g_options.isAmpl ? 
					max - resource.amplitude : 
					max,
				unit
			);
		} else {
			value = MakeValue(
				g_options.isAmpl ?
					max - resource.amplitude / 2.0f :
					max,
				unit);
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

		pStepValues->encoderSettings.mode = eez::psu::gui::edit_mode_step::g_functionGeneratorOffsetEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::psu::gui::edit_mode_step::g_functionGeneratorOffsetEncoderMode = (EncoderMode)value.getInt();
	} else if (operation == DATA_OPERATION_SET) {
		float offset = roundPrec(value.getFloat(), stepValues.values[0]);
		if (g_options.isAmpl) {
			resource.offset = offset;
		} else {
			if (resource.waveform == WAVEFORM_HALF_RECTIFIED || resource.waveform == WAVEFORM_FULL_RECTIFIED) {
				resource.amplitude = offset - resource.offset;
			} else {
				float min = resource.offset - resource.amplitude / 2.0f;
				float max = offset;
				resource.amplitude = max - min;
				resource.offset = (min + max) / 2.0f;
			}
		}
		sendParameters(resource);
	}
}

void data_function_generator_duty_cycle(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	Resource resource;
	if (!getSelectedItem(resource)) {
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
		bool focused = g_focusCursor == widgetCursor;
		if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
			value = g_focusEditValue;
		} else if (focused && getActivePageId() == PAGE_ID_NUMERIC_KEYPAD && g_numericKeypad.isEditing()) {
			data_keypad_text(operation, widgetCursor, value);
		} else {
			value = MakeValue(g_options.isFreq ? resource.dutyCycle : (resource.dutyCycle * max / 100.0f), unit);
		}
	} else if (operation == DATA_OPERATION_GET_MIN) {
		value = MakeValue(0.0f, unit);
	} else if (operation == DATA_OPERATION_GET_MAX) {
		value = MakeValue(max, unit);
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

		stepValues->encoderSettings.mode = eez::psu::gui::edit_mode_step::g_functionGeneratorDutyCycleEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::psu::gui::edit_mode_step::g_functionGeneratorDutyCycleEncoderMode = (EncoderMode)value.getInt();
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
		value = getSelectedItem(resource) && resource.type == RESOURCE_TYPE_U_AND_I;
	}
}

void data_function_generator_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		value = getSelectedItem(resource) && resource.currentType == RESOURCE_TYPE_I ? "Current" : "Voltage";
	}
}

void action_function_generator_mode_select_mode() {
	Resource resource;
	if (!getSelectedItem(resource)) {
		return;
	}

	int err = setCurrentType(resource, resource.currentType == RESOURCE_TYPE_U ? RESOURCE_TYPE_I : RESOURCE_TYPE_U);
	if (err) {
		showError(err);
		return;
	}

	// with the limits of the new mode
	if (getSelectedItem(resource)) {
		resource.frequency = 10.0f;
		resource.amplitude = resource.amplitudeMax - resource.amplitudeMin;
		resource.offset = (resource.amplitudeMin + resource.amplitudeMax) / 2.0f;
		sendParameters(resource);
	}
}

void data_function_generator_has_amplitude_and_offset(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		value = getSelectedItem(resource) && resource.currentType != RESOURCE_TYPE_DIGITAL;
	}
}

void data_function_generator_has_duty_cycle(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		Resource resource;
		value = getSelectedItem(resource) && resource.waveform == WAVEFORM_PULSE;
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
		value = getSelectedItem(resource) && resource.waveform == WAVEFORM_DC;
	}
}

void data_function_generator_any_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		if (getActivePageId() == PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR) {
			value = getNumSelectedResources() > 0;
		} else {
			value = g_functionGeneratorSelectChannelsPage.m_selectedChannels != 0;
		}
	}
}

void data_function_generator_is_any_channel_active(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = getNumSelectedResources() > 0;
	}
}

void action_function_generator_trigger() {
	action_trigger_manually();
}

void action_function_generator_deselect_all() {
	g_functionGeneratorSelectChannelsPage.m_selectedChannels = 0;
}

void action_function_generator_show_previous_page() {
	g_functionGeneratorPage.restoreSlotIndex();
	popPage();
}

void data_function_generator_preview_overlay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    static Overlay overlay;

    if (operation == DATA_OPERATION_GET_OVERLAY_DATA) {
        value = Value(&overlay, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_UPDATE_OVERLAY_DATA) {
        overlay.state = getNumSelectedResources() > 0;
        
        WidgetCursor &widgetCursor = *(WidgetCursor *)value.getVoidPointer();
        overlay.width = widgetCursor.widget->width;
        overlay.height = widgetCursor.widget->height;
        
        overlay.x = widgetCursor.widget->x;
        overlay.y = widgetCursor.widget->y;

        value = Value(&overlay, VALUE_TYPE_POINTER);
    }
}

void data_function_generator_preview_period(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_FUNCTION_GENERATOR_PHASE_SHIFT;
		if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
			value = g_focusEditValue;
		} else if (focused && getActivePageId() == PAGE_ID_NUMERIC_KEYPAD && g_numericKeypad.isEditing()) {
			data_keypad_text(operation, widgetCursor, value);
		} else {
			value = MakeValue(g_previewPeriod, UNIT_SECOND);
		}
	} else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
		value = 0;
	} else if (operation == DATA_OPERATION_GET_MIN) {
		value = MakeValue(PREVIEW_PERIOD_MIN, UNIT_SECOND);
	} else if (operation == DATA_OPERATION_GET_MAX) {
		value = MakeValue(PREVIEW_PERIOD_MAX, UNIT_SECOND);
	} else if (operation == DATA_OPERATION_GET_NAME) {
		value = "Preview period";
	} else if (operation == DATA_OPERATION_GET_UNIT) {
		value = UNIT_SECOND;
	} else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
		StepValues *stepValues = getStepValues(value);

		if (g_options.isFreq) {
			static float g_values[] = { PREVIEW_PERIOD_MIN, PREVIEW_PERIOD_MIN * 10.0f, PREVIEW_PERIOD_MIN * 100.0f, PREVIEW_PERIOD_MIN * 1000.0f };

			stepValues->values = g_values;
			stepValues->count = sizeof(g_values) / sizeof(float);
			stepValues->unit = UNIT_SECOND;

			stepValues->encoderSettings.accelerationEnabled = true;

			stepValues->encoderSettings.range = 1000.0f * PREVIEW_PERIOD_MIN;
			stepValues->encoderSettings.step = PREVIEW_PERIOD_MIN;
		} else {
			getPhaseShiftStepValues(stepValues);
		}

		stepValues->encoderSettings.mode = eez::psu::gui::edit_mode_step::g_functionGeneratorPreviewPeriodEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		eez::psu::gui::edit_mode_step::g_functionGeneratorPreviewPeriodEncoderMode = (EncoderMode)value.getInt();
	} else if (operation == DATA_OPERATION_SET) {
		g_previewPeriod = value.getFloat();
		refreshScreen();
	}
}

static const float g_previewPeriodZoomLevels[] = {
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
	for (unsigned i = sizeof(g_previewPeriodZoomLevels) / sizeof(float) - 1; i >= 0; i--) {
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
