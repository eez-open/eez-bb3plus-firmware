#include "dcp405.h"
#include <stdio.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// IOEXP PCAL9722 on SPI3 (spi3.c): output ports 0 and 1, input port 2 (the
// pins are in dcp405.h). hw.c sets the outputs and reads the inputs.

#define REG_INPUT_PORT_0     0x00
#define REG_INPUT_PORT_1     0x01
#define REG_INPUT_PORT_2     0x02

#define REG_OUTPUT_PORT_0    0x04
#define REG_OUTPUT_PORT_1    0x05
#define REG_OUTPUT_PORT_2    0x06

#define REG_CONF_PORT_0      0x0C
#define REG_CONF_PORT_1      0x0D
#define REG_CONF_PORT_2      0x0E

#define REG_INPUT_LATCH_2    0x4A

#define REG_INTERRUPT_MASK_0 0x54
#define REG_INTERRUPT_MASK_1 0x55
#define REG_INTERRUPT_MASK_2 0x56

// the IOEXP answered at init, the module test (hw_is_test_ok)
static bool ioexp_ok;

// the configuration registers 0..2 as written at init and as read back: SPI
// has no acknowledge, the IOEXP answered when they are the same
static const uint8_t conf_written[3] = {
    0x00, // all outputs
    0x00, // all outputs
    0x3F  // all inputs
};
static uint8_t conf_read[3];

// output ports 0 and 1 as set, and as last written to the IOEXP (0xFF before
// the first write)
static uint8_t outputs[2];
static uint8_t written_outputs[2] = { 0xFF, 0xFF };

// input port 2, read by ioexp_tick
static uint8_t inputs;

// OVP_FAULT is latched (REG_INPUT_LATCH_2): a low pulse stays in the input
// port until it is read. Every read of the input port (also the diagnostics)
// sets this, ioexp_take_ovp_fault clears it.
static bool ovp_fault_seen;

static void store_inputs(uint8_t value) {
    inputs = value;
    if ((value & INPUT_OVP_FAULT) == 0) {
        ovp_fault_seen = true;
    }
}

#if IOEXP_DIAG
#define IOEXP_DIAG_SPI_ERROR       (1U << 0)
#define IOEXP_DIAG_OUTPUT_0        (1U << 1)
#define IOEXP_DIAG_OUTPUT_1        (1U << 2)
#define IOEXP_DIAG_CONF_0          (1U << 3)
#define IOEXP_DIAG_CONF_1          (1U << 4)
#define IOEXP_DIAG_CONF_2          (1U << 5)
#define IOEXP_DIAG_INTERRUPT_MASK  (1U << 6)

// for the debugger
static struct {
    uint8_t flags;
    uint8_t spi_error_count;
    uint8_t expected;
    uint8_t actual;
    uint32_t last_check_tick;
} ioexp_diag;

static void record_spi_error(void) {
    ioexp_diag.flags |= IOEXP_DIAG_SPI_ERROR;
    if (ioexp_diag.spi_error_count != UINT8_MAX) {
        ioexp_diag.spi_error_count++;
    } else {
        ioexp_diag.spi_error_count = 1;
    }
}

static void record_mismatch(uint8_t flag, uint8_t expected, uint8_t actual) {
    ioexp_diag.flags |= flag;
    ioexp_diag.expected = expected;
    ioexp_diag.actual = actual;
}
#endif

// One transfer with the IOEXP: tx[0] gets the device address with the
// read/write bit, rx gets the bytes read (NULL to write). The DAC tick (TIM6)
// is held off, it uses SPI3 too.
static HAL_StatusTypeDef transfer(uint8_t *tx, uint8_t *rx, uint16_t size) {
    HAL_NVIC_DisableIRQ(TIM6_IRQn);

    spi3_select_ioexp();

    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_RESET);

    tx[0] = 0x40 | (rx ? 0x01 : 0x00);

    HAL_StatusTypeDef status = rx ?
        HAL_SPI_TransmitReceive(&hspi3, tx, rx, size, SPI_TIMEOUT) :
        HAL_SPI_Transmit(&hspi3, tx, size, SPI_TIMEOUT);

    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_SET);

    HAL_NVIC_EnableIRQ(TIM6_IRQn);

#if IOEXP_DIAG
    if (status != HAL_OK) {
        record_spi_error();
    }
#endif

    return status;
}

static HAL_StatusTypeDef read_register(uint8_t reg, uint8_t *value) {
    uint8_t data[] = { 0, reg, 0x00 };
    uint8_t result[sizeof(data)] = {};
    HAL_StatusTypeDef status = transfer(data, result, sizeof(data));
    *value = result[2];
    return status;
}

static void read_inputs(void) {
    if (!ioexp_ok) {
        return;
    }

    uint8_t value;
    if (read_register(REG_INPUT_PORT_2, &value) == HAL_OK) {
        store_inputs(value);
    }
}

// Writes the output ports that changed. A failed write is tried again at the
// next ioexp_tick.
static void write_outputs(void) {
    if (!ioexp_ok) {
        return;
    }

    for (uint8_t port = 0; port < 2; port++) {
        if (written_outputs[port] != outputs[port]) {
            uint8_t data[] = { 0, (uint8_t)(REG_OUTPUT_PORT_0 + port), outputs[port] };
            if (transfer(data, NULL, sizeof(data)) == HAL_OK) {
                written_outputs[port] = outputs[port];
            }
        }
    }
}

#if IOEXP_DIAG
static void check(void) {
    uint8_t output_data[] = { 0, REG_OUTPUT_PORT_0, 0, 0 };
    uint8_t output_result[sizeof(output_data)] = {};
    if (transfer(output_data, output_result, sizeof(output_data)) == HAL_OK) {
        if (output_result[2] != outputs[0]) {
            record_mismatch(IOEXP_DIAG_OUTPUT_0, outputs[0], output_result[2]);
        }
        if (output_result[3] != outputs[1]) {
            record_mismatch(IOEXP_DIAG_OUTPUT_1, outputs[1], output_result[3]);
        }
    }

    static const uint8_t expected_config[] = { 0x00, 0x00, 0x3F };
    static const uint8_t config_flags[] = {
        IOEXP_DIAG_CONF_0,
        IOEXP_DIAG_CONF_1,
        IOEXP_DIAG_CONF_2
    };
    uint8_t config_data[] = { 0, REG_CONF_PORT_0, 0, 0, 0 };
    uint8_t config_result[sizeof(config_data)] = {};
    if (transfer(config_data, config_result, sizeof(config_data)) == HAL_OK) {
        for (size_t i = 0; i < sizeof(expected_config); i++) {
            if (config_result[i + 2] != expected_config[i]) {
                record_mismatch(config_flags[i], expected_config[i], config_result[i + 2]);
            }
        }
    }

    uint8_t mask_data[] = { 0, REG_INTERRUPT_MASK_0, 0, 0, 0 };
    uint8_t mask_result[sizeof(mask_data)] = {};
    if (transfer(mask_data, mask_result, sizeof(mask_data)) == HAL_OK) {
        for (size_t i = 2; i < sizeof(mask_result); i++) {
            if (mask_result[i] != 0) {
                record_mismatch(IOEXP_DIAG_INTERRUPT_MASK, 0, mask_result[i]);
            }
        }
    }

    ioexp_diag.last_check_tick = HAL_GetTick();
}
#endif

void ioexp_init(void) {
    // SET_DP (the output is disabled) and the high current range
    outputs[0] = OUTPUT_SET_DP | OUTPUT_CURR_HI;
    outputs[1] = 0;

    uint8_t conf[2 + sizeof(conf_written)] = { 0, REG_CONF_PORT_0 };
    memcpy(conf + 2, conf_written, sizeof(conf_written));
    if (transfer(conf, NULL, sizeof(conf)) != HAL_OK) {
        return;
    }

    uint8_t interrupt_mask[] = {
        0,
        REG_INTERRUPT_MASK_0,
        0x00,
        0x00,
        0x00
    };
    if (transfer(interrupt_mask, NULL, sizeof(interrupt_mask)) != HAL_OK) {
        return;
    }

    // a short OVP_FAULT pulse clears the output enable flip-flop, the poll
    // has to see it
    uint8_t input_latch[] = { 0, REG_INPUT_LATCH_2, INPUT_OVP_FAULT };
    if (transfer(input_latch, NULL, sizeof(input_latch)) != HAL_OK) {
        return;
    }

    // one register per read, like the input port
    for (uint8_t i = 0; i < sizeof(conf_read); i++) {
        if (read_register((uint8_t)(REG_CONF_PORT_0 + i), &conf_read[i]) != HAL_OK) {
            return;
        }
    }
    if (memcmp(conf_read, conf_written, sizeof(conf_written)) != 0) {
        return;
    }

    ioexp_ok = true;

    read_inputs();
    write_outputs();
#if IOEXP_DIAG
    check();
#endif
}

bool ioexp_is_ok(void) {
    return ioexp_ok;
}

// The configuration read back at init, the input port (read now, also when
// the IOEXP didn't answer at init) and the output ports as last written.
void ioexp_diag_line(char *buffer, size_t size) {
    uint8_t input;
    if (read_register(REG_INPUT_PORT_2, &input) != HAL_OK) {
        input = 0;
    } else if (ioexp_ok) {
        // the read clears a latched OVP_FAULT
        store_inputs(input);
    }
    snprintf(buffer, size, "IOEXP=%s CONF=%02X%02X%02X IN=%02X OUT=%02X%02X", ioexp_ok ? "OK" : "NOT_FOUND",
        conf_read[0], conf_read[1], conf_read[2], input, written_outputs[0], written_outputs[1]);
}

void ioexp_set_outputs(uint8_t port, uint8_t mask, uint8_t bits) {
    outputs[port] = (uint8_t)((outputs[port] & ~mask) | (bits & mask));
    write_outputs();
}

uint8_t ioexp_get_inputs(void) {
    return inputs;
}

bool ioexp_take_ovp_fault(void) {
    bool seen = ovp_fault_seen;
    ovp_fault_seen = false;
    return seen;
}

void ioexp_tick(void) {
    read_inputs();
    write_outputs();

#if IOEXP_DIAG
    if (HAL_GetTick() - ioexp_diag.last_check_tick >= IOEXP_DIAG_INTERVAL) {
        check();
    }
#endif
}
