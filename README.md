<p align="center"><img src="assets/branding/unhobblex.png" width="96" height="96" alt="UnhobbleX"></p>

# UnhobbleX

Many PhysX games from around 2010 run all their CPU physics effects, such as debris, fluids and cloth, on a single core. In heavy scenes that one core holds the whole game back. UnhobbleX spreads the same physics across your other cores, with the same effects.

**[Download the latest release](https://github.com/villevu/UnhobbleX/releases/latest)** · Windows · free and open source (MIT) · early preview

<p align="center"><img src="assets/readme/metro-2033-comparison.jpg" width="100%" alt="Metro 2033's built-in benchmark side by side: Original PhysX on the left, UnhobbleX on the right, with frame-rate charts below"><br><sub>Metro 2033's built-in benchmark, recorded on the same PC in both modes. Average over the whole run: 59 fps with the game's own PhysX, 146 fps with UnhobbleX.</sub></p>

This tool is a work in progress. So far I have been testing it on my Intel iGPU laptop and my very old AMD PC (Phenom X3 + HD 4650), along with my main PC with Ryzen + Nvidia, so far everything seems to work. Best to start with the **UnhobbleX** mode; **UnhobbleX+** and **UnhobbleX Max** are experimental. Read the [known limits](#what-the-unhobblex-mode-does-and-doesnt-do) before reporting an issue.

## Does it help?

It helps when CPU PhysX is what's holding the frame rate back: effects-heavy scenes with the game's PhysX effects turned up. Menus and GPU-heavy scenes may barely change.

Measured on the development PC: Ryzen 7 3700X (8 cores / 16 threads), NVIDIA graphics with PhysX set to the CPU, Windows 11.

| Game | Test | Original PhysX | UnhobbleX |
| --- | --- | --- | --- |
| Metro 2033 | Built-in Frontline benchmark, whole run | 59 fps | 146 fps |
| Borderlands 2 | A recorded fight in The Fridge, replayed in each mode | 33 fps | 74 fps (100 with UnhobbleX+) |
| Metro: Last Light | Built-in benchmark, heaviest stretch | 24 fps | 39 fps |
| Cryostasis Tech Demo | The demo, alternating on and off | 14.5 fps | 76.2 fps |

<p align="center"><img src="assets/readme/borderlands-2-comparison.jpg" width="100%" alt="Borderlands 2 side by side in Original PhysX, UnhobbleX and UnhobbleX+, with frame-rate charts below"><br><sub>Borderlands 2: the same recorded fight in Original PhysX, UnhobbleX and the experimental UnhobbleX+.</sub></p>

The panel has a **Benchmarks** tab, so you can run the same comparison on your own PC.

## Install

1. Download the Windows ZIP from the [Releases page](https://github.com/villevu/UnhobbleX/releases), extract it to a folder you'll keep (not inside Program Files), and run **UnhobbleX.exe** from there. Keep the `UnhobbleX-files` folder next to it: it holds the PhysX loader, the test scenes and the mini-game. You don't need the source code, a compiler or Python.
2. **On an NVIDIA card, set the PhysX processor to CPU** in NVIDIA Control Panel. On the GPU, UnhobbleX has nothing to speed up. (RTX 50-series cards run GPU PhysX only in the games on NVIDIA's list and the rest on the CPU anyway.)
3. Close any running games and open **Games / install**. Steam installs are found automatically, and GOG and Epic ones should be too, although that hasn't been tested on real installs yet. For anything else, use **Browse for Game Folder...**.
4. Pick the setup action shown for each game, look over the changes and confirm. Setup backs up the original loader, adds the game's own PhysX runtime where needed, and turns on PhysX effects if it can find the game's settings.
5. Make sure PhysX effects are on in the game, then press **Play** or start the game as usual. The panel connects on its own: **Ready to play** means the files are in place, and **Working** means the loader has seen physics running in parallel.

UnhobbleX needs Windows, .NET Framework 4.x and Windows PowerShell. It has mostly been tested on Windows 11.

**Just installed the game?** Start it once so it writes its settings, close it, then press **Rescan Games**. If the panel can't read the effects setting, check it in the game yourself: "Ready" doesn't mean effects are on. Borderlands 2 needs PhysX Effects on Medium or High, Metro needs Advanced PhysX on, Mafia II needs APEX PhysX on Medium or High, and the Arkham games need PhysX on Normal or High.

**Borderlands 2's PhysX option greyed out on NVIDIA?** Switch the PhysX processor to the GPU for a moment, change the option in the game, then switch back to CPU.

## Supported games

UnhobbleX only patches PhysX builds it recognizes. Anything else is left untouched, and the Games page and `physx_loader.log` tell you why. Different editions or patches of a game can ship different PhysX builds, so check the Games tab for your own install.

| Game | What it speeds up, and how well it's tested |
| --- | --- |
| Borderlands 2 (Steam) | Fluid collision and SPH. Checked against the original in a simulator and in an automated combat scene. UnhobbleX+ and Max are built in; nothing extra to download. |
| Metro 2033 (original Steam edition) | Fluid collision. Checked with the built-in benchmark. Redux isn't supported. |
| Metro: Last Light (original) | Fluid collision and cloth. Fluids have been tested in the game; cloth and long sessions need more testing. Redux isn't supported. |
| Batman: Arkham Asylum GOTY (Steam) | Particle and fluid collision, and cloth (see the caveat below). Setup uses the PhysX that comes with the game, which gets everything; the current NVIDIA PhysX gets collision only. SPH stays single-threaded. |
| Batman: Arkham City GOTY (Steam) | Particle and fluid collision, SPH and cloth. Matches the original in the simulator and runs in the game's benchmark. Experimental UnhobbleX+ simplifies dense smoke and updates cloth less often; it hasn't been checked by eye in normal play yet. |
| Mafia II Classic (Steam) | Fluid collision and cloth on the 2010 PhysX build that comes with the game (setup uses it). The newer 2024 build gets fluids only and has only been tested outside the game. |
| Mafia II Public Demo (Steam) | The same 2010 PhysX build as Mafia II Classic. Modes 1 to 3 have been checked in the opening mission. |
| Mirror's Edge | Experimental particle collision threading. UnhobbleX Max adds action effects. Needs a recognized game executable as well as a recognized PhysX build. |
| Cryostasis Tech Demo | Particle and fluid collision and SPH on recognized PhysX 2.7.3 builds, with measured gains in the demo. Cloth stays single-threaded. |

For games that use the system-wide PhysX (Metro 2033, Mafia II, Arkham Asylum, Cryostasis), setup unpacks a private copy from the PhysX installer that came with the game, so everyone runs the same build. It doesn't install anything system-wide. Running on a PC that has never had PhysX installed hasn't been fully tested, and some games check for it themselves. For Last Light, keep its bundled PhysX and CUDA files together.

### What the UnhobbleX mode does and doesn't do

The UnhobbleX mode (called Exact internally) tries to give the same physics results as the original for the same inputs and time steps. Originally I started this project just to see how far I could actually push Physx with proper multithreading while retaining all the original math and systems otherwise. In a real game, though, a higher frame rate changes the time steps, so debris and other chaotic effects can land differently from one run to the next.

The Batman games are still a bit wip. Most of the effects work well, but there's still some frame spikes. Need more investigating. Also in Arkham Asylum, UnhobbleX wakes cloths the game leaves frozen in mid-air on CPU PhysX, as GPU PhysX does. An empty `par_noclothwake.txt` next to the loader turns that off.

## Modes and controls

| Mode | What it does |
| --- | --- |
| **1 · Original PhysX** | The game's own single-threaded PhysX, unchanged. |
| **2 · UnhobbleX** | The same physics on several CPU threads, with the same results where tested. Effects look as they did originally. |
| **3 · UnhobbleX+** | Experimental, and different per game. Borderlands 2 keeps its stock particle amounts but runs some effects more cheaply. Mafia II and both Arkham games get adaptive cloth; Arkham City also optimizes smoke and cloth further. Metro: Last Light and Mafia II use adaptive particle sleeping when not moving. Cryostasis water uses fewer neighbours, though the fluid particles systems are still a bit wip. |
| **4 · UnhobbleX Max** | Only supported for a few games atm (Borderlands 2 and Mirrors Edge). Borderlands 2 gets maximum particles, unlimited ammo and grenades, and flight/no-clip. Mirror's Edge gets extra glass + sparks on punches and barges, plus flight / noclip. Keep it to single-player, and pick a lower mode to get normal movement and ammo back. |

The panel shows what each mode does for the game you're playing, under the mode buttons. If an effect stays on "waiting", its bridge may be missing. UnhobbleX+ and Max aren't remembered between launches; pick them again after the game starts.

| Key | Action |
| --- | --- |
| F5 / F6 | Previous / next mode (F6 can go into UnhobbleX Max where it exists) |
| F8 | Show or hide the overlay |
| F7 | Switch the overlay between simple and full |

<details>
<summary><b>More about shortcuts, flight and threads</b></summary>

You can change the keys in **Live monitor → Extra settings → Keyboard shortcuts**: click a key to rebind it (Esc cancels), turn actions on or off, or reset them. Optional extras include Off / Exact (try Ctrl+Alt+P) and overlay position (Ctrl+Alt+M).

**Flight in UnhobbleX Max:** hold Space for a second to take off and rise, C to go down, Shift to boost, Ctrl to land, WASD to move. Flight has its own on/off switch and rebindable keys, and only works in Max with the game in focus.

Shortcuts are saved per Windows user and reach a running game within about half a second, even with the panel closed, as long as the game's loader is up to date (update it on Games / install and restart the game). **Enable panel shortcuts** turns the panel's global hotkeys on or off. To turn off the in-game keys entirely, put an empty `par_nokeys.txt` next to the installed loader. The game still sees the keys too: F5 is also Quick Save in Metro 2033.

**Threads.** The default is 12 physics threads on an 8-core / 16-thread CPU and 8 on other CPUs; the Metro games and Cryostasis start at 12 on any CPU that has that many. It's a good starting point, not always the fastest. Your own choice is kept. The limit is 32 threads, capped at what your CPU has. Windows decides where the threads run; there's no special handling for hybrid cores, X3D cache, NUMA or very large workstations. UnhobbleX runs on Intel and AMD x86 CPUs, including 64-bit Windows running these 32-bit games.

**Measuring.** Live monitor shows frame times and physics load. To compare, use the same effects-heavy scene and settings in Original PhysX and UnhobbleX, a few times each. Frame rates vary a lot between fights, so repeat the same scene when benchmarking if you need reliable results.

Files, scripts and logs still use the internal mode names off, exact, enhanced and promax.

</details>

## FAQ

**Does it change how my games look?** Not in the UnhobbleX mode: the effects are the game's own, and the physics give the same results where tested. UnhobbleX+ and Max can look different.

**What does it change on my PC?** Setup puts its own PhysX loader in the game's folder after backing up the original, and adds a private copy of the game's PhysX where needed. Nothing is installed system-wide, and **Remove UnhobbleX** puts the original loader back. Everything else UnhobbleX keeps (settings, benchmark runs) stays in an `UnhobbleX-data` folder next to UnhobbleX.exe.

**Do I need an NVIDIA card?** No. UnhobbleX speeds up PhysX running on the CPU, which is what these games use without an NVIDIA card. Most testing so far has been with NVIDIA graphics, though.

**Is it safe to use online?** These are older games, and as far as we know none of them use competitive anti-cheat. UnhobbleX Max gives you unlimited ammo and flight, so maybe don't use it in co-op with other people.

**Why does Windows warn about the download?** The builds aren't signed (I'm cheap). Download only from the Releases page and check the ZIP against `SHA256SUMS.txt` (see Troubleshooting).

## Extras

**Borderlands 2:** once set up, choose **3 · UnhobbleX+** or **4 · UnhobbleX Max** in Live monitor when you're in a level. If an earlier version installed a Mode 3 effects mod, **Update** removes it (the shared BL2 mod SDK and your other mods stay).

**Mirror's Edge:** setup also installs its experimental effects bridge and glass package for the recognized executable. UnhobbleX Max adds the action effects and flight.

**Mini-game:** the fifth tab is a small first-person physics playground I had originally built a long time ago in Blender's Game Engine, for a small demo game on my YouTube when I made my first video about the problems with Physx (www.youtube.com/watch?v=WtfTqV2ZPO0). This new version is much improved though. Play it in the tab or in its own window. F11 toggles full screen. It runs on the open-source Jolt physics library (original was Bullet physics) plus this project's own threaded water and cloth, so it doesn't need PhysX. It comes in the `UnhobbleX-files` folder.

**Test scenes and Benchmarks:** repeatable testing runs. You don't need them to play. Some are experimental or need an existing save. They change game files and settings temporarily and put them back afterwards, so let that finish before starting another run. Recording benchmark video needs ffmpeg.

## Update and remove

**Update:** close your games, extract the newer ZIP over your UnhobbleX folder (your `UnhobbleX-data` folder stays), run UnhobbleX.exe and use **UnhobbleX update** or the actions on the Games page.

**Remove:** close the game and choose **••• → Remove UnhobbleX**. This restores the original loader (or removes the one UnhobbleX added), along with the private PhysX copies and bridges it installed. Shared SDKs and other mods are left alone. PhysX effects that setup turned on stay on; the previous settings files are kept next to them as `.unhobblex.bak` if you want to go back.

**Remove completely:** press **Remove all** on the Games page first, then delete the UnhobbleX folder. UnhobbleX keeps nothing in AppData or the registry. In the game folders, Remove leaves only its backup of the original loader (`PhysXLoader.dll.orig`) and the `.unhobblex.bak` settings copies. If you set PhysX to the CPU for UnhobbleX, you can switch it back in NVIDIA Control Panel.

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
| Windows warns about an unsigned download | The builds are unsigned for now. Check you got it from the Releases page, and compare `Get-FileHash -Algorithm SHA256` on the ZIP with `SHA256SUMS.txt`. Don't turn off Windows protection. |

When reporting a problem, include the UnhobbleX version, game and edition, mode, the error or row text, your effects settings and steps to reproduce. `physx_loader.log` is next to the installed loader. Logs and screenshots can contain local paths or player names, so look them over before sharing. Please don't upload saves or game files.

## Building from source

Building, tests and releases are covered in [DEVELOPMENT.md](DEVELOPMENT.md).

## License

The project's code is MIT-licensed: [LICENSE](LICENSE). Third-party notices (the overlay font's Bitstream/DejaVu licence, the Stanford Bunny credit and Jolt Physics' MIT licence) are in [one file](loader/par_overlay_font.LICENSE.txt), shipped in the package as `THIRD_PARTY_NOTICES.txt`.

UnhobbleX isn't affiliated with NVIDIA or any game publisher. It patches your own installed PhysX in memory; no NVIDIA SDK or game files are included.