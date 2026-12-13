#!/usr/bin/env bash
# Builds SouqSound-Plugins-macOS.pkg from the plugin bundles in <dist>:
#   build-pkg.sh <dist> <version> <out-dir>
# The installer lets the user choose VST3 and/or AU, and install for all users
# (/Library/Audio/Plug-Ins) or only for themselves (~/Library/Audio/Plug-Ins).
set -euo pipefail
DIST="$1"; V="$2"; OUT="$3"
HERE="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
mkdir -p "$work/vst3" "$work/au" "$work/res" "$OUT"
cp -R "$DIST"/*.vst3 "$work/vst3/"
cp -R "$DIST"/*.component "$work/au/"

for kind in vst3 au; do
  # keep the bundles where we put them, even if a copy exists elsewhere on the Mac
  pkgbuild --analyze --root "$work/$kind" "$work/$kind.plist"
  n="$(plutil -convert json -o - "$work/$kind.plist" | python3 -c 'import json,sys;print(len(json.load(sys.stdin)))')"
  for ((i = 0; i < n; i++)); do
    plutil -replace "$i.BundleIsRelocatable" -bool NO "$work/$kind.plist"
    plutil -replace "$i.BundleOverwriteAction" -string upgrade "$work/$kind.plist"
  done
done
pkgbuild --root "$work/vst3" --component-plist "$work/vst3.plist" --identifier com.souqsound.plugins.vst3 \
  --version "$V" --install-location "/Library/Audio/Plug-Ins/VST3" "$work/vst3.pkg"
pkgbuild --root "$work/au" --component-plist "$work/au.plist" --identifier com.souqsound.plugins.au \
  --version "$V" --install-location "/Library/Audio/Plug-Ins/Components" "$work/au.pkg"

cp "$HERE/welcome.html" "$HERE/conclusion.html" "$work/res/"
sed "s/@VERSION@/$V/g" "$HERE/distribution.xml" > "$work/distribution.xml"
productbuild --distribution "$work/distribution.xml" --resources "$work/res" --package-path "$work" \
  "$OUT/SouqSound-Plugins-macOS.pkg"
ls -la "$OUT"
