#!/bin/bash
# A small Flathub on the disk, for the test of the Store: one shared part and
# two programs. shop-repo.sh FOLDER VERSION MEGABYTES
set -euo pipefail
cd "$1"; version=$2; size=$3
out() { flatpak build-export --disable-sandbox repo "$1" "$2" > log 2>&1 || { cat log; exit 1; }; }
part=org.test.Platform
if [ ! -d rt ]; then
    mkdir -p rt/files rt/usr/bin
    head -c 3000000 /dev/urandom > rt/usr/blob
    printf '[Runtime]\nname=%s\nruntime=%s/x86_64/1\nsdk=%s/x86_64/1\n' $part $part $part > rt/metadata
    out rt 1
fi
for name in Notes Player; do
    id=org.test.$name d=$name
    mkdir -p $d/files/bin $d/export/share/applications $d/files/share/app-info/xmls
    printf '#!/bin/sh\n' > $d/files/bin/run; chmod +x $d/files/bin/run
    head -c "${size}000000" /dev/urandom > $d/files/blob
    printf '[Application]\nname=%s\nruntime=%s/x86_64/1\nsdk=%s/x86_64/1\ncommand=run\n[Context]\nshared=network;ipc;\nfilesystems=xdg-download;\n' $id $part $part > $d/metadata
    printf '[Desktop Entry]\nType=Application\nName=%s\nExec=run %%U\nIcon=%s\n' $name $id > $d/export/share/applications/$id.desktop
    printf '<?xml version="1.0"?><components version="0.8"><component type="desktop"><id>%s</id><name>%s</name><summary>One for the test</summary><description><p>Long.</p></description><project_license>MIT</project_license><releases><release version="%s" timestamp="1790000000"/></releases><bundle type="flatpak" runtime="%s/x86_64/1">app/%s/x86_64/stable</bundle></component></components>' \
        $id $name "$version" $part $id | gzip > $d/files/share/app-info/xmls/$id.xml.gz
    out $d stable
done
flatpak build-update-repo repo > log 2>&1 || { cat log; exit 1; }
printf '[Flatpak Repo]\nTitle=Test\nUrl=file://%s/repo\n' "$PWD" > store.flatpakrepo
