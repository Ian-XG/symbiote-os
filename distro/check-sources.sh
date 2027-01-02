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

echo "── Maps: the map of the world"
if get "$work/builds.json" https://build-metadata.protomaps.dev/builds.json; then
	key=$(python3 -c 'import json,sys; print(max(b["key"] for b in json.load(open(sys.argv[1])) if b.get("version","").startswith("4.") and len(b["key"]) == 16))' "$work/builds.json")
	part=$(curl -sS --max-time 60 -r 0-16383 -o "$work/map" -w '%{http_code} %{size_download}' "https://build.protomaps.com/$key")
	[ "$part" = "206 16384" ] && [ "$(head -c 7 "$work/map")" = PMTiles ] && echo "$key sends pieces" || no "The map $key does not send pieces: $part"
else no "The list of maps could not be downloaded"; fi

echo "── Models: the suggested ones"
# Each with the size that is told before it is downloaded
python3 - shell-qt/src/daily/Models.cpp <<'PY' || no "Some of the suggested models are not as they are told"
import json, re, sys, time, urllib.request
text, bad = open(sys.argv[1]).read(), 0
for name, sizes in re.findall(r'\{"[^"]+", "[^"]+", "([a-z0-9.-]+)", .*?\{(\{.*?\})\}\},\n', text):
    for tag, size in re.findall(r'\{"([^"]+)", "[^"]+", (\d+)\}', sizes):
        for again in range(3):
            try:
                m = json.load(urllib.request.urlopen(f"https://registry.ollama.ai/v2/library/{name}/manifests/{tag}", timeout=30)); break
            except Exception as e: m = None; why = e; time.sleep(3)
        now = sum(l["size"] for l in m["layers"]) + m["config"]["size"] if m else 0
        if abs(now - int(size)) > int(size) * .02: print(f"::warning::{name}:{tag} is {now}, not {size}" if m else f"::error::{name}:{tag}: {why}"); bad |= not m
        else: print(f"{name}:{tag} {now}")
sys.exit(bad)
PY

echo "── Survival: the pages the guides were read on"
grep -oE '"https://[^"]+"' shell-qt/qml/daily/Guides.qml | tr -d '"' | sort -u | while read -r page; do
	code=$(curl -sL -o /dev/null -m 40 -A "Mozilla/5.0 (X11; Linux x86_64; rv:140.0) Gecko/20100101 Firefox/140.0" -w '%{http_code}' "$page")
	# Some do not answer to programs. That one is gone is another matter.
	case $code in 404 | 410) echo "::warning::$page is gone" ;; 200) ;; *) echo "$code $page" ;; esac
done
exit $bad
