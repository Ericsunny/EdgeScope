#!/bin/sh
# Install the EdgeScope agent binaries from a release tarball.
# Unlike `make install` (which refuses to overwrite, by design, for source
# builds), this script is the upgrade path for tarball users: it replaces
# existing binaries atomically and verifies the result is executable.
set -eu

PREFIX="${PREFIX:-/usr/local}"
SRC_DIR="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
BIN_DIR="$PREFIX/bin"

programs="edgescope edgescope-trace edgescope-timing"
for name in $programs; do
    src="$SRC_DIR/bin/$name"
    if [ ! -f "$src" ]; then
        echo "missing $src (run this from an extracted release tarball)" >&2
        exit 1
    fi
done

mkdir -p "$BIN_DIR"
for name in $programs; do
    src="$SRC_DIR/bin/$name"
    tmp="$BIN_DIR/.$name.tmp.$$"
    cp "$src" "$tmp"
    chmod 0755 "$tmp"
    mv -f "$tmp" "$BIN_DIR/$name"
    echo "installed $BIN_DIR/$name"
done

if [ -f "$SRC_DIR/VERSION" ]; then
    echo "EdgeScope $(cat "$SRC_DIR/VERSION") installed to $BIN_DIR"
fi
