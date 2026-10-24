Standalone terminal program for uploading firmware from CM5 Raspi to a DIB
module or to SYSMCU.

Stop `bb3-plus` before running this program. Both use the SYSMCU SPI link and
the SYSMCU IRQ line.

The BB3+ application has the module (SPI and USB DFU) and the SYSMCU update
built in: page System update (Settings, System information), code in
`../firmware_upload.cpp`, `../sysmcu.cpp` and `../../bb3/system_update`. This
program stays for the first installation of SYSMCU (ROM bootloader) and for
the UART interface.

## Build and usage

```bash
make
./dib-fw-upload [OPTIONS] TARGET COMMAND [FILE]
```

`TARGET` is a DIB slot number `1`-`5` or `sysmcu`.

| Command        | DIB module | SYSMCU | Description |
|----------------|------------|--------|-------------|
| `program FILE` | yes        | yes    | Erase the pages covered by FILE, write and verify it, then start the application. |
| `info`         | yes        | yes    | Connect to the bootloader, print the device ID, then start the application. |
| `bootloader`   | yes        | no     | Enter the bootloader and leave the module in it. |
| `reset`        | yes        | no     | Reset the module into the application. |
| `update FILE`  | no         | yes    | Upload the application through the running SYSMCU firmware. |

FILE is `.hex` or `.bin`. A `.bin` file is loaded at `0x08000000` unless `-a`
gives another address (16-byte aligned).

Options:

| Option                  | Description |
|-------------------------|-------------|
| `-i, --interface IF`    | DIB bootloader interface: `spi` (default), `uart` or `usb` |
| `-a, --address ADDR`    | load address for a `.bin` file (default `0x08000000`) |
| `-s, --speed HZ`        | bootloader SPI clock (default 1 MHz, max 8 MHz) |
| `-b, --baud BAUD`       | UART baud rate (default 57600, max 115200) |
| `-d, --spi-device PATH` | bootloader SPI device (default depends on target) |
| `-u, --usb-path PATH`   | USB DFU device sysfs name, e.g. `4-1.6` |
| `-n, --no-verify`       | skip verification after write |
| `-v, --verbose`         | trace bootloader bytes and DFU/SYSMCU update commands |
| `--no-start`            | `sysmcu program`/`info`: leave SYSMCU in the ROM bootloader |
| `--reset`               | `sysmcu program`/`info`: reset SYSMCU first; reaches the ROM bootloader only while flash is empty |
| `--sysmcu-spi PATH`     | SYSMCU SPI device (default `/dev/spidev3.0`) |
| `--gpio-chip PATH`      | GPIO chip (default `/dev/gpiochip0`) |
| `--sysmcu-irq N`        | SYSMCU IRQ GPIO line offset (default 24) |

Examples:

```bash
./dib-fw-upload -i usb 1 program dib-dcp405plus-fw.hex
./dib-fw-upload 2 program dib-mio168plus-fw.bin

# SYSMCU first installation (empty flash): check the ROM bootloader, then
# program bootloader and firmware
./dib-fw-upload -v --reset --no-start sysmcu info
./dib-fw-upload --reset --no-start -a 0x08000000 sysmcu program eez-bb3plus-sysmcu-bootloader.bin
./dib-fw-upload -a 0x08000800 sysmcu program eez-bb3plus-sysmcu-firmware.bin

# SYSMCU firmware update through the running firmware
./dib-fw-upload sysmcu update eez-bb3plus-sysmcu-firmware.bin
```

### Erase

`program` erases only the flash pages covered by the image. The page size comes
from the product ID returned by Get ID: 2 KB on STM32G0/G4/L4, 8 KB on
STM32H5, 128 KB on STM32H7. If the page size is not known, the whole flash is
erased, but only when the image starts at `0x08000000`. Over USB DFU the sector
layout comes from the DFU descriptor (see below).

## DIB modules

The DIB module MCU is reset into its STM32 system bootloader through SYSMCU, and
the firmware is uploaded over one of these interfaces:

- `spi` (default): the DIB SPI bus, using the SPI protocol (ST AN4286). This
  only works if the DIB SPI is wired to the pins the MCU's system bootloader
  uses for SPI.
- `uart`: UART_TX/UART_RX (CM5 GPIO3/GPIO2), using the USART protocol (ST
  AN3155, 8E1). All DIB modules share these lines, so all other DIB modules are
  held in reset while the selected module is programmed. They are released
  again at the end.
- `usb`: the module's USB port (behind the BB3+ USB hub), using STM32 DFU
  (DfuSe, ST AN3156).

The DCP405+ module (STM32H503) in DIB1 has its SPI and UART on pins the system
bootloader doesn't use, so it can be programmed only over `usb`.

### RESET and BOOT0 through SYSMCU

DIB module RESET and BOOT0 pins are controlled by SYSMCU. The program talks to
SYSMCU over SPI3 (`/dev/spidev3.0`, IRQ GPIO24) using the regular 528-byte
SYSMCU frame plus CRC-8. To change a pin, it sets a single bit in the `action`
field. Each DIB slot uses 4 bits, and DIB1 starts at bit 1:

| Bit (slot index `i` = 0..4) | Action      |
|-----------------------------|-------------|
| `1 + 4*i + 0`               | RESET high  |
| `1 + 4*i + 1`               | RESET low   |
| `1 + 4*i + 2`               | BOOT0 high  |
| `1 + 4*i + 3`               | BOOT0 low   |

This matches `SYSMCU_ACTION_DIBx_*` in `../sysmcu.cpp` and `sysmcu_protocol.h`.

Sequences:

- Enter bootloader: RESET low, BOOT0 high, RESET high, wait 100 ms.
- Start application: BOOT0 low, RESET low, RESET high.

After `program` and `info`, the application is always started, also after an
error or Ctrl-C, so BOOT0 is never left high. `bootloader` leaves the module in
the bootloader. With `-i uart` the other modules stay in reset as well, and
`reset -i uart` releases them.

### SPI

DIB SPI devices used by default:

| Slot | SPI device       |
|------|------------------|
| DIB1 | `/dev/spidev5.0` |
| DIB2 | `/dev/spidev0.0` |
| DIB3 | `/dev/spidev5.1` |
| DIB4 | `/dev/spidev3.1` |
| DIB5 | `/dev/spidev0.1` |

`-v` prints every SPI frame. Repeated bytes received while waiting for ACK are
printed once with a count.

### USB DFU

After reset into the bootloader, the program waits up to 5 s for a new
`0483:DF11` device. It is "new" if its sysfs name or device number differs from
before the reset. Use `--usb-path` (e.g. `-u 4-1.6`) if more than one module is
in DFU mode at the same time. The program uses Linux usbfs directly
(`/dev/bus/usb`), so libusb and dfu-util are not needed.

The flash layout is read from the DFU alternate setting 0 name, e.g.
`@Internal Flash /0x08000000/16*08Kg`. Only the sectors covered by the image are
erased. If the layout can't be parsed, the whole flash is erased instead. DFU
has no Get ID command, so `info` prints the DFU device and memory layout.

USB device nodes are writable only by root. Run with `sudo`, or add a udev rule,
e.g. `/etc/udev/rules.d/50-stm32-dfu.rules`:

```text
SUBSYSTEM=="usb", ATTR{idVendor}=="0483", ATTR{idProduct}=="df11", MODE="0660", GROUP="plugdev"
```

and reload with `sudo udevadm control --reload-rules`.

### UART on RP1 PIO

The STM32 USART bootloader needs even parity (8E1). The kernel `rp1-pio-uart`
driver (`/dev/ttyPIO0`, `dtoverlay=rp1-pio-uart,tx_pin=3,rx_pin=2`) supports
only 8N1. So the program loads its own 9-bit TX and RX programs into RP1 PIO
through `/dev/pio0` (raw ioctls from `<misc/rp1_pio_if.h>`, no extra library).
They can run next to `rp1-pio-uart`, which stays idle while `bb3-plus` is
stopped. If loading the PIO programs or claiming state machines fails, unload
the driver with `sudo modprobe -r rp1_pio_uart`. Load it again with
`sudo modprobe rp1_pio_uart`.

The default baud rate is 57600. The bootloader detects the baud rate from the
`0x7F` sync byte. Received bytes are read from the PIO FIFO with polling, so
115200 (`-b 115200`) may lose bytes.

## SYSMCU

SYSMCU flash holds the SYSMCU bootloader at `0x08000000` and the application at
`0x08000800`.

### Firmware update through the running firmware

```bash
./dib-fw-upload sysmcu update eez-bb3plus-sysmcu-firmware.bin
```

This uploads the application image to the running SYSMCU firmware over the
normal SYSMCU SPI link (`/dev/spidev3.0`, IRQ GPIO24) with firmware update
frames. See `SYSMCU_Bootloader.md` and `sysmcu_protocol.h`.

1. Each command (BEGIN, DATA in 512-byte chunks, END with zlib CRC32, APPLY) is
   followed by a STATUS frame, which carries back its reply (stop-and-wait, up
   to 5 retries).
2. Any status other than OK aborts the update. Before APPLY the running
   firmware is untouched.
3. After APPLY the program waits 0.5 s and then up to 10 s for regular frames
   (`SYSMCU_TAG`). Until it gets one, it sends frames with tag 0, which SYSMCU
   ignores.

The image is the exact file contents (max 30720 bytes). A `.hex` file is also
accepted. `-a` is not used, offsets are relative to the image start.

SYSMCU frames are 528 bytes + CRC8, the same as `../sysmcu.cpp`.

### First installation through the ROM bootloader

Use this only when SYSMCU flash is empty. Then SYSMCU already runs its STM32
system bootloader, so the program doesn't reset it. For later updates use
`sysmcu update`.

The STM32G0 checks for empty flash only at power-on (or option byte reload),
not at reset. After erasing the flash with SWD, release the ST-Link (it can
hold reset low) and power cycle the BB3+.

Start by checking that the ROM bootloader answers:

```bash
./dib-fw-upload -v --reset --no-start sysmcu info
```

It prints the trace and runs a self test:

1. Get ID twice. It must return product ID `0x460` (STM32G07x/08x).
2. A command with a wrong checksum, which must be NACKed.

All three lines must end with `(OK)`. If sync fails and only `00` is received,
the ROM bootloader isn't running (flash not empty, or SYSMCU held in reset).

Then the SYSMCU bootloader and firmware are programmed with two runs:

```bash
./dib-fw-upload --reset --no-start -a 0x08000000 sysmcu program eez-bb3plus-sysmcu-bootloader.bin
./dib-fw-upload -a 0x08000800 sysmcu program eez-bb3plus-sysmcu-firmware.bin
```

`--reset` is allowed on the first run only, see below.

1. DIB1_CSA (GPIO12) is set low. SYSMCU_CS (GPIO26) is driven low only during
   each bootloader SPI transfer, like the BB3+ H7 implementation does.
2. SYSMCU is programmed with the SPI bootloader protocol over `/dev/spidev3.1`
   (SPI3, shared with DIB4): sync, Get ID, erase, write, verify.
   - Only the 2 KB pages covered by the image are erased, so the second run
     keeps the bootloader written by the first.
   - The second run finds the ROM bootloader already synchronized. It answers
     the sync byte with NACK, which is accepted (confirmed with Get ID).
   - The bootloader ACKs before the flash operation is finished. While flash
     is erased or programmed the STM32G0 CPU stalls, and bytes of the next
     command are lost. So the program waits 100 ms after each page erase and
     5 ms after each 256-byte write. Each page erase and write is retried up to
     3 times.
3. Unless `--no-start` is given, the application is started with the
   bootloader Go command to `0x08000000`, the SYSMCU bootloader. An STM32G0
   latches its empty-flash check at power-on, so a plain reset could still
   start the ROM bootloader.
4. DIB1_CSA and SYSMCU_CS are set high and restored to their previous state.

If the ROM bootloader has seen SPI3 clocks before (SYSMCU traffic from
`bb3-plus`, or DIB4 traffic), its SPI receiver can be out of bit alignment or in
the middle of a command. Sync then fails (e.g. last received byte `0x96`, which
is `0xA5` shifted by 2 bits), or a later command times out. Then power cycle,
or use `--reset` on the first run only:

```bash
./dib-fw-upload --reset --no-start -a 0x08000000 sysmcu program eez-bb3plus-sysmcu-bootloader.bin
./dib-fw-upload -a 0x08000800 sysmcu program eez-bb3plus-sysmcu-firmware.bin
```

`--reset` resets SYSMCU after SPI is opened:

1. UART_TX/DOUT1 (GPIO3), DIB_OE_SYNC (GPIO27), DIB1_CSA and SYSMCU_CS low.
2. Short (500 us) pulse on DIB_OE_SYNC.
3. 200 ms pulse on UART_TX/DOUT1.

After reset the STM32G0 starts its ROM bootloader only while main flash is
empty. **Don't use `--reset` on the second run.** After the first run, the
SYSMCU bootloader is in page 0, so a reset starts it instead of the ROM
bootloader. The second run must connect to the ROM bootloader which the first
run left running (`--no-start`). GPIO3 and GPIO27 are restored at the end.

`sysmcu info` only connects to the ROM bootloader and prints the device ID
(then starts the application, unless `--no-start` is given). Only the SPI
interface is supported for SYSMCU.

DIB1_CSA and SYSMCU_CS are SPI chip selects owned by the kernel, so they can't be
requested through the GPIO character device. Instead they are driven through RP1
registers in `/dev/gpiomem0` (like `pinctrl` does), which needs the `gpio` group
or root.
