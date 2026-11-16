// Compile the project's real portable overlay/font once into the mini-game.
// The D3D injection / Present-hook module is deliberately not linked here.
#define _CRT_SECURE_NO_WARNINGS
// The mini-game runs Jolt, not PhysX: the overlay's wording says so.
#define OVL_ENGINE_NAME "JOLT"
#define OVL_ORIGINAL_NAME "CRIPPLED"
#define OVL_LEVEL0_LINE "JOLT ON ONE THREAD"
#define OVL_EXACT_DETAIL "RESULTS IDENTICAL TO ONE THREAD"
#define OVL_ORIGINAL_PHYSX_LABEL "CRIPPLED - SINGLE THREAD"
#define OVL_PLAYGROUND_PHYSX_FPS 1
double pg_overlay_step_ms = 0;
#pragma warning(push)
#pragma warning(disable:4457)
#include "../../loader/par_overlay.c"
#pragma warning(pop)
const unsigned char* pg_overlay_glyph(int bold,int pixels,int character,int* x,int* y,int* w,int* h,int* advance){
    const OvlGlyph* g=glyph_get(bold,pixels,character);*x=g->x0;*y=g->y0;*w=g->w;*h=g->h;*advance=adv_of(pixels);return g->a;
}
