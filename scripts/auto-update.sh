#!/bin/bash
# Keep the GX Touch display on the same Venus OS release as the Cerbo GX.
#
#   scripts/auto-update.sh              check, build if needed, update the Pi
#   scripts/auto-update.sh --install    run it every hour (systemd user timer)
#   scripts/auto-update.sh --uninstall  stop running it
#
# Each run, only when the checkout is on main with nothing uncommitted (so
# work in progress never reaches the display):
#   1. points the build at the newest Venus OS release's gui-v2
#      (venus-gui-version.sh) and commits that change;
#   2. builds when the sources differ from the last build (about 15 minutes
#      for a new gui-v2; skipped on battery, and a build that failed is not
#      retried until the sources change);
#   3. updates the Pi when it is reachable and runs another build
#      (update-pi.sh, with automatic rollback on the Pi);
#   4. publishes the build for the Pi to fetch by itself when it is not in
#      reach (publish-update.sh): asks you to touch the YubiKey, or to plug
#      it in (once per build).
# The Cerbo updates itself from the same release feed, usually the night a
# release comes out; the display follows the next time this runs with the
# Pi in reach, or within an hour of publishing.
#
# Log: journalctl --user -u gxtouch-auto-update

set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
STATE=$ROOT/.cache/auto-update
UNIT_DIR=${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user
UNIT=gxtouch-auto-update

log() { echo "$*"; }
notify() { # summary body
	log "$1: $2"
	command -v notify-send > /dev/null && notify-send -a "GX Touch" "$1" "$2" 2> /dev/null || true
}

case ${1:-} in
--install)
	mkdir -p "$UNIT_DIR"
	cat > "$UNIT_DIR/$UNIT.service" <<-EOF
		[Unit]
		Description=Keep the GX Touch display on the Cerbo GX's Venus OS release
		# Builds take a while and a lot of power: only on mains.
		ConditionACPower=true

		[Service]
		Type=oneshot
		ExecStart=$ROOT/scripts/auto-update.sh
		Nice=10
	EOF
	cat > "$UNIT_DIR/$UNIT.timer" <<-EOF
		[Unit]
		Description=Check hourly for GX Touch display updates

		[Timer]
		OnBootSec=10min
		OnUnitActiveSec=1h
		Persistent=true

		[Install]
		WantedBy=timers.target
	EOF
	systemctl --user daemon-reload
	systemctl --user enable --now "$UNIT.timer"
	echo "Installed: runs every hour while you are logged in (log: journalctl --user -u $UNIT)."
	echo "To keep running while logged out: sudo loginctl enable-linger $USER"
	exit 0
	;;
--uninstall)
	systemctl --user disable --now "$UNIT.timer" 2> /dev/null || true
	rm -f "$UNIT_DIR/$UNIT.service" "$UNIT_DIR/$UNIT.timer"
	systemctl --user daemon-reload
	echo "Removed."
	exit 0
	;;
"") ;;
*)
	echo "usage: auto-update.sh [--install | --uninstall]" >&2
	exit 2
	;;
esac

mkdir -p "$STATE"
cd "$ROOT"

# Only what is on main and committed goes to the display: work in progress
# on this computer, or another branch checked out, must not be installed.
branch=$(git branch --show-current)
if [ "$branch" != main ] || [ -n "$(git status --porcelain)" ]; then
	log "skipped: the checkout is on '${branch:-a detached HEAD}'$([ -z "$(git status --porcelain)" ] || echo ' with uncommitted changes'); the display only gets a clean main"
	exit 0
fi

# 1. Follow the newest Venus OS release.
GUI_MK=br2-external/package/venus-gui-v2/venus-gui-v2.mk
FONTS_MK=br2-external/package/venus-ui-fonts/venus-ui-fonts.mk
if scripts/venus-gui-version.sh > "$STATE/venus.log" 2>&1; then
	if ! git diff --quiet -- "$GUI_MK" "$FONTS_MK"; then
		release=$(sed -n 's/^VENUS_GUI_V2_VENUS_RELEASE = //p' "$GUI_MK")
		git commit -q -m "venus-gui-v2: follow Venus OS $release" -- "$GUI_MK" "$FONTS_MK"
		notify "New Venus OS release" "Building the display's GUI for Venus OS $release"
	fi
else
	log "cannot check for a new Venus OS release (offline?):"
	tail -n 3 "$STATE/venus.log"
fi

# 2. Build when the sources changed since the last build.
want=$(scripts/build-id.sh)
have=$(cat build/output/target/etc/gxtouch/build-id 2> /dev/null || true)
if [ "$want" != "$have" ]; then
	if [ "$(cat "$STATE/failed-build" 2> /dev/null)" = "$want" ]; then
		log "build $want failed before; waiting for a source change"
		exit 1
	fi
	log "building $want (last build: ${have:-none})"
	if ! scripts/build.sh > "$STATE/build.log" 2>&1; then
		echo "$want" > "$STATE/failed-build"
		notify "GX Touch build failed" "Build $want failed; see $STATE/build.log"
		tail -n 20 "$STATE/build.log"
		exit 1
	fi
	rm -f "$STATE/failed-build"
fi

# 3. Update the Pi if it is reachable and runs another build.
scripts/update-pi.sh 2>&1 | tee "$STATE/update.log"
case ${PIPESTATUS[0]} in
0)
	grep -q "keeps it" "$STATE/update.log" &&
		notify "GX Touch display updated" "$(grep "keeps it" "$STATE/update.log")"
	;;
2) log "update not possible now (see above)" ;;
3)
	# Once per build: it stays true until the Pi is flashed by cable.
	if [ "$(cat "$STATE/cable-notified" 2> /dev/null)" != "$want" ]; then
		notify "GX Touch display needs a cable flash" "$(tail -n 1 "$STATE/update.log")"
		echo "$want" > "$STATE/cable-notified"
	fi
	;;
*) notify "GX Touch display update failed" "$(tail -n 1 "$STATE/update.log")" ;;
esac

# 4. Publish it for the Pi to fetch by itself (signed with the YubiKey):
# one signing attempt per build, so a missed touch does not ask again every
# hour; while the YubiKey is not plugged in, it waits for it.
if [ "$(cat "$STATE/published" 2> /dev/null)" != "$want" ] &&
	[ "$(cat "$STATE/publish-tried" 2> /dev/null)" != "$want" ]; then
	scripts/publish-update.sh 2>&1 | tee "$STATE/publish.log"
	case ${PIPESTATUS[0]} in
	0) echo "$want" > "$STATE/published" ;;
	2)
		if [ "$(cat "$STATE/publish-notified" 2> /dev/null)" != "$want" ]; then
			notify "GX Touch update not published" "$(tail -n 1 "$STATE/publish.log")"
			echo "$want" > "$STATE/publish-notified"
		fi
		;;
	*)
		echo "$want" > "$STATE/publish-tried"
		notify "GX Touch update not published" \
			"$(tail -n 1 "$STATE/publish.log") To publish it, run scripts/publish-update.sh"
		;;
	esac
fi
exit 0
