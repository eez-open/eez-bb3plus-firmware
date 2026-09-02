/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_SPI_DEVICE "/dev/spidev5.0"
#define DEFAULT_GPIO_CHIP "/dev/gpiochip0"
#define DEFAULT_IRQ_OFFSET 19U
#define DIB_SYNC_OFFSET 27U
#define SPI_SPEED_HZ 4687500U
#define DCP405_PLUS_TAG 0x43A2D57CU
#define DCP_TAG_OFFSET 0U
#define DCP_FLAGS_OFFSET 4U
#define DCP_PACKET_SIZE 812U
#define SPI_TRANSFER_SIZE (DCP_PACKET_SIZE + 1U)
#define READY_POLL_NS 1000000L
#define REPORT_INTERVAL_NS 1000000000LL

#define DCP_STATUS_RSENSE_ERR (1U << 3)
#define DCP_STATUS_PWRGOOD (1U << 4)
#define DCP_STATUS_CC_ACTIVE (1U << 5)
#define DCP_STATUS_CV_ACTIVE (1U << 6)
#define DCP_STATUS_OVP_FAULT (1U << 7)
#define DCP_STATUS_MASK (DCP_STATUS_RSENSE_ERR | DCP_STATUS_PWRGOOD | \
						 DCP_STATUS_CC_ACTIVE | DCP_STATUS_CV_ACTIVE | DCP_STATUS_OVP_FAULT)

static volatile sig_atomic_t keep_running = 1;

static void handle_signal(int signal_number) {
	(void)signal_number;
	keep_running = 0;
}

static uint8_t crc8_stm32(const uint8_t *data, size_t size) {
	uint8_t crc = 0;

	for (size_t index = 0; index < size; ++index) {
		crc ^= data[index];
		for (unsigned bit = 0; bit < 8; ++bit) {
			crc = (crc & 0x80U) != 0U ? (uint8_t)((crc << 1U) ^ 0x07U) : (uint8_t)(crc << 1U);
		}
	}

	return crc;
}

static int64_t elapsed_ns(const struct timespec *start, const struct timespec *end) {
	return (int64_t)(end->tv_sec - start->tv_sec) * REPORT_INTERVAL_NS +
		   (end->tv_nsec - start->tv_nsec);
}

static int parse_irq_offset(const char *text, unsigned *offset) {
	char *end;
	errno = 0;
	unsigned long value = strtoul(text, &end, 0);
	if (errno != 0 || *text == '\0' || *end != '\0' || value > UINT32_MAX) {
		return -1;
	}

	*offset = (unsigned)value;
	return 0;
}

static int open_spi(const char *device) {
	int fd = open(device, O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		fprintf(stderr, "Cannot open SPI device %s: %s\n", device, strerror(errno));
		return -1;
	}

	uint32_t mode = SPI_MODE_0;
	uint8_t bits_per_word = 8;
	uint32_t speed_hz = SPI_SPEED_HZ;
	if (ioctl(fd, SPI_IOC_WR_MODE32, &mode) < 0 ||
		ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits_per_word) < 0 ||
		ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed_hz) < 0) {
		fprintf(stderr, "Cannot configure SPI device %s: %s\n", device, strerror(errno));
		close(fd);
		return -1;
	}

	return fd;
}

static int open_irq_line(const char *chip_path, unsigned offset) {
	int chip_fd = open(chip_path, O_RDONLY | O_CLOEXEC);
	if (chip_fd < 0) {
		fprintf(stderr, "Cannot open GPIO chip %s: %s\n", chip_path, strerror(errno));
		return -1;
	}

	struct gpiochip_info chip_info = {0};
	if (ioctl(chip_fd, GPIO_GET_CHIPINFO_IOCTL, &chip_info) < 0) {
		fprintf(stderr, "Cannot inspect GPIO chip %s: %s\n", chip_path, strerror(errno));
		close(chip_fd);
		return -1;
	}
	if (offset >= chip_info.lines) {
		fprintf(stderr, "GPIO offset %u is outside %s (%u lines)\n", offset, chip_path, chip_info.lines);
		close(chip_fd);
		return -1;
	}

	struct gpio_v2_line_request request = {0};
	request.offsets[0] = offset;
	request.num_lines = 1;
	request.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING;
	snprintf(request.consumer, sizeof(request.consumer), "dcp405-spi-test");

	if (ioctl(chip_fd, GPIO_V2_GET_LINE_IOCTL, &request) < 0) {
		fprintf(stderr, "Cannot request GPIO %u from %s: %s\n", offset, chip_path, strerror(errno));
		close(chip_fd);
		return -1;
	}

	close(chip_fd);
	int flags = fcntl(request.fd, F_GETFL);
	if (flags < 0 || fcntl(request.fd, F_SETFL, flags | O_NONBLOCK) < 0) {
		fprintf(stderr, "Cannot configure GPIO %u events: %s\n", offset, strerror(errno));
		close(request.fd);
		return -1;
	}
	return request.fd;
}

static int read_irq(int irq_fd) {
	struct gpio_v2_line_values values = {
		.mask = 1,
	};

	if (ioctl(irq_fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) {
		return -1;
	}

	return (values.bits & 1U) != 0U;
}

static int consume_irq_rising_event(int irq_fd, bool *saw_rising_edge) {
	*saw_rising_edge = false;
	for (;;) {
		struct gpio_v2_line_event event;
		ssize_t size = read(irq_fd, &event, sizeof(event));
		if (size == (ssize_t)sizeof(event)) {
			if (event.id == GPIO_V2_LINE_EVENT_RISING_EDGE) {
				*saw_rising_edge = true;
			}
			continue;
		}
		if (size < 0 && errno == EINTR) {
			continue;
		}
		if (size < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			return 0;
		}

		errno = EIO;
		return -1;
	}
}

static int open_sync_line(const char *chip_path) {
	int chip_fd = open(chip_path, O_RDONLY | O_CLOEXEC);
	if (chip_fd < 0) {
		fprintf(stderr, "Cannot open GPIO chip %s: %s\n", chip_path, strerror(errno));
		return -1;
	}

	struct gpio_v2_line_request request = {0};
	request.offsets[0] = DIB_SYNC_OFFSET;
	request.num_lines = 1;
	request.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
	request.config.num_attrs = 1;
	request.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
	request.config.attrs[0].attr.values = 0;
	request.config.attrs[0].mask = 1;
	snprintf(request.consumer, sizeof(request.consumer), "dcp405-oe-sync");

	if (ioctl(chip_fd, GPIO_V2_GET_LINE_IOCTL, &request) < 0) {
		fprintf(stderr, "Cannot request DIB_SYNC GPIO %u from %s: %s\n",
				DIB_SYNC_OFFSET, chip_path, strerror(errno));
		close(chip_fd);
		return -1;
	}

	close(chip_fd);
	return request.fd;
}

static int set_gpio_value(int line_fd, bool high) {
	struct gpio_v2_line_values values = {
		.bits = high ? 1U : 0U,
		.mask = 1,
	};

	return ioctl(line_fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values);
}

static int pulse_sync(int sync_fd) {
	const struct timespec pulse_duration = {
		.tv_sec = 0,
		.tv_nsec = 1000000L,
	};

	if (set_gpio_value(sync_fd, true) < 0) {
		return -1;
	}

	nanosleep(&pulse_duration, NULL);
	return set_gpio_value(sync_fd, false);
}

static int transfer_packet(int spi_fd, const uint8_t *tx_packet, uint8_t *rx_packet) {
	uint8_t tx_buffer[SPI_TRANSFER_SIZE];
	uint8_t rx_buffer[SPI_TRANSFER_SIZE] = {0};
	memcpy(tx_buffer, tx_packet, DCP_PACKET_SIZE);
	tx_buffer[DCP_PACKET_SIZE] = crc8_stm32(tx_buffer, DCP_PACKET_SIZE);

	struct spi_ioc_transfer transfer = {
		.tx_buf = (uintptr_t)tx_buffer,
		.rx_buf = (uintptr_t)rx_buffer,
		.len = sizeof(tx_buffer),
		.speed_hz = SPI_SPEED_HZ,
		.bits_per_word = 8,
	};

	int result = ioctl(spi_fd, SPI_IOC_MESSAGE(1), &transfer);
	if (result < 0) {
		return -1;
	}
	if ((size_t)result != sizeof(tx_buffer)) {
		errno = EIO;
		return -1;
	}
	if (crc8_stm32(rx_buffer, DCP_PACKET_SIZE) != rx_buffer[DCP_PACKET_SIZE]) {
		errno = EBADMSG;
		return -1;
	}

	memcpy(rx_packet, rx_buffer, DCP_PACKET_SIZE);
	return 0;
}

static uint32_t read_packet_tag(const uint8_t *packet) {
	uint32_t tag;
	memcpy(&tag, packet + DCP_TAG_OFFSET, sizeof(tag));
	return tag;
}

static void write_packet_tag(uint8_t *packet, uint32_t tag) {
	memcpy(packet + DCP_TAG_OFFSET, &tag, sizeof(tag));
}

static void report_packet_tag_once(const uint8_t *packet, bool *tag_reported) {
	if (!*tag_reported) {
		printf("tag: 0x%08" PRIX32 "\n", read_packet_tag(packet));
		fflush(stdout);
		*tag_reported = true;
	}
}

static void report_status_changes(uint8_t status, uint8_t *previous_status, bool *have_status) {
	static const struct {
		uint8_t mask;
		const char *name;
	} flags[] = {
		{DCP_STATUS_RSENSE_ERR, "RSENSE_ERR"},
		{DCP_STATUS_PWRGOOD, "PWRGOOD"},
		{DCP_STATUS_CC_ACTIVE, "CC_ACTIVE"},
		{DCP_STATUS_CV_ACTIVE, "CV_ACTIVE"},
		{DCP_STATUS_OVP_FAULT, "OVP_FAULT"},
	};

	status &= DCP_STATUS_MASK;
	uint8_t changed;
	if (!*have_status) {
		*have_status = true;
		changed = DCP_STATUS_MASK;
	} else {
		changed = status ^ *previous_status;
	}

	for (size_t index = 0; index < sizeof(flags) / sizeof(flags[0]); ++index) {
		if ((changed & flags[index].mask) != 0U) {
			printf("%s: %u\n", flags[index].name, (status & flags[index].mask) != 0U ? 1U : 0U);
		}
	}
	if (changed != 0U) {
		fflush(stdout);
	}
	*previous_status = status;
}

static void print_usage(const char *program) {
	fprintf(stderr, "Usage: %s [oe_on|oe_off] [SPI_DEVICE [GPIO_CHIP [IRQ_OFFSET]]]\n", program);
	fprintf(stderr, "Defaults: %s %s %u\n", DEFAULT_SPI_DEVICE, DEFAULT_GPIO_CHIP, DEFAULT_IRQ_OFFSET);
}

int main(int argc, char **argv) {
	if (argc > 1 && strcmp(argv[1], "--help") == 0) {
		print_usage(argv[0]);
		return EXIT_SUCCESS;
	}

	int oe_value = -1;
	int first_device_arg = 1;
	if (argc > 1 && strcmp(argv[1], "oe_on") == 0) {
		oe_value = 1;
		first_device_arg = 2;
	} else if (argc > 1 && strcmp(argv[1], "oe_off") == 0) {
		oe_value = 0;
		first_device_arg = 2;
	}

	int device_arg_count = argc - first_device_arg;
	if (device_arg_count > 3) {
		print_usage(argv[0]);
		return EXIT_FAILURE;
	}

	const char *spi_device = device_arg_count > 0 ? argv[first_device_arg] : DEFAULT_SPI_DEVICE;
	const char *gpio_chip = device_arg_count > 1 ? argv[first_device_arg + 1] : DEFAULT_GPIO_CHIP;
	unsigned irq_offset = DEFAULT_IRQ_OFFSET;
	if (device_arg_count > 2 && parse_irq_offset(argv[first_device_arg + 2], &irq_offset) < 0) {
		fprintf(stderr, "Invalid IRQ offset: %s\n", argv[first_device_arg + 2]);
		print_usage(argv[0]);
		return EXIT_FAILURE;
	}

	int spi_fd = open_spi(spi_device);
	if (spi_fd < 0) {
		return EXIT_FAILURE;
	}
	int irq_fd = open_irq_line(gpio_chip, irq_offset);
	if (irq_fd < 0) {
		close(spi_fd);
		return EXIT_FAILURE;
	}
	int sync_fd = -1;
	if (oe_value >= 0) {
		sync_fd = open_sync_line(gpio_chip);
		if (sync_fd < 0) {
			close(irq_fd);
			close(spi_fd);
			return EXIT_FAILURE;
		}
	}

	struct sigaction action = {0};
	action.sa_handler = handle_signal;
	sigemptyset(&action.sa_mask);
	sigaction(SIGINT, &action, NULL);
	sigaction(SIGTERM, &action, NULL);

	printf("Polling DCP405+ on %s at %.4f MHz (IRQ %s:%u); press Ctrl-C to stop.\n",
		   spi_device, SPI_SPEED_HZ / 1000000.0, gpio_chip, irq_offset);

	uint8_t tx_packet[DCP_PACKET_SIZE] = {0};
	uint8_t rx_packet[DCP_PACKET_SIZE];
	write_packet_tag(tx_packet, DCP405_PLUS_TAG);
	if (oe_value > 0) {
		tx_packet[DCP_FLAGS_OFFSET] |= 1U;
	}
	bool oe_transfer_pending = oe_value >= 0;
	bool sync_pulse_pending = false;
	bool tag_reported = false;
	bool wait_for_irq_high = false;
	bool have_status = false;
	uint8_t previous_status = 0;
	uint64_t cycles = 0;
	uint64_t errors = 0;
	struct timespec report_start;
	clock_gettime(CLOCK_MONOTONIC, &report_start);
	const struct timespec poll_delay = {
		.tv_sec = 0,
		.tv_nsec = READY_POLL_NS,
	};

	while (keep_running) {
		bool saw_irq_rising_edge;
		if (consume_irq_rising_event(irq_fd, &saw_irq_rising_edge) < 0) {
			fprintf(stderr, "Cannot read DCP405+ IRQ event: %s\n", strerror(errno));
			break;
		}
		int irq_value = read_irq(irq_fd);
		if (irq_value < 0) {
			fprintf(stderr, "Cannot read DCP405+ IRQ: %s\n", strerror(errno));
			break;
		}
		if (wait_for_irq_high) {
			if (irq_value != 0 || saw_irq_rising_edge) {
				wait_for_irq_high = false;
			}
			nanosleep(&poll_delay, NULL);
		} else if (irq_value == 0) {
			if (sync_pulse_pending) {
				if (pulse_sync(sync_fd) < 0) {
					fprintf(stderr, "Cannot pulse DIB_SYNC GPIO %u: %s\n",
							DIB_SYNC_OFFSET, strerror(errno));
					break;
				}
				printf("OE %s; pulsed DIB_SYNC GPIO %u.\n",
					   oe_value != 0 ? "enabled" : "disabled", DIB_SYNC_OFFSET);
				sync_pulse_pending = false;
			}

			if (transfer_packet(spi_fd, tx_packet, rx_packet) == 0) {
				uint32_t tag = read_packet_tag(rx_packet);
				report_packet_tag_once(rx_packet, &tag_reported);
				if (tag == DCP405_PLUS_TAG) {
					++cycles;
					report_status_changes(rx_packet[DCP_FLAGS_OFFSET], &previous_status, &have_status);
					if (oe_transfer_pending) {
						oe_transfer_pending = false;
						sync_pulse_pending = true;
					}
				} else {
					++errors;
				}
			} else {
				++errors;
			}
			wait_for_irq_high = true;
		} else {
			nanosleep(&poll_delay, NULL);
		}

		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		int64_t interval_ns = elapsed_ns(&report_start, &now);
		if (interval_ns >= REPORT_INTERVAL_NS) {
			double interval_seconds = interval_ns / (double)REPORT_INTERVAL_NS;
			printf("%" PRIu64 " cycles in %.3f s (%.1f cycles/s), %" PRIu64 " errors\n",
				   cycles, interval_seconds, cycles / interval_seconds, errors);
			fflush(stdout);
			cycles = 0;
			errors = 0;
			report_start = now;
		}
	}

	if (sync_fd >= 0) {
		set_gpio_value(sync_fd, false);
		close(sync_fd);
	}
	close(irq_fd);
	close(spi_fd);
	return EXIT_SUCCESS;
}
