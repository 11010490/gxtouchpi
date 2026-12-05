#!/usr/bin/env python3
"""Screenshots of the GX Touch manager for the website: docs/images/tui/<page>.svg for
every page, and confirm-pair.svg (the Cerbo page asking before pairing).

    PYTHONPATH=tui .cache/tui-venv/bin/python scripts/site-screenshots.py    (make site-screenshots)

./gxtouch --test sets up .cache/tui-venv first. The manager runs headless with its probes
(SSH, GitHub, SSDP, the release feed) switched off, as in tui/tests, and shows one made-up,
healthy setup: no display, Cerbo or network needed, and nothing from this computer's own
settings (.cache/tui) or SSH keys. The same sources give the same SVGs.
"""

from __future__ import annotations

import asyncio
import json
import os
import tempfile
from datetime import datetime
from pathlib import Path
from unittest import mock

import gxtouch_tui.core as core
import gxtouch_tui.pages.flash as flash_page
import gxtouch_tui.pages.overview as overview_page
import gxtouch_tui.pages.signing as signing_page
from gxtouch_tui.app import PAGES, GxTouchApp
from gxtouch_tui.checks import OK, BuildState, Cerbo, Check, ComputerState, GitState, PiState
from gxtouch_tui.widgets import CommandPanel, ConfirmScreen

ROOT = core.ROOT
OUT = ROOT / "docs" / "images" / "tui"
WIDTH, HEIGHT = 150, 48  # terminal cells; each shot then fits its page's height
OUTPUT_ROWS = 5  # of a page's (empty) output panel, which the shot ends with

# --- The demo setup -----------------------------------------------------------------

BUILD = "tested-20261203-ab-29-g6abe848"
VENUS, GUI = "v3.86", "1.3.29"
CERBO_IP, PORTAL = "192.168.1.20", "b827eb4f2a61"
HOST = "gxtouch.local"
PAIRED = "token/gxtouchpi/1a2b3c4d"
SSH_KEY = Path.home() / ".ssh/id_ed25519.pub"  # shown as ~/.ssh/id_ed25519.pub
SIGNER = ('gxtouch-update namespaces="gxtouch-update" sk-ssh-ed25519@openssh.com '
          'AAAAGnNrLXNzaC1lZDI1NTE5QG9wZW5zc2guY29tAAAAIGRlbW8tb25seS1ub3QtYS1yZWFsLWtleS4uLi4uLi4uLi4u '
          'gxtouch-update')

SETTINGS = {
    "pi_host": HOST, "jobs": "6", "memory": "12g",
    "WIFI_SSID": "My network", "WIFI_COUNTRY": "NL", "HOSTNAME": "gxtouch",
    "CERBO_PORTAL_ID": PORTAL, "CERBO_MQTT_TLS": "on",
}

COMPUTER = ComputerState(
    checks=[
        Check("Docker", OK, "version 27.5.1"),
        Check("Disk space", OK, "212 GB free"),
        Check("Memory", OK, "32 GB"),
        Check("rpiboot (flashing over USB)", OK, "built"),
        Check("SSH key", OK, "~/.ssh/id_ed25519.pub"),
        Check("GitHub login (gh)", OK, "logged in"),
    ],
    apt_missing=[], gh_ready=True, ssh_keys=[SSH_KEY],
)

PUBLISH = {
    "repo": "11010490/gxtouchpi-updates", "key": "yes", "yubikey": "yes", "signers_in_sources": "1",
    "foreign_signers": "0", "key_in_sources": "yes", "key_in_build": "yes", "build": BUILD,
    "github": "yes", "repo_mine": "yes", "repo_exists": "yes", "latest": BUILD, "build_published": "yes",
}


def pi(pairing: dict) -> PiState:
    return PiState(
        HOST, True,
        status={"slot": "B", "build": BUILD, "venus": VENUS, "BOOT_ORDER": "B A", "BOOT_A_LEFT": "0",
                "BOOT_B_LEFT": "0", "GXTOUCH_TRIAL": "", "GXTOUCH_TRIAL_BUILD": "", "GXTOUCH_FAILED_BUILD": "",
                "gui": "active", "cerbo": "connected"},
        bridge={"connected": True, "cerboHost": CERBO_IP, "portalId": PORTAL, "venusVersion": VENUS,
                "endpoint": f"mqtts://{CERBO_IP}:8883", "error": "", "guiBuiltForVenus": VENUS},
        gui={"GUI_V2_VERSION": GUI, "VENUS_RELEASE": VENUS},
        signers=SIGNER,
        power="CPU temperature: 47.2 C (the Pi slows down from 80 C)\nsupply voltage: ok now\n"
              "undervoltage events this boot: 0",
        fetch_timer="active",
        fetch_last=f"build {BUILD}, the newest, runs already",
        uptime=3 * 86400 + 5 * 3600,
        pairing=pairing,
    )


def demo_state(app: GxTouchApp) -> None:
    s = app.state
    s.computer = COMPUTER
    s.build = BuildState(ROOT / "build/output/images/gxtouchpi.img", 612_368_384, datetime(2026, 12, 3, 21, 14),
                         BUILD, BUILD, VENUS, VENUS, GUI)
    s.git = GitState("main", [], 0, True)
    s.pi = pi({"paired": PAIRED, "password_on_card": "no"})
    s.publish = dict(PUBLISH)
    s.cerbos = [Cerbo(CERBO_IP, PORTAL, VENUS, "Cerbo GX", 1)]
    s.venus_latest = VENUS
    s.cve = None
    s.auto_timer = "not-installed"
    s.checking.clear()


class DemoApp(GxTouchApp):
    def refresh_all(self) -> None:
        demo_state(self)
        self.update_views()

    def refresh_live(self) -> None:
        pass

    def probe(self, name, fn) -> None:  # a button press must not reach the network either
        pass


async def fit(pilot, app: GxTouchApp, name: str) -> None:
    """Size the terminal to the page: all of it, or down to the top of its output panel."""
    await pilot.resize_terminal(WIDTH, HEIGHT)
    await pilot.pause()
    page = app.query_one(f"#{name}")
    panels = page.query(CommandPanel)
    if panels:
        rows = panels.first().virtual_region.y + OUTPUT_ROWS
    else:
        rows = max(w.virtual_region_with_margin.bottom for w in page.children) + 1
    await pilot.resize_terminal(WIDTH, rows + 2)  # + header and footer
    await pilot.pause()


async def shoot() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    app = DemoApp()
    async with app.run_test(size=(WIDTH, HEIGHT)) as pilot:
        for name, _ in PAGES:
            app.action_show(name)
            await fit(pilot, app, name)
            app.save_screenshot(f"{name}.svg", str(OUT))

        # Pairing asks first; the button shows while the display uses the Cerbo's password.
        app.action_show("cerbo")
        app.state.pi = pi({"paired": "", "password_on_card": "yes"})
        app.update_views()
        await fit(pilot, app, "cerbo")
        app.query_one("#cerbo #pair").press()
        await pilot.pause()
        assert isinstance(app.screen, ConfirmScreen), "the pairing question did not open"
        app.save_screenshot("confirm-pair.svg", str(OUT))


def main() -> None:
    os.environ.pop("NO_COLOR", None)  # the site shows the manager in colour, whatever this terminal wants
    with tempfile.TemporaryDirectory() as tmp:
        state = Path(tmp)
        (state / "settings.json").write_text(json.dumps(SETTINGS))
        (state / "update-signers").write_text(SIGNER + "\n")
        patches = [
            mock.patch.object(core, "STATE_DIR", state),
            mock.patch.object(core, "SETTINGS_FILE", state / "settings.json"),
            mock.patch.object(overview_page, "SIGNERS_FILE", state / "update-signers"),
            mock.patch.object(signing_page, "SIGNERS_FILE", state / "update-signers"),
            mock.patch.object(signing_page, "SPARE_KEY", state / "no-spare-key"),
            mock.patch.object(flash_page, "login_keys", lambda: [SSH_KEY]),
        ]
        for p in patches:
            p.start()
        try:
            asyncio.run(shoot())
        finally:
            for p in patches:
                p.stop()
    print(f"wrote {len(PAGES) + 1} screenshots to {OUT.relative_to(ROOT)}/")


if __name__ == "__main__":
    main()
