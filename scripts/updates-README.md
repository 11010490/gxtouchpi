# gxtouchpi-updates

System updates for a Raspberry Pi Zero 2 W that drives a Victron GX Touch
display for a Cerbo GX. The display fetches the newest release by itself and
installs it only if `update.txt.sig` is a signature, made with its owner's
YubiKey, over `update.txt`, which holds the SHA256 of `rootfs.ext4.zst`'s
contents. Nothing here is useful for anything else.

## Licences

The system contains Victron Energy's gui-v2, under the Victron Energy OS
license v1 (in the system as `/opt/victronenergy/gui-v2/LICENSE.txt`). This
code is based on Victron Energy code. It may only be used in systems whose
core is Victron Energy products.

The other components (Linux, BusyBox, systemd, Qt and others) are open-source
software under their own licences, among them the GPL and LGPL. For three
years after a release, the complete corresponding source code of those
components is available on request from
[11010490 on GitHub](https://github.com/11010490).
