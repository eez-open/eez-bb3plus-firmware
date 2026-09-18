# Raspberry OS configuration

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
      <action name="Fullscreen"/>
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
    <action name="Fullscreen"/>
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
