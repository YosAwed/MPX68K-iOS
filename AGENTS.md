# Repository Guidelines

## Project Structure & Module Organization
- `X68000 Shared/`: Cross‑platform Swift code (GameScene, FileSystem, X68Logger, X68Security, px68k core).
- `X68000 macOS/`: macOS UI, app lifecycle, menus, entitlements.
- `X68000 iOS/`: iOS / iPadOS / iPhone Duo app (this repository is the iOS port). Built from the generated `MPX68K iOS.xcodeproj` (scheme `MPX68K iOS`); read `docs/IOS_HANDOFF.md` and `docs/IOS_PORT_PLAN.md` first.
- `c68k/`: Reference M68000 CPU core kept only for host tests (the iOS app uses Musashi in `X68000 Shared/px68k/m68000/musashi/`).
- `zsrc/`: Standalone C++ X68000Z emulator sources.
- `build/`: Generated archives/packages; do not edit by hand. See `README.md` and `ARCHITECTURE.md` for deeper context.

## Build, Test, and Development Commands
- This repository is the iOS port, developed separately from the macOS repository. The macOS target is not built here; `X68000.xcodeproj` is kept only as the source that `tools/generate_ios_project.py` generates `MPX68K iOS.xcodeproj` from. Do not edit the generated iOS project by hand — rerun the generator after adding or removing sources.
- Verify the toolchain first: `sh tools/check_ios_build_env.sh` (requires an iOS 27.1+ SDK; older SDKs lack the iPhone Duo APIs and the build stops with "cannot find 'UIArrangementViewController' in scope").
- Open in Xcode: `open "MPX68K iOS.xcodeproj"` (scheme `MPX68K iOS`).
- Debug build: `xcodebuild -project "MPX68K iOS.xcodeproj" -scheme "MPX68K iOS" -configuration Debug -destination 'generic/platform=iOS Simulator' build`.
- Host-side core tests (no Xcode or ROMs needed): `make -C tests/core`, `make -C tests/core musashi`, `make -C tests/mt32`, `make -C tests/sc55`, `make -C tests/soundfont`.
- CI (`.github/workflows/build.yml`) runs the host tests, checks the generated project is fresh, and builds the iOS app when the runner has an iOS 27.1+ SDK (otherwise the build is skipped with a warning).

## Coding Style & Naming Conventions
- Swift/C/C++ all use 4‑space indentation, no tabs; match surrounding style and avoid mass reformatting.
- Types use `UpperCamelCase`; functions, properties, and local variables use `lowerCamelCase`.
- Prefer descriptive names over abbreviations; follow existing prefixes such as `X68…`.
- Use `X68Logger` (`debugLog("…", category: .input)`) instead of raw `print`/`NSLog`.

## Testing Guidelines
- There is currently no iOS UI test target; the automated coverage is the host-side core tests above. Always build Debug and Release and run the app to exercise core flows (boot, FDD/HDD load, input, rotation).
- When adding tests, use XCTest targets, name suites `*Tests`, and group them logically by feature (e.g., FileSystem, security, input).
- Keep tests deterministic and independent of ROM content paths; document any special setup in the PR description.

## Commit & Pull Request Guidelines
- Use clear, imperative commit messages (e.g., `Fix audio underrun on macOS`, `Refine FDD error handling`).
- Keep PRs focused on a small, coherent set of changes; update `README.md`/`ARCHITECTURE.md` when behavior or architecture changes.
- For UI or UX changes, include short notes and screenshots/video when possible.
- Never commit ROMs or other copyrighted assets; reference expected paths only.

## Security & Agent-Specific Notes
- Always validate user input and file formats; prefer using `X68Security` and existing validation helpers.
- Respect sandboxed file access patterns (FileSystem-based loading) and avoid introducing new global paths.
- AI/code agents should read this file plus `CLAUDE.md` before large refactors and avoid repository-wide rewrites or unsolicited style changes.

