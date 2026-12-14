#!/bin/bash
set -euo pipefail
bundle=NANKIN.MPX68K-iOS
runtime=com.apple.CoreSimulator.SimRuntime.iOS-27-1
ui="$GITHUB_WORKSPACE/.picker-check"
work="$RUNNER_TEMP/PickerCheck"
app="$work/core/Build/Products/Debug-iphonesimulator/MPX68K.app"
uiArgs=(-project "$ui/Picker.xcodeproj" -scheme Picker -configuration Debug
        -derivedDataPath "$work/ui" -parallel-testing-enabled NO)
buildArgs=(ARCHS=arm64 ONLY_ACTIVE_ARCH=YES CODE_SIGNING_ALLOWED=NO)
case "$1" in
prepare)
    mkdir -p "$work"
    git merge-base --is-ancestor 93495f8a397b515842f6084521f1f2ca10b3ca1d HEAD
    git diff --exit-code 93495f8a397b515842f6084521f1f2ca10b3ca1d HEAD -- . ':!.picker-check' ':!.github/workflows/validate-picker-93495f8.yml'
    xcodebuild -version
    xcrun swiftc --version
    test "$(xcrun --sdk iphonesimulator --show-sdk-version)" = 27.1
    xcrun simctl list runtimes | grep -F "$runtime"
    xcrun simctl list devicetypes | grep -F "iPhone Duo"
    plutil -lint "$ui/Host.plist" "$ui/Picker.xcodeproj/project.pbxproj"
    xcodebuild "${uiArgs[@]}" -destination 'generic/platform=iOS Simulator' \
        -quiet "${buildArgs[@]}" build-for-testing
    # Separate probe for the unrelated host suite's mixed-size, same-URL assertion.
    cat >"$work/Probe.swift" <<'SWIFT'
import Foundation
@main enum Probe {
    static func main() throws {
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: folder) }
        let cached = folder.appendingPathComponent("IPLROM.DAT")
        let broken = folder.appendingPathComponent("XEIJROM.DAT")
        try Data(repeating: 0xA5, count: 0x20000).write(to: cached)
        print("HOST PROBE: split initially ignored:", UnifiedROM.candidate(in: [cached]) == nil)
        var bytes = Data(count: 0x100000)
        bytes[0xF0005] = 0xFF
        bytes[0xF0007] = 0x38
        try bytes.write(to: broken)
        bytes[0xF0002] = 0x20
        try bytes.write(to: cached)
        let reloaded = URL(fileURLWithPath: cached.path)
        print("HOST PROBE: broken name selected:", UnifiedROM.candidate(in: [broken]) == broken,
              "broken usable:", UnifiedROM.isUsableImage(at: broken),
              "same URL usable:", UnifiedROM.isUsableImage(at: cached),
              "fresh URL usable:", UnifiedROM.isUsableImage(at: reloaded))
        print("HOST PROBE: same URL size:", try cached.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? -1,
              "actual:", try Data(contentsOf: cached).count)
    }
}
SWIFT
    if xcrun swiftc "X68000 iOS/UnifiedROM.swift" "$work/Probe.swift" -o "$work/probe"; then
        "$work/probe" || echo "Independent URL diagnostic failed; proceeding to UI checks"
    fi
    ;;
build)
    xcodebuild -project 'MPX68K iOS.xcodeproj' -scheme 'MPX68K iOS' -configuration Debug \
        -destination 'generic/platform=iOS Simulator' -derivedDataPath "$work/core" \
        -quiet "${buildArgs[@]}" build
    test "$(/usr/libexec/PlistBuddy -c 'Print :DTSDKName' "$app/Info.plist")" = iphonesimulator27.1
    test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$app/Info.plist")" = "$bundle"
    ;;
IPLROM|XEIJROM)
    stem=$1
    device=$(xcrun simctl create "Picker-$stem-$$" com.apple.CoreSimulator.SimDeviceType.iPhone-Duo "$runtime")
    cleanup() {
        xcrun simctl terminate "$device" "$bundle" >/dev/null 2>&1 || true
        xcrun simctl shutdown "$device" >/dev/null 2>&1 || true
        xcrun simctl delete "$device" || true
    }
    trap cleanup EXIT
    xcrun simctl boot "$device"
    xcrun simctl bootstatus "$device" -b
    xcrun simctl install "$device" "$app"
    data=$(xcrun simctl get_app_container "$device" "$bundle" data)
    python3 - "$data" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1]) / 'Documents'
assert not any(f.name.upper() in ('IPLROM.DAT','CGROM.DAT','XEIJROM.DAT') for f in p.rglob('*'))
print("CHECK: fresh MPX68K Documents without ROMs")
PY
    saved="$data/Documents/MPX68K/XEIJROM.DAT"
    console="$work/$stem-console.log"
    SIMCTL_CHILD_NSUnbufferedIO=YES xcrun simctl launch --console-pty "$device" "$bundle" >"$console" 2>&1 &
    monitor=$!
    sleep 6
    kill -0 "$monitor"
    test ! -f "$saved"
    if grep -Fq "WinX68k_Reset called:" "$console"; then
        echo "Unexpected emulator reset before picker"
        exit 1
    fi
    xcodebuild "${uiArgs[@]}" -destination "platform=iOS Simulator,id=$device" \
        -only-testing:"PickerUITests/PickerUITests/test$stem" \
        "${buildArgs[@]}" test-without-building >"$work/$stem-ui.log" 2>&1 &
    runner=$!
    # Observe the process before XCUITest teardown can close an application.
    stayed_alive=0
    for tick in {1..360}; do
        if test -s "$saved" && grep -Fq "WinX68k_Reset called:" "$console"; then
            sleep 3
            if kill -0 "$monitor" 2>/dev/null; then
                stayed_alive=1
                echo "CHECK: original MPX68K process alive 3 s after ROM import and reset"
            fi
            break
        fi
        kill -0 "$runner" 2>/dev/null || break
        sleep 1
    done
    rc=0
    wait "$runner" || rc=$?
    if test "$rc" != 0; then
        tail -n 260 "$work/$stem-ui.log"
    else
        grep -E 'UI: |Test Case |TEST SUCCEEDED' "$work/$stem-ui.log" || true
    fi
    grep -F "WinX68k_Reset called:" "$console" || tail -n 15 "$console"
    if test -e "$saved"; then
        src=$(xcrun simctl get_app_container "$device" org.mpxkit.FixtureInbox data)
        python3 - "$src/Documents/$stem.DAT" "$saved" "$stem" <<'PY'
import hashlib, sys, struct
from pathlib import Path
original, saved = map(Path, sys.argv[1:3])
expected = bytearray(1 << 20)
expected[0] = 0x34 if sys.argv[3] == 'IPLROM' else 0x35
expected[0xc0024:0xc002a] = b'SCSIIN'
expected[0xc2000:0xc2004] = b'TEST'
struct.pack_into('>IIH',expected,0xf0000,0x2000,0xff0038,0)
expected[0xf0038:0xf003a] = bytes.fromhex('60fe')
assert original != saved
assert original.read_bytes() == saved.read_bytes() == expected
assert not (saved.parent/'IPLROM.DAT').exists()
assert not (saved.parent/'CGROM.DAT').exists()
print('CHECK: FixtureInbox/' + original.name + ' == MPX68K/XEIJROM.DAT, 1048576 bytes, SHA256 ' + hashlib.sha256(expected).hexdigest())
PY
    fi
    test "$rc" = 0
    test "$stayed_alive" = 1
    test -s "$saved"
    grep -F "UI: PASS $stem.DAT" "$work/$stem-ui.log"
    echo "PASS: fresh install -> system picker -> $stem.DAT -> saved unified bytes -> emulator reset"
    ;;
*) exit 2 ;;
esac
