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

#include <atomic>

#include <eez/conf-internal.h>

#include <stdlib.h>

#include <bb3/firmware.h>
#include <bb3/debug_log.h>
#include <bb3/mqtt.h>
#include <bb3/module/module.h>
#include <bb3/module/module-scpi-client.h>
#include <bb3/system.h>

#include <bb3/trigger.h>
#include <bb3/ethernet_scpi.h>
#include <bb3/platform/ethernet.h>
#include <bb3/event_queue.h>
#include <bb3/profile.h>
#include <bb3/temperature.h>
#include <bb3/ontime.h>
#include <bb3/gui/app_context.h>

#include <bb3/platform/battery.h>

#include <bb3/fan.h>

extern "C" {
#include <mqtt.h>
}
#include <unistd.h>
#include <stdio.h>
#if defined(WIN32)
#include <ws2tcpip.h>
#endif
#include <posix_sockets.h>

namespace eez {

namespace mqtt {

static const uint32_t RECONNECT_AFTER_ERROR_MS = 10000;
static const uint32_t CONF_STARTING_TIMEOUT_MS = 2000; // wait a acouple of seconds, after ethernet is ready, before starting MQTT connect
static const uint32_t VALUE_POLL_PERIOD_MS = 1000;

static const size_t MAX_PUB_TOPIC_LENGTH = 128;

static const char *PUB_TOPIC_SYSTEM_POW = "%s/system/pow";
static const char *PUB_TOPIC_SYSTEM_EVENT = "%s/system/event";
static const char *PUB_TOPIC_SYSTEM_BATTERY = "%s/system/vbat";
// by temp_sensor::Type
static const char *PUB_TOPIC_SYSTEM_TEMP[] = { "%s/system/sysmcutemp", "%s/system/cm5temp" };
static_assert(sizeof(PUB_TOPIC_SYSTEM_TEMP) / sizeof(PUB_TOPIC_SYSTEM_TEMP[0]) == temp_sensor::NUM_TEMP_SENSORS, "a topic per temperature sensor");
static const char *PUB_TOPIC_SYSTEM_TOTAL_ONTIME = "%s/system/total_ontime";
static const char *PUB_TOPIC_SYSTEM_LAST_ONTIME = "%s/system/last_ontime";
static const char *PUB_TOPIC_SYSTEM_FAN_STATUS = "%s/system/fan";

static const char *PUB_TOPIC_DCPSUPPLY_MODEL = "%s/dcpsupply/ch/%d/model";
static const char *PUB_TOPIC_DCPSUPPLY_OE = "%s/dcpsupply/ch/%d/oe";
static const char *PUB_TOPIC_DCPSUPPLY_U_SET = "%s/dcpsupply/ch/%d/uset";
static const char *PUB_TOPIC_DCPSUPPLY_I_SET = "%s/dcpsupply/ch/%d/iset";
static const char *PUB_TOPIC_DCPSUPPLY_U_MON = "%s/dcpsupply/ch/%d/umon";
static const char *PUB_TOPIC_DCPSUPPLY_I_MON = "%s/dcpsupply/ch/%d/imon";
static const char *PUB_TOPIC_DCPSUPPLY_TEMP = "%s/dcpsupply/ch/%d/temp";
static const char *PUB_TOPIC_DCPSUPPLY_TOTAL_ONTIME = "%s/dcpsupply/ch/%d/total_ontime";
static const char *PUB_TOPIC_DCPSUPPLY_LAST_ONTIME = "%s/dcpsupply/ch/%d/last_ontime";

static const size_t MAX_SUB_TOPIC_LENGTH = 85;

static const char *SUB_TOPIC_SYSTEM_PATTERN = "%s/system/exec/#";
static const char *SUB_TOPIC_DCPSUPPLY_PATTERN = "%s/dcpsupply/ch/+/set/+";

static const size_t MAX_PAYLOAD_LENGTH = 100;

static const size_t MAX_TOPIC_LEN = 128;
static char g_topic[MAX_TOPIC_LEN + 1];
static const size_t MAX_PAYLOAD_LEN = 128;
static char g_payload[MAX_PAYLOAD_LEN + 1];

ConnectionState g_connectionState = CONNECTION_STATE_ETHERNET_NOT_READY;
uint32_t g_connectionStateChangedTickCount;
uint32_t g_ethernetReadyTime;

static int g_powState = -1;
static float g_battery = NAN;
static float g_sensorTemperature[temp_sensor::NUM_TEMP_SENSORS] = { NAN, NAN };
static uint32_t g_sensorTemperatureTick[temp_sensor::NUM_TEMP_SENSORS];
static uint32_t g_totalOnTime = 0xFFFFFFFF;
static uint32_t g_lastOnTime = 0xFFFFFFFF;

static TestResult g_fanTestResult;
static int g_fanRpm;
static uint32_t g_fanStatusTick;

static const size_t EVENT_QUEUE_SIZE = 10;
struct {
    struct {
        int16_t eventId;
        char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
    } buffer[EVENT_QUEUE_SIZE];
    int head;
    int tail;
    bool full;
} g_eventQueue;

// a value published when it changes (publishOnChange)
struct PolledValue {
    float value;
    uint32_t tick;
    uint32_t pollTick;
};

static struct {
    bool modelPublished;

    int oe;

    PolledValue uSet;

    PolledValue iSet;

    uint32_t uMonTick;

    uint32_t iMonTick;

    PolledValue temperature;

    uint32_t totalOnTime;
    uint32_t lastOnTime;
} g_channelStates[CH_MAX];

static uint8_t g_lastChannelIndex = 0;
static uint8_t g_lastValueIndex = 0;
static bool g_publishing;

enum {
    EEZ_MQTT_ERROR_NONE,
    EEZ_MQTT_ERROR_DNS,
    EEZ_MQTT_ERROR_CONNECT,
    EEZ_MQTT_ERROR_PUBLISH,
    EEZ_MQTT_ERROR_SOCKET
} g_lastError;

void setState(ConnectionState connectionState);

bool matchSeparator(const char **pTopic) {
    for (const char *p = *pTopic; *p; p++) {
        if (*p == '/') {
            *pTopic = p + 1;
            return true;
        }
    }
    return false;
}

bool match(const char **pTopic, const char *pattern) {
    auto length = strlen(pattern);
    if (strncmp(*pTopic, pattern, length) != 0) {
        return false;
    }
    *pTopic += length;
    return true;
}

// VOLTage or CURRent of the power channel, sent by the module thread (this
// can be the control thread), with the rules of coupling and tracking
static void setChannelValue(int powerChannelIndex, const char *header, float value) {
    ChannelAddress channelAddress = power_channels::getChannelAddress(powerChannelIndex);
    auto module = modules::getModule(channelAddress.slotIndex);
    if (module) {
        module->client.post([channelAddress, header, value] {
            modules::ScpiClient(channelAddress).userCommand(header, { value });
        });
    }
}

void onIncomingPublish(const char *topic, const char *payload) {
    const char *p = topic;
    
    if (!matchSeparator(&p)) {
        return;
    }

    if (match(&p, "system/exec/")) {
        if (strcmp(p, "restart") == 0) {
            restart();
        } else if (strcmp(p, "power") == 0) {
            char *endptr;
            int powerUp = strtol(payload, &endptr, 10);
            if (endptr > payload) {
                if (powerUp && !g_powerIsUp) {
                    changePowerState(1);
                } else if (!powerUp && g_powerIsUp) {
                    standBy();
                }
            }
        } else if (strcmp(p, "display/window/text") == 0) {
            int length = (int)strlen(payload);
            if (length > 0) {
                gui::setTextMessage(payload, length);
            }
        } else if (strcmp(p, "display/window/text/clear") == 0) {
            gui::clearTextMessage();
        } else if (strcmp(p, "profile/recall") == 0) {
            char *endptr;
            int location = strtol(payload, &endptr, 10);
            if (endptr > payload) {
                using namespace eez::scpi;
                sendMessageToBackgroundThread(BACKGROUND_MESSAGE_RECALL_PROFILE, location);
            }
        } else if (strcmp(p, "initiate") == 0) {
            trigger::initiate();
        } else if (strcmp(p, "abort") == 0) {
            trigger::abort();
        }
    } else if (match(&p, "dcpsupply/ch/")) {
        char *endptr;
        int powerChannelIndex = strtol(p, &endptr, 10);

        if (endptr > p && *endptr == '/' && powerChannelIndex > 0 && powerChannelIndex <= CH_NUM) {
            powerChannelIndex--;

            p = endptr + 1;

            if (!match(&p, "set/")) {
                return;
            }

            if (strcmp(p, "oe") == 0) {
                int oe = strtol(payload, &endptr, 10);
                if (endptr > payload) {
                    power_channels::outputEnable(powerChannelIndex, oe != 0, true);
                }
            } else if (strcmp(p, "u") == 0 || strcmp(p, "i") == 0) {
                float value = (float)strtof(payload, &endptr);
                if (endptr == payload || isNaN(value)) {
                    return;
                }
                // the module checks the value (limits, trigger mode)
                setChannelValue(powerChannelIndex, strcmp(p, "u") == 0 ? "VOLT" : "CURR", value);
            }
        }
    }
}    

static int g_sockfd;
static uint8_t g_sendbuf[4096]; /* sendbuf should be large enough to hold multiple whole mqtt messages */
static uint8_t g_recvbuf[2048]; /* recvbuf should be large enough any whole mqtt message expected to be received */
static struct mqtt_client g_client; /* instantiate the client */

void incomingPublishCallback(void** unused, struct mqtt_response_publish *published) {
    size_t topicLen = MIN(published->topic_name_size + 1, MAX_TOPIC_LEN);
    stringCopy(g_topic, topicLen, (const char *)published->topic_name);

    size_t payloadLen = MIN(published->application_message_size, MAX_PAYLOAD_LEN);
    if (payloadLen > 0) {
        stringCopy(g_payload, payloadLen, (const char *)published->application_message);
    }
    g_payload[payloadLen] = 0;

    onIncomingPublish(g_topic, g_payload);
}

bool publish(char *topic, char *payload, bool retain) {

    mqtt_publish(&g_client, topic, payload, strlen(payload), MQTT_PUBLISH_QOS_0 | (retain ? MQTT_PUBLISH_RETAIN : 0));
    if (g_client.error != MQTT_OK) {
        if (g_lastError != EEZ_MQTT_ERROR_PUBLISH) {
            g_lastError = EEZ_MQTT_ERROR_PUBLISH;
            DebugLogError(debug_log::LEVEL_BASIC, "mqtt", "publish error: %s", mqtt_error_str(g_client.error));
        }
        reconnect();
        return false;
    }
    
    return true;
}

bool publish(const char *pubTopic, int value, bool retain) {
    char topic[MAX_PUB_TOPIC_LENGTH + 1];
    snprintf(topic, sizeof(topic), pubTopic, platform::ethernet::getHostName());

    char payload[MAX_PAYLOAD_LENGTH + 1];
    snprintf(payload, sizeof(payload), "%d", value);

    return publish(topic, payload, retain);
}

bool publishOnTimeCounter(const char *pubTopic, uint32_t value, bool retain) {
    char topic[MAX_PUB_TOPIC_LENGTH + 1];
    snprintf(topic, sizeof(topic), pubTopic, platform::ethernet::getHostName());

    char payload[MAX_PAYLOAD_LENGTH + 1];
    ontime::counterToString(payload, MAX_PAYLOAD_LENGTH, value);
	payload[MAX_PAYLOAD_LENGTH] = 0;

    return publish(topic, payload, retain);
}

bool publish(const char *pubTopic, float value, bool retain) {
    char topic[MAX_PUB_TOPIC_LENGTH + 1];
    snprintf(topic, sizeof(topic), pubTopic, platform::ethernet::getHostName());

    char payload[MAX_PAYLOAD_LENGTH + 1];
    snprintf(payload, sizeof(payload), "%g", value);

    return publish(topic, payload, retain);
}

bool publishEvent(int16_t eventId, const char *text, bool retain) {
    char topic[MAX_PUB_TOPIC_LENGTH + 1];
    snprintf(topic, sizeof(topic), PUB_TOPIC_SYSTEM_EVENT, platform::ethernet::getHostName());

    char payload[MAX_PAYLOAD_LENGTH + 1];
    snprintf(payload, MAX_PAYLOAD_LENGTH, "[%d, \"%s\", \"%s\"]", (int)eventId, event_queue::getEventTypeName(eventId), text);
    payload[MAX_PAYLOAD_LENGTH] = 0;

    return publish(topic, payload, retain);
}

bool publishFanStatus(const char *pubTopic, TestResult fanTestResult, int rpm, bool retain) {
    char topic[MAX_PUB_TOPIC_LENGTH + 1];
    snprintf(topic, sizeof(topic), pubTopic, platform::ethernet::getHostName());

    char payload[MAX_PAYLOAD_LENGTH + 1];

    if (fanTestResult == TEST_FAILED || fanTestResult == TEST_WARNING) {
        snprintf(payload, sizeof(payload), "Fault");
    } else if (fanTestResult == TEST_OK) {
        snprintf(payload, sizeof(payload), "%d rpm", rpm);
    } else if (fanTestResult == TEST_NONE) {
        snprintf(payload, sizeof(payload), "Testing...");
    } else {
        snprintf(payload, sizeof(payload), "Not installed");
    }

    payload[MAX_PAYLOAD_LENGTH] = 0;

    return publish(topic, payload, retain);
}

bool publish(int powerChannelIndex, const char *pubTopic, int value, bool retain) {
    char topic[MAX_PUB_TOPIC_LENGTH + 1];
    snprintf(topic, sizeof(topic), pubTopic, platform::ethernet::getHostName(), powerChannelIndex + 1);

    char payload[MAX_PAYLOAD_LENGTH + 1];
    snprintf(payload, sizeof(payload), "%d", value);

    return publish(topic, payload, retain);
}

bool publish(int powerChannelIndex, const char *pubTopic, float value, bool retain) {
    char topic[MAX_PUB_TOPIC_LENGTH + 1];
    snprintf(topic, sizeof(topic), pubTopic, platform::ethernet::getHostName(), powerChannelIndex + 1);

    char payload[MAX_PAYLOAD_LENGTH + 1];
    snprintf(payload, sizeof(payload), "%g", value);

    return publish(topic, payload, retain);
}

bool publish(int powerChannelIndex, const char *pubTopic, char *payload, bool retain) {
    char topic[MAX_PUB_TOPIC_LENGTH + 1];
    snprintf(topic, sizeof(topic), pubTopic, platform::ethernet::getHostName(), powerChannelIndex + 1);

    return publish(topic, payload, retain);
}

bool publishOnTimeCounter(int powerChannelIndex, const char *pubTopic, uint32_t value, bool retain) {
    char topic[MAX_PUB_TOPIC_LENGTH + 1];
    snprintf(topic, sizeof(topic), pubTopic, platform::ethernet::getHostName(), powerChannelIndex + 1);

    char payload[MAX_PAYLOAD_LENGTH + 1];
    ontime::counterToString(payload, MAX_PAYLOAD_LENGTH, value);

    return publish(topic, payload, retain);
}

const char *getClientId() {
    static char g_clientId[50 + 1] = { 0 };

    if (!g_clientId[0]) {

#if defined(EEZ_PLATFORM_SIMULATOR)
        snprintf(g_clientId, sizeof(g_clientId), "BB3_Simulator_%s", getSerialNumber());
#else
        // the serial number is not unique on CM5 yet, the host name is
        snprintf(g_clientId, sizeof(g_clientId), "BB3_%s", platform::ethernet::getHostName());
#endif
    }
    
    return g_clientId;
}

bool peekEvent(int16_t &eventId, const char *&text);
void removeEvent();

static std::atomic<bool> g_powerChannelsChanged{false};

void onPowerChannelsChanged() {
    g_powerChannelsChanged = true;
}

// everything of the power channels is published again
static void resetChannelStates() {
    for (int i = 0; i < CH_MAX; i++) {
        g_channelStates[i].modelPublished = false;
        g_channelStates[i].oe = -1;
        g_channelStates[i].uSet.value = NAN;
        g_channelStates[i].iSet.value = NAN;
        g_channelStates[i].temperature.value = NAN;
        g_channelStates[i].totalOnTime = 0xFFFFFFFF;
        g_channelStates[i].lastOnTime = 0xFFFFFFFF;
    }

    g_lastChannelIndex = 0;
    g_lastValueIndex = 0;
}

void setState(ConnectionState connectionState) {
    if (connectionState == CONNECTION_STATE_CONNECTED) {
        if (g_lastError != EEZ_MQTT_ERROR_NONE) {
            DebugLogInfo(debug_log::LEVEL_BASIC, "mqtt", "connected");
        }
        g_lastError = EEZ_MQTT_ERROR_NONE;

        char subTopicSystem[MAX_SUB_TOPIC_LENGTH + 1];
        snprintf(subTopicSystem, MAX_SUB_TOPIC_LENGTH, SUB_TOPIC_SYSTEM_PATTERN, platform::ethernet::getHostName());

        char subTopicDcpsupply[MAX_SUB_TOPIC_LENGTH + 1];
        snprintf(subTopicDcpsupply, MAX_SUB_TOPIC_LENGTH, SUB_TOPIC_DCPSUPPLY_PATTERN, platform::ethernet::getHostName());

        mqtt_subscribe(&g_client, subTopicSystem, 0);
        mqtt_subscribe(&g_client, subTopicDcpsupply, 0);

        resetChannelStates();
    }

    g_connectionState = connectionState;
    g_connectionStateChangedTickCount = millis();
}

// The value (a set value, the temperature) is read from the module every second
// and published when it changes, at most once per period.
static void publishOnChange(int powerChannelIndex, const char *header, const char *pubTopic, PolledValue &state, uint32_t tickCount, uint32_t period) {
    if ((tickCount - state.tick) < period || (tickCount - state.pollTick) < VALUE_POLL_PERIOD_MS) {
        return;
    }
    state.pollTick = tickCount;

    float value;
    if (modules::ScpiClient(power_channels::getChannelAddress(powerChannelIndex)).queryNumber(header, value)) {
        return;
    }

    if (isNaN(state.value) || value != state.value) {
        if (publish(powerChannelIndex, pubTopic, value, true)) {
            state.value = value;
            state.tick = tickCount;
        }
    }
}

// The measured value is read from the module once per period.
static void publishMeasuredValue(int powerChannelIndex, const char *header, const char *pubTopic, uint32_t &lastTick, uint32_t tickCount, uint32_t period) {
    if ((tickCount - lastTick) < period) {
        return;
    }
    lastTick = tickCount;

    float value;
    if (!modules::ScpiClient(power_channels::getChannelAddress(powerChannelIndex)).queryNumber(header, value)) {
        publish(powerChannelIndex, pubTopic, value, true);
    }
}

void tick() {
    if (g_powerChannelsChanged.exchange(false)) {
        resetChannelStates();
    }

    uint32_t tickCount = millis();

    if (ethernet::g_testResult != TEST_OK) {
        if (g_connectionState != CONNECTION_STATE_IDLE && g_connectionState != CONNECTION_STATE_ETHERNET_NOT_READY) {
			setState(CONNECTION_STATE_ETHERNET_NOT_CONNECTED);
			return;
        }
    }

    else if (g_connectionState == CONNECTION_STATE_CONNECTED && !g_publishing) {
        if (!persist_conf::devConf.mqttEnabled) {
            setState(CONNECTION_STATE_DISCONNECT);
            return;
        }

        uint32_t period = (uint32_t)roundf(persist_conf::devConf.mqttPeriod * 1000);

        // publish power state
        int powState = g_powerIsUp ? 1 : 0;
        if (powState != g_powState) {
            if (publish(PUB_TOPIC_SYSTEM_POW, powState, true)) {
                g_powState = powState;
                if (g_publishing) {
                    return;
                }
            }
        }

        // publish events from event view
        int16_t eventId;
        const char *text;
        if (peekEvent(eventId, text)) {
            if (publishEvent(eventId, text, true)) {
                removeEvent();
                if (g_publishing) {
                    return;
                }
            }
        }

        // publish battery
        if (platform::battery::g_battery != g_battery) {
            if (publish(PUB_TOPIC_SYSTEM_BATTERY, platform::battery::g_battery, true)) {
                g_battery = platform::battery::g_battery;
                if (g_publishing) {
                    return;
                }
            }
        }

        // publish the temperatures of SYSMCU and CM5
        for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; i++) {
            if ((tickCount - g_sensorTemperatureTick[i]) >= period) {
                float temperature;
                temperature::TempSensorTemperature &tempSensor = temperature::sensors[i];
                if (tempSensor.isInstalled() && tempSensor.isTestOK()) {
                    temperature = tempSensor.temperature;
                } else {
                    temperature = NAN;
                }
                bool changed = isNaN(temperature) ? !isNaN(g_sensorTemperature[i]) : temperature != g_sensorTemperature[i];
                if (changed) {
                    if (publish(PUB_TOPIC_SYSTEM_TEMP[i], temperature, true)) {
                        g_sensorTemperature[i] = temperature;
                        g_sensorTemperatureTick[i] = tickCount;
                        if (g_publishing) {
                            return;
                        }
                    }
                }
            }
        }

        // publish fan status
        if ((tickCount - g_fanStatusTick) >= period) {
            TestResult fanTestResult = fan::g_testResult;
            int fanRpm = fan::getRpm();

            if (fanTestResult != g_fanTestResult || fanRpm != g_fanRpm) {
                if (publishFanStatus(PUB_TOPIC_SYSTEM_FAN_STATUS, fanTestResult, fanRpm, true)) {
                    g_fanTestResult = fanTestResult;
                    g_fanRpm = fanRpm;
                    g_fanStatusTick = tickCount;
                    if (g_publishing) {
                        return;
                    }
                }
            }
        }

        // publish total on-time counter
        uint32_t totalOnTime = ontime::g_systemCounter.getTotalTime();
        if (totalOnTime != g_totalOnTime) {
            if (publishOnTimeCounter(PUB_TOPIC_SYSTEM_TOTAL_ONTIME, totalOnTime, true)) {
                g_totalOnTime = totalOnTime;
                if (g_publishing) {
                    return;
                }
            }
        }

        // publish last on-time counter
        uint32_t lastOnTime = ontime::g_systemCounter.getLastTime();
        if (lastOnTime != g_lastOnTime) {
            if (publishOnTimeCounter(PUB_TOPIC_SYSTEM_LAST_ONTIME, lastOnTime, true)) {
                g_lastOnTime = lastOnTime;
                if (g_publishing) {
                    return;
                }
            }
        }

        if (CH_NUM > 0) {
            // publish channel state (oe, u_mon, i_mon, u_set, i_set)
            uint8_t powerChannelIndex = g_lastChannelIndex;
            auto channelAddress = power_channels::getChannelAddress(powerChannelIndex);

            int oe = power_channels::isOutputEnabled(powerChannelIndex) ? 1 : 0;

            if (g_lastValueIndex == 0) {
                if (!g_channelStates[powerChannelIndex].modelPublished) {
                    char moduleInfo[50];
                    auto moduleRevision = g_slots[channelAddress.slotIndex]->moduleRevision;
                    snprintf(moduleInfo, sizeof(moduleInfo), "%s_R%dB%d", g_slots[channelAddress.slotIndex]->moduleName, (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF));
                    if (publish(powerChannelIndex, PUB_TOPIC_DCPSUPPLY_MODEL, moduleInfo, true)) {
                        g_channelStates[powerChannelIndex].modelPublished = true;
                    }
                }

                if (oe != g_channelStates[powerChannelIndex].oe) {
                    if (publish(powerChannelIndex, PUB_TOPIC_DCPSUPPLY_OE, oe, true)) {
                        g_channelStates[powerChannelIndex].oe = oe;
                    }
                }
            } else {
                if (g_lastValueIndex == 1) {
                    if (oe) {
                        publishMeasuredValue(powerChannelIndex, "MEAS:VOLT?", PUB_TOPIC_DCPSUPPLY_U_MON, g_channelStates[powerChannelIndex].uMonTick, tickCount, period);
                    }
                } else if (g_lastValueIndex == 2) {
                    if (oe) {
                        publishMeasuredValue(powerChannelIndex, "MEAS:CURR?", PUB_TOPIC_DCPSUPPLY_I_MON, g_channelStates[powerChannelIndex].iMonTick, tickCount, period);
                    }
                } else if (g_lastValueIndex == 3) {
                    publishOnChange(powerChannelIndex, "VOLT?", PUB_TOPIC_DCPSUPPLY_U_SET, g_channelStates[powerChannelIndex].uSet, tickCount, period);
                } else if (g_lastValueIndex == 4) {
                    publishOnChange(powerChannelIndex, "CURR?", PUB_TOPIC_DCPSUPPLY_I_SET, g_channelStates[powerChannelIndex].iSet, tickCount, period);
                } else if (g_lastValueIndex == 5) {
                    publishOnChange(powerChannelIndex, "MEAS:TEMP?", PUB_TOPIC_DCPSUPPLY_TEMP, g_channelStates[powerChannelIndex].temperature, tickCount, period);
                } else if (g_lastValueIndex == 6) {
                    // publish total on-time counter
                    uint32_t totalOnTime = ontime::g_moduleCounters[channelAddress.slotIndex].getTotalTime();
                    if (totalOnTime != g_channelStates[powerChannelIndex].totalOnTime) {
                        if (publishOnTimeCounter(powerChannelIndex, PUB_TOPIC_DCPSUPPLY_TOTAL_ONTIME, totalOnTime, true)) {
                            g_channelStates[powerChannelIndex].totalOnTime = totalOnTime;
                            if (g_publishing) {
                                return;
                            }
                        }
                    }
                } else if (g_lastValueIndex == 7) {
                    // publish last on-time counter
                    uint32_t lastOnTime = ontime::g_moduleCounters[channelAddress.slotIndex].getLastTime();
                    if (lastOnTime != g_channelStates[powerChannelIndex].lastOnTime) {
                        if (publishOnTimeCounter(powerChannelIndex, PUB_TOPIC_DCPSUPPLY_LAST_ONTIME, lastOnTime, true)) {
                            g_channelStates[powerChannelIndex].lastOnTime = lastOnTime;
                            if (g_publishing) {
                                return;
                            }
                        }
                    }
                }
            }

            if (++g_lastValueIndex == 8) {
                g_lastValueIndex = 0;
                if (++g_lastChannelIndex == CH_NUM) {
                    g_lastChannelIndex = 0;
                }
            }
        }

		mqtt_sync(&g_client);
    }

    else if (g_connectionState == CONNECTION_STATE_ETHERNET_NOT_READY) {
        g_ethernetReadyTime = millis();
        setState(CONNECTION_STATE_STARTING);
    }

    else if (g_connectionState == CONNECTION_STATE_ETHERNET_NOT_CONNECTED) {

        mqtt_disconnect(&g_client);

        g_ethernetReadyTime = millis();
        setState(CONNECTION_STATE_STARTING);
    }

    else if (g_connectionState == CONNECTION_STATE_STARTING) {
        if (millis() - g_ethernetReadyTime > CONF_STARTING_TIMEOUT_MS) {
            setState(CONNECTION_STATE_IDLE);
        }
    }

    else if (g_connectionState == CONNECTION_STATE_IDLE) {
        if (persist_conf::devConf.mqttEnabled) {
            setState(CONNECTION_STATE_CONNECT);
        }
    }

    else if (g_connectionState == CONNECTION_STATE_CONNECT) {

        char port[16];
        snprintf(port, sizeof(port), "%d", persist_conf::devConf.mqttPort);
        g_sockfd = open_nb_socket(persist_conf::devConf.mqttHost, port);
        if (g_sockfd != -1) {
            /* initialize the client */
            mqtt_init(&g_client, g_sockfd, g_sendbuf, sizeof(g_sendbuf), g_recvbuf, sizeof(g_recvbuf), incomingPublishCallback);

            /* Ensure we have a clean session */
            uint8_t connect_flags = MQTT_CONNECT_CLEAN_SESSION;

            /* Send connection request to the broker. */
            mqtt_connect(&g_client, getClientId(), NULL, NULL, 0, persist_conf::devConf.mqttUsername, persist_conf::devConf.mqttPassword, connect_flags, 400);

            /* check that we don't have any errors */
            if (g_client.error == MQTT_OK) {
                setState(CONNECTION_STATE_CONNECTED);
            } else {
                setState(CONNECTION_STATE_ERROR);
                if (g_lastError != EEZ_MQTT_ERROR_CONNECT) {
                    g_lastError = EEZ_MQTT_ERROR_CONNECT;
                    DebugLogError(debug_log::LEVEL_BASIC, "mqtt", "connect error: %s", mqtt_error_str(g_client.error));
                }
            }
        } else {
            setState(CONNECTION_STATE_ERROR);
            if (g_lastError != EEZ_MQTT_ERROR_SOCKET) {
                g_lastError = EEZ_MQTT_ERROR_SOCKET;
                DebugLogError(debug_log::LEVEL_BASIC, "mqtt", "failed to open socket");
            }
        }
    }

    else if (g_connectionState == CONNECTION_STATE_DISCONNECT || g_connectionState == CONNECTION_STATE_RECONNECT) {

        mqtt_disconnect(&g_client);

        setState(CONNECTION_STATE_IDLE);

        if (g_connectionState == CONNECTION_STATE_RECONNECT) {
            setState(CONNECTION_STATE_CONNECT);
        }
    }

    else if (g_connectionState == CONNECTION_STATE_ERROR) {
        if (persist_conf::devConf.mqttEnabled) {
            if (tickCount - g_connectionStateChangedTickCount > RECONNECT_AFTER_ERROR_MS) {
                setState(CONNECTION_STATE_CONNECT);
            }
        }
    }

}

void reconnect() {
    if (persist_conf::devConf.mqttEnabled && !g_shutdownInProgress) {
        if (g_connectionState == CONNECTION_STATE_IDLE || g_connectionState == CONNECTION_STATE_ERROR) {
            setState(CONNECTION_STATE_CONNECT);
        } else {
            setState(CONNECTION_STATE_RECONNECT);
        }
    } else {
        if (g_connectionState != CONNECTION_STATE_IDLE && g_connectionState != CONNECTION_STATE_ERROR) {
            setState(CONNECTION_STATE_DISCONNECT);
        }
    }
}

void pushEvent(int16_t eventId, const char *text) {
    if (g_connectionState == CONNECTION_STATE_CONNECTED && publishEvent(eventId, text, true)) {
        return;
    }

    g_eventQueue.buffer[g_eventQueue.head].eventId = eventId;
    stringCopy(g_eventQueue.buffer[g_eventQueue.head].text, sizeof(g_eventQueue.buffer[g_eventQueue.head].text), text);

    // advance
    if (g_eventQueue.full) {
        g_eventQueue.tail = (g_eventQueue.tail + 1) % EVENT_QUEUE_SIZE;
    }
    g_eventQueue.head = (g_eventQueue.head + 1) % EVENT_QUEUE_SIZE;
    g_eventQueue.full = g_eventQueue.head == g_eventQueue.tail;
}

bool peekEvent(int16_t &eventId, const char *&text) {
    if (g_eventQueue.full || g_eventQueue.tail != g_eventQueue.head) {
        eventId = g_eventQueue.buffer[g_eventQueue.tail].eventId;
        text = g_eventQueue.buffer[g_eventQueue.tail].text;
        return true;
    }

    return false;
}

void removeEvent() {
    g_eventQueue.tail = (g_eventQueue.tail + 1) % EVENT_QUEUE_SIZE;
    g_eventQueue.full = false;
}

} // mqtt
} // eez
