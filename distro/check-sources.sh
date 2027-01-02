#!/bin/bash
# What the apps download is somebody else's. This asks for it the way they do:
# the lists they read, one whole small file, and that the sums agree.
set -uo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d); trap 'rm -rf -- "$work"' EXIT
bad=0
no() { echo "::error::$*"; bad=1; }
get() { curl -fsSL --compressed --retry 3 --max-time 120 -o "$@"; }

echo "── Survival: the library"
if get "$work/books.xml" "https://library.kiwix.org/catalog/v2/entries?count=-1&lang=eng,spa"; then
	echo "$(grep -c '<entry>' "$work/books.xml") books"
	for name in $(grep -oE '\{s\("[A-Za-z0-9_.-]+"\), s\("[^"]+"\)\}' shell-qt/src/daily/Shelf.cpp | cut -d'"' -f2); do
		grep -q "<name>$name</name>" "$work/books.xml" || no "The library has no $name any more"
	done
	url=$(grep -oE 'https://[^"]*/zimgit-water_en[^"]*\.zim' "$work/books.xml" | head -1)
	if curl -fsSL --proto-redir =https --max-time 60 -o "$work/sum" "$url.sha256" && curl -fsSL --max-time 300 -o "$work/book.zim" "$url"; then
		[ "$(head -c 64 "$work/sum")" = "$(sha256sum < "$work/book.zim" | head -c 64)" ] && echo "$url agrees with its sum" || no "$url does not agree with its sum"
		part=$(curl -sL -o /dev/null -w '%{http_code}' -r 1000-1999 "$url")
		[ "$part" = 206 ] || no "$url cannot go on from the middle: $part"
	else no "$url could not be downloaded"; fi
else no "The list of books could not be downloaded"; fi

echo "── Survival: the pages the guides were read on"
grep -oE '"https://[^"]+"' shell-qt/qml/daily/Guides.qml | tr -d '"' | sort -u | while read -r page; do
	code=$(curl -sL -o /dev/null -m 40 -A "Mozilla/5.0 (X11; Linux x86_64; rv:140.0) Gecko/20100101 Firefox/140.0" -w '%{http_code}' "$page")
	# Some do not answer to programs. That one is gone is another matter.
	case $code in 404 | 410) echo "::warning::$page is gone" ;; 200) ;; *) echo "$code $page" ;; esac
done
exit $bad
