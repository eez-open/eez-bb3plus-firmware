# Raspberry OS configuration

## Touch

1) Touch I2C, add to `config.txt`: `dtoverlay=i2c-gpio,i2c_gpio_sda=38,i2c_gpio_scl=39,bus=8`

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

2) Configure BB3+ to start automatically.

Make sure the application has been built and the executable exists at:

```
/home/envox/Documents/GitHub/eez-bb3plus-cm5-firmware/eez/src/cm5-raspii/build/bb3-plus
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
WorkingDirectory=/home/envox/Documents/GitHub/eez-bb3plus-cm5-firmware/eez/src/cm5-raspii/build
Environment=XDG_RUNTIME_DIR=/run/user/1000
Environment=WAYLAND_DISPLAY=wayland-0
Environment=DISPLAY=:0
ExecStartPre=/usr/bin/test -S /run/user/1000/wayland-0
ExecStart=/home/envox/Documents/GitHub/eez-bb3plus-cm5-firmware/eez/src/cm5-raspii/build/bb3-plus
Restart=on-failure
RestartSec=2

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
then starts BB3+. Check the configuration and current-boot logs with:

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
