#ifndef DIN_H
#define DIN_H

////////////////////////////////////////////////////////////////////////////////
// din.c - the digital inputs DIN1 .. DIN8. Each one can be turned off: then it is
// low for BB3+, whatever is on the pin. The UART (DIN1) and the SPI master (DIN2)
// get their pin also when it is off.
//
// Over-voltage protection: the clamps of all the digital lines have one detector
// (hw_is_clamped). When it trips, all the inputs are blocked, for BB3+, the UART
// and the SPI master, until the protection is cleared. The firmware can't
// disconnect a pin, so the voltage stays on it until the user takes it away.

#include "module.h"

#define DIN_ALL ((1 << NUM_DIN) - 1)

void din_init(void);
// *RST: all on, the protection cleared if the voltage is gone
void din_reset(void);
// the over-voltage protection
void din_tick(void);

// the inputs that are on, bit 0 - DIN1
void din_set_enabled(uint8_t pins);
uint8_t din_get_enabled(void);

// The state of the inputs, the ones that are off 0. All 0 while they are blocked.
uint8_t din_read(void);
// The same for the state read before (hw_din_read), also from an interrupt.
uint8_t din_mask(uint8_t state);

// The clamps conduct, or did in the last second.
bool din_is_over_voltage(void);
// The protection tripped: the inputs are blocked.
bool din_is_tripped(void);
// The inputs that were high while the clamps conducted, bit 0 - DIN1: the voltage
// is on one of them. 0 - it is on another line: a digital output or I2C.
uint8_t din_get_tripped_pins(void);
// Unblocks the inputs. false, and nothing changes, while the voltage is there.
bool din_clear_protection(void);

#endif // DIN_H
