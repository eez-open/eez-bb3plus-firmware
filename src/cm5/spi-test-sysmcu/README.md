This is standalone terminal program used to test SPI communication between CM5 Raspi (SPI master) and SYSMCU (SPI slave).

This communication is already implemented in CM5 STM32H7 module (see eez/src/bb3/sysmcu.cpp), so use this implementation as reference.

This terminal program should communicate with SYSMCU in a loop and print out any change in encoder_value_delta and encoder_sw.

SPI3 is used and probably this needs to be enabled in Raspberry OS configuration.

Build and run on the CM5:

```bash
make
sudo ./spi-test-sysmcu
```

By default, the program uses `/dev/spidev3.0`, `/dev/gpiochip0`, and GPIO line
offset 24 for the active-low SYSMCU IRQ. Alternative device paths and an IRQ
offset can be supplied as positional arguments:

```bash
sudo ./spi-test-sysmcu /dev/spidev3.0 /dev/gpiochip0 24
```

The SPI device must use GPIO26 as its active-low chip select. Press Ctrl-C to
stop the program.