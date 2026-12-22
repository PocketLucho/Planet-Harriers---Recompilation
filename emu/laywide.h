/* Widescreen "clean edges" analysis of the 2D layers, shared by the Vulkan and Direct3D 11 renderers. */
#pragma once
#include <stdint.h>

/* a layer drawn over the 3D whose left and right columns are opaque (almost) top to bottom is a full-screen 4:3
 * picture (title screen): its edge columns would otherwise be stretched over the 16:9 sides */
static inline int layer_fullscreen(const uint16_t *lay640x960, uint32_t ena, uint32_t direct) {
    for (int l = 0; l < 2; l++) {
        if (!(ena & direct & (1u << l))) continue;
        const uint16_t *L = lay640x960 + 640 * 480 * l; int n = 0;
        for (int y = 0; y < 480; y++) n += (L[y * 640] >> 15) & (L[y * 640 + 639] >> 15);
        if (n >= 470) return 1;
    }
    return 0;
}

/* clean edges: an edge column is extended over the 16:9 side only if it is smooth (a plain backdrop such as the
 * white of the SEGA logo screen) and covers at least half the height; detailed pictures (title, stage previews)
 * and small or sliding graphics are clipped to the 4:3 area instead of turning into stripes */
static inline uint32_t layer_smear_mask(const uint16_t *lay640x960, uint32_t ena) {
    uint32_t m = 0;
    for (int l = 0; l < 2; l++) {
        if (!(ena & (1u << l))) continue;
        const uint16_t *L = lay640x960 + 640 * 480 * l;
        for (int sd = 0; sd < 2; sd++) {
            int x = sd ? 639 : 0, n = 0, jumps = 0, prev = -1;
            for (int y = 0; y < 480; y++) {
                uint16_t p = L[y * 640 + x];
                if (!(p >> 15)) { prev = -1; continue; }
                n++;
                if (prev >= 0) { int d = 0; for (int c = 0; c < 15; c += 5) { int a = (p >> c) & 31, b = (prev >> c) & 31; d += a > b ? a - b : b - a; }
                                 if (d > 3) jumps++; }
                prev = p;
            }
            if (n >= 240 && jumps * 20 < n) m |= 1u << (l * 2 + sd);
        }
    }
    return m;
}

