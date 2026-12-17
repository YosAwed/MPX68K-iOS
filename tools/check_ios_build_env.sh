#!/bin/sh
# Verify the Xcode / iOS SDK can actually build the iPhone Duo code.
#
# An iOS 27.0 SDK builds this project without errors, but the
# UIArrangementViewController / UIHingeInteraction code is compiled out
# behind #if canImport, so a "successful" build silently loses the Duo
# layouts. Fail loudly here instead (see docs/IOS_HANDOFF.md).
#
# Usage: sh tools/check_ios_build_env.sh [iphonesimulator|iphoneos]
# Honours DEVELOPER_DIR the same way xcodebuild does.
set -eu

MIN_SDK="27.1"
sdk="${1:-iphonesimulator}"
case "$sdk" in
    iphonesimulator) name="iOS Simulator" ;;
    iphoneos) name="iOS" ;;
    *) echo "usage: $0 [iphonesimulator|iphoneos]" >&2; exit 2 ;;
esac

if ! command -v xcodebuild >/dev/null 2>&1; then
    echo "error: xcodebuild not found. Install Xcode $MIN_SDK or later." >&2
    exit 1
fi

sdk_version="$(xcrun --sdk "$sdk" --show-sdk-version 2>/dev/null || true)"
if [ -z "$sdk_version" ]; then
    echo "error: no $name SDK found. Install the iOS $MIN_SDK (or later) SDK." >&2
    exit 1
fi

# sort -V orders 27.0 < 27.1 < 27.3 < 28.0.
lowest="$(printf '%s\n%s\n' "$MIN_SDK" "$sdk_version" | sort -V | head -n 1)"
if [ "$lowest" != "$MIN_SDK" ]; then
    echo "error: $name SDK $sdk_version is older than $MIN_SDK." >&2
    echo "       Builds would succeed but silently drop the iPhone Duo code." >&2
    echo "       Use Xcode with the iOS $MIN_SDK SDK or later (set DEVELOPER_DIR if needed)." >&2
    exit 1
fi

echo "iOS build environment OK: $(xcodebuild -version | head -n 1), $name SDK $sdk_version (>= $MIN_SDK)."
