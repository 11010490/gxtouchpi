# Diagram prompts

Made by `scripts/docs-diagrams.py`.

## Style

Clean technical illustration for a hardware how-to guide, flat vector style with soft shading, on a plain very light warm-grey background (#F4F3F0) with generous margins. Palette: graphite (#2B2F36) for devices and cables, calm blue (#2F6FDE) for data and Wi-Fi, amber (#E39B2D) for power, a little green (#2FA86B) for 'this is right'. Thin consistent line weights, rounded corners, true-to-life proportions of the real devices.

Then, for the diagrams with labels:

Labels: short, in a clear sans-serif font, dark grey, each exactly as written in quotes in the description, each appearing exactly once, and nothing else; no other text, no headings, no brand names or logos, no watermark, no title.

or, for the illustrations without text:

No labels at all: no text, words, letters, numbers, headings, captions or symbols that read as characters anywhere in the picture, including on screens and devices; no brand names or logos, no watermark, no title.

## overview.webp (16:9, labels)

Wide scene in two halves. Left half, 'House': a living-room wall with a 7-inch landscape touch screen in a black frame showing a simple energy dashboard made only of coloured tiles and icons (no text on the screen); behind it, drawn as a dashed cut-out, a tiny bare circuit board the size of a stick of chewing gum. Right half, 'Equipment enclosure': a metal cabinet with batteries and a small blue controller box mounted on a DIN rail. In the middle a home router on a shelf. The circuit board reaches the router in two alternative ways drawn side by side: blue Wi-Fi arcs, and below them a dashed blue network cable that starts from a small USB Ethernet adapter dongle plugged into the circuit board's micro-USB port (the board itself has no network socket). The router is joined to the blue box by a thin blue line. Labels: 'GX Touch' at the screen, 'Raspberry Pi Zero 2 W' at the circuit board, 'USB Ethernet adapter' at the dongle, 'Cerbo GX' at the blue box, 'Wi-Fi or Ethernet' at the router.

## wiring.webp (16:9, labels)

Top-down flat-lay of how the parts connect. In the centre a Raspberry Pi Zero 2 W (a small 65 x 30 mm board) inside a black aluminium heatsink case. Along its bottom long edge, from left to right, exactly three ports: a mini HDMI socket, then a micro-USB socket, then a second micro-USB socket near the right corner; label them 'mini HDMI', 'USB' and 'PWR IN'. A microSD card sits in the slot on the left short edge, label 'microSD'. From the top of the picture comes one thick black cable from a touch screen (shown small, top left, label 'GX Touch cable') that splits into two plugs: a full-size HDMI plug that goes into a small 'mini HDMI adapter' plugged into the mini HDMI socket, and a USB-A plug that goes into a short 'OTG adapter' plugged into the USB socket. From the bottom right an amber cable from a wall plug power supply, label '5 V 2.5 A power supply', goes into PWR IN. Blue Wi-Fi arcs above the board, label 'Wi-Fi to the Cerbo'.

## flashing.webp (16:9, labels)

A laptop on a desk on the left, and on the right a Raspberry Pi Zero 2 W in a black aluminium case, seen from above, with its three ports along the bottom edge: mini HDMI, then a middle micro-USB socket, then a micro-USB socket near the corner. A blue USB cable runs from the laptop into the MIDDLE micro-USB socket, with a green tick next to it and the label 'USB (data cable)'. The corner socket is empty, with a small grey cross next to it and the label 'PWR IN: leave empty'. Nothing else is connected.

## updates.webp (21:9, labels)

A left-to-right flow of four stations joined by blue arrows, each drawn as a simple object: a laptop with a gear (label 'Build'), a small USB security key with a fingerprint sensor and a finger touching it (label 'Sign'), a cloud (label 'GitHub'), and a 7-inch touch screen on a wall with a small circuit board behind it (label 'Display installs it'). Below the last station a small green circular arrow, label 'goes back by itself if it fails'.

## hero.webp (16:9, no text)

A single framed interior, edge to edge with no empty margins and no split panels: a cosy living room in warm evening light, seen at a slight angle. The main subject, large and sharp on the left third: a 7-inch landscape touch screen in a black frame mounted on the wall at eye height, showing an abstract energy dashboard made only of coloured tiles and simple icons (sun, battery, lightning bolt, house), softly glowing. Below it a sofa arm and a plant; a floor lamp gives warm light. On the right, through an open doorway in the same room, a utility room or garage is visible in the background, slightly cooler light, with a metal cabinet holding two amber batteries and a small blue controller box on a rail. A subtle dashed blue line runs along the wall from the screen through the doorway to the blue box, so the two are clearly connected.

## feature-remote.webp (1:1, no text)

A single simple object, centred on the plain background: a 7-inch landscape touch screen in a black frame, mounted on a light wall section, its screen showing coloured tiles and icons, with blue Wi-Fi arcs rising beside it.

## feature-updates.webp (1:1, no text)

A single simple scene, centred on the plain background: a small sealed parcel, closed with a round seal that shows a fingerprint and a key, travels along a dashed blue arc from a cloud at the top left down to a 7-inch landscape touch screen in a black frame at the bottom right.

## feature-pairing.webp (1:1, no text)

A single simple scene, centred on the plain background: a 7-inch landscape touch screen in a black frame on the left and a small blue controller box on the right, joined by a thin blue line with a golden key in the middle of it.

## feature-rollback.webp (1:1, no text)

A single simple scene, centred on the plain background: two identical rounded system cards side by side, told apart only by colour (one blue, one grey), the blue one with a green tick badge, and a green circular arrow between them.

## feature-manager.webp (1:1, no text)

A single simple object, centred on the plain background: an open laptop whose screen shows a dark terminal window made only of coloured blocks and bars (blue, green, amber), with no readable text.

## feature-security.webp (1:1, no text)

A single simple object, centred on the plain background: a small bare circuit board the size of a stick of chewing gum (a Raspberry Pi Zero 2 W, 65 x 30 mm, drawn plain), with a large rounded shield in blue with a green tick standing in front of it, partly covering it.

## manager.webp (16:9, no text)

An open laptop on a tidy desk, its screen filled with a dark full-screen terminal dashboard made only of coloured blocks, bars and small green tick marks (no characters or brackets). A blue USB cable runs from the laptop into a micro-USB socket on the long edge of a small bare circuit board the size of a stick of chewing gum (a Raspberry Pi Zero 2 W, 65 x 30 mm) lying flat on the desk. Beside them on the desk stands a 7-inch landscape touch screen in a black frame showing coloured tiles.

## pairing.webp (16:9, no text)

A 7-inch landscape touch screen in a black frame on the left and a small blue controller box on the right, with clear space between them. A golden key travels along a dashed blue arc from the blue box to the screen, and a small closed padlock with a green tick sits by the screen.

## troubleshooting.webp (16:9, no text)

A calm, reassuring scene: a small bare circuit board the size of a stick of chewing gum (a Raspberry Pi Zero 2 W, 65 x 30 mm) next to a 7-inch landscape touch screen in a black frame, with a large magnifying glass held over them. To the right a clipboard checklist with rows of plain grey bars, each with a green tick.
