Similar to eez/src/cm5-raspii/spi-test-sysmcu where we tested communication between CM5 Raspi and SYSMCU (SPI3), we need to do the following:

# Step 1 Establish communication and benchmark

This is standalone terminal program used to test SPI communication between CM5 Raspi (SPI master) and DCP405+ module inserted into DIB1 slot (SPI slave).

This communication is already implemented in CM5 STM32H7 module (see dib1_tick in eez/src/bb3/platform/stm32/CM5-H7.cpp), so we will use this implementation as reference.

Also we will use DCP405+ firmware implementation in "eez/src/cm5-raspii/spi-test-dcp405/reference/dcp405+" as reference.

This terminal program should communicate with DCP405+ in a loop and print how many request/response cycles are performed in one second. Apart from the DCP status flags described below, received data is not interpreted.

Here are the GPIO pins used for this communication:

```
- DIB1 SPI
    - DIB1_CSA GPIO12
    - DIB1_IRQ GPIO19
    - DIB1_MISO GPIO13
    - DIB1_MOSI GPIO14
    - DIB1_SCK GPIO15
```

We use the following SPI device: `/dev/spidev5.0`

Enable SPI5 in `/boot/firmware/config.txt`:

```text
[all]
dtoverlay=spi5-1cs,cs0_pin=12
```

Reboot after changing the configuration, then build and run on the CM5:

```bash
make
sudo ./spi-test-dcp405
```

By default, the program uses `/dev/spidev5.0`, `/dev/gpiochip0`, and GPIO line
offset 19 for the active-low DIB1 IRQ. Alternative device paths and an IRQ
offset can be supplied as positional arguments:

```bash
sudo ./spi-test-dcp405 /dev/spidev5.0 /dev/gpiochip0 19
```

The SPI device uses GPIO12 as its active-low chip select. The program sends an
812-byte DCP communication packet plus its CRC-8 whenever IRQ is low and reports
the number of valid request/response cycles and CRC or transfer errors once per
second. A response is valid only when its CRC and DCP405+ tag are correct. After
each transfer, the program waits for a queued rising IRQ edge and then for IRQ
to go low again so the slave has completed and re-armed its DMA. Press Ctrl-C
to stop.

# Step 2 Enable output

When program is started with:

```bash
sudo ./spi-test-dcp405 oe_on
```

or

```bash
sudo ./spi-test-dcp405 oe_off
```

Then enable/disable OE ("Output Enable").

When OE flag is sent through SPI to the DCP405+ we must do one more step: we need to send pulse to DIB_SYNC (GPIO27). Normally, this GPIO is LOW and we need to send pulse like this:

```
DIB_SYNC (GPIO27) <- HIGH
DELAY 1 millisecond
DIB_SYNC (GPIO27) <- LOW
```

The program sends the requested OE state in the next valid SPI transfer. After
the DCP405+ processes that transfer and pulls IRQ low again, the program pulses
DIB_SYNC once and continues benchmarking with the selected OE state. GPIO27 is
requested as an output initialized low and is returned low when the program
exits.

After the first valid response, the program prints the current state of
`RSENSE_ERR`, `PWRGOOD`, `CC_ACTIVE`, `CV_ACTIVE`, and `OVP_FAULT` as `NAME: 0`
or `NAME: 1`, and prints the received 32-bit packet tag in hexadecimal. After
that, it prints only flags whose state changes; the tag is not printed again.
