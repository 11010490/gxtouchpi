---
title: Home
hide:
  - navigation
  - toc
---

<div class="gx-hero" markdown>
<div markdown>

# Your Cerbo's touch screen, anywhere in the house

<p class="gx-lead">A Raspberry Pi Zero 2 W behind a Victron <strong>GX Touch 50/70</strong> turns it
into a remote screen for a <strong>Cerbo GX</strong>. The Cerbo stays in the equipment enclosure;
the screen goes where you live, connected over Wi-Fi or Ethernet.</p>

[Get started](start/parts.md){ .md-button .md-button--primary }
[See the manager](manager.md){ .md-button }
[:fontawesome-brands-github: Source](https://github.com/11010490/gxtouchpi){ .md-button }

</div>

![The GX Touch on a living-room wall, showing an energy dashboard, connected to the equipment cabinet](images/hero.webp)

</div>

## Why it's good

<div class="gx-features" markdown>

<div class="gx-feature" markdown>
![](images/feature-remote.webp)
### The real Victron screen
It runs Victron's own gui-v2, the same version as your Cerbo, so it looks and works like a GX
Touch plugged straight into it: touch, adaptive brightness, alarms, controls and settings.
</div>

<div class="gx-feature" markdown>
![](images/feature-manager.webp)
### One tool from start to finish
The GX Touch manager checks your computer, builds the system, flashes the Pi and keeps the display
up to date, one page at a time, in plain words.
</div>

<div class="gx-feature" markdown>
![](images/feature-rollback.webp)
### Never stuck on a bad update
The display keeps two copies of its system. A new one has to start, show the screen and reach the
Cerbo; if it doesn't, the display goes back to the old one by itself.
</div>

<div class="gx-feature" markdown>
![](images/feature-updates.webp)
### Only signed updates
It can fetch updates by itself once a day, and installs only ones signed with a YubiKey key built
into it: not even someone with the GitHub login can give it other software. You
[decide whose updates](start/step-by-step.md#3-decide-who-may-update-the-display) it takes.
</div>

<div class="gx-feature" markdown>
![](images/feature-pairing.webp)
### Its own login on the Cerbo
Pair it with the Cerbo instead of keeping the Cerbo's password on it. A lost display is locked out
with one tap on the Cerbo: **Unpair**.
</div>

<div class="gx-feature" markdown>
![](images/feature-security.webp)
### Locked down
A read-only system, a firewall, sandboxed programs, encrypted and pinned connections to the Cerbo,
and a monthly check against the public vulnerability database.
</div>

</div>

## How it fits together

![The GX Touch on a living-room wall with the Raspberry Pi Zero 2 W behind it; the Pi reaches the home router by Wi-Fi, or by an Ethernet cable from a USB Ethernet adapter, and the router reaches the Cerbo GX in the equipment enclosure](images/overview.webp)

The Pi sits behind the GX Touch and talks to the Cerbo over your home network. It needs no changes
on the Cerbo beyond switching MQTT access on, and it follows the Cerbo's Venus OS release.

## Get going in five steps

<ol class="gx-steps" markdown>
<li markdown>**Get the parts:** a Raspberry Pi Zero 2 W, a microSD card, a mini-HDMI adapter, a
power supply and a GX Touch 50 or 70. [What you need](start/parts.md)</li>
<li markdown>**Open the manager** on a Linux computer: `./gxtouch` in the project folder.
[Quick start](start/quick-start.md)</li>
<li markdown>**Build the system** for your Cerbo's Venus OS version: one button. The first build
runs unattended for about 5 hours; later ones take minutes.</li>
<li markdown>**Flash the Pi** through a USB cable, with your Wi-Fi and Cerbo settings.
[Step by step](start/step-by-step.md#5-flash-the-pi)</li>
<li markdown>**Plug in the GX Touch** and power the Pi: the Cerbo's screen appears in about
20 seconds.</li>
</ol>

## The manager at a glance

<div class="gx-gallery" markdown>
<figure markdown>
<div class="gx-terminal" markdown>![The manager's overview page](images/tui/overview.svg)</div>
<figcaption>Overview: what's done and the next step.</figcaption>
</figure>
<figure markdown>
<div class="gx-terminal" markdown>![The manager's display page](images/tui/display.svg)</div>
<figcaption>Display: its state, updates, logs and restarts.</figcaption>
</figure>
<figure markdown>
<div class="gx-terminal" markdown>![The manager's Cerbo page](images/tui/cerbo.svg)</div>
<figcaption>Cerbo: finding it, the connection and pairing.</figcaption>
</figure>
</div>

[Take the full tour](manager.md){ .md-button }
