<p align="center"><img src="assets/branding/unhobblex.png" width="96" height="96" alt="UnhobbleX"></p>

# UnhobbleX

UnhobbleX spreads selected CPU PhysX work over several CPU cores in older games. A standalone control panel installs the loader, switches modes while you play, and shows whether physics work is actually running in parallel.

**Public preview.** Support depends on the exact game and PhysX core build. Start with the UnhobbleX mode; UnhobbleX+ and UnhobbleX Max are experimental. The compatibility limits below are part of the preview's support scope.

This README is the complete user guide. [DEVELOPMENT.md](DEVELOPMENT.md) covers building, tests and preparing a release. License texts are separate from these two guides.

## Installation

1. Download the Windows package from this repository's Releases page and extract it to a folder you can keep. Run **UnhobbleX.exe**. Normal play needs no source checkout, compiler or separate Python installation.
2. Open **Games / install**, review the games it finds in your Steam libraries, and choose the setup action shown. Steam libraries, GOG and Epic installs are found automatically; **Game missing? Choose a folder** handles any other location. Close the games before setup.
3. Review the proposed changes and confirm setup. The panel keeps the original loader, provisions the game's own PhysX runtime where supported, and enables effects where it can find the game's settings.
4. With an NVIDIA GPU, select **CPU** as the PhysX processor in NVIDIA Control Panel. With any GPU, enable the game's PhysX effects. Then press **Play**, or launch the game normally.
5. The panel connects automatically. **Ready to play** means setup is present; **Working** means the loader has recorded parallel physics work. Visit a scene with PhysX effects to confirm it.

Windows is required; validation so far has concentrated on Windows 11. The panel uses .NET Framework 4.x and Windows PowerShell. Other Windows configurations still need qualification.

**Newly installed game:** start it once to create its settings, close it, and check setup again. If the panel cannot read the effects setting, check it in the game yourself; Ready does not prove that effects are enabled. Borderlands 2 needs PhysX Effects Medium or High. Metro needs Advanced PhysX enabled; Mafia II needs APEX PhysX Medium or High.

If Borderlands 2's PhysX selector is greyed out on an NVIDIA machine, select the GPU as the PhysX processor temporarily, change the in-game option, then select CPU again before testing UnhobbleX.

## Compatibility

Only recognized PhysX cores are patched. An unrecognized core receives no acceleration; the Games page and `physx_loader.log` explain the result. Editions and newer runtimes can differ even when the game name is the same.

| Game | Current coverage and validation |
| --- | --- |
| Borderlands 2, Steam | Fluid collision and SPH; simulator state comparisons and automatic combat-scene validation. UnhobbleX+ and UnhobbleX Max run in the loader; no extra download. |
| Metro 2033, original Steam edition | Fluid collision; validated with the built-in benchmark and recognized system/bundled cores. Redux is outside this support scope. |
| Metro: Last Light, original edition | Fluid collision and cloth on its recognized bundled core. In-game fluid results exist; cloth integration and long-run stability need further validation. Redux is outside this support scope. |
| Batman: Arkham Asylum GOTY, Steam | Particle/fluid collision; cloth depends on the installed core. The recognized 2.8.1.51 core supports cloth, but exactness has the caveat below. Other mapped cores have reduced capabilities. SPH stays serial. |
| Batman: Arkham City GOTY, Steam | Particle/fluid collision and SPH on the recognized bundled core have matching simulator hashes and in-game coverage. UnhobbleX also schedules cloth work on worker threads, subject to the cloth caveat below. UnhobbleX+ reduces cloth solver effort, can update cloth less often, and approximates dense fluid interactions. Wider visual, gameplay and stability validation is pending. |
| Mafia II Classic, Steam | Fluid collision and cloth on the recognized 2010 core; the mapped 2024 core has fluids only and harness-only validation. Experimental cloth/debris enhancement is build-specific. |
| Mirror's Edge | Experimental particle-collision threading with stock effects in UnhobbleX and UnhobbleX+. UnhobbleX Max adds action effects and flight. Setup requires the recognized executable as well as its core. |
| Cryostasis Tech Demo | Recognized PhysX 2.7.3 cores: particle/fluid collision and SPH neighbour search, with measured in-demo gains. Cloth stays serial. |

For games using system PhysX, setup can extract a compatible private runtime from the installer supplied with the game. It does not install that runtime system-wide. A PC with no PhysX System Software at all has not yet completed the clean-machine validation matrix; some games may have their own prerequisite checks. Keep Last Light's own bundled core and CUDA runtime together.

### Limits of the UnhobbleX mode

The UnhobbleX mode (internally Exact) aims to preserve the original simulation for identical inputs and time steps. Tested simulator workloads compare state hashes against serial references. Faster frame rates change many games' time steps, so debris and other chaotic events can land differently during separate live runs.

**Arkham cloth remains experimental:** carried stack values in the original contact code create dependencies that are not fully reproduced by all parallel paths. Do not interpret the UnhobbleX mode as a completed bit-identical guarantee for that cloth path or for every untested shape/coupling combination.

Most validation has used one Ryzen/NVIDIA machine. AMD/Intel graphics, exclusive fullscreen, Steam/RTSS overlay combinations, non-ASCII/long installation paths and additional Windows environments need broader testing. Performance gains depend on the scene being CPU PhysX limited; an idle menu or a GPU-limited scene may show little change.

## Modes and controls

The Windows loader targets Intel/AMD x86 processors, including x64 Windows running the supported 32-bit games. There is no native ARM build. Each parallel physics pool supports up to 32 total threads (the calling thread plus up to 31 helpers); the panel also caps the selection at the logical processors visible to the process. Windows schedules the threads; there is no explicit hybrid-core, X3D-cache, NUMA or processor-group placement policy. Broad Intel and multi-group workstation validation remains outstanding.

The default is **12 physics threads on 8-core / 16-logical-processor CPUs** and normally **8 on other CPUs**, limited by available logical processors. Metro 2033, Metro: Last Light and the Cryostasis Tech Demo default to 12 wherever that many are available. The panel remembers the thread count per game, and setup preserves existing game startup files. Treat the default as a starting point for each scene.

| Mode | Behavior |
| --- | --- |
| **1 · Original PhysX** | The game's own single-threaded PhysX, unchanged. |
| **2 · UnhobbleX** | The same physics on several CPU threads, with results identical to the original for supported workloads; original effects remain the baseline. See the exactness limits above. |
| **3 · UnhobbleX+** | Experimental and game-specific. BL2 keeps stock particle budgets and uses cheaper goo simulation, with Adaptive 60 FPS enabled by default as a best-effort budget. Mirror's Edge threads stock particle collisions. Metro: Last Light and Mafia II can skip repeated collisions for settled particles. Mafia II and both Arkham games reduce cloth solver effort, which can change appearance and tearing. Cryostasis samples fewer SPH neighbours. |
| **4 · UnhobbleX Max** | BL2 and Mirror's Edge: even more effects, plus gameplay effects and tools. Changes gameplay: flight/no-clip and maximum effects; BL2 also gets unlimited ammunition/grenades and disables its adaptive budget by default. Select a lower mode to restore normal movement/ammo behavior. |

Files, scripts and logs keep the internal names off, exact, enhanced and promax. Read the description under the mode selector for the connected game. Some effects initialize after you enter a level. Select UnhobbleX+ or UnhobbleX Max again after restarting the game.

| Default key | Action |
| --- | --- |
| F5 / F6 | Previous / next available mode. F6 can advance into UnhobbleX Max where offered. |
| F8 | Toggle overlay visibility. |
| F7 | Switch simple/full overlay. |

Configure shortcuts in **Live monitor → Extra settings → Keyboard shortcuts**. Click a key to capture a replacement (Esc cancels), enable or disable each action, or reset individual keys / all shortcuts. Duplicate enabled assignments are rejected; keys reserved by Windows or another app show a warning. F5–F8 and UnhobbleX Max flight controls are enabled by default. Optional shortcuts include Off / Exact (suggested Ctrl+Alt+P) and overlay position (Ctrl+Alt+M). Pro Max flight controls have a separate enable switch and editable keys: hold Space for one second to take off/rise, C to descend, Shift to boost, Ctrl to cancel, and WASD to move. Flight requires Pro Max and game focus; other modes retain normal movement. Defaults restores flight controls to enabled, while saved custom bindings and explicit disable choices are preserved on startup.

Shortcuts save per Windows user and update the panel and updated game loaders within about half a second, including when the panel is closed. Update installed loaders on Games / install and restart games that use an older loader. The **Enable panel shortcuts** checkbox controls the panel's global registrations; each action's enable switch also controls its in-game shortcut. F5 is also Quick Save in Metro 2033. To disable the loader's main in-game shortcuts, create an empty `par_nokeys.txt` next to the installed loader. These shortcuts do not replace the game's own controls, which may still react to the same keys.

The Live monitor shows frame times and physics activity. Compare Original PhysX and UnhobbleX in the same effects-heavy scene, with matching settings and repeated runs. A performance number from one machine or a single combat encounter is not a general guarantee.

## Optional features

**BL2 enhancements:** setting up BL2 is enough: choose **3 · UnhobbleX+** or **4 · UnhobbleX Max** in Live monitor once you are in a level. A Mode 3 effects mod added by an earlier version is removed by **Update** (the shared BL2 mod SDK and unrelated mods stay).

**Mirror's Edge:** setup provisions the private glass package for the recognized executable. Choose **UnhobbleX Max** for extra glass on barges and takeoffs, glass and other effects on punches, and no-clip flight. If the Games page reports **Setup incomplete**, close the game and choose **Repair**.

**Mini-game:** the fifth tab runs a first-person physics playground with the Workshop, breakable props, cloth and water stations. Play in the tab or in its own window. Press **F11** to toggle full screen and **Esc** to release the mouse. Jolt runs rigid bodies alongside the project's own CPU water and cloth simulation. The mini-game runs without PhysX or another installed game. It unpacks to `%LOCALAPPDATA%\UnhobbleX\minigame-independent` on first play. Delete that folder to remove the unpacked copy.

**Test scenes and Benchmarks:** these are advanced, repeatable workloads rather than steps required for normal installation. Some scenes are experimental or require an existing save. Protected launchers temporarily change test files/settings and restore them after exit; let cleanup finish before starting another run. Optional benchmark video recording requires ffmpeg; normal setup and play do not.

## Update and remove

Download a newer package, close the games, and run its EXE. Review **UnhobbleX update** or the setup/update actions on the Games page. Installed files are compared against that panel's bundled files.

To remove the project from a game, close it and choose **••• → Remove UnhobbleX**. The original loader is restored; if the game originally used a system loader, UnhobbleX's added local loader is removed. Private extracted runtimes and owned bridges are removed; shared SDKs and unrelated mods are preserved.

Effects settings that setup enabled stay enabled. Their previous files are kept beside them as `.unhobblex.bak`. Keep those backups if you want to restore the settings manually.

Steam Verify can replace the loader with the game's original. Use setup again afterwards. If setup reports a failure, do not assume it completed: check the affected row and retry/update or remove the partial installation before continuing.

## Troubleshooting and support

| Problem | What to check |
| --- | --- |
| Windows blocks writing into a game folder | Accept the panel's offer to restart as administrator, then retry. Close the game first. |
| No speed-up / no parallel activity | Enable effects, select CPU PhysX on NVIDIA, and enter a scene that actually uses the mapped workload. Inspect the Games row and loader log. |
| Won't speed up / unsupported build | Check the Games row's details. Do not substitute an unrelated game's runtime. Unsupported builds need separate mapping and validation. |
| Enhancement waiting or stopped | For BL2, enter a level and check `physx_loader.log` if effects still fail to start. For Mirror's Edge Max, check executable support and use **Update** or **Repair** in Games / install, then restart the game. Use UnhobbleX (mode 2) while investigating. |
| Setup failed or was interrupted | Keep the original backups. Review the error, retry setup, or use Remove. Steam Verify can repair game files; set up UnhobbleX again afterwards. |
| Windows reports an unsigned download | Current preview builds may be unsigned. Verify the download source and checksum before deciding whether to run it; do not disable Windows protection globally. |

When reporting a problem, include the release version, game/edition, mode, relevant row/error text, effects settings and reproduction steps. `physx_loader.log` is next to the installed loader. Review logs and screenshots before sharing: they can contain local paths or player information. Do not upload saves or game/runtime binaries.

## License

Project code uses the [MIT license](LICENSE). The Windows package combines the overlay font license, Stanford Bunny credit and Jolt Physics MIT license in `THIRD_PARTY_NOTICES.txt`. The source has the [font and bunny notices](loader/par_overlay_font.LICENSE.txt) and a separate Jolt license at `assets/licenses/Jolt.LICENSE.txt`.

UnhobbleX is independent of NVIDIA and the game publishers. It patches the user's own installed runtime in memory; vendor SDKs and game/runtime binaries are not part of this source export.
