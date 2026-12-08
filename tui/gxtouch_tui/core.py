"""Paths, saved settings and command helpers shared by the pages."""

from __future__ import annotations

import json
import os
import re
import shlex
import subprocess
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CACHE = ROOT / ".cache"
STATE_DIR = CACHE / "tui"
SETTINGS_FILE = STATE_DIR / "settings.json"
IMAGES = ROOT / "build" / "output" / "images"
TARGET = ROOT / "build" / "output" / "target"
ARCHIVE = Path.home() / "gxtouchpi-images"

# gxtouch.txt settings the TUI remembers between runs. Passwords are not
# among them: they only ever go to the SD card (see the Flash page).
REMEMBERED = (
    "WIFI_SSID", "WIFI_COUNTRY", "IP_ADDRESS", "GATEWAY", "DNS", "HOSTNAME",
    "CERBO_HOST", "CERBO_PORTAL_ID", "CERBO_MQTT_TLS", "GUI_RENDERER",
)
# Only the TUI's own settings have defaults: a gxtouch.txt setting is only
# written to the card when the user gives it (empty keeps the card's).
DEFAULTS = {
    "pi_host": "gxtouch.local",
    "ssh_key": "",
    "jobs": "4",
    "memory": "8g",
}


class Settings(dict):
    """The TUI's own settings in .cache/tui/settings.json (no passwords)."""

    def __init__(self) -> None:
        super().__init__(DEFAULTS)
        try:
            self.update(json.loads(SETTINGS_FILE.read_text()))
        except (OSError, ValueError):
            pass

    def save(self) -> None:
        STATE_DIR.mkdir(parents=True, exist_ok=True)
        SETTINGS_FILE.write_text(json.dumps(self, indent=1, sort_keys=True) + "\n")


@dataclass
class Result:
    rc: int
    out: str

    @property
    def ok(self) -> bool:
        return self.rc == 0


def run(argv: list[str], timeout: float = 30, cwd: Path = ROOT, env: dict | None = None) -> Result:
    """Run a command to completion (in a worker thread), stdout and stderr together."""
    try:
        p = subprocess.run(
            argv, cwd=cwd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, timeout=timeout, env={**os.environ, **env} if env else None,
        )
        return Result(p.returncode, p.stdout)
    except FileNotFoundError:
        return Result(127, f"{argv[0]}: not installed")
    except subprocess.TimeoutExpired as e:
        out = e.stdout.decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
        return Result(124, out + f"\n(no answer within {timeout:.0f} s)")


SSH_OPTIONS = [
    "-o", "BatchMode=yes", "-o", "ConnectTimeout=6", "-o", "ServerAliveInterval=5",
    # A newly flashed display is accepted on first contact; a changed key
    # (reflashed with --full, another Pi) is refused and shown on the Display page.
    "-o", "StrictHostKeyChecking=accept-new",
    # Retries the name, which the display's Wi-Fi power saving often misses,
    # and falls back to its last address (scripts/pi-connect.py).
    "-o", f"ProxyCommand={shlex.quote(str(ROOT / 'scripts' / 'pi-connect.py'))} %h %p",
    "-o", "ProxyUseFdpass=yes",
]


def ssh_argv(host: str, command: str | None = None) -> list[str]:
    return ["ssh", *SSH_OPTIONS, f"root@{host}"] + ([command] if command else [])


def ssh(host: str, command: str, timeout: float = 20) -> Result:
    return run(ssh_argv(host, command), timeout=timeout)


def ssh_problem(out: str) -> str:
    """Plain-words reason an SSH connection failed."""
    if "REMOTE HOST IDENTIFICATION HAS CHANGED" in out or "Host key verification failed" in out:
        return "host key changed (display reflashed?)"
    if "Could not resolve hostname" in out or "Name or service not known" in out:
        return "not found on the network"
    if "Permission denied" in out:
        return "refuses this computer's SSH key"
    if "Connection refused" in out:
        return "SSH is off (flashed without an SSH key?)"
    if "No route to host" in out or "timed out" in out or "no answer" in out:
        return "not answering"
    return out.strip().splitlines()[-1] if out.strip() else "SSH failed"


def kv(text: str) -> dict[str, str]:
    """key=value lines (gxtouch-update --status, publish-update.sh --status)."""
    values = {}
    for line in text.splitlines():
        key, sep, value = line.partition("=")
        if sep and re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", key):
            values[key] = value
    return values


def read(path: Path) -> str:
    try:
        return path.read_text().strip()
    except OSError:
        return ""


def mk_value(path: Path, name: str) -> str:
    """NAME = value from a Buildroot .mk file."""
    m = re.search(rf"^{name}\s*=\s*(.*)$", read(path), re.M)
    return m.group(1).strip() if m else ""


def human_size(n: float) -> str:
    for unit in ("B", "KB", "MB", "GB", "TB"):
        if n < 1000 or unit == "TB":
            return f"{n:.0f} {unit}" if unit == "B" else f"{n:.1f} {unit}"
        n /= 1000
    return ""
