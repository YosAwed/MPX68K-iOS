#!/bin/sh
# Create a signed Release archive for inspection. No upload or portal changes.
# Usage: sh tools/release/archive_ios.sh 1
set -eu
cd "$(dirname "$0")/../.."

if [ "$#" -ne 1 ]; then
    echo "usage: $0 <build number>" >&2
    exit 2
fi
case "$1" in
    ''|0*|*[!0-9]*|?????*) echo "error: use a build number from 1 to 9999" >&2; exit 2 ;;
esac
archive="$PWD/build/MPX68K-iOS-$1.xcarchive"
if [ -e "$archive" ] || [ -L "$archive" ]; then
    echo "error: archive already exists: $archive" >&2
    exit 1
fi

if [ -z "${DEVELOPER_DIR:-}" ] && [ -d /Applications/Xcode.app/Contents/Developer ]; then
    export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
fi
sh tools/check_ios_build_env.sh iphoneos
plutil -lint 'X68000 iOS/PrivacyInfo.xcprivacy' 'X68000 iOS/Info.plist' \
    tools/release/TestFlightInternalOnly.plist tools/release/TestFlightExternalExport.plist

xcodebuild -project 'MPX68K iOS.xcodeproj' -scheme 'MPX68K iOS' \
    -configuration Release -destination 'generic/platform=iOS' \
    -archivePath "$archive" CURRENT_PROJECT_VERSION="$1" archive

app="$archive/Products/Applications/MPX68K.app"
codesign --verify --strict "$app"
for resource in PrivacyInfo.xcprivacy LICENSE ATTRIBUTION.md THIRD_PARTY_NOTICES.txt kero_src.txt COPYING.NEWLIB.txt readme.txt MODIFICATIONS.md COPYING.LESSER.txt; do
    if [ ! -s "$app/$resource" ]; then
        echo "error: missing archive resource: $resource" >&2
        exit 1
    fi
done
if [ -e "$app/GPL-2.0.txt" ]; then
    echo "error: unexpected GPL-2.0.txt in archive" >&2
    exit 1
fi
plutil -lint "$app/PrivacyInfo.xcprivacy"
# The bundled disks must be the committed ones, and nothing else may slip in.
for disk in tools/tankduel/tankduel.xdf tools/bundled-disks/harborraid.xdf tools/bundled-disks/miditest.xdf; do
    committed=$(git rev-parse --verify "HEAD:$disk")
    if [ "$(git hash-object --no-filters "$app/$(basename "$disk")")" != "$committed" ]; then
        echo "error: bundled disk is missing or differs: $disk" >&2
        exit 1
    fi
done
media=$(find "$app" \( -iname '*.rom' -o -iname '*.bin' -o -iname '*.dat' \
    -o -iname '*.dim' -o -iname '*.xdf' -o -iname '*.2hd' -o -iname '*.d88' \
    -o -iname '*.hdm' -o -iname '*.hdf' -o -iname '*.hds' \) \
    ! -path "$app/tankduel.xdf" ! -path "$app/harborraid.xdf" ! -path "$app/miditest.xdf" -print)
if [ -n "$media" ]; then
    printf 'error: unexpected ROM or disk image candidates in archive:\n%s\n' "$media" >&2
    exit 1
fi

echo "Archive ready for validation: $archive"
for key in CFBundleIdentifier CFBundleShortVersionString CFBundleVersion DTSDKName; do
    printf '%s: ' "$key"
    plutil -extract "$key" raw -o - "$app/Info.plist"
done
