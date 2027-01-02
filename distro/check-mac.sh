#!/bin/bash
# The two halves of .github/workflows/mac.yml.
set -eu
case "$1" in
fill)
	u="$2/Users/ana"
	mkdir -p "$u/Documents/Taxes" "$u/Library/Safari" "$u/Pictures" "$2/Users/Shared" "$2/Applications"
	seq 1 400000 > "$u/Documents/Taxes/long.txt"
	echo hola > "$u/Documents/canción.txt"
	: > "$u/Documents/empty"
	head -c 5000000 /dev/urandom > "$u/Pictures/beach.jpg"
	(cd "$2" && find Users -type f -exec md5sum {} +) | sort > "/tmp/sums"
	cp /tmp/sums "$2/sums"
	chown -R 501:20 "$2/Users/ana"
	chmod 700 "$u/Documents" "$u/Library" "$u/Pictures"
	;;
read)
	apt-get update -qq
	apt-get install -y -qq --no-install-recommends libfsapfs-utils libfshfs-utils fuse3 ntfs-3g </dev/null >/dev/null 2>&1
	dpkg -l | awk '/fsapfs|fshfs|fuse/ {print $2, $3}'
	ls -l /usr/bin/*fuse* /dev/fuse
	ldd /usr/bin/fsapfsmount /usr/bin/fshfsmount | grep fuse
	chmod 666 /dev/fuse
	useradd -m somebody
	chmod -R a+r disks
	fsapfsmount -h | head -50
	fshfsmount -h | head -40
	for kind in apfs hfsplus; do
		echo "== $kind"
		it=fsapfsmount; [ $kind = apfs ] || it=fshfsmount
		su somebody -c "mkdir -p /tmp/$kind && $it disks/$kind.img /tmp/$kind; find /tmp/$kind -maxdepth 4 | head -30; ls -ln /tmp/$kind/*/Users/ana /tmp/$kind/Users/ana" || true
		su somebody -c "cd /tmp/$kind; [ -e sums ] || cd \$(dirname \$(find . -maxdepth 3 -name sums | head -1)); pwd; time md5sum -c sums" || true
	done
	;;
esac
