#!/bin/sh
# Host checks for XEiJ discovery, import, splitting and validation. No ROMs needed.
set -eu
cd "$(dirname "$0")/../.."
dir=$(mktemp -d "${TMPDIR:-/tmp}/mpx68k-xeijrom.XXXXXX")
trap 'rm -rf "$dir"' EXIT
swiftc -module-cache-path "$dir/modules" \
    "X68000 iOS/UnifiedROM.swift" tests/xeijrom/test_xeijrom.swift \
    -o "$dir/test-xeijrom"
"$dir/test-xeijrom"
