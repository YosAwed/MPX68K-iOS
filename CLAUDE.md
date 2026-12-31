# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

MPX68K is a Sharp X68000 computer emulator based on the px68k emulator core. The project bridges low-level C emulation code with modern Swift UI frameworks using SpriteKit.

**This repository (MPX68K-iOS) is the iOS / iPadOS / iPhone Duo version, developed separately from the macOS repository (upstream `YosAwed/MPX68K`).** The macOS target is not built here: `X68000.xcodeproj` and `X68000 macOS/` remain only as the source that `tools/generate_ios_project.py` generates `MPX68K iOS.xcodeproj` from, and as a reference for the shared core. The iOS app lives in `X68000 iOS/` (scheme `MPX68K iOS`). Before working on it, read `docs/IOS_HANDOFF.md` (setup on a new Mac, branch state, next steps, iPhone Duo simulator notes, ROM/disk files to carry over) and `docs/IOS_PORT_PLAN.md` (design history and what was verified). `README.md`, `AGENTS.md` and `ARCHITECTURE.md` describe the same setup; keep them consistent with this file.

## Build Commands

### Building the iOS app
Use an **iOS 27.1 SDK or later** (Xcode 27.1 or later). An older SDK lacks the iPhone Duo arrangement / hinge APIs, so the build stops with "cannot find 'UIArrangementViewController' in scope". Don't put that code behind `#if canImport`: an older SDK would then drop it silently. `xcode-select` may point at an older Xcode, so set `DEVELOPER_DIR`.

```bash
# Check the SDK first: fails loudly on an SDK older than 27.1
sh tools/check_ios_build_env.sh

# Open in Xcode
open "MPX68K iOS.xcodeproj"

# Command-line build (simulator)
DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer xcodebuild -project "MPX68K iOS.xcodeproj" -scheme "MPX68K iOS" -configuration Debug -destination 'generic/platform=iOS Simulator' build
```

### Regenerating the project
Do not edit `MPX68K iOS.xcodeproj` by hand. It is generated, and CI fails if it is out of date:
```bash
python3 tools/generate_ios_project.py
```
- Shared sources (Swift, C, C++) come from the macOS target's source list in `X68000.xcodeproj`. To add or remove one, change that target, then rerun the generator.
- iOS-only sources and resources are listed in `IOS_SOURCES` / `IOS_RESOURCES` in the generator.
- The Musashi MC68000 CPU core (`musashi_adapter.c`, `musashi/m68kcpu.c`, `musashi/m68kops.c`, `musashi/softfloat/softfloat.c`) is compiled directly into the iOS target (`HAVE_MUSASHI`). C68K stays in the repository only as a reference core for host tests and is neither compiled nor linked into the app.

### Running Tests
Host-side unit tests live in `tests/` and run on any platform with a C compiler (no Xcode or ROMs required):
```bash
make -C tests/core
make -C tests/core musashi
make -C tests/mt32
make -C tests/sc55
make -C tests/soundfont
```
The loopback TCP cases in `test_scc_rs232c` fail in sandboxes that forbid listening sockets. Treat that as an environment limit, not a regression.

### CI
`.github/workflows/build.yml` runs the host tests on Linux, checks that the generated project is up to date, and builds the iOS app when the runner has an iOS 27.1+ SDK. Without one, it skips the build with a warning.

### Test boot disks
`tools/*-test/` contain self-booting XDF test disks (`./build.sh`, needs m68k binutils, e.g. `PREFIX=m68k-elf-`), and `tools/tankduel/` is a self-booting two-player sample game for the RS-232C cross cable (needs an m68k GCC as well; see its README). `tools/bundled-disks/` holds HARBOR RAID and MIDITEST, which ship in the app together with `tankduel.xdf` (`X68000 iOS/BundledDisks.swift`); they boot with Halfling68k, so never add Human68k files to them. The built `.xdf` files are committed. They are the only disk images allowed in the repository: `.gitignore` excludes every other ROM and disk image in any letter case.

## Architecture

### Design Pattern
The project keeps a shared core separated from the platform presentation layer:
- **X68000 Shared/**: Business logic and emulation core, shared with the macOS repository
- **X68000 iOS/**: iOS UI (view controllers, virtual pad, keyboard, iPhone Duo panels, RS-232C link)
- **X68000 macOS/**: Kept only as the project-generation source and reference; not built here
- **c68k/**: Reference M68000 CPU core used only by host tests (not linked into the app)

### Core Components
- **GameScene.swift**: Main SpriteKit-based emulation viewport and input handling
- **FileSystem.swift**: Document-based file management and ROM/disk discovery
- **AudioStream.swift**: AVFoundation bridge for C++ audio output
- **X68JoyCard.swift**: Virtual joycard with cross-platform input support
- **px68k/**: Complete X68000 hardware emulation written in C/C++
  - `x68k/`: Hardware components (FDC, SCSI, ADPCM, graphics, CRTC, SCC)
  - `m68000/`: M68000 CPU wrapper using Musashi (`musashi/`, `musashi_adapter.c`; C68K kept as test reference only)
  - `fmgen/`: FM sound synthesis engine (C++)
  - `x11/`: Platform abstraction and main emulation loop

### Language Stack and Interoperability
- **Swift**: UI frameworks, file system, audio bridge, input management
- **C**: Core emulation engine (CPU, hardware peripherals, timing)
- **C++**: FM sound synthesis (fmgen), some emulation components
- **Bridging**: The bridging header (`X68000 Shared/px68k/fmgen/X68000 macOS-Bridging-Header.h`, name inherited from upstream) exposes C APIs to Swift

### Key Frameworks
- **SpriteKit**: Hardware-accelerated rendering and scene management
- **GameplayKit / GameController**: External controller support
- **AVFoundation**: Audio processing and output via AudioStream
- **Network**: RS-232C cross-cable link between devices (`RS232CLink.swift`)
- **UniformTypeIdentifiers**: Custom UTI declarations for X68000 file formats
- The iOS target has no iCloud container entitlement; files from iCloud Drive arrive through the document picker, which `FileSystem.swift` allows

### Document Architecture
- **File Format Support**: .dim, .xdf, .2hd, .d88 (floppy), .hdf, .hdm, .hds (hard disk)
- **ROMs and disks**: Live in the app's `Documents/MPX68K` folder on the device (see README "Set up ROMs and disk images"). They are never committed.
- **ROM Loading**: Multi-path search for CGROM.DAT/IPLROM.DAT, plus the XEiJ unified ROM; MT-32 and SC-55 ROMs are recognised by content. Without CGROM.DAT, `X68000 iOS/GeneratedCGROM.swift` draws a CGROM-layout font from the system fonts (cached in Library/Caches); a real CGROM.DAT always wins. Without IPLROM.DAT, the ROM prompt can download Sharp's free-release IPL-ROM 1.0 (`SharpIPLROMDownload.swift`, `LZHArchive.swift`): plain HTTP to retropc.net (the only ATS exception), SHA-256 pinned on the extracted ROM, saved only after the user agrees to the bundled licence. Never bundle the ROM
- **SoundFont fallback**: a module (SC-55 or MT-32) without usable ROMs is played by `X68000 Shared/SoundFont/` with a `.sf2` from `Documents/MPX68K`, or MuseScore_General downloaded on request (`X68000 iOS/SoundFontDownload.swift`, SHA-256 pinned). A module with its ROMs always uses them. Never bundle or commit a SoundFont

## Development Guidelines

### Swift-C Interoperability
- Bridging headers expose C emulation APIs to Swift code
- When modifying C code, ensure function signatures remain Swift-compatible
- Use `@objc` annotations for Swift functions called from C
- Memory management across Swift-C boundary requires careful attention

### Shared core
- `X68000 Shared/` is also used by the macOS repository. Keep core changes platform-neutral, and guard iOS-only code with `TARGET_IOS` (C) or `#if os(iOS)` (Swift).

### Audio System
- **AudioStream Class**: Bridges C++ fmgen sound synthesis to AVFoundation
- **Real-time Audio**: Low-latency audio processing for accurate emulation

### Input Handling
- **Unified Input**: Touch (virtual pad, on-screen keyboard, touch mouse), hardware keyboard, and game controllers
- **Joycard Emulation**: Virtual joycard provides a consistent controller interface
