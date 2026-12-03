# GX Touch remote display (Raspberry Pi Zero 2 W)

A small Raspberry Pi OS image that turns a Pi Zero 2 W and a Victron GX Touch
50/70 into a remote screen for a Cerbo GX. The Pi sits with the GX Touch in
the house; the Cerbo stays in the equipment enclosure and is reached over the
network (Wi-Fi or a USB Ethernet adapter).

The Pi runs Victron's own **gui-v2** (the same version as the Cerbo's Venus OS
release), natively and GPU-accelerated, so the screen looks and behaves like a
GX Touch plugged into the Cerbo:

- touch works through the HDMI cable, exactly as on the Cerbo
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

## How it works

| Piece | What it does |
|---|---|
| `gxtouch.dtbo` | Describes the GX Touch's I2C devices on the HDMI DDC bus (`i2c2`): FT5316 touch controller (polled; the Pi's mini-HDMI does not carry the Cerbo's touch interrupt line) and the backlight MCU. |
| `victron-gxdisp-bl` | Victron's GPL backlight driver (from Venus OS): `/sys/class/backlight/gxdisp-*` with brightness, `bl_power` and `auto_brightness` (adaptive brightness runs inside the display, driven by its light sensor). |
| Qt patch | Venus OS's patch that makes Qt treat the FT5316's coordinates as screen coordinates. |
| `venus-gui-v2` | gui-v2 built from the commit the Venus OS release uses, installed in `/opt/victronenergy/gui-v2` like on a GX device, started with `--mqtt 127.0.0.1:1883`. |
| `gxtouch-bridge` | Local MQTT endpoint for gui-v2. Finds the Cerbo (UPnP/SSDP, or `venus.local`), connects with TLS and the security profile password, and relays everything. It answers for the two display settings the Cerbo cannot know about when the display is not attached to it (`Settings/Gui/Brightness`, `Settings/Gui/AutoBrightness`): they are stored on the Pi and applied to its backlight. |
| System | Buildroot 2025.02 LTS, Qt 6.8, systemd, read-only root file system, state on a small data partition, hardware watchdog. Boots straight into the GUI; no console on the screen. |

## What you need

- Raspberry Pi Zero 2 W and a micro SD card (1 GB or more)
- GX Touch 50 or 70 with its cable; a mini-HDMI to HDMI adapter for the Pi
- 5 V supply for the Pi (2.5 A). The GX Touch's USB lead only takes power: plug
  it into the Pi's USB data port with an OTG adapter, or into a separate 5 V
  USB supply. With a USB Ethernet adapter on that port, use a powered hub or
  the separate supply.
- On the Cerbo: **Settings → Integrations → MQTT Access: On**. Note the
  password of **Settings → General → Access & Security → Local network
  security profile**.

## Build

Needs Docker, about 30 GB of disk and 1–2 hours the first time:

```sh
make
```

The image is `build/output/images/gxtouchpi.img`. Other Buildroot targets go
through `make br-<target>`, e.g. `make br-menuconfig`. `GXTOUCH_JOBS` (default
4) and `GXTOUCH_MEMORY` (default 8g) limit the build's load on your machine.

## Flash with rpiboot

Connect the Pi's USB data port (marked **USB**, not PWR IN) to the computer. A
Pi with a blank SD card goes into USB boot mode by itself. Then:

```sh
sudo scripts/flash.sh \
  --set WIFI_SSID='My network' --set WIFI_PASSWORD='secret' --set WIFI_COUNTRY=NL \
  --set CERBO_PASSWORD='security profile password' \
  --authorized-keys ~/.ssh/id_ed25519.pub
```

The script builds `rpiboot` from a pinned
[usbboot](https://github.com/raspberrypi/usbboot) (needs `build-essential`,
`pkg-config` and `libusb-1.0-0-dev`), boots the Pi's mass-storage gadget so the
SD card appears as a USB disk, writes the image and fills in
[`gxtouch.txt`](br2-external/board/gxtouchpi/gxtouch.txt) on the boot
partition. Disconnect it from the computer and power it normally.

Settings in `gxtouch.txt`:

| Setting | |
|---|---|
| `WIFI_SSID`, `WIFI_PASSWORD`, `WIFI_COUNTRY` | Wi-Fi (2.4 GHz). Leave empty for USB Ethernet. |
| `IP_ADDRESS`, `GATEWAY`, `DNS` | Static address; default is DHCP. A direct Ethernet cable to the Cerbo also works (link-local). |
| `CERBO_HOST` | Empty: find the Cerbo automatically. Otherwise its address or name. |
| `CERBO_PORTAL_ID` | Pick one GX device when there are several on the network. |
| `CERBO_PASSWORD` | Security profile password; empty for "Unsecured". |
| `CERBO_MQTT_TLS` | `auto` (default: TLS on 8883, plain 1883 only if 8883 is closed), `on`, `off`. |
| `GUI_RENDERER` | `gpu` (default) or `software`. |
| `HOSTNAME` | Network name, reachable as `<name>.local`. |

`sudo scripts/flash.sh --config` edits the file on the Pi without rewriting
the card.

## Keeping the GUI in step with the Cerbo

The display should run the gui-v2 of the Cerbo's Venus OS release (currently
v3.85, gui-v2 1.3.22). After updating the Cerbo:

```sh
scripts/venus-gui-version.sh   # or: scripts/venus-gui-version.sh v3.90
make
ssh root@gxtouch.local gxtouch-rpiboot -y
sudo scripts/flash.sh
```

`gxtouch-rpiboot` makes the SD card temporarily unbootable so the Pi falls
back to USB boot. Flashing over an existing installation keeps `gxtouch.txt`,
`authorized_keys` and the data partition (display settings, the Cerbo's pinned
TLS certificate, SSH host keys); `--full` resets them. `sudo scripts/flash.sh
--restore` undoes `gxtouch-rpiboot` without writing. If the versions differ,
`gxtouch-bridge` logs a warning and `gxtouch-status` shows both.

## Differences from a GX Touch on the Cerbo

- If the network to the Cerbo drops, gui-v2 shows that it is disconnected and
  reconnects by itself.
- Brightness and adaptive brightness belong to the display: changing them from
  VRM's remote console does not change this screen.
- Switching to the classic UI is not available; this screen always runs gui-v2.
- The TLS certificate of the Cerbo is pinned on first connection. After a
  factory reset or a new Cerbo, delete `/data/gxtouch/cerbo-tls.json` on the Pi
  (or flash with `--full`).

## Troubleshooting

Log in with SSH (key from `authorized_keys` on the boot partition):

```sh
gxtouch-status                       # versions, Cerbo connection, display, touch, network
journalctl -u gxtouch-bridge -u gxtouch-gui
```

The serial console is on GPIO 14/15 at 115200 baud (kernel and systemd
messages; no login).

Without network: the Pi saves the journal and kernel log to `log/boot.log` on
its data partition 90 s after boot and every 15 minutes (`boot-previous.log`
holds the boot before). Remove the SD card, connect the Pi's USB port to the
computer, insert the card and run `.cache/usbboot/rpiboot -d
.cache/usbboot/mass-storage-gadget64`: partition 3 (`gxdata`) appears as a USB
disk.

## Layout

| Path | |
|---|---|
| `br2-external/` | Buildroot external tree: defconfig, board files, packages, Qt patch |
| `src/gxtouch-bridge/` | The MQTT bridge (C++/Qt), with tests: `make test` |
| `scripts/` | build, flash, gui-v2 version sync, bridge tests |
| `docker/` | Build container (Debian 12) |

gui-v2 is licensed under the Victron Energy OS license v1, which only permits
use in systems built around Victron Energy products.
