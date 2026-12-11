# For developers

How the display's system is built and put together. For building and using
a display, see the [README](../README.md).

## Build commands

| Command | |
|---|---|
| `make` | build the image (in Docker) |
| `make test` | build and run the `gxtouch-bridge` unit tests |
| `make test-tui` | the GX Touch manager's tests (`./gxtouch --test`; no display or network needed) |
| `make flash` | `sudo scripts/flash.sh` with the built image |
| `make update` | update the Pi over the network (`scripts/update-pi.sh`) |
| `make config` | edit `gxtouch.txt` on the Pi over USB |
| `make br-<target>` | any Buildroot target, e.g. `make br-menuconfig`, `make br-venus-gui-v2-rebuild` |
| `make clean` | delete `build/output` (keeps downloads and the compiler cache) |

The image is `build/output/images/gxtouchpi.img` (1.2 GB: two 512 MB system
slots, one of them empty). On an 8-thread laptop with the default 4 jobs the
first build took about 5 hours (Qt QML twice at about 50 minutes each, the
kernel 50 minutes, gui-v2 15 minutes). Everything stays in `build/output` and
a compiler cache in `.cache/`, so later builds only rebuild what changed.

`GXTOUCH_JOBS` (default 4) and `GXTOUCH_MEMORY` (default `8g`) limit the
build's load on your machine; each Qt compile job needs about 1.5 GB. The
container runs with `--init`, so stopping the build (Ctrl+C, the manager's
Stop) stops it.

Buildroot does not notice every change by itself. After editing a package
under `br2-external/package/<name>/`, rebuild it with
`make br-<name>-rebuild` before `make`; after changing a patch, use
`make br-<name>-dirclean`. `build.sh` applies `br2-external/buildroot-patches/`
to Buildroot itself and unpacks Buildroot again when they change.

The build ID (`scripts/build-id.sh`, written to `/etc/gxtouch/build-id`) is the
last commit that changed `br2-external`, `src`, `docker` or `scripts/build.sh`,
plus a hash of uncommitted changes there: commits to anything else (the
README, the manager) do not make a build out of date.

`flash.sh` builds `rpiboot` from a pinned
[usbboot](https://github.com/raspberrypi/usbboot) release into
`.cache/usbboot` on its first run.

## Keeping the system's components up to date

Rebuild and reflash every few months for security fixes. The Pi Zero 2 W has
no firmware chip to update: its boot firmware and the Wi-Fi firmware are on
the SD card and come with the image.

`scripts/versions.sh` (`make versions`) compares each with its newest
version, and shows whether the build is published and what the display runs;
`--apply` moves the build to the newest Venus OS and kernel. It runs only when
you run it, also away from the display.

| Part | Pinned in | Update to |
|---|---|---|
| Buildroot 2025.02 LTS (security fixes until March 2028) | `BR_VERSION`, `BR_SHA256` in `scripts/build.sh` | the latest 2025.02.x release |
| Linux, Raspberry Pi 6.12 LTS | the tarball in `gxtouchpi_defconfig`, its hash in `br2-external/patches/linux/linux.hash` | the newest `rpi-6.12.y` commit: `scripts/kernel-update.sh` (downloads it, sets both and runs `scripts/kernel-config.sh`) |
| Boot firmware | `br2-external/buildroot-patches/0001-rpi-firmware-*.patch` | a [raspberrypi/firmware](https://github.com/raspberrypi/firmware) release built with a 6.12 kernel |
| gui-v2 | `venus-gui-v2.mk` | the Cerbo's release (`scripts/venus-gui-version.sh`) |

A new kernel can change the device tree on the boot partition. Displays then
cannot install the build over the network and need a cable flash:
`versions.sh` says so, and `publish-update.sh` asks before publishing such a
build.

The monthly vulnerability report (`.github/workflows/cve-report.yml`, one
GitHub issue) shows when a rebuild fixes known vulnerabilities;
`make br-pkg-stats` makes the same list locally, in
`build/output/pkg-stats.html`. It cannot check the kernel's CVEs, so it also
says when Raspberry Pi's `rpi-6.12.y` branch has moved past the kernel in the
defconfig, or when kernel.org no longer supports the series
(`scripts/kernel-status.sh`, which also runs locally).

Fixes the LTS release does not have yet are patches in
`br2-external/patches/<package>/`, each naming its upstream commit and CVE.
`br2-external/cve-status.mk` lists the CVEs the report should not show, with
the reason for each: fixed by one of those patches, or in code that is not in
the image (e.g. OpenSSH's `sshd`: the image only has `ssh-keygen` and
`ssh-keyscan`). After a Buildroot update, delete the patches and entries the
new release covers: a patch that no longer applies stops the build.

`scripts/kernel-config.sh` regenerates the trimmed kernel configuration
(`board/gxtouchpi/linux.config`) from Raspberry Pi's `bcm2709_defconfig`, the
modules a running Pi uses (`board/gxtouchpi/kernel-modules.lsmod`) and
`board/gxtouchpi/linux.fragment`. A driver that should be available, e.g. for
another USB Ethernet adapter, goes into the module list or the fragment.

Supporting another Raspberry Pi model means at least: its device tree in
`BR2_LINUX_KERNEL_INTREE_DTS_NAME` and `genimage.cfg`, its drivers in the
kernel configuration, the boot file list in `post-image.sh` and in
`gxtouch-update`'s `boot_hash`, and for a Pi 4 or 5 the `start4`/Pi 5
firmware variant, a matching U-Boot configuration and a 64-bit or different
kernel configuration.

## How it works

| Piece | What it does |
|---|---|
| `gxtouch.dtbo` | Describes the GX Touch's I2C devices on the HDMI DDC bus (`i2c2`): the FT5316 touch controller (polled, because the Pi's mini-HDMI does not carry the Cerbo's touch interrupt line) and the backlight MCU. The display mode comes from the panel's EDID. |
| `victron-gxdisp-bl` | Victron's GPL backlight driver from Venus OS: `/sys/class/backlight/gxdisp-*` with brightness, `bl_power` and `auto_brightness` (adaptive brightness runs inside the display, driven by its light sensor). |
| Qt patch | Venus OS's patch that makes Qt treat the FT5316's coordinates as screen coordinates, adapted to the Raspberry Pi kernel's device name (`2-0038 generic ft5x06 (79)`). If every tap lands in the top-left corner, it is not active: it matches touch devices whose name contains `generic ft5x06` (`cat /sys/class/input/input0/name`). |
| `venus-gui-v2` | gui-v2 built from the commit the Venus OS release uses, installed in `/opt/victronenergy/gui-v2` as on a GX device and started with `--mqtt 127.0.0.1:1883`. Runs on the GPU (Mesa `vc4`, Qt eglfs on KMS). Two patches (`br2-external/patches/venus-gui-v2`): the Overview page's energy-flow animation only runs while something flows (idle, it made the Pi redraw the screen constantly, about 20% of a CPU core); and the screen blanker is set up in `Main.qml`, so the display also turns off while the Cerbo is unreachable. The HDMI output stays on while the screen is dark: switching it off made gui-v2 log hundreds of failed page flips a second whenever something on the dark screen moved. |
| `gxtouch-bridge` | Local MQTT endpoint for gui-v2. Finds the Cerbo (UPnP/SSDP, or `venus.local`), connects with TLS, pins its certificate and relays everything. It logs in with the security profile password, or once paired with the display's own token (`/data/gxtouch/cerbo-pairing.conf`; `gxtouch-pair` runs `gxtouch-bridge --pair`/`--unpair`, see `src/gxtouch-bridge/src/pairing.h`). It answers for the two display settings the Cerbo cannot know about when the display is not attached to it (`Settings/Gui/Brightness`, `Settings/Gui/AutoBrightness`): they are stored on the Pi and applied to its backlight. It closes the connection when the Cerbo's heartbeat stops for 15 seconds, and sets the Pi's clock from it. `/run/gxtouch-bridge/status.json` reports it connected while any local MQTT client's connection to the Cerbo is up. |
| `gxtouch-config` | Applies `gxtouch.txt` at boot: hostname, Wi-Fi (`wpa_supplicant`, WPA2-PSK; the firmware's own handshake is disabled by `/usr/lib/modprobe.d/brcmfmac.conf`), static address, bridge settings, renderer, SSH keys. |
| `gxtouch-gui-watchdog` | Restarts gui-v2 when it stops talking to the bridge for three minutes (frozen), but not while it waits for an unreachable Cerbo. systemd restarts it when it exits; the hardware watchdog restarts the Pi when the whole system hangs. |
| `gxtouch-bootlog` | Saves the logs, supply voltage and temperature to the data partition for offline diagnosis. |
| U-Boot, `gxtouch-update`, `gxtouch-slot-check` | A/B system slots. U-Boot (`board/gxtouchpi/boot.cmd`) boots slot A or B and counts each boot; `gxtouch-slot-check` confirms a slot once the system is up, so a slot that fails three boots in a row is skipped. The counters are in U-Boot's environment (two copies at 1 MiB on the card) and follow [RAUC](https://rauc.io)'s convention. `gxtouch-update` writes a new system to the other slot for `update-pi.sh`, or fetches one `publish-update.sh` published (`gxtouch-fetch-update.timer`, daily) from the GitHub project in `/usr/lib/gxtouch/updates-repo`, checking its signature with `ssh-keygen -Y verify` against `update-signers`. Both files come from `br2-external/package/gxtouch-system/files/`. |
| Firewall | nftables (`firewall.nft`): drops everything inbound except replies, DHCP, mDNS, SSDP replies and SSH from private and link-local addresses. `nft list ruleset` on the Pi shows it. |
| Services | The bridge (`gxbridge`) and gui-v2 (`gxgui`) run as their own unprivileged users with systemd sandboxing: read-only system, a seccomp system-call filter, and no privileges except one for the bridge: setting the clock. Only the display setup before gui-v2 starts runs as root. |
| Power | For an off-grid system: the green LED is off (`gxtouch.tmpfiles`); the CPU speed follows the load with `schedutil` (no sampling timer); the touch controller, which has no interrupt line here and is polled, is read every 50 ms instead of 17 ms while the display is off (slower could miss a quick tap) (the bridge sets `poll_interval_ms`, a patch to the `edt-ft5x06` driver in `br2-external/patches/linux`; a touch returns it to 17 ms at once). With the display off the Pi handles about 130 interrupts a second instead of 280. Wi-Fi power saving is off (`gxtouch-wifi.service`): with it, the display missed much of the network's broadcast and multicast traffic, and after a router restart it could not find the Cerbo and was unreachable. |
| System | Buildroot 2025.02 LTS, Linux 6.12 (Raspberry Pi, trimmed: 62 modules instead of about 1800; no USB storage, NFS or USB gadget support), boot firmware 1.20250915, U-Boot 2025.01, Qt 6.8, systemd, read-only root file system, state on a small data partition (`/data`), hardware watchdog. Boots straight into the GUI; no console on the screen. The build fails if the kernel modules cannot be indexed, modules of an old kernel are left over, or a program needs a library missing from the image. |

The SD card has four partitions: `boot` (firmware, device tree, U-Boot,
`gxtouch.txt`), system slots `A` and `B` (read-only system with its kernel)
and `data` (`/data`: display settings, the Cerbo's TLS pins and the display's
pairing login, SSH host keys, logs).

The serial console is on GPIO 14/15 at 115200 baud (kernel and systemd
messages; no login).

## The GX Touch manager

`./gxtouch` sets up its own Python environment in `.cache/tui-venv` with
[Textual](https://textual.textualize.io), pinned with hashes in
`tui/requirements.txt`, and runs `tui/gxtouch_tui`. Its pages call the
scripts in `scripts/`; steps that ask questions hand the terminal over
(`App.suspend`). `tui/tests` runs without a display, Cerbo or network.

## The documentation site

Not published at the moment: the site workflow (`.github/workflows/site.yml`) is
switched off on GitHub, and the site is to be revisited. It is built with MkDocs
Material (`mkdocs.yml`); `make site` builds it into `build/site` and fails on
broken links, `make site-serve` previews it at http://127.0.0.1:8000.

The guide pages are the README's `## ` sections: `website/hooks.py` splits it
and rewrites its links, so the README stays the one copy (GitHub and the
manager's Guide page show it too). A new `## ` section needs a page in that
hook's `SECTIONS` and in `nav`. The home page, the manager tour and this page
are in `docs/`.

The illustrations in `docs/images` are made by `scripts/docs-diagrams.py` with
Gemini's image model, reading the API key from
`~/.config/sensy-cluster/imagegen.env`; the prompts are in
`docs/images/prompts.md`. Generated pictures differ every run and their labels
can be wrong: look at each one before committing it. The manager screenshots
(`docs/images/tui/`) come from `make site-screenshots`, a made-up demo setup;
run it after changing the manager.

## Repository layout

| Path | |
|---|---|
| `br2-external/` | Buildroot external tree: defconfig, board files (kernel configuration, image layout), packages (system services, firewall), Qt patch, `buildroot-patches/` for Buildroot itself |
| `src/gxtouch-bridge/` | The MQTT bridge (C++/Qt), with unit tests (`make test`) |
| `scripts/` | Build, flash, network updates (`update-pi.sh`, `publish-update.sh`, `auto-update.sh`), versions (`versions.sh`, `kernel-update.sh`, gui-v2 version sync), kernel configuration, the SSH connector that finds the display (`pi-connect.py`), bridge tests, vulnerability report, diagrams |
| `gxtouch`, `tui/` | The GX Touch manager (Python, Textual) over those scripts |
| `docs/`, `mkdocs.yml`, `website/` | The documentation site: its own pages, images and screenshots, and the tools that build it |
| `.github/workflows/` | Monthly vulnerability report, the documentation site |
| `docker/` | Build container (Debian 12) |
