#
# EEZ BB3+ script: DIB2 Test Board
# Copyright (C) 2026-present, Envox d.o.o.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.
#

# Reads the I2C temperature sensor and drives the four LEDs of the DIB2 test
# board, plugged into a DIB2 slot with the DIB2 adapter module.
#
# The board has one chip on each of the two buses:
#
#   IC2  P3T1750DP     temperature sensor   I2C, address 48h (49h with JP1 moved)
#   IC1  TLE75004-EPD  four switches, LEDs  SPI, 16-bit frames
#
# The I2C lines are common to all slots, so an answer at 48h says that the board
# is plugged in, but not where. The SPI has a chip select (CSA) for each slot:
# the slot in which the LED driver answers is the slot of the board. That is how
# the script finds it, nobody has to enter the slot.
#
# The parts of this file:
#   1. The buses: bytes over I2C and SPI, with the drivers of Linux
#   2. The chips: what the bytes mean (see the data sheets)
#   3. The simulated board, when BB3+ runs in the simulator
#   4. Looking for the board
#   5. The GUI and the main loop

import ctypes
import errno
import math
import os
import struct
import time

import bb3

# ---------------------------------------------------------------------------
# 1. The buses
# ---------------------------------------------------------------------------

# The I2C bus of the slots. The touch controller of the display is on it too;
# Linux lets one transfer finish before it starts the next one.
I2C_DEVICES = ["/dev/i2c-10", "/dev/i2c-8"]

# The SPI device of each slot: the bus and the chip select
SPI_DEVICES = {
    1: "/dev/spidev5.0",
    2: "/dev/spidev0.0",
    3: "/dev/spidev5.1",
    4: "/dev/spidev3.1",
    5: "/dev/spidev0.1",
}

# requests of the Linux drivers (linux/i2c-dev.h, linux/spi/spidev.h)
I2C_SLAVE = 0x0703
SPI_IOC_WR_MODE = 0x40016B01
SPI_IOC_MESSAGE_1 = 0x40206B00

# The LED driver reads SI at the falling edge of the clock, and the clock is low
# between the transfers: CPOL = 0, CPHA = 1
SPI_MODE_1 = 1
SPI_SPEED_HZ = 1_000_000


class I2cBus:
    def __init__(self):
        device = next((name for name in I2C_DEVICES if os.path.exists(name)), I2C_DEVICES[0])
        self.fd = os.open(device, os.O_RDWR)

    def read(self, address, register, length):
        """Reads bytes from a register of the chip with this address. Raises
        OSError if no chip answers."""
        import fcntl  # only on Linux

        fcntl.ioctl(self.fd, I2C_SLAVE, address)
        os.write(self.fd, bytes([register]))
        return os.read(self.fd, length)

    def close(self):
        os.close(self.fd)


class SpiDevice:
    def __init__(self, slot):
        import fcntl  # only on Linux

        self.fd = os.open(SPI_DEVICES[slot], os.O_RDWR)
        try:
            fcntl.ioctl(self.fd, SPI_IOC_WR_MODE, bytes([SPI_MODE_1]))
        except OSError:
            self.close()
            raise

    def transfer(self, data):
        """Sends the bytes with the chip select low. SPI sends and receives at
        the same time: returns as many bytes as it sent."""
        import fcntl  # only on Linux

        tx = ctypes.create_string_buffer(data, len(data))
        rx = ctypes.create_string_buffer(len(data))
        # struct spi_ioc_transfer: the two buffers, the length, the speed, no
        # delay, 8 bits per word, the rest 0
        message = struct.pack(
            "=QQIIHBBBBBB",
            ctypes.addressof(tx), ctypes.addressof(rx), len(data), SPI_SPEED_HZ,
            0, 8, 0, 0, 0, 0, 0,
        )
        fcntl.ioctl(self.fd, SPI_IOC_MESSAGE_1, message)
        return rx.raw

    def close(self):
        os.close(self.fd)


# ---------------------------------------------------------------------------
# 2. The chips
# ---------------------------------------------------------------------------


class TemperatureSensor:
    """IC2, P3T1750DP"""

    ADDRESSES = [0x48, 0x49]  # the jumper JP1 selects A0: GND (as made) or +3V3
    TEMPERATURE = 0x00  # the register with the temperature
    STEP = 0.0625  # °C

    def __init__(self, bus, address):
        self.bus = bus
        self.address = address

    def read(self):
        """Returns the two bytes of the temperature register, the number in them
        and the temperature."""
        data = self.bus.read(self.address, self.TEMPERATURE, 2)
        # The number has 12 bits, in the upper bits of the two bytes. It is
        # signed (two's complement), high byte first: signed=True does the rest.
        number = int.from_bytes(data, "big", signed=True) >> 4
        return data, number, number * self.STEP


class LedDriver:
    """IC1, TLE75004-EPD. A frame has 16 bits: write or read, the address of a
    register and 8 bits of data. The answer comes with the next frame."""

    # Output register: bit 0 is OUT0 ... bit 3 is OUT3. The LEDs are connected
    # in the other direction, LED2 to OUT3 ... LED5 to OUT0, so the four bits
    # written as a binary number show the LEDs from the left to the right.
    WRITE_OUTPUTS = 0x8000
    READ_OUTPUTS = 0x4002
    READ_INPUTS = 0x4602
    READ_DIAGNOSIS = 0x0001
    RESET = 0x8C40
    CLEAR_OVERLOAD = 0x8D00

    def __init__(self, spi):
        self.spi = spi
        self.overloaded = 0  # the outputs switched off by an overload

    def transfer(self, frame):
        reply = self.spi.transfer(frame.to_bytes(2, "big"))
        return int.from_bytes(reply, "big")

    def is_present(self):
        """Asks for the input register. The answer has the address of the
        register (86h) and the two inputs, which are connected to GND. An empty
        slot answers with all zeros or all ones."""
        self.transfer(self.READ_INPUTS)
        reply = self.transfer(self.READ_DIAGNOSIS)
        return reply & 0xFF7F == 0x8600  # bit 7: an error in an earlier transfer

    def reset(self):
        self.transfer(self.RESET)
        time.sleep(0.001)
        self.overloaded = 0

    def write(self, outputs):
        """Switches the four outputs and reads them back. Returns the frame that
        was sent."""
        if self.overloaded:
            self.transfer(self.CLEAR_OVERLOAD | self.overloaded)
        frame = self.WRITE_OUTPUTS | outputs
        self.transfer(frame)
        diagnosis = self.transfer(self.READ_OUTPUTS)  # the answer to the write
        reply = self.transfer(self.READ_DIAGNOSIS)  # the answer to the read
        if reply != frame:
            raise OSError(errno.EIO, "The LED driver doesn't answer")
        self.overloaded = diagnosis & 0x0F
        return frame


# ---------------------------------------------------------------------------
# 3. The simulated board
# ---------------------------------------------------------------------------


class SimulatedI2cBus:
    """A sensor at 48h, between 22 and 26 °C"""

    def read(self, address, register, length):
        if address != 0x48:
            raise OSError(errno.ENXIO, "No answer")
        temperature = 24 + 2 * math.sin(time.monotonic() / 10)
        number = round(temperature / TemperatureSensor.STEP)
        return (number << 4).to_bytes(2, "big", signed=True)

    def close(self):
        pass


class SimulatedSpiDevice:
    """The LED driver: it answers a frame with the next one"""

    def __init__(self, slot):
        self.outputs = 0
        self.answer = 0

    def transfer(self, data):
        reply = self.answer
        frame = int.from_bytes(data, "big")
        self.answer = 0x1000 if self.outputs else 0x1800  # the diagnosis: Active or Idle
        if frame & 0xFF00 == LedDriver.WRITE_OUTPUTS:
            self.outputs = frame & 0x0F
        elif frame == LedDriver.READ_OUTPUTS:
            self.answer = 0x8000 | self.outputs
        elif frame == LedDriver.READ_INPUTS:
            self.answer = 0x8600
        elif frame == LedDriver.RESET:
            self.outputs = 0
            self.answer = 0x8680
        return reply.to_bytes(2, "big")

    def close(self):
        pass


# ---------------------------------------------------------------------------
# 4. Looking for the board
# ---------------------------------------------------------------------------

simulated = bb3.scpi("SYST:CPU:MOD?") == "Simulator"
open_i2c = SimulatedI2cBus if simulated else I2cBus
open_spi = SimulatedSpiDevice if simulated else SpiDevice


def find_sensor(bus):
    for address in TemperatureSensor.ADDRESSES:
        sensor = TemperatureSensor(bus, address)
        try:
            sensor.read()
            return sensor
        except OSError:
            pass  # no chip with this address
    return None


def free_slots():
    """The slots without a module that BB3+ talks to: only there the script may
    use the SPI. First the empty ones (EMPT), then the ones where BB3+ saw
    something that isn't a module with a firmware (NFIR)."""
    slots = {"EMPT": [], "NFIR": []}
    for slot in range(1, bb3.scpi("SYST:SLOT?") + 1):
        state = bb3.scpi(f"SYST:UPD:MOD? {slot}", raw=True).split(",")[0]
        if state in slots:
            slots[state].append(slot)
    return slots["EMPT"] + slots["NFIR"]


def find_leds():
    """The LED driver and its slot"""
    for slot in free_slots():
        try:
            spi = open_spi(slot)
        except OSError as error:
            bb3.log(f"Slot {slot}: {error}", "warning")
            continue
        try:
            driver = LedDriver(spi)
            if driver.is_present():
                driver.reset()
                return driver, slot
        except OSError as error:
            bb3.log(f"Slot {slot}: {error}", "warning")
        spi.close()
    return None, 0


# ---------------------------------------------------------------------------
# 5. The GUI and the main loop
# ---------------------------------------------------------------------------

# The sequences, in the order of the options of the dropdown Pattern. A step is
# the four LEDs from the left (LED2) to the right (LED5).
PATTERNS = [
    [0b1000, 0b0100, 0b0010, 0b0001],  # Running light
    [0b1000, 0b0100, 0b0010, 0b0001, 0b0010, 0b0100],  # Back and forth
    [0b0000, 0b1000, 0b1100, 0b1110, 0b1111, 0b0111, 0b0011, 0b0001],  # Fill and empty
    [0b1111, 0b0000],  # Blink
    list(range(16)),  # Binary counter
]

LED_NAMES = ["led2", "led3", "led4", "led5"]

SENSOR_PERIOD = 0.5  # s, between two readings of the temperature
SEARCH_PERIOD = 2.0  # s, between two searches for the board

ui = bb3.gui.open("DIB2 Test Board.res")

i2c = None  # the I2C bus
sensor = None  # the temperature sensor, None: not found
leds = None  # the LED driver, None: not found
leds_on = 0b0000  # the LEDs that are on
step = 0  # the next step of the sequence
next_step_time = 0.0  # when it is due (time.monotonic())
t_min = t_max = None


def show_board(slot=0):
    """The state of the search"""
    ui.sensor_found = sensor is not None
    ui.leds_found = leds is not None
    if sensor and leds:
        ui.board = f"Slot {slot}"
        if simulated:
            ui.hint = "BB3+ runs in the simulator: the board is simulated."
        else:
            ui.hint = f"Sensor: I2C address {sensor.address:02X}h. LED driver: SPI, {SPI_DEVICES[slot]}."
    elif sensor:
        ui.board = "Only the sensor"
        ui.hint = "The sensor answers on I2C, but the LED driver doesn't answer on SPI in any free slot."
    else:
        ui.board = "Not found"
        ui.hint = "Plug the test board into the DIB2 adapter module."


def search():
    """Looks for what isn't found yet."""
    global i2c, sensor, leds
    if i2c is None:
        i2c = open_i2c()
    sensor = find_sensor(i2c)
    if sensor and leds is None:
        # the search on the SPI only when the sensor says that the board is there
        leds, slot = find_leds()
        show_board(slot)
        if leds:
            print(f"The board is in slot {slot}")
            set_leds(leds_on)
    else:
        show_board()


def lose_board(error):
    """A chip doesn't answer any more: the board was unplugged."""
    global sensor, leds
    print(f"The board is gone: {error}")
    if leds:
        leds.spi.close()
    sensor = leds = None
    ui.running = False
    show_board()


def read_temperature():
    global t_min, t_max
    try:
        data, number, temperature = sensor.read()
    except OSError as error:
        lose_board(error)
        return
    t_min = temperature if t_min is None else min(t_min, temperature)
    t_max = temperature if t_max is None else max(t_max, temperature)
    ui.temperature = temperature
    ui.min_max = f"{t_min:.1f} / {t_max:.1f} °C"
    ui.i2c_data = f"{data.hex(' ').upper()} = {number} x {TemperatureSensor.STEP} °C"


def set_leds(value):
    """Switches the LEDs and shows them in the GUI."""
    global leds_on
    try:
        frame = leds.write(value)
    except OSError as error:
        lose_board(error)
        return
    leds_on = value
    for i, name in enumerate(LED_NAMES):
        setattr(ui, name, bool(value & 0b1000 >> i))
    text = f"{frame >> 8:02X} {frame & 0xFF:02X} = outputs {value:04b}"
    ui.spi_data = text if not leds.overloaded else f"Overload, outputs {leds.overloaded:04b}"


def restart_sequence():
    global step, next_step_time
    step = 0
    next_step_time = time.monotonic()


def next_step():
    global step, next_step_time
    steps = PATTERNS[ui.pattern]
    set_leds(steps[step % len(steps)])
    step += 1
    # The time of the next step is counted from this one's, not from now: the
    # time the transfers take doesn't change the frequency.
    next_step_time = max(next_step_time + 1 / ui.frequency, time.monotonic())


# the user touched one of the LEDs
def toggle_led(i):
    if leds is None:
        bb3.gui.error("The LED driver isn't found")
        return
    ui.running = False
    set_leds(leds_on ^ 0b1000 >> i)


for index, led_name in enumerate(LED_NAMES):
    ui.on_action(f"toggle_{led_name}")(lambda index=index: toggle_led(index))


# the user switched the sequence on or off
@ui.on_change("running")
def running_changed(on):
    if on and leds is None:
        ui.running = False
        bb3.gui.error("The LED driver isn't found")
    elif on:
        restart_sequence()
    elif leds:
        set_leds(0b0000)


@ui.on_change("pattern")
def pattern_changed(_):
    restart_sequence()


@ui.on_change("frequency")
def frequency_changed(value):
    global next_step_time
    next_step_time = time.monotonic() + 1 / value


@ui.on_action("exit")
def exit_script():
    ui.close()


ui.pattern = 0
ui.frequency = 2.0
show_board()

next_search_time = next_sensor_time = 0.0
try:
    # until Exit (the sequence goes on while the GUI is in the background)
    while ui.is_open:
        now = time.monotonic()
        if not (sensor and leds) and now >= next_search_time:
            search()
            next_search_time = now + SEARCH_PERIOD
        if sensor and now >= next_sensor_time:
            read_temperature()
            next_sensor_time = now + SENSOR_PERIOD
        if leds and ui.running and now >= next_step_time:
            next_step()
        # The handlers above run while the script waits here: until the next
        # step, but not longer than 50 ms
        wait = 0.05
        if leds and ui.is_open and ui.running:
            wait = min(wait, max(next_step_time - time.monotonic(), 0.001))
        bb3.sleep(wait)
finally:
    # Runs also after a stop (Stop on the Scripts page): the LEDs go off
    if leds:
        try:
            leds.write(0b0000)
        except OSError:
            pass  # the board was unplugged
        leds.spi.close()
    if i2c:
        i2c.close()
