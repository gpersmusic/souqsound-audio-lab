#!/usr/bin/env bash
# Puts the latest plugin build on the server, for the Downloads page. Called by
# deploy-hostinger.sh from the app folder.
#
# The Plugins workflow publishes every build of main as a GitHub release
# "plugins-v<version>", encrypted for this server's key: its public half is
# deploy/plugin-release.pub.pem in the repository, its private half never leaves
# the server (.plugin-release-key.pem next to .env, readable by root only).
# This script downloads the newest release, decrypts it, copies the zips into the
# API's private storage (plugins/releases/<version>/) and sets PLUGIN_VERSION.
# The API hands signed links only to accounts that have the plugins.
set -euo pipefail
REPO="${REPO:-gpersmusic/souqsound-audio-lab}"
KEY_FILE=".plugin-release-key.pem"
COMPOSE=(docker compose -f docker-compose.prod.yml --env-file .env)

if [ ! -f "$KEY_FILE" ]; then
  (umask 077 && openssl genpkey -algorithm X25519 -out "$KEY_FILE")
  echo "Created this server's plugin key."
fi
PUB="$(openssl pkey -in "$KEY_FILE" -pubout | grep -v -- '-----')"
if ! grep -qF "$PUB" deploy/plugin-release.pub.pem 2>/dev/null; then
  echo
  echo "Plugins: the repository does not have this server's key yet. Send this line to Claude:"
  echo
  echo "    PLUGIN-KEY $PUB"
  echo
  exit 0
fi

V="$(curl -fsSL "https://api.github.com/repos/$REPO/releases?per_page=30" | python3 -c '
import json, sys
tags = [r["tag_name"] for r in json.load(sys.stdin) if r["tag_name"].startswith("plugins-v") and not r.get("draft")]
key = lambda t: [int(x) for x in t[len("plugins-v"):].split(".") if x.isdigit()]
print(max(tags, key=key)[len("plugins-v"):] if tags else "")')"
[ -n "$V" ] || { echo "No plugin release yet: nothing to fetch."; exit 0; }

CURRENT="$(grep -E '^PLUGIN_VERSION=' .env | cut -d= -f2- || true)"
if [ "$CURRENT" = "$V" ] && "${COMPOSE[@]}" exec -T api sh -c "ls /data/storage/plugins/releases/$V/ 2>/dev/null | grep -q Windows"; then
  echo "Plugins $V already installed."
  exit 0
fi

echo "Fetching plugins $V"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
base="https://github.com/$REPO/releases/download/plugins-v$V"
curl -fsSL -o "$tmp/release.pub.pem" "$base/release.pub.pem"
curl -fsSL -o "$tmp/SHA256SUMS" "$base/SHA256SUMS"
openssl pkeyutl -derive -inkey "$KEY_FILE" -peerkey "$tmp/release.pub.pem" -out "$tmp/shared.bin" \
  || { echo "This release was not made for this server's key."; exit 1; }
PASS="$(sha256sum "$tmp/shared.bin" | cut -d' ' -f1)"
# installers (.exe, .pkg) since 0.1.0.29, zips before
if grep -q 'Windows.exe.enc' "$tmp/SHA256SUMS"; then FILES="Windows.exe macOS.pkg"; else FILES="Windows.zip macOS.zip"; fi
for SUFFIX in $FILES; do
  F="SouqSound-Plugins-$V-$SUFFIX"
  curl -fsSL -o "$tmp/$F.enc" "$base/$F.enc"
  (cd "$tmp" && grep " $F.enc\$" SHA256SUMS | sha256sum -c --quiet -)
  openssl enc -d -aes-256-cbc -pbkdf2 -iter 200000 -pass "pass:$PASS" -in "$tmp/$F.enc" -out "$tmp/$F" \
    || { echo "Could not decrypt $F (made for another key?)."; exit 1; }
  [ -s "$tmp/$F" ] || { echo "$F is empty."; exit 1; }
  "${COMPOSE[@]}" exec -T api mkdir -p "/data/storage/plugins/releases/$V"
  "${COMPOSE[@]}" cp "$tmp/$F" "api:/data/storage/plugins/releases/$V/$F"
done

if grep -qE '^PLUGIN_VERSION=' .env; then sed -i "s/^PLUGIN_VERSION=.*/PLUGIN_VERSION=$V/" .env; else echo "PLUGIN_VERSION=$V" >> .env; fi
"${COMPOSE[@]}" up -d api
echo "Plugins $V are on the Downloads page."
