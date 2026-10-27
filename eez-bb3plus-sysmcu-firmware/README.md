### Board revisions

The same firmware (application and bootloader) runs on SYSMCU R1B1, R1B2 and R1B3 (R1B1 has the EEPROM address and the SYSMCU pins of R1B2 and is taken as R1B2). The revision is detected at startup from the I2C address of the EEPROM, see `Core/Inc/board_rev.h`. R1B4 is only detected and reported to the host, its relays are not supported yet.

- The `.ioc` and the generated code are for R1B3. The R1B2 pin positions are in `main.h` (`R1B2_*`, in a USER CODE section) and the R1B2 GPIO initialization is `MX_GPIO_Init_R1B2()` in `main.c`.
- `MX_GPIO_Init()` has "Do Not Generate Function Call" set in the `.ioc`; `main()` calls it, or `MX_GPIO_Init_R1B2()`, after the revision is detected. Keep this setting when changing the `.ioc`.
- R1B3 boards need the bootloader from this version: it drives SOFT_PWR on the right pin for each revision.

### Firmware update

Flash is split into bootloader (2 KB @ 0x08000000), application (30 KB @ 0x08000800) and staging area (32 KB @ 0x08008000), see `Core/Inc/fw_layout.h`.

- Bootloader: `Bootloader/`, build with `make` (needs `arm-none-eabi-gcc` and `make` in PATH, both come with STM32CubeIDE). Flash `Bootloader/build/bootloader.hex` once over SWD; the application can't start without it.
- Application: built with CMake (`cmake --preset firmware`, `cmake --build --preset firmware`, the result is in `build/firmware`; needs CMake, Ninja and `arm-none-eabi-gcc`, see `cmake/arm-none-eabi.cmake`) or by STM32CubeIDE, it is linked at 0x08000800. With the compiler of CubeIDE both images are the same; the releases are built with the compiler of Arm. Debugging from CubeIDE works as usual as long as the bootloader is in flash (don't use full chip erase).
- Update over SPI: send the application `.bin` using the firmware commands described in `Core/Inc/sysmcu_protocol.h`. After `APPLY` SYSMCU resets and the bootloader installs the new image. If power is lost during install, it is repeated on next boot.

### Writing the master

Copy `Core/Inc/sysmcu_protocol.h` to the master project; it is the single source of the frame layouts.

**Transport (all frames)**

- SPI mode 0, 8-bit, MSB first. Each transfer is `SYSMCU_FRAME_SIZE` (528) bytes + 1 CRC8 byte (poly 0x07, init 0x00, over the 528 bytes) = 529 bytes, full duplex.
- Start a transfer only while SYSMCU_IRQ is low. After the transfer, wait for IRQ to go high and low again before the next one.
- Check the CRC8 of the received frame; on mismatch, discard it.
- The slave prepares its TX frame before the transfer, so **the reply to frame N arrives in frame N+1**.

**Normal operation**

- Send `SYSMCU_Data` with `tag = SYSMCU_TAG`. Always set the tag explicitly; the slave ignores frames with any other tag.
- Accept received frames only when `tag == SYSMCU_TAG`. Ignore any other tag, for example `SYSMCU_FW_REPLY_TAG` right after an update.
- `dib_empty_slots` has a bit per slot (bit 0 is DIB1), set if the slot has no module. SYSMCU detects this once, when it starts.
- Fan: send `fan_request = SYSMCU_FAN_REQUEST_SET | level` (0 to 100 %) in every frame. SYSMCU drives the EMC2301 fan controller in direct PWM mode and reports `fan_level`, `fan_rpm` and, in `status`, `SYSMCU_STATUS_FAN_CONTROLLER` (the controller answers) and `SYSMCU_STATUS_FAN_STALL` (the fan doesn't turn 4 s after it was started). Without a request the fan runs at 10 % after power up, and at 50 % when no request came for 3 s (the master stopped). The master decides the level (BB3+: temperature curves, `src/bb3/fan.cpp`).
- Version and revision: `firmware_version` (`Core/Inc/version.h`) and `board_revision` are in every frame. Change the version with each release.
- Power off: `SYSMCU_STATUS_POWER_OFF` in `status` asks the master to switch the outputs off and to power off the CM5. The master answers with `SYSMCU_HOST_POWER_OFF` in `host_flags`, or sends it by itself to start a power off. SYSMCU cuts the power when the CM5 is off (its power LED output changes, learned while the master runs; not on R1B2), after 30 s in any case.
- Standby: the hardware holds the power while the power switch is ON (R1B3) or the button is pressed or its test jumper inserted (R1B1, R1B2). If the CM5 is off then, SYSMCU switches the AC power of the modules off (2 beeps) and waits: it cuts the power as soon as it can, an encoder press starts the instrument again.
- Watchdog: with `SYSMCU_HOST_WATCHDOG` in `host_flags` of every frame, SYSMCU resets the modules when no frame came for 5 s, and counts it in `host_lost_count`. The master must not set it while it starts, and clears it when it shuts down.
- The decisions are in `supervisor.h`/`supervisor.c`, portable C. Their unit tests are in `tests/unit/supervisor_test.cpp` of `eez-bb3plus-cm5-firmware` (`node tests/run.mjs unit`), with both repositories checked out next to each other.
- Temperature: `temperature` is the temperature of the SYSMCU chip (the internal sensor of the STM32G071, with its factory calibration) in 0.01 °C, valid with `SYSMCU_STATUS_TEMPERATURE_VALID`. It is the temperature of the mainboard near SYSMCU, not of the air.

The image has a description (`Core/Src/firmware_info.c`), which BB3+ shows and checks before an upload.

**Firmware update**

Stop normal frames for the duration of the update. The image is the application `.bin` (`Debug/eez-bb3plus-sysmcu-firmware.bin`, max 30720 bytes).

Use stop-and-wait: send a command, then send `STATUS` frames until the reply to that command arrives.

```c
// Sends cmd and waits for its reply. Returns SYSMCU_FW_STATUS_* or -1 on timeout.
int fw_cmd(uint32_t cmd, uint32_t offset, uint32_t param, const uint8_t *data, uint32_t len) {
    for (int retry = 0; retry < 5; retry++) {
        transfer(make_fw_frame(cmd, offset, param, data, len), &rx);  // rx: reply to previous frame, ignore
        // up to ~1 s: flash erase keeps IRQ high for up to ~40 ms per page
        if (!transfer(make_fw_frame(SYSMCU_FW_CMD_STATUS, 0, 0, NULL, 0), &rx)) continue;  // CRC error or timeout
        SYSMCU_FwReply *r = &rx.fw_reply;
        if (r->tag == SYSMCU_FW_REPLY_TAG && r->cmd == cmd && r->offset == offset)
            return r->status;
        // otherwise the command frame was lost: resend it
    }
    return -1;
}

fw_cmd(BEGIN, 0, size, NULL, 0);
for (off = 0; off < size; off += 512)
    fw_cmd(DATA, off, min(512, size - off), image + off, min(512, size - off));
fw_cmd(END, 0, crc32(image, size), NULL, 0);    // zlib CRC32
fw_cmd(APPLY, 0, 0, NULL, 0);
```

- Unused payload bytes in a frame can be anything.
- Resending a DATA frame is always safe.
- Abort on any status other than `SYSMCU_FW_STATUS_OK`, then restart from `BEGIN`.
- `ERR_CRC` after END means the image in staging doesn't match. Restart from `BEGIN`.
- Before APPLY the running firmware is untouched, so an aborted update needs no recovery.
- After APPLY, SYSMCU resets after 100 ms. The bootloader install takes about 1 s plus a 2 s confirmation beep, then the application starts up (more than 3 s; relays restart). During this time IRQ is not driven. Resume normal frames and wait up to about 10 s for frames with `SYSMCU_TAG`.

### Ownership and License

The contributors are listed in CONTRIB.TXT. This project uses the GPL v3 license, see LICENSE.
EEZ BB3+ SYSMCU firmware uses the [C4.1 (Collective Code Construction Contract)](http://rfc.zeromq.org/spec:22) process for contributions.
To report an issue, use the [EEZ BB3+ SYSMCU firmware issue](https://github.com/eez-open/eez-bb3plus-sysmcu-firmware/issues) tracker.

---

This work is financed by [NLnet](https://nlnet.nl/project/BB3-CM5/) foundation

![nlnet](Images/nlnet-logo.png)
