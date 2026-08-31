#include <stdint.h>

#include <bb3/sysmcu.h>

bool g_persistConfReady = false;

// user sw
bool g_user_sw1;
bool g_user_sw2;
bool g_user_sw3;
bool g_user_sw4;

// encoder
int32_t g_encoder_value;
bool g_encoder_sw;

bool g_touch_irq;

uint32_t g_debugSysmcuSpiSuccess;
uint32_t g_debugSysmcuSpiError;
