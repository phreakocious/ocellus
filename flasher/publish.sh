#!/usr/bin/env bash
# Build the Waveshare board firmware, stage its four flash parts, and
# publish the web flasher to https://nullphase.net/oc/flash/ PLUS the config page
# to https://nullphase.net/oc/ (served as that directory's index -- it is
# ../config.html, self-contained: the QR encoder lib is vendored inline, so the
# one file is the whole deploy).
#
# The firmware is generic across all units -- per-unit tailoring is the Web
# Serial config (nullphase.net/oc/), not a reflash -- so this one image serves every
# unit. User flow: open the URL in Chrome/Edge/Firefox 151+, click Install, pick the port.
#
# Requires: the PlatformIO venv at ~/.platformio, and ssh/scp access to the server.
# `publish.sh --stage` stops before the upload, to test the staged flasher/ locally:
# python3 -m http.server -d flasher 8000, then http://localhost:8000 (Web Serial allows localhost).
set -euo pipefail
cd "$(dirname "$0")"

PIO="$HOME/.platformio/penv/bin"
BUILD="../.pio/build/esp32-s3-touch-128"
BOOT0="$HOME/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
REMOTE="nullphase.net:nullphase/oc/flash/"

# A public image must reproduce from git. Untracked files count: src_dir = . compiles any stray .cpp.
if [ -n "$(git -C .. status --porcelain)" ]; then
  git -C .. status --short
  echo "publish.sh: refusing an uncommitted tree -- commit or stash first" >&2
  exit 1
fi

"$PIO/pio" run -d .. -e esp32-s3-touch-128

# The four parts at their own offsets (manifest.json holds them: the Arduino-ESP32 defaults), NOT
# one merged image. esptool merge_bin pads the gaps with 0xFF, and 0x9000-0xDFFF is the nvs
# partition, so the merged image wiped every unit's Web Serial config on each update (found
# 2026-12-07). Writing only the parts leaves NVS, and LittleFS, alone.
cp "$BUILD/bootloader.bin" "$BUILD/partitions.bin" "$BOOT0" "$BUILD/firmware.bin" .
rm -f ocellus.bin                                   # the old merged image, so nothing serves it by mistake
PARTS="$(sed -n 's/.*"path": *"\([^"]*\)".*/\1/p' manifest.json)"
for p in $PARTS; do
  [ -f "$p" ] || { echo "publish.sh: manifest.json names $p, which was not staged" >&2; exit 1; }
  # platformio.ini's -ffile-prefix-map keeps framework __FILE__ paths out; prove it held.
  if grep -qaF "$HOME" "$p"; then
    echo "publish.sh: $p contains $HOME -- refusing to publish a local path" >&2
    exit 1
  fi
done

# Stamp the flasher version with the same `git describe --tags --always --dirty` that
# tools/version_stamp.py bakes into the firmware (catalog `fw` / debug screen), so the
# esp-web-tools dialog and the device it just flashed always agree on identity. Repo
# manifest.json stays "dev"; only the deployed copy is stamped.
# The clean-tree guard above means -dirty never appears here; the flag stays for parity.
VER="$(git -C .. describe --tags --always --dirty)"
MANIFEST="$(mktemp)"; trap 'rm -f "$MANIFEST"' EXIT
sed "s/\"version\": *\"[^\"]*\"/\"version\": \"$VER\"/" manifest.json > "$MANIFEST"

if [ "${1:-}" = "--stage" ]; then
  echo "Staged $VER in flasher/ (served copy keeps manifest version \"dev\"); not published"
  exit 0
fi

scp index.html jelly.js $PARTS "$REMOTE"
rsync -a --delete esp-web-tools "$REMOTE"  # vendored chunks (see index.html); --delete prunes superseded content-hashed files
scp "$MANIFEST" "${REMOTE}manifest.json"                          # stamped, not the repo template
scp ../config.html "nullphase.net:nullphase/oc/index.html"        # config page = /oc/'s index
echo "Published $VER -> https://nullphase.net/oc/flash/ (+ config page at /oc/)"
