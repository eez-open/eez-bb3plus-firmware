# I/O Ports

BB3+ mainboard has 6 I/O ports which are connected to the hosted CM5 Raspberry module.

Here is the port mapping to CM5 connector:

|Direction|BB3+ Usage|CM5 Pin|CM5 Signal|CM5 Description|Raspi function (?)|
|---------|----|-------|----------|---------------|--------------|
|Output|RS485_TX/DOUT3|97|CAM_GPIO0|3.3 V signal: can be a GPIO (GPIO34) or part of the bus with pin 100|UART1_TX (a2)
|Output|RS485_TX_EN/DOUT2|29|GPIO16|GPIO: typically a 3.3 V signal, but can be a 1.8 V signal by connecting GPIO_VREF to CM5_1.8V|PIO[16] (a7)
|Output|UART_TX/DOUT1|56|GPIO3|GPIO: typically a 3.3 V signal, but can be a 1.8 V signal by connecting GPIO_VREF to CM5_1.8V; internal 1.8 kΩ pull-up to GPIO_VREF|	PIO[3] (a7)
Input|UART_RX/DIN1|58|GPIO2|GPIO: typically a 3.3 V signal, but can be a 1.8 V signal by connecting GPIO_VREF to CM5_1.8V; internal 1.8 kΩ pull-up to GPIO_VREF|PIO[2] (a7)
Input|DIN2|35|ID_SC|(RP1 GPIO 1) GPIO: typically a 3.3 V signal, but can be a 1.8 V signal by connecting GPIO_VREF to CM5_1.8V|Note: When using these pins as GPIO pins, add force_eeprom_read=0 to the config.txt file.
Input|RS485_RX/DIN3|100|CAM_GPIO1|3.3 V signal (GPIO35): internally pulled up with 15 kΩ to CM5_3.3V|UART1_RX (a2) Note: CAM_GPIO1 corresponds to GPIO35 on RP1.

# UART test

## Remote UART test

The first UART test communicates with a remote computer through a UART-to-USB adapter. Configure the remote computer to echo every received byte back unchanged. The test sends a payload and passes only when the complete echoed payload matches.

- Connect BB3+ `UART_TX/DOUT1` (CM5 pin 56, GPIO3) to the adapter's UART RX.
- Connect BB3+ `UART_RX/DIN1` (CM5 pin 58, GPIO2) to the adapter's UART TX.
- Connect BB3+ signal ground to the adapter's signal ground.
- The UART signal level is confirmed as 3.3 V. Keep `GPIO_VREF` at the 3.3 V configuration for this setup; do not connect this interface to a 1.8 V-configured input.
- Do not connect or drive `RS485_TX_EN/DOUT2` for this UART test.

GPIO2/GPIO3 are RP1 general-purpose pins, not a hardware PL011 UART, so `/dev/serial0` (which aliases `/dev/ttyAMA10`) does not correspond to this port. Routing UART_TX/UART_RX onto GPIO3/GPIO2 requires the RP1 PIO soft-UART overlay. Add this line to `/boot/firmware/config.txt` under `[all]`:

```text
dtoverlay=rp1-pio-uart,tx_pin=3,rx_pin=2
```

Reboot, then confirm the overlay claimed the pins:

```sh
dmesg | grep rp1_pio_uart
```

This creates `/dev/ttyPIO0`.

### Required RP1 bootloader/firmware update

The `rp1-pio-uart` driver needs PIO interrupt support from the RP1 firmware. With the factory `default` bootloader/EEPROM release, the PIO block is created with zero interrupts and every open of `/dev/ttyPIO0` fails:

```text
rp1-pio 1f00178000.pio: Created instance as pio0 (op count 33, 0 interrupts)
rp1-pio-uart rp1_pio_uart@e: No PIO interrupts - old EEPROM?
```

Opening the device then fails with `ENODEV` (`[Errno 19] No such device`), or with `sudo` it opens but configuration fails with an I/O error. A regular `rpi-eeprom-update -a` on the `default` release channel is not enough to fix this; the fix ships on the `latest` release channel. Switch to it and update:

```sh
sudo raspi-config nonint do_boot_rom E1 1
sudo rpi-eeprom-update -a
```

Then **fully power off and power back on the board** (a warm `sudo reboot` is not enough; the RP1 firmware is only reloaded on a cold power-up). Confirm the fix took effect:

```sh
vcgencmd bootloader_version
dmesg | grep -i -E 'pio0|pio_uart'
```

A working setup reports a nonzero interrupt count, for example:

```text
rp1-pio 1f00178000.pio: Created instance as pio0 (op count 38, 2 interrupts)
rp1-pio-uart rp1_pio_uart@e: PIO UART on GPIOs tx 3 rx 2
```

The test program is [test_uart.py](test_uart.py). It uses 115200 baud, 8 data bits, no parity, and one stop bit by default (the PIO UART only supports 8N1, no hardware flow control). Configure the remote adapter and echo program with the same settings.

On Raspberry Pi OS, install the distribution package:

```sh
sudo apt update
sudo apt install python3-serial
```

Then run:

```sh
python3 test_uart.py /dev/ttyPIO0
```

Seeing the payload in a remote serial terminal proves the BB3+ TX path works, but it does not prove the return path: most terminals display received bytes without transmitting them back. The remote computer must run an echo program that writes every received byte back to the adapter.

The TX and RX paths can be diagnosed independently. To send without waiting for a response:

```sh
python3 test_uart.py /dev/ttyPIO0 --transmit-only
```

To test BB3+ RX, start this command first and then transmit one or more bytes from the remote computer before the timeout expires:

```sh
python3 test_uart.py /dev/ttyPIO0 --receive-only --timeout 10
```

If transmit-only succeeds but receive-only reports no bytes, verify that the adapter TX is connected to BB3+ `UART_RX/DIN1` (GPIO2), the grounds are connected, and hardware/software flow control is disabled on the remote computer.

The command exits with status `0` only when every transmitted byte is received unchanged. A timeout or byte mismatch exits with status `1`; an error opening the serial device exits with status `2`.

This test is for the direct UART pair above. The `UART1_TX`/`UART1_RX` mapping in the table is the RS485-labelled path on CM5 pins 97 and 100 and requires a separate test setup, including its device-tree pinmux and transceiver direction control.

## Remote RS485 test

The RS485 test communicates with a remote computer through an RS485-to-USB adapter. Configure the remote computer to echo every received byte back unchanged. The test asserts `RS485_TX_EN`, sends a payload, releases the line back to receive mode, and passes only when the complete echoed payload matches.

- Connect BB3+ RS485 A to the adapter's A (D+) and RS485 B to the adapter's B (D-).
- Connect BB3+ signal ground to the adapter's signal ground.
- The transceiver direction is controlled by the test program through `RS485_TX_EN/DOUT2` (CM5 pin 29, GPIO16); no manual direction switching is needed.

The firmware `uart1` overlay cannot route the hardware UART1 onto GPIO34/GPIO35 (it only supports pins 14/15, 32/33, or 40/41), and the RP1 PIO block only covers GPIO0-27 (`RP1_PIO_GPIO_COUNT = 28`), so `dtoverlay=rp1-pio-uart,tx_pin=34,rx_pin=35` produces a broken port that returns garbage. This test therefore **bit-bangs 8N1 in userspace** through GPIO34 (TX), GPIO35 (RX), and GPIO16 (DE).

GPIO34/GPIO35 are shared with the CAM/DISP0 connector (`CD0_IO0_MICCLK`/`CD0_IO0_MICDAT0`). The board's base device tree defines an always-on `cam0_reg` regulator that drives GPIO34 — disable it with the board `dtparam`:

```text
camera_auto_detect=0
dtparam=cam0_reg=off
```

Do **not** enable the `rp1-pio-uart` overlay for the RS485 pins; it claims the GPIOs and makes them unavailable to this test.

After reboot, confirm the pins are free:

```sh
gpioinfo -c gpiochip0 | grep -E '"GPIO16"|"GPIO34"|"GPIO35"'
```

A working setup shows no consumer on GPIO34/GPIO35. To return to the UART test, re-enable the UART overlay line and reboot (a normal reboot is enough).

The test program is [test_rs485.py](test_rs485.py). It uses 115200 baud, 8 data bits, no parity, and one stop bit by default. Configure the remote adapter and echo program with the same settings. `RS485_TX_EN` is driven active-high by default; pass `--de-active-low` if the transceiver expects the opposite polarity.

On Raspberry Pi OS, install the distribution package:

```sh
sudo apt update
sudo apt install python3-libgpiod
```

Then run:

```sh
python3 test_rs485.py
```

The command exits with status `0` only when every transmitted byte is received unchanged. A timeout or byte mismatch exits with status `1`; an error claiming the GPIO lines exits with status `2`.

### Known hardware issue: receiver disabled

The THVD1420DR transceiver's receiver enable (`RE`, pin 2) is pulled up to `+VCC_ISO` through **R51 (18 kΩ)**, which permanently disables the receiver. The transmitter works because `DE` is driven by `RS485_TX_EN` (GPIO16), but the receiver path is hard-disabled. GPIO35 (`RS485_RX/DIN3`) will read as a constant high regardless of the bus state.

To enable the receiver, **remove R51** or short the `RE` pin to `GNDIO`. This requires a hardware modification.

# Digital I/O test

The test program is [test_io_ports.py](test_io_ports.py). It drives one `DOUTx` port high or low, or reads the level of one `DINx` port, and prints the resulting level. It needs `python3-libgpiod`, installed as in the RS485 test.

```sh
python3 test_io_ports.py DOUT2 high
python3 test_io_ports.py DOUT2 low
python3 test_io_ports.py DIN2
```

On the 10-pin terminal block, `DOUT1`-`DOUT3` are pins 5-7, `DIN1`-`DIN3` are pins 8-10, and `GND_ISO` is pin 4. Measure the levels against `GND_ISO`.

A `DOUTx` port stays at the requested level after the program exits, because the RP1 pin driver keeps released outputs driven (`persist_gpio_outputs`). It changes only when something else drives the pin.

The ports share pins with the UART and RS485 paths, so some need preparation:

- `DOUT1`/`DIN1` (GPIO3/GPIO2) are claimed while the `rp1-pio-uart` overlay is enabled, and the command fails with `Device or resource busy`. Comment out the overlay line in `/boot/firmware/config.txt` and reboot.
- `DOUT3` (GPIO34) needs `dtparam=cam0_reg=off`, as in the RS485 test.
- `DOUT2` is also `RS485_TX_EN`, and `DOUT3` is also `RS485_TX`. While `DOUT2` is high, the RS485 transmitter drives the bus.
- `DOUT1` is also an input to the SYSMCU reset logic. It resets the SYSMCU only after the bootloader flip-flop has been latched during the SYSMCU programming sequence, so it is safe to drive in normal use.

The command exits with status `0` when the port was driven or read. Invalid arguments or an error claiming the GPIO line exit with status `2`.

