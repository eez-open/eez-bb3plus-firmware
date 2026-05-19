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

#define IOEXP_DIAG_SPI_ERROR       (1U << 0)
#define IOEXP_DIAG_OUTPUT_0        (1U << 1)
#define IOEXP_DIAG_OUTPUT_1        (1U << 2)
#define IOEXP_DIAG_CONF_0          (1U << 3)
#define IOEXP_DIAG_CONF_1          (1U << 4)
#define IOEXP_DIAG_CONF_2          (1U << 5)
#define IOEXP_DIAG_INTERRUPT_MASK  (1U << 6)

//
extern uint32_t g_debugDIB1Tick;
extern uint32_t g_debugDIB1WaitForIrq;
extern uint32_t g_debugDIB1SpiSuccess;
extern uint32_t g_debugDIB1SpiError;
extern uint8_t g_debugDIB1IoexpDiagFlags;
extern uint8_t g_debugDIB1IoexpSpiErrorCount;
extern uint8_t g_debugDIB1IoexpDiagExpected;
extern uint8_t g_debugDIB1IoexpDiagActual;

#ifdef __cplusplus
}
#endif
