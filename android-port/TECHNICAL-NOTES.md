# rt_px_par.c — ARM64 parallel PhysX collision staging: technical notes

Port of [UnhobbleX](https://github.com/villevu/UnhobbleX) `loader/par_280.c`
(MIT, Ville Vuorinen): multithreaded CPU PhysX for the PhysX 2.8.0 particle
collision stage, running on Meta Quest 3 (ARM64) as part of the Mirror's Edge VR
port (native ARM64 static recompilation of the GOG x86 game). Shipped in
Mirror's Edge VR 1.0.1-vr.

## Why the split is exact, not approximate

PhysX 2.x's per-shape collision routine writes nothing but the particles it is
working on: no cross-packet writes, no shared scratch that another packet reads.
That makes the split safe by construction:

- each collision packet's particle range can be cut into index ranges and handed
  to worker threads;
- every particle still meets its shapes in the original order;
- a packet that runs on one thread behaves exactly like the serial one.

No solver reordering, no approximation — same math, same results.

## Differences from upstream par_280.c

| | Upstream (Windows x86) | This port (Quest ARM64) |
| --- | --- | --- |
| Workers | Win32 threads | guest threads (`rt_thread_new`) running the x86 interpreter |
| Record lists / call frames | process memory | guest memory (`rt_heap_alloc`) |
| Guest memory access | direct | `ld16`/`st16`/`ld32`/`st32` accessors |
| FP mode | thread context | FCW/MXCSR snapshotted per job, restored on every worker |
| Threading primitives | SRW/condvar | `host_mutex_new`/`host_cond_new`/`host_thread_start` |

## Pipeline (per collision stage)

1. **Queue** — the generated wrappers call `rt_px_par_pkt` for every per-packet
   processor call (guest `0x212347D0` in Mirror's Edge). While the stage is
   open, each call's 13 arguments are recorded (`PxDef`), the `a7` local slot is
   snapshotted, and the packet is weighted by `rec_units` (particle-shape unit
   count over its record list). The wrapper consumes the args (`esp += 0x38`) so
   the game's `ret 0x34` caller sees a normal call.
2. **Plan** — at stage end (`rt_px_par_stage_end`, bracketing guest
   `0x21234880`): a per-fluid cost model (EMA of µs per particle-shape unit,
   LRU-16 keyed by the fluid/shape id) predicts total work; the target piece
   size is `pred / (threads * 4)` — deliberately over-split 4× — floored at
   100 µs. `ME_PC_PXPARUNIT` forces the piece size for testing.
3. **Narrow** — `rec_narrow` copies every record whose particle range meets the
   piece's `[s, t)` span into a guest arena, rewriting `count`/`first` to the
   clipped range. Pieces therefore carry their own narrowed record lists.
4. **Dispatch** — pieces are qsort'd heaviest-first; the game's physics thread
   runs pieces too, on a **private 4 MB call frame** (see pitfalls); helper
   threads pull pieces from an atomic counter (`__atomic_add_fetch`). Workers
   wake on a generation counter (`g_gen` + cond broadcast) and copy the physics
   thread's FCW/MXCSR per job.
5. **Adapt** — measured piece times feed the EMA cost model, so the piece size
   self-tunes per fluid scene over time. Diagnostics log every 5 s: stage calls,
   serial vs parallel µs/call, pieces, units, helpers, longest piece.

## Hook points (lifter side)

Two hooks per game, addresses specific to the PhysX build (here Mirror's Edge
GOG, PhysX 2.8.0):

- per-packet processor (guest `0x212347D0`) → DEFER hook wrapping
  `rt_px_par_pkt`; the lifter must also emit the original body as a callable
  function pointer:
  `void (*const rt_px_par_body_fn)(X86Ctx *X86_RESTRICT) = f_<entry>_body;`
- collision stage (guest `0x21234880`) → STAGE hook bracketing
  `rt_px_par_stage_begin` / `rt_px_par_stage_end`.

Other PhysX builds have different record layouts: 2.7.3 (Metro 2033, Mafia II,
Arkham Asylum, Cryostasis) and 2.8.3 need their own record constants — upstream
`loader/par_273.c` and `loader/par_283_tri.c` are the references for those.
The layout used here (PhysX 2.8.0 APEX collision record, `REC = 10`):
`{ u32 shape; u16; u16 count@6; u16 first@8 }`.

## Runtime services a port must provide

- `rt_thread_new(stack_size)` → guest thread with its own x86 context/stack,
  plus `rt_thread_bind`, `rt_thread_set_name`, `rt_thread_self`.
- host mutex/cond: `host_mutex_new`, `host_cond_new`, `host_cond_wait`,
  `host_cond_broadcast`, `host_lock`/`host_unlock`, `host_thread_start`.
- guest memory: `rt_heap_alloc`/`rt_heap_realloc`, `rt_ptr`, `ld16`/`st16`,
  `ld32`/`st32`, `host_ticks_ns`, `rt_log`/`rt_fatal`.
- `X86Ctx` with `esp`, `ecx`, `edx`, `fcw`, `mxcsr`.

## Knobs

- `ME_PC_PXPAR=<n>` — total threads (physics thread + n-1 helpers). Default 4;
  `1` (or `0`) forces the old serial staging (diagnostics/A-B testing).
- `ME_PC_PXPARUNIT=<u>` — force the piece size in particle-shape units.

## Pitfalls learned

1. **Private call frame for the physics thread.** Its own guest stack must not
   serve as the body's frame base, or the body grows into the game's live frames
   below the current `esp`. `rt_px_par.c` allocates a private 4 MB frame
   (`phys_E0`) and swaps `esp` around `run_loop`.
2. **FP mode parity.** Workers must copy the physics thread's FCW/MXCSR per job
   or floating-point results diverge (denormals, rounding) from the serial path.
3. **Re-entry.** A nested stage must not queue: the `g_busy` exchange guard
   falls back to serial (`g_calls_busy` counter) instead of double-freeing jobs.
4. **Heaviest-first dispatch.** qsort by weight before handing out pieces keeps
   the longest piece from stranding at the end.
5. **Over-split factor.** 4× target splitting with a 100 µs floor balances core
   load against per-piece overhead; the EMA cost model then adapts per fluid.
6. **Record narrowing must clip, not copy blindly.** `rec_narrow` rewrites
   `count`/`first` per piece; handing a worker the full record list would redo
   the whole range per piece.
