"""What the TUI finds out about this computer, the build, the display, the Cerbo
and the published updates. Everything here may block: call it from a worker
thread."""

from __future__ import annotations

import json
import re
import shutil
import socket
import time
import urllib.request
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field
from datetime import datetime
from pathlib import Path

from .core import CACHE, IMAGES, ROOT, TARGET, Result, kv, mk_value, read, run, ssh, ssh_problem

OK, BAD, WARN, UNKNOWN = "ok", "bad", "warn", "unknown"
GUI_MK = ROOT / "br2-external/package/venus-gui-v2/venus-gui-v2.mk"
SIGNING_KEY = Path.home() / ".ssh/id_ed25519_sk_rk_gxtouch-update"


@dataclass
class Check:
    title: str
    state: str
    detail: str = ""
    fix: str = ""


# --- This computer ------------------------------------------------------------


@dataclass
class ComputerState:
    checks: list[Check]
    apt_missing: list[str]
    gh_ready: bool
    ssh_keys: list[Path]

    @property
    def ready(self) -> bool:
        return all(c.state != BAD for c in self.checks)


def login_keys() -> list[Path]:
    """Public SSH keys usable to log in to the display (not the update signing key)."""
    keys = []
    for pub in sorted((Path.home() / ".ssh").glob("*.pub")):
        text = read(pub)
        if pub.name.startswith("id_") and text and "-sk" not in text.split()[0]:
            keys.append(pub)
    return keys


def computer() -> ComputerState:
    checks, apt = [], []

    def tool(name: str, package: str, why: str, required: bool = True) -> bool:
        if shutil.which(name):
            return True
        checks.append(Check(f"{name} missing", BAD if required else WARN, why, f"install {package}"))
        apt.append(package)
        return False

    if tool("docker", "docker.io", "the build runs in a Docker container"):
        info = run(["docker", "info", "--format", "{{.ServerVersion}}"], timeout=20)
        if info.ok:
            checks.append(Check("Docker", OK, f"version {info.out.strip()}"))
        elif "permission denied" in info.out.lower():
            checks.append(Check("Docker not allowed for you", BAD, "your user is not in the docker group",
                                "Fix it below, then log out and back in"))
        else:
            checks.append(Check("Docker not running", BAD, ssh_problem(info.out), "sudo systemctl start docker"))

    output = ROOT / "build" / "output"
    need = 5e9 if output.exists() else 30e9
    free = shutil.disk_usage(ROOT).free
    checks.append(Check("Disk space", OK if free >= need else BAD, f"{free / 1e9:.0f} GB free",
                        "" if free >= need else f"the build needs about {need / 1e9:.0f} GB"))

    mem = int(re.search(r"MemTotal:\s+(\d+)", read(Path("/proc/meminfo")) or "MemTotal: 0").group(1)) * 1024
    checks.append(Check("Memory", OK if mem >= 8e9 else WARN, f"{mem / 1e9:.0f} GB",
                        "" if mem >= 8e9 else "below 8 GB: build with fewer jobs (Build page)"))

    tool("git", "git", "the sources")
    tool("curl", "curl", "finding new Venus OS releases")
    tool("zstd", "zstd", "compressing updates")
    tool("ssh", "openssh-client", "talking to the display")
    tool("sudo", "sudo", "flashing needs root")

    if (CACHE / "usbboot" / "rpiboot").exists():
        checks.append(Check("rpiboot (flashing over USB)", OK, "built"))
    else:
        libusb = run(["pkg-config", "--exists", "libusb-1.0"]).ok
        compiler = bool(shutil.which("cc") and shutil.which("make"))
        if libusb and compiler:
            checks.append(Check("rpiboot (flashing over USB)", OK, "built at the first flash"))
        else:
            checks.append(Check("rpiboot can't be built", BAD, "flashing builds it once",
                                "install build-essential pkg-config libusb-1.0-0-dev"))
            apt += ["build-essential", "pkg-config", "libusb-1.0-0-dev"]

    keys = login_keys()
    if keys:
        checks.append(Check("SSH key", OK, str(keys[0]).replace(str(Path.home()), "~")))
    else:
        checks.append(Check("No SSH key", BAD, "the display only lets in this computer's key",
                            "Create one below"))

    gh_ready = False
    if tool("gh", "gh", "publishing updates for the display", required=False):
        gh_ready = run(["gh", "auth", "status"], timeout=20).ok
        checks.append(Check("GitHub login (gh)", OK if gh_ready else WARN,
                            "logged in" if gh_ready else "not logged in",
                            "" if gh_ready else "Log in below (needed to publish updates)"))
    return ComputerState(checks, apt, gh_ready, keys)


# --- The build ----------------------------------------------------------------


@dataclass
class BuildState:
    image: Path | None
    image_size: int
    image_time: datetime | None
    built_id: str
    source_id: str
    built_venus: str
    source_venus: str
    source_gui: str

    @property
    def current(self) -> bool:
        return bool(self.image and self.built_id and self.built_id == self.source_id)

    @property
    def clean(self) -> bool:
        return "-dirty-" not in self.source_id


def build() -> BuildState:
    image = IMAGES / "gxtouchpi.img"
    st = image.stat() if image.exists() else None
    gui = kv(read(TARGET / "etc/gxtouch/gui-v2.version"))
    return BuildState(
        image=image if st else None,
        image_size=st.st_size if st else 0,
        image_time=datetime.fromtimestamp(st.st_mtime) if st else None,
        built_id=read(TARGET / "etc/gxtouch/build-id"),
        source_id=run([str(ROOT / "scripts/build-id.sh")]).out.strip(),
        built_venus=gui.get("VENUS_RELEASE", ""),
        source_venus=mk_value(GUI_MK, "VENUS_GUI_V2_VENUS_RELEASE"),
        source_gui=mk_value(GUI_MK, "VENUS_GUI_V2_GUI_RELEASE"),
    )


# --- git ------------------------------------------------------------------------


@dataclass
class GitState:
    branch: str
    changes: list[str]
    unpushed: int
    has_upstream: bool


def git() -> GitState:
    changes = [line for line in run(["git", "status", "--porcelain"]).out.splitlines() if line.strip()]
    ahead = run(["git", "rev-list", "--count", "@{upstream}..HEAD"])
    return GitState(
        branch=run(["git", "branch", "--show-current"]).out.strip(),
        changes=changes,
        unpushed=int(ahead.out.strip()) if ahead.ok else 0,
        has_upstream=ahead.ok,
    )


# --- The display (Pi) -------------------------------------------------------------

PI_PROBE = "; echo @@; ".join([
    "gxtouch-update --status 2>/dev/null",
    "cat /run/gxtouch-bridge/status.json 2>/dev/null",
    "cat /etc/gxtouch/gui-v2.version 2>/dev/null",
    "grep -v '^#' /usr/lib/gxtouch/update-signers 2>/dev/null",
    "/usr/libexec/gxtouch/gxtouch-power 2>/dev/null",
    "systemctl is-active gxtouch-fetch-update.timer 2>/dev/null",
    "journalctl -u gxtouch-fetch-update -n 40 -o cat --no-pager 2>/dev/null"
    " | grep -v -E '^(Starting|Finished|gxtouch-fetch-update)' | tail -n 1",
    "cat /proc/uptime",
    "gxtouch-pair --status 2>/dev/null",
])


@dataclass
class PiState:
    host: str
    reachable: bool
    problem: str = ""
    status: dict = field(default_factory=dict)
    bridge: dict = field(default_factory=dict)
    gui: dict = field(default_factory=dict)
    signers: str = ""
    power: str = ""
    fetch_timer: str = ""
    fetch_last: str = ""
    uptime: float = 0
    pairing: dict = field(default_factory=dict)  # gxtouch-pair --status; empty: the build has no pairing

    @property
    def connected(self) -> bool:
        return bool(self.bridge.get("connected"))

    @property
    def paired_as(self) -> str:
        """The display's own login on the Cerbo, empty when it uses the Cerbo's password."""
        return self.pairing.get("paired", "")

    @property
    def password_on_card(self) -> bool:
        return self.pairing.get("password_on_card") == "yes"


def pi(host: str) -> PiState:
    r = ssh(host, PI_PROBE, timeout=25)
    if not r.ok and "@@" not in r.out:
        return PiState(host, False, ssh_problem(r.out))
    parts = (r.out.split("@@\n") + [""] * 9)[:9]
    try:
        bridge = json.loads(parts[1]) if parts[1].strip() else {}
    except ValueError:
        bridge = {}
    try:
        uptime = float(parts[7].split()[0])
    except (IndexError, ValueError):
        uptime = 0
    return PiState(
        host, True, status=kv(parts[0]), bridge=bridge, gui=kv(parts[2]), signers=parts[3].strip(),
        power=parts[4].strip(), fetch_timer=parts[5].strip(), fetch_last=parts[6].strip(), uptime=uptime,
        pairing=kv(parts[8]),
    )


# --- Publishing ---------------------------------------------------------------------


def publish() -> dict[str, str]:
    return kv(run([str(ROOT / "scripts/publish-update.sh"), "--status"], timeout=60).out)


SIGNERS_FILE = ROOT / "br2-external/package/gxtouch-system/files/update-signers"


def signer_keys(text: str) -> set[str]:
    """The base64 keys of ssh-keygen allowed-signers lines (principal, options, type, key)."""
    keys = set()
    for line in text.splitlines():
        fields = line.split()
        if not fields or fields[0].startswith("#"):
            continue
        for i, field in enumerate(fields[:-1]):
            if field.startswith(("sk-ssh-", "ssh-", "sk-ecdsa-", "ecdsa-")):
                keys.add(fields[i + 1])
                break
    return keys


# --- The Cerbo ----------------------------------------------------------------------


@dataclass
class Cerbo:
    host: str
    portal_id: str
    venus: str = ""
    name: str = ""
    mqtt_on_lan: int = -1  # 0 off, 1 on, 2 paired devices only, -1 unknown

    @property
    def mqtt_text(self) -> str:
        return {0: "off", 1: "on", 2: "paired devices only"}.get(self.mqtt_on_lan, "unknown")


SSDP_SEARCH = (
    b"M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\n"
    b"MX: 2\r\nST: urn:schemas-upnp-org:device:Basic:1\r\n\r\n"
)


def _describe(location: str, host: str) -> Cerbo | None:
    try:
        with urllib.request.urlopen(location, timeout=3) as f:
            root = ET.fromstring(f.read())
    except (OSError, ET.ParseError, ValueError):
        return None
    values = {el.tag.rsplit("}", 1)[-1]: (el.text or "").strip() for el in root.iter()}
    if values.get("manufacturer") != "Victron Energy" or not values.get("X_VrmPortalId"):
        return None
    try:
        mqtt = int(values.get("X_MqttOnLan", "-1"))
    except ValueError:
        mqtt = -1
    return Cerbo(host, values["X_VrmPortalId"], values.get("X_VenusVersion", ""),
                 values.get("friendlyName") or values.get("modelName", ""), mqtt)


def discover_cerbos(wait: float = 3.5) -> list[Cerbo]:
    """GX devices on the local network, found as gxtouch-bridge finds them (SSDP)."""
    locations: dict[str, str] = {}
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP) as s:
        s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 2)
        s.settimeout(0.3)
        s.bind(("", 0))
        for _ in range(2):
            s.sendto(SSDP_SEARCH, ("239.255.255.250", 1900))
        end = time.monotonic() + wait
        while time.monotonic() < end:
            try:
                data, addr = s.recvfrom(65535)
            except TimeoutError:
                continue
            m = re.search(rb"^location:\s*(\S+)", data, re.I | re.M)
            if m:
                locations[m.group(1).decode(errors="replace")] = addr[0]
    found = {}
    for location, host in locations.items():
        cerbo = _describe(location, host)
        if cerbo:
            found[cerbo.portal_id] = cerbo
    return sorted(found.values(), key=lambda c: c.host)


def port_open(host: str, port: int, timeout: float = 3) -> bool:
    try:
        with socket.create_connection((host, port), timeout=timeout):
            return True
    except OSError:
        return False


# --- Venus OS releases and maintenance ---------------------------------------------------

FEED = "https://updates.victronenergy.com/feeds/venus/release/images/raspberrypi2/"


def _version_key(v: str) -> tuple:
    return tuple(int(x) for x in re.findall(r"\d+", v))


def newest_venus() -> str:
    """The newest Venus OS release on Victron's release feed (as venus-gui-version.sh)."""
    try:
        with urllib.request.urlopen(FEED, timeout=15) as f:
            page = f.read().decode(errors="replace")
    except OSError:
        return ""
    found = set(re.findall(r"venus-image-raspberrypi2-\d+-(v[\d.]+?)\.wic\.gz", page))
    return max(found, key=_version_key) if found else ""


def cve_issue() -> dict | None:
    r = run(["gh", "issue", "list", "--search", "Monthly vulnerability report in:title", "--state", "open",
             "--json", "number,title,updatedAt,url", "--limit", "1"], timeout=30)
    try:
        issues = json.loads(r.out) if r.ok else []
    except ValueError:
        issues = []
    return issues[0] if issues else None


def auto_update_timer() -> str:
    """enabled / disabled / not-installed: the laptop's optional hourly job."""
    r = run(["systemctl", "--user", "is-enabled", "gxtouch-auto-update.timer"], timeout=10)
    out = r.out.strip()
    return out if out in ("enabled", "disabled") else "not-installed"


def last_lines(r: Result, n: int = 1) -> str:
    return "\n".join(r.out.strip().splitlines()[-n:])
