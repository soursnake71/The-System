#!/bin/bash
# The S20 package for Debian / Ubuntu: the VST3 in /usr/lib/vst3, the standalone app in /usr/bin with a menu entry.
# usage: make-deb-s20.sh <folder with "The S20.vst3" and the "The S20" binary> <version> <icon.png> <output.deb>
set -euo pipefail
src="$1"; ver="$2"; icon="$3"; out="$4"; root="$(mktemp -d)/the-s20"
mkdir -p "$root/DEBIAN" "$root/usr/lib/vst3" "$root/usr/bin" "$root/usr/share/applications" "$root/usr/share/icons/hicolor/512x512/apps"
cp -R "$src/The S20.vst3" "$root/usr/lib/vst3/"
install -m 755 "$src/The S20" "$root/usr/bin/the-s20"
install -m 644 "$icon" "$root/usr/share/icons/hicolor/512x512/apps/the-s20.png"
cat > "$root/usr/share/applications/the-s20.desktop" <<DESK
[Desktop Entry]
Type=Application
Name=The S20
Comment=Akai S20 phrase sampler emulation
Exec=the-s20
Icon=the-s20
Categories=AudioVideo;Audio;Music;
DESK
cat > "$root/DEBIAN/control" <<CTRL
Package: the-s20
Version: $ver
Section: sound
Priority: optional
Architecture: amd64
Maintainer: The Omega System <noreply@github.com>
Depends: libasound2 | libasound2t64, libfreetype6, libfontconfig1, libx11-6, libxext6, libxrandr2, libxinerama1, libxcursor1, libgl1
Description: The S20, an Akai S20 phrase sampler emulation
 VST3 instrument plus a standalone app: the whole S20 (16 banks, sampling from
 the input, edit matrix, sequencer, MIDI, the floppy drive with S-series disk
 images) on its faceplate.
CTRL
find "$root" -type d -exec chmod 755 {} +
dpkg-deb --root-owner-group --build "$root" "$out"
echo "made $out"
