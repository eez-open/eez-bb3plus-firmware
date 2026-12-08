# Raspberry OS configuration

The Debian packages configure all of this and install BB3+, see
[packaging/README.md](../../packaging/README.md). This document describes the
configuration by hand, for development. The complete lines for `config.txt` and
`cmdline.txt` are in [packaging/bb3-plus-system/boot](../../packaging/bb3-plus-system/boot).

## Touch

The GSL1680 touch controller (address `0x40`) and the TCA9554A I/O expander
share one I2C bus on GPIO38 (SDA) and GPIO39 (SCL). On every start `bb3-plus`
uploads about 17.7 KB of firmware to the GSL1680 (it is kept in the chip's RAM).
The bus speed sets how long this takes. The Welcome page stays up until touch
initialization has finished.

### Hardware I2C at 400 kHz (recommended)

GPIO38/39 can be driven by the RP1 I2C6 controller. No stock `dtparam` sets
its speed on CM5, so the repository has its own overlay,
[overlays/bb3-touch-i2c.dts](overlays/bb3-touch-i2c.dts). It enables I2C6 on
GPIO38/39 at 400 kHz, the GSL1680's maximum.

1) Build and install the overlay:

```bash
cd src/cm5/overlays
dtc -@ -I dts -O dtb -o bb3-touch-i2c.dtbo bb3-touch-i2c.dts
sudo cp bb3-touch-i2c.dtbo /boot/firmware/overlays/
```

2) Add to `config.txt` (and remove the `i2c-gpio` line below, if present):

```
dtoverlay=bb3-touch-i2c
```

3) Reboot. The bus appears as `/dev/i2c-10`.

Status: verified on the reference unit. Touch initialization takes 427 ms at
400 kHz. The bit-banged bus below was not measured; at its ~100 kHz the
firmware upload alone is estimated at about 1.6-2 s.

### Bit-banged I2C (fallback)

Add to `config.txt`: `dtoverlay=i2c-gpio,i2c_gpio_sda=38,i2c_gpio_scl=39,bus=8`

This creates `/dev/i2c-8`. It is a software (GPIO) bus that runs at about
100 kHz.

### Which bus is used

`bb3-plus` opens `/dev/i2c-10` first and falls back to `/dev/i2c-8`, so it
works with either configuration. The log shows the bus and the touch init time
(as measured on the reference unit with the hardware bus):

```
I2C: using /dev/i2c-10
GSL1680 touch initialized successfully in 427 ms
```

The `bb3-plus` process needs read/write access to the I2C device (on Raspberry
OS, membership in the `i2c` group).

## SPI3 (SYSMCU and DIB3)

1) Add to `config.txt`:

```
[All]
dtoverlay=spi3-2cs,cs0_pin=26,cs1_pin=4
```

This creates `/dev/spidev3.0` for SYSMCU on GPIO26 and `/dev/spidev3.1`
for the second SPI3 device on GPIO4. Reboot after changing `config.txt`.

The `bb3-plus` process also needs read/write access to `/dev/spidev3.0` and
`/dev/gpiochip0`. Add its user to the groups owning those devices, then log out
and back in. The device paths and IRQ offset can be overridden with
`EEZ_SYSMCU_SPI_DEVICE`, `EEZ_GPIO_CHIP`, and `EEZ_SYSMCU_IRQ_OFFSET`.

## SPI5 (DIB1 DCP405+)

Add to `config.txt`:

```text
[all]
dtoverlay=spi5-1cs,cs0_pin=12
```

This creates `/dev/spidev5.0` for the DCP405+ module in DIB1. The `bb3-plus`
process also needs read/write access to `/dev/spidev5.0` and `/dev/gpiochip0`.
The defaults are GPIO19 for the active-low DIB1 IRQ and GPIO27 for DIB_SYNC.
They can be overridden with `EEZ_DIB1_SPI_DEVICE`, `EEZ_GPIO_CHIP`,
`EEZ_DIB1_IRQ_OFFSET`, and `EEZ_DIB_SYNC_OFFSET`.

## I/O ports

The rear panel I/O connector has three digital inputs and three digital
outputs, isolated by an ISO6763F (non-inverting; an output of the isolator is
low while its input side is unpowered). BB3+ drives them through the RP1 GPIOs
(`src/cm5/io_port.cpp`), each pin is its own line request of `/dev/gpiochip0`.

| Pin (SCPI) | Signal | Terminal | r1B1, r1B2 | r1B3, r1B4 | Also |
|---|---|---|---|---|---|
| 1 | DIN1 | 8 | GPIO2 | GPIO2 | UART RX |
| 2 | DIN2 | 9 | GPIO1 (ID_SC) | GPIO34 (CAM_GPIO0) | |
| 3 | DIN3 | 10 | GPIO35 (CAM_GPIO1) | GPIO1 (ID_SC) | RS485 RX |
| 4 | DOUT1 | 5 | GPIO3 | GPIO3 | UART TX, SYSMCU programming sequence |
| 5 | DOUT2 | 6 | GPIO16 | GPIO16 | RS485 transmit enable |
| 6 | DOUT3 | 7 | GPIO34 (CAM_GPIO0) | GPIO0 (ID_SD) | RS485 TX |

The revision of the mainboard comes from SYSMCU. An output of one revision is an
input of another one, so without it (a SYSMCU firmware older than 0.2, or no
EEPROM on the mainboard) DIN2, DIN3 and DOUT3 aren't used: BB3+ logs it and refuses
a function on these pins with error -241.

`GND_ISO` is terminal 4. The pin numbers are the numbers of
`SYSTem:DIGital:PIN<n>`, `SYSTem:DIGital:INPut:DATA?`/`OUTPut:DATA` and the
I/O pins page; the inputs are the trigger sources `PIN1` to `PIN3`.

1) `config.txt`:

```text
[all]
force_eeprom_read=0
camera_auto_detect=0
dtparam=cam0_reg=off
```

- `force_eeprom_read=0`: GPIO0 is ID_SD and GPIO1 ID_SC, the firmware would read a
  HAT EEPROM on them.
- `dtparam=cam0_reg=off`: the base device tree has a camera regulator that
  drives GPIO34.
- No `dtoverlay=rp1-pio-uart` line: the overlay takes GPIO2/GPIO3, then DIN1,
  DOUT1 and the UART can't be used. BB3+ logs `IO port: cannot request GPIO2
  for DIN1: Device or resource busy (remove dtoverlay=rp1-pio-uart from
  config.txt)` and refuses a function on these pins with error -241.

2) The `bb3-plus` process needs read/write access to `/dev/gpiochip0` (the
`gpio` group).

Check after a reboot that nothing else has the lines:

```sh
gpioinfo -c gpiochip0 | grep -E '"GPIO(0|2|3|16|34|35)"'
```

While `bb3-plus` runs, the six lines have the consumer `bb3-plus-io`.

### Sampling the inputs

The field `din` of BB3+ itself (push slot 0, the Studio Scope, the data logging items
`"DIN1",(@0)` ...) has the input levels sampled at a fixed period by the RP1 PIO, with DMA (`src/cm5/din_sampler.cpp`, piolib
built in from `src/cm5/piolib`). A reading has one bit per sampled input, the raw level
(the polarity of the pin isn't applied).

The PIO function exists on GPIO0 - GPIO27 only, so an input on GPIO34 or GPIO35 isn't
sampled:

| Mainboard | Sampled | Not sampled |
|---|---|---|
| r1B1, r1B2 | DIN1 (GPIO2), DIN2 (GPIO1) | DIN3 (GPIO35) |
| r1B3, r1B4 | DIN1 (GPIO2), DIN3 (GPIO1) | DIN2 (GPIO34) |
| not known | DIN1 (GPIO2) | DIN2, DIN3 |

The pins stay GPIO: the PIO reads their pads, the line requests above don't change. The
same state machine samples DIB_SYNC (GPIO27): a rising edge in the readings is where they
were at a sync pulse of the modules, so the data logging and the times of the push port
samples (`FRAME_SAMPLES_TIME`) line the inputs up with the module streams as they line up
the modules with each other. A reading counts as taken in the middle of its period, as
the average of a module reading is.

- Rate: 1 MSPS down to 4 kSPS, the period a multiple of 20 ns (4 PIO cycles at 200 MHz
  times an integer divider). A longer period is sampled at 250 us, so a sync pulse (at
  least 1 ms) is in 4 readings at least; the data logging and the push port take the
  reading in the middle of each of their periods.
- Only while a push subscription (`SUBScribe:SAMPles 0,"din",<period>`) or the data
  logging asks for `din`, at the shortest period asked for. Each start loads the
  program, claims a state machine and the DMA; a stop gives them back.
- A sync pulse is matched to its edge by the time (within 50 ms): the time of a reading
  is known from the DMA reads that waited for their buffer. Measured with the pulses of
  a data logging of two modules: the position of each pulse within 0.1 ms of the time
  the level was polled at 1 MSPS, within half a reading at 4 kSPS.
- A lost reading is counted exactly (a word counter in the samples), the readings after
  it keep their numbers. A loss longer than the counter (131 ms at 1 MSPS) is measured
  from the time.

Requirements: `/dev/pio0` (the `rp1_pio` driver of the Raspberry Pi kernel), read/write
for the `bb3-plus` process (`crw-rw---- root gpio`). Without it BB3+ logs `DIN sampler:
cannot open the RP1 PIO (/dev/pio0): ..., BB3+ has no field din` and has no fields.

Measured on the reference unit (r1B2, kernel 6.18.50, 2026-12-02) with the sampler in a
test program next to the running bb3-plus:

| | Readings lost | CPU of the test program |
|---|---|---|
| 1 MSPS, 10 s | 0 | 1.0 % of a core |
| 1 MSPS, 60 s while bb3-plus records DCP405+ U, I at 128 kSPS | 20 in 4 gaps (at most 8 in a row) | 1.2 % |
| 500 kSPS to 763 S/s, 3 s each | 0 | 0.2 - 0.7 % |

A start takes about 1 ms, a stop up to one DMA buffer (about 20 ms of samples). The debug
log (category `din`, level 3) has the starts (state machine, program address, divider,
rate, DMA buffers) and the losses, at most one line a second.

On the kernel 6.18.50 a signal or a stop (SIGSTOP, gdb) during a DMA read ends it with
ETIMEDOUT, which piolib treats as a fatal "Error communicating with RP1". In bb3-plus it
is an error in the log and the sampler goes on (`src/cm5/piolib/README.md`); the sampler
thread takes no signals but its own wake signal. The first read after another PIO user
can return a stale DMA burst (8 copies of one word), which the sampler skips.

### UART

The UART on DIN1 (RX) and DOUT1 (TX) is bit-banged, the RP1 PIO UART is not
used (`src/cm5/uart_bitbang.*`):

- TX: a thread sets GPIO3 for each bit and busy-waits until the end of the bit.
  It writes the RP1 RIO registers through `/dev/gpiomem0` (the `gpio` group),
  the ioctl of `/dev/gpiochip0` was too slow and too often late. The timeline
  starts again with each frame, so a delay spoils one byte, not the following
  ones. It uses CPU only while it sends. A real-time priority is requested for
  it, granted only if the user may (`ulimit -r`, e.g. `@gpio - rtprio 50` in
  `/etc/security/limits.conf`).
- RX: GPIO2 is requested with edge events. A thread decodes the frames from the
  kernel timestamps of the edges, so it uses CPU only while the line moves.

Rates: 9600, 14400, 19200 and 38400 baud; 6 to 8 data bits, no, even or odd
parity, 1 or 2 stop bits. 9600 is the default.

The timing depends on the load of the CPU, the kernel isn't real-time. Measured
on the reference unit (2026-11-21, bb3-plus running with a DCP405+ in slot 1,
the TX observed by sampling the GPIO3 pad, the RX through a loopback on GPIO16):

| | 9600 / 19200 baud | 38400 baud |
|---|---|---|
| TX: frames with a bit late by more than half a bit (normal priority) | about 0.4 % | about 1 to 1.7 % |
| TX: the same with a real-time priority | 0 to 0.3 % | about 0.3 to 0.5 %, sometimes more |
| RX: bytes lost or wrong | about 0.1 % | about 0.8 % |

Above 38400 baud the RX loses too many edges (two edges within the interrupt
latency of the kernel): about 17 % bad bytes at 115200. Received bytes with a
framing or parity error are dropped. When the UART is closed, the debug log
(`platform`, level 1) has the RX framing and parity error counts and the
number of late TX frames.

### RS485

The RS485 transceiver (THVD1420) shares DOUT2 (transmit enable), DOUT3 (TX)
and DIN3 (RX). BB3+ has no RS485 function: while DOUT2 is high the transceiver
drives the RS485 lines with the level of DOUT3. Its receiver is disabled on the
r1B2/r1B3 boards: RE (pin 2) is pulled up to `+VCC_ISO` by R51 (18 kΩ); remove
R51 or tie RE to `GNDIO` to enable it. The receiver output doesn't load DIN3
while it is disabled.

### Not implemented

- PWM on DOUT2: there is no PWM driver, the function is refused with error
  -241.

## TFT LCD

1) Add to `cmdline.txt`: `video=HDMI-A-2:800x480MR@60D`.

2) Edit `.config/kanshi/config`:

```
profile {
    output HDMI-A-2 enable scale 1.000000 mode 800x480@59.354 position 1920,0 transform normal
    output HDMI-A-1 enable scale 1.000000 mode 1920x1080@60.000 position 0,0 transform normal
}

profile {
    output HDMI-A-2 enable scale 1.000000 mode 800x480@59.354 position 0,0 transform normal
}
```

## BB3+ Application

1) Edit `.config/labwc/rc.xml`

```
<?xml version="1.0"?>
<openbox_config xmlns="http://openbox.org/3.4/rc">
  ...
  <windowRules>
    <windowRule identifier="bb3-plus" serverDecoration="no">
      <action name="MoveToOutput" output="HDMI-A-2"/>
    </windowRule>
  </windowRules>
  ...
</openbox_config>
```

This will open BB3+ application on TFT LCD.

### Exclusive use of the TFT LCD (HDMI-A-2)

The TFT LCD (`HDMI-A-2`) must be used only by the BB3+ application. The
external monitor on `HDMI-A-1` remains a normal Labwc desktop (panel, mouse,
other programs). USB keyboards are not restricted. SSH must stay enabled as the
recovery path.

Add the following to `.config/labwc/rc.xml` (inside `<openbox_config>`, before
the `bb3-plus` window rule):

```
<windowRules>
  <!-- every other window opens on the external monitor; the bb3-plus rule below overrides it -->
  <windowRule identifier="*">
    <action name="MoveToOutput" output="HDMI-A-1"/>
  </windowRule>
  <windowRule identifier="bb3-plus" serverDecoration="no">
    <action name="MoveToOutput" output="HDMI-A-2"/>
  </windowRule>
</windowRules>
```

- Touch needs no Labwc configuration: it is not handled by the kernel or Labwc
  but in user space by the `bb3-plus` application itself.
- The `*` rule makes new windows open on `HDMI-A-1`.

Reload the configuration with `pkill -HUP -x labwc` (from SSH, `labwc
--reconfigure` fails with "LABWC_PID not set").

#### Panel only on the external monitor

Labwc cannot keep its panel off one output: with only `HDMI-A-2` present, the
panel (`wf-panel-pi`) moves onto the TFT LCD. So the panel is started and
stopped by `kanshi` according to the connected displays. The mouse cursor is
allowed on the TFT LCD (it can be useful), so the two displays are placed side by
side with no gap.

1) Create `~/.config/labwc/autostart`. It replaces `/etc/xdg/labwc/autostart`,
so it is a copy of it without the `wf-panel-pi` line:

```
/usr/bin/lwrespawn /usr/bin/pcmanfm-pi &
/usr/bin/kanshi &
/usr/bin/lxsession-xdg-autostart
```

2) Create `~/.config/kanshi/panel.sh` and make it executable (`chmod +x`):

```sh
#!/bin/sh
# Usage: panel.sh start|stop. Called from kanshi profiles.
case "$1" in
start)
  pgrep -x wf-panel-pi >/dev/null || setsid /usr/bin/lwrespawn /usr/bin/wf-panel-pi >/dev/null 2>&1 &
  ;;
stop)
  pkill -f '[l]wrespawn /usr/bin/wf-panel-pi'
  pkill -x wf-panel-pi
  ;;
esac
```

The `[l]` makes `pkill -f` not match its own command line. A script is used
because inline `exec pkill ...; pkill ...` in the kanshi config did not stop the
panel on unplug.

3) Edit `.config/kanshi/config` (this replaces the TFT LCD profiles above):

```
profile {
    output HDMI-A-2 enable scale 1.000000 mode 800x480@59.354 position 1920,0 transform normal
    output HDMI-A-1 enable scale 1.000000 mode 1920x1080@60.000 position 0,0 transform normal
    exec /home/envox/.config/kanshi/panel.sh start
}

profile {
    output HDMI-A-2 enable scale 1.000000 mode 800x480@59.354 position 0,0 transform normal
    exec /home/envox/.config/kanshi/panel.sh stop
}
```

When the external monitor is unplugged the panel may flash on the TFT LCD for a
moment before `kanshi` stops it.

4) In `.config/wf-panel-pi/wf-panel-pi.ini` add `monitor=HDMI-A-1` under
`[panel]`. This only selects the output when both displays are connected; it
does not stop the panel from using `HDMI-A-2` when that is the only output.

Do not test hotplugging with `wlr-randr --off`: on the reference unit this left
`HDMI-A-1` stuck disabled until the monitor was physically replugged.

#### Blank blue desktop on the TFT LCD

When BB3+ is not running, the TFT LCD shows a plain solid blue screen: no icons,
no panel. The panel (`wf-panel-pi`) already appears only on `HDMI-A-1`. Replace
`.config/pcmanfm/default/desktop-items-HDMI-A-2.conf` with:

```
[*]
desktop_bg=#1D60EC
desktop_shadow=#1D60EC
desktop_fg=#E8E8E8
desktop_font=Nunito Sans Light 12
wallpaper=/usr/share/rpd-wallpaper/sunrise.jpg
wallpaper_mode=color
show_home=0
show_documents=0
show_trash=0
show_mounts=0
folder=/home/envox/.config/bb3-empty-desktop
```

and create the empty folder: `mkdir -p ~/.config/bb3-empty-desktop`. Restart the
desktop with `pkill -x pcmanfm` (the real process name is `pcmanfm`, not
`pcmanfm-pi`; `lwrespawn` starts it again).

Status: verified by screenshot on the reference unit with an external monitor
connected. BB3+ is fullscreen on `HDMI-A-2` and the external monitor shows the
normal desktop with panel. Touch on the TFT LCD was confirmed working. Unplugging and
replugging the external monitor was also verified: the panel never appears on
the TFT LCD and returns to the external monitor when it is reconnected. A cold
boot without the external monitor was also verified: nothing from Labwc appears
on the TFT LCD, the panel appears on the external monitor when it is connected
later, and its Shutdown Options (shutdown, reboot, logout, lock) work.

Note: when testing, never restart `kanshi` or `wf-panel-pi` by hand from an SSH
shell. They inherit that shell's environment (no `LABWC_PID`, `DISPLAY`,
`DESKTOP_SESSION`, `XDG_MENU_PREFIX`, `XDG_CURRENT_DESKTOP`), and the panel then
misses the shutdown entry or its logout/reboot/shutdown buttons do nothing. Start
them from a process Labwc launched, or reboot.

2) Configure BB3+ to start automatically.

Make sure the application has been built and the executable exists at:

```
/home/envox/Documents/GitHub/eez-bb3plus-cm5-firmware/src/cm5/build/bb3-plus
```

Configure LightDM to automatically log in as `envox` and start the Labwc
Wayland session. Edit `/etc/lightdm/lightdm.conf` and set the following values
in the `[Seat:*]` section:

```ini
[Seat:*]
user-session=rpd-labwc
autologin-user=envox
autologin-session=rpd-labwc
```

Create the systemd user service directory:

```bash
mkdir -p ~/.config/systemd/user
```

Create `~/.config/systemd/user/bb3-plus.service` with the following content:

```ini
[Unit]
Description=BB3+ application
After=default.target

[Service]
Type=simple
WorkingDirectory=/home/envox/Documents/GitHub/eez-bb3plus-cm5-firmware/src/cm5/build
Environment=XDG_RUNTIME_DIR=/run/user/1000
Environment=WAYLAND_DISPLAY=wayland-0
Environment=DISPLAY=:0
ExecStartPre=/usr/bin/test -S /run/user/1000/wayland-0
ExecStart=/home/envox/Documents/GitHub/eez-bb3plus-cm5-firmware/src/cm5/build/bb3-plus
Restart=on-failure
RestartSec=2
RestartForceExitStatus=10
SuccessExitStatus=10

[Install]
WantedBy=default.target
```

The paths and UID `1000` above assume the user is `envox` and the repository
is checked out in `/home/envox/Documents/GitHub`. Adjust them when using a
different user or location.

Reload the user service manager and enable the service:

```bash
systemctl --user daemon-reload
systemctl --user enable --now bb3-plus.service
```

Enable lingering so the `envox` user service manager starts during boot:

```bash
sudo loginctl enable-linger envox
```

The service retries every two seconds until Labwc creates the Wayland socket,
then starts BB3+. Restart in BB3+ (the menu, `SYSTem:RESTart`) exits with
code 10, which the service treats as a clean exit and starts BB3+ again.
Shutdown exits with 0, and BB3+ stays stopped. Check the configuration and current-boot logs with:

```bash
systemctl --user is-enabled bb3-plus.service
systemctl --user status bb3-plus.service
loginctl show-user envox -p Linger
journalctl --user -u bb3-plus.service -b
```

Reboot and verify that BB3+ starts automatically and opens fullscreen on
`HDMI-A-2`. To disable automatic startup for recovery:

```bash
systemctl --user disable --now bb3-plus.service
sudo loginctl disable-linger envox
```

## Boot and shutdown splash

Plymouth draws the boot, reboot and shutdown splash (`quiet splash` is already in
`cmdline.txt`). The default Raspberry OS theme is `pix`. Switch to the `glow`
theme (the `-R` rebuilds the initramfs, this takes a while):

```bash
sudo plymouth-set-default-theme -R glow
```

Check with `plymouth-set-default-theme`. Other installed themes are in
`/usr/share/plymouth/themes/`. Status: theme switched on the reference unit; how
it looks on the TFT LCD (800x480), with an external monitor attached, and on
shutdown has not been checked yet.

## Power off and watchdog

SYSMCU supervises BB3+ (`supervisor.h` in `eez-bb3plus-sysmcu-firmware`, firmware 0.2
or newer):

- **Power switch** (or button): SYSMCU tells BB3+, which saves, switches the outputs
  off and powers off Linux (`systemctl poweroff`, `src/cm5/power.cpp`). SYSMCU cuts
  the power when the CM5 is off, after 30 s in any case, and at once if the switch
  is switched ON and OFF again. If BB3+ doesn't run, SYSMCU presses the power button
  of the CM5.
- **Standby**: the hardware holds the power while the power switch is ON (r1B3), or
  the test jumper of the power button is inserted (JP8 on r1B1). After Shutdown in
  BB3+ SYSMCU then switches the AC power of the modules off (2 beeps) and waits. An
  encoder press starts the instrument again, switch OFF cuts the power.
- **Shutdown** in BB3+ does the same with the option `--power-off`. Without it, it
  only ends BB3+.
- **Reboot** in BB3+ (main menu, Reset/Power) saves like Shutdown and reboots Linux
  (`systemctl reboot`) with the option `--power-off`. SYSMCU isn't told and keeps the
  power on. Without the option, it only ends BB3+.
- **Every other power off of Linux** (the desktop menu, `sudo poweroff`): the package
  has `bb3-plus-power-off.service`, which tells SYSMCU (`bb3-plus
  --tell-power-off`), so it doesn't go on without the CM5.
- **Safe mode**, with the option `--safe-mode`: the modules are not started, see
  [packaging/README.md](../../packaging/README.md#safe-mode).
- **Watchdog**, with the option `--watchdog`: when BB3+ stops sending frames for 5 s
  (a crash, a hang, also of Linux), SYSMCU resets the modules, so their outputs go
  off. A new BB3+ within this time ends the watch, it resets the modules itself.
  Don't use it for debugging, a breakpoint stops the frames too. BB3+ logs a gap
  longer than 1 s.

The service of the package uses both options. The user of BB3+ must be allowed to
power off and reboot: `packaging/bb3-plus/60-bb3-plus.rules` (polkit), for the group
`bb3-plus`.

## Firmware update of the modules and SYSMCU

The page System update (Settings, System information, System update) uploads a
`.hex` or `.bin` firmware file from the `Updates` folder of the storage
(`~/.bb3_plus/storage/Updates`) to SYSMCU or to the module in a slot. The code
is `src/bb3/system_update` (the steps), `firmware_upload.cpp` (the module
bootloader) and `sysmcu.cpp` (SYSMCU).

- A module is reset into its STM32 system bootloader through SYSMCU (RESET and
  BOOT0). If a USB DFU device (`0483:DF11`) appears within 5 s, the firmware
  goes over USB (DCP405+), otherwise over the DIB SPI of the slot (STM32
  bootloader SPI protocol, needs a module whose SPI is on the bootloader pins,
  e.g. the new MIO168+ revision).
- SYSMCU gets the application image (at most 30720 bytes) through its running
  firmware, which keeps it in its staging area. The SYSMCU bootloader installs
  it at the next power up, so BB3+ has to be shut down after the upload.

The USB DFU device nodes are writable only by root. Add a udev rule for the
user that runs BB3+, `/etc/udev/rules.d/50-stm32-dfu.rules`:

```text
SUBSYSTEM=="usb", ATTR{idVendor}=="0483", ATTR{idProduct}=="df11", MODE="0660", GROUP="plugdev"
```

reload with `sudo udevadm control --reload-rules` and check that the user is
in the `plugdev` group (`groups`).

## Miscellaneous

1) If mouse is slow, add to cmdline.txt: `usbhid.mousepoll=2`


# Debug with GUI over X using VSCode

- Start VcXsrv Windows X Server
- In PowerShell start:

```
$env:DISPLAY = "127.0.0.1:0.0"
ssh -vvv -Y -T envox@bb3plus "tail -f /dev/null"
```

- (Optionally?) In Terminal in VSCode start:

```
ss -ltn | grep ':6010'
xauth -f /home/envox/.Xauthority list
```

- Start Debugger in VSCode

# CM5 Pins

- SYSMCU SPI
    - SYSMCU_CS GPIO26
    - SYSMCU_IRQ GPIO24
    - DIB4_MISO GPIO5
    - DIB4_MOSI GPIO6
    - DIB4_SCLK GPIO7

- DIB_OE_SYNC/DIB_SYNC GPIO27

- DIB1 SPI
    - DIB1_CSA GPIO12
    - DIB1_IRQ GPIO19
    - DIB1_MISO GPIO13
    - DIB1_MOSI GPIO14
    - DIB1_SCK GPIO15

- Touch I2C (GSL1680, TCA9554A)
    - SDA GPIO38
    - SCL GPIO39
