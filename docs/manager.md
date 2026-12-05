---
hide:
  - navigation
---

# The GX Touch manager

![A laptop running the manager next to the GX Touch, connected to the Raspberry Pi by a USB cable](images/manager.webp)

The manager is a program in your terminal that takes you from a fresh copy of this project to a
display that keeps itself up to date, and does the maintenance afterwards. Each step is a page;
the **Overview** says which one is next. It runs the same scripts as the
[step-by-step guide](start/step-by-step.md), so you can mix both.

```sh
./gxtouch
```

Move with the arrow keys and **Enter**, or click. **r** checks everything again, **g** opens the
guide, **q** quits. When a step needs your password (sudo) or your YubiKey, the manager steps aside
and the question appears in the terminal; answer it, press **Enter**, and the manager comes back.

## Overview

<div class="gx-terminal" markdown>[![The Overview page: every step with its state, and Open the next step](images/tui/overview.svg)](images/tui/overview.svg "Open full size")</div>

Every step from zero, marked **✓** done, **!** needs attention or **✗** to do, with what to do
next. **Open the next step** goes straight to the first one that isn't done.

## Computer

<div class="gx-terminal" markdown>[![The Computer page: checks for Docker, disk space, tools and the SSH key](images/tui/computer.svg)](images/tui/computer.svg "Open full size")</div>

Checks that this computer can build and flash: Docker, free disk space and memory, the tools, your
SSH key and the GitHub login. Each problem has its button: **Install missing packages**, **Allow
Docker for my user**, **Create an SSH key**, **Log in to GitHub**.

## Cerbo

<div class="gx-terminal" markdown>[![The Cerbo page: Cerbos found on the network, the display's connection and how it logs in](images/tui/cerbo.svg)](images/tui/cerbo.svg "Open full size")</div>

What to switch on at the Cerbo, the Cerbos found on your network (**Use this Cerbo** ties the
display to one), and a connection test. Below that, the display's own connection, and how it logs
in: with the Cerbo's password, or [paired](security.md#pairing-instead-of-the-password) with a
login of its own.

<div class="gx-terminal" markdown>[![Asking before pairing: the display switches the Cerbo's pairing mode on for 2 minutes](images/tui/confirm-pair.svg)](images/tui/confirm-pair.svg "Open full size")</div>

Anything that changes the display or the Cerbo asks first, and says what will happen.

## Build

<div class="gx-terminal" markdown>[![The Build page: building the display's system with live progress](images/tui/build.svg)](images/tui/build.svg "Open full size")</div>

Builds the display's system for the Cerbo's Venus OS version, with live progress. The first build
runs unattended for about 5 hours; later ones take minutes. **Keep a copy of this image** saves a
build you know works.

## Flash

<div class="gx-terminal" markdown>[![The Flash page: Wi-Fi and Cerbo settings, USB mode and flashing](images/tui/flash.svg)](images/tui/flash.svg "Open full size")</div>

Your settings (Wi-Fi, the Cerbo), then **Put the display into USB mode** and **Flash the display**
through a USB cable. **Only change settings on the card** changes a setting without rewriting the
system. Passwords are only written to the card, never kept on the computer.

## Display

<div class="gx-terminal" markdown>[![The Display page: the display's state, installing updates, logs and restarts](images/tui/display.svg)](images/tui/display.svg "Open full size")</div>

The running display, over the network: its build, its connection to the Cerbo, the power supply,
the update checks. **Install this build now** sends a new system over the network; the display
tries it and goes back by itself if it doesn't work. **Status**, **Logs**, **Update log** and
**Open a shell** are for looking around; **Restart the screen** and **Restart the display** for
when something is stuck.

## Signing

<div class="gx-terminal" markdown>[![The Signing page: the YubiKey and publishing updates](images/tui/signing.svg)](images/tui/signing.svg "Open full size")</div>

Optional: publishing updates the display fetches by itself. **Use my own updates project and key**
sets up your own GitHub project and a signing key on your YubiKey. **Publish this build** signs a
build (your fingerprint on the YubiKey) and publishes it; the display installs it within a day. See
[Updates](updates.md#updates-the-display-fetches-by-itself).

## Maintenance

<div class="gx-terminal" markdown>[![The Maintenance page: following Venus OS releases, git and the vulnerability report](images/tui/maintenance.svg)](images/tui/maintenance.svg "Open full size")</div>

When the Cerbo gets a new Venus OS release, **Follow, build and install** does it in one go. It
also shows changes not saved in git yet (**Push to GitHub**) and the monthly
[vulnerability report](security.md).

## Guide

<div class="gx-terminal" markdown>[![The Guide page: this documentation inside the manager](images/tui/guide.svg)](images/tui/guide.svg "Open full size")</div>

The guide from this site, readable without a browser, with its table of contents.
