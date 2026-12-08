#!/bin/bash
# Publish the built system for the Pi to fetch and install by itself.
#
#   scripts/publish-update.sh             sign this build with the YubiKey and upload it
#   scripts/publish-update.sh --new-key   create the signing key on a YubiKey
#   scripts/publish-update.sh --dir DIR   sign, but write the files to DIR instead
#   scripts/publish-update.sh --setup-repo  create the public GitHub project
#                                         for the updates (once)
#   scripts/publish-update.sh --use-own-project  publish to your own GitHub
#                                         project and trust only your keys
#   scripts/publish-update.sh --status    key=value lines: key, YubiKey,
#                                         GitHub project, latest release, ...
#   options: --key FILE  signing key (default ~/.ssh/id_ed25519_sk_rk_gxtouch-update,
#                        the name ssh-keygen -K gives it when getting it back)
#
# Uploads a release of the GitHub project in
# br2-external/package/gxtouch-system/files/updates-repo with the compressed system
# (rootfs.ext4.zst) and its description (update.txt: build, commit time,
# SHA256, boot partition hash) signed with the YubiKey (update.txt.sig). The
# Pi checks daily (gxtouch-update --fetch) and installs a newer build whose
# signature matches a key built into its system
# (br2-external/package/gxtouch-system/files/update-signers), with the same
# trial and rollback as update-pi.sh. Signing needs the YubiKey and your
# fingerprint, so an update the Pi accepts cannot come from anyone else, even
# with access to the GitHub account.
#
# Run in a terminal, it waits for the YubiKey to be plugged in, offers to get
# the key file back from it and to log in to GitHub, and offers to try signing
# and uploading again when they fail. An upload that broke off is removed and
# done again on the next try (the display only fetches finished releases).
#
# Exit status: 0 published or published before, 1 failed, 2 not possible now
# (build not of a clean main; without a terminal also: no YubiKey, key or
# GitHub login).

set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
IMAGES=$ROOT/build/output/images
TARGET=$ROOT/build/output/target
SIGNERS_SRC=$ROOT/br2-external/package/gxtouch-system/files/update-signers
SIGNERS=$TARGET/usr/lib/gxtouch/update-signers
# The project the display fetches from; --use-own-project changes it.
UPDATES_REPO=$ROOT/br2-external/package/gxtouch-system/files/updates-repo
REPO=$(sed -n '/^[^#]/{p;q}' "$UPDATES_REPO")
NS=gxtouch-update
key=$HOME/.ssh/id_ed25519_sk_rk_$NS
mode=publish
dir=

die() { echo "publish-update.sh: $1" >&2; exit "${2:-1}"; }
notify() { command -v notify-send > /dev/null && notify-send -a "GX Touch" "$1" "$2" 2> /dev/null || true; }
yubikey_present() { grep -qx 1050 /sys/bus/usb/devices/*/idVendor 2> /dev/null; }
interactive() { [ -t 0 ] && [ -t 2 ]; }
# ask QUESTION [no]: true unless answered no (with "no": only if answered
# yes); false without a terminal.
ask() {
	local answer
	interactive || return 1
	if [ "${2:-}" = no ]; then
		read -r -p "$1 [y/N] " answer || return 1
		case $answer in [yY]*) return 0 ;; *) return 1 ;; esac
	fi
	read -r -p "$1 [Y/n] " answer || return 1
	case $answer in [nN]*) return 1 ;; esac
}
# need_yubikey PURPOSE: wait for a YubiKey to be plugged in, or without a
# terminal exit with status 2.
need_yubikey() {
	yubikey_present && return 0
	interactive || die "plug in your YubiKey to $1" 2
	echo "Plug in your YubiKey to $1 (waiting for it; Ctrl-C to stop)."
	notify "Plug in your YubiKey" "To $1"
	until yubikey_present; do sleep 1; done
	sleep 1 # it starts up before it answers
	echo "YubiKey found."
}

while [ $# -gt 0 ]; do
	case $1 in
	--new-key) mode=new-key ;;
	--setup-repo) mode=setup-repo ;;
	--use-own-project) mode=use-own-project ;;
	--status) mode=status ;;
	--dir) dir=$2; shift ;;
	--key) key=$2; shift ;;
	*) die "unknown option $1 (see the top of this script)" 2 ;;
	esac
	shift
done

yes_no() { if "$@" > /dev/null 2>&1; then echo yes; else echo no; fi; }
key_listed() { [ -r "$key.pub" ] && [ -r "$1" ] && grep -qF "$(cut -d' ' -f2 "$key.pub")" "$1"; }
github_ok() { command -v gh > /dev/null && gh auth status > /dev/null 2>&1; }
# This computer's YubiKey keys (the usual one, a spare): their base64 parts.
my_keys() { cat "$key.pub" "$HOME"/.ssh/*.pub 2> /dev/null | awk '$1 ~ /^sk-/ { print $2 }' | sort -u; }
# Key lines in update-signers that are not this computer's.
foreign_signers() {
	local mine
	mine=$(my_keys)
	if [ -n "$mine" ]; then
		grep '^[^#]' "$SIGNERS_SRC" | grep -cvF "$mine" || true
	else
		grep -c '^[^#]' "$SIGNERS_SRC" || true
	fi
}

# none, draft (an upload that broke off) or published
release_state() {
	gh release view "$build" --repo "$REPO" --json isDraft \
		--jq 'if .isDraft then "draft" else "published" end' 2> /dev/null || echo none
}
latest_release() { gh release view --repo "$REPO" --json tagName --jq .tagName 2> /dev/null || true; }
# The build's boot partition against the latest release's: same, different,
# or empty (nothing published yet, or no build).
boot_vs_latest() {
	local latest old
	latest=$(latest_release)
	[ -n "$latest" ] && [ -r "$IMAGES/boot-files.sha256" ] || return 0
	old=$(gh release download "$latest" --repo "$REPO" -p update.txt -O - 2> /dev/null | sed -n 's/^boot_hash=//p' || true)
	[ -n "$old" ] || return 0
	if [ "$old" = "$(cat "$IMAGES/boot-files.sha256")" ]; then echo same; else echo different; fi
}

if [ "$mode" = status ]; then
	echo "repo=$REPO"
	echo "key=$(yes_no test -r "$key")"
	echo "yubikey=$(yes_no yubikey_present)"
	echo "signers_in_sources=$(grep -c '^[^#]' "$SIGNERS_SRC" || true)"
	echo "foreign_signers=$(foreign_signers)"
	echo "key_in_sources=$(yes_no key_listed "$SIGNERS_SRC")"
	echo "key_in_build=$(yes_no key_listed "$SIGNERS")"
	build=$(cat "$IMAGES/build-id" 2> /dev/null || true)
	echo "build=$build"
	if ! github_ok; then
		echo "github=no"
		exit 0
	fi
	echo "github=yes"
	echo "repo_mine=$(yes_no test "${REPO%%/*}" = "$(gh api user --jq .login 2> /dev/null)")"
	echo "repo_exists=$(yes_no gh repo view "$REPO" --json name)"
	echo "latest=$(latest_release)"
	echo "build_published=$(yes_no test -n "$build" -a "$(release_state)" = published)"
	echo "boot_vs_latest=$(boot_vs_latest)"
	exit 0
fi

if [ "$mode" = use-own-project ]; then
	github_ok || die "log in to GitHub first: gh auth login" 2
	own=$(gh api user --jq .login)/gxtouchpi-updates
	sed -i "0,/^[^#]/s|^[^#].*|$own|" "$UPDATES_REPO"
	# The other keys belong to whoever published to the previous project.
	mine=$(my_keys)
	awk -v mine="$mine" 'BEGIN { n = split(mine, k, "\n") }
		/^#/ || /^[[:space:]]*$/ { print; next }
		{ for (i = 1; i <= n; i++) if (k[i] != "" && index($0, k[i])) { print; next } }' \
		"$SIGNERS_SRC" > "$SIGNERS_SRC.new"
	mv "$SIGNERS_SRC.new" "$SIGNERS_SRC"
	cat <<-EOF
		The display will fetch updates from github.com/$own, signed only with your keys
		(${UPDATES_REPO#"$ROOT/"}, ${SIGNERS_SRC#"$ROOT/"}).
		Next: --setup-repo, --new-key if you have no key yet, then commit both files,
		build, and install the build with scripts/update-pi.sh.
	EOF
	exit 0
fi

if [ "$mode" = setup-repo ]; then
	github_ok || die "log in to GitHub first: gh auth login" 2
	if gh repo view "$REPO" --json name > /dev/null 2>&1; then
		echo "github.com/$REPO exists already."
		exit 0
	fi
	[ "${REPO%%/*}" = "$(gh api user --jq .login)" ] ||
		die "github.com/$REPO is not yours to create; for your own project: --use-own-project" 2
	gh repo create "$REPO" --public \
		--description "Signed system updates for the gxtouchpi GX Touch display (installed only if signed with the owner's YubiKey)"
	gh repo edit "$REPO" --enable-issues=false --enable-wiki=false --enable-projects=false
	# Its README carries the notices the licences require of published copies.
	# Committed as the account's GitHub noreply address, never a real email:
	# the project is public.
	login=$(gh api user --jq .login)
	email="$(gh api user --jq .id)+$login@users.noreply.github.com"
	gh api -X PUT "repos/$REPO/contents/README.md" -f message="What this is; licences" \
		-f "author[name]=$login" -f "author[email]=$email" -f "committer[name]=$login" -f "committer[email]=$email" \
		-f content="$(sed "s/{owner}/${REPO%%/*}/g" "$ROOT/scripts/updates-README.md" | base64 -w0)" > /dev/null
	gh api "repos/$REPO/commits" --jq '.[] | .commit.author.email, .commit.committer.email' | grep -qvx "$email" &&
		echo "warning: github.com/$REPO has commits with another email: check them before publishing" >&2
	echo "Created github.com/$REPO."
	exit 0
fi

if [ "$mode" = new-key ]; then
	[ ! -e "$key" ] || die "$key exists already"
	need_yubikey "create the signing key on it"
	echo "Creating the update signing key on your YubiKey: enter its PIN and touch the sensor when asked."
	# resident: ssh-keygen -K gets the key file back from the YubiKey;
	# verify-required: each signature needs your fingerprint (or the PIN).
	ssh-keygen -q -t ed25519-sk -O resident -O verify-required -O application=ssh:$NS \
		-C "$NS $(date +%F)" -N '' -f "$key"
	echo "$NS namespaces=\"$NS\" $(cut -d' ' -f1,2 "$key.pub") $(date +%F)" >> "$SIGNERS_SRC"
	cat <<-EOF
		Created $key and added it to ${SIGNERS_SRC#"$ROOT/"}.
		Next: commit that file, scripts/build.sh, then scripts/update-pi.sh: from
		that build on the Pi accepts updates you sign. If $key is lost, get it
		back from the YubiKey: cd ~/.ssh && ssh-keygen -K
	EOF
	others=$(foreign_signers)
	[ "$others" = 0 ] || echo "update-signers also trusts $others other key(s); to trust only yours: --use-own-project"
	exit 0
fi

image=$IMAGES/rootfs.ext4
[ -r "$image" ] || die "no build in $IMAGES (run scripts/build.sh)" 2
build=$(cat "$IMAGES/build-id" 2> /dev/null) || die "no finished build in $IMAGES (the last build failed? run scripts/build.sh)" 2
cd "$ROOT"
# Only what is on main and committed is published (as in auto-update.sh).
[ "$(git branch --show-current)" = main ] && [ -z "$(git status --porcelain)" ] ||
	die "only a build of a clean main is published (commit your changes, check out main)" 2
[ "$(scripts/build-id.sh)" = "$build" ] ||
	die "the build ($build) is not of these sources ($(scripts/build-id.sh)): run scripts/build.sh" 2
if [ -z "$dir" ] && ! github_ok; then
	ask "Not logged in to GitHub (gh), which uploads the update. Log in now?" && gh auth login && github_ok ||
		die "log in to GitHub first: gh auth login" 2
fi
if [ -z "$dir" ] && [ "$(release_state)" = published ]; then
	echo "Build $build is published already."
	exit 0
fi
# A display only installs a fetched update over the network when its boot
# partition stays the same (gxtouch-update --fetch); otherwise it waits for a
# cable flash. A new kernel can change its device tree there.
if [ -z "$dir" ] && [ "$(boot_vs_latest)" = different ]; then
	echo "Build $build changes the boot partition (firmware, device tree or U-Boot) compared with the"
	echo "published $(latest_release): displays cannot install it over the network, each needs a cable flash."
	ask "Publish it anyway?" no || die "build $build was not published (it needs a cable flash)" 2
fi

if [ ! -r "$key" ]; then
	interactive || die "no signing key $key (--new-key to create one, or get it back from the YubiKey: cd ~/.ssh && ssh-keygen -K)" 2
	echo "The signing key file $key is missing."
	ask "Get it back from your YubiKey (it asks for the YubiKey's PIN)?" ||
		die "no signing key $key (--new-key to create one)" 2
	need_yubikey "get the signing key back from it"
	keys=$(mktemp -d)
	(cd "$keys" && ssh-keygen -K) || true
	if [ -r "$keys/id_ed25519_sk_rk_$NS" ]; then
		mv "$keys/id_ed25519_sk_rk_$NS" "$key"
		mv "$keys/id_ed25519_sk_rk_$NS.pub" "$key.pub"
	fi
	rm -rf "$keys"
	[ -r "$key" ] || die "this YubiKey has no update signing key (--new-key creates one)" 2
	echo "Saved $key."
fi
# A Pi running this build must accept the next update too.
grep -qF "$(cut -d' ' -f2 "$key.pub")" "$SIGNERS" ||
	die "build $build does not accept updates signed with $key: add it with --new-key, then build"
on_yubikey=no
grep -q '^sk-' "$key.pub" && on_yubikey=yes
if [ "$on_yubikey" = yes ] && ! yubikey_present; then
	interactive || die "plug in your YubiKey to sign build $build" 2
	echo "Plug in your YubiKey: it signs the update once the system is compressed."
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
venus=$(sed -n 's/^VENUS_RELEASE=//p' "$TARGET/etc/gxtouch/gui-v2.version")
echo "Compressing the system (about a minute)"
# stdin: zstd skips symbolic links given by name, and rootfs.ext4 is one.
zstd -q -19 -T0 -c < "$image" > "$work/rootfs.ext4.zst"
# zst_sha256: the Pi checks the download before it writes anything.
cat > "$work/update.txt" <<-EOF
	format=1
	build=$build
	time=$(cat "$TARGET/etc/gxtouch/build-time")
	venus=$venus
	size=$(stat -L -c %s "$image")
	sha256=$(sha256sum < "$image" | cut -d' ' -f1)
	zst_sha256=$(sha256sum < "$work/rootfs.ext4.zst" | cut -d' ' -f1)
	boot_hash=$(cat "$IMAGES/boot-files.sha256")
EOF

sign() {
	rm -f "$work/update.txt.sig"
	[ "$on_yubikey" = no ] || need_yubikey "sign build $build"
	echo "Signing build $build: touch your YubiKey's sensor when it blinks"
	notify "Sign the display update" "Touch your YubiKey's sensor to publish build $build"
	ssh-keygen -q -Y sign -f "$key" -n "$NS" "$work/update.txt"
}
until sign; do
	ask "Signing did not work (see above). Try again?" || die "build $build was not signed"
done
ssh-keygen -Y verify -f "$SIGNERS" -I "$NS" -n "$NS" -s "$work/update.txt.sig" < "$work/update.txt" > /dev/null ||
	die "the signature does not check out against build $build's update keys"

if [ -n "$dir" ]; then
	mkdir -p "$dir"
	cp "$work/rootfs.ext4.zst" "$work/update.txt" "$work/update.txt.sig" "$dir/"
	echo "Wrote build $build to $dir."
	exit 0
fi
upload() {
	if [ "$(release_state)" = draft ]; then
		echo "Removing the upload of build $build that broke off before"
		gh release delete "$build" --repo "$REPO" --yes > /dev/null || return 1
	fi
	echo "Uploading build $build"
	gh release create "$build" --repo "$REPO" --latest --title "$build (Venus OS $venus)" \
		--notes "System for the GX Touch display (Venus OS $venus). The display installs it only if update.txt.sig checks out against its update keys. Contains Victron Energy's gui-v2: this code is based on Victron Energy code (licence: /opt/victronenergy/gui-v2/LICENSE.txt in the system). Licences and source code of the other components: see the project's README." \
		"$work/rootfs.ext4.zst" "$work/update.txt" "$work/update.txt.sig" > /dev/null
}
until upload; do
	ask "Uploading did not work (see above). Try again (no new signature needed)?" ||
		die "build $build was not published; run this again to publish it"
done
echo "Published build $build (Venus OS $venus): the Pi installs it within a day while connected to the Cerbo (restarting it, or its Display page's 'Check for a published update now', makes it look sooner)."
