#!/bin/bash
# The S20 installer for macOS: one .pkg putting the VST3, the AU and the standalone app in place.
# usage: make-pkg-mac-s20.sh <folder with "The S20.vst3", "The S20.component" and "The S20.app"> <version> <output.pkg>
set -euo pipefail
src="$1"; ver="$2"; out="$3"; work="$(mktemp -d)"; id=com.thesnakedevice.omega.s20
mkdir -p "$work/vst3/Library/Audio/Plug-Ins/VST3" "$work/au/Library/Audio/Plug-Ins/Components" "$work/app/Applications"
cp -R "$src/The S20.vst3" "$work/vst3/Library/Audio/Plug-Ins/VST3/"
cp -R "$src/The S20.component" "$work/au/Library/Audio/Plug-Ins/Components/"
cp -R "$src/The S20.app" "$work/app/Applications/"
# ad-hoc signature (no paid Apple developer ID): macOS asks once, right-click > Open on the installer
for b in "$work"/*/Library/Audio/Plug-Ins/*/* "$work"/app/Applications/*.app; do codesign --force --deep -s - "$b"; done
for part in vst3 au app; do
  # keep the bundles where they're installed even if a copy exists elsewhere
  pkgbuild --analyze --root "$work/$part" "$work/$part.plist"
  /usr/libexec/PlistBuddy -c "Set :0:BundleIsRelocatable false" "$work/$part.plist" 2>/dev/null || true
  i=1; while /usr/libexec/PlistBuddy -c "Set :$i:BundleIsRelocatable false" "$work/$part.plist" 2>/dev/null; do i=$((i + 1)); done
  pkgbuild --root "$work/$part" --component-plist "$work/$part.plist" --identifier "$id.$part" --version "$ver" --install-location / "$work/$part.pkg"
done
cat > "$work/dist.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>The S20 $ver</title>
  <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
  <choices-outline><line choice="vst3"/><line choice="au"/><line choice="app"/></choices-outline>
  <choice id="vst3" title="VST3 plugin" description="The S20 for VST3 hosts"><pkg-ref id="$id.vst3"/></choice>
  <choice id="au" title="Audio Unit plugin" description="For Logic, GarageBand and other AU hosts"><pkg-ref id="$id.au"/></choice>
  <choice id="app" title="Standalone app" description="The S20 in Applications"><pkg-ref id="$id.app"/></choice>
  <pkg-ref id="$id.vst3">vst3.pkg</pkg-ref>
  <pkg-ref id="$id.au">au.pkg</pkg-ref>
  <pkg-ref id="$id.app">app.pkg</pkg-ref>
</installer-gui-script>
XML
productbuild --distribution "$work/dist.xml" --package-path "$work" "$out"
echo "made $out"
