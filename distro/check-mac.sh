#!/bin/bash
# The two halves of .github/workflows/mac.yml.
set -eu
case "$1" in
make)
	fill() {
		u="$1/Users/ana"
		mkdir -p "$u/Documents/Taxes" "$u/Library/Safari" "$u/Pictures/Photos Library.photoslibrary/originals/0" "$1/Users/Shared" "$1/Applications"
		seq 1 400000 > "$u/Documents/Taxes/long.txt"
		echo hola > "$u/Documents/canción.txt"
		: > "$u/Documents/empty"
		head -c 5000000 /dev/urandom > "$u/Pictures/beach.jpg"
		head -c 300000 /dev/urandom > "$u/Pictures/Photos Library.photoslibrary/originals/0/one.heic"
		ditto --hfsCompression "$u/Documents/Taxes/long.txt" "$u/Documents/squeezed.txt"
		ln -s beach.jpg "$u/Pictures/a link"
		cat > /tmp/marks.plist <<-'X'
			<?xml version="1.0" encoding="UTF-8"?>
			<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
			<plist version="1.0"><dict><key>WebBookmarkType</key><string>WebBookmarkTypeList</string><key>Title</key><string></string><key>Children</key><array>
			<dict><key>WebBookmarkType</key><string>WebBookmarkTypeProxy</string><key>Title</key><string>History</string></dict>
			<dict><key>WebBookmarkType</key><string>WebBookmarkTypeList</string><key>Title</key><string>BookmarksBar</string><key>Children</key><array>
			<dict><key>WebBookmarkType</key><string>WebBookmarkTypeLeaf</string><key>URLString</key><string>https://a.example/</string><key>URIDictionary</key><dict><key>title</key><string>Años &amp; días</string></dict></dict>
			</array></dict></array></dict></plist>
		X
		plutil -convert binary1 -o "$u/Library/Safari/Bookmarks.plist" /tmp/marks.plist
		(cd "$1" && find Users -type f -exec md5 -r {} +) | sed 's/ /  /' | sort > /tmp/sums
		cp /tmp/sums "$1/sums"
		chmod 700 "$u/Documents" "$u/Library" "$u/Pictures"
	}
	mkdir -p disks
	sw_vers
	one() {		# name, and what hdiutil is to be told
		n=$1; shift
		hdiutil create -size 120m -type UDIF -volname "Macintosh HD" "$@" "disks/$n.dmg"
		at=$(hdiutil attach "disks/$n.dmg" | tee /dev/stderr | sed -n 's|.*\(/Volumes/.*\)|\1|p' | tail -1)
		[ "$n" != locked ] || diskutil apfs list
		fill "$at"
		hdiutil detach "$at"
		gzip "disks/$n.dmg"
	}
	one apfs -fs APFS
	one cased -fs "Case-sensitive APFS"
	one hfsplus -fs HFS+J
	# One with a password, as FileVault makes them. There is one volume for each 512 MB.
	hdiutil create -size 1100m -type UDIF -fs APFS -volname Whole disks/locked.dmg
	disk=$(hdiutil attach disks/locked.dmg | awk '/Apple_APFS/ {print $1}' | head -1)
	box=$(diskutil info -plist "$(hdiutil info | awk '/\/Volumes\/Whole/ {print $1}')" | plutil -extract APFSContainerReference raw -)
	echo "$disk in $box"
	diskutil apfs addVolume "$box" APFS "Secret HD" -passphrase "correct horse"
	fill "/Volumes/Secret HD"
	diskutil apfs list "$box"
	hdiutil detach "/dev/$box" -force || diskutil eject "$box"
	gzip disks/locked.dmg
	ls -l disks
	;;
read)
	apt-get update -qq
	apt-get install -y -qq --no-install-recommends libfsapfs-utils libfshfs-utils fuse3 ntfs-3g fdisk file bindfs </dev/null >/dev/null 2>&1
	dpkg -l | awk '/fsapfs|fshfs|fuse/ {print $2, $3}'
	ls -l /usr/bin/*fuse* /dev/fuse
	ldd /usr/bin/fsapfsmount /usr/bin/fshfsmount | grep fuse
	chmod 666 /dev/fuse
	useradd -m somebody
	chmod -R a+r disks
	fsapfsmount -h | head -50
	fshfsmount -h | head -40
	cp distro/check-mac.sh /tmp/it; chmod a+rx /tmp/it
	for f in disks/*.dmg; do
		n=$(basename "$f" .dmg)
		echo "== $n"
		fdisk -l "$f" | tail -3
		from=$(sfdisk -J "$f" | grep -A1 node | sed -n 's/.*"start": *\([0-9]*\).*/\1/p' | head -1)
		dd if="$f" of="/tmp/$n.img" bs=512 skip="${from:-0}" status=none
		chmod a+r "/tmp/$n.img"
		blkid -p "/tmp/$n.img" || file "/tmp/$n.img"
		as() { setpriv --reuid=somebody --regid=somebody --init-groups "$@"; }
		at=/tmp/at-$n
		as mkdir -p "$at"
		case $n in
		hfsplus)
			# Its tool cannot mount anything in Debian: the kernel reads it, and
			# bindfs makes what is in it that of who is sitting here.
			mkdir -p /tmp/raw
			mount -t hfsplus -o ro,loop "/tmp/$n.img" /tmp/raw || { echo "no hfsplus in this kernel: not tried"; continue; }
			bindfs -r --force-user=somebody --force-group=somebody --perms=u+rD /tmp/raw "$at" ;;
		locked)
			set +e
			fsapfsinfo "/tmp/$n.img" | grep "Name\|locked"
			for i in 1 2; do as timeout 30 fsapfsmount -f $i "/tmp/$n.img" "$at" < /dev/null; echo "volume $i said $?"; timeout 5 ls "$at" || true; umount -l "$at" || true; done
			for p in "" "wrong"; do
				echo "-- with the password '$p'"
				timeout -k 2 20 setpriv --reuid=somebody --regid=somebody --init-groups fsapfsmount -v -f all ${p:+-p "$p"} "/tmp/$n.img" "$at" < /dev/null > /tmp/said 2>&1 &
				sleep 6
				timeout 5 ls -la "$at" || true; timeout 5 ls -la "$at"/* || true
				wait || true; head -c 1500 /tmp/said; umount -l "$at" || true
			done
			as timeout 30 fsapfsmount -f 2 -p "correct horse" "/tmp/$n.img" "$at" ;;
		*) as fsapfsmount "/tmp/$n.img" "$at" ;;
		esac
		as timeout 60 bash -c 'ls -la "$0"; r=$(find "$0" -maxdepth 2 -name sums | head -1); [ -n "$r" ] && cd "${r%/*}" && pwd && ls -ln Users/ana && md5sum -c sums && readlink "Users/ana/Pictures/a link"' "$at" || echo "FAILED $n"
	done
	;;
esac
