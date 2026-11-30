#pragma once
/* Sound output shared by the frontends: the emulated board makes 44.1 kHz in step with the emulated frames, the
 * host plays 44.1 kHz on its own clock. Instead of dropping or repeating whole blocks when the two drift (clicks,
 * crackle, and silent gaps after any slow frame), the stream is resampled by up to +-1 % so that the host queue
 * stays near a target. */
#include <stdint.h>
#include "emu_core.h"
typedef struct { uint32_t r; float frac; } PhAudio;   /* read position in g_aud (samples) */

/* queued: samples waiting in the host device; target: where to keep it. Writes up to max stereo samples to out
   and returns how many. */
static inline int ph_audio_take(PhAudio *a, int16_t *out, int max, int queued, int target) {
    uint32_t w = g_aud_w;
    if (w - a->r > AUD_N / 2) { a->r = w - 2048; a->frac = 0; }        /* far behind (paused, slow motion): resync */
    if (queued > target * 4) { a->r = w; a->frac = 0; return 0; }       /* far ahead: drop what is waiting */
    float k = (float)(queued - target) / (float)target; if (k > 1) k = 1; if (k < -1) k = -1;
    float ratio = 1.0f + 0.01f * k;                                      /* queue too full: read faster, write less */
    int n = 0;
    while (n < max && w - a->r >= 2) {
        const int16_t *s0 = &g_aud[(a->r % AUD_N) * 2], *s1 = &g_aud[((a->r + 1) % AUD_N) * 2];
        out[n * 2] = (int16_t)(s0[0] + (s1[0] - s0[0]) * a->frac);
        out[n * 2 + 1] = (int16_t)(s0[1] + (s1[1] - s0[1]) * a->frac);
        n++;
        a->frac += ratio;
        while (a->frac >= 1.0f) { a->frac -= 1.0f; a->r++; }
    }
    return n;
}
