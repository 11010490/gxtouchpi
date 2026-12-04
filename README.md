# GX Touch remote display (Raspberry Pi Zero 2 W)

Turns a Raspberry Pi Zero 2 W and a Victron **GX Touch 50/70** into a remote
screen for a **Cerbo GX**. The Pi sits behind the GX Touch in the house; the
Cerbo stays in the equipment enclosure and is reached over Wi-Fi or a USB
Ethernet adapter.

The Pi runs Victron's own **gui-v2**, the same version as the Cerbo's Venus OS
release, natively on its GPU. The screen looks and behaves like a GX Touch
plugged straight into the Cerbo:

- touch works through the HDMI cable, as on the Cerbo
- **Settings → Display & Appearance**: brightness, adaptive brightness (the GX
  Touch's own light sensor) and display-off time; a touch wakes the display
- clock, time zone, language, alarms, notifications, controls and settings all
  come from the Cerbo

```mermaid
flowchart LR
  subgraph house [House]
    T[GX Touch 50/70] -- "HDMI: video + DDC I2C\n(touch 0x38, backlight/light sensor 0x51)" --- P
    P[Pi Zero 2 W\ngui-v2 + gxtouch-bridge]
  end
  subgraph enclosure [Equipment enclosure]
    C[Cerbo GX\nFlashMQ / dbus-flashmq]
  end
  P -- "MQTT (TLS 8883 or 1883)\nWi-Fi or USB Ethernet" --- C
```

**Contents:** [Quick start](#quick-start) ·
[What you need](#what-you-need) · [Build](#build) · [Flash](#flash) ·
[Settings](#settings-gxtouchtxt) · [Security](#security) ·
[Keeping the GUI in step with the Cerbo](#keeping-the-gui-in-step-with-the-cerbo) ·
[Updates over the network](#updates-over-the-network) ·
[Keeping the system up to date](#keeping-the-system-up-to-date) ·
[Troubleshooting](#troubleshooting) · [How it works](#how-it-works) ·
[Layout](#repository-layout)

## Quick start

The **GX Touch manager** guides you through everything below, from a fresh
clone to a display that keeps itself up to date, and does the maintenance
afterwards:

```sh
./gxtouch
```

Its **Overview** lists each step with its state (✓ done, ! needs
attention, ✗ to do) and opens the page for the next one:

| Page | |
|---|---|
| Computer | Docker, disk space, tools, SSH key, GitHub login; installs what is missing |
| Cerbo | What to turn on, finding the Cerbo on the network, testing the connection |
| Build | Building with live progress, the bridge tests, keeping a copy of an image |
| Flash | The settings (passwords are only written to the card), USB mode, flashing |
| Display | Its state, installing a build over the network, logs, restarts, a shell |
| Signing | The YubiKey key (or getting it back on a new computer), the updates project, publishing |
| Maintenance | Venus OS releases (follow, build and install in one go), git, the vulnerability report |
| Guide | This README |

It needs Python 3 with `venv` (Debian/Ubuntu: `python3-venv`); the first run
installs its own copy of [Textual](https://textual.textualize.io) into
`.cache/tui-venv`, pinned with hashes in `tui/requirements.txt`. Steps that ask
questions (sudo, the YubiKey) run in the terminal, then you return to the
manager. By hand, without the manager:

1. **Cerbo:** turn on **Settings → Integrations → MQTT Access**, and note the
   password of **Settings → General → Access & Security → Local network
   security profile**.
2. **Build** the image (Docker; hours the first time, minutes afterwards):
   ```sh
   make
   ```
3. **Flash:** connect the Pi's **USB** port (not PWR IN) to the computer and
   run
   ```sh
   sudo scripts/flash.sh \
     --set WIFI_SSID='My network' --set WIFI_PASSWORD='secret' --set WIFI_COUNTRY=AU \
     --set CERBO_PASSWORD='security profile password' \
     --authorized-keys ~/.ssh/id_ed25519.pub
   ```
4. **Connect:** unplug the Pi from the computer, connect it to the GX Touch
   over HDMI and power it from **PWR IN**. The Victron screen appears after
   about 20 seconds, and the Pi is reachable as `gxtouch.local`.

## What you need

- Raspberry Pi Zero 2 W and a micro SD card (2 GB or more)
- GX Touch 50 or 70 with its cable, and a mini-HDMI to HDMI adapter for the Pi
- 5 V supply for the Pi (2.5 A). The GX Touch's USB lead only takes power:
  plug it into the Pi's USB port with an OTG adapter, or into a separate 5 V
  USB supply. With a USB Ethernet adapter on that port, use a powered hub or
  the separate supply.
- A **2.4 GHz WPA2** Wi-Fi network (the Zero 2 W has no 5 GHz radio, and its
  firmware does not do WPA3), or a USB Ethernet adapter
- On the Cerbo: MQTT access on (see [Quick start](#quick-start))
- To build: a Linux PC with Docker and about 30 GB of free disk

## Build

```sh
make
```

The image is `build/output/images/gxtouchpi.img` (1.2 GB: two 512 MB system
slots for [network updates](#updates-over-the-network), one of them empty).

The **first build takes several hours**: Buildroot compiles everything from
source, and most of the time goes to Qt, which gui-v2 needs, and the kernel.
On an 8-thread laptop with the default 4 jobs it took about 5 hours (Qt QML
twice at about 50 minutes each, the kernel 50 minutes, gui-v2 15 minutes).
Everything stays in `build/output` and a compiler cache in `.cache/`, so
**later builds take minutes**: only changed packages are rebuilt.

| Command | |
|---|---|
| `make` | build the image (in Docker) |
| `make test` | build and run the `gxtouch-bridge` unit tests |
| `make flash` | `sudo scripts/flash.sh` with the built image |
| `make update` | update the Pi over the network (`scripts/update-pi.sh`) |
| `make config` | edit `gxtouch.txt` on the Pi over USB |
| `make br-<target>` | any Buildroot target, e.g. `make br-menuconfig`, `make br-venus-gui-v2-rebuild` |
| `make clean` | delete `build/output` (keeps downloads and the compiler cache) |

`GXTOUCH_JOBS` (default 4) and `GXTOUCH_MEMORY` (default `8g`) limit the
build's load on your machine; each Qt compile job needs about 1.5 GB.

Buildroot does not notice every change by itself. After editing a package
under `br2-external/package/<name>/`, rebuild it with
`make br-<name>-rebuild` before `make`; after changing a patch, use
`make br-<name>-dirclean`.

## Flash

You write the image to the Pi's SD card over a USB cable; the card stays in
the Pi. In **USB boot mode** the Pi shows its SD card to the computer like a
USB stick, and `scripts/flash.sh` writes to it.

### 1. Connect the Pi to the computer

Use a micro-USB **data** cable in the Pi's port marked **USB** (the middle
one), not **PWR IN** (the one at the edge). The computer powers the Pi; the GX
Touch may stay connected.

### 2. Put the Pi into USB boot mode

| Situation | What to do |
|---|---|
| New or blank SD card | Nothing: the Pi starts in USB boot mode by itself. |
| Pi runs this image and is on the network | `ssh root@gxtouch.local gxtouch-rpiboot -y`. It makes the card temporarily unbootable and restarts in USB boot mode. |
| Pi runs this image but cannot be reached | Take the SD card out, then plug in the USB cable: with no card the Pi powers up in USB boot mode. Only then put the card back in. |

In USB boot mode `lsusb` on the computer lists `Broadcom Corp. BCM2710 Boot`.

### 3. Write the image

The first time, give your settings (see [Settings](#settings-gxtouchtxt)):

```sh
sudo scripts/flash.sh \
  --set WIFI_SSID='My network' --set WIFI_PASSWORD='secret' --set WIFI_COUNTRY=AU \
  --set CERBO_PASSWORD='security profile password' \
  --authorized-keys ~/.ssh/id_ed25519.pub
```

Later, `sudo scripts/flash.sh` is enough: the settings, SSH keys and the data
partition (display settings, the Cerbo's pinned TLS certificate, SSH host keys)
are kept. Usually you won't need the cable again: a Pi that runs this image is
[updated over the network](#updates-over-the-network).

The script starts the mass-storage program on the Pi, shows the SD card it
found (its size should match your card), asks before writing, writes the image
and prints `Done`.

### 4. Start the Pi normally

Unplug the USB cable, connect the Pi to the GX Touch and power it from
**PWR IN**.

Changed your mind after `gxtouch-rpiboot`? `sudo scripts/flash.sh --restore`
makes the card bootable again without writing anything.

### `flash.sh` options

| Option | |
|---|---|
| `--set KEY=VALUE` | set a [`gxtouch.txt`](#settings-gxtouchtxt) setting (repeatable) |
| `--settings FILE` | `KEY=VALUE` lines to set, like `--set`, keeping passwords off the command line |
| `--authorized-keys FILE` | enable SSH with these public keys |
| `--full` | also reset the data partition |
| `--config` | only edit `gxtouch.txt`, with `--set` or in an editor; does not write the image |
| `--restore` | make the card bootable again after `gxtouch-rpiboot`, without writing |
| `--device /dev/sdX` | the Pi is already in mass-storage mode; skip rpiboot |
| `-y` | do not ask for confirmation |

The first run builds `rpiboot` from a pinned
[usbboot](https://github.com/raspberrypi/usbboot) release into
`.cache/usbboot` (needs `build-essential`, `pkg-config` and
`libusb-1.0-0-dev`); later runs reuse it.

## Settings (`gxtouch.txt`)

The settings live in `gxtouch.txt` on the boot partition. Set them with
`flash.sh --set` or `--config`; they are applied at every boot.

| Setting | |
|---|---|
| `WIFI_SSID`, `WIFI_PASSWORD`, `WIFI_COUNTRY` | Wi-Fi (2.4 GHz, WPA2 or open). `WIFI_COUNTRY` is the two-letter country code. Leave empty for USB Ethernet. |
| `IP_ADDRESS`, `GATEWAY`, `DNS` | Static address; default is DHCP. A direct Ethernet cable to the Cerbo also works (link-local). |
| `CERBO_HOST` | Empty: find the Cerbo automatically. Otherwise its address or name. |
| `CERBO_PORTAL_ID` | The Cerbo's portal ID. Empty: pair with the first GX device found and stay with it. |
| `CERBO_PASSWORD` | Security profile password; empty for "Unsecured". |
| `CERBO_MQTT_TLS` | `on` (recommended), `off`, or `auto` (default): TLS on 8883, plain 1883 only if 8883 is closed and no Cerbo has been paired yet. |
| `GUI_RENDERER` | `gpu` (default) or `software`. Software rendering does not draw gui-v2's shader effects; use it only to diagnose. |
| `HOSTNAME` | Network name, reachable as `<name>.local` (default `gxtouch`). |

The passwords are readable by root on the Pi and by anyone holding the SD
card. Setting `CERBO_MQTT_TLS=on` and `CERBO_PORTAL_ID` closes the remaining
gaps before the first pairing (see [Security](#security)).

## Security

| Area | What the image does |
|---|---|
| Network | An inbound firewall (nftables) drops everything except replies to the Pi's own connections, DHCP, mDNS, SSDP replies and SSH from private and link-local addresses. Only SSH and mDNS listen at all. The Pi uses the internet only to fetch updates (HTTPS to GitHub). |
| SSH | Only when keys were given when flashing; key login only, no passwords. Network updates also go over SSH, so only those keys can install a new system. |
| Updates | Two ways in: over SSH from the build computer (`update-pi.sh`), or fetched by the Pi itself from the public [gxtouchpi-updates](https://github.com/11010490/gxtouchpi-updates) project. A fetched update is installed only if your YubiKey signed it (with your fingerprint) and it is of a later commit than the running system, so neither GitHub nor someone with your GitHub login can give the Pi other or older software. |
| Cerbo connection | TLS, with the Cerbo's certificate pinned on the first connection. Once paired, the bridge talks only to that Cerbo and only over TLS, also with `CERBO_MQTT_TLS=auto`: it never sends the password unencrypted, and another device posing as a Cerbo is ignored. |
| Services | The bridge (`gxbridge`) and gui-v2 (`gxgui`) run as their own unprivileged users with systemd sandboxing: read-only system, a seccomp system-call filter, and no privileges except one for the bridge: setting the clock. Only the display setup before gui-v2 starts runs as root. |
| System | Read-only root file system. The kernel is trimmed to the drivers this board uses: no USB storage, NFS or USB gadget support, 62 modules instead of about 1800. |
| Clock | The Pi has no clock chip and does not use internet time servers: the bridge sets the clock from the Cerbo's heartbeat, which carries the Cerbo's time. |
| Vulnerabilities | A monthly GitHub workflow (`.github/workflows/cve-report.yml`) checks the image's package versions against the NVD database and keeps one issue, **Monthly vulnerability report**, up to date. |
| Secrets | The Wi-Fi and Cerbo passwords are in `gxtouch.txt` on the SD card. The Cerbo password gives full control of the power system (as the touch screen does), so mount the Pi where the card is not easy to take out. |

To pair with a different Cerbo (replaced, or factory reset), delete the pin
and restart the bridge, or flash with `--full`:

```sh
ssh root@gxtouch.local 'rm /data/gxtouch/cerbo-tls.json && systemctl restart gxtouch-bridge'
```

## Keeping the GUI in step with the Cerbo

The display should run the gui-v2 of the Cerbo's Venus OS release, currently
**v3.86 (gui-v2 1.3.29)**. The Cerbo updates itself when **Settings → General
→ Firmware → Online updates** is set to check and update. The build computer
can follow it automatically:

```sh
scripts/auto-update.sh --install
```

This runs `scripts/auto-update.sh` every hour while you are logged in, on
mains power only. It does nothing unless the checkout is on `main` with no
uncommitted changes, so work in progress on the computer never reaches the
display. Each run:

1. looks up the newest Venus OS release and its gui-v2
   (`scripts/venus-gui-version.sh`), and commits the new version to git;
2. builds the image if the sources changed (about 15 minutes for a new
   gui-v2);
3. updates the Pi over the network if the Pi is reachable and runs an older
   build;
4. reminds you, once per build, to publish it for the Pi to fetch by itself
   ([below](#updates-the-pi-fetches-by-itself)); signing needs you at the
   YubiKey.

So the display catches up with the Cerbo the next time the computer is on
with the Pi in reach, or by itself within an hour of publishing. Until then
it keeps working: `gxtouch-bridge` logs a
warning and `gxtouch-status` shows both versions. You get a desktop
notification when the display was updated or something failed; the log is in
`journalctl --user -u gxtouch-auto-update`. `scripts/auto-update.sh
--uninstall` stops it. To keep it running while you are logged out:
`sudo loginctl enable-linger $USER`.

By hand, the same is:

```sh
scripts/venus-gui-version.sh          # latest Venus OS release, or e.g. v3.90
make
make update
```

When the Cerbo reboots (an update takes about a minute), the screen shows that
it is disconnected and reconnects by itself.

## Updates over the network

The SD card holds two copies of the system, **slots A and B**. An update is
written to the slot that is not running, while the display keeps working,
and then the Pi restarts into it:

```sh
make update            # or: scripts/update-pi.sh [--host 192.168.1.50]
```

```mermaid
flowchart LR
  U[update-pi.sh sends the new system over SSH] --> W[Pi writes it to the other slot and checks it]
  W --> R[restarts into the new slot, on trial]
  R -->|"gui-v2 runs for a minute,\nconnected to the Cerbo, SSH up"| K[new slot kept]
  R -->|"not within 5 minutes,\nor the kernel fails 3 times"| B[back to the previous slot]
```

The new system is only kept once gui-v2 has run on it for a minute, the
bridge is connected to the Cerbo and SSH runs, so the next update can reach
it. If it does not get that far, the Pi goes back to the previous system by
itself, and `update-pi.sh` reports the failure; it does not offer that build
again unless you add `--force`. A system that hangs while starting is reset
by the hardware watchdog (started by U-Boot) and counts as a failed boot. The
update takes a few minutes, most of it sending about 100 MB over Wi-Fi.

`update-pi.sh` stops (`auto-update.sh` tries again an hour later), unless you
add `--force`, while gui-v2 is not running on the Pi (the display is off, for
example) or the Pi is not connected to the Cerbo: the new system could not
prove itself. It refuses, and you flash by cable instead, when:

- the Pi runs an image from before network updates (flash it by cable once);
- the new build changes the boot partition: the boot firmware, the device
  tree (any kernel update), U-Boot or `cmdline.txt`, which both slots share.

The display's settings, the Cerbo pairing and the SSH host keys are on the
data partition, which both slots use. `ssh root@gxtouch.local gxtouch-update
--status` shows the running slot, its build and the slot counters.

### Updates the Pi fetches by itself

The computer does not need to be on, or near the Pi, for the Pi to update.
Every hour the Pi checks the newest release of
[gxtouchpi-updates](https://github.com/11010490/gxtouchpi-updates), a public
GitHub project, and installs it as above, with the same trial and rollback,
when:

- its description (`update.txt`) is signed with a YubiKey key built into the
  running system;
- it is of a later commit than the running system, so an old update cannot
  be sent to it again, and did not fail on this Pi before;
- it keeps the boot partition, and gui-v2 runs connected to the Cerbo.

It downloads the whole update into RAM and checks it against the signed
description before it writes anything, so a broken download never costs the
previous system; an interrupted one continues at the next check.

The computer builds the update and your YubiKey signs it:

```sh
scripts/publish-update.sh     # touch the YubiKey's sensor when it blinks
```

Signing needs you at the YubiKey: it refuses to sign from a background job,
so `auto-update.sh` only reminds you. The published files hold no passwords
or keys; those are only on the Pi's SD card.

**Setting up the YubiKey, once.** It needs a PIN and your fingerprint
(Yubico Authenticator → Passkeys). Plug it in, then:

```sh
scripts/publish-update.sh --new-key   # PIN, then the sensor
git commit -m "Update signing key" br2-external/package/gxtouch-system/files/update-signers
make && make update
```

From that build on, the Pi accepts updates signed with that YubiKey. The
key file on the computer (`~/.ssh/id_ed25519_sk_rk_gxtouch-update`) is
useless without the YubiKey; if it is lost, `cd ~/.ssh && ssh-keygen -K` gets
it back from the YubiKey. If the YubiKey is lost, remove its line from
`update-signers`, create a key on another one and install that build with
`make update`, which goes over SSH and needs no YubiKey.

`ssh root@gxtouch.local journalctl -u gxtouch-fetch-update` shows what the
Pi found on each check.

## Keeping the system up to date

Rebuild and reflash every few months for security fixes. The Pi Zero 2 W has
no firmware chip to update: its boot firmware and the Wi-Fi firmware are on
the SD card and come with the image.

| Part | Pinned in | Update to |
|---|---|---|
| Buildroot 2025.02 LTS (security fixes until March 2028) | `BR_VERSION`, `BR_SHA256` in `scripts/build.sh` | the latest 2025.02.x release |
| Linux, Raspberry Pi 6.12 LTS | the tarball in `gxtouchpi_defconfig`, its hash in `br2-external/patches/linux/linux.hash` | the newest `rpi-6.12.y` commit, then run `scripts/kernel-config.sh` |
| Boot firmware | `br2-external/buildroot-patches/0001-rpi-firmware-*.patch` | a [raspberrypi/firmware](https://github.com/raspberrypi/firmware) release built with a 6.12 kernel |
| gui-v2 | `venus-gui-v2.mk` | the Cerbo's release (see above) |

The monthly vulnerability report (see [Security](#security)) shows when a
rebuild fixes known vulnerabilities; `make br-pkg-stats` makes the same list
locally, in `build/output/pkg-stats.html`.

`scripts/kernel-config.sh` regenerates the trimmed kernel configuration
(`board/gxtouchpi/linux.config`) from Raspberry Pi's `bcm2709_defconfig`, the
modules a running Pi uses (`board/gxtouchpi/kernel-modules.lsmod`) and
`board/gxtouchpi/linux.fragment`. A driver that should be available, e.g.
for another USB Ethernet adapter, goes into the module list or the fragment.
`build.sh` applies `br2-external/buildroot-patches/` to Buildroot itself and
unpacks Buildroot again when they change.

## Differences from a GX Touch on the Cerbo

- For the first seconds after power-on the screen shows a striped, garbled
  picture. The Pi's boot firmware does not accept the GX Touch 70's 1024×600
  resolution and falls back to 640×480 until Linux takes over the display.
- The Cerbo is reached over the network. If it loses power or the network
  drops, the bridge notices within 15 seconds (the Cerbo's heartbeat stops),
  the screen shows that it is disconnected, and it reconnects by itself when
  the Cerbo is back. While the Cerbo is unreachable the display still turns
  off after the Cerbo's display-off time (the last one the Pi saw; 10 minutes
  if it never saw one), and a touch wakes it. When the Cerbo comes back, the
  display lights up once, as a GX Touch does when its Cerbo starts.
- Brightness and adaptive brightness belong to the display: changing them from
  VRM's remote console does not change this screen.
- The classic UI is not available; this screen always runs gui-v2.
- GUI add-ons installed on the Cerbo (`/data/apps`) are not on the Pi.
- The Pi takes its time from the Cerbo once connected. Until then, for about
  the first 20 seconds after power-on, its log shows the build's date.
- The Cerbo's TLS certificate is pinned on the first connection, and the
  display stays paired with that Cerbo (see [Security](#security)).

## Troubleshooting

### Status and logs

Log in with SSH (keys from `--authorized-keys`; root, no password logins):

```sh
ssh root@gxtouch.local
gxtouch-status                               # versions, Cerbo connection, display, touch, power, network
gxtouch-update --status                      # system slot, build, update state
journalctl -b -u gxtouch-bridge -u gxtouch-gui
journalctl -b -u gxtouch-wifi                # Wi-Fi
nft list ruleset                             # firewall
```

### When the Pi is not on the network

The Pi saves its journal, kernel log, failed services and display state to
`log/boot.log` on its data partition 90 seconds after boot and every 15
minutes; `boot-previous.log` holds the boot before, and `failed-update.log`
the last [network update](#updates-over-the-network) that was rolled back.
To read them without a network or SD card reader:

1. Leave the Pi running for 2 minutes, then power it off and take out the SD
   card.
2. Connect the Pi's USB port to the computer, then put the SD card back in.
3. Run `.cache/usbboot/rpiboot -d .cache/usbboot/mass-storage-gadget64`. The
   card appears as a USB disk; partition 4 (`gxdata`) holds `log/`.

The serial console is on GPIO 14/15 at 115200 baud (kernel and systemd
messages; no login).

### Symptoms

| What you see | Likely cause and what to do |
|---|---|
| Striped picture for a few seconds after power-on | Normal: the boot firmware's 640×480 fallback (see above). |
| Screen dark, backlight on | gui-v2 is not running. `journalctl -b -u gxtouch-gui` shows why; it restarts every 2 seconds. |
| Screen frozen | gui-v2 hangs. It is restarted within about three minutes (`gui-v2 has not talked to the bridge` in `journalctl -b -u gxtouch-gui-watchdog`). |
| Glitches, Wi-Fi drops, `supply voltage: TOO LOW` in `gxtouch-status` | The Pi's power supply or cable is too weak. `gxtouch-status` also counts the undervoltage events since boot and shows the CPU temperature (the Pi slows down from 80 °C). |
| Screen dark, backlight off | The system did not get that far. Read `log/boot.log` (see above). |
| Every tap lands in the top-left corner (opens **Controls**) | Touch coordinates are not mapped to the screen: the Qt patch in `br2-external/patches/qt6base` is not active. It matches touch devices whose name contains `generic ft5x06`; check the name with `cat /sys/class/input/input0/name`. |
| Wi-Fi associates, then "Authentication timed out" | Wrong password, a 5 GHz or WPA3-only network, or the Wi-Fi firmware doing the handshake itself (disabled by `/usr/lib/modprobe.d/brcmfmac.conf`). |
| Not reachable as `gxtouch.local` | The computer may not resolve mDNS names; use the Pi's IP address from your router. |
| **Controls** says "No compatible devices found" | Nothing on the Cerbo can be controlled from there (inverter/charger modes, generator, switches). Normal for a Cerbo with no devices connected. |
| "Disconnected", then reconnects | The Cerbo rebooted or updated, or the network dropped. |
| `gui-v2 ... is from vX` warning in the bridge log | The Cerbo runs a different Venus OS release: [update the GUI](#keeping-the-gui-in-step-with-the-cerbo). |
| `update-pi.sh`: "did not work on the Pi; it went back" | The new system did not get gui-v2 connected to the Cerbo with SSH running. Its log is `/data/log/failed-update.log` on the Pi (if it got as far as starting Linux). The Pi runs the previous system as before. |
| Bridge cannot log in | `CERBO_PASSWORD` does not match the Cerbo's security profile, or MQTT access is off on the Cerbo. |
| `ignoring GX device ...: not the paired Cerbo` | The display is paired with another Cerbo. If this one replaced it, [pair again](#security). |
| `TLS certificate changed` | The Cerbo was reset or replaced, or something else answers at its address. If it is your Cerbo, [pair again](#security). |
| Faint stripes in one area while running | Check the GX Touch on the Cerbo itself. On one GX Touch 70 the same stripes showed on both, so they came from the panel, not the Pi. |

## How it works

| Piece | What it does |
|---|---|
| `gxtouch.dtbo` | Describes the GX Touch's I2C devices on the HDMI DDC bus (`i2c2`): the FT5316 touch controller (polled, because the Pi's mini-HDMI does not carry the Cerbo's touch interrupt line) and the backlight MCU. The display mode comes from the panel's EDID. |
| `victron-gxdisp-bl` | Victron's GPL backlight driver from Venus OS: `/sys/class/backlight/gxdisp-*` with brightness, `bl_power` and `auto_brightness` (adaptive brightness runs inside the display, driven by its light sensor). |
| Qt patch | Venus OS's patch that makes Qt treat the FT5316's coordinates as screen coordinates, adapted to the Raspberry Pi kernel's device name (`2-0038 generic ft5x06 (79)`). |
| `venus-gui-v2` | gui-v2 built from the commit the Venus OS release uses, installed in `/opt/victronenergy/gui-v2` as on a GX device and started with `--mqtt 127.0.0.1:1883`. Runs on the GPU (Mesa `vc4`, Qt eglfs on KMS). Two patches (`br2-external/patches/venus-gui-v2`): the Overview page's energy-flow animation only runs while something flows (idle, it made the Pi redraw the screen constantly, about 20% of a CPU core); and the screen blanker is set up in `Main.qml`, so the display also turns off while the Cerbo is unreachable. |
| `gxtouch-bridge` | Local MQTT endpoint for gui-v2. Finds the Cerbo (UPnP/SSDP, or `venus.local`), connects with TLS and the security profile password, pins its certificate and relays everything. It answers for the two display settings the Cerbo cannot know about when the display is not attached to it (`Settings/Gui/Brightness`, `Settings/Gui/AutoBrightness`): they are stored on the Pi and applied to its backlight. It closes the connection when the Cerbo's heartbeat stops for 15 seconds, and sets the Pi's clock from it. |
| `gxtouch-config` | Applies `gxtouch.txt` at boot: hostname, Wi-Fi (`wpa_supplicant`, WPA2-PSK), static address, bridge settings, renderer, SSH keys. |
| `gxtouch-gui-watchdog` | Restarts gui-v2 when it stops talking to the bridge for three minutes (frozen), but not while it waits for an unreachable Cerbo. systemd restarts it when it exits; the hardware watchdog restarts the Pi when the whole system hangs. |
| `gxtouch-bootlog` | Saves the logs, supply voltage and temperature to the data partition for offline diagnosis. |
| U-Boot, `gxtouch-update`, `gxtouch-slot-check` | A/B system slots. U-Boot (`board/gxtouchpi/boot.cmd`) boots slot A or B and counts each boot; `gxtouch-slot-check` confirms a slot once the system is up, so a slot that fails three boots in a row is skipped. The counters are in U-Boot's environment (two copies at 1 MiB on the card) and follow [RAUC](https://rauc.io)'s convention. `gxtouch-update` writes a new system to the other slot for `update-pi.sh`, or fetches one `publish-update.sh` published (`gxtouch-fetch-update.timer`, hourly), checking its signature with `ssh-keygen -Y verify` against `update-signers`. |
| System | Buildroot 2025.02 LTS, Linux 6.12 (Raspberry Pi, trimmed), boot firmware 1.20250915, U-Boot 2025.01, Qt 6.8, systemd, read-only root file system, state on a small data partition (`/data`), hardware watchdog. Boots straight into the GUI; no console on the screen. The build fails if the kernel modules cannot be indexed, modules of an old kernel are left over, or a program needs a library missing from the image. |

The SD card has four partitions: `boot` (firmware, device tree, U-Boot,
`gxtouch.txt`), system slots `A` and `B` (read-only system with its kernel)
and `data` (`/data`: display settings, the Cerbo's TLS pin, SSH host keys,
logs).

## Repository layout

| Path | |
|---|---|
| `br2-external/` | Buildroot external tree: defconfig, board files (kernel configuration, image layout), packages (system services, firewall), Qt patch, `buildroot-patches/` for Buildroot itself |
| `src/gxtouch-bridge/` | The MQTT bridge (C++/Qt), with unit tests (`make test`) |
| `scripts/` | Build, flash, network updates (`update-pi.sh`, `publish-update.sh`, `auto-update.sh`), gui-v2 version sync, kernel configuration, bridge tests, vulnerability report |
| `gxtouch`, `tui/` | The GX Touch manager (Python, Textual) over those scripts |
| `.github/workflows/` | Monthly vulnerability report |
| `docker/` | Build container (Debian 12) |

## Licences

gui-v2 is licensed under the Victron Energy OS license v1, which only permits
use in systems built around Victron Energy products. It is downloaded during
the build, not stored here; the image carries its licence
(`/opt/victronenergy/gui-v2/LICENSE.txt`). The backlight driver
(`br2-external/package/gxdisp-backlight`) is GPL-2.0-or-later, from Venus OS.

The updates published in gxtouchpi-updates are copies of the system: gui-v2
(this code is based on Victron Energy code) and open-source components under
their own licences, among them the GPL, whose source code must be available
to whoever gets them. That project's README offers it on request;
`make br-legal-info` collects it.
