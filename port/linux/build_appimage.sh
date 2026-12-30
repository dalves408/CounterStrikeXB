#!/bin/bash
# The Linux player package: CounterStrikeXB-<VER>-x86_64.AppImage (+ .zsync, .sha256). Run as root in WSL or on Linux.
# The game is built inside an Ubuntu 22.04 chroot (glibc 2.35: distros from 2022 on, SteamOS 3) from copies of this folder
# and of the toolkit, both as they stand.
#   VER  1.0.8      OUT  where it goes      JAMMY  the chroot (clang-15, cmake, ninja, patchelf, zsync, glslang, Vulkan
#   headers; SDL3 built in it: SDL3_BUILD)  TU  cs_tu.xbepatch, version 2 (scripts/tu_patch.py make --zlib)
#   APPIMAGETOOL, APPIMAGE_RUNTIME          JOBS  compilers at once
# Not inside: the Vulkan loader and drivers, X11, Wayland, PipeWire (SDL3 opens the system's), and the game's files.
set -e
SRC=$(cd "$(dirname "$0")/../.." && pwd)
VER=${VER:?the version, as 1.0.8}; TU=${TU:?the title update patch, version 2}; OUT=${OUT:-/root/cs/out}
J=${JAMMY:-/root/cs/jammy}; SB=${SDL3_BUILD:-/root/b/SDL3-3.4.20/build}; W=$J/root/cs
TOOL=${APPIMAGETOOL:-/root/tools/appimagetool-x86_64.AppImage}; RT=${APPIMAGE_RUNTIME:-/root/tools/runtime-x86_64}
NAME=CounterStrikeXB-$VER-x86_64.AppImage
[ "$(od -An -tu4 -j4 -N4 "$TU" | tr -d ' ')" = 2 ] || [ -n "$TU_ANY" ] || { echo "$TU is not a version 2 patch"; exit 1; }
mkdir -p "$W/game/tools" "$OUT"
# by content, and dated now: a file changed during the last build has an older date than its object
for d in src installer port; do rsync -rlpc --delete --exclude Output "$SRC/$d/" "$W/game/$d/"; done
rsync -rlpc --delete --exclude .git --exclude /tests --exclude /tools --exclude /build "$SRC/tools/xboxrecomp/" "$W/game/tools/xboxrecomp/"
cp "$SRC/dependencies.json" "$W/game/"
chroot "$J" bash -c "cd /root/cs && CC=clang-15 CXX=clang++-15 cmake -S game/port -B b -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DSDL3_DIR=$SB -DCS_RELEASE=ON -DCS_TEST_BOT=OFF > cfg.log 2>&1 && nice -n 10 cmake --build b -j ${JOBS:-4} > bld.log 2>&1" \
    || { tail -5 "$W/cfg.log"; grep -m20 "error:\|undefined" "$W/bld.log"; exit 1; }

A=$(mktemp -d)/CounterStrikeXB.AppDir; trap 'rm -rf "$(dirname "$A")"' EXIT
S=$A/usr/share/counterstrikexb; D=$A/usr/share/doc/counterstrikexb
mkdir -p "$A/usr/bin" "$A/usr/lib" "$S" "$D" "$A/usr/share/fonts"
cp "$W/b/counterstrikexb" "$A/usr/bin/"; cp -L "$J$SB/libSDL3.so.0" "$A/usr/lib/"; cp "$TU" "$S/cs_tu.xbepatch"
strip --strip-debug "$A/usr/bin/counterstrikexb"; strip --strip-unneeded "$A/usr/lib/libSDL3.so.0"
P=${PATCHELF:-$(command -v patchelf || echo "$J/usr/bin/patchelf")}; "$P" --set-rpath '$ORIGIN/../lib' "$A/usr/bin/counterstrikexb"
cp /usr/share/fonts/truetype/dejavu/DejaVuSans{,-Bold}.ttf "$A/usr/share/fonts/"      # for a system without fonts
cp "$SRC/LICENSE" "$D/"; cp "$SRC/port/LICENSE-MIT.txt" "$D/"; cp "$J${SB%/build}/LICENSE.txt" "$D/SDL3-LICENSE.txt"
[ -f /usr/share/doc/fonts-dejavu-core/copyright ] && cp -L /usr/share/doc/fonts-dejavu-core/copyright "$D/DejaVu-LICENSE.txt"
cat > "$A/AppRun" <<'R'
#!/bin/sh
APPDIR=${APPDIR:-$(dirname "$(readlink -f "$0")")}; export APPDIR
exec "$APPDIR/usr/bin/counterstrikexb" "$@"
R
cat > "$A/counterstrikexb.desktop" <<'R'
[Desktop Entry]
Type=Application
Name=Counter-Strike XB
Comment=Counter-Strike for the Xbox, from your own disc
Exec=AppRun
Icon=counterstrikexb
Terminal=false
Categories=Game;
StartupWMClass=counterstrikexb
R
cp "$SRC/resources/cs.png" "$A/counterstrikexb.png"
chmod 755 "$A/AppRun" "$A/usr/bin/counterstrikexb"
bad=$(for f in "$A/usr/bin/counterstrikexb" "$A/usr/lib/libSDL3.so.0"; do readelf --version-info -W "$f" | grep -o "GLIBC_2\.[0-9]*" | sort -t. -k2 -n -u | tail -1; done | awk -F. '$2 > 35')
[ -z "$bad" ] || { echo "needs a glibc newer than 2.35: $bad"; exit 1; }
need=$(readelf -dW "$A/usr/bin/counterstrikexb" | grep -o 'NEEDED.*\[.*\]' | grep -v -E '(lib(c|m|dl|pthread|stdc\+\+|gcc_s|z|vulkan|SDL3)|ld-linux-x86-64)\.so' || true)
[ -z "$need" ] || { echo "links to a library not every system has: $need"; exit 1; }
command -v zsyncmake > /dev/null || { Z=$(mktemp -d); ln -s "$J/usr/bin/zsyncmake" "$Z/"; PATH=$PATH:$Z; }
cd "$OUT"; rm -f "$NAME" "$NAME.zsync"
ARCH=x86_64 "$TOOL" --appimage-extract-and-run --no-appstream --runtime-file "$RT" \
    -u 'gh-releases-zsync|dalves408|CounterStrikeXB|latest|CounterStrikeXB-*-x86_64.AppImage.zsync' "$A" "$NAME" > "$OUT/tool.log" 2>&1 || { tail "$OUT/tool.log"; exit 1; }
sha256sum "$NAME" > "$NAME.sha256"; ls -la "$NAME"*
