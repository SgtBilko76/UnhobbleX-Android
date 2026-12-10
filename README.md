<p align="center"><img src="assets/branding/unhobblex.png" width="96" height="96" alt="UnhobbleX"></p>

# UnhobbleX

In many older games, CPU PhysX effects run on a single core. UnhobbleX spreads that work across several cores. A small control panel installs it, switches modes while you play, and shows whether the physics is actually running in parallel.

**This is a preview.** Whether it works depends on the exact game version and the PhysX build that comes with it. Start with the **UnhobbleX** mode; **UnhobbleX+** and **UnhobbleX Max** are experimental. Please review the known limitations below before reporting an issue.

Building from source, tests and releases are covered in [DEVELOPMENT.md](DEVELOPMENT.md).

## Install

1. Download the Windows package from the Releases page, extract it somewhere you'll keep it, and run **UnhobbleX.exe**. You don't need the source code, a compiler or Python.
2. Close any running games and open **Games / install**. Supported Steam, GOG, and Epic installations are detected automatically. For anything else, use **Browse for Game Folder...**.
3. Pick the setup action shown for each game, look over the changes and confirm. Setup backs up the original loader, adds the game's own PhysX runtime where needed, and turns on PhysX effects if it can find the game's settings.
4. On an NVIDIA card, set the PhysX processor to **CPU** in NVIDIA Control Panel (RTX 50-series cards run GPU PhysX only in the games on NVIDIA's list, and the others on the CPU). On any card, turn on PhysX effects in the game. Then press **Play**, or start the game as usual.
5. The panel connects on its own. **Ready to play** means the files are in place; **Working** means the loader has seen physics running in parallel. Go somewhere with PhysX effects to check.

UnhobbleX needs Windows, .NET Framework 4.x and Windows PowerShell. It has mostly been tested on Windows 11.

**Just installed the game?** Start it once so it writes its settings, close it, then press **Rescan Games**. If the panel can't read the effects setting, check it in the game yourself: "Ready" doesn't mean effects are on. Borderlands 2 needs PhysX Effects on Medium or High, Metro needs Advanced PhysX on, Mafia II needs APEX PhysX on Medium or High, and the Arkham games need PhysX on Normal or High.

**Borderlands 2's PhysX option greyed out on NVIDIA?** Switch the PhysX processor to the GPU for a moment, change the option in the game, then switch back to CPU.

## Supported games

UnhobbleX only patches PhysX builds it recognizes. Anything else is left untouched, and the Games page and `physx_loader.log` tell you why. Different game editions or patches can ship different PhysX builds; check the Games tab to verify your specific installation.

| Game | What it speeds up, and how well it's tested |
| --- | --- |
| Borderlands 2 (Steam) | Fluid collision and SPH. Checked against the original in a simulator and in an automated combat scene. UnhobbleX+ and Max are built in; nothing extra to download. |
| Metro 2033 (original Steam edition) | Fluid collision. Checked with the built-in benchmark. Redux isn't supported. |
| Metro: Last Light (original) | Fluid collision and cloth. Fluids have been tested in the game; cloth and long sessions need more testing. Redux isn't supported. |
| Batman: Arkham Asylum GOTY (Steam) | Particle and fluid collision, and cloth (see the caveat below). Setup uses the PhysX that comes with the game, which gets everything; the current NVIDIA PhysX gets collision only. SPH stays single-threaded. |
| Batman: Arkham City GOTY (Steam) | Particle and fluid collision, SPH and cloth. Matches the original in the simulator and runs in the game's benchmark. Experimental UnhobbleX+ simplifies dense smoke and updates cloth less often; it hasn't been checked by eye in normal play yet. |
| Mafia II Classic (Steam) | Fluid collision and cloth on the 2010 PhysX build that comes with the game (setup uses it). The newer 2024 build gets fluids only and has only been tested outside the game. |
| Mirror's Edge | Experimental particle collision threading. UnhobbleX Max adds action effects. Needs a recognized game executable as well as a recognized PhysX build. |
| Cryostasis Tech Demo | Particle and fluid collision and SPH on recognized PhysX 2.7.3 builds, with measured gains in the demo. Cloth stays single-threaded. |

For games that use the system-wide PhysX (Metro 2033, Mafia II, Arkham Asylum, Cryostasis), setup unpacks a private copy from the PhysX installer that came with the game, so everyone runs the same build. It doesn't install anything system-wide. Running on a PC that has never had PhysX installed hasn't been fully tested, and some games check for it themselves. For Last Light, keep its bundled PhysX and CUDA files together.

### What the UnhobbleX mode does and doesn't promise

The UnhobbleX mode (called Exact internally) aims to give the same physics result as the original for the same inputs and time steps. In the simulator, its results are compared byte for byte against the original. In a real game, though, a higher frame rate changes the time steps, so debris and other chaotic effects can land differently from one run to the next.

**Arkham cloth is still experimental.** The original cloth code carries a value from one contact to the next. The threaded code reproduces that in the cases tested, but not yet for every cloth setup, so don't treat the UnhobbleX mode as a bit-identical guarantee for Arkham cloth, or for combinations that haven't been tested. One deliberate difference: in Arkham Asylum, UnhobbleX wakes cloths the game leaves frozen in mid-air on CPU PhysX, as GPU PhysX does. An empty `par_noclothwake.txt` next to the loader turns that off.

Most testing so far has been on one Ryzen + NVIDIA PC. AMD and Intel graphics, exclusive fullscreen, Steam and RTSS overlays, long or non-English install paths and other Windows setups need more testing. You'll only see a gain where CPU PhysX is the bottleneck; a menu or a GPU-heavy scene may barely change.

## Modes and controls

| Mode | What it does |
| --- | --- |
| **1 · Original PhysX** | The game's own single-threaded PhysX, unchanged. |
| **2 · UnhobbleX** | The same physics on several CPU threads, with the same results where tested (see above). Effects look as they did originally. |
| **3 · UnhobbleX+** | Experimental, and different per game. Borderlands 2 keeps its stock particle amounts but runs goo more cheaply. Mafia II and both Arkham games get adaptive cloth; Arkham City also simplifies dense smoke and updates cloth less often. Metro: Last Light and Mafia II do less work for settled particles, and Cryostasis water uses fewer neighbours. Cloth and smoke can look and move differently. In Mirror's Edge it's the same as UnhobbleX. Borderlands 2 turns on Adaptive 60 FPS by default, which aims for 60 FPS but doesn't guarantee it. |
| **4 · UnhobbleX Max** | Borderlands 2 and Mirror's Edge only, and it changes gameplay. Borderlands 2 gets maximum particles, unlimited ammo and grenades, and flight/no-clip, with Adaptive 60 FPS off by default. Mirror's Edge gets extra glass, concrete and sparks on punches and barges, plus flight. Pick a lower mode to get normal movement and ammo back. |

The panel shows what each mode does for the game you're playing, under the mode buttons. If an effect stays on "waiting", its bridge may be missing. UnhobbleX+ and Max aren't remembered between launches; pick them again after the game starts. Files, scripts and logs use the internal names off, exact, enhanced and promax.

| Key | Action |
| --- | --- |
| F5 / F6 | Previous / next mode (F6 can go into UnhobbleX Max where it exists) |
| F8 | Show or hide the overlay |
| F7 | Switch the overlay between simple and full |

You can change these in **Live monitor → Extra settings → Keyboard shortcuts**: click a key to rebind it (Esc cancels), turn actions on or off, or reset them. Optional extras include Off / Exact (try Ctrl+Alt+P) and overlay position (Ctrl+Alt+M).

**Flight in UnhobbleX Max:** hold Space for a second to take off and rise, C to go down, Shift to boost, Ctrl to land, WASD to move. Flight has its own on/off switch and rebindable keys, and only works in Max with the game in focus.

Shortcuts are saved per Windows user and reach a running game within about half a second, even with the panel closed, as long as the game's loader is up to date (update it on Games / install and restart the game). **Enable panel shortcuts** turns the panel's global hotkeys on or off. To turn off the in-game keys entirely, put an empty `par_nokeys.txt` next to the installed loader. The game still sees the keys too: F5 is also Quick Save in Metro 2033.

**Threads.** The default is 12 physics threads on an 8-core / 16-thread CPU and 8 on other CPUs; the Metro games and Cryostasis start at 12 on any CPU that has that many. It's a good starting point, not always the fastest. Your own choice is kept. The limit is 32 threads, capped at what your CPU has. Windows decides where the threads run; there's no special handling for hybrid cores, X3D cache, NUMA or very large workstations, and Intel CPUs have seen little testing. UnhobbleX runs on Intel and AMD x86 CPUs, including 64-bit Windows running these 32-bit games. There's no ARM build.

**Measuring.** Live monitor shows frame times and physics load. To compare, use the same effects-heavy scene and settings in Original PhysX and UnhobbleX, a few times each. Frame rates vary significantly between encounters, so test the same scene multiple times when benchmarking.

## Extras

**Borderlands 2:** once set up, choose **3 · UnhobbleX+** or **4 · UnhobbleX Max** in Live monitor when you're in a level. If an earlier version installed a Mode 3 effects mod, **Update** removes it (the shared BL2 mod SDK and your other mods stay).

**Mirror's Edge:** setup also installs its experimental effects bridge and glass package for the recognized executable. UnhobbleX Max adds the action effects and flight.

**Mini-game:** the fifth tab is a small first-person physics playground: dominoes, a breakable goblet, cloth, a glass house, water, a workshop full of shelves and boxes to blast, several ammo types and a gravity-bomb grenade. Play it in the tab or in its own window; F11 toggles full screen. It runs on the open-source Jolt physics library plus this project's own threaded water and cloth, so it doesn't need PhysX or any game. It unpacks to `%LOCALAPPDATA%\UnhobbleX\minigame-independent` the first time; delete that folder to remove it.

**Test scenes and Benchmarks:** repeatable workloads for testing. You don't need them to play. Some are experimental or need an existing save. They change game files and settings temporarily and put them back afterwards, so let that finish before starting another run. Recording benchmark video needs ffmpeg.

## Update and remove

**Update:** close your games, run the newer UnhobbleX.exe and use **UnhobbleX update** or the actions on the Games page.

**Remove:** close the game and choose **••• → Remove UnhobbleX**. This restores the original loader (or removes the one UnhobbleX added), along with the private PhysX copies and bridges it installed. Shared SDKs and other mods are left alone. PhysX effects that setup turned on stay on; the previous settings files are kept next to them as `.unhobblex.bak` if you want to go back.

Steam's Verify can replace the loader with the original; just run setup again afterwards. If setup reports a failure, don't assume it worked: check that game's row, then retry, update or remove.

## Troubleshooting

| Problem | Try this |
| --- | --- |
| Windows won't let it write to the game folder | Close the game, accept the offer to restart as administrator, and retry. |
| Panel says "NVIDIA GPU PhysX" | The game is running PhysX on the graphics card, where UnhobbleX does nothing. Set the PhysX processor to CPU in NVIDIA Control Panel and restart the game. |
| No speed-up or no parallel activity | Turn on PhysX effects, set PhysX to CPU on NVIDIA, and go somewhere that actually uses them. Check the game's row and the loader log. |
| Unsupported build | The game's row explains why. Don't copy PhysX files from another game; new builds need their own support. |
| An effect is waiting or stopped | Borderlands 2: update its setup and restart. Mirror's Edge: check the executable is supported and update setup. Use mode 2 in the meantime. |
| Setup failed or was interrupted | The original backups are kept. Read the error, then retry or remove. Steam Verify can repair game files; run setup again after. |
| Windows warns about an unsigned download | Preview builds may be unsigned. Check you got it from the Releases page, and compare `Get-FileHash -Algorithm SHA256` on the ZIP with `SHA256SUMS.txt`. Don't turn off Windows protection. |

When reporting a problem, include the UnhobbleX version, game and edition, mode, the error or row text, your effects settings and steps to reproduce. `physx_loader.log` is next to the installed loader. Logs and screenshots can contain local paths or player names, so look them over before sharing. Please don't upload saves or game files.

## License

The project's code is MIT-licensed: [LICENSE](LICENSE). Third-party notices (the overlay font's Bitstream/DejaVu licence, the Stanford Bunny credit and Jolt Physics' MIT licence) are in [one file](loader/par_overlay_font.LICENSE.txt), shipped in the package as `THIRD_PARTY_NOTICES.txt`.

UnhobbleX isn't affiliated with NVIDIA or any game publisher. It patches your own installed PhysX in memory; no NVIDIA SDK or game files are included.
