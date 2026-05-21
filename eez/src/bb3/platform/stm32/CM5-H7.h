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

extern int g_spiDoneDIB1;


#ifdef __cplusplus
}
#endif
