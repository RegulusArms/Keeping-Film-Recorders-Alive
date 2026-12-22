#!/usr/bin/env bash
# Builds everything and packs the release files into dist/. Used by the GitHub workflow and runnable by hand:
#   .github/package.sh
# The file names carry no version: the release they are attached to names it, and dev-latest is replaced each push.
# Needs: i686-w64-mingw32-gcc, i686-w64-mingw32-windres, gcc, make, python3, zip.
set -euo pipefail
cd "$(dirname "$0")/.."
version=$(sed -n 's/^KFRA_VERSION = \(.*\)$/\1/p' lfrprint/Makefile)
[[ -n "$version" ]] || { echo "KFRA_VERSION not found in lfrprint/Makefile" >&2; exit 1; }
echo "== building KFRA $version"

make -C lfrprint
make -C scsilog

echo "== checks"
[[ "$(lfrprint/build/lfrprint-linux version)" == "lfrprint $version" ]] || { echo "version mismatch" >&2; exit 1; }
for f in lfrprint/lfc/KFRA_generic*.lfc; do lfrprint/build/lfrprint-linux lfcinfo "$f" >/dev/null; done
tmp=$(mktemp -d); python3 -I lfrprint/lfc/make_generic_lfc.py --all "$tmp" >/dev/null
for f in "$tmp"/*.lfc; do cmp "$f" "lfrprint/lfc/$(basename "$f")"; done   # committed tables match the generator
cmp <(tr -d '\r' < "$tmp/film.ini") <(tr -d '\r' < lfrprint/lfc/film.ini)
lfrprint/build/lfrprint-linux print testimages/01_gray_steps_11.png --lfc lfrprint/lfc/KFRA_generic.lfc --res 2k \
  --sim "$tmp/sim" --trace "$tmp/trace.txt" >/dev/null 2>&1
python3 -I scsilog/decode_scsilog.py "$tmp/trace.txt" --max-lines 0 | tail -n +2 | grep -q "SCSI commands"
rm -rf "$tmp"

echo "== packing"
rm -rf dist; mkdir -p dist/stage
crlf() { sed 's/$/\r/' "$1" > "$2"; }
s=dist/stage/KFRA
mkdir -p "$s/lfrprint/lfc" "$s/scsilog"
cp lfrprint/build/lfrprint.exe lfrprint/build/lfrgui.exe "$s/lfrprint/"
cp lfrprint/lfc/KFRA_generic*.lfc lfrprint/lfc/film.ini lfrprint/lfc/make_generic_lfc.py "$s/lfrprint/lfc/"
crlf lfrprint/lfc/README.md "$s/lfrprint/lfc/README.txt"
crlf lfrprint/README.md "$s/lfrprint/README.txt"
crlf lfrprint/CALIBRATION.md "$s/lfrprint/CALIBRATION.txt"
crlf lfrprint/FILM-TESTING-PLAN.md "$s/lfrprint/FILM-TESTING-PLAN.txt"
cp scsilog/build/scsilog.dll scsilog/build/scsilog-run.exe scsilog/build/scsilog-appinit.dll scsilog/build/iotest.exe scsilog/decode_scsilog.py "$s/scsilog/"
crlf scsilog/README.md "$s/scsilog/README.txt"
crlf README.md "$s/README.txt"
crlf CHANGELOG.md "$s/CHANGELOG.txt"
cp LICENSE "$s/LICENSE.txt"
(cd dist/stage && zip -qr ../KFRA-WindowsXP.zip KFRA)
mkdir -p dist/stage/testimages && cp testimages/* dist/stage/testimages/
(cd dist/stage && zip -qr ../KFRA-TestImages.zip testimages)
cp lfrprint/build/lfrprint.exe lfrprint/build/lfrgui.exe dist/
(cd dist && sha256sum ./*.zip ./*.exe > SHA256SUMS.txt)
rm -rf dist/stage
ls -la dist
