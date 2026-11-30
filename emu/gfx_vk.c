#include <math.h>
/* Vulkan output: builds the vertex list from the CP state and draws it every frame.
 * Headless mode (tests): VKDUMP=<every N frames> writes vkframes/v_<frame>.png. */
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include "gfx_out.h"
#include "hikaru_gfx.h"
#include "vkrender.h"
#include "swrender.h"
#include "sh4.h"
#include "gpu.h"

static GfxFrame gf;
/* frontend hook: may draw over the 2D layers (menus, messages) before they are uploaded */
void (*g_vk_layer_hook)(uint16_t *lay640x960, uint32_t *ena, uint32_t *direct);
static long dump_every = -1, dump_from = 0;
static uint8_t *rgba;

static void vk_out(const CpState *cp, const uint8_t *texram, int *dirty, uint64_t frame) {
    static const char *vklist = (const char *)-1; if (vklist == (const char *)-1) vklist = getenv("VKLIST");
    { static int fblog = -1; static uint32_t l1, l7; if (fblog < 0) fblog = getenv("FBLOG") != 0;
      if (fblog && (cp->fb181 != l1 || cp->fb781 != l7)) { l1 = cp->fb181; l7 = cp->fb781; fprintf(stderr, "FB frame %llu 181=%08x 781=%08x\n", (unsigned long long)frame, l1, l7); } }
    /* set before any early return: the core also reads the aspect (emu_core.c widens the game's culling planes) */
    g_gfx_xscale = vkr_is_wide() ? 0.75f : 1.0f;
    g_gfx_clean_edges = vkr_pillarbox();
    int want = dump_every > 0 && (long)frame >= dump_from && frame % dump_every == 0;
    if (vklist) { char k[24], b[512]; snprintf(k, sizeof k, ",%llu,", (unsigned long long)frame); snprintf(b, sizeof b, ",%s,", vklist); want = strstr(b, k) != 0;
                  if (!want) return; }   /* test mode: only render the listed frames (TEXRAM stays dirty until then) */
    if (*dirty) { vkr_texram_upload(texram); *dirty = 0; }
    gfx_build(&gf, cp);
    { static int dbg = -1; if (dbg < 0) dbg = getenv("GFXDBG") != 0;
      if (dbg && want) { int k[5] = { 0 }; for (int i = 0; i < gf.nr; i++) k[gf.r[i].kind] += gf.r[i].count;
        int bad[4] = { 0 }; for (int i = 0; i < gf.nv; i++) { const GfxVertex *v = &gf.v[i];
            for (int j = 0; j < 4; j++) { if (!isfinite(v->clip[j])) bad[0]++; if (!isfinite(v->light[j])) bad[1]++; if (!isfinite(v->spec[j])) bad[2]++; }
            for (int j = 0; j < 2; j++) if (!isfinite(v->uv[j])) bad[3]++; }
        { int h[64][2] = { { 0 } }; float zmin = 1e9, zmax = -1e9, wmin = 1e9;
          for (int i = 0; i < gf.nv; i++) { const GfxVertex *v = &gf.v[i]; int k = (v->tex[0] & 15) | ((v->tex[0] >> 16) & 7) << 4 /* textured punch transl */;
            k = (k & 63); h[k][i >= gf.n_opaque]++; if (v->clip[3] != 0) { float z = v->clip[2] / v->clip[3]; if (z < zmin) zmin = z; if (z > zmax) zmax = z; } if (v->clip[3] < wmin) wmin = v->clip[3]; }
          for (int k = 0; k < 64; k++) if (h[k][0] || h[k][1]) fprintf(stderr, "  fmt%d tex%d punch%d transl%d: opaque %d transl %d\n", k & 15, (k >> 4) & 1, (k >> 5) & 1, (k >> 6) & 1, h[k][0], h[k][1]);
          { float umin = 1e9, umax = -1e9, vmin = 1e9, vmax = -1e9; int n4 = 0, wr = 0, lit = 0, tm4[8] = { 0 };
            for (int i = 0; i < gf.nv; i++) { const GfxVertex *v = &gf.v[i]; if ((v->tex[0] & 15) != 4) continue; n4++;
              if (v->uv[0] < umin) umin = v->uv[0]; if (v->uv[0] > umax) umax = v->uv[0]; if (v->uv[1] < vmin) vmin = v->uv[1]; if (v->uv[1] > vmax) vmax = v->uv[1];
              if (v->tex[0] & 0x300) wr++; if (v->tex[3] & 16) lit++; tm4[v->tex[3] & 7]++; }
            fprintf(stderr, "  fmt4: n=%d u %.1f..%.1f v %.1f..%.1f wrap=%d lit=%d tmode %d/%d/%d/%d/%d size %08x\n", n4, umin, umax, vmin, vmax, wr, lit, tm4[0], tm4[1], tm4[2], tm4[3], tm4[4], gf.nv ? gf.v[0].tex[2] : 0); }
          fprintf(stderr, "  z/w %.4f..%.4f  wmin %.4f\n", zmin, zmax, wmin);
          int tm[32] = { 0 }; for (int i = gf.n_opaque; i < gf.nv; i++) tm[gf.v[i].tex[3] & 31]++;
          for (int k = 0; k < 32; k++) if (tm[k]) fprintf(stderr, "  transl modes w=%02x: %d\n", k, tm[k]); }
        fprintf(stderr, "  nonfinite clip=%d light=%d spec=%d uv=%d\n", bad[0], bad[1], bad[2], bad[3]);
        fprintf(stderr, "GFX f%llu raw191=%08x clear=%.2f,%.2f,%.2f blend_rate=%d nv=%d kinds=%d/%d/%d/%d/%d\n", (unsigned long long)frame, cp->clear_color, gf.clear[0], gf.clear[1], gf.clear[2], gf.blend_rate, gf.nv, k[0], k[1], k[2], k[3], k[4]); } }
    { static u16 *lay; if (!lay) lay = malloc(640 * 960 * 2); uint32_t ena = (uint32_t)gpu_layers(lay), dir = (uint32_t)gpu_layers_direct();
      if (g_vk_layer_hook) g_vk_layer_hook(lay, &ena, &dir);
      vkr_layers_upload(lay, ena, dir); }
    vkr_draw(&gf);
    if (want) {
        int w, h; vkr_size(&w, &h);
        if (!rgba) rgba = malloc((size_t)w * h * 4);
        vkr_readback(rgba);
        char fn[64]; snprintf(fn, sizeof fn, "vkframes/v_%05llu.png", (unsigned long long)frame);
        sr_png_rgba(fn, rgba, w, h);
    }
}

int gfx_vk_start(const VkrConfig *cfg) {
    if (vkr_init(cfg)) return -1;
    fprintf(stderr, "Vulkan: %s, %s, internal %dx\n", vkr_device_name(), cfg->headless ? "headless" : "windowed", cfg->scale);
    dump_every = getenv("VKDUMP") ? atol(getenv("VKDUMP")) : 0;
    dump_from = getenv("VKDUMP_FROM") ? atol(getenv("VKDUMP_FROM")) : 0;
    g_gfx_out = vk_out;
    return 0;
}

/* paused frontends (menus): draw the last 3D frame again with these layers */
void gfx_vk_redraw(const uint16_t *lay640x960, uint32_t ena, uint32_t direct) {
    vkr_layers_upload(lay640x960, ena, direct);
    vkr_draw(&gf);
}
