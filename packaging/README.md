# BB3+ packages

Debian packages of BB3+ for the mainboard with a CM5 and Raspberry Pi OS with
desktop (Debian 13 trixie, arm64).

| Package | Content |
|---|---|
| `bb3-plus` | The program (`/usr/bin/bb3-plus`), its user service, the udev rule of the module bootloader, the group `bb3-plus` and the data folder `/var/lib/bb3-plus` |
| `bb3-plus-python` | The Python script plugin (`/usr/lib/bb3-plus/scripting`): BB3+ runs `.py` scripts with `python3`, see [docs/python-scripts.md](../docs/python-scripts.md). Optional, `bb3-plus` recommends it |
| `bb3-plus-system` | The configuration of the system: `bb3-plus-setup`, the desktop session, resource limits, the journal |
| `bb3-plus-firmware` | The firmware of SYSMCU and of our modules, see [below](#firmware-of-the-modules-and-sysmcu) |
| `bb3-plus-dbgsym` | Debug information of the program, not needed to run it |

The control files are in [debian](../debian), everything else that goes into the
packages is in this folder.

## Build

Needs Docker and Node.js. The packages are built in a `debian:trixie` container
([Dockerfile](Dockerfile)), so the versions of the libraries match the target. On
a PC it is a cross build.

```sh
node packaging/build.mjs                     # into packaging/out
node packaging/build.mjs --version 0.1.3
```

The source files are those in git and new files that aren't ignored, also of the
submodules. The version of the program is in [src/version.cmake](../src/version.cmake). The
packages of a release have this version and one more number, e.g. `0.1.3`. Without
`--version` it is a build: the last release (the tag `v0.1.*` before the commit), the time
and the commit, e.g. `0.1.3+git20261123133000.a9874e5`, and `.changed` if there are changes
that aren't committed. For apt it is newer than `0.1.3` and older than `0.1.4`, so a build
can be installed over the release it is based on. Before the first release of a program
version it is `0.1.0~git...`, older than `0.1.0`. The tags must be fetched (a clone with
its history).

## Install on a new unit

A BB3+ mainboard with a CM5 (with eMMC, or CM5 Lite with an SSD).

**1. Raspberry Pi OS.** Write **Raspberry Pi OS (64-bit) with desktop** with Raspberry Pi
Imager, to the SSD or the eMMC. The user, host name, SSH and time zone are the answers
to the questions of Imager. A CM5 starts from the SSD only if its bootloader is set so
(`BOOT_ORDER=0xf246` with `sudo rpi-eeprom-config --edit`, on a CM5 with eMMC from the system
on the eMMC). Start the unit, with a monitor, keyboard and mouse or over SSH.

**2. The packages.** From a release of this repository (while it is private, a GitHub
login with access to it is needed, `gh auth login`), on the unit or on a PC and then
copied to the unit. `dev` is the last development build ([Release](#release)), a release
has the name of its tag, e.g. `v0.1.3`:

```sh
gh release download dev -R eez-open/eez-bb3plus-cm5-firmware --clobber \
    -p 'bb3-plus_*.deb' -p 'bb3-plus-python_*.deb' -p 'bb3-plus-system_*.deb' -p 'bb3-plus-firmware_*.deb'
```

`gh release list -R eez-open/eez-bb3plus-cm5-firmware` shows the releases. Or packages built
with `build.mjs` and `firmware.mjs` (above). `bb3-plus-dbgsym` is only needed for a debugger.
Remove the files of an earlier download first, or `apt` gets two versions of a package.

**3. Install.**

```sh
sudo apt install ./bb3-plus_*.deb ./bb3-plus-python_*.deb ./bb3-plus-system_*.deb ./bb3-plus-firmware_*.deb
sudo reboot
```

`apt` installs what the packages need from the repositories of Raspberry Pi OS (the
unit needs the internet). The files are given together: `bb3-plus` only
recommends the other three, and there is no BB3+ repository to find them in.
`bb3-plus-python` can be left out (no Python scripts, no `python3`). The first
start after it uses the new boot configuration on trial ([bb3-plus-setup](#bb3-plus-setup)),
then BB3+ is on the TFT. Check:

```sh
sudo bb3-plus-setup status
systemctl --user status bb3-plus
```

**4. Firmware.** A module or SYSMCU whose firmware doesn't fit this BB3+ is shown with
"Update needed". The firmware of `bb3-plus-firmware` is installed on the System update
page (Settings, System info), or with `SYSTem:UPDate:MODule`.

**A newer version** is installed the same way, with the files of the newer release or of
`dev`.
`apt` doesn't restart a running BB3+ (it would switch the outputs off): BB3+ shows that
it has to be restarted, `SYSTem:REStart` or Restart on the System update page. With a
package repository the System update page does it ([Update](#update)).

`sudo apt purge bb3-plus-system bb3-plus` restores the system files and keeps
`/var/lib/bb3-plus`.

## Update

The System update page of BB3+ (also `SYSTem:UPDate:SOFTware`) checks for a new version,
downloads it while BB3+ works, and installs it. BB3+ has no rights to install anything. It
starts `bb3-plus-update@<action>.service`, which runs [update](bb3-plus/update) as root.
The polkit rule allows only these actions, without parameters:

| Action | |
|---|---|
| `check` | Reads the package lists of the BB3+ source (`/etc/apt/sources.list.d/bb3-plus.sources`), no others |
| `download` | Downloads the new packages, and those of the installed version, to go back |
| `install` | Installs the new packages |
| `rollback` | Installs the packages of the version before the last update, without a network |

Only the installed `bb3-plus*` packages are updated, with what they need (`--only-upgrade
--no-remove`). A package that isn't installed, e.g. `bb3-plus-python` on a unit installed
before the package existed, is installed once by hand (`sudo apt install bb3-plus-python`
with the repository, or the file). The state is in `/run/bb3-plus/update`, the log in
`journalctl -u 'bb3-plus-update@*'`.

The installation:

1. The service takes the lock `/run/bb3-plus/update.lock` and sets the state `installing`.
2. BB3+ sees it, does its shutdown (outputs off, profile 0 saved) and ends as with
   `SYSTem:REStart`. Its service starts it again, and `wait-update` waits for the lock.
3. The settings and profiles are copied to `/var/lib/bb3-plus/backup` (the last three
   are kept), then the packages are installed.
4. The lock is free, the new BB3+ starts. If the installation failed, the old one does, and
   shows the error.

If the new BB3+ crashes at each start, the [safe mode](#safe-mode) offers the version
before. BB3+ looks for a new version once a day (switch on the page), and announces it once.

### Repository

[repo.mjs](repo.mjs) makes an apt repository of static files, with several versions and
the suites `testing` and `stable`:

```sh
node packaging/repo.mjs add out/bb3-plus_0.2.0_arm64.deb out/bb3-plus-system_0.2.0_all.deb
node packaging/repo.mjs promote 0.2.0      # testing -> stable
node packaging/repo.mjs serve              # http://127.0.0.1:8000, for tests
```

It is signed with the key in `out/repo-key`. A test key is made if there is none. The key of
the releases isn't made yet. A unit uses the repository with:

```sh
ssh -N -R 8000:127.0.0.1:8000 bb3plus      # in a test: the server of the PC on the unit
sudo cp bb3-plus-archive-keyring.asc /usr/share/keyrings/
sudo tee /etc/apt/sources.list.d/bb3-plus.sources <<EOF
Types: deb
URIs: http://127.0.0.1:8000
Suites: testing
Components: main
Architectures: arm64
Signed-By: /usr/share/keyrings/bb3-plus-archive-keyring.asc
EOF
```

## Settings of Linux

BB3+ can change these settings of Linux on its display (the pages Ethernet settings and Set
date and time). There are no SCPI commands for it.

| Setting | With |
|---|---|
| Wired network: DHCP or a fixed address, gateway, DNS server | NetworkManager (`nmcli`) |
| Host name | `hostnamectl`, `/etc/hosts` |
| Time zone, network time, date and time | `timedatectl` |
| Password of the user that runs BB3+ | `chpasswd`. If there is one, the current one is needed, as with `passwd` |
| SSH on and off | `systemctl`, host keys are made if there are none |

BB3+ has no rights for it. It sends a request to `/run/bb3-plus/settings.sock`, which only the
group `bb3-plus` can open. `bb3-plus-settings.socket` starts
[settings](bb3-plus/settings) as root for each request, which knows only these actions and checks
every value. The user ID comes from systemd, not from the request. The password is never in
a command line, in a file or in the journal.

- A fixed address is refused if another device in the network has it (`arping`).
- After a change of the network the SCPI server closes its connection and starts again.
- SSH with the password needs `PasswordAuthentication` of sshd, the page says if it is off.
  In a `user-data` file it is `ssh_pwauth: true`.
- If cloud-init manages `/etc/hosts` (`manage_etc_hosts: true`, Imager sets it), the old host
  name is there again after a restart. Only `sudo` notices it, with a warning.

```sh
journalctl -u 'bb3-plus-settings@*'
```

## bb3-plus-setup

Changes what isn't a file of a package (`/usr/sbin`, run it with `sudo`). `apply` runs at each
installation and update, and can be repeated at any time.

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
switch power off the instrument, Reboot reboots Linux, and SYSMCU resets the modules
when BB3+ stops. See [src/cm5/README.md](../src/cm5/README.md#power-off-and-watchdog).
It needs a SYSMCU firmware 0.2 or newer, an older one ignores it.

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

[firmware.mjs](firmware.mjs) builds the firmwares in a container
([firmware.Dockerfile](firmware.Dockerfile): the compiler of Arm, the version of
STM32CubeIDE) and makes the package `bb3-plus-firmware`:

```sh
node packaging/firmware.mjs                  # the commit HEAD
node packaging/firmware.mjs --worktree       # the files as they are
node packaging/firmware.mjs --worktree mio168plus     # only this firmware, no package
node packaging/firmware.mjs --worktree --build-id test sysmcu  # build id "test", not the commit
node packaging/firmware.mjs --version 0.1.3+fw1       # a release
```

The firmwares are folders of this repository: `eez-bb3plus-sysmcu-firmware`,
`modules/module-dcp405plus` and `modules/module-mio168plus`, with the module interface in
`modules/interface` (the list is in `firmware.mjs`). The build in the description of an
image is the last commit that changed its folder or the interface (for SYSMCU only
`modules/interface/cmake`), so a firmware whose sources didn't change is the same image in
the next package. With `--worktree` and changed files it is the commit, `-dirty` and the
time. `--build-id` puts the same build id in every image, so images built from different
commits can be compared byte for byte.

The images (`.bin`, `.hex`, `.elf`) are in `out/firmware`. It checks that each image has a
description, for the right target, with the layout of the module assets that this BB3+
knows. A release is built from the commit, so it refuses `--worktree` and `--build-id`. A
change of only the firmwares is a release with the same version and `+fw1`, `+fw2`.

## Release

[.github/workflows](../.github/workflows) on GitHub:

| Workflow | When | What |
|---|---|---|
| Tests | By hand, pull request, part of Release | Builds the simulator and the modules on Linux, runs all tests |
| Release | The tag `v<version>`, e.g. `v0.1.3` | Tests, packages (on arm64), firmwares, a draft release with the files |
| Development build | By hand, from a branch | Packages (on arm64) and firmwares with the version of a build, without the tests. They replace the files of the pre-release `dev` |

Steps of a release:

1. Module firmwares: the version in the `.eez-project`, for SYSMCU in `version.h`.
2. The tag. The workflow tests and builds.
3. `repo.mjs add` (the suite `testing`), install on the reference unit, `node tests/run.mjs
   --target hw`. The released images are the ones to be tested, not those of CubeIDE.
4. `repo.mjs promote` (`stable`), publish the release on GitHub.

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
- leave the TFT out of the screen blanking (`bin/wlopm`, raspi-config runs `wlopm --off *`)
- keep the TFT on and in its mode (`bb3-plus-display.service`, [display](bb3-plus-system/display)):
  the Screen Configuration of the desktop or a command can change it, and a touch
  can't switch it on again (the touch panel isn't an input device of Linux)
- don't force libliftoff of wlroots (`WLR_DRM_FORCE_LIBLIFTOFF`, set by `labwc-pi`): with it
  a monitor stays black after its standby
- start `bb3-plus-session.target`, and with it `bb3-plus.service`

BB3+ uses the Wayland driver of SDL, without vsync (`bb3-plus.service`). When the desktop
ends (logout, restart of Linux, crash), systemd stops BB3+ or it loses its display, and it
does its normal shutdown: outputs off, profile and settings saved (SIGTERM and `SDL_QUIT`,
`onDisplayLost` for X11, in `src/bb3/main.cpp`). After a crash, or after a logout of a user
without a password, `session-cleanup` restarts LightDM, which logs in again.

When the memory runs out, BB3+ isn't the program the kernel kills (`OOMScoreAdjust`), it
isn't swapped out (`mlockall`), and the threads of the module exchanges have a higher
priority than the programs of the desktop (`LimitRTPRIO`, `LimitNICE` in
[user@.service.d](bb3-plus-system/user@.service.d)).

```sh
systemctl --user status bb3-plus
journalctl --user -u bb3-plus -b
```

## Tests

```sh
node tests/run.mjs packaging      # bb3-plus-setup and the session in a temporary folder; the update, the settings, labwc and the firmwares in Docker
```
