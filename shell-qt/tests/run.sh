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
build() {   # name, headers with signals, sources
    local name=$1 all=() h
    for h in $2; do
        "$moc" "src/apps/$h.h" -o "$work/$name-$h.cpp"
        all+=("$work/$name-$h.cpp")
    done
    g++ -std=c++17 -fPIC -g -O1 -fsanitize=address,undefined -Wall -Wextra -I. \
        $(pkg-config --cflags Qt6Core) "tests/$name.cpp" $3 "${all[@]}" \
        -o "$work/$name" $(pkg-config --libs Qt6Core) -lmpfr -lgmp -lpthread
}
build files "FileWork" "src/apps/FileJob.cpp src/apps/FileWork.cpp" & one=$!
build logic "Scan Sums" "src/apps/Scan.cpp src/apps/Sums.cpp src/apps/Real.cpp" & two=$!
wait $one; wait $two
build sheet "" "$(echo src/office/{Value,Functions,Sheet{Core,Edit,Read,Write,Text,Maths,Words,Tables,Statistics,Money,Network},Zip}.cpp) -lz"
mkdir "$work/home"
as=()
if [ "$(id -u)" = 0 ]; then
    chmod 755 "$work"
    chown nobody "$work/home" "$other"
    as=(setpriv --reuid=65534 --regid=65534 --clear-groups)
fi
go() {
    "${as[@]}" env -i PATH="$PATH" LANG=C.UTF-8 HOME="$work/home" TMPDIR="$work/home" \
        ASAN_OPTIONS=detect_leaks=0 timeout 100 "$@"
}
go "$work/logic"
go "$work/files" "$other"
go "$work/sheet"
