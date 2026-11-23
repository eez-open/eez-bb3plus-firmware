#ifndef HARDWARE_H
#define HARDWARE_H

#include <stdbool.h>
#include <stdint.h>

// The hardware of the module. On a real board these functions drive a DAC, an
// output switch and an ADC. In this example hardware_sim.c simulates all of
// that, so that is the file you replace with your own drivers.

// The ADC takes this many readings per second. The hardware calls
// output_tick() (trigger.c) at the same rate, on a real board from a timer
// interrupt, and streams_on_reading() (streams.c) with each reading, on a
// real board from the ADC interrupt.
#define READINGS_PER_SECOND 10000

// The ADC is 24 bit, signed: a reading of RAW_MAX is the full scale of the
// channel.
#define RAW_BITS 24
#define RAW_MAX 8388607
#define U_FULL_SCALE 50.0f
#define I_FULL_SCALE 6.25f

// Milliseconds since the start
uint32_t hw_tick_ms(void);

// The output switch
void hw_set_output(bool enable);

// The DACs: the voltage and the current the power stage regulates to
void hw_set_levels(float u, float i);

// The power stage regulates the current (constant current), not the voltage
bool hw_is_cc(void);

float hw_read_temperature(void);

// The unique device ID of the MCU, for the serial number (SYSTem:SNO?), e.g.
// HAL_GetUIDw0 to HAL_GetUIDw2 on STM32
void hw_get_unique_id(uint32_t id[3]);

// The digital input pins, bit 0 is the first pin
uint8_t hw_read_din(void);

// The sync pulse came now: returns the number of the readings taken before it
// and sets the part of the reading in progress (0 to 1)
uint32_t hw_sync_position(float *fraction);

#endif // HARDWARE_H
