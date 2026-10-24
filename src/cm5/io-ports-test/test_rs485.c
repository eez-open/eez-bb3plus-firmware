/*
 * test_rs485.c
 *
 * Test a BB3+ RS485 port with a remote RS485 echo peer, bit-banged in
 * userspace via libgpiod v2.
 *
 * The RS485 pins (GPIO34 TX, GPIO35 RX) are not reachable by any kernel
 * UART driver: the RP1 PIO block only covers GPIO0-27
 * (RP1_PIO_GPIO_COUNT = 28), and hardware UART1 cannot be routed to these
 * pins. This tool therefore bit-bangs 8N1 directly through the GPIO
 * lines, using GPIO16 as RS485_TX_EN (DE).
 *
 * Build:
 *   cc -O2 -Wall -Wextra -o test_rs485 test_rs485.c -lgpiod
 *
 * Notes on this port vs. the original Python version:
 *  - recv() uses a single perf-style monotonic anchor per byte and
 *    computes each sample point as an absolute offset from that anchor
 *    (mirroring how send() already built its timeline), instead of
 *    chaining relative sleeps that accumulate drift. It also waits out
 *    the stop bit explicitly before re-arming edge detection.
 *  - send() now actually uses the measured set_value() overhead: if it
 *    is too large relative to the bit period at the requested baud rate,
 *    the program refuses to run rather than silently transmitting
 *    garbage timing.
 */

#include <errno.h>
#include <gpiod.h>
#include <getopt.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define TX_PIN 34
#define RX_PIN 35
#define DE_PIN 16

/* ------------------------------------------------------------------ */
/* Timing helpers                                                      */
/* ------------------------------------------------------------------ */

static double now_monotonic(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void busy_wait_until(double target)
{
    while (now_monotonic() < target) {
        /* spin */
    }
}

/* ------------------------------------------------------------------ */
/* CLI options                                                         */
/* ------------------------------------------------------------------ */

struct cli_options {
    long baud;
    double timeout;
    const char *payload;
    const char *chip;
    bool de_active_low;
};

static void print_usage(const char *prog)
{
    fprintf(stderr,
        "Usage: %s [--baud N] [--timeout SEC] [--payload STR] "
        "[--chip PATH] [--de-active-low]\n"
        "\n"
        "Test a BB3+ RS485 port with a remote echo peer (userspace bit-bang)\n"
        "\n"
        "  --baud N           baud rate (default: 115200)\n"
        "  --timeout SEC       overall receive timeout in seconds (default: 2.0)\n"
        "  --payload STR       ASCII payload to transmit "
        "(default: \"BB3 RS485 remote test\\r\\n\")\n"
        "  --chip PATH         GPIO chip holding the RS485 lines "
        "(default: /dev/gpiochip0)\n"
        "  --de-active-low     drive the transceiver with an active-low TX "
        "enable (default: active-high)\n",
        prog);
}

static int parse_args(int argc, char **argv, struct cli_options *opts)
{
    opts->baud = 115200;
    opts->timeout = 2.0;
    opts->payload = "BB3 RS485 remote test\r\n";
    opts->chip = "/dev/gpiochip0";
    opts->de_active_low = false;

    static struct option long_opts[] = {
        {"baud",          required_argument, NULL, 'b'},
        {"timeout",       required_argument, NULL, 't'},
        {"payload",       required_argument, NULL, 'p'},
        {"chip",          required_argument, NULL, 'c'},
        {"de-active-low", no_argument,       NULL, 'd'},
        {"help",          no_argument,       NULL, 'h'},
        {NULL, 0, NULL, 0},
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "b:t:p:c:dh", long_opts, NULL)) != -1) {
        switch (opt) {
        case 'b':
            opts->baud = strtol(optarg, NULL, 10);
            break;
        case 't':
            opts->timeout = strtod(optarg, NULL);
            break;
        case 'p':
            opts->payload = optarg;
            break;
        case 'c':
            opts->chip = optarg;
            break;
        case 'd':
            opts->de_active_low = true;
            break;
        case 'h':
            print_usage(argv[0]);
            exit(0);
        default:
            print_usage(argv[0]);
            return -1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* BitBangRs485                                                        */
/* ------------------------------------------------------------------ */

typedef struct {
    struct gpiod_line_request *req;
    double bit_time;
    enum gpiod_line_value de_active;
    enum gpiod_line_value de_inactive;
    double write_overhead;
} bitbang_rs485_t;

/* Frees everything it allocated along the way, regardless of where it fails. */
static int bitbang_init(bitbang_rs485_t *link, const char *chip_path,
                         long baud, bool de_active_low)
{
    memset(link, 0, sizeof(*link));
    link->bit_time = 1.0 / (double)baud;
    link->de_active = de_active_low ? GPIOD_LINE_VALUE_INACTIVE : GPIOD_LINE_VALUE_ACTIVE;
    link->de_inactive = de_active_low ? GPIOD_LINE_VALUE_ACTIVE : GPIOD_LINE_VALUE_INACTIVE;

    struct gpiod_chip *chip = gpiod_chip_open(chip_path);
    if (!chip) {
        fprintf(stderr, "ERROR: cannot open %s: %s\n", chip_path, strerror(errno));
        return -1;
    }

    int rc = -1;
    struct gpiod_line_settings *tx_settings = NULL;
    struct gpiod_line_settings *rx_settings = NULL;
    struct gpiod_line_settings *de_settings = NULL;
    struct gpiod_line_config *line_cfg = NULL;
    struct gpiod_request_config *req_cfg = NULL;

    tx_settings = gpiod_line_settings_new();
    rx_settings = gpiod_line_settings_new();
    de_settings = gpiod_line_settings_new();
    line_cfg = gpiod_line_config_new();
    req_cfg = gpiod_request_config_new();
    if (!tx_settings || !rx_settings || !de_settings || !line_cfg || !req_cfg) {
        fprintf(stderr, "ERROR: failed to allocate gpiod config objects\n");
        goto out;
    }

    /* TX idles high, like a UART line. */
    gpiod_line_settings_set_direction(tx_settings, GPIOD_LINE_DIRECTION_OUTPUT);
    gpiod_line_settings_set_output_value(tx_settings, GPIOD_LINE_VALUE_ACTIVE);

    gpiod_line_settings_set_direction(rx_settings, GPIOD_LINE_DIRECTION_INPUT);

    gpiod_line_settings_set_direction(de_settings, GPIOD_LINE_DIRECTION_OUTPUT);
    gpiod_line_settings_set_output_value(de_settings, link->de_inactive);

    unsigned int tx_offset = TX_PIN;
    unsigned int rx_offset = RX_PIN;
    unsigned int de_offset = DE_PIN;

    if (gpiod_line_config_add_line_settings(line_cfg, &tx_offset, 1, tx_settings) < 0 ||
        gpiod_line_config_add_line_settings(line_cfg, &rx_offset, 1, rx_settings) < 0 ||
        gpiod_line_config_add_line_settings(line_cfg, &de_offset, 1, de_settings) < 0) {
        fprintf(stderr, "ERROR: failed to add line settings: %s\n", strerror(errno));
        goto out;
    }

    gpiod_request_config_set_consumer(req_cfg, "test_rs485");

    link->req = gpiod_chip_request_lines(chip, req_cfg, line_cfg);
    if (!link->req) {
        fprintf(stderr, "ERROR: cannot request GPIO lines on %s: %s\n",
                chip_path, strerror(errno));
        goto out;
    }

    /* Measure set_value() overhead once so send() can sanity-check it
     * against the bit period before trusting the busy-wait timeline. */
    double t0 = now_monotonic();
    for (int i = 0; i < 1000; i++) {
        gpiod_line_request_set_value(link->req, TX_PIN, GPIOD_LINE_VALUE_INACTIVE);
        gpiod_line_request_set_value(link->req, TX_PIN, GPIOD_LINE_VALUE_ACTIVE);
    }
    link->write_overhead = (now_monotonic() - t0) / 2000.0;

    rc = 0;

out:
    gpiod_line_settings_free(tx_settings);
    gpiod_line_settings_free(rx_settings);
    gpiod_line_settings_free(de_settings);
    gpiod_line_config_free(line_cfg);
    gpiod_request_config_free(req_cfg);
    gpiod_chip_close(chip); /* line_request keeps its own reference */
    if (rc < 0 && link->req) {
        gpiod_line_request_release(link->req);
        link->req = NULL;
    }
    return rc;
}

static void bitbang_close(bitbang_rs485_t *link)
{
    if (link->req) {
        gpiod_line_request_release(link->req);
        link->req = NULL;
    }
}

/* Builds the full waveform as (value, duration) pairs up front, then
 * replays it against a single absolute timeline to avoid per-bit drift -
 * same approach as the original Python version. */
static int bitbang_send(bitbang_rs485_t *link, const uint8_t *payload, size_t len)
{
    /* Refuse to run if measured set_value() overhead eats too much of the
     * bit period: at that point the busy-wait loop below could return
     * with perf_counter() already past target on every single bit,
     * silently corrupting timing instead of raising an error. */
    if (link->write_overhead > link->bit_time * 0.2) {
        fprintf(stderr,
            "ERROR: set_value overhead (%.1f us) is too large relative to "
            "bit_time (%.1f us) at this baud rate\n",
            link->write_overhead * 1e6, link->bit_time * 1e6);
        return -1;
    }

    size_t n_events = len * 10; /* start + 8 data bits + stop, per byte */
    enum gpiod_line_value *values = malloc(n_events * sizeof(*values));
    if (!values) {
        fprintf(stderr, "ERROR: out of memory building send waveform\n");
        return -1;
    }

    size_t idx = 0;
    for (size_t b = 0; b < len; b++) {
        uint8_t byte = payload[b];
        values[idx++] = GPIOD_LINE_VALUE_INACTIVE; /* start bit */
        for (int i = 0; i < 8; i++) {
            values[idx++] = ((byte >> i) & 1) ? GPIOD_LINE_VALUE_ACTIVE
                                               : GPIOD_LINE_VALUE_INACTIVE;
        }
        values[idx++] = GPIOD_LINE_VALUE_ACTIVE; /* stop bit */
    }

    gpiod_line_request_set_value(link->req, DE_PIN, link->de_active);

    double t0 = now_monotonic();
    for (size_t i = 0; i < n_events; i++) {
        gpiod_line_request_set_value(link->req, TX_PIN, values[i]);
        double target = t0 + link->bit_time;
        busy_wait_until(target);
        t0 = target;
    }
    /* hold DE through half a bit past the stop bit, then release */
    busy_wait_until(t0 + link->bit_time * 0.5);

    gpiod_line_request_set_value(link->req, DE_PIN, link->de_inactive);

    free(values);
    return 0;
}

/* Anchors each byte's sampling schedule to a single monotonic timestamp
 * taken right after the falling edge is detected, and computes every
 * sample point as an absolute offset from that anchor (1.5 bit periods
 * for bit 0, +1 bit period per subsequent bit) rather than chaining
 * relative sleeps, which drift under polling/scheduling jitter. Waits
 * out the stop bit explicitly before re-arming edge detection so a
 * lingering line level can't be misread as the next start bit. */
static size_t bitbang_recv(bitbang_rs485_t *link, uint8_t *out, size_t length,
                            double timeout)
{
    size_t received = 0;
    double deadline = now_monotonic() + timeout;

    while (received < length && now_monotonic() < deadline) {
        /* wait for start bit (falling edge) */
        while (gpiod_line_request_get_value(link->req, RX_PIN) == GPIOD_LINE_VALUE_ACTIVE) {
            if (now_monotonic() >= deadline) {
                return received;
            }
        }

        double edge_time = now_monotonic(); /* anchor for this byte */

        uint8_t byte = 0;
        for (int i = 0; i < 8; i++) {
            double target = edge_time + link->bit_time * (1.5 + (double)i);
            busy_wait_until(target);
            if (gpiod_line_request_get_value(link->req, RX_PIN) == GPIOD_LINE_VALUE_ACTIVE) {
                byte |= (uint8_t)(1u << i);
            }
        }
        out[received++] = byte;

        /* wait out the stop bit before looking for the next start bit */
        busy_wait_until(edge_time + link->bit_time * 9.5);
    }
    return received;
}

/* ------------------------------------------------------------------ */
/* main                                                                 */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    struct cli_options opts;
    if (parse_args(argc, argv, &opts) < 0) {
        return 2;
    }

    size_t payload_len = strlen(opts.payload);
    const uint8_t *payload = (const uint8_t *)opts.payload;

    bitbang_rs485_t link;
    if (bitbang_init(&link, opts.chip, opts.baud, opts.de_active_low) < 0) {
        return 2;
    }

    uint8_t *received = malloc(payload_len);
    size_t n_received = 0;
    int status = 0;

    if (!received) {
        fprintf(stderr, "ERROR: out of memory\n");
        status = 2;
        goto cleanup;
    }

    if (bitbang_send(&link, payload, payload_len) < 0) {
        status = 2;
        goto cleanup;
    }

    n_received = bitbang_recv(&link, received, payload_len, opts.timeout);

    if (n_received != payload_len || memcmp(received, payload, payload_len) != 0) {
        printf("FAIL: RS485 loopback mismatch\n");
        printf("  transmitted: \"%s\"\n", opts.payload);
        printf("  received:    \"%.*s\"\n", (int)n_received, (const char *)received);
        status = 1;
        goto cleanup;
    }

    printf("PASS: RS485 returned %zu bytes correctly\n", payload_len);

cleanup:
    free(received);
    bitbang_close(&link);
    return status;
}