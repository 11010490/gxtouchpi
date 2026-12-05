#!/usr/bin/env python3
"""Make the README's diagrams and the website's illustrations (docs/images/*.webp) with Gemini's
image model, and write the prompts that made them to docs/images/prompts.md.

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
    "corners, true-to-life proportions of the real devices."
)

# What a scene may write, appended after STYLE: the README's diagrams carry the labels quoted in
# their description, the website's illustrations carry none.
TEXT = {
    "labels": (
        "Labels: short, in a clear sans-serif font, dark grey, each exactly as written in quotes in "
        "the description, each appearing exactly once, and nothing else; no other text, no headings, "
        "no brand names or logos, no watermark, no title."
    ),
    "none": (
        "No labels at all: no text, words, letters, numbers, headings, captions or symbols that read "
        "as characters anywhere in the picture, including on screens and devices; no brand names or "
        "logos, no watermark, no title."
    ),
}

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
        "'Cerbo GX' at the blue box, 'Wi-Fi or Ethernet' at the router.", "16:9", "labels"),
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
        "board, label 'Wi-Fi to the Cerbo'.", "16:9", "labels"),
    "flashing": (
        "A laptop on a desk on the left, and on the right a Raspberry Pi Zero 2 W in a black aluminium "
        "case, seen from above, with its three ports along the bottom edge: mini HDMI, then a middle "
        "micro-USB socket, then a micro-USB socket near the corner. A blue USB cable runs from the "
        "laptop into the MIDDLE micro-USB socket, with a green tick next to it and the label 'USB (data "
        "cable)'. The corner socket is empty, with a small grey cross next to it and the label 'PWR IN: "
        "leave empty'. Nothing else is connected.", "16:9", "labels"),
    "updates": (
        "A left-to-right flow of four stations joined by blue arrows, each drawn as a simple object: a "
        "laptop with a gear (label 'Build'), a small USB security key with a fingerprint sensor and a "
        "finger touching it (label 'Sign'), a cloud (label 'GitHub'), and a 7-inch touch screen on a "
        "wall with a small circuit board behind it (label 'Display installs it'). Below the last "
        "station a small green circular arrow, label 'goes back by itself if it fails'.", "21:9", "labels"),
    "hero": (
        "A single framed interior, edge to edge with no empty margins and no split panels: a cosy "
        "living room in warm evening light, seen at a slight angle. The main subject, large and "
        "sharp on the left third: a 7-inch landscape touch screen in a black frame mounted on the wall "
        "at eye height, showing an abstract energy dashboard made only of coloured tiles and simple "
        "icons (sun, battery, lightning bolt, house), softly glowing. Below it a sofa arm and a "
        "plant; a floor lamp gives warm light. On the right, through an open doorway in the same "
        "room, a utility room or garage is visible in the background, slightly cooler light, with a "
        "metal cabinet holding two amber batteries and a small blue controller box on a rail. A "
        "subtle dashed blue line runs along the wall from the screen through the doorway to the blue "
        "box, so the two are clearly connected.", "16:9", "none"),
    "feature-remote": (
        "A single simple object, centred on the plain background: a 7-inch landscape touch screen in a "
        "black frame, mounted on a light wall section, its screen showing coloured tiles and icons, "
        "with blue Wi-Fi arcs rising beside it.", "1:1", "none"),
    "feature-updates": (
        "A single simple scene, centred on the plain background: a small sealed parcel, closed with a "
        "round seal that shows a fingerprint and a key, travels along a dashed blue arc from a cloud "
        "at the top left down to a 7-inch landscape touch screen in a black frame at the bottom "
        "right.", "1:1", "none"),
    "feature-pairing": (
        "A single simple scene, centred on the plain background: a 7-inch landscape touch screen in a "
        "black frame on the left and a small blue controller box on the right, joined by a thin blue "
        "line with a golden key in the middle of it.", "1:1", "none"),
    "feature-rollback": (
        "A single simple scene, centred on the plain background: two identical rounded system cards "
        "side by side, told apart only by colour (one blue, one grey), the blue one with a green tick "
        "badge, and a green circular arrow between them.", "1:1", "none"),
    "feature-manager": (
        "A single simple object, centred on the plain background: an open laptop whose screen shows a "
        "dark terminal window made only of coloured blocks and bars (blue, green, amber), with no "
        "readable text.", "1:1", "none"),
    "feature-security": (
        "A single simple object, centred on the plain background: a small bare circuit board the size "
        "of a stick of chewing gum (a Raspberry Pi Zero 2 W, 65 x 30 mm, drawn plain), with a large "
        "rounded shield in blue with a green tick standing in front of it, partly covering it.",
        "1:1", "none"),
    "manager": (
        "An open laptop on a tidy desk, its screen filled with a dark full-screen terminal dashboard "
        "made only of coloured blocks, bars and small green tick marks (no characters or brackets). A "
        "blue USB cable runs from the laptop into a micro-USB socket on the long edge of a small bare "
        "circuit board the size of a stick of chewing gum (a Raspberry Pi Zero 2 W, 65 x 30 mm) lying "
        "flat on the desk. Beside them on the desk stands a 7-inch landscape touch screen in a black "
        "frame showing coloured tiles.", "16:9", "none"),
    "pairing": (
        "A 7-inch landscape touch screen in a black frame on the left and a small blue controller box "
        "on the right, with clear space between them. A golden key travels along a dashed blue arc "
        "from the blue box to the screen, and a small closed padlock with a green tick sits by the "
        "screen.", "16:9", "none"),
    "troubleshooting": (
        "A calm, reassuring scene: a small bare circuit board the size of a stick of chewing gum (a "
        "Raspberry Pi Zero 2 W, 65 x 30 mm) next to a 7-inch landscape touch screen in a black frame, "
        "with a large magnifying glass held over them. To the right a clipboard checklist with rows "
        "of plain grey bars, each with a green tick.", "16:9", "none"),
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
        parts.append({"type": "text", "text": "Match the style, palette and rendering of this reference "
                      "image, but not its layout, content or labels:"})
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
    lines += ["Then, for the diagrams with labels:", "", TEXT["labels"], "",
              "or, for the illustrations without text:", "", TEXT["none"], ""]
    for name, (prompt, aspect, text) in SCENES.items():
        kind = "labels" if text == "labels" else "no text"
        lines += [f"## {name}.webp ({aspect}, {kind})", "", prompt, ""]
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
        prompt, aspect, text = SCENES[name]
        refs = [first] if name != "overview" and os.path.exists(first) else []
        data = generate(f"{prompt}\n\n{STYLE} {TEXT[text]}", aspect, refs)
        dest = os.path.join(OUT, f"{name}.webp")
        save_webp(data, dest)
        print(dest, os.path.getsize(dest), "bytes")
    write_prompts()
    return 0


if __name__ == "__main__":
    sys.exit(main())
