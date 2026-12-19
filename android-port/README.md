# android-port — ARM64 / Meta Quest port of UnhobbleX's parallel PhysX

This directory carries the ARM64 (Meta Quest 3) port of UnhobbleX's multi-core
PhysX collision staging, extracted from the Mirror's Edge VR port so other Quest
ports can reuse it.

- `rt_px_par.c` — parallelises the PhysX 2.8.0 particle-collision stage across
  CPU cores. Port of upstream `loader/par_280.c` (MIT, Ville Vuorinen): the same
  algorithm, but the workers are guest threads of the x86-on-ARM interpreter
  instead of Win32 threads, and the record lists and call frames live in guest
  memory. Shipped in Mirror's Edge VR 1.0.1-vr (org.mirrorsedge.research).
- `TECHNICAL-NOTES.md` — how the split works, the hook points, the record
  layout, the runtime services a port must provide, and the pitfalls.

Upstream project: https://github.com/villevu/UnhobbleX (MIT). This fork keeps
the upstream Windows tool untouched; everything added here is ARM64-side.
