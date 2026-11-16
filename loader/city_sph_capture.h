#ifndef CITY_SPH_CAPTURE_H
#define CITY_SPH_CAPTURE_H

#include <stdint.h>

#define CITY_FORCE_FILE "city_sph_force_capture.bin"
#define CITY_FORCE_MAGIC 0x31464355u
#define CITY_FORCE_MAX_PARTICLES 8192u
#define CITY_FORCE_MAX_SLOTS 16384u

typedef struct CityForceCapture {
    uint32_t magic, particles, slots, frame, mxcsr, x87;
    float params[17];
} CityForceCapture;

// Each record is followed by slots ten-byte buckets, particles uint16 indices,
// then the before and after arrays of particles 64-byte records each.

#endif
