# UnhobbleX development and release guide

[README.md](README.md) is the complete user guide, including setup, supported games, modes and current limitations. Keep all public user-facing instructions there. This document covers source builds, tests, the release boundary and manual publication.

The public export deliberately contains exactly these two Markdown guides. Historical notes, individual audits, raw measurements and work-in-progress documents stay in the private working repository. License texts remain separate.

## Build

Use Windows with Visual Studio 2022 and the Desktop development with C++ workload. The loader is 32-bit native code; the WinForms panel targets .NET Framework 4.x and uses Windows PowerShell for its embedded scripts. Development and release validation have concentrated on Windows 11.

From the source root:

```bat
BuildAll.bat
```

For a noninteractive build use `BuildAll.bat --no-pause`. It builds the loader first, then the panel, and updates `dist/UnhobbleX.exe` after both builds succeed. Use a regular command prompt so the loader script can select the x86 compiler. To build a preview beside a running panel, first build `loader/build.bat`, then run `tools/UnhobbleX/build.bat UnhobbleX.preview.exe`.

No NVIDIA SDK or game binaries are needed to build the public application. The SDK-based simulator and game integration harnesses used during research are not included in this minimal export. Their absence means the public checks below do not certify every physics path.

## Source layout

| Path | Purpose |
| --- | --- |
| `loader/` | Native loader, core-specific hooks, scheduling, effects bridges, telemetry and overlay. |
| `tools/UnhobbleX/` | Panel, game discovery/setup, mode logic, scenes and benchmarks. |
| `SceneCatalog.json` and `scripts/` | Scene definitions, setup/launch helpers and recorded demo takes embedded in the panel (required source even though end users run one EXE), plus the few synthetic regression tests the release checks run. |
| `assets/` | Branding, sounds, mini-game meshes and arena art, and the Jolt license. |
| `playground/` | Standalone mini-game, CMake build, shared simulation code and self-tests. |
| `release/` | Explicit source allowlist and package verification helpers. |

Core identities and safeguards live in the native handlers and `tools/UnhobbleX/Games.cs`. An unrecognized PhysX build should stay on the original path. Keep original/Exact scheduling separate from cosmetic approximation and gameplay-changing modes. The panel/loader shared-memory offsets and version must stay synchronized.

Mirror's Edge shard sleep is experimental and off by default. To test it, set `PXPAR_ME_SHARD_SLEEP=1` in the game process environment before launch and select UnhobbleX+ (mode 3). Use `PXPAR_ME_SHARD_SLEEP=2` to gather diagnostics with collision sleep disabled. The loader checks the game and the core before installing the hook.

The README's compatibility table is the public support statement. Update it when core coverage, validation status, modes, installation behavior or hotkeys change. Do not copy claims from older private audits into a release without reconciling later results.

## Mini-game tab

The panel's fifth tab, **Mini-game**, hosts a native OpenGL physics playground as a child of the tab or in its own window. It runs on [Jolt](https://github.com/jrouwe/JoltPhysics) for rigid bodies and collision. Water and cloth use this project's own CPU code. The mini-game runs without PhysX or another installed game. To build it, use CMake, Ninja and Visual Studio. CMake fetches Jolt at the pinned commit. The Windows build links the Visual C++ runtime statically so the mini-game can launch without a separate Visual C++ Redistributable installation.

The tab shows one state at a time: ready, preparing, starting, playing (in the tab or in a separate window), closing, closed, or the reason it cannot start (not included in this build, not built yet in a checkout, or another install, test scene or benchmark is running).

It runs in one of two ways.

- **End users:** the game and its content are embedded in the panel as `MiniGame.*` resources. `MiniGamePackage` (`tools/UnhobbleX/MiniGame.cs`) stages them in `%LOCALAPPDATA%\UnhobbleX\minigame-independent`, together with Jolt's licence, on first play and starts the game directly, with no PowerShell and no source checkout. Delete that folder to remove the copy.
- **Development checkout:** when `playground\independent\build.bat` is found near the exe, the panel runs `playground\build\StandalonePlayground.exe` if it exists, so it is always the code you just built. Set `UNHOBBLEX_MINIGAME_EMBEDDED=1` to force the end-user path.

Build the game with `playground\independent\build.bat`. It writes `playground\build\StandalonePlayground.exe`, and the same CMake project builds the self-tests (`--self-test` and `--graphics-test` on the exe, and `ctest` in `playground\build\independent-ninja`). The game finds its art relative to its own folder, so it runs from `playground\build`.

The arena and its sky and grass textures live in `assets/minigame/arena/`. The weapon rig and bunny mesh live in `assets/3d/`. The prebuilt game executable is a binary input to the release command, because building it needs a network fetch (Jolt). Pass it with `--standalone-exe`, as shown below. The packager scans it, embeds it and records its SHA-256 in `release.json`. A panel built without it still works and reports the mini-game as not included. Jolt's MIT licence is kept in `assets/licenses/Jolt.LICENSE.txt` and ships both next to the game and inside `THIRD_PARTY_NOTICES.txt`.

## Public checks

Install Python 3.10 or newer and Git for these development checks. Neither is required for ordinary end-user play.

```bat
python -B -m unittest discover -s scripts -p test_release.py
python -B -m unittest discover -s scripts -p test_release_privacy.py
powershell -NoProfile -ExecutionPolicy Bypass -File release/run_checks.ps1
```

The Python tests check publication boundaries, the two-doc policy, source snapshot identity, missing inputs, broken links, failed builds, privacy redaction and archives. Windows checks exercise synthetic game discovery and mode/protocol behavior. They do not launch or modify real games. Temporary fixtures stay under ignored test results.

After building, shortcut regressions can be checked with `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/test_shortcuts.ps1` and `scripts/build_shortcuts_test.bat`. They use isolated settings files and synthetic key states, covering key capture, duplicate rejection, enable/reset controls, persistence, modifier matching and native configuration reloads. They do not send desktop keyboard input or modify game settings. The panel and loader share the IDs and file format documented in `tools/UnhobbleX/Shortcuts.cs` and `loader/par_shortcuts.h`; keep their defaults synchronized. Existing loaders need updating and games restarting before configurable shortcuts apply.

In the larger private development checkout, do not run unrestricted test discovery as a substitute for these checks: some historical test scripts require proprietary runtimes or perform integration work at import time.

Physics equivalence requires serial-reference state comparisons on the appropriate runtime/workload. Live performance also needs repeated matching scenes: faster frame rates change inputs/timesteps, and combat varies between runs. Keep diagnostics separate from timing, and verify that hooks actually performed parallel work. The known Arkham cloth exactness gap remains a release limitation until resolved or conservatively gated.

## Prepare a local release candidate

Commit the reviewed changes in the clean preview repository, choose the version, then run from a regular command prompt:

```bat
playground\independent\build.bat
python tools/release.py --version 0.1.0-preview.1 --ref HEAD --standalone-exe playground/build/StandalonePlayground.exe
```

The version is an example; choose the actual release version before publication. For an explicit review of uncommitted allowed files:

```bat
python tools/release.py --version 0.1.0-preview.1 --working-tree
```

Build the standalone EXE from the same snapshot selected for the release. Pass it with `--standalone-exe` in either form. If you omit that input, the packaged panel reports that the mini-game is unavailable.

A working-tree candidate is marked as requiring review. It does not imply the current changes were committed. The committed form reads the allowlist and every file from the selected commit, even if unrelated working files have changed.

The command creates a new `dist/releases/<version>/` directory and refuses to reuse existing output. Use `--output <new-directory>` for another local candidate. It performs no uploads, pushes, history rewrites, downloads or game installation.

It performs these steps:

1. Read the exact paths in [release/source-files.txt](release/source-files.txt). No folder globs or Git history are exported.
2. Require exactly `README.md` and `DEVELOPMENT.md` as public Markdown docs, and check their local links and heading targets.
3. Freeze and hash allowed source bytes, then run the privacy guard on the actual export.
4. Build the native loader and versioned panel from a separate fresh copy, stopping on failure.
5. Derive expected embedded resources from the panel build command. Extract them without executing the panel, compare their hashes to the build inputs, and check executable version/product metadata.
6. Scan the binaries/resources and run the public checks.
7. Create source and Windows ZIPs with checksums, scan those archives, and expose the final upload folder only after all steps pass.

The Windows ZIP contains the executable, user guide, project license, third-party notice, release identity and checksums. It contains no source tools or SDKs. Its EXE embeds its loader and required scripts. ffmpeg video capture remains a separate feature-specific dependency.

Release identity records the requested version, an aggregate source hash and executable hash. The executable's product/file version identifies the package; its informational version includes the source fingerprint. A source build is not promised to reproduce byte-identical executables across compiler/toolchain versions.

## Review the output and publish manually

| Output | Intended use |
| --- | --- |
| `source/` | Allowlisted files exported from the selected commit for review and distribution. |
| `artifacts/` | Only the named source ZIP, Windows ZIP and their checksum file, ready for manual upload after review. |
| `private/` | Build copies, logs, extracted resources and audit evidence. Keep this directory local. |

A failed candidate has no final `artifacts/` upload directory. Inspect its local logs, fix the source and use a new output directory. Do not upload the entire parent directory or older contents of `dist/`.

Before publication, inspect the two guides and final file lists, run an independent secret scanner, and look through any published media for private information. Test the exact packaged EXE outside the checkout on a clean account, including fresh game settings, missing system PhysX, standard-user setup in a protected folder and the elevation retry. Cover interrupted or failed setup, offline optional downloads, existing mods, update, removal, Steam Verify or reinstall, multiple Steam libraries, and non-ASCII paths. Record outcomes for each supported game, core and mode, including combinations that remain unverified.

To check a downloaded ZIP with Windows PowerShell, compare `Get-FileHash -Algorithm SHA256 <archive.zip>` with `SHA256SUMS.txt`. The Windows ZIP also contains checksums for its individual files.

This preview repository started with a fresh root commit from the allowlisted source. Keep using this history for publication. Verify the GitHub destination and the branches and tags you intend to publish before pushing. The full development history stays in the separate private checkout.

## Maintain the boundary

Add/remove individual paths in `release/source-files.txt` when real dependencies change. Keep the two public guides canonical; do not export the private `docs/` folder or concatenate old notes automatically. If an optional tool becomes part of the public workflow, explicitly include its dependencies and document it in one of these guides.

The privacy guard detects common private paths, tokens, account identifiers and forbidden outputs. It does not prove the absence of arbitrary private data or unknown secrets. Commit/index scans also do not cover unstaged or untracked bytes; the release command scans the frozen export instead. Logs and source hash inventories stay in local release evidence.

Project code uses [LICENSE](LICENSE). Keep the [overlay font license and Stanford Bunny credit](loader/par_overlay_font.LICENSE.txt) and the [Jolt Physics license](assets/licenses/Jolt.LICENSE.txt) in source. The packager combines them in `THIRD_PARTY_NOTICES.txt`.
