#!/usr/bin/env python3
"""Make the README's diagrams (docs/images/*.webp) with Gemini's image model, and write the prompts
that made them to docs/images/prompts.md.

    python3 -I scripts/docs-diagrams.py              # every diagram that doesn't exist yet
    python3 -I scripts/docs-diagrams.py wiring       # these diagrams, again

Same API and key as sensy's scripts/docs/art.py: POST
https://generativelanguage.googleapis.com/v1beta/interactions with the key from
~/.config/sensy-cluster/imagegen.env (GEMINI_API_KEY), which is never printed or stored here.
Images differ each run and generated labels can be misspelled or misplaced: check every label and
connection against the README before committing. Needs ImageMagick (magick) for the WebP conversion.
"""

from __future__ import annotations

import base64
import json
import os
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request

MODEL = os.environ.get("IMAGE_MODEL", "gemini-nano-banana-2.1")
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
OUT = os.path.join(ROOT, "docs", "images")

STYLE = (
    "Clean technical illustration for a hardware how-to guide, flat vector style with soft shading, "
    "on a plain very light warm-grey background (#F4F3F0) with generous margins. Palette: graphite "
    "(#2B2F36) for devices and cables, calm blue (#2F6FDE) for data and Wi-Fi, amber (#E39B2D) for "
    "power, a little green (#2FA86B) for 'this is right'. Thin consistent line weights, rounded "
    "corners, true-to-life proportions of the real devices. Labels: short, in a clear sans-serif "
    "font, dark grey, each exactly as written in quotes in the description, each appearing exactly "
    "once, and nothing else; no other text, no headings, no brand names or logos, no watermark, "
    "no title."
)

SCENES = {
    "overview": (
        "Wide scene in two halves. Left half, 'House': a living-room wall with a 7-inch landscape touch "
        "screen in a black frame showing a simple energy dashboard made only of coloured tiles and "
        "icons (no text on the screen); behind it, drawn as a dashed cut-out, a tiny bare circuit board "
        "the size of a stick of chewing gum. Right half, 'Equipment enclosure': a metal cabinet with "
        "batteries and a small blue controller box mounted on a DIN rail. In the middle a home router on "
        "a shelf. The circuit board reaches the router in two alternative ways drawn side by side: blue "
        "Wi-Fi arcs, and below them a dashed blue network cable that starts from a small USB Ethernet "
        "adapter dongle plugged into the circuit board's micro-USB port (the board itself has no network "
        "socket). The router is joined to the blue box by a thin blue line. Labels: 'GX Touch' at the "
        "screen, 'Raspberry Pi Zero 2 W' at the circuit board, 'USB Ethernet adapter' at the dongle, "
        "'Cerbo GX' at the blue box, 'Wi-Fi or Ethernet' at the router.", "16:9"),
    "wiring": (
        "Top-down flat-lay of how the parts connect. In the centre a Raspberry Pi Zero 2 W (a small "
        "65 x 30 mm board) inside a black aluminium heatsink case. Along its bottom long edge, from left "
        "to right, exactly three ports: a mini HDMI socket, then a micro-USB socket, then a second "
        "micro-USB socket near the right corner; label them 'mini HDMI', 'USB' and 'PWR IN'. A microSD "
        "card sits in the slot on the left short edge, label 'microSD'. From the top of the picture "
        "comes one thick black cable from a touch screen (shown small, top left, label 'GX Touch "
        "cable') that splits into two plugs: a full-size HDMI plug that goes into a small 'mini HDMI "
        "adapter' plugged into the mini HDMI socket, and a USB-A plug that goes into a short 'OTG "
        "adapter' plugged into the USB socket. From the bottom right an amber cable from a wall plug "
        "power supply, label '5 V 2.5 A power supply', goes into PWR IN. Blue Wi-Fi arcs above the "
        "board, label 'Wi-Fi to the Cerbo'.", "16:9"),
    "flashing": (
        "A laptop on a desk on the left, and on the right a Raspberry Pi Zero 2 W in a black aluminium "
        "case, seen from above, with its three ports along the bottom edge: mini HDMI, then a middle "
        "micro-USB socket, then a micro-USB socket near the corner. A blue USB cable runs from the "
        "laptop into the MIDDLE micro-USB socket, with a green tick next to it and the label 'USB (data "
        "cable)'. The corner socket is empty, with a small grey cross next to it and the label 'PWR IN: "
        "leave empty'. Nothing else is connected.", "16:9"),
    "updates": (
        "A left-to-right flow of four stations joined by blue arrows, each drawn as a simple object: a "
        "laptop with a gear (label 'Build'), a small USB security key with a fingerprint sensor and a "
        "finger touching it (label 'Sign'), a cloud (label 'GitHub'), and a 7-inch touch screen on a "
        "wall with a small circuit board behind it (label 'Display installs it'). Below the last "
        "station a small green circular arrow, label 'goes back by itself if it fails'.", "21:9"),
}


def key() -> str:
    path = os.path.expanduser("~/.config/sensy-cluster/imagegen.env")
    for line in open(path, encoding="utf-8"):
        k, _, v = line.strip().partition("=")
        if k.upper() == "GEMINI_API_KEY":
            return v.strip().strip('"').strip("'")
    sys.exit(f"no GEMINI_API_KEY in {path}")


def find_images(node, out):
    if isinstance(node, dict):
        if node.get("type") == "image" and isinstance(node.get("data"), str):
            out.append(node)
        for v in node.values():
            find_images(v, out)
    elif isinstance(node, list):
        for v in node:
            find_images(v, out)
    return out


def generate(prompt: str, aspect: str, refs: list[str]) -> bytes:
    parts = [{"type": "text", "text": prompt}]
    for ref in refs:
        parts.append({"type": "text", "text": "Match the style, palette and rendering of this reference image:"})
        parts.append({"type": "image", "mime_type": "image/webp",
                      "data": base64.b64encode(open(ref, "rb").read()).decode()})
    body = {"model": MODEL, "input": parts,
            "response_format": {"type": "image", "aspect_ratio": aspect, "image_size": "2K"}}
    req = urllib.request.Request("https://generativelanguage.googleapis.com/v1beta/interactions",
                                 data=json.dumps(body).encode(), method="POST",
                                 headers={"x-goog-api-key": key(), "Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=300) as r:
            resp = json.load(r)
    except urllib.error.HTTPError as e:
        sys.exit(f"HTTP {e.code}: {e.read().decode()[:600]}")
    imgs = find_images(resp, [])
    if not imgs:
        sys.exit("no image in the response: " + json.dumps(resp)[:600])
    return base64.b64decode(imgs[-1]["data"])


def save_webp(data: bytes, dest: str) -> None:
    with tempfile.NamedTemporaryFile(suffix=".img") as f:
        f.write(data)
        f.flush()
        # 1600 px wide is sharp on GitHub at 2x, and keeps each file small.
        subprocess.run(["magick", f.name, "-resize", "1600x>", "-quality", "85", dest], check=True)


def write_prompts() -> None:
    lines = ["# Diagram prompts", "", "Made by `scripts/docs-diagrams.py`.", "", "## Style", "", STYLE, ""]
    for name, (prompt, aspect) in SCENES.items():
        lines += [f"## {name}.webp ({aspect})", "", prompt, ""]
    with open(os.path.join(OUT, "prompts.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


def main() -> int:
    os.makedirs(OUT, exist_ok=True)
    wanted = sys.argv[1:] or [n for n in SCENES if not os.path.exists(os.path.join(OUT, f"{n}.webp"))]
    for name in wanted:
        if name not in SCENES:
            sys.exit(f"no diagram {name}: {', '.join(SCENES)}")
    # The overview sets the style for the others.
    first = os.path.join(OUT, "overview.webp")
    for name in sorted(wanted, key=lambda n: n != "overview"):
        prompt, aspect = SCENES[name]
        refs = [first] if name != "overview" and os.path.exists(first) else []
        data = generate(f"{prompt}\n\n{STYLE}", aspect, refs)
        dest = os.path.join(OUT, f"{name}.webp")
        save_webp(data, dest)
        print(dest, os.path.getsize(dest), "bytes")
    write_prompts()
    return 0


if __name__ == "__main__":
    sys.exit(main())
