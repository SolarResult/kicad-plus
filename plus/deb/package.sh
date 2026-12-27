#!/usr/bin/env bash
# Runs in the container: package.sh BUILD STAGE LIBS PREFIX VERSION OUT
set -euo pipefail
BUILD="$1" STAGE="$2" LIBS="$3" PREFIX="$4" VERSION="$5" OUT="$6"
R="$STAGE/root"; D="$R$PREFIX"
rm -rf "$STAGE"; mkdir -p "$R/DEBIAN" "$STAGE/debian" "$R/usr/bin" "$R/usr/share/applications" "$R/usr/share/mime/packages" \
    "$R/usr/share/doc/kicad-plus"

DESTDIR="$R" cmake --install "$BUILD" --strip > "$STAGE/install.log"
cp -a "$LIBS/share/." "$D/share/"
# Headers and static libraries are of no use to users
rm -rf "$D/include"; find "$D/lib" -name '*.a' -delete

# Nothing may clash with Debian's own kicad package: other command, file and menu names
ln -s "$PREFIX/bin/kicad" "$R/usr/bin/kicad-plus"
ln -s "$PREFIX/bin/kicad-cli" "$R/usr/bin/kicad-plus-cli"
for f in "$D"/share/applications/*.desktop; do
    i="$(sed -n 's/^Icon=//p' "$f")"
    # Translated names would hide the new one. No MimeType: a normal KiCad keeps its files
    sed -E "/^(Name\[|MimeType=)/d; s|^Exec=([a-z_0-9-]+)|Exec=$PREFIX/bin/\1|; s|^Name=(KiCad )?(.*)|Name=KiCad Plus \2|
            s|^Name=KiCad Plus KiCad$|Name=KiCad Plus|; s|^Icon=.*|Icon=$PREFIX/share/icons/hicolor/scalable/apps/$i.svg|" \
        "$f" > "$R/usr/share/applications/kicad-plus-$(basename "$f")"
    [ -f "$D/share/icons/hicolor/scalable/apps/$i.svg" ]
done
rm -rf "$D/share/applications" "$D/share/mime" "$D/share/metainfo"
rmdir "$R/usr/share/mime/packages" "$R/usr/share/mime"

cat > "$R/usr/share/doc/kicad-plus/copyright" <<EOF
KiCad Plus is a modified version of KiCad (https://www.kicad.org).
Copyright The KiCad Developers, and SolarResult for the changes.
License: GPL-3+. On Debian systems: /usr/share/common-licenses/GPL-3.
Symbol, footprint and template libraries: CC-BY-SA 4.0 with the KiCad library exception.
EOF

# Dependencies from the libraries that are really linked; the build fails if one is unknown
cd "$STAGE"
printf 'Source: kicad-plus\nMaintainer: SolarResult\n\nPackage: kicad-plus\nArchitecture: amd64\n' > debian/control
mapfile -t elf < <(find "$D/bin" "$D/lib" -type f \( -name '*.so*' -o -name '*.kiface' -o -perm -u+x \) \
    -exec sh -c 'head -c4 "$1" | grep -q ELF && echo "$1"' _ {} \;)
deps="$(dpkg-shlibdeps -O -l"$D/lib" "${elf[@]/#/-e}" 2> shlibdeps.log | sed -n 's/^shlibs:Depends=//p')"
[ -n "$deps" ]

cat > "$R/DEBIAN/control" <<EOF
Package: kicad-plus
Version: $VERSION
Architecture: amd64
Maintainer: SolarResult <noreply@solarresult.nl>
Section: electronics
Priority: optional
Installed-Size: $(du -sk --exclude=DEBIAN "$R" | cut -f1)
Depends: $deps
Recommends: pkexec
Description: KiCad with Eagle-like tools for board layout
 A separate KiCad next to the normal one, with its own settings. Adds the
 tools Ripup, Change and Show, a grid lock and more ways to route tracks.
 3D models are not included.
EOF
find "$R" -type d -exec chmod 755 {} +
find "$R" -type f -exec chmod u=rwX,go=rX {} +
dpkg-deb --root-owner-group -Zxz -z6 --threads-max="$(nproc)" --build "$R" "$OUT/kicad-plus_${VERSION}_amd64.deb"
cd "$OUT" && sha256sum "kicad-plus_${VERSION}_amd64.deb" > "kicad-plus_${VERSION}_amd64.deb.sha256"
