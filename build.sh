#!/usr/bin/env bash
# Builds the Symbiote OS ISO. Runs INSIDE the build container (see Makefile).
set -euo pipefail

SRC="${SYMBIOTE_SRC:-/build}"   # bind mount from the host: source in, ISO out
WORK="${SYMBIOTE_WORK:-/work}"  # container-local filesystem: everything else

step() { printf '\n\033[1;32m==>\033[0m %s\n' "$1"; }

# Why we copy instead of building in place:
# on macOS the repo reaches the container through virtiofs, which does not
# provide the POSIX semantics this build needs — npm ci cannot rmdir a populated
# node_modules, and debootstrap cannot create device nodes or set ownership
# inside the chroot. Both fail in confusing ways. So the build happens on the
# container's own overlay filesystem and only the finished ISO is copied back.
if [ ! -d "$SRC" ]; then
	echo "E: $SRC not found — this script runs inside the build container (use 'make iso')" >&2
	exit 1
fi

# A build killed part-way leaves $WORK/distro/chroot behind with live bind
# mounts inside it, and the next run dies on "Directory not empty" without
# saying why. Detach and clear before anything else touches it.
for m in $(awk '{print $2}' /proc/mounts | grep "^$WORK/distro/" | sort -r); do
	umount -lf "$m" 2>/dev/null || true
done

step "Copying source into the container filesystem"
mkdir -p "$WORK"

# /work is a named docker volume, so package downloads survive between runs.
# Without this every iteration re-fetches the whole Debian base — about 10
# minutes of pure download before it can even reach the part that failed.
CACHE_KEEP="$WORK/.cache-keep"
if [ -d "$WORK/distro/cache" ]; then
	echo "I: preserving live-build package cache"
	rm -rf "$CACHE_KEEP"
	mv "$WORK/distro/cache" "$CACHE_KEEP"
fi
rm -rf "$WORK/shell-qt" "$WORK/build-qt" "$WORK/distro"

# node_modules and dist are host-built and must not come along.
rsync -a --exclude build "$SRC/shell-qt/" "$WORK/shell-qt/"
rsync -a --exclude '.build' --exclude chroot --exclude binary --exclude cache \
	--exclude '*.iso' "$SRC/distro/" "$WORK/distro/"

if [ -d "$CACHE_KEEP" ]; then
	mv "$CACHE_KEEP" "$WORK/distro/cache"
	echo "I: restored $(du -sh "$WORK/distro/cache" | cut -f1) of cached packages"
fi
df -h "$WORK" | tail -1

# The Electron shell is no longer built.
#
# It was kept as a fallback while the Qt port proved itself, and it has now
# been proven — on the reporter's own laptop, with real windows, a real radio
# and a real battery. Keeping it cost more than it was worth:
#
#   - electron-builder downloads the Electron binary from GitHub on every
#     build, so an image with no network dependency of its own could not be
#     built without one. That is what finally broke: a failed download, in a
#     component nothing runs.
#   - It was most of the build's wall-clock time and a couple of hundred
#     megabytes of an image already close to the 2 GB single-file limit.
#   - It was the thing being measured when the desktop was found holding a
#     whole CPU core at idle.
#
# The source stays in shell/ rather than being deleted: it is the reference for
# what the Qt port had to reproduce, and it costs nothing in the image. If it
# is ever wanted again, this is the step that built it — see the git history.

step "Building the Qt shell"
# The only shell in the image.
cmake -S "$WORK/shell-qt" -B "$WORK/build-qt" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$WORK/build-qt"

QT_STAGE="$WORK/distro/config/includes.chroot/opt/symbiote/shell-qt"
rm -rf "$QT_STAGE"
mkdir -p "$QT_STAGE"
cp "$WORK/build-qt/symbiote-shell-qt" "$WORK/build-qt/symbiote-pdf.so" "$QT_STAGE/"
chmod +x "$QT_STAGE/symbiote-shell-qt"
echo "I: qt shell $(du -h "$QT_STAGE/symbiote-shell-qt" | cut -f1)"

# Stamp the image with the version it is.
#
# Nothing in the running system said which image it was. The About page had
# "Symbiote Shell (Qt) 0.2" typed into the QML by hand -- still reading 0.2 in
# the release that shipped as 2.2 -- and no row for the OS at all, so the one
# place a person looks could not tell them what they had booted and a bug
# report could not name the image it came from.
#
# VERSION at the root of the repository is the single place a human edits. The
# commit and the date go in beside it, because "2.2" is what somebody chose and
# the commit is what actually got built; when those two disagree the commit is
# the one that answers the question.
VER="$(tr -d ' \n' < "$SRC/VERSION" 2>/dev/null || true)"
if [ -z "$VER" ]; then
	echo "E: VERSION is missing or empty -- the image would not know what it is" >&2
	exit 1
fi
# The commit comes in from the caller, because git inside the container is
# looking at a bind mount owned by another uid and refuses it as "dubious
# ownership" -- which would silently stamp every locally built image "unknown".
COMMIT="${SYMBIOTE_COMMIT:-$(git -C "$SRC" rev-parse --short HEAD 2>/dev/null || echo unknown)}"
mkdir -p "$WORK/distro/config/includes.chroot/etc"
printf '%s (%s, %s)\n' "$VER" "$COMMIT" "$(date -u +%Y-%m-%d)" \
	> "$WORK/distro/config/includes.chroot/etc/symbiote-version"
echo "I: image stamped $(cat "$WORK/distro/config/includes.chroot/etc/symbiote-version")"
# The installer names the version too. It said 1.0 through every release up to
# 2.3, for the reason above: it was typed in by hand.
DESC="$WORK/distro/config/includes.chroot/etc/calamares/branding/symbiote/branding.desc"
sed -i "s/@VERSION@/$VER/g" "$DESC"
if ! grep -q "versionedName:.*$VER" "$DESC"; then
	echo "E: could not stamp the version into $DESC" >&2
	exit 1
fi

step "Packing the desktop"
# What is ours, as one package. The image installs it over the same files, and
# an installed system is brought to a newer version with a newer one.
DEB_DIR="$WORK/distro/config/includes.chroot/var/cache/symbiote"
rm -rf "$DEB_DIR" "$WORK/deb"
bash "$SRC/packaging/desktop.sh" "$WORK/distro/config/includes.chroot" "$VER" "$WORK/deb"
mkdir -p "$DEB_DIR"
cp "$WORK/deb/"symbiote-desktop_*.deb "$DEB_DIR/"

step "Configuring live-build"
cd "$WORK/distro"
chmod +x auto/config
./auto/config

step "Building the ISO (this is the long part)"
# Larger blocks compress better: about 6% off a sample of the image, against
# the default of 128K. Larger still saves little more, and makes every small
# read from a USB stick unpack more than it needs.
export MKSQUASHFS_OPTIONS="${MKSQUASHFS_OPTIONS:-} -b 512K"
lb build

step "Copying the ISO back to the host"
mkdir -p "$SRC/distro"
ISO="$(find "$WORK/distro" -maxdepth 1 -name '*.iso' -print -quit)"
if [ -z "$ISO" ]; then
	echo "E: live-build produced no ISO" >&2
	exit 1
fi
cp "$ISO" "$WORK/deb/"symbiote-desktop_*.deb "$SRC/distro/"
ls -lh "$SRC/distro/$(basename "$ISO")"

step "Done"
