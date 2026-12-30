#!/bin/bash
# Tries the way a newer desktop gets installed, with real packages, real
# signatures and a server of its own, and what must be refused.
#
# Changes the system it runs on: root, in a container that is thrown away.
set -euo pipefail
[ "$(id -u)" = 0 ] && [ -n "${THROWAWAY:-}" ] || { echo "Only in a throwaway container: THROWAWAY=1 $0" >&2; exit 2; }

ROOT=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d); srv=
trap '[ -z "$srv" ] || kill $srv 2>/dev/null; rm -rf "$T"' EXIT
bad=0
is() { # what, wanted, got
	if [ "$2" = "$3" ]; then echo "ok    $1"; else echo "FAIL  $1: wanted '$2', got '$3'"; bad=1; fi
}

pack() { # version, mark
	local tree=$T/tree
	rm -rf "$tree"; mkdir -p "$tree"
	rsync -a "$ROOT/distro/config/includes.chroot/" "$tree/"
	mkdir -p "$tree/opt/symbiote/shell-qt"
	cp /bin/true "$tree/opt/symbiote/shell-qt/symbiote-shell-qt"
	echo "$1 (test, 2026-01-01)" > "$tree/etc/symbiote-version"
	echo "# $2" >> "$tree/etc/xdg/labwc/rc.xml"
	echo "# $2" >> "$tree/etc/skel/.config/foot/foot.ini"
	echo "$2" > "$tree/usr/share/symbiote/mark"
	bash "$ROOT/packaging/desktop.sh" "$tree" "$1" "$T/debs" >/dev/null 2>&1
}
pack 2.8 old & wait $!
pack 2.10 new & wait $!
OLD=$T/debs/symbiote-desktop_2.8_amd64.deb NEW=$T/debs/symbiote-desktop_2.10_amd64.deb

ssh-keygen -q -t ed25519 -N '' -f "$T/key"
ssh-keygen -q -t ed25519 -N '' -f "$T/other"
echo "release@symbiote namespaces=\"symbiote-desktop\" $(cat "$T/key.pub")" > "$T/signers"
sign() { ssh-keygen -q -Y sign -f "$1" -n "${3:-symbiote-desktop}" < "$2" 2>/dev/null; }

mkdir "$T/bin" "$T/www"
printf '#!/bin/sh\nwhile [ "${1#--}" != "$1" ]; do shift; done\nexec "$@"\n' > "$T/bin/systemd-inhibit"
# apt, without the internet: "install" is dpkg, and nothing else has news.
cat > "$T/bin/apt" <<'APT'
#!/bin/bash
[[ " $* " = *" install "* ]] || exit 0
echo "pmstatus:symbiote-desktop:50:Installing" >&3
exec dpkg --force-depends --force-confdef --force-confold -i "${@: -1}"
APT
chmod +x "$T/bin/"*
python3 -I -m http.server 8931 --bind 127.0.0.1 --directory "$T/www" >/dev/null 2>&1 & srv=$!
WEB=http://127.0.0.1:8931
for _ in $(seq 50); do curl -fs "$WEB/" >/dev/null && break; sleep 0.1; done

release() { # tag, deb, signature
	local n="symbiote-desktop_${1#v}_amd64.deb"
	rm -rf "$T/www/"*; mkdir "$T/www/d"
	cp "$2" "$T/www/d/$n"; printf '%s\n' "$3" > "$T/www/d/$n.sig"
	jq -n --arg t "$1" --arg n "$n" --arg w "${4:-$WEB/d}" --argjson s "$(stat -c %s "$2")" '{tag_name:$t, assets:[
		{name:$n, browser_download_url:"\($w)/\($n)", size:$s},
		{name:"\($n).sig", browser_download_url:"\($w)/\($n).sig", size:300}]}' > "$T/www/latest"
}
echo "quiet" > "$T/cmdline"
run() {
	env PATH="$T/bin:$PATH" SYMBIOTE_APT=apt SYMBIOTE_UPDATE_DIR="$T/state" SYMBIOTE_CMDLINE="$T/cmdline" \
		SYMBIOTE_RELEASES="$WEB/latest" SYMBIOTE_RELEASE_FILES="$WEB/d/" SYMBIOTE_PROTO="=http" \
		SYMBIOTE_SIGNERS="$T/signers" "$ROOT/distro/config/includes.chroot/usr/local/bin/symbiote-update" "$1" || true
}
said() { sed -n "s/^$1=//p" "$T/state/state"; }
have() { dpkg-query -W -f='${Version}' symbiote-desktop 2>/dev/null; }
refused() { # what, the words expected
	run desktop
	is "$1" failed "$(said state)"
	case "$(said error)" in *"$2"*) ;; *) is "$1, and says why" "$2" "$(said error)" ;; esac
	is "$1, and nothing changed" 2.8 "$(have)"
	is "$1, and nothing is left behind" "" "$(ls -d /var/tmp/symbiote-desktop.* 2>/dev/null || true)"
}

release v2.10 "$NEW" "$(sign "$T/key" "$NEW")"
run check
is "without the package it is only announced" "2.10 no" "$(said release) $(said reachable)"
dpkg --force-depends --force-confnew -i "$OLD" >/dev/null 2>&1 </dev/null
is "the first package is in" 2.8 "$(have)"
is "it is whole" "" "$(dpkg --verify symbiote-desktop)"

run check
is "a newer one is found" "ready 2.10 yes" "$(said state) $(said release) $(said reachable)"

: > "$T/none"; mv "$T/signers" "$T/signers.ok"; cp "$ROOT/distro/config/includes.chroot/usr/share/symbiote/release-signers" "$T/signers"
sed -i '/^[^#]/d' "$T/signers"
run check
is "with no key known it is only announced" no "$(said reachable)"
refused "with no key known" "no newer version"
mv "$T/signers.ok" "$T/signers"

release v2.10 "$NEW" "$(sign "$T/other" "$NEW")"
refused "signed by somebody else" "not signed"
release v2.10 "$NEW" "$(sign "$T/key" "$NEW" file)"
refused "signed for something else" "not signed"
cp "$NEW" "$T/touched"; printf x >> "$T/touched"
release v2.10 "$T/touched" "$(sign "$T/key" "$NEW")"
refused "changed after it was signed" "not signed"
release v2.10 "$NEW" "nothing"
refused "a signature that is not one" "not signed"
release v2.10 "$OLD" "$(sign "$T/key" "$OLD")"
refused "an old one under a new name" "another version"
release v2.10 "$NEW" "$(sign "$T/key" "$NEW")" "http://localhost:8931/d"
refused "files from another place" "no newer version"
release v2.10 "$NEW" "$(sign "$T/key" "$NEW")"; rm "$T/www/d/"*.deb
refused "a file that is not there" "cut short"
release v2.10 "$NEW" "$(sign "$T/key" "$NEW")"; truncate -s 9000 "$T/www/d/"*.deb
refused "half a file" "not signed"
release v2.7 "$OLD" "$(sign "$T/key" "$OLD")"
refused "an older release" "no newer version"
release v2.8 "$OLD" "$(sign "$T/key" "$OLD")"
refused "the same release" "no newer version"
rm "$T/www/latest"
refused "no answer" "could not be asked"
release v2.10 "$NEW" "$(sign "$T/key" "$NEW")"
echo "boot=live" > "$T/cmdline"
refused "the live system" "live system"
echo quiet > "$T/cmdline"

# What somebody changed stays; what they did not is brought up to date.
echo "# mine" >> /etc/xdg/labwc/rc.xml
rm "/etc/skel/.local/share/applications/lstopo.desktop"
run desktop
is "the new one goes in" "done 2.10 yes 100" "$(said state) $(said desktop) $(said restart) $(said percent)"
is "and is there" "2.10 new" "$(have) $(cat /usr/share/symbiote/mark)"
is "the version file is the new one" 2.10 "$(cut -d' ' -f1 /etc/symbiote-version)"
is "what was changed stays" "# mine" "$(tail -n1 /etc/xdg/labwc/rc.xml)"
is "what was not is new" "# new" "$(tail -n1 /etc/skel/.config/foot/foot.ini)"
is "what was deleted stays so" no "$([ -e /etc/skel/.local/share/applications/lstopo.desktop ] && echo yes || echo no)"
is "it is not offered twice" "" "$(said release)"
is "nothing is left behind" "" "$(ls -d /var/tmp/symbiote-desktop.* 2>/dev/null || true)"
run check
is "nothing newer after that" "2.10 no" "$(said release) $(said reachable)"

[ $bad = 0 ] && echo "ALL OK" || { cat "$T/state/log"; exit 1; }
