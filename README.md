# MPX68K for iOS

English | [日本語](README.ja.md)

A Sharp X68000 emulator for **iPhone and iPad**. MPX68K combines the px68k emulation core with a native iOS interface built with UIKit, SpriteKit, and Swift.

## Features

- X68000 emulation powered by the px68k core and the Musashi MC68000 CPU core.
- Floppy disk support for `.dim`, `.xdf`, `.2hd`, `.d88`, and `.hdm` images, with two floppy drives.
- Hard disk image support for `.hdf` and `.hds`.
- A disk library for images in the app’s Documents folder, plus import from the Files app or another file provider.
- Touch controls: a virtual 8-way joystick with A/B buttons, a trackpad-style mouse, and an on-screen X68000 keyboard.
- Hardware keyboard and compatible external game controller support.
- FM and ADPCM audio. Optional internal SC-55 or MT-32/CM-32L MIDI playback is available when you provide the required ROM set; external MIDI is also supported.
- Screen and controls that adapt to iPhone and iPad orientations and available display space.
- CPU clock selection (1–50 MHz, 24 MHz by default) and Turbo / No-Wait speed modes from the disk menu.
- Optional CYBER STICK (analog mode) emulation on joystick 1, selectable from the disk menu.

### iPhone Duo

On iPhone Duo (iOS 27.1 or later), the layout follows how the device is held:

- **Closed or fully open:** full-screen picture with the touch controls on top.
- **L-shape / laptop posture:** the X68000 screen on the upper half and, on the lower half, a choice of the X68000 keyboard, the virtual pad, the trackpad, or a sound monitor. A lamp strip above the keyboard shows FDD0/FDD1 access, HD BUSY, and the keyboard LEDs (kana, romaji, code input, CAPS, INS, hiragana, zenkaku).
- **Book posture:** one side shows the screen; the other shows a drive bay with both floppy drives and the hard disk (access lamps, disk names, eject buttons; tap a slot to open its disk menu). Below the drives, the LCD of the internal SC-55 or MT-32 appears while a game sends MIDI, and a compact OPM monitor otherwise.
- **Hinge:** folding the display below about 50° plays a CRT power-off effect, and opening it again turns the picture back on. With CYBER STICK selected, the hinge angle drives the throttle (80° or less = fully back, 170° or more = fully forward).

### Sound monitor

An MMDSP-style monitor of the OPM (YM2151) and ADPCM: for each of the eight FM channels it shows the note, a 7-octave keyboard, a level meter with peak hold, the pan, and the algorithm (`NOIS` when channel 8 plays noise), plus the ADPCM playback state, LFO, and ADPCM sample rate. Levels are estimated from the register writes, since the FM engine does not expose its internal state.

While a game sends MIDI to the internal MT-32, the monitor shows the MT-32 instead: parts 1–8 and the rhythm part, each with its timbre name, a keyboard with every sounding note (chords included), a level meter estimated from the key velocity and part volume, and the pan. It returns to the OPM 10 seconds after the last MIDI message. Each tap on the monitor switches to the other display; `HOLD` in the header means your choice is kept instead of following the MIDI.

With the internal SC-55 it shows the module's 16 parts in the same way: the instrument (or drum set) name, every sounding note, the level, and the pan (`RND` for random). These levels are not estimates; they are measured from each part's sound, like the bars on the module's LCD. External MIDI is not shown here.

## Requirements

- iPhone or iPad running **iOS/iPadOS 17.0 or later**. The iPhone Duo posture layouts and hinge features need **iOS 27.1 or later**.
- An arm64 iPhone or iPad.
- To build from source: a Mac with **Xcode 27.1 or later** (see [Build from source](#build-from-source)).
- An X68000 IPL-ROM. You can download it on first launch or import a compatible ROM you already have.

## Set up ROMs and disk images

Choose **one** of these setups:

- An XEiJ full ROM image (1 MiB, 1,048,576 bytes) named `IPLROM.DAT` or `XEIJROM.DAT`. No separate `CGROM.DAT` is needed.
- The usual `IPLROM.DAT` (128 KiB) and `CGROM.DAT` (768 KiB) pair.
- `IPLROM.DAT` alone. Without `CGROM.DAT`, MPX68K draws the character font from the fonts on the device (Hiragino and Menlo) on first launch. The layout matches the original ROM; only the glyph shapes differ. Add your own `CGROM.DAT` at any time and it is used instead.

The picker saves full images as `XEIJROM.DAT` to preserve the split files. `XEIJROM.DAT` takes priority at startup. To switch back, move it out of the ROM folder and restart with the split files.

If you have no `IPLROM.DAT`, the ROM prompt can fetch the IPL-ROM 1.0 that Sharp released free of charge (`X68BIOSE.LZH` from [X68000 LIBRARY](http://retropc.net/x68000/software/sharp/x68bios/)). The app checks the extracted ROM and licence against fixed SHA-256 digests, shows the licence that comes with it (use on Sharp X-series machines and their emulators only, no paid distribution), and saves `IPLROM.DAT` and the licence only if you agree. The ROM is never bundled with the app.

On first launch, MPX68K prompts you to select any missing ROM files. If you cancel while only `CGROM.DAT` is missing, it starts with the generated font and stops asking for `CGROM.DAT`. You can also copy files in the Files app to:

```text
On My iPhone (or On My iPad)
└── MPX68K for iOS
    └── MPX68K
```

Put disk images in the same `MPX68K` folder. Open the in-app disk menu to select an image, or choose **Other Locations…** to import one from Files or another file provider. The app recognizes floppy and hard disk images by their extensions.

Three disks come with the app so you can try it right away: the shooter **HARBOR RAID**, the two-player game **TANKDUEL** ([details](tools/tankduel/README.md)), and **MIDITEST**, a MIDI demo for the SC-55 / MT-32. They are copied to the `MPX68K` folder at the first launch and appear under **ディスク一覧から選択…** in the boot disk prompt and in the disk menu. You can delete them; deleted ones do not come back ([about the bundled disks](tools/bundled-disks/README.md)).

ROM files are copyrighted. Obtain and use them only from sources you are authorized to use. Do not add ROM images to this repository or distribute them with the app.

### Optional MIDI sound modules

To use an internal sound module, provide its ROM files in the same `MPX68K` folder and restart the app:

- **SC-55 / SC-155 / SC-55mkII:** supported by MPX68K’s native SC-55 engine (see [SC55Native.md](SC55Native.md)). Standard `sc55_rom1.bin` / `sc55_rom2.bin` / `sc55_waverom1.bin`–`sc55_waverom3.bin` names work, and known SC-55 v1.21, SC-155, and SC-55mkII dumps are also recognized by SHA-256 regardless of file name.
- **MT-32 / CM-32L:** the matching control ROM and PCM ROM (powered by Munt `libmt32emu`).

Known SC-55 and MT-32 ROM sets are recognized by their contents, so the file names do not matter. The MIDI menu lets you choose External MIDI, Internal SC-55, or Internal MT-32. These ROM files are not included.

If a module's ROMs are missing, MPX68K can play a **SoundFont** in its place. Choose that module in the MIDI menu, and the app offers to download the free MuseScore_General SoundFont (MIT license, about 216 MB; it is not bundled). You can also put your own SoundFont 2 (`.sf2`) file in the `MPX68K` folder, which then takes precedence. The substitution is per module: a module that has its ROMs always uses them. The sounds differ from the real modules, and timbres that a game defines itself on the MT-32 are replaced by preset ones.

### Main memory

As on real hardware, the X68000 starts with the main memory size stored in SRAM (1 MB until changed). Programs such as MXDRV may report that memory is insufficient; set a larger size with `SWITCH.X` and reset.

## Controls

- **Virtual joystick:** 8-way movement and A/B buttons. The D-pad can also be configured to send cursor keys.
- **Touch mouse** gestures work on the screen and trackpad. Slide one finger to move the pointer, tap to left-click, or press and hold before moving to drag with the left button. Tap with two fingers to right-click. To select a VisualShell menu item, touch with two fingers to open the menu, slide to the item, and lift both fingers. Hover input is available with supported iPad pointing devices.
- **LEFT and RIGHT** appear only below the dedicated TRACKPAD area. Hold either button and slide another finger across the pad or screen to drag. Screen gestures remain available without the trackpad unless the virtual joystick is visible.
- **On-screen keyboard:** a JIS-layout X68000 keyboard with function, editing, cursor, and modifier keys. On iPhone and on iPad in landscape, tap the keyboard button at the left to show or hide it (in landscape the picture shrinks to make room). On iPad in portrait, choose it below the screen.
- **Hardware keyboard and game controller:** connect a compatible device and use it as an alternative to touch controls.
- **8BitDo Zero 2:** turn it on with R+START (keyboard mode), hold SELECT for 3 seconds to pair it in the iOS Bluetooth settings, then turn on Joystick → 8BitDo Zero 2（キーボードモード） in the disk menu. The D-pad and A/B work as the joystick, X/Y are rapid-fire A/B, and L/R are B. With the CYBER STICK, the buttons map as on an extended gamepad. While this is on, the letters the Zero 2 sends (C–K, M–O) are not available from a hardware keyboard, except together with Control, Option or Command.
- **CYBER STICK:** select CYBER STICK in the disk menu under Joystick and open the virtual pad. If it shows KEY, tap it to switch to CYB. The left stick has 256 levels per axis and springs back to center. The buttons on the right support simultaneous presses. A/B (the real stick's triggers) are the large ones under the resting thumb, D/E1/E2 (on the real throttle) sit above them, C to the left of B, and SELECT/START at the top. In book posture the stick sits at the bottom left of the left display and the buttons at the bottom right of the right display. Under Joystick → CYBER STICK の設定 (CYBER STICK settings) in the disk menu you can set the XE-1AJ's own switches and special modes: normal, rapid (while held) or locked rapid fire for A and B at 8 / 12 / 16 presses per second (timed in emulated CPU time), stick movement ×1 / ×1.5 (AP mode) / ×2, a fixed or floating stick center, stick and throttle reversal, and whether to show A′/B′, which the XE-1AJ itself does not have (hidden by default). On iPhone Duo the throttle follows the hinge, and a THROTTLE indicator appears briefly when it changes. Other devices keep the throttle centered.
  - On an extended gamepad, use the left stick or the D-pad for full deflection. A/B/X/Y map to A/B/C/D, L1/R1 to E1/E2, L2/R2 to A′/B′ and Menu/Options to START/SELECT where available.
  - Following [Sharp’s AJOY.X](http://retropc.net/x68000/software/hardware/analog/ajoy/), A′/B′ have independent bits and also activate the combined A/B bits.

## Build from source

1. Clone this repository:

   ```bash
   git clone https://github.com/YosAwed/MPX68K-iOS.git
   cd MPX68K-iOS
   ```

2. Open `MPX68K iOS.xcodeproj` in **Xcode 27.1 or later**.
3. Select the **MPX68K iOS** scheme and an iPhone or iPad simulator, or a connected device.
4. Build and run. Installing on a physical device may require signing with your Apple Developer account.

Build with an iOS 27.1 SDK or later. An older SDK, such as iOS 27.0, lacks the iPhone Duo arrangement and hinge APIs, so the build stops with "cannot find 'UIArrangementViewController' in scope". Run `sh tools/check_ios_build_env.sh` to check the SDK before building. If `xcode-select` points at another Xcode, set `DEVELOPER_DIR` on the command line:

```bash
DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer xcodebuild \
  -project "MPX68K iOS.xcodeproj" -scheme "MPX68K iOS" -configuration Debug \
  -destination 'generic/platform=iOS Simulator' build
```

The project file is generated by `tools/generate_ios_project.py`; rerun it after adding or removing source files.

For the iPhone Duo simulator, install the iOS 27.1 simulator runtime and create an "iPhone Duo" device. Debug builds running in the simulator show a HINGE slider and a CRT button in the top-left corner to stand in for the hinge. See [docs/IOS_HANDOFF.md](docs/IOS_HANDOFF.md) for setup details and simulator quirks.

## Core tests

The host-side emulator core tests can be run without Xcode or ROM files:

```bash
make -C tests/core
make -C tests/core musashi
make -C tests/mt32
make -C tests/sc55
make -C tests/soundfont
```

When `swiftc` is available, `make -C tests/core` also runs the synthetic XEiJ image checks. To run them alone, use `sh tests/xeijrom/run-host-tests.sh`.

`tests/mt32` has a `rom` target (`make -C tests/mt32 rom ROM_DIR=...`) and `tests/sc55` has a `native` target (`make -C tests/sc55 native ROM_DIR=...`) for checks with real ROM files.

One group of core tests (`test_scc_rs232c`) listens on loopback TCP. In sandboxed environments that forbid listening sockets those cases fail while the rest passes; treat that as an environment limit, not a core regression. GitHub Actions (`.github/workflows/build.yml`) runs these host tests, verifies the generated iOS project is up to date, and builds the iOS app when the runner has an iOS 27.1+ SDK (otherwise it skips the build with a warning); the macOS target is developed in its own repository and is not built here.

## Project structure

- `MPX68K iOS.xcodeproj` — iPhone and iPad app project.
- `X68000 iOS/` — iOS app lifecycle, screen layout, touch controls, disk library, iPhone Duo posture panels (`DuoPanels.swift`), and the sound monitor (`SoundMonitorView.swift`).
- `X68000 Shared/` — shared Swift interface and emulator code.
- `X68000 Shared/px68k/` — X68000 hardware emulation core and the Musashi MC68000 CPU core (`m68000/musashi/`).
- `X68000 Shared/SC55Native/` — MPX68K’s native SC-55 / SC-155 / SC-55mkII sound engine.
- `X68000 Shared/MT32/` — Munt `libmt32emu` internal MT-32 / CM-32L sound module.
- `X68000 Shared/SoundFont/` — SoundFont synthesizer that stands in for a module without ROMs.
- `c68k/` — reference M68000 CPU core used only by host tests (not compiled or linked into the app).
- `tests/` — host-side tests for the emulator core and the internal MIDI modules.
- `tools/` — project generator and test-disk sources (CPU speed, CRT modes, CYBER STICK, and more).
- `docs/` — iOS port design notes ([IOS_PORT_PLAN.md](docs/IOS_PORT_PLAN.md)) and development handoff ([IOS_HANDOFF.md](docs/IOS_HANDOFF.md)).

## Credits and licenses

MPX68K is based on the px68k emulator and incorporates other upstream components. See [LICENSE](LICENSE) for the license summary and [ATTRIBUTION.md](ATTRIBUTION.md) for full upstream attribution.

### Third-Party Notices

- **px68k** (hissorii/px68k) — upstream emulator core, derived from WinX68k by Kenjo (けろぴー). WinX68k terms: `LICENSES/kero_src.txt`.
- **[Musashi](https://github.com/kstenerud/Musashi)** — MC68000 CPU core by Karl Stenerud, MIT, modified for MPX68K. It includes **SoftFloat** 2b by John R. Hauser. Notices and license texts are in `LICENSES/THIRD_PARTY_NOTICES.txt`.
- **C68K** by Stephane Dallongeville — MC68000 CPU emulator, GPL-2.0-or-later (see `LICENSES/GPL-2.0.txt`). Used only as a reference core in the host tests; not included in the app.
- **fmgen** — FM/PSG sound implementation. Copyright (C) cisc 1998, 2003. Modified for px68k / MPX68K; see the [original terms (Japanese, EUC-JP)](X68000%20Shared/px68k/fmgen/readme.txt) and the [list of changes](X68000%20Shared/px68k/fmgen/MODIFICATIONS.md).
- **[Munt libmt32emu](https://github.com/munt/munt)** — internal MT-32 / CM-32L sound module, LGPL-2.1-or-later (see `X68000 Shared/MT32/COPYING.LESSER.txt`).
- **MuseScore_General** SoundFont — MIT, by S. Christian Collins, based on FluidR3 by Frank Wen and FluidR3Mono by Michael Cowgill. Not included; downloaded only on request. The notice is in `LICENSES/THIRD_PARTY_NOTICES.txt`.
- **d68k**, **BSD host and file I/O code**, **AnalogJoystick**, and **SHA-1 (Micael Hildenborg)** — notices and license texts are in `LICENSES/THIRD_PARTY_NOTICES.txt`.

This product includes software developed by NONAKA Kimihiro.
This product includes software developed by TooLs GmbH.

*SHARP X68000 is a trademark of SHARP CORPORATION. This project is not affiliated with SHARP CORPORATION.*
