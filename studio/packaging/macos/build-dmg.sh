#!/usr/bin/env bash
# Builds SouqSound-Studio-macOS.dmg (the app + a link to Applications):
#   build-dmg.sh <SouqSound Studio.app> <version> <out-dir>
# Not notarised yet: the app gets an ad-hoc signature so it runs on Apple Silicon.
set -euo pipefail
APP="$1"; V="$2"; OUT="$3"
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
mkdir -p "$work/SouqSound Studio" "$OUT"
cp -R "$APP" "$work/SouqSound Studio/"
codesign --force --deep --sign - "$work/SouqSound Studio/$(basename "$APP")"
ln -s /Applications "$work/SouqSound Studio/Applications"
hdiutil create -volname "SouqSound Studio $V" -srcfolder "$work/SouqSound Studio" -fs HFS+ \
  -format UDZO -ov "$OUT/SouqSound-Studio-macOS.dmg"
