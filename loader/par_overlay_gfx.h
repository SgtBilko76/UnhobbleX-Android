// par_overlay_gfx.h - the in-game half of the overlay (configuration, card refresh on the loader's background thread, Direct3D 9 drawing).
// The card itself comes from the portable core, par_overlay.c.  Design, options and limits: docs/OVERLAY.md.
#ifndef PAR_OVERLAY_GFX_H
#define PAR_OVERLAY_GFX_H

void par_overlay_init(const char* dir);       // reads par_overlay.txt / PXPAR_OVERLAY next to the loader; call once, before the background thread starts
void par_overlay_tick(void);                  // background thread, every ~100 ms: re-renders the card when it is due (cheap while the overlay is off)
int  par_overlay_wanted(void);                // render thread: non-zero while the overlay is on and has not failed
void par_overlay_draw9(void* device);         // render thread, from the Direct3D 9 Present hook, before the real Present.  No SEH in here: the caller wraps it
void par_overlay_fault(unsigned code);        // the caller caught an exception in par_overlay_draw9: put the device back as far as possible, switch the overlay off for good
void par_overlay_toggle(void);                // F8: overlay on/off
void par_overlay_cycle(void);                 // F7: simple/full
void par_overlay_move(void);                  // hotkey Ctrl+Alt+M: move the card to the next place round the screen's edge (corners and middles); the panel's picker can put it anywhere
void par_overlay_unavailable(unsigned status_code, const char* why);   // this game cannot show the overlay (e.g. par_nofps.txt): stop rendering cards, say why in the log;
                                              // status_code (PC_OVL_NO_FPS, PC_OVL_NO_HOOK, ...) is what the panel shows, and the switch (ParCtl.overlay_mode) goes to off
void par_overlay_frame9(void);                // render thread: a frame of the game's main window reached the Direct3D 9 Present hook (a game that renders with Direct3D 9 can show the overlay)
unsigned par_overlay_status(void);            // the PC_OVL_* code in ParCtl.overlay_status (par_overlay_state.h)

// ---- the Direct3D 10/11 path (par_overlay_dxgi.c), called from the DXGI Present hook in par_fps.c on the game's render thread
void par_overlay_draw_dxgi(void* swapchain, unsigned flags);   // before the real Present, once per frame of the main window: writes the card into the back buffer.  No SEH in here: the caller wraps it
void par_overlay_dxgi_probe(void* swapchain);  // while the status is NO_DXGI: looks at the back buffer again and brings the overlay back if it can take the card now.  No SEH in here either
void par_overlay_dxgi_fault(unsigned code);    // the caller caught an exception in one of the two: release what the frame holds, switch the overlay off for good

// ---- what the Direct3D 9 and the Direct3D 10/11 path share (par_overlay_gfx.c)
int  par_overlay_busy_enter(void);             // 1 when this thread may draw now: one draw at a time, whatever the API
void par_overlay_busy_leave(void);
void par_overlay_backbuffer(unsigned w, unsigned h);   // the size of the game's back buffer: the card is scaled to it, and the first card waits for it
void par_overlay_origin(int bw, int bh, int cw, int ch, int* x, int* y);   // where the image (cw x ch: the card and the unfolded part of the popup) goes on a back buffer of bw x bh: the position
                                               // ParCtl.overlay_pos names (corner, edge or anywhere), a margin away from the edges
int  par_overlay_showing(void);                // the overlay draws this frame: the card is on, or the mode popup is open (and the overlay has not failed and can work here)
int  par_overlay_card(const unsigned** px, int* w, int* h, unsigned* gen, int* lock_held);   // the part of the newest image to show this frame (card and the unfolded part of the popup) as 0xAARRGGBB
                                               // words in a private copy, valid until the next call; gen changes with the image.  0 = nothing to show.  Never waits
void par_overlay_unlock(int* lock_held);       // a fault handler's way to let go of the card lock if *lock_held says it is held

#endif
