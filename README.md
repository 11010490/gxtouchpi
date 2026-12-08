# GX Touch remote display (Raspberry Pi Zero 2 W)

Turns a Raspberry Pi Zero 2 W and a Victron **GX Touch 50/70** into a remote
screen for a **Cerbo GX**. The Pi sits behind the GX Touch in the house; the
Cerbo stays in the equipment enclosure. The Pi reaches it over your home
network, by **Wi-Fi** or by **Ethernet**; the Pi has no Ethernet socket, so
Ethernet needs a USB Ethernet adapter.

![The GX Touch on a living-room wall with the Raspberry Pi Zero 2 W behind it (drawn beside it); the Pi reaches the home router by Wi-Fi, or by an Ethernet cable from a USB Ethernet adapter plugged into it, and the router reaches the Cerbo GX in the equipment enclosure](docs/images/overview.webp)

The Pi runs Victron's own **gui-v2**, the same version as the Cerbo's Venus OS
release, so the screen looks and behaves like a GX Touch plugged straight into
the Cerbo:

- touch works, as on the Cerbo
- **Settings → Display & Appearance**: brightness, adaptive brightness (the GX
  Touch's own light sensor) and display-off time; a touch wakes the display
- clock, time zone, language, alarms, notifications, controls and settings all
  come from the Cerbo

**Getting started:** [Parts list](#parts-list) ·
[Quick start](#quick-start-the-gx-touch-manager) ·
[Step by step](#step-by-step-without-the-manager) ·
[Settings](#settings-gxtouchtxt) ·
**Keeping it updated:** [New Venus OS releases](#when-the-cerbo-gets-a-new-venus-os-release) ·
[Installing over the network](#installing-over-the-network) ·
[Updates the display fetches by itself](#updates-the-display-fetches-by-itself) ·
**When things go wrong:** [Troubleshooting](#troubleshooting) ·
**Reference:** [Differences from a GX Touch on the Cerbo](#differences-from-a-gx-touch-on-the-cerbo) ·
[Security](#security) · [Licences](#licences) ·
[For developers](docs/developer.md)

## Parts list

| Part | What to look for |
|---|---|
| **Raspberry Pi Zero 2 W** | Or the Zero 2 **WH** (the same board with the pin header soldered on). No other Raspberry Pi model works: see below. |
| **microSD card**, 16 GB, Class 10 | Any size from 2 GB up; a known brand, ideally marked A1. |
| **Mini HDMI to HDMI adapter** | Mini HDMI plug on one end, full-size HDMI socket on the other, for the GX Touch cable's HDMI plug. |
| **USB OTG adapter** | Micro-USB plug to USB-A socket. The GX Touch cable's USB plug goes into it, so the Pi powers the screen. |
| **5 V 2.5 A power supply** | Micro-USB plug, for the Pi's **PWR IN** port, for example the official Raspberry Pi micro-USB supply. It powers the Pi and the GX Touch. |
| **Micro-USB data cable** | For flashing, from the computer to the Pi. Not a charge-only cable: it must carry data. |
| Aluminium heatsink case for the Pi Zero 2 W | Optional but recommended: it protects the board and keeps it cool (about 42 °C when idle in one). |
| **Victron GX Touch 50 or 70** | With its own cable, which ends in an HDMI plug and a USB plug. Tested with a GX Touch 70. |
| **Cerbo GX** | On the same network as the Pi. Tested with Venus OS v3.86. |

Optional:

| Part | What for |
|---|---|
| USB Ethernet adapter | Instead of Wi-Fi. Adapters with ASIX (AX88772, AX88179), Realtek (RTL8152/8153), SMSC or standard CDC chips work. It takes the Pi's USB port, so power the GX Touch from a separate 5 V USB charger, or use a powered USB hub. |
| YubiKey with a fingerprint sensor (YubiKey Bio) | Only to [sign updates the display fetches by itself](#updates-the-display-fetches-by-itself). |

**Other Raspberry Pi models don't work with this image.** It is built for the
Zero 2 W only: its device tree is the only one on the card, the kernel is
trimmed to the Zero 2 W's hardware, and the boot firmware is the variant for
the Pi Zero to 3. A Pi 4 or 5 needs different firmware and a different kernel
and boot loader; the original Pi Zero and Zero W have an older processor that
this build does not support. The Pi 3 has the same chip as the Zero 2 W and
could be added, but that has not been done or tested.

To build the image you need a **Linux computer** (tested on Ubuntu) with
internet access, about **30 GB of free disk space** and **8 GB of RAM or
more**; macOS and Windows are not supported.

### How it connects

![The Raspberry Pi Zero 2 W in its case: the GX Touch cable's HDMI plug goes through the mini HDMI adapter into the mini HDMI port; its USB plug goes through the OTG adapter into the USB port; the 5 V 2.5 A power supply goes into PWR IN; the microSD card is in the slot on the short edge; Wi-Fi connects it to the Cerbo](docs/images/wiring.webp)

Hold the Pi with the microSD slot on the left and its three ports along the
bottom edge, as in the picture. From the left:

1. **mini HDMI**: the GX Touch cable's HDMI plug, through the mini HDMI
   adapter. It carries the picture, the touch and the backlight.
2. **USB** (the middle one): the GX Touch cable's USB plug, through the OTG
   adapter. That plug only draws power for the screen; it carries no data.
   This is also the port for flashing.
3. **PWR IN** (at the corner): the 5 V power supply.

The picture shows Wi-Fi. **With Ethernet** instead, the USB Ethernet adapter
goes into the **USB** port (through the OTG adapter, unless it has a micro-USB
plug), and the GX Touch's USB plug goes into a separate 5 V USB charger; leave
the Wi-Fi settings empty when flashing.

## Quick start: the GX Touch manager

The **GX Touch manager** guides you through everything, from a fresh copy of
this project to a display that keeps itself up to date, and does the
maintenance afterwards. Get the project and start it:

```sh
sudo apt install git python3-venv
git clone https://github.com/11010490/gxtouchpi.git
cd gxtouchpi
git config --global user.name "Your Name"           # once, if git does not know you yet:
git config --global user.email "you@example.com"    # the manager saves version changes in git
./gxtouch
```

It opens on the **Overview**: every step from zero, marked ✓ done, ! needs
attention or ✗ to do. Select a step (arrow keys and Enter, or a click) to open
its page, or press **Open the next step**:

| Page | |
|---|---|
| Computer | Checks Docker, disk space, tools and your SSH key, and installs what is missing |
| Cerbo | What to turn on, finding the Cerbo on the network, testing the connection |
| Build | Builds the display's system, with live progress |
| Flash | Your settings (Wi-Fi, Cerbo password), putting the Pi into USB mode, flashing |
| Display | Its state, installing a new build over the network, logs, restarts |
| Signing | Optional: the YubiKey and publishing updates the display fetches by itself |
| Maintenance | New Venus OS releases (follow, build and install in one go), git, the vulnerability report |
| Guide | This document |

Some steps ask for your password (sudo) or your YubiKey. The manager then
steps aside and the question appears in the terminal; answer it, press Enter
when it is done, and the manager comes back. **q** quits, **r** checks
everything again.

Allow an afternoon: the first build takes about 5 hours (unattended), and
needs 30 GB of free disk space and 8 GB of RAM. The manager runs the same
scripts as the steps below; follow those instead if you prefer the command
line.

## Step by step (without the manager)

Run every command in the `gxtouchpi` folder.

| Step | Time |
|---|---|
| 0. Prepare the computer | 15 minutes |
| 1. Prepare the Cerbo | 5 minutes |
| 2. Choose the Venus OS version | 1 minute |
| 3. Decide who may update the display | 1 minute |
| 4. Build the system | about 5 hours the first time, unattended; minutes later |
| 5. Flash the Pi | a few minutes |
| 6. Connect and start | 1 minute |

### 0. Prepare the computer

```sh
sudo apt install git curl zstd docker.io build-essential pkg-config libusb-1.0-0-dev
sudo usermod -aG docker $USER                        # then log out and back in
git clone https://github.com/11010490/gxtouchpi.git
cd gxtouchpi
git config --global user.name "Your Name"
git config --global user.email "you@example.com"
ls ~/.ssh/id_ed25519.pub || ssh-keygen -t ed25519    # press Enter at each question
```

The SSH key lets this computer update the display over the network and read
its logs: the display only lets in the keys given when flashing. Back up
`~/.ssh` and the `gxtouchpi` folder; your changes and that key live there.

### 1. Prepare the Cerbo

On the Cerbo's screen, or its Remote Console in VRM:

1. Make sure it is on the same network (router, Wi-Fi) the Pi will use.
2. **Settings → Integrations → MQTT Access**: On.
3. **Settings → General → Access & Security → Local network security
   profile**: with *Secured* or *Weak*, the Pi needs its password (set one there
   if you never did). With *Unsecured* there is no password.
4. Note the Venus OS version (**Settings → General → Firmware**) and the VRM
   portal ID (**Settings → VRM**).

With Venus OS 3.80 or later the display can later get a login of its own, so
the password doesn't have to stay on its SD card: see
[Pairing instead of the password](#pairing-instead-of-the-password).

### 2. Choose the Venus OS version

The display should run the same gui-v2 as the Cerbo, and the build is made
for one Venus OS release. Set it to the Cerbo's version before building:

```sh
scripts/venus-gui-version.sh v3.86      # your Cerbo's version
git commit -am "Follow the Cerbo's Venus OS release"
```

The commit records the version, so that updates and publishing accept the
build; if git says "nothing to commit", the build already has that version.
Without a version, the script picks the newest release. A display with a
different version than the Cerbo still works, but its log shows a warning.

### 3. Decide who may update the display

The display can install updates by itself from the internet, but only ones
signed with a key built into it. As this project comes, that is its
**author's** key, for the author's updates project: a display built unchanged
installs the author's updates. Choose before building (you can change it
later with a new build installed over the network):

- **Trust the author's updates**: change nothing.
- **Only updates from this computer**: remove the key, so the display never
  updates itself:

  ```sh
  sed -i '/^[^#]/d' br2-external/package/gxtouch-system/files/update-signers
  git commit -am "No self-updates"
  ```

- **Publish your own** from your own GitHub project, signed with your own
  YubiKey: see [Publishing your own](#updates-the-display-fetches-by-itself)
  (one command switches the project over; you can also do it later).

### 4. Build the system

```sh
make
```

The **first build takes about 5 hours** on an 8-thread laptop: it compiles
everything from source in Docker, mostly Qt and the Linux kernel. You can
leave it running; if it is interrupted, run `make` again and it continues.
If it stops with an error, check the free disk space and the internet
connection and run `make` again; if it fails at the same place again, report
the last 50 lines of its output as an issue. Later builds take minutes. The
result is `build/output/images/gxtouchpi.img`.

### 5. Flash the Pi

You write the image to the Pi's SD card through a USB cable; the card stays in
the Pi.

![A laptop connected with a USB data cable to the middle port of the Raspberry Pi Zero 2 W, marked USB; the PWR IN port at the corner stays empty](docs/images/flashing.webp)

1. Put the microSD card into the Pi. **Unplug the GX Touch's USB plug** from
   the Pi (the HDMI may stay). Connect the computer to the Pi's middle port,
   **USB**, with the data cable. Leave **PWR IN** empty: the computer powers
   the Pi.
2. **Put the Pi into USB mode**:

   | The Pi… | What to do |
   |---|---|
   | is new, or its SD card is blank | Nothing: it starts in USB mode by itself. |
   | runs this system and is on the network | `ssh root@gxtouch.local gxtouch-rpiboot -y`. Its screen goes dark until it is flashed. Changed your mind? `sudo scripts/flash.sh --restore` makes it start normally again. |
   | runs this system but can't be reached, or has another system on its card (e.g. Raspberry Pi OS) | Take out the SD card, plug in the USB cable, then put the card back in. |

3. **Write the image** with your settings (see [Settings](#settings-gxtouchtxt)):

   ```sh
   sudo scripts/flash.sh \
     --set WIFI_SSID='<Wi-Fi name>' --set WIFI_PASSWORD='<Wi-Fi password>' --set WIFI_COUNTRY=<AU> \
     --set CERBO_PASSWORD='<security profile password>' \
     --set CERBO_MQTT_TLS=on --set CERBO_PORTAL_ID=<portal ID> \
     --authorized-keys ~/.ssh/id_ed25519.pub
   ```

   Replace each `<…>`, including the `< >`: your Wi-Fi's name and password,
   your two-letter country code (e.g. AU, NL, US), and the password and portal
   ID from step 1. With the *Unsecured* profile, leave out
   `--set CERBO_PASSWORD=…`.

   The script waits for the Pi, shows the SD card it found (its size should
   match your card), asks before writing, and prints `Done`. Flashing again
   later keeps the settings, SSH keys and the display's own data on the card.

### 6. Connect and start

Unplug the USB cable. Connect the Pi to the GX Touch (HDMI through the
adapter, the GX Touch's USB plug through the OTG adapter) and power it from
**PWR IN**.

**What you should see:** a striped, garbled picture for a few seconds (normal,
see [Differences](#differences-from-a-gx-touch-on-the-cerbo)), then within
about 20 seconds the Victron start screen. Once the display has connected to
the Cerbo, usually within a minute, it shows your system. Check it from the
computer:

```sh
ssh root@gxtouch.local gxtouch-status
```

The first time, ssh asks "Are you sure you want to continue connecting":
answer `yes`.

**If it stays on the start screen for more than 2 minutes**, it cannot reach
the Cerbo. The usual causes:

- a wrong Wi-Fi name, password or country, or a 5 GHz-only or WPA3-only
  network (the Pi Zero 2 W needs 2.4 GHz with WPA2);
- MQTT Access is off on the Cerbo, or the Cerbo password is wrong;
- the Cerbo is on another network.

Fix the setting as in [Changing settings later](#changing-settings-later). If
`ssh root@gxtouch.local` works, `gxtouch-status` there shows what is wrong.

### Changing settings later

For a new Wi-Fi password, another router or another Cerbo:

1. Put the Pi into USB mode and connect it to the computer, as in
   [step 5](#5-flash-the-pi).
2. Change only what changed, for example:

   ```sh
   sudo scripts/flash.sh --config --set WIFI_PASSWORD='new password'
   ```

   Without `--set`, an editor opens the settings file.
3. Unplug the USB cable, plug the GX Touch's USB plug back in, and power the
   Pi from PWR IN. It starts normally with the new settings.

The manager's Flash page does the same with **Only change settings on the
card**.

## Settings (`gxtouch.txt`)

The settings live in `gxtouch.txt` on the SD card's first partition. Set them
with `flash.sh --set` (or the manager's Flash page); they are applied at every
start.

| Setting | |
|---|---|
| `WIFI_SSID`, `WIFI_PASSWORD`, `WIFI_COUNTRY` | Wi-Fi (2.4 GHz, WPA2 or open). `WIFI_COUNTRY` is the two-letter country code, e.g. AU. Leave all three empty with a USB Ethernet adapter. |
| `IP_ADDRESS`, `GATEWAY`, `DNS` | A fixed address, e.g. `IP_ADDRESS=192.168.1.50/24`; empty: the router assigns one. With an Ethernet cable straight from the USB Ethernet adapter to the Cerbo and no router, leave them empty: both pick automatic (link-local) addresses. |
| `CERBO_HOST` | Empty: find the Cerbo on the network by itself. Otherwise its address or name. |
| `CERBO_PORTAL_ID` | The Cerbo's VRM portal ID. Empty: use the first Cerbo found, and stay tied to it. |
| `CERBO_PASSWORD` | The Cerbo's security profile password. Empty for "Unsecured", or once the display is [paired](#pairing-instead-of-the-password). |
| `CERBO_MQTT_TLS` | `on` (recommended): always encrypted. `auto` (default): encrypted, or unencrypted only if the Cerbo offers nothing else and the display has never had an encrypted connection to a Cerbo. `off`: never encrypted. |
| `GUI_RENDERER` | `gpu` (default) or `software`. Software rendering leaves out some of gui-v2's effects; use it only to diagnose. |
| `HOSTNAME` | The display's network name, reachable as `<name>.local` (default `gxtouch`). |

The passwords are readable by anyone holding the SD card (see
[Security](#security)). `CERBO_MQTT_TLS=on` and `CERBO_PORTAL_ID` make sure the
display only ever talks to your Cerbo, encrypted, from the very first
connection.

All `flash.sh` options:

| Option | |
|---|---|
| `--set KEY=VALUE` | set a setting (repeatable) |
| `--settings FILE` | `KEY=VALUE` lines to set, like `--set`, keeping passwords off the command line |
| `--authorized-keys FILE` | allow SSH logins with these public keys |
| `--full` | also reset the display's own data (display settings, the Cerbo it is tied to and its [pairing](#pairing-instead-of-the-password), SSH host keys). The display then has a new SSH identity: run `ssh-keygen -R gxtouch.local` once (the manager's Display page offers it) |
| `--config` | only change settings; does not write the image |
| `--restore` | make the card start normally again after `gxtouch-rpiboot`, without writing |
| `--device /dev/sdX` | the Pi is already in USB mode as this disk |
| `-y` | do not ask for confirmation |

## Keeping it updated

Publishing and the optional hourly job only use what is committed in git: after
changing anything, `git commit -a`.

### When the Cerbo gets a new Venus OS release

The Cerbo updates itself when **Settings → General → Firmware → Online
updates** is set to check and update. The display keeps working with the old
version meanwhile (the manager's Maintenance page and `gxtouch-status` show
both versions), but should follow:

```sh
scripts/venus-gui-version.sh v3.90     # the Cerbo's new version
git commit -am "Follow Venus OS v3.90"
make
make update                            # or publish it, see below
```

In the manager: Maintenance → **Follow, build and install**.

Optionally, the computer can do this by itself every hour:
`scripts/auto-update.sh --install` (the manager's Maintenance page has the
same switch; `--uninstall` turns it off). While the computer is on and on mains
power, it then looks up the newest Venus OS release, saves it in git, builds,
installs the new build on the display when it is in reach, and reminds you to
publish it otherwise. It follows the **newest** release, so only use it if the
Cerbo installs official releases automatically too. Its log:
`journalctl --user -u gxtouch-auto-update`.

### Installing over the network

```sh
make update            # or: scripts/update-pi.sh --host 192.168.1.50
```

The SD card holds two copies of the system, **A** and **B**. An update:

1. is written to the copy that is not running, while the display keeps working;
2. is checked, then the Pi restarts into it, on trial;
3. is kept once gui-v2 has run for a minute, connected to the Cerbo, with SSH
   working (so the next update can reach it);
4. otherwise, within 5 minutes, the Pi goes back to the previous system by
   itself and `make update` reports the failure. A system that hangs while
   starting is restarted by the hardware watchdog and counts as failed.

It takes a few minutes, most of it sending about 100 MB over the network. The
display's settings and pairing are kept.

If the display is off or not connected to the Cerbo, `make update` stops with
a message and changes nothing, because the new system could not prove that it
works: run it again later (the hourly job retries by itself), or
`scripts/update-pi.sh --force` to update anyway. A build that changes the
**boot partition** (the boot firmware, U-Boot, or the device tree, which
changes with every kernel update) cannot be installed over the network: flash
it by cable as in [step 5](#5-flash-the-pi). `make update` tells you when.

`ssh root@gxtouch.local gxtouch-update --status` shows which copy runs, its
build, and the update state.

### Updates the display fetches by itself

![Updates flow from left to right: the laptop builds, the YubiKey signs with a fingerprint, GitHub stores the update, and the display installs it, going back by itself if it fails](docs/images/updates.webp)

The display can also update itself, wherever it is, without the computer:
once a day (and 10 minutes after it starts) it checks the newest release of a
public GitHub project and installs it as above, with the same trial and
rollback, but only when:

- its description is signed with a YubiKey key built into the running system;
- it is of a later version than the running system, so an old update cannot
  be sent to it again, and it did not fail on this display before;
- it keeps the boot partition, and gui-v2 runs connected to the Cerbo.

It downloads the whole update into memory and checks it before it writes
anything, so a broken download never costs the previous system.

**Whose updates?** The project the display checks is the one line in
`br2-external/package/gxtouch-system/files/updates-repo`, and the keys it
accepts are in `update-signers` next to it. As this project comes, that is
[github.com/11010490/gxtouchpi-updates](https://github.com/11010490/gxtouchpi-updates)
with its author's key: a display built unchanged installs the author's
updates. See [step 3](#3-decide-who-may-update-the-display) for the choices.

**Publishing your own, set up once** (the manager's Signing page leads through
it, with **Use my own updates project and key**):

1. A GitHub account and its command-line tool: `sudo apt install gh`, then
   `gh auth login`.
2. Switch to your own project: `scripts/publish-update.sh --use-own-project`.
   It sets `updates-repo` to `<your GitHub name>/gxtouchpi-updates` and keeps
   only this computer's YubiKey keys in `update-signers`.
3. Create that project on GitHub: `scripts/publish-update.sh --setup-repo`.
4. A YubiKey with a fingerprint sensor (YubiKey Bio), with a PIN and your
   fingerprint enrolled: Yubico Authenticator → Passkeys.
5. Create the signing key on the YubiKey (enter its PIN, touch the sensor),
   save the setup in git, and install a build that trusts it:

   ```sh
   scripts/publish-update.sh --new-key
   git commit -m "My updates project" br2-external/package/gxtouch-system/files/update-signers \
     br2-external/package/gxtouch-system/files/updates-repo
   make && make update
   ```

**Publishing an update**, after each new build:

```sh
scripts/publish-update.sh     # put your finger on the YubiKey when it blinks
```

The display installs it within a day, or within 10 minutes of its next start
(the manager's Display page can also make it look now). The published files contain no
passwords or keys; those are only on the display's SD card. Signing needs you
at the YubiKey: it does not work from a background job, so the computer's
optional hourly job only reminds you. If the YubiKey isn't plugged in, it
asks for it and waits; if signing or the upload fails, it offers to try again,
and an upload that broke off is cleaned up on the next try.

**A new computer:** copy the `gxtouchpi` folder and `~/.ssh` from the old one:
the display only lets in the old SSH key (without it, flash by cable with the
new key). `cd ~/.ssh && ssh-keygen -K` gets the signing key file back from the
YubiKey; `scripts/publish-update.sh` offers to do that if the file is missing.
**A lost YubiKey:** delete `~/.ssh/id_ed25519_sk_rk_gxtouch-update`
and its `.pub`, remove the key's line from `update-signers`, create a key on
another YubiKey (step 5 above), and install that build with `make update`,
which goes over SSH and needs no YubiKey. A second YubiKey as a spare saves
that: the manager's Signing page adds one.

`ssh root@gxtouch.local journalctl -u gxtouch-fetch-update` shows what the
display found on each check.

### Getting fixes from this project

```sh
git pull --no-rebase
make && make update
```

Your own commits (Venus OS versions, keys) are merged with the project's
changes. If git reports a conflict in `venus-gui-v2.mk`, keep the project's
version and set yours again:

```sh
git checkout --theirs br2-external/package/venus-gui-v2/venus-gui-v2.mk br2-external/package/venus-ui-fonts/venus-ui-fonts.mk
scripts/venus-gui-version.sh v3.86     # your Cerbo's version
git commit -am "Merge, keeping my Venus OS version"
```

### Security updates and cable flashes

Most updates (gui-v2, programs, libraries) install over the network. Kernel
and boot firmware updates change the boot partition, which the network update
cannot replace: plan on a cable flash for those, a few times a year. The
monthly [vulnerability report](#security) shows when a rebuild fixes known
security problems.

## Troubleshooting

![A magnifying glass over the display and the Raspberry Pi, beside a checklist with green ticks](docs/images/troubleshooting.webp)

### Status and logs

Log in with SSH (only with the key given when flashing):

```sh
ssh root@gxtouch.local
gxtouch-status                               # versions, Cerbo connection, display, touch, power, network
gxtouch-update --status                      # which system copy runs, its build, update state
journalctl -b -u gxtouch-bridge -u gxtouch-gui
journalctl -b -u gxtouch-wifi                # Wi-Fi
```

The manager's Display page shows the same, with buttons for the logs.

### When you can't log in

The Pi saves its log, the state of its services and its supply voltage to the
SD card 90 seconds after starting and every 15 minutes: `log/boot.log`,
`log/boot-previous.log` (the start before), and `log/failed-update.log` (the
last update that went back). To read them:

1. Leave the Pi running for 2 minutes, then unplug its power and take out the
   SD card.
2. With an SD card reader, put the card into the computer and open the disk
   named `gxdata`. Without one: connect the Pi's USB port to the computer, put
   the card back into the Pi, and run, in the `gxtouchpi` folder (the tool is
   there after your first flash),
   `sudo .cache/usbboot/rpiboot -d .cache/usbboot/mass-storage-gadget64`;
   the card appears on the computer, and `gxdata` is one of its disks.
3. Open `log/boot.log`. Afterwards unplug the USB cable and power the Pi from
   PWR IN as usual.

### Symptoms

| What you see | Likely cause and what to do |
|---|---|
| Striped picture for a few seconds after power-on | Normal (see [Differences](#differences-from-a-gx-touch-on-the-cerbo)). |
| Start screen for more than 2 minutes | The display cannot reach the Cerbo: see [Connect and start](#6-connect-and-start). |
| Screen black but faintly glowing | gui-v2 is not running. `journalctl -b -u gxtouch-gui` shows why; it restarts every 2 seconds. Can't log in? See [When you can't log in](#when-you-cant-log-in). |
| Screen completely black, no glow | The system did not start that far, or the display is off (a touch wakes it). Read `log/boot.log` as in [When you can't log in](#when-you-cant-log-in). |
| Screen frozen | gui-v2 hangs; it is restarted within about three minutes (`journalctl -b -u gxtouch-gui-watchdog`). |
| Glitches, Wi-Fi drops, `supply voltage: TOO LOW` in `gxtouch-status` | The power supply or its cable is too weak for the Pi and the GX Touch. `gxtouch-status` also shows the CPU temperature (the Pi slows down from 80 °C). |
| Every tap lands in the top-left corner (opens **Controls**) | The touch is not mapped to the screen. Report it as an issue, with the output of `ssh root@gxtouch.local cat /sys/class/input/input0/name` ([the cause](docs/developer.md#how-it-works)). |
| Wi-Fi connects, then "Authentication timed out" | A wrong password, or a 5 GHz or WPA3-only network. |
| Not reachable as `gxtouch.local` | The display's Wi-Fi power saving makes it miss about half of the name queries, so a single try often fails. The manager and the scripts try the name again and fall back to the display's last address; for your own `ssh`, add to `~/.ssh/config`: `Host gxtouch.local` with `ProxyCommand /path/to/gxtouchpi/scripts/pi-connect.py %h %p` and `ProxyUseFdpass yes`. If the computer does not find `.local` names at all, use the display's IP address from your router. |
| **Controls** says "No compatible devices found" | Normal for a Cerbo with nothing to control (inverter/charger modes, generator, switches). |
| "Disconnected", then it reconnects | The Cerbo restarted or updated, or the network dropped. |
| `gui-v2 ... is from vX` warning in the bridge log | The Cerbo runs another Venus OS release: [follow it](#when-the-cerbo-gets-a-new-venus-os-release). |
| `make update`: "did not work on the Pi; it went back" | The new system did not get connected to the Cerbo with SSH working. Its log is `/data/log/failed-update.log` on the display. The previous system runs as before. |
| Bridge cannot log in | `CERBO_PASSWORD` does not match the Cerbo's security profile, or MQTT Access is off on the Cerbo. |
| `login refused: the display's pairing was removed` | Someone pressed Unpair for the display on the Cerbo, or the Cerbo was reset. [Pair again](#pairing-instead-of-the-password), or forget the pairing to go back to the password. |
| `ignoring GX device ...: not the Cerbo this display is tied to` | The display is tied to another Cerbo. If this one replaced it, [switch Cerbos](#switching-cerbos). |
| `TLS certificate changed` | The Cerbo was reset or replaced, or something else answers at its address. If it is your Cerbo, [switch Cerbos](#switching-cerbos). |
| Faint stripes in one area while running | Check the GX Touch on the Cerbo itself: on one GX Touch 70 the same stripes showed there, so they came from the panel, not the Pi. |

## Differences from a GX Touch on the Cerbo

- For the first seconds after power-on the screen shows a striped, garbled
  picture: the Pi's boot firmware does not accept the GX Touch 70's 1024×600
  resolution and falls back to 640×480 until Linux takes over the display.
  (Seen on a GX Touch 70; the GX Touch 50 was not tested.)
- The Cerbo is reached over the network. If it loses power or the network
  drops, the display notices within 15 seconds, shows that it is disconnected,
  and reconnects by itself when the Cerbo is back. While the Cerbo is
  unreachable the display still turns off after the Cerbo's display-off time
  (the last one it saw; 10 minutes if it never saw one), and a touch wakes it.
  When the Cerbo comes back, the display lights up once, as a GX Touch does
  when its Cerbo starts.
- Brightness and adaptive brightness belong to the display: changing them from
  VRM's Remote Console does not change this screen.
- The classic UI is not available; this screen always runs gui-v2.
- GUI add-ons installed on the Cerbo (`/data/apps`) are not on the display.
- The display takes its time from the Cerbo once connected. Until then, for
  about the first 20 seconds after power-on, its log shows the build's date.
- The display ties itself to the Cerbo on the first connection and then only
  talks to that Cerbo (see [Security](#security)).
- The Pi's green LED goes off a few seconds after power-on, to save power.
- When the display turns off, the Pi also stops sending it a picture; a
  touch brings it back, lit about a third of a second later.

## Security

| Area | What the display does |
|---|---|
| Network | A firewall drops every incoming connection except replies to the display's own, the network's address and name services, and SSH from the local network. It uses the internet only to fetch updates (HTTPS to GitHub). |
| SSH | Only with the keys given when flashing; password logins are not even built in. No forwarding (the display cannot be used as a way into the rest of the network), and sessions idle for 10 minutes are closed. Network updates also go over SSH, so only those keys can install a new system. To copy files to it, use `scp -O`: it has no SFTP. |
| Updates | Two ways in: over SSH from the computer (`make update`), or fetched by the display itself. A fetched update is installed only if a YubiKey key built into the display signed it (with a fingerprint), and only if it is newer, so neither GitHub nor someone with the GitHub login can give the display other or older software. A display built unchanged trusts the project author's key: see [step 3](#3-decide-who-may-update-the-display). |
| Cerbo connection | Encrypted (TLS). On the first connection the display remembers the Cerbo's certificate (it "pins" it), and from then on talks only to that Cerbo, encrypted: it never sends the password unencrypted, and another device posing as the Cerbo is refused. Pairing pins the certificate of the Cerbo's web server the same way. |
| Programs | The parts that talk to the network and draw the screen run as their own unprivileged users in a sandbox, with a read-only system. |
| System | Read-only system; the bootloader has no network code, and the kernel contains only the drivers this board uses. |
| Clock | The Pi has no clock chip and does not use internet time servers: it takes the time from the Cerbo. |
| Vulnerabilities | A monthly GitHub workflow checks the system's components against the public vulnerability database, and whether a newer kernel is out, and keeps one issue, **Monthly vulnerability report**, up to date. |
| Secrets | The Wi-Fi password, and the Cerbo password or the display's own login, are on the SD card. Either Cerbo login gives full control of the power system (as the touch screen does), so mount the Pi where the card is not easy to take out. A paired display can be locked out on the Cerbo without changing the password: see below. |

### Pairing instead of the password

![The display and the Cerbo GX, with a key passing from the Cerbo to the display and a padlock](docs/images/pairing.webp)

With Venus OS 3.80 or later the display can have a login of its own on the
Cerbo, instead of the Cerbo's security profile password. Pairing gives it one.
Then:

- the Cerbo password doesn't need to be on the SD card any more;
- the Cerbo can accept only paired devices: **Settings → Integrations → MQTT
  Access → Paired devices only**. The password then no longer works for MQTT;
- a lost or stolen display can be locked out on the Cerbo, without changing
  any password: **Settings → Integrations → MQTT Devices** lists it as
  `token/gxtouchpi/<the Pi's serial number>`, and **Unpair** removes it.

The display's own login still gives full control, as the password does.

In the manager: Cerbo page, **Pair with the Cerbo**, then **Remove the Cerbo
password from the SD card**. Or over SSH:

```sh
ssh root@gxtouch.local gxtouch-pair                    # pair
ssh root@gxtouch.local gxtouch-pair --remove-password  # blank CERBO_PASSWORD on the card
ssh root@gxtouch.local gxtouch-pair --forget           # undo the pairing
```

Pairing switches the Cerbo's pairing mode on for 2 minutes, using the
display's current login. If the display can't log in (no password on the
card, or MQTT Access is already "Paired devices only"), switch pairing mode on
yourself within 2 minutes: **Settings → Integrations → MQTT Devices → Pairing
mode**.

Forgetting the pairing also removes the display's login on the Cerbo, but only
while the Cerbo password is still on the card: the Cerbo doesn't let a paired
device remove logins. Without it, press **Unpair** for the display on the
Cerbo.

The display keeps its login on its data partition. Updates and changing
settings keep it; flashing with `--full` deletes it (pair again, and unpair
the old entry on the Cerbo).

Removing the password blanks it in `gxtouch.txt`, but old copies may still be
readable in unused parts of the card. If the card could get into the wrong
hands, also change the Cerbo's password. When you flash new settings later,
leave the Cerbo password empty.

### Switching Cerbos

To use a different Cerbo (replaced, or reset to factory settings), make the
display forget the old one and restart the connection, or flash with `--full`.
Pair again afterwards if it was paired:

```sh
ssh root@gxtouch.local 'rm -f /data/gxtouch/cerbo-tls.json /data/gxtouch/cerbo-web-tls.json /data/gxtouch/cerbo-pairing.conf && systemctl restart gxtouch-bridge'
```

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

The diagrams in `docs/images` were made with Google's Gemini image model
(`scripts/docs-diagrams.py`).
