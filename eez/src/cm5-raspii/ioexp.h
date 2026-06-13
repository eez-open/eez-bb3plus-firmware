#pragma once

// TCA9554A IO expander: user switches (bits 0-3), touch IRQ (bit 5), touch WAKE output (bit 6)

void ioexp_init();
void ioexp_tick();
