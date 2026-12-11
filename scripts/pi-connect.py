#!/usr/bin/env python3
"""Connect ssh to the display, also when its name does not answer at once.

    ssh -o ProxyUseFdpass=yes -o "ProxyCommand=scripts/pi-connect.py %h %p" root@gxtouch.local

Name lookups (mDNS) for gxtouch.local over Wi-Fi go unanswered now and then
(with the display's Wi-Fi power saving, which is now off, about half of them),
so a single lookup can fail. This looks the name
up to three times, falls back to the last address that worked, connects, and
hands the connection to ssh. ssh still checks the host key under the name, so
another device at an old address is refused. update-pi.sh, versions.sh and the
manager connect through it; errors use ssh's own wording (the manager's
ssh_problem reads them).
"""

import json
import socket
import sys
import time
from pathlib import Path

CACHE = Path(__file__).resolve().parent.parent / ".cache" / "pi-addresses.json"
TRIES = 3
TIMEOUT = 6  # seconds per connection attempt, as the manager's ConnectTimeout


def lookup(host: str, port: int) -> list[str]:
    for attempt in range(TRIES):
        try:
            return [info[4][0] for info in socket.getaddrinfo(host, port, type=socket.SOCK_STREAM)]
        except socket.gaierror:
            if attempt + 1 < TRIES:
                time.sleep(1)
    return []


def remembered() -> dict[str, str]:
    try:
        return json.loads(CACHE.read_text())
    except (OSError, ValueError):
        return {}


def remember(known: dict[str, str]) -> None:
    try:
        CACHE.parent.mkdir(parents=True, exist_ok=True)
        new = CACHE.with_suffix(".new")
        new.write_text(json.dumps(known, indent=1) + "\n")
        new.replace(CACHE)
    except OSError:
        pass


def main() -> None:
    host, port = sys.argv[1], int(sys.argv[2])
    known = remembered()
    addresses = lookup(host, port)
    if not addresses and known.get(host):
        print(f"{host} did not answer by name; trying its last address, {known[host]}", file=sys.stderr)
        addresses = [known[host]]
    if not addresses:
        sys.exit(f"ssh: Could not resolve hostname {host}: Name or service not known")
    error: OSError | None = None
    for address in dict.fromkeys(addresses):
        try:
            conn = socket.create_connection((address, port), timeout=TIMEOUT)
        except OSError as e:
            error = e
            continue
        if known.get(host) != address:
            known[host] = address
            remember(known)
        # ProxyUseFdpass: ssh gets the connected socket and talks to it itself.
        socket.send_fds(socket.socket(fileno=sys.stdout.fileno()), [b"\0"], [conn.fileno()])
        return
    reason = "Connection timed out" if isinstance(error, TimeoutError) else (error.strerror or str(error))
    sys.exit(f"ssh: connect to host {host} port {port}: {reason}")


if __name__ == "__main__":
    main()
