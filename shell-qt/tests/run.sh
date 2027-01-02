#!/bin/bash
# Compile and run the tests of the apps. Those of Files delete things, so they
# are run as nobody, in two folders of their own on two file systems, and never
# as root or in a home.
set -euo pipefail
cd "$(dirname "$0")/.."
moc=$(command -v moc6 || ls /usr/lib/qt6/libexec/moc)
work=$(mktemp -d /var/tmp/symbiote-test.XXXXXX)
other=$(mktemp -d /dev/shm/symbiote-test.XXXXXX)
trap 'rm -rf -- "$work" "$other"' EXIT

# A window's keys rest while a dialog lies over it, and each app has to say that
# its file picker is open: without that, Enter in Save started another scan.
for f in $(grep -rl "FilePicker {" qml); do
    for id in $(grep -o "FilePicker { *id: [a-z]*" "$f" | sed 's/.* //'); do
        grep -q "extra:.*\b$id\.visible" "$f" || { echo "$f: its keys go on working behind $id"; exit 1; }
    done
done

# Names Qt keeps for itself: built in it lets them by, and read from a file the
# whole window is refused.
if grep -rnE "^ *function (print|gc|eval|qsTr|escape|unescape|parseInt|parseFloat|isNaN|isFinite|encodeURI|decodeURI)\(" qml; then
    echo "Qt does not take a function of that name"; exit 1
fi

declare -A parts
all=()
want() {   # name, headers with signals, sources: compiled once, whoever wants them
    local name=$1 h s
    parts[$name]=
    for h in $2; do
        s=$work/moc_$(basename "$h" .h).cpp
        [ -f "$s" ] || "$moc" "src/$h.h" -o "$s"
        parts[$name]+=" $s"
    done
    ! grep -q "\"$name.moc\"" "tests/$name.cpp" || "$moc" "tests/$name.cpp" -o "$work/$name.moc"
    parts[$name]+=" tests/$name.cpp"
    for s in $3; do parts[$name]+=" src/$s.cpp"; done
    for s in ${parts[$name]}; do all+=("$s"); done
}
want files "apps/FileWork" "apps/FileJob apps/FileWork"
want logic "apps/Scan apps/Sums AccountService UpdateService Printers Defaults Authority Sound Hardware daily/Hours daily/Notes daily/Diary daily/Player" \
    "apps/Scan apps/Sums apps/Real AccountService UpdateService Printers Defaults Authority Sound Hardware daily/Hours daily/Notes daily/Diary daily/Ics daily/Player"
want backup "apps/Backup" "apps/Backup"
want shop "apps/Shop" "apps/Shop"
want sheet "" "$(echo office/{Value,Functions,Ole,Sheet{Core,Edit,Read,Ods,Xls,Numbers,Write,Text,Maths,Words,Tables,Statistics,Money,Network},Iwa,Zip})"
want paper "Printers $(echo office/{PaperModel,PaperLayout,Paper,OfficeFile})" \
    "$(echo office/{Paper{Model,Layout,,Pdf,Text,Other,Templates,Docx,Doc,Pages},Ole,Iwa,OfficeFile,Zip}) Printers"
want slides "Printers office/Deck office/OfficeFile" "$(echo office/{Deck{,Model,Shapes,Paint,Themes,Read,Write,Odp,Ppt,Key},Ole,Iwa,OfficeFile,Zip}) Printers"
want older "Printers $(echo office/{PaperModel,PaperLayout,Paper,OfficeFile})" \
    "$(echo office/{Paper{Model,Layout,,Pdf,Text,Other,Templates,Docx,Doc,Pages},Deck{Model,Shapes,Paint,Themes,Read,Write,Odp,Ppt,Key},Value,Functions,Sheet{Core,Edit,Read,Ods,Xls,Numbers,Write,Text,Maths,Words,Tables,Statistics,Money,Network},Ole,Iwa,OfficeFile,Zip}) Printers"
want iwork "Printers $(echo office/{PaperModel,PaperLayout,Paper,OfficeFile})" \
    "$(echo office/{Paper{Model,Layout,,Pdf,Text,Other,Templates,Docx,Doc,Pages},Deck{Model,Shapes,Paint,Themes,Read,Write,Odp,Ppt,Key},Value,Functions,Sheet{Core,Edit,Read,Ods,Xls,Numbers,Write,Text,Maths,Words,Tables,Statistics,Money,Network},Ole,Iwa,OfficeFile,Zip}) Printers"
want reader "daily/Reader Printers" "daily/Reader daily/PageView Printers"
want archive "daily/Archive apps/Folder" "daily/Archive apps/Folder apps/FileJob"
want fonts "daily/Fonts" "daily/Fonts"
want disks "daily/Disks" "daily/Disks"
want movein "daily/MoveIn" "daily/MoveIn daily/Plist apps/FileJob"
want camera "daily/Camera" "daily/Camera"
want scanner "daily/Scanner Printers" "daily/Scanner Printers"
want playing "Playing" "Playing"
want modes "Modes" "Modes"
want fingers "Fingers" "Fingers"
want starter "Starter apps/Desk apps/Folder" "Starter apps/Desk apps/Folder apps/FileJob"
want elsewhere "apps/Elsewhere" "apps/Elsewhere"
want looks "" ""
want machine "Firmware Monitors Inputs" "Firmware Monitors Inputs"
want survive "daily/Survive daily/Fetch daily/Shelf" "daily/Survive daily/Fetch daily/Shelf"
want models "daily/Models" "daily/Models"
want maps "daily/Maps daily/MapView daily/Gps" "daily/Maps daily/MapView daily/Tiles"
names="files logic backup shop sheet paper slides older iwork reader archive fonts disks movein camera scanner playing modes fingers starter elsewhere looks machine survive models maps"

object() { local o=${1//\//_}; echo "$work/${o%.cpp}.o"; }
flags="-std=c++17 -fPIC -g1 -O1 -fsanitize=address,undefined -Wall -Wextra -I. -I$work -Isrc/office $(pkg-config --cflags Qt6Quick Qt6DBus gio-2.0)"
export flags
for s in $(printf '%s\n' "${all[@]}" | sort -u); do echo "$s $(object "$s")"; done \
    | xargs -P"$(nproc)" -L1 bash -c 'g++ $flags -c "$0" -o "$1"'
for name in $names; do
    these=(); for s in ${parts[$name]}; do these+=("$(object "$s")"); done
    g++ -fsanitize=address,undefined "${these[@]}" -o "$work/$name" $(pkg-config --libs Qt6Quick Qt6DBus gio-2.0) -lmpfr -lgmp -lpthread -lz &
done
g++ -shared $flags src/pdf/Poppler.cpp -o "$work/symbiote-pdf.so" $(pkg-config --cflags --libs poppler-qt6 Qt6Gui) &
wait

mkdir "$work/out"
cp tests/older.zip "$work"
as=()
if [ "$(id -u)" = 0 ]; then
    chmod 755 "$work"
    chown nobody "$other"
    as=(setpriv --reuid=65534 --regid=65534 --clear-groups)
fi
go() {   # name, arguments: in a home of its own
    local home=$work/home-$1
    mkdir "$home"
    [ "$(id -u)" != 0 ] || chown nobody "$home"
    local in=()
    # Backup in a home like the one of a session started from a stick, where a
    # file says it is on another disk than its folder. Not everywhere may one
    # mount things; without it the rest is still tried.
    if [ "$name" = backup ] && [ "$(id -u)" = 0 ] && unshare -m mount -t tmpfs none "$home" 2>/dev/null; then
        mkdir "$work/ovl"
        in=(unshare -m bash -ec 'mount -t tmpfs none "$1"; mkdir "$1"/{u,w}; chown nobody "$1/u"
            mount -t overlay none -o "lowerdir=$2,upperdir=$1/u,workdir=$1/w" "$2"; exec "${@:3}"' - "$work/ovl" "$home")
    fi
    # Taking a program out with its data asks the session's bus, and putting one
    # in asks the system's whether this person may: one stands in for both. Disks
    # has made-up drives on it, what is playing made-up players, and the modes a
    # made-up daemon.
    local bus=()
    [[ "$1" != shop && "$1" != disks && "$1" != playing && "$1" != modes && "$1" != fingers ]] || bus=(dbus-run-session -- sh -c 'DBUS_SYSTEM_BUS_ADDRESS=$DBUS_SESSION_BUS_ADDRESS exec "$@"' -)
    "${in[@]}" "${as[@]}" env -i PATH="$PATH" LANG=C.UTF-8 HOME="$home" TMPDIR="$home" QT_QPA_PLATFORM=offscreen SYMBIOTE_PDF_FILE="$work/symbiote-pdf.so" SYMBIOTE_OLDER="$work/older.zip" SYMBIOTE_ESCL="$PWD/tests/escl.py" ${SEED:+SEED="$SEED"} \
        ASAN_OPTIONS=detect_leaks=0 timeout 200 "${bus[@]}" "$work/$1" "${@:2}" > "$work/out/$1" 2>&1
}
pids=()
for name in $names; do
    if [ "$name" = files ]; then go files "$other" & else go "$name" & fi
    pids+=($!)
done
bad=0 i=0
for name in $names; do
    if wait "${pids[$i]}"; then state=passed; else state=FAILED bad=1; fi
    cat "$work/out/$name"
    echo "== $name $state"
    i=$((i + 1))
done
exit $bad
