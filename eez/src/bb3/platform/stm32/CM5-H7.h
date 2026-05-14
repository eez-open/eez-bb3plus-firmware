#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void firmware_init(void);
void firmware_tick(void);

// mouse
extern bool g_mouse_pressed;
extern int g_mouse_x;
extern int g_mouse_y;

// touch
extern int g_last_touch_x;
extern int g_last_touch_y;
extern int g_last_touch_pressed;
struct TouchPoint {
    int x, y;
    bool pressed;
    uint32_t tick;
};
#define NUM_TOUCH_POINTS 120
extern TouchPoint g_touchPoints[NUM_TOUCH_POINTS];
extern uint32_t g_touch_cnt_rate;

// eth
extern bool eth_link_up;
extern bool eth_dhcp_done;
extern uint32_t eth_ip_addr;

//
extern bool g_ch1_on;
extern uint32_t g_ch1_u_set;
extern uint32_t g_ch1_i_set;
extern int32_t g_ch1_u_mon_dac;
extern int32_t g_ch1_i_mon_dac;
extern int32_t g_ch1_u_set_dac;
extern int32_t g_ch1_i_set_dac;

extern bool g_CV_ACTIVE;
extern bool g_CC_ACTIVE;

//
extern uint32_t g_debugDIB1SpiSuccess;
extern uint32_t g_debugDIB1SpiError;
extern uint32_t g_debugDIB1I2cError;

#ifdef __cplusplus
}
#endif
