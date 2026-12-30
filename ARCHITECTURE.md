# MPX68K Software Architecture

This repository is **MPX68K for iOS**, developed as a separate line from the macOS repository (upstream `YosAwed/MPX68K`) because the iOS requirements — touch input, iPhone Duo postures, and the iOS sandbox — differ substantially. The macOS target is not built here; `X68000.xcodeproj` and `X68000 macOS/` remain only as the generation source for `MPX68K iOS.xcodeproj` (see `tools/generate_ios_project.py`) and as a reference for the shared core.

This document describes the shared emulation core and Swift layer inherited from upstream. Where a diagram below says "macOS App", read it as the platform UI layer; in this repository that layer is `X68000 iOS/`. For the iOS-specific design and current status, see `README.md`, `docs/IOS_PORT_PLAN.md`, and `docs/IOS_HANDOFF.md`.

## Overall System Architecture

```mermaid
graph TB
    subgraph "User Interface Layer"
        macOS[macOS App]
    end
    
    subgraph "Swift Shared Layer"
        GameScene[GameScene.swift<br/>SpriteKit Viewport]
        FileSystem[FileSystem.swift<br/>Document Management]
        AudioStream[AudioStream.swift<br/>Audio Bridge]
        JoyCard[X68JoyCard.swift<br/>Input Controller]
    end
    
    subgraph "C/C++ Emulation Core"
        PX68K[px68k Core<br/>X68000 Hardware]
        M68K[M68000 CPU Wrapper]
        FMGen[fmgen<br/>FM Sound Engine]
        X68KHW[X68000 Hardware<br/>FDC, SCSI, ADPCF, Graphics]
    end
    
    subgraph "CPU Emulator"
        Musashi[Musashi Core<br/>MC68000 CPU Core]
    end
    
    subgraph "Apple Frameworks"
        SpriteKit[SpriteKit]
        AVFoundation[AVFoundation]
        GameplayKit[GameplayKit]
        CloudKit[CloudKit/iCloud]
        UTI[UniformTypeIdentifiers]
    end
    
    macOS --> GameScene
    
    GameScene --> SpriteKit
    GameScene --> JoyCard
    GameScene --> PX68K
    
    FileSystem --> CloudKit
    FileSystem --> UTI
    
    AudioStream --> AVFoundation
    AudioStream --> FMGen
    
    JoyCard --> GameplayKit
    JoyCard --> PX68K
    
    PX68K --> M68K
    PX68K --> FMGen
    PX68K --> X68KHW
    
    M68K --> Musashi
    
    style macOS fill:#e8f5e8
    style GameScene fill:#fff3e0
    style PX68K fill:#fce4ec
    style Musashi fill:#f3e5f5
```

## Platform Architecture

```mermaid
graph LR
    subgraph "macOS Platform"
        macOSUI[macOS UI Layer]
        MenuBar[Menu Bar Integration]
        KeyMouse[Keyboard/Mouse Input]
        DragDrop[Drag & Drop]
        WindowMgmt[Window Management]
    end
    
    subgraph "Shared Core"
        SharedCore[X68000 Shared<br/>Business Logic]
    end
    
    macOSUI --> SharedCore
    MenuBar --> SharedCore
    KeyMouse --> SharedCore
    DragDrop --> SharedCore
    WindowMgmt --> SharedCore
    
    style macOSUI fill:#e8f5e8
    style SharedCore fill:#fff3e0
```

## Data Flow Architecture

```mermaid
sequenceDiagram
    participant User
    participant Swift_UI
    participant GameScene
    participant PX68K_Core
    participant Musashi_CPU
    participant Audio_System
    
    User->>Swift_UI: Input (Keyboard/Mouse/Gamepad)
    Swift_UI->>GameScene: Process Input
    GameScene->>PX68K_Core: Emulation Step
    PX68K_Core->>Musashi_CPU: Execute CPU Instructions
    Musashi_CPU-->>PX68K_Core: CPU State Update
    PX68K_Core->>Audio_System: Generate Audio
    Audio_System-->>Swift_UI: Audio Output
    PX68K_Core-->>GameScene: Screen Update
    GameScene-->>Swift_UI: Render Frame
    Swift_UI-->>User: Display & Audio
```

## File System Architecture

```mermaid
graph TD
    subgraph "File Sources"
        iCloudDocs[iCloud Documents]
        LocalDocs[Local Documents]
        AppBundle[App Bundle ROMs]
        Inbox[App Inbox]
    end
    
    subgraph "File Management"
        FileSystem[FileSystem.swift]
        SecurityScope[Security Scoped Resources]
        UTIHandler[UTI Handler]
    end
    
    subgraph "File Types"
        ROM[ROM Files<br/>CGROM.DAT, IPLROM.DAT]
        Floppy[Floppy Images<br/>.dim, .xdf, .2hd, .d88]
        HDD[Hard Disk Images<br/>.hdf, .hdm]
        SaveData[Save Data<br/>SRAM.DAT]
    end
    
    subgraph "Emulation Core"
        PX68K_FS[px68k File Access]
    end
    
    iCloudDocs --> FileSystem
    LocalDocs --> FileSystem
    AppBundle --> FileSystem
    Inbox --> FileSystem
    
    FileSystem --> SecurityScope
    FileSystem --> UTIHandler
    
    FileSystem --> ROM
    FileSystem --> Floppy
    FileSystem --> HDD
    FileSystem --> SaveData
    
    ROM --> PX68K_FS
    Floppy --> PX68K_FS
    HDD --> PX68K_FS
    SaveData --> PX68K_FS
    
    style iCloudDocs fill:#e3f2fd
    style FileSystem fill:#fff3e0
    style PX68K_FS fill:#fce4ec
```

## Audio System Architecture

```mermaid
graph TB
    subgraph "C++ Audio Generation"
        FMGen[fmgen Engine<br/>FM Synthesis]
        ADPCM[ADPCM Audio]
        PCM[PCM Audio]
    end
    
    subgraph "Swift Audio Bridge"
        AudioStream[AudioStream.swift]
        AudioBuffer[Audio Buffer Management]
    end
    
    subgraph "Apple Audio Framework"
        AVAudio[AVFoundation]
        AudioOutput[Audio Output]
    end
    
    subgraph "X68000 Hardware"
        OPM[OPM Chip Emulation]
        AudioHW[Audio Hardware]
    end
    
    OPM --> FMGen
    AudioHW --> ADPCM
    AudioHW --> PCM
    
    FMGen --> AudioStream
    ADPCM --> AudioStream
    PCM --> AudioStream
    
    AudioStream --> AudioBuffer
    AudioBuffer --> AVAudio
    AVAudio --> AudioOutput
    
    style FMGen fill:#fce4ec
    style AudioStream fill:#fff3e0
    style AVAudio fill:#e8f5e8
```

## Input System Architecture

```mermaid
graph TB
    subgraph "Input Sources"
        Keyboard[Keyboard Input<br/>macOS]
        Mouse[Mouse Input<br/>macOS]
        GameController[Game Controller]
    end
    
    subgraph "Swift Input Processing"
        JoyCard[X68JoyCard.swift]
        InputMapper[Input Mapping]
        GameplayKit[GameplayKit Integration]
    end
    
    subgraph "Emulation Core"
        X68KInput[X68000 Input System]
        JoyStick[Joystick Emulation]
        KeyboardEmu[Keyboard Emulation]
        MouseEmu[Mouse Emulation]
    end
    
    Keyboard --> JoyCard
    Mouse --> JoyCard
    GameController --> GameplayKit
    GameplayKit --> JoyCard
    
    JoyCard --> InputMapper
    InputMapper --> X68KInput
    
    X68KInput --> JoyStick
    X68KInput --> KeyboardEmu
    X68KInput --> MouseEmu
    
    style Keyboard fill:#e8f5e8
    style Mouse fill:#e8f5e8
    style JoyCard fill:#fff3e0
    style X68KInput fill:#fce4ec
```

### iOS CYBER STICK

In CYB mode, `VirtualPadView` and the extended gamepad supply two 8-bit axes and ten buttons. `JoyController` combines held buttons and gives a deflected touch stick priority over the physical stick. `GameViewController` supplies the hinge throttle independently. On the falling edge of REQ, `joystick.c` captures the inputs for one report, including both the combined A/B bits and the four independent A, B, A′ and B′ bits read by Sharp’s AJOY.X. `CyberStickSettings` (in `JoyController.swift`, saved in `UserDefaults`) models the XE-1AJ's own switches and special modes: the A/B rapid-fire modes and speed go to `X68000_Joystick_SetCyberRapid`, and `joystick.c` times them in emulated CPU cycles from the press; the movement multiplier and up/down reversal are applied in `JoyController` to touch and gamepad alike; throttle reversal is applied to the hinge value. Standard joystick and KEY modes keep their existing layouts. In book posture the CYB pad spans both panes so each thumb can reach its controls while adjusting the hinge.

## Build System Architecture

```mermaid
graph TD
    subgraph "Source Code"
        SwiftCode[Swift Source Code]
        CCode[C Source Code]
        CPPCode[C++ Source Code]
        MusashiSource[Musashi Source Code]
    end
    
    subgraph "Build Process"
        MainBuild[Main Project Build]
        BridgingHeaders[Bridging Headers]
    end
    
    subgraph "Output"
        iOSApp[iOS App Bundle]
    end
    
    SwiftCode --> MainBuild
    CCode --> MainBuild
    CPPCode --> MainBuild
    MusashiSource --> MainBuild
    BridgingHeaders --> MainBuild
    
    MainBuild --> iOSApp
    
    style MainBuild fill:#fff3e0
```

## Key Design Patterns

### 1. Multi-Platform Strategy
- **Shared Core**: Common business logic and emulation engine
- **Platform UI**: macOS presentation layer kept separate from the shared core
- **Conditional Compilation**: Platform-specific code using `#if os()` directives

### 2. Document-Based Architecture
- **File Type Integration**: Custom UTI declarations for X68000 file formats
- **iCloud Synchronization**: Automatic document sync across devices
- **Sandboxed Access**: Security-scoped resource management

### 3. Bridge Pattern
- **Swift-C Interop**: Bridging headers for C API access from Swift
- **Audio Bridge**: AudioStream class bridges C++ audio to AVFoundation
- **Input Bridge**: Unified input system across different input methods

### 4. Emulation Core Isolation
- **CPU Core**: Musashi MC68000 emulator compiled directly into the app target (`HAVE_MUSASHI`); C68K stays only as a test reference core
- **C/C++ Core**: px68k emulation engine in separate language layer
- **Minimal Dependencies**: Clean separation between emulation and UI layers

### 5. Machine Monitor Socket (macOS only)

The bottom of `X68000 Shared/px68k/x11/winx68k.cpp` implements a UNIX domain socket server that wraps the existing `X68000_Monitor_*` C API defined in the same file.

```mermaid
graph LR
    subgraph "External Client"
        Client[nc / Python / shell script]
    end
    subgraph "monitor_socket.cpp"
        Thread[POSIX server thread]
        Parser[Line protocol parser]
    end
    subgraph "Machine Monitor API"
        MonitorAPI[X68000_Monitor_*\nwinx68k.cpp]
    end
    subgraph "Emulation Core"
        PX68K[px68k]
    end

    Client -- sandbox HOME/mpx68k_monitor.sock --> Thread
    Thread --> Parser
    Parser --> MonitorAPI
    MonitorAPI --> PX68K
```

The server runs on a dedicated POSIX thread and is lifecycle-managed by `AppDelegate`:
- **Start**: `applicationDidFinishLaunching` calls `MonitorSocket_Start()` when `UserDefaults["monitorSocketEnabled"]` is `true` (default: `false`)
- **Stop**: `applicationWillTerminate` calls `MonitorSocket_Stop()`, which shuts down the listener, removes the socket file, and joins the thread

The socket is placed in the sandbox-writable home directory, restricted to mode `0600`, and can be overridden with `MPX68K_MONITOR_SOCK`. `SO_NOSIGPIPE` is set on each accepted client fd so that a disconnecting client cannot deliver `SIGPIPE` to the main emulator process. Live CPU, memory, and device commands require an acknowledged `PAUSE`. The no-pause `DIAG` command reads a mutex-protected snapshot produced by the emulation thread instead of racing live core state.

This architecture enables MPX68K to provide authentic X68000 emulation while maintaining modern macOS user experience standards.

## Internal SC-55 MIDI destination

`MIDIController` routes MIDI to CoreMIDI, `SC55Synthesizer` or `MT32Synthesizer`.
On iOS the SC-55 UART receives SysEx fragments at frame boundaries and before
interleaved realtime bytes. Each fragment takes its own last byte's timestamp,
not the realtime byte's. Other destinations and macOS receive a complete SysEx
at its final byte and realtime messages separately. On iOS a new status can
interrupt an incomplete SysEx, and F0 clears running status.
Internal MIDI captures a monotonic arrival
deadline and applies the configured delay on the audio worker, without waiting for
another SpriteKit frame. External MIDI retains the existing frame-flushed delay queue.
Changing destinations clears delayed messages and parser state. The fallback frame
timer also flushes external delayed events.

`SC55Synthesizer` owns a single native SC-55 instance (`X68000 Shared/SC55Native/`)
on a serial worker queue. It reads bounded ROM files (recognizing SC-55 v1.21,
SC-155, and SC-55mkII sets by SHA-256 or standard filenames), then passes their
contents through `SC55Bridge.h`. The core performs no host filesystem access.
It parses the control ROM tables, unscrambles the wave ROM banks, and synthesizes
directly at the chip rate without running the original MCU firmware (see `SC55Native.md`).
It also publishes a thread-safe front-panel snapshot (`X68Native_GetPanelState`) for
the iPhone Duo drive-bay LCD view.

Audio is rendered at 64 kHz into three reusable 512-frame buffers (24 ms total).
The audio worker checks MIDI deadlines every 8 ms of generated audio; it preserves
byte order under backpressure and delay changes. Arrival deadlines are captured
before dispatch, so queue contention does not extend the requested delay. The
emulation core still supplies MIDI in frame batches. AVAudioPlayerNode/AVAudioEngine
performs hardware-rate conversion. Generation tokens invalidate completions after
stop/reset/reconfiguration. MIDI queues are bounded; failures stop the internal
module and surface an alert. FM/ADPCM playback and the recording tap are independent
of this engine.

Run `make -C tests/sc55` for synthetic-ROM unit tests (no proprietary ROMs), and
`make -C tests/sc55 native ROM_DIR=...` with user ROMs.

Non-sandboxed development builds can store an ordinary folder bookmark if creation
of a security-scoped bookmark is unavailable. The saved bookmark kind determines
resolution options; ordinary bookmarks grant no additional filesystem access.

## Internal MIDI synchronization with FM/ADPCM

On iOS, RemoteIO consumes OPM/ADPCM audio directly from the core's ring buffer.
`AudioStream.pendingOutputSeconds()` measures the backlog with
`X68000_GetAudioBacklogFrames`. On macOS it also includes the outstanding
AudioQueue frames. Once per emulated frame
`MIDIController` smooths this value and delays internal MIDI by it minus the active
module's `outputLatency` (two queued 8 ms buffers). The shared output device latency
cancels out. The fixed manual delay remains for external MIDI and as a fallback while
the queue is not running.

Within a frame, timing comes from the emulated MIDI board: every byte written to the
Tx FIFO is stamped with the moment it is received by the module (FIFO backlog and
31.25 kbaud transfer included) on the audio frame timeline
(`X68000_GetAudioFramePosition`, advanced per scanline by `DSound_Send0`).
`X68000_GetMIDITimestamps` returns the stamps with the per-frame MIDI buffer, and each
message is shifted by the stamp of its last byte relative to the flush. On the module
side, `SC55MIDIEventQueue.render` delivers each event between partial renders at the
frame matching its deadline instead of at the buffer start; `InternalSynthBufferClock`
maps buffers to host time, smoothing completion-callback jitter. Munt's own MIDI cable
delay emulation is off (`MIDIDelayMode_IMMEDIATE`) because the stamps include it.

## Internal MT-32 MIDI destination

`MT32Synthesizer` is the second internal module (Munt libmt32emu 2.8.3 through
`MT32Bridge.h`). It follows the SC-55 design: one instance on a serial worker,
its own AVAudioEngine, three reusable 384-frame (8 ms) buffers, arrival deadlines checked
before each buffer, generation tokens, and iOS restart after configuration changes
and interruptions. It renders at 48 kHz (`AnalogOutputMode_ACCURATE`) and needs no
firmware warmup. The audio worker borrows the queued bytes during each synchronous
bridge call. The SC-55 UART accepts chunks of up to 1 KiB. Munt receives complete
events on iOS to avoid its 32 KiB fragmented SysEx limit; macOS retains 1 KiB
chunks. The host queue is bounded at
64 KiB per module.

ROMs are found by content, not by name: every plausibly sized file in the folder is
identified by SHA-1 (cached per path, size and modification date), and the preferred
compatible control + PCM pair is loaded (MT-32 v1.07, other MT-32, CM-32L).

`MIDIController.activeInternalSynth` (`.sc55`, `.mt32` or `nil` for CoreMIDI) selects
the route; only one module runs, and starting one stops the other. Both conform to
`InternalMIDISynthesizer` (volume, send, reset, stop, pause), which the menus use.
macOS keeps a bookmark and an enabled flag per module (`MT32ROMFolderBookmark`,
`MT32InternalEnabled`); iOS stores the menu choice in `ios_midi_output`
(`automatic`, `sc55`, `mt32`, `external`; the former `ios_sc55_preferred` Bool is
migrated). Automatic uses the SC-55 if its ROMs are present, then the MT-32.
MT-32 volume is persisted as `MT32OutputVolume`. `make -C tests/mt32` runs the
ROM-free bridge tests.

SC-55 output volume is a persisted 0–1 host mixer gain (`SC55OutputVolume`),
applied on the audio worker. A modeless panel updates it continuously without
pausing emulation. Firmware MIDI volume, OPM/ADPCM and system volume are independent.

## SoundFont substitute for missing module ROMs

On iOS, `applyIOSMIDIOutput` decides per module: usable ROMs always win; otherwise
a SoundFont in `Documents/MPX68K` plays in the module's place; otherwise MIDI goes
to external destinations. `Automatic` tries SC-55 ROMs, MT-32 ROMs, then a
SoundFont as the SC-55. While a SoundFont plays, `substituteSoundFont` is set and
`activeROMModule` is nil, so the LCDs and the part monitor (which read the module
cores) stay hidden.

`SoundFontEngine.cpp` is MPX68K's own SoundFont 2.01 synthesizer. It maps the file
into memory, so only the samples being played occupy RAM, and bounds-checks all
of it, because users can supply any file. Its MIDI front end has two modes. GS mode handles bank variations
(falling back to the capital tone), drum parts, and the common GS SysEx. MT-32
mode follows the MT-32's channel assignment, patch memory, reversed pan and
12-semitone bend range, and maps preset timbres to General MIDI programs. Timbres defined by a
game (timbre memory) cannot be reproduced and use the program's preset timbre.

Apple's `AUMIDISynth` was tried first and rejected: loading a preset after rendering has
started aborts the process (macOS 27.3), missing presets are silent, and it
loads every preset up front.

`SoundFontDownload` fetches MuseScore_General in a background `URLSession`,
checks its SHA-256 and moves it into the folder. `make -C tests/soundfont` tests
the engine with a synthetic SoundFont; `make -C tests/soundfont font SF2=...`
checks a real one.
