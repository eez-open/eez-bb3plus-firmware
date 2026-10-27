# BB3+ packages

Debian packages of BB3+ for the mainboard with a CM5 and Raspberry Pi OS with
desktop (Debian 13 trixie, arm64).

| Package | Content |
|---|---|
| `bb3-plus` | The program (`/usr/bin/bb3-plus`), its user service, the udev rule of the module bootloader, the group `bb3-plus` and the data folder `/var/lib/bb3-plus` |
| `bb3-plus-system` | The configuration of the system: `bb3-plus-setup`, the desktop session, resource limits, the journal |
| `bb3-plus-dbgsym` | Debug information of the program, not needed to run it |

The control files are in [debian](../debian), everything else that goes into the
packages is in this folder.

## Build

Needs Docker and Node.js. The packages are built in a `debian:trixie` container
([Dockerfile](Dockerfile)), so the versions of the libraries match the target. On
a PC it is a cross build.

```sh
node packaging/build.mjs                     # into packaging/out
node packaging/build.mjs --version 0.2.0
```

The source files are those in git and new files that aren't ignored, also of the
submodules. Without `--version` the version is the one of `debian/changelog` with
the time and the commit, e.g. `0.1.0~git20261122133818.3b9e6ad`, and `.changed` if
there are changes that aren't committed.

## Install

```sh
sudo apt install ./bb3-plus_*.deb ./bb3-plus-system_*.deb
sudo reboot
```

An update doesn't restart a running BB3+ (it would switch the outputs off), the new
version is used from the next start. `sudo apt purge bb3-plus-system bb3-plus`
restores the system files and keeps `/var/lib/bb3-plus`.

## bb3-plus-setup

Changes what isn't a file of a package. `apply` runs at each installation and
update, and can be repeated at any time.

| Command | |
|---|---|
| `bb3-plus-setup status` | What is set, missing, different or in conflict. Exit code 1 if something isn't right |
| `bb3-plus-setup apply` | Configures the system. `--direct`: without the trial, `--user NAME`: the user that runs BB3+ |
| `bb3-plus-setup remove` | Back to the state before `apply` |
| `bb3-plus-setup boot-once nvme\|emmc\|usb\|rpiboot` | The device of the next start only |

| What | How |
|---|---|
| `config.txt` | A marked block at the end ([config.txt](bb3-plus-system/boot/config.txt)). Lines outside it that use the same pins are reported, not removed |
| `cmdline.txt` | Parameters that aren't there are added ([cmdline.txt](bb3-plus-system/boot/cmdline.txt)). A parameter with another value is the user's and stays |
| `overlays/bb3-touch-i2c.dtbo` | Copied, the boot partition is FAT and can't have files of a package |
| `lightdm.conf` | The session `bb3-plus`, automatic login, `session-cleanup`. The old values are kept for `remove` |
| The user | The groups for the devices and the data folder |

**The trial.** A wrong line in `config.txt` can make a unit unbootable, and there is
no other disk on a CM5 Lite. So `apply` writes `tryboot.txt` and
`tryboot-cmdline.txt`, which the bootloader uses for the next start only. When the
system has started with them, `bb3-plus-setup-confirm.service` puts them into
`config.txt` and `cmdline.txt` (the old ones are kept as `*.bb3-plus-backup`). If it
doesn't start, a power cycle brings the old ones back, and `status` shows `PENDING`.

## Power

The service runs BB3+ with `--watchdog` and `--power-off`: Shutdown and the power
switch power off the instrument, and SYSMCU resets the modules when BB3+ stops. See
[src/cm5/README.md](../src/cm5/README.md#power-off-and-watchdog). It needs a SYSMCU
firmware 0.2 or newer, an older one ignores it.

## Safe mode

When BB3+ ends with an error four times in two minutes, systemd stops
`bb3-plus.service` and starts `bb3-plus-safe-mode.service`: BB3+ with `--safe-mode`. It
doesn't start the modules, doesn't recall or save profile 0 and starts no script. It
shows the System update page, so that the firmware of a module that crashes BB3+ can be
replaced. Restart (or `SYSTem:REStart`) starts BB3+ normally, and so does a restart of
Linux.

```sh
journalctl --user -u bb3-plus -u bb3-plus-safe-mode -b
```

## Firmware of the modules and SYSMCU

BB3+ reads the firmware files in `/usr/share/bb3-plus/firmware` (packages) and
`/usr/local/share/bb3-plus/firmware` (by hand), a folder per module in them. The
description in the image tells what it is for, there are no manifests. See
`src/bb3/system_update/firmware_list.h`. The environment variable
`EEZ_BB3_FIRMWARE_PATH` replaces the folders, for tests.

## Desktop session

The session `bb3-plus` is the Raspberry Pi desktop (`labwc-pi`) with
`/usr/share/bb3-plus/xdg` as one more configuration folder. The settings of the user
in `~/.config` are used as on any Raspberry Pi. Our files only:

- keep the TFT (`HDMI-A-2`) for BB3+: full screen, always on top, not in the
  taskbar; other windows open on the monitor (`HDMI-A-1`)
- set the mode of the TFT (it has no EDID)
- keep the panel on the monitor (`monitor=HDMI-A-1` in the settings of the panel, only
  if the user has chosen none)
- don't lock the screen for a user without a password (`bin/swaylock`)
- start `bb3-plus-session.target`, and with it `bb3-plus.service`

When the desktop ends (logout, restart of Linux, crash), BB3+ loses its display and
does its normal shutdown: outputs off, profile and settings saved
(`onDisplayLost` in `src/bb3/main.cpp`). After a crash, or after a logout of a user
without a password, `session-cleanup` restarts LightDM, which logs in again.

```sh
systemctl --user status bb3-plus
journalctl --user -u bb3-plus -b
```

## Tests

```sh
node tests/run.mjs packaging      # bb3-plus-setup, in a temporary folder
```
