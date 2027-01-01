#!/bin/bash
# Packs what is ours in the image as one Debian package, symbiote-desktop, so
# that an installed system can be brought to a newer version without being
# installed again.
#
#   desktop.sh TREE VERSION OUTDIR
#
# TREE is config/includes.chroot with the shell and the version already in it.
# The image installs this package over the same files; the updater installs a
# newer one. See symbiote-update.
set -euo pipefail

TREE=$1 VER=$2 OUT=$3
[[ $VER =~ ^[0-9]+(\.[0-9]+)+$ ]] || { echo "E: $VER is not a version" >&2; exit 1; }
[ -x "$TREE/opt/symbiote/shell-qt/symbiote-shell-qt" ] || { echo "E: there is no shell in $TREE" >&2; exit 1; }
[ "$(cut -d' ' -f1 "$TREE/etc/symbiote-version")" = "$VER" ] || { echo "E: the tree is not $VER" >&2; exit 1; }

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
PKG=$WORK/pkg
mkdir -p "$PKG/DEBIAN"

# Left out: files that belong to a Debian package, which two packages cannot
# both own, and the installer, which an installed system has no use for.
rsync -a \
	--exclude=/etc/nftables.conf \
	--exclude=/etc/default/earlyoom \
	--exclude=/etc/greetd \
	--exclude=/etc/calamares \
	--exclude=/usr/lib/calamares \
	--exclude=/usr/share/calamares \
	--exclude=/usr/local/bin/symbiote-install \
	"$TREE/" "$PKG/"
chmod -R u=rwX,go=rX "$PKG"
find "$PKG/usr/local/bin" -type f -exec chmod 755 {} +

mkdir -p "$PKG/usr/share/doc/symbiote-desktop"
# The terms it comes under, and what in it is somebody else's.
ROOT=$(cd "$(dirname "$0")/.." && pwd)
{
	cat "$ROOT/LICENSE"
	printf '\n\nLICENSE-MIT\n-----------\n\n'
	cat "$ROOT/LICENSE-MIT"
	printf '\n\nLICENSE-GPL-3.0 is /usr/share/common-licenses/GPL-3 on this system.\n'
} > "$PKG/usr/share/doc/symbiote-desktop/copyright"

# What somebody changed in /etc is theirs, and stays. The version is not a
# setting.
(cd "$PKG" && find etc -type f ! -path etc/symbiote-version -printf '/%p\n' | sort) > "$PKG/DEBIAN/conffiles"

# The libraries the shell was linked with, worked out rather than written down.
mkdir -p "$WORK/debian"
printf 'Source: symbiote-desktop\n\nPackage: symbiote-desktop\nArchitecture: amd64\nDescription: x\n' > "$WORK/debian/control"
shopt -s nullglob
libs=$(cd "$WORK" && dpkg-shlibdeps -O "$PKG/opt/symbiote/shell-qt/symbiote-shell-qt" "$PKG"/opt/symbiote/shell-qt/*.so | sed -n 's/^shlibs:Depends=//p')
[ -n "$libs" ] || { echo "E: the libraries of the shell were not found" >&2; exit 1; }

cat > "$PKG/DEBIAN/control" <<TXT
Package: symbiote-desktop
Version: $VER
Architecture: amd64
Maintainer: Symbiote OS <noreply@github.com>
Section: x11
Priority: optional
Installed-Size: $(du -sk --exclude=DEBIAN "$PKG" | cut -f1)
Depends: $libs, labwc, foot, jq, curl, openssh-client, libmpv2
Homepage: https://github.com/Ian-XG/symbiote-os
Description: Desktop of Symbiote OS
 The shell, its apps, the look of everything around them, and the settings the
 system ships with.
TXT

cat > "$PKG/DEBIAN/postinst" <<'TXT'
#!/bin/sh
set -e
# Not while an image is being built: there is nothing running to be told.
if [ "$1" = configure ] && [ -d /run/systemd/system ]; then
	systemctl daemon-reload || true
	udevadm control --reload || true
fi
TXT
chmod 755 "$PKG/DEBIAN/postinst"

(cd "$PKG" && find . -type f ! -path './DEBIAN/*' -printf '%P\0' | sort -z | xargs -0 md5sum) > "$PKG/DEBIAN/md5sums"

mkdir -p "$OUT"
dpkg-deb --root-owner-group -Zxz --build "$PKG" "$OUT/symbiote-desktop_${VER}_amd64.deb"
