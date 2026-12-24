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

#include <eez/conf-internal.h>

#if defined(EEZ_PLATFORM_CM5_RASPI)

// Firmware upload to a DIB module MCU through its STM32 system bootloader.
// The module is reset into the bootloader through SYSMCU (RESET and BOOT0 pins, sysmcu_dibAction), then programmed
// over USB DFU (DfuSe, ST AN3156) if a DFU device appears, otherwise over
// the DIB SPI (ST AN4286). The DCP405+ (STM32H503) has its SPI on pins the
// system bootloader doesn't use, it is reached over USB.

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/spi/spidev.h>
#include <linux/usbdevice_fs.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <string>
#include <vector>

#include <bb3/debug_log.h>
#include <bb3/system.h>
#include <bb3/platform/firmware_upload.h>

#include <eez-bb3plus-sysmcu-firmware/src/sysmcu_protocol.h>
#include "sysmcu_spi.h"

using eez::platform::firmware_upload::Listener;
using eez::system_update::FirmwareImage;

namespace {

static const int NUM_DIB_SLOTS = 5;

static const char *const DIB_SPI_DEVICES[NUM_DIB_SLOTS] = {
    "/dev/spidev5.0", // DIB1
    "/dev/spidev0.0", // DIB2
    "/dev/spidev5.1", // DIB3
    "/dev/spidev3.1", // DIB4
    "/dev/spidev0.1", // DIB5
};

// SYSMCU actions, 4 bits per DIB slot starting with bit 1 for DIB1
enum {
    ACTION_RESET_HIGH = 0,
    ACTION_RESET_LOW = 1,
    ACTION_BOOT0_HIGH = 2,
    ACTION_BOOT0_LOW = 3
};

static uint32_t sysmcuAction(int slotIndex, int action) {
    return 1U << (1U + 4U * (unsigned)slotIndex + (unsigned)action);
}

static_assert(SYSMCU_ACTION_DIB1_RESET_HIGH == (1 << 1) && SYSMCU_ACTION_DIB5_BOOT0_LOW == (1 << 20), "SYSMCU action bits changed");

// how long to wait for SYSMCU to process a pin action
static const uint32_t SYSMCU_ACTION_TIMEOUT_MS = 1000;

// reset pulse width and the time for the bootloader to start after reset
static const unsigned RESET_PULSE_MS = 20;
static const unsigned BOOT0_SETUP_MS = 10;
static const unsigned BOOTLOADER_STARTUP_MS = 100;

static const uint32_t BL_SPI_SPEED_HZ = 1000000;

static const uint8_t BL_SPI_SOF = 0x5A;
static const uint8_t BL_ACK = 0x79;
static const uint8_t BL_NACK = 0x1F;

static const uint8_t BL_CMD_GET_ID = 0x02;
static const uint8_t BL_CMD_READ_MEMORY = 0x11;
static const uint8_t BL_CMD_WRITE_MEMORY = 0x31;
static const uint8_t BL_CMD_EXTENDED_ERASE = 0x44;

static const uint32_t BL_FLASH_START_ADDRESS = 0x08000000;
static const uint32_t BL_CHUNK_SIZE = 256;

static const unsigned BL_SYNC_RETRIES = 10;
static const unsigned BL_CONNECT_RETRIES = 3;
static const unsigned BL_CHUNK_RETRIES = 3;

// Over SPI the bootloader ACKs before the flash operation is finished. While
// flash is erased or programmed the target CPU stalls, so bytes of the next
// command would be lost (SPI receive FIFO overrun) and the bootloader would
// wait for them forever. So wait for the flash operation to finish.
static const unsigned BL_SPI_ERASE_SETTLE_MS = 100;
static const unsigned BL_SPI_WRITE_SETTLE_MS = 5;
static const unsigned BL_SYNC_ACK_TIMEOUT_MS = 200;
static const unsigned BL_ACK_TIMEOUT_MS = 1000;
static const unsigned BL_ERASE_TIMEOUT_MS = 60000;

static uint64_t nowMs() {
    return eez::monotonicMilliseconds();
}

static void sleepMs(unsigned ms) {
    usleep(ms * 1000U);
}

static std::string format(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

static std::string format(const char *fmt, ...) {
    char text[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    return text;
}

static bool isErased(const uint8_t *data, size_t size) {
    for (size_t i = 0; i < size; ++i) {
        if (data[i] != 0xFF) {
            return false;
        }
    }
    return true;
}

static bool readWholeFile(const char *path, std::vector<uint8_t> &content) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    content.clear();
    uint8_t buffer[4096];
    size_t n;
    while ((n = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        content.insert(content.end(), buffer, buffer + n);
    }
    bool ok = !ferror(file);
    fclose(file);
    return ok;
}

////////////////////////////////////////////////////////////////////////////////
// RESET and BOOT0 of the DIB module through SYSMCU

static bool dibSetPin(int slotIndex, int action, std::string &error) {
    static const char *const ACTION_NAMES[] = { "RESET high", "RESET low", "BOOT0 high", "BOOT0 low" };
    if (!sysmcu_dibAction(sysmcuAction(slotIndex, action), SYSMCU_ACTION_TIMEOUT_MS)) {
        error = format("SYSMCU: DIB%d %s failed", slotIndex + 1, ACTION_NAMES[action]);
        return false;
    }
    return true;
}

static bool dibEnterBootloader(int slotIndex, std::string &error) {
    if (!dibSetPin(slotIndex, ACTION_RESET_LOW, error)) {
        return false;
    }
    sleepMs(BOOT0_SETUP_MS);
    if (!dibSetPin(slotIndex, ACTION_BOOT0_HIGH, error)) {
        return false;
    }
    sleepMs(RESET_PULSE_MS);
    if (!dibSetPin(slotIndex, ACTION_RESET_HIGH, error)) {
        return false;
    }
    sleepMs(BOOTLOADER_STARTUP_MS);
    return true;
}

// All steps are tried even if some fails, so the module is left running if
// possible.
static bool dibStartApplication(int slotIndex, std::string &error) {
    bool ok = dibSetPin(slotIndex, ACTION_BOOT0_LOW, error);
    sleepMs(BOOT0_SETUP_MS);
    ok = dibSetPin(slotIndex, ACTION_RESET_LOW, error) && ok;
    sleepMs(RESET_PULSE_MS);
    ok = dibSetPin(slotIndex, ACTION_RESET_HIGH, error) && ok;
    return ok;
}

////////////////////////////////////////////////////////////////////////////////
// STM32 devices

struct Device {
    uint16_t pid;
    const char *name;
    // erase page (sector) size, 0 if the sectors are not uniform
    uint32_t pageSize;
};

static const Device *findDevice(uint16_t pid) {
    static const Device DEVICES[] = {
        { 0x413, "STM32F405/407/415/417", 0 },
        { 0x419, "STM32F42x/43x", 0 },
        { 0x421, "STM32F446", 0 },
        { 0x423, "STM32F401xB/C", 0 },
        { 0x431, "STM32F411", 0 },
        { 0x433, "STM32F401xD/E", 0 },
        { 0x441, "STM32F412", 0 },
        { 0x456, "STM32G05x/06x", 2048 },
        { 0x460, "STM32G07x/08x", 2048 },
        { 0x466, "STM32G03x/04x", 2048 },
        { 0x467, "STM32G0Bx/0Cx", 2048 },
        { 0x468, "STM32G431/441", 2048 },
        { 0x469, "STM32G47x/48x", 2048 },
        { 0x479, "STM32G491/4A1", 2048 },
        { 0x435, "STM32L43x/44x", 2048 },
        { 0x462, "STM32L45x/46x", 2048 },
        { 0x415, "STM32L47x/48x", 2048 },
        { 0x450, "STM32H74x/75x", 131072 },
        { 0x483, "STM32H72x/73x", 131072 },
        { 0x474, "STM32H503", 8192 },
        { 0x484, "STM32H562/563/573", 8192 },
    };

    for (size_t i = 0; i < sizeof(DEVICES) / sizeof(DEVICES[0]); ++i) {
        if (DEVICES[i].pid == pid) {
            return &DEVICES[i];
        }
    }
    return nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// STM32 system bootloader over SPI (ST AN4286)

class SpiBootloader {
public:
    ~SpiBootloader() {
        if (m_fd >= 0) {
            close(m_fd);
        }
    }

    bool open(const char *device, std::string &error) {
        m_fd = ::open(device, O_RDWR | O_CLOEXEC);
        if (m_fd < 0) {
            error = format("Cannot open %s: %s", device, strerror(errno));
            return false;
        }

        uint32_t mode = SPI_MODE_0;
        uint8_t bitsPerWord = 8;
        uint32_t speedHz = BL_SPI_SPEED_HZ;
        if (ioctl(m_fd, SPI_IOC_WR_MODE32, &mode) < 0 ||
            ioctl(m_fd, SPI_IOC_WR_BITS_PER_WORD, &bitsPerWord) < 0 ||
            ioctl(m_fd, SPI_IOC_WR_MAX_SPEED_HZ, &speedHz) < 0) {
            error = format("Cannot configure %s: %s", device, strerror(errno));
            return false;
        }
        return true;
    }

    // Sync is confirmed with Get ID: NACK to the sync byte is accepted
    // (already synchronized bootloader), but a bootloader in an unknown
    // state can NACK too, then Get ID fails and sync is repeated.
    bool connect(std::string &error) {
        for (unsigned attempt = 1; attempt <= BL_CONNECT_RETRIES; ++attempt) {
            if (!sync()) {
                error = errorText("synchronization");
            } else if (!getId(m_pid)) {
                error = errorText("Get ID");
            } else {
                const Device *device = findDevice(m_pid);
                DebugLogInfo(eez::debug_log::LEVEL_BASIC, "update", "Bootloader connected over SPI, product ID 0x%03X (%s)",
                    (unsigned)m_pid, device ? device->name : "unknown");
                return true;
            }
        }
        return false;
    }

    bool program(const FirmwareImage &image, const Listener &listener, std::string &error) {
        listener.onStep("Erasing");
        if (!eraseImagePages(image, listener, error)) {
            return false;
        }

        listener.onStep("Writing");
        for (uint32_t offset = 0; offset < image.size(); offset += BL_CHUNK_SIZE) {
            uint32_t size = image.size() - offset;
            if (size > BL_CHUNK_SIZE) {
                size = BL_CHUNK_SIZE;
            }
            uint32_t address = image.base + offset;

            // the flash is already erased
            if (!isErased(image.data.data() + offset, size)) {
                unsigned attempt = 1;
                while (!writeMemory(address, image.data.data() + offset, size)) {
                    if (attempt++ == BL_CHUNK_RETRIES) {
                        error = errorText("Write Memory", address);
                        return false;
                    }
                }
            }
            listener.onProgress(offset + size, image.size());
        }

        listener.onStep("Verifying");
        uint8_t data[BL_CHUNK_SIZE];
        for (uint32_t offset = 0; offset < image.size(); offset += BL_CHUNK_SIZE) {
            uint32_t size = image.size() - offset;
            if (size > BL_CHUNK_SIZE) {
                size = BL_CHUNK_SIZE;
            }
            uint32_t address = image.base + offset;

            unsigned attempt = 1;
            while (!readMemory(address, data, size)) {
                if (attempt++ == BL_CHUNK_RETRIES) {
                    error = errorText("Read Memory", address);
                    return false;
                }
            }

            for (uint32_t i = 0; i < size; ++i) {
                if (data[i] != image.data[offset + i]) {
                    error = format("Verify failed at 0x%08X: expected 0x%02X, read 0x%02X",
                        (unsigned)(address + i), image.data[offset + i], data[i]);
                    return false;
                }
            }
            listener.onProgress(offset + size, image.size());
        }

        return true;
    }

private:
    int m_fd = -1;
    uint8_t m_lastRx = 0;
    uint16_t m_pid = 0;

    std::string errorText(const char *operation, uint32_t address = 0) {
        const char *reason = errno == EPROTO ? "NACK" : strerror(errno);
        if (address) {
            return format("Bootloader: %s at 0x%08X failed: %s", operation, (unsigned)address, reason);
        }
        return format("Bootloader: %s failed: %s (last byte 0x%02X)", operation, reason, m_lastRx);
    }

    bool transfer(const uint8_t *tx, uint8_t *rx, size_t size) {
        struct spi_ioc_transfer transfer = {};
        transfer.tx_buf = reinterpret_cast<uintptr_t>(tx);
        transfer.rx_buf = reinterpret_cast<uintptr_t>(rx);
        transfer.len = (uint32_t)size;
        transfer.speed_hz = BL_SPI_SPEED_HZ;
        transfer.bits_per_word = 8;

        int result = ioctl(m_fd, SPI_IOC_MESSAGE(1), &transfer);
        if (result < 0) {
            return false;
        }
        if ((size_t)result != size) {
            errno = EIO;
            return false;
        }
        return true;
    }

    // One frame (one chip select cycle).
    bool send(const uint8_t *data, size_t size) {
        return transfer(data, nullptr, size);
    }

    // ACK procedure: clocks out one byte at a time (dummy 0x00) until ACK or
    // NACK is received, then confirms with ACK. Other received bytes (e.g.
    // idle/BUSY 0xA5) are ignored. False on NACK (errno EPROTO) or timeout
    // (ETIMEDOUT).
    bool waitAck(unsigned timeoutMs) {
        uint64_t deadline = nowMs() + timeoutMs;
        unsigned polls = 0;

        for (;;) {
            uint8_t tx = 0;
            uint8_t rx = 0;
            if (!transfer(&tx, &rx, 1)) {
                return false;
            }
            m_lastRx = rx;

            if (rx == BL_ACK || rx == BL_NACK) {
                uint8_t confirm = BL_ACK;
                uint8_t confirmRx = 0;
                if (!transfer(&confirm, &confirmRx, 1)) {
                    return false;
                }
                if (rx == BL_NACK) {
                    errno = EPROTO;
                    return false;
                }
                return true;
            }

            if (nowMs() > deadline) {
                errno = ETIMEDOUT;
                return false;
            }

            // fast at first, then slower (an erase can take seconds)
            if (++polls > 100) {
                sleepMs(1);
            }
        }
    }

    // A data frame: the bootloader sends a dummy byte first.
    bool receive(uint8_t *data, size_t size) {
        uint8_t tx[1 + BL_CHUNK_SIZE] = {};
        uint8_t rx[1 + BL_CHUNK_SIZE];
        if (!transfer(tx, rx, size + 1)) {
            return false;
        }
        memcpy(data, rx + 1, size);
        return true;
    }

    bool sync() {
        for (unsigned attempt = 0; attempt < BL_SYNC_RETRIES; ++attempt) {
            if (!send(&BL_SPI_SOF, 1)) {
                return false;
            }
            if (waitAck(BL_SYNC_ACK_TIMEOUT_MS)) {
                return true;
            }
            // NACK: the bootloader is already synchronized
            if (errno == EPROTO) {
                return true;
            }
            if (errno != ETIMEDOUT) {
                return false;
            }
        }
        return false;
    }

    bool command(uint8_t cmd) {
        uint8_t frame[3] = { BL_SPI_SOF, cmd, (uint8_t)(cmd ^ 0xFFU) };
        return send(frame, sizeof(frame)) && waitAck(BL_ACK_TIMEOUT_MS);
    }

    bool sendAddress(uint32_t address) {
        uint8_t frame[5] = {
            (uint8_t)(address >> 24),
            (uint8_t)(address >> 16),
            (uint8_t)(address >> 8),
            (uint8_t)address,
            0,
        };
        frame[4] = frame[0] ^ frame[1] ^ frame[2] ^ frame[3];
        return send(frame, sizeof(frame)) && waitAck(BL_ACK_TIMEOUT_MS);
    }

    bool getId(uint16_t &pid) {
        uint8_t response[3];
        if (!command(BL_CMD_GET_ID) || !receive(response, sizeof(response)) || !waitAck(BL_ACK_TIMEOUT_MS)) {
            return false;
        }
        pid = (uint16_t)((response[1] << 8) | response[2]);
        return true;
    }

    // Extended Erase of one page: the number of pages and the page numbers
    // are sent in separate frames, each with its own checksum.
    bool erasePage(uint16_t page) {
        static const uint8_t count[3] = { 0x00, 0x00, 0x00 };
        uint8_t pageHigh = (uint8_t)(page >> 8);
        uint8_t pageLow = (uint8_t)page;
        uint8_t pages[3] = { pageHigh, pageLow, (uint8_t)(pageHigh ^ pageLow) };
        if (!command(BL_CMD_EXTENDED_ERASE) ||
            !send(count, sizeof(count)) || !waitAck(BL_ACK_TIMEOUT_MS) ||
            !send(pages, sizeof(pages)) || !waitAck(BL_ERASE_TIMEOUT_MS)) {
            return false;
        }
        sleepMs(BL_SPI_ERASE_SETTLE_MS);
        return true;
    }

    bool massErase() {
        static const uint8_t frame[3] = { 0xFF, 0xFF, 0x00 };
        return command(BL_CMD_EXTENDED_ERASE) && send(frame, sizeof(frame)) && waitAck(BL_ERASE_TIMEOUT_MS);
    }

    bool writeMemory(uint32_t address, const uint8_t *data, size_t size) {
        uint8_t frame[1 + BL_CHUNK_SIZE + 1];
        frame[0] = (uint8_t)(size - 1);
        memcpy(frame + 1, data, size);
        uint8_t checksum = frame[0];
        for (size_t i = 0; i < size; ++i) {
            checksum ^= data[i];
        }
        frame[1 + size] = checksum;

        if (!command(BL_CMD_WRITE_MEMORY) || !sendAddress(address) || !send(frame, size + 2) || !waitAck(BL_ACK_TIMEOUT_MS)) {
            return false;
        }
        sleepMs(BL_SPI_WRITE_SETTLE_MS);
        return true;
    }

    bool readMemory(uint32_t address, uint8_t *data, size_t size) {
        uint8_t count[2] = { (uint8_t)(size - 1), (uint8_t)((size - 1) ^ 0xFFU) };
        return command(BL_CMD_READ_MEMORY) && sendAddress(address) && send(count, sizeof(count)) &&
            waitAck(BL_ACK_TIMEOUT_MS) && receive(data, size);
    }

    // Erases only the pages covered by the image. If the page size isn't
    // known, the whole flash is erased, allowed only for an image at the
    // flash start.
    bool eraseImagePages(const FirmwareImage &image, const Listener &listener, std::string &error) {
        const Device *device = findDevice(m_pid);
        if (!device || device->pageSize == 0) {
            if (image.base != BL_FLASH_START_ADDRESS) {
                error = format("Unknown page size of the product ID 0x%03X", (unsigned)m_pid);
                return false;
            }
            if (!massErase()) {
                error = errorText("Extended Erase");
                return false;
            }
            listener.onProgress(1, 1);
            return true;
        }

        if (image.base < BL_FLASH_START_ADDRESS) {
            error = format("Image address 0x%08X is below the flash start", (unsigned)image.base);
            return false;
        }
        uint32_t firstPage = (image.base - BL_FLASH_START_ADDRESS) / device->pageSize;
        uint32_t lastPage = (image.base + image.size() - 1U - BL_FLASH_START_ADDRESS) / device->pageSize;

        for (uint32_t page = firstPage; page <= lastPage; ++page) {
            unsigned attempt = 1;
            while (!erasePage((uint16_t)page)) {
                if (attempt++ == BL_CHUNK_RETRIES) {
                    error = errorText("Extended Erase");
                    return false;
                }
            }
            listener.onProgress(page - firstPage + 1, lastPage - firstPage + 1);
        }
        return true;
    }
};

////////////////////////////////////////////////////////////////////////////////
// USB DFU (STM32 DfuSe, ST AN3156), Linux usbfs directly (/dev/bus/usb), the
// device is found in sysfs

static const char *USB_SYSFS_DEVICES = "/sys/bus/usb/devices";
static const unsigned DFU_VID = 0x0483;
static const unsigned DFU_PID = 0xDF11;
static const unsigned DFU_MAX_TRANSFER_SIZE = 4096;

static const unsigned DFU_ENUMERATION_TIMEOUT_MS = 5000;
static const unsigned DFU_ACCESS_TIMEOUT_MS = 2000;
static const unsigned DFU_CONTROL_TIMEOUT_MS = 5000;
static const unsigned DFU_COMMAND_TIMEOUT_MS = 5000;
static const unsigned DFU_ERASE_TIMEOUT_MS = 60000;

static const uint8_t DFU_REQUEST_OUT = 0x21;
static const uint8_t DFU_REQUEST_IN = 0xA1;

static const uint8_t DFU_DNLOAD = 1;
static const uint8_t DFU_UPLOAD = 2;
static const uint8_t DFU_GETSTATUS = 3;
static const uint8_t DFU_CLRSTATUS = 4;
static const uint8_t DFU_ABORT = 6;

static const uint8_t DFU_STATE_IDLE = 2;
static const uint8_t DFU_STATE_DNLOAD_SYNC = 3;
static const uint8_t DFU_STATE_DNBUSY = 4;
static const uint8_t DFU_STATE_ERROR = 10;

static const uint8_t DFUSE_SET_ADDRESS = 0x21;
static const uint8_t DFUSE_ERASE = 0x41;

// DfuSe data blocks start with the block number 2, the address is set before
// each block, so the block number is always 2
static const uint16_t DFUSE_DATA_BLOCK = 2;

struct UsbDevice {
    std::string name; // sysfs name, e.g. 4-1.6
    unsigned busnum;
    unsigned devnum;

    bool operator==(const UsbDevice &other) const {
        return name == other.name && busnum == other.busnum && devnum == other.devnum;
    }
};

static bool readSysfsUint(const char *device, const char *attribute, int base, unsigned &value) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s/%s", USB_SYSFS_DEVICES, device, attribute);
    FILE *file = fopen(path, "r");
    if (!file) {
        return false;
    }
    char text[32];
    bool ok = fgets(text, sizeof(text), file) != nullptr;
    fclose(file);
    if (!ok) {
        return false;
    }

    char *end;
    errno = 0;
    unsigned long result = strtoul(text, &end, base);
    if (errno != 0 || end == text) {
        return false;
    }
    value = (unsigned)result;
    return true;
}

static std::vector<UsbDevice> findDfuDevices() {
    std::vector<UsbDevice> devices;
    DIR *dir = opendir(USB_SYSFS_DEVICES);
    if (!dir) {
        return devices;
    }

    struct dirent *entry;
    while ((entry = readdir(dir)) != nullptr) {
        // skip the interfaces (e.g. 4-1.6:1.0)
        if (entry->d_name[0] == '.' || strchr(entry->d_name, ':')) {
            continue;
        }

        UsbDevice device;
        unsigned vid, pid;
        if (readSysfsUint(entry->d_name, "idVendor", 16, vid) && vid == DFU_VID &&
            readSysfsUint(entry->d_name, "idProduct", 16, pid) && pid == DFU_PID &&
            readSysfsUint(entry->d_name, "busnum", 10, device.busnum) &&
            readSysfsUint(entry->d_name, "devnum", 10, device.devnum)) {
            device.name = entry->d_name;
            devices.push_back(device);
        }
    }

    closedir(dir);
    return devices;
}

// Waits for a DFU device which was not there before the module was reset (a
// re-enumerated device gets a new device number). Returns 1 if found, 0 if
// there is none within the timeout and -1 if there is more than one.
static int waitForNewDfuDevice(const std::vector<UsbDevice> &before, UsbDevice &found) {
    uint64_t deadline = nowMs() + DFU_ENUMERATION_TIMEOUT_MS;
    for (;;) {
        int matches = 0;
        for (auto &device : findDfuDevices()) {
            bool isNew = true;
            for (auto &old : before) {
                if (old == device) {
                    isNew = false;
                    break;
                }
            }
            if (isNew) {
                found = device;
                ++matches;
            }
        }

        if (matches == 1) {
            return 1;
        }
        if (matches > 1) {
            return -1;
        }
        if (nowMs() > deadline) {
            return 0;
        }
        sleepMs(100);
    }
}

class Dfu {
public:
    ~Dfu() {
        if (m_fd >= 0) {
            unsigned interface = m_interface;
            ioctl(m_fd, USBDEVFS_RELEASEINTERFACE, &interface);
            close(m_fd);
        }
    }

    bool open(const UsbDevice &device, std::string &error) {
        uint8_t stringIndex = 0;
        if (!parseDescriptors(device, stringIndex, error)) {
            return false;
        }

        char path[64];
        snprintf(path, sizeof(path), "/dev/bus/usb/%03u/%03u", device.busnum, device.devnum);
        // the device is in sysfs before udev has made its file and applied the rule
        uint64_t deadline = nowMs() + DFU_ACCESS_TIMEOUT_MS;
        while ((m_fd = ::open(path, O_RDWR | O_CLOEXEC)) < 0 && (errno == EACCES || errno == ENOENT) &&
               nowMs() < deadline) {
            sleepMs(50);
        }
        if (m_fd < 0) {
            if (errno == EACCES) {
                error = format("No access to %s, a udev rule for USB %04X:%04X is needed (src/cm5/README.md)", path, DFU_VID, DFU_PID);
            } else {
                error = format("Cannot open %s: %s", path, strerror(errno));
            }
            return false;
        }

        // detach the kernel driver if there is one, an error is expected if
        // there isn't
        struct usbdevfs_ioctl disconnect = {};
        disconnect.ifno = (int)m_interface;
        disconnect.ioctl_code = USBDEVFS_DISCONNECT;
        disconnect.data = nullptr;
        ioctl(m_fd, USBDEVFS_IOCTL, &disconnect);

        unsigned interface = m_interface;
        struct usbdevfs_setinterface alternateSetting = {};
        alternateSetting.interface = m_interface;
        alternateSetting.altsetting = 0;
        if (ioctl(m_fd, USBDEVFS_CLAIMINTERFACE, &interface) < 0 ||
            ioctl(m_fd, USBDEVFS_SETINTERFACE, &alternateSetting) < 0) {
            error = format("Cannot claim the DFU interface %u: %s", m_interface, strerror(errno));
            return false;
        }

        getString(stringIndex, m_layout, sizeof(m_layout));

        DebugLogInfo(eez::debug_log::LEVEL_BASIC, "update", "USB DFU device %s (bus %u, device %u), interface %u, transfer size %u, memory %s",
            device.name.c_str(), device.busnum, device.devnum, m_interface, m_transferSize, m_layout[0] ? m_layout : "unknown");

        if (!resetState()) {
            error = format("DFU: cannot reset the state: %s", strerror(errno));
            return false;
        }

        return true;
    }

    bool program(const FirmwareImage &image, const Listener &listener, std::string &error) {
        listener.onStep("Erasing");
        int result = eraseSectors(image, listener, error);
        if (result > 0) {
            // unknown layout
            if (!command(DFUSE_ERASE, 0, false, DFU_ERASE_TIMEOUT_MS)) {
                error = format("DFU: mass erase failed: %s", strerror(errno));
                return false;
            }
            listener.onProgress(1, 1);
        } else if (result < 0) {
            return false;
        }

        listener.onStep("Writing");
        for (uint32_t offset = 0; offset < image.size(); offset += m_transferSize) {
            uint32_t size = image.size() - offset;
            if (size > m_transferSize) {
                size = m_transferSize;
            }
            uint32_t address = image.base + offset;

            // the flash is already erased
            if (!isErased(image.data.data() + offset, size)) {
                if (!command(DFUSE_SET_ADDRESS, address, true, DFU_COMMAND_TIMEOUT_MS) ||
                    !download(DFUSE_DATA_BLOCK, image.data.data() + offset, size, DFU_COMMAND_TIMEOUT_MS)) {
                    error = format("DFU: write at 0x%08X failed: %s", (unsigned)address, strerror(errno));
                    return false;
                }
            }
            listener.onProgress(offset + size, image.size());
        }

        listener.onStep("Verifying");
        uint8_t data[DFU_MAX_TRANSFER_SIZE];
        for (uint32_t offset = 0; offset < image.size(); offset += m_transferSize) {
            uint32_t size = image.size() - offset;
            if (size > m_transferSize) {
                size = m_transferSize;
            }
            uint32_t address = image.base + offset;

            // upload is possible only from the dfuIDLE state
            if (!abort() ||
                !command(DFUSE_SET_ADDRESS, address, true, DFU_COMMAND_TIMEOUT_MS) ||
                !abort() ||
                !requestIn(DFU_UPLOAD, DFUSE_DATA_BLOCK, data, (uint16_t)size)) {
                error = format("DFU: read at 0x%08X failed: %s", (unsigned)address, strerror(errno));
                return false;
            }

            for (uint32_t i = 0; i < size; ++i) {
                if (data[i] != image.data[offset + i]) {
                    error = format("Verify failed at 0x%08X: expected 0x%02X, read 0x%02X",
                        (unsigned)(address + i), image.data[offset + i], data[i]);
                    return false;
                }
            }
            listener.onProgress(offset + size, image.size());
        }

        abort();
        return true;
    }

private:
    int m_fd = -1;
    unsigned m_interface = 0;
    unsigned m_transferSize = 0;
    // the alternate setting 0 name, the memory layout, e.g.
    // "@Internal Flash /0x08000000/16*08Kg"
    char m_layout[256] = "";

    int control(uint8_t requestType, uint8_t request, uint16_t value, uint16_t index, void *data, uint16_t length) {
        struct usbdevfs_ctrltransfer transfer = {};
        transfer.bRequestType = requestType;
        transfer.bRequest = request;
        transfer.wValue = value;
        transfer.wIndex = index;
        transfer.wLength = length;
        transfer.timeout = DFU_CONTROL_TIMEOUT_MS;
        transfer.data = data;
        return ioctl(m_fd, USBDEVFS_CONTROL, &transfer);
    }

    void getString(uint8_t stringIndex, char *text, size_t size) {
        text[0] = 0;
        if (stringIndex == 0) {
            return;
        }

        uint8_t buffer[255];
        int length = control(0x80, 6 /* GET_DESCRIPTOR */, (uint16_t)(0x0300U | stringIndex), 0x0409, buffer, sizeof(buffer));
        if (length > buffer[0]) {
            length = buffer[0];
        }

        // UTF-16LE to ASCII
        size_t textLength = 0;
        for (int offset = 2; offset + 1 < length && textLength + 1 < size; offset += 2) {
            text[textLength++] = buffer[offset + 1] == 0 ? (char)buffer[offset] : '?';
        }
        text[textLength] = 0;
    }

    // The DFU interface, its alternate setting 0 name and the transfer size,
    // from the configuration descriptors.
    bool parseDescriptors(const UsbDevice &device, uint8_t &stringIndex, std::string &error) {
        char path[512];
        snprintf(path, sizeof(path), "%s/%s/descriptors", USB_SYSFS_DEVICES, device.name.c_str());
        std::vector<uint8_t> data;
        if (!readWholeFile(path, data)) {
            error = format("Cannot read %s", path);
            return false;
        }

        bool foundInterface = false;
        bool inDfuInterface = false;
        size_t size = data.size();
        for (size_t offset = 0; offset + 2 <= size;) {
            uint8_t length = data[offset];
            uint8_t type = data[offset + 1];
            if (length < 2 || offset + length > size) {
                break;
            }

            if (type == 4 /* INTERFACE */ && length >= 9) {
                // application specific class, DFU subclass
                inDfuInterface = data[offset + 5] == 0xFE && data[offset + 6] == 0x01;
                if (inDfuInterface && !foundInterface) {
                    foundInterface = true;
                    m_interface = data[offset + 2];
                }
                if (inDfuInterface && data[offset + 2] == m_interface && data[offset + 3] == 0) {
                    stringIndex = data[offset + 8];
                }
            } else if (type == 0x21 /* DFU FUNCTIONAL */ && length >= 7 && inDfuInterface) {
                m_transferSize = (unsigned)(data[offset + 5] | (data[offset + 6] << 8));
            }

            offset += length;
        }

        if (!foundInterface) {
            error = "DFU: no DFU interface";
            return false;
        }
        if (m_transferSize == 0 || m_transferSize > DFU_MAX_TRANSFER_SIZE) {
            error = format("DFU: unsupported transfer size %u", m_transferSize);
            return false;
        }
        return true;
    }

    bool requestOut(uint8_t request, uint16_t value, void *data, uint16_t length) {
        int result = control(DFU_REQUEST_OUT, request, value, (uint16_t)m_interface, data, length);
        if (result >= 0 && result != length) {
            errno = EIO;
            return false;
        }
        return result >= 0;
    }

    bool requestIn(uint8_t request, uint16_t value, void *data, uint16_t length) {
        int result = control(DFU_REQUEST_IN, request, value, (uint16_t)m_interface, data, length);
        if (result >= 0 && result != length) {
            errno = EIO;
            return false;
        }
        return result >= 0;
    }

    bool getStatus(uint8_t &status, uint8_t &state, unsigned &pollTimeoutMs) {
        uint8_t response[6];
        if (!requestIn(DFU_GETSTATUS, 0, response, sizeof(response))) {
            return false;
        }
        status = response[0];
        pollTimeoutMs = (unsigned)(response[1] | (response[2] << 8) | (response[3] << 16));
        state = response[4];
        return true;
    }

    // Polls the status until the download (command or data) is finished.
    bool wait(unsigned timeoutMs) {
        uint64_t deadline = nowMs() + timeoutMs;
        for (;;) {
            uint8_t status, state;
            unsigned pollTimeoutMs;
            if (!getStatus(status, state, pollTimeoutMs)) {
                return false;
            }

            if (status != 0) {
                DebugLogError(eez::debug_log::LEVEL_BASIC, "update", "DFU: error status 0x%02X in state %u", status, state);
                requestOut(DFU_CLRSTATUS, 0, nullptr, 0);
                errno = EPROTO;
                return false;
            }
            if (state != DFU_STATE_DNBUSY && state != DFU_STATE_DNLOAD_SYNC) {
                return true;
            }

            if (nowMs() > deadline) {
                errno = ETIMEDOUT;
                return false;
            }
            sleepMs(pollTimeoutMs > 0 ? pollTimeoutMs : 1);
        }
    }

    bool download(uint16_t block, const uint8_t *data, size_t size, unsigned timeoutMs) {
        return requestOut(DFU_DNLOAD, block, (void *)data, (uint16_t)size) && wait(timeoutMs);
    }

    bool command(uint8_t cmd, uint32_t address, bool withAddress, unsigned timeoutMs) {
        uint8_t frame[5] = {
            cmd,
            (uint8_t)address,
            (uint8_t)(address >> 8),
            (uint8_t)(address >> 16),
            (uint8_t)(address >> 24),
        };
        return download(0, frame, withAddress ? 5 : 1, timeoutMs);
    }

    // to the dfuIDLE state
    bool abort() {
        return requestOut(DFU_ABORT, 0, nullptr, 0);
    }

    bool resetState() {
        uint8_t status, state;
        unsigned pollTimeoutMs;
        if (!getStatus(status, state, pollTimeoutMs)) {
            return false;
        }
        if (state == DFU_STATE_ERROR && !requestOut(DFU_CLRSTATUS, 0, nullptr, 0)) {
            return false;
        }
        if (!abort() || !getStatus(status, state, pollTimeoutMs)) {
            return false;
        }
        if (state != DFU_STATE_IDLE) {
            errno = EPROTO;
            return false;
        }
        return true;
    }

    // Erases the sectors covered by the image, by the memory layout of the
    // alternate setting name, e.g. "@Internal Flash /0x08000000/16*08Kg" (16
    // sectors of 8 KB, type g = readable, erasable, writable). Returns 1 if
    // the layout can't be parsed.
    int eraseSectors(const FirmwareImage &image, const Listener &listener, std::string &error) {
        const char *p = strchr(m_layout, '/');
        if (!p) {
            return 1;
        }
        char *end;
        uint32_t address = (uint32_t)strtoul(p + 1, &end, 0);
        if (end == p + 1 || *end != '/') {
            return 1;
        }
        p = end + 1;

        uint32_t start = image.base;
        uint32_t stop = image.base + image.size();
        // set when the sector with the end of the image is erased
        bool covered = false;

        for (;;) {
            unsigned long count = strtoul(p, &end, 10);
            if (end == p || *end != '*') {
                return 1;
            }
            p = end + 1;
            unsigned long size = strtoul(p, &end, 10);
            if (end == p) {
                return 1;
            }
            p = end;
            if (*p == 'K') {
                size *= 1024U;
                ++p;
            } else if (*p == 'M') {
                size *= 1024U * 1024U;
                ++p;
            } else if (*p == 'B' || *p == ' ') {
                ++p;
            }
            if (*p >= 'a' && *p <= 'g') {
                ++p;
            }

            for (unsigned long i = 0; i < count; ++i, address += (uint32_t)size) {
                if (address >= stop || address + size <= start) {
                    continue;
                }
                if (!command(DFUSE_ERASE, address, true, DFU_ERASE_TIMEOUT_MS)) {
                    error = format("DFU: erase at 0x%08X failed: %s", (unsigned)address, strerror(errno));
                    return -1;
                }
                uint32_t done = (address + size < stop ? address + (uint32_t)size : stop) - start;
                listener.onProgress(done, image.size());
                if (address + size >= stop) {
                    covered = true;
                }
            }

            if (*p != ',') {
                break;
            }
            ++p;
        }

        if (!covered) {
            error = format("DFU: the image 0x%08X-0x%08X is outside the flash layout \"%s\"", (unsigned)start, (unsigned)stop, m_layout);
            return -1;
        }
        return 0;
    }
};

} // namespace

namespace eez {
namespace platform {
namespace firmware_upload {

bool uploadModuleFirmware(int slotIndex, const FirmwareImage &image, const Listener &listener, std::string &error) {
    if (slotIndex < 0 || slotIndex >= NUM_DIB_SLOTS) {
        error = "Invalid slot";
        return false;
    }

    // the SPI device is opened before the reset, so the lines are idle when
    // the bootloader starts
    SpiBootloader spi;
    if (!spi.open(DIB_SPI_DEVICES[slotIndex], error)) {
        return false;
    }

    std::vector<UsbDevice> dfuDevicesBefore = findDfuDevices();

    listener.onStep("Starting the bootloader");
    bool ok = dibEnterBootloader(slotIndex, error);

    if (ok) {
        UsbDevice dfuDevice;
        int result = waitForNewDfuDevice(dfuDevicesBefore, dfuDevice);
        if (result > 0) {
            Dfu dfu;
            ok = dfu.open(dfuDevice, error) && dfu.program(image, listener, error);
        } else if (result < 0) {
            error = "More than one new USB DFU device";
            ok = false;
        } else {
            ok = spi.connect(error) && spi.program(image, listener, error);
        }
    }

    // the bootloader is left also after an error, BOOT0 must not stay high
    listener.onStep("Starting the firmware");
    std::string startError;
    if (!dibStartApplication(slotIndex, startError) && ok) {
        error = startError;
        ok = false;
    }

    if (!ok) {
        eez::debug_log::report("error", "update", slotIndex, "DIB%d: %s", slotIndex + 1, error.c_str());
    }

    return ok;
}

} // namespace firmware_upload
} // namespace platform
} // namespace eez

#endif
