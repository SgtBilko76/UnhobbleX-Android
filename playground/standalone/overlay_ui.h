#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include "../../loader/par_overlay.h"
extern double pg_overlay_step_ms;
const unsigned char* pg_overlay_glyph(int bold,int pixels,int character,int* x,int* y,int* w,int* h,int* advance);
#ifdef __cplusplus
}
#endif
