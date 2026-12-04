"""Flashing the display's SD card over USB (scripts/flash.sh), with its settings."""

from __future__ import annotations

import os
import re
import tempfile

from textual import on, work
from textual.app import ComposeResult
from textual.containers import Horizontal
from textual.widgets import Button, Checkbox, Collapsible, Input, Label, Markdown, Select, Static

from ..checks import login_keys
from ..core import REMEMBERED, ROOT, ssh_argv
from ..widgets import CommandPanel, ConfirmScreen, Page, run_in_terminal

USB_MODE = """\
**Connect** the Pi's port marked **USB** (the middle one, not PWR IN) to this computer
with a data cable. The computer powers it; the GX Touch may stay connected. Then:

| The display… | What to do |
|---|---|
| is new, or its SD card is blank | nothing: it waits for the computer by itself |
| runs and is on the network | **Put the display into USB mode** below |
| runs but can't be reached | take out the SD card, plug in the USB cable, then put the card back |
"""

# (key, label, kind): kind "text", "password", or a tuple of choices.
FIELDS = [
    ("WIFI_SSID", "Wi-Fi name (2.4 GHz)", "text"),
    ("WIFI_PASSWORD", "Wi-Fi password", "password"),
    ("WIFI_COUNTRY", "Wi-Fi country (e.g. AU, NL)", "text"),
    ("CERBO_PASSWORD", "Cerbo security profile password", "password"),
    ("CERBO_PORTAL_ID", "Cerbo portal ID (Cerbo page)", "text"),
    ("CERBO_MQTT_TLS", "Encryption to the Cerbo", ("on", "auto", "off")),
    ("HOSTNAME", "Display's network name", "text"),
]
ADVANCED = [
    ("CERBO_HOST", "Cerbo address (empty: find it)", "text"),
    ("IP_ADDRESS", "Static address (e.g. 192.168.1.50/24)", "text"),
    ("GATEWAY", "Gateway", "text"),
    ("DNS", "DNS servers (comma separated)", "text"),
    ("GUI_RENDERER", "Rendering", ("gpu", "software")),
]
VALID = {
    "WIFI_COUNTRY": (r"[A-Z]{2}", "two capital letters, e.g. AU"),
    "HOSTNAME": (r"[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?", "lower-case letters, digits and -"),
    "IP_ADDRESS": (r"\d{1,3}(\.\d{1,3}){3}/\d{1,2}", "an address with /prefix, e.g. 192.168.1.50/24"),
    "GATEWAY": (r"\d{1,3}(\.\d{1,3}){3}", "an IPv4 address"),
    "CERBO_PORTAL_ID": (r"[0-9a-fA-F]{12}", "12 hex digits"),
}


class FlashPage(Page):
    TITLE = "Flash"
    DEFAULT_CSS = "FlashPage Collapsible { height: auto; }"

    def compose(self) -> ComposeResult:
        yield Static(
            "Writes the built system to the display's SD card over a USB cable. Settings go to gxtouch.txt "
            "on the card. Empty fields keep what the card has. Passwords are only written to the card, "
            "never saved on this computer.", classes="intro",
        )
        yield Static("Settings", classes="heading")
        yield from self.rows(FIELDS)
        with Collapsible(title="Static address, Cerbo address, rendering"):
            yield from self.rows(ADVANCED)
        with Horizontal(classes="row"):
            yield Label("SSH key for logging in")
            yield Select([], id="ssh_key", prompt="No SSH key (Computer page)")
        yield Checkbox("Reset the data partition (display settings, the Cerbo it's tied to and its pairing, "
                       "SSH host keys)", id="full")
        yield Static("USB mode", classes="heading")
        yield Markdown(USB_MODE)
        with Horizontal(classes="buttons"):
            yield Button("Put the display into USB mode", id="rpiboot")
            yield Button("Flash the display", id="flash", variant="primary")
            yield Button("Only change settings on the card", id="config")
            yield Button("Make the card bootable again", id="restore")
        yield Static(id="flash-note", classes="intro")
        yield CommandPanel()

    def rows(self, fields):
        for key, label, kind in fields:
            with Horizontal(classes="row"):
                yield Label(label)
                if isinstance(kind, tuple):
                    yield Select([(k, k) for k in kind], id=key, prompt="keep what the card has")
                else:
                    yield Input(id=key, password=kind == "password", placeholder="keep what the card has")

    def on_mount(self) -> None:
        s = self.gx.settings
        for key, _, kind in FIELDS + ADVANCED:
            if key not in REMEMBERED:
                continue
            widget = self.query_one(f"#{key}")
            value = s.get(key, "")
            if isinstance(widget, Select):
                if value in kind:
                    widget.value = value
            else:
                widget.value = value
        keys = login_keys()
        select = self.query_one("#ssh_key", Select)
        select.set_options([(str(k).replace(os.path.expanduser("~"), "~"), str(k)) for k in keys])
        if s.get("ssh_key") in [str(k) for k in keys]:
            select.value = s["ssh_key"]
        elif keys:
            select.value = str(keys[0])

    @on(Input.Changed)
    @on(Select.Changed)
    def remember(self, event) -> None:
        key = event.control.id
        if key in REMEMBERED or key == "ssh_key":
            value = "" if event.value == Select.NULL else str(event.value)
            if self.gx.settings.get(key) != value:
                self.gx.settings[key] = value
                self.gx.settings.save()

    def update_view(self) -> None:
        b, p = self.gx.state.build, self.gx.state.pi
        self.query_one("#flash", Button).disabled = not (b and b.image)
        self.query_one("#rpiboot", Button).disabled = not (p and p.reachable)
        self.query_one("#flash-note", Static).update(
            "Build the system first (Build page)." if b and not b.image else "")
        # The Cerbo page may have chosen the Cerbo.
        portal = self.query_one("#CERBO_PORTAL_ID", Input)
        if not portal.has_focus and portal.value != self.gx.settings.get("CERBO_PORTAL_ID", ""):
            portal.value = self.gx.settings.get("CERBO_PORTAL_ID", "")

    # --- Actions ------------------------------------------------------------

    def values(self) -> list[str] | None:
        """KEY=VALUE lines for flash.sh --settings, or None if one is invalid."""
        lines = []
        for key, label, _ in FIELDS + ADVANCED:
            widget = self.query_one(f"#{key}")
            if isinstance(widget, Select):
                value = "" if widget.is_blank() else str(widget.value)
            else:
                value = widget.value
            if key == "WIFI_COUNTRY":
                value = value.upper()
            if not value.strip():
                continue
            if key in VALID and not re.fullmatch(VALID[key][0], value.strip()):
                self.notify(f"{label}: {VALID[key][1]}", severity="error")
                widget.focus()
                return None
            # gxtouch.txt: quotes keep spaces at the start or end.
            lines.append(f'{key}="{value}"' if value != value.strip() else f"{key}={value}")
        return lines

    def flash_sh(self, options: list[str], intro: str, with_settings: bool = True) -> int:
        argv = ["sudo", str(ROOT / "scripts/flash.sh"), *options]
        path = None
        if with_settings:
            lines = self.values()
            if lines is None:
                return -1
            keys = self.query_one("#ssh_key", Select)
            if not keys.is_blank():
                argv += ["--authorized-keys", str(keys.value)]
            if lines:
                # Readable by this user only; sudo (root) reads it too.
                fd, path = tempfile.mkstemp(prefix="gxtouch-settings-")
                with os.fdopen(fd, "w") as f:
                    f.write("\n".join(lines) + "\n")
                argv += ["--settings", path]
        try:
            return run_in_terminal(self.gx, argv, intro)
        finally:
            if path:
                os.unlink(path)

    def on_button_pressed(self, event: Button.Pressed) -> None:
        match event.button.id:
            case "flash":
                self.confirm_flash()
            case "config":
                self.flash_sh(["--config"], "Changing settings on the SD card. The Pi must be in USB mode (see the "
                                            "table). sudo asks for your password; type y to confirm the card. "
                                            "With no setting filled in, an editor opens gxtouch.txt.")
            case "restore":
                self.flash_sh(["--restore"], "Making the SD card bootable again. sudo asks for your password.",
                              with_settings=False)
            case "rpiboot":
                self.app.push_screen(
                    ConfirmScreen("Put the display into USB mode? Its screen goes dark until it is flashed, or "
                                  "until you use “Make the card bootable again”. Then connect its USB port "
                                  "to this computer.", "USB mode"),
                    lambda yes: yes and self.rpiboot(),
                )

    def confirm_flash(self) -> None:
        b = self.gx.state.build
        if b and not b.current:
            self.app.push_screen(
                ConfirmScreen("The image is older than the sources (they changed since the build). "
                              "Flash it anyway?", "Flash anyway"),
                lambda yes: yes and self.flash())
        else:
            self.flash()

    def flash(self) -> None:
        options = ["--full"] if self.query_one("#full", Checkbox).value else []
        rc = self.flash_sh(options, "Flashing the display. Follow the steps: sudo asks for your password, "
                                    "then flash.sh waits for the Pi in USB mode and asks you to confirm the card "
                                    "(type y).")
        if rc == 0:
            hostname = self.query_one("#HOSTNAME", Input).value.strip()
            if hostname:
                self.gx.settings["pi_host"] = f"{hostname}.local"
                self.gx.settings.save()
            host = self.gx.settings["pi_host"]
            self.notify("Flashed. Unplug the USB cable, connect the GX Touch to the Pi (HDMI, and its USB plug in "
                        "the Pi's USB port) and power the Pi from PWR IN. The screen appears in about 20 seconds; "
                        f"the display is then {host}.",
                        timeout=30)
            self.set_timer(60, self.gx.refresh_pi)

    @work(group="rpiboot")
    async def rpiboot(self) -> None:
        host = self.gx.settings["pi_host"]
        rc = await self.query_one(CommandPanel).run(ssh_argv(host, "gxtouch-rpiboot -y"), "USB mode")
        if rc == 0:
            self.notify("The display restarts into USB mode: connect its USB port to this computer, "
                        "then Flash.", timeout=20)
