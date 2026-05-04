#pragma once

void sysmcu_init();
void sysmcu_tick();

extern int g_spiDoneSYSMCU;

extern bool g_persistConfReady;

// user sw
extern bool g_user_sw1;
extern bool g_user_sw2;
extern bool g_user_sw3;
extern bool g_user_sw4;

// encoder
extern int32_t g_encoder_value;
extern bool g_encoder_sw;
extern uint32_t g_encoder_sel;

extern bool g_touch_irq;

extern uint32_t g_debugSysmcuSpiSuccess;
extern uint32_t g_debugSysmcuSpiError;

int test_sysmcu_bootloader(void);
int test_sysmcu_prog();
const char *test_sysmcu_prog_report();