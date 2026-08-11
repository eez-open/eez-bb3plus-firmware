/*
 * EEZ Modular Firmware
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

#include <eez/conf-internal.h>

#if defined(EEZ_PLATFORM_STM32)
#ifdef EEZ_BB3_PLUS_PORTING
#include <tim.h>
#endif
#endif

#include <eez/core/os.h>

#include <eez/gui/gui.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/persist_conf.h>

#define CONF_TURN_ON_OFF_ANIMATION_DURATION 1000

namespace eez {
namespace gui {
namespace display {

static uint32_t g_displayStateTransitionStartTime;

uint8_t getDisplayBackgroundLuminosityStepHook() {
	return psu::persist_conf::devConf.displayBackgroundLuminosityStep;
}

uint8_t getSelectedThemeIndexHook() {
	return psu::persist_conf::devConf.selectedThemeIndex;
}

#if defined(EEZ_PLATFORM_STM32)

#ifdef EEZ_BB3_PLUS_PORTING
TIM_HandleTypeDef *getTimer() {
    return &htim4;
}

uint32_t getTimerChannel() {
    return TIM_CHANNEL_1;
}
#endif

#endif

void turnOnDisplayStartHook() {
#if defined(EEZ_PLATFORM_STM32)
#ifdef EEZ_BB3_PLUS_PORTING
    // backlight on, minimal brightness
    if (getTimer()) {
        HAL_TIM_PWM_Start(getTimer(), getTimerChannel());
        __HAL_TIM_SET_COMPARE(getTimer(), getTimerChannel(), 0);
    }

    g_displayState = TURNING_ON;
    g_displayStateTransitionStartTime = 0;
#else
    g_displayStateTransitionStartTime = 0;
   g_displayState = ON;
#endif
#endif

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
   g_displayState = ON;
#endif
}

void turnOnDisplayTickHook() {
#if defined(EEZ_PLATFORM_STM32)
#ifdef EEZ_BB3_PLUS_PORTING
    uint32_t max = 0;
    if (getTimer()) {
        max = __HAL_TIM_GET_AUTORELOAD(getTimer());
    }
    max = psu::persist_conf::devConf.displayBrightness * max / 20;
    uint32_t time = millis();
    if (time == 0) {
        time = 1;
    }
    if (g_displayStateTransitionStartTime == 0) {
        g_displayStateTransitionStartTime = time;
    }
    int32_t diff = time - g_displayStateTransitionStartTime;
    if (diff >= CONF_TURN_ON_OFF_ANIMATION_DURATION) {
        //__HAL_RCC_DMA2D_CLK_ENABLE();
        g_displayState = ON;
        if (getTimer()) {
            __HAL_TIM_SET_COMPARE(getTimer(), getTimerChannel(), max);
        }
    } else {
        if (getTimer()) {
            __HAL_TIM_SET_COMPARE(getTimer(), getTimerChannel(), (uint32_t)remapQuad(1.0f * diff / CONF_TURN_ON_OFF_ANIMATION_DURATION, 0.0f, 0.0f, 1.0f, 1.0f * max));
        }
    }
#endif
#endif

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
#endif
}

void updateBrightness() {
#if defined(EEZ_PLATFORM_STM32)
#ifdef EEZ_BB3_PLUS_PORTING
	if (g_displayState == ON) {
        if (getTimer()) {
		    uint32_t max = __HAL_TIM_GET_AUTORELOAD(getTimer());
		    __HAL_TIM_SET_COMPARE(getTimer(), getTimerChannel(), psu::persist_conf::devConf.displayBrightness * max / 20);
        }
	}
#endif
#endif
}

void turnOffDisplayStartHook() {
#if defined(EEZ_PLATFORM_STM32)    
#ifdef EEZ_BB3_PLUS_PORTING
    g_displayState = TURNING_OFF;
    g_displayStateTransitionStartTime = millis();
#else
    g_displayState = OFF;
#endif
#endif

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
    g_displayState = OFF;
#endif
}

void turnOffDisplayTickHook() {
#if defined(EEZ_PLATFORM_STM32)
#ifdef EEZ_BB3_PLUS_PORTING    
    int32_t diff = millis() - g_displayStateTransitionStartTime;
    if (diff >= CONF_TURN_ON_OFF_ANIMATION_DURATION) {
        if (getTimer()) {
            // backlight off
            HAL_TIM_PWM_Stop(getTimer(), getTimerChannel());
        }

        g_displayState = OFF;
    } else {
        if (getTimer()) {            
            uint32_t max = __HAL_TIM_GET_AUTORELOAD(getTimer());
            max = psu::persist_conf::devConf.displayBrightness * max / 20;
            __HAL_TIM_SET_COMPARE(getTimer(), getTimerChannel(), (uint32_t)remap(1.0f * (CONF_TURN_ON_OFF_ANIMATION_DURATION - diff) / CONF_TURN_ON_OFF_ANIMATION_DURATION, 0.0f, 0.0f, 1.0f, 1.0f * max));
        }
    }
#endif
#endif
}

} // namespace display
} // namespace gui
} // namespace eez
