#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
VERSION=$(awk '/^    VERSION / { print $2; exit }' "$ROOT/CMakeLists.txt")
NAME="ALL-Assembly-$VERSION"
OUT=${1:-"$ROOT/dist"}
mkdir -p "$OUT"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT HUP INT TERM
mkdir -p "$TMP/$NAME"

( cd "$ROOT" && tar \
    --exclude='./build' \
    --exclude='./build-*' \
    --exclude='./dist' \
    --exclude='./artifacts' \
    --exclude='*/__pycache__' \
    --exclude='*.pyc' \
    --exclude='./.git' \
    --exclude='*.plist' \
    --exclude='*.o' \
    --exclude='*.a' \
    --exclude='*.so' \
    --exclude='*.out' \
    --exclude='*.elf' \
    --exclude='*.exe' \
    -cf - . ) | ( cd "$TMP/$NAME" && tar -xf - )

(
    cd "$TMP"
    zip -qr "$OUT/$NAME.zip" "$NAME"
    tar -czf "$OUT/$NAME.tar.gz" "$NAME"
)
printf 'Creati:\n%s/%s.zip\n%s/%s.tar.gz\n' "$OUT" "$NAME" "$OUT" "$NAME"
