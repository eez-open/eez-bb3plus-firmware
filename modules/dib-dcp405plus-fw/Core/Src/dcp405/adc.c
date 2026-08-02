#include "dcp405.h"

#include <memory.h>

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// Continuous ADC capture
//
// The ADS131A04 free-runs once WAKEUP is sent (end of ADS131_Init): DRDY
// (ADC_IRQ, PB2/EXTI2) pulses low every time a fresh 4-channel frame is
// ready, independently of anything the main loop or the comm with the master
// (spi.c, usb.c) is doing. HAL_GPIO_EXTI_Falling_Callback below
// reacts to that edge and starts a DMA-based SPI2 transfer to clock the
// frame out without blocking; HAL_SPI_TxRxCpltCallback (spi.c) finishes
// it via adc_capture_complete() by parsing the frame into adc_ring and
// bumping adc_write_seq. update_measurements() (dcp405.c) only ever reads the
// latest entry out of adc_ring - it never touches SPI2 or waits on DRDY itself.

// Only the latest entry is read (adc_get_latest), the ring just keeps the
// entry being read from being overwritten by the next capture.
#define ADC_RING_SIZE 16 // power of two - see the % ADC_RING_SIZE wrapping below

// All captured U_mon/I_mon values for adc_read_samples(): signed 24-bit little
// endian U_mon, followed by I_mon (ADC_SAMPLE_SIZE bytes per sample). 1024
// samples is 8 ms at 128 kSPS. Not sent to the master now (the raw ADC values
// benchmark was removed), kept for the raw field samples of the data logging
// above 1 kSPS.
#define ADC_SAMPLE_RING_SIZE 1024 // power of two
_Static_assert((ADC_SAMPLE_RING_SIZE & (ADC_SAMPLE_RING_SIZE - 1)) == 0, "ADC_SAMPLE_RING_SIZE must be a power of 2");

// adc_read_samples() doesn't read the oldest samples still in the ring, they
// could be overwritten by the ADC interrupt while being copied.
#define ADC_SAMPLE_READ_MARGIN 32

static uint8_t adc_sample_ring[ADC_SAMPLE_RING_SIZE][ADC_SAMPLE_SIZE];

static ADS131_Handle adc = {
    .hspi       = &hspi2,
    .cs_port    = ADC_CS_GPIO_Port,
    .cs_pin     = ADC_CS_Pin,
    .drdy_port  = ADC_IRQ_GPIO_Port,
    .drdy_pin   = ADC_IRQ_Pin,
};

static ADS131_Frame adc_ring[ADC_RING_SIZE];
static uint8_t adc_rx_raw[ADS_FRAME_BYTES];
static uint8_t adc_tx_zero[ADS_FRAME_BYTES];

// Bumped by HAL_SPI_TxRxCpltCallback (interrupt context) only after a frame
// has been fully written into adc_ring, so any code that reads
// adc_write_seq and then adc_ring[(seq - 1) % ADC_RING_SIZE] is guaranteed
// to see a complete frame - no lock needed, both are plain 32-bit/struct
// accesses on a single core.
static volatile uint32_t adc_write_seq;
static volatile bool adc_capture_busy;

// Sums of the U_mon and I_mon values captured since the last adc_read_mon(),
// for the measurement of the power channel core (channel.c).
static int64_t adc_mon_sum[2];
static uint32_t adc_mon_count;

static void adc_capture_init(void) {
    memset(adc_ring, 0, sizeof(adc_ring));
    memset(adc_tx_zero, 0, sizeof(adc_tx_zero));
    adc_write_seq = 0;
    adc_capture_busy = false;
}

void adc_init(void) {
    // Keep the DRDY (ADC_IRQ) interrupt disabled while ADS131_Init() brings
    // the ADC up: it does its own blocking, polled SPI2 transfers (including
    // its own wait on DRDY), and the WAKEUP command it sends near the end
    // starts the ADC free-running - DRDY edges would start arriving
    // immediately, before adc_capture_init() below has reset the ring buffer
    // for them, and concurrently with ADS131_Init()'s own SPI2 traffic.
    HAL_NVIC_DisableIRQ(ADC_IRQ_EXTI_IRQn);
    __HAL_GPIO_EXTI_CLEAR_IT(ADC_IRQ_Pin);

    if (ADS131_Init(&adc, ADS131_SPS_128000, ADC_NUM_CHANNELS) != HAL_OK) {
        Error_Handler();
    }

    adc_capture_init();

    __HAL_GPIO_EXTI_CLEAR_IT(ADC_IRQ_Pin);
    HAL_NVIC_EnableIRQ(ADC_IRQ_EXTI_IRQn);
}

// Interrupt context, called once the captured frame is parsed into
// adc_ring[adc_write_seq % ADC_RING_SIZE] and before adc_write_seq is bumped.
static void adc_store_sample(void) {
    const ADS131_Frame *frame = &adc_ring[adc_write_seq % ADC_RING_SIZE];
    uint8_t *sample = adc_sample_ring[adc_write_seq % ADC_SAMPLE_RING_SIZE];

    uint8_t *value;

    value = (uint8_t *)(frame->ch + 0);
    *sample++ = value[0];
    *sample++ = value[1];
    *sample++ = value[2];

    value = (uint8_t *)(frame->ch + 1);
    *sample++ = value[0];
    *sample++ = value[1];
    *sample++ = value[2];

    adc_mon_sum[0] += frame->ch[0];
    adc_mon_sum[1] += frame->ch[1];
    adc_mon_count++;

    // sample must be stored before adc_write_seq is bumped
    __DMB();
}

// Called from HAL_GPIO_EXTI_Falling_Callback on every DRDY falling edge.
static void adc_capture_start(void) {
#if 0
    if (adc_capture_busy) {
        // Previous SPI2 DMA transfer hasn't finished yet - drop this edge
        // rather than starting a second transfer on top of it.
        return;
    }
    adc_capture_busy = true;
    if (ADS131_StartFrameDMA(&adc, adc_tx_zero, adc_rx_raw) != HAL_OK) {
        adc_capture_busy = false;
    }
#else
    if (ADS131_StartFrame(&adc, adc_tx_zero, adc_rx_raw) == HAL_OK) {
		ADS131_ParseFrame(&adc, adc_rx_raw, &adc_ring[adc_write_seq % ADC_RING_SIZE]);
		adc_store_sample();
		adc_write_seq++;
    }
#endif
}

// Called from HAL_SPI_TxRxCpltCallback (hspi2 branch) once the SPI2 DMA
// transfer finishes.
void adc_capture_complete(void) {
    ADS131_EndFrameDMA(&adc);
    ADS131_ParseFrame(&adc, adc_rx_raw, &adc_ring[adc_write_seq % ADC_RING_SIZE]);
    adc_store_sample();
    adc_write_seq++;
    adc_capture_busy = false;
}

// Called from HAL_SPI_ErrorCallback (hspi2 branch).
void adc_capture_error(void) {
    ADS131_EndFrameDMA(&adc);
    adc_capture_busy = false;
}

// Returns the most recently captured frame, if any frame has been captured
// since the caller's last call (tracked via *seq, e.g.
// global_vars.adc_last_seq). adc_write_seq - *seq is how many frames were
// captured in between, for a future version that walks all of them (as long
// as that count doesn't exceed ADC_RING_SIZE) instead of just the latest.
bool adc_get_latest(ADS131_Frame *out, uint32_t *seq) {
    uint32_t writeSeq = adc_write_seq;
    if (writeSeq == *seq) {
        return false;
    }
    *out = adc_ring[(writeSeq - 1) % ADC_RING_SIZE];
    *seq = writeSeq;
    return true;
}

// Copies the U_mon/I_mon values captured since *seq (tracked by the caller,
// starts at 0) to out, ADC_SAMPLE_SIZE bytes per sample (signed 24-bit little
// endian U_mon, then I_mon), at most max_samples samples. Returns the number of
// samples copied and advances *seq past them. If the caller fell too
// far behind, the oldest values are skipped (lost) and their number is added
// to *skipped.
uint32_t adc_read_samples(uint32_t *seq, uint8_t *out, uint32_t max_samples, uint32_t *skipped) {
    uint32_t write_seq = adc_write_seq;

    // see adc_store_sample()
    __DMB();

    uint32_t read_seq = *seq;
    if (write_seq - read_seq > ADC_SAMPLE_RING_SIZE - ADC_SAMPLE_READ_MARGIN) {
        uint32_t oldest_seq = write_seq - (ADC_SAMPLE_RING_SIZE - ADC_SAMPLE_READ_MARGIN);
        *skipped += oldest_seq - read_seq;
        read_seq = oldest_seq;
    }

    uint32_t n = write_seq - read_seq;
    if (n > max_samples) {
        n = max_samples;
    }

    // copy, in two parts if it wraps
    uint32_t start = read_seq % ADC_SAMPLE_RING_SIZE;
    uint32_t n1 = ADC_SAMPLE_RING_SIZE - start;
    if (n1 > n) {
        n1 = n;
    }
    memcpy(out, adc_sample_ring[start], n1 * ADC_SAMPLE_SIZE);
    memcpy(out + n1 * ADC_SAMPLE_SIZE, adc_sample_ring[0], (n - n1) * ADC_SAMPLE_SIZE);

    *seq = read_seq + n;
    return n;
}

// Average of the U_mon and I_mon values captured since the last call and
// their number, returns false if there are none.
bool adc_read_mon(float *u_mon, float *i_mon, uint32_t *count) {
    HAL_NVIC_DisableIRQ(ADC_IRQ_EXTI_IRQn);
    int64_t u_sum = adc_mon_sum[0];
    int64_t i_sum = adc_mon_sum[1];
    uint32_t n = adc_mon_count;
    adc_mon_sum[0] = 0;
    adc_mon_sum[1] = 0;
    adc_mon_count = 0;
    HAL_NVIC_EnableIRQ(ADC_IRQ_EXTI_IRQn);

    if (n == 0) {
        return false;
    }

    *u_mon = (float)u_sum / n;
    *i_mon = (float)i_sum / n;
    *count = n;
    return true;
}

// Number of frames captured so far (wraps around), used for the ADC sample
// rate measurement.
uint32_t adc_get_write_seq(void) {
    return adc_write_seq;
}

void HAL_GPIO_EXTI_Falling_Callback(uint16_t GPIO_Pin) {
    if (GPIO_Pin == ADC_IRQ_Pin) {
        //HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, GPIO_PIN_SET);

        adc_capture_start();

        //HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, GPIO_PIN_RESET);
    }
}
