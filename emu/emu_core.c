#include <time.h>
/* Emulation core shared by the console runner (main_cli.c) and the Windows frontend (main_win32.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "hikaru.h"
#include "gpu.h"
#include "mie.h"
#include "blockrt.h"
#include "emu_core.h"

void sh4_init_tables(void);
void sh4_reset(Cpu *c);
int sh4_take_irq(Cpu *c);

u32 g_trace[16]; int g_ntrace;
static Machine M;
static EmuConfig C;
static u64 t_slice, next_vbl = 3333333, n_blocks, audio_t;
/* audio: stereo int16 ring, filled at 44.1 kHz */
#define AUD_N 65536
long long g_audio_ns;
int16_t g_aud[AUD_N * 2]; volatile uint32_t g_aud_w; static int32_t mixbuf[512 * 2];
static int booted, exec_reset_done;
static u32 *prof;
static u8 execmap[2][0x2000000 / 16];
static u8 visited[2][1 << 17];
u64 g_idle_skipped[2];

Machine *emu_machine(void) { return &M; }

/* ---- non-volatile memory, saved to a file: backup SRAM (0x00C00000, 64 KB) + the 93C46 EEPROM.
 *   The MIE 93C46 holds the BIOS settings (CABINET, ADVERTISE SOUND, country) and the game area; the BIOS reads
 *   it at boot from the SH-4 through the MIE ports and saves it through the Z80 (command 7). PHRNV002 = SRAM +
 *   mainboard 93C46 (port A, unused by this game) + MIE 93C46 (PHRNV001: the same without the MIE slot). */
static u8 nv_last[0x10000 + 256];
static void nv_snap(void) { memcpy(nv_last, M.nvram, 0x10000); memcpy(nv_last + 0x10000, M.eep.data, 128); memcpy(nv_last + 0x10080, M.mie_eep.data, 128); }
int emu_nv_read(FILE *f) {
    u8 hdr[8], a[128], b[128]; if (fread(hdr, 1, 8, f) != 8) return -1;
    int v2 = !memcmp(hdr, "PHRNV002", 8);
    if (!v2 && memcmp(hdr, "PHRNV001", 8)) return -1;
    int ok = fread(M.nvram, 1, sizeof M.nvram, f) == sizeof M.nvram && fread(a, 1, 128, f) == 128;
    if (ok && v2) ok = fread(b, 1, 128, f) == 128;
    if (!ok) return -1;
    memcpy(M.eep.data, a, 128);
    if (v2) memcpy(M.mie_eep.data, b, 128);
    nv_snap();
    return 0;
}
int emu_nv_write(FILE *f) {
    int ok = fwrite("PHRNV002", 1, 8, f) == 8 && fwrite(M.nvram, 1, sizeof M.nvram, f) == sizeof M.nvram
        && fwrite(M.eep.data, 1, 128, f) == 128 && fwrite(M.mie_eep.data, 1, 128, f) == 128;
    if (ok) nv_snap();
    return ok ? 0 : -1;
}
/* ---- MIE 93C46 (settings of the cabinet) ----
 * Two 64-byte copies, each ending with the BIOS CRC (@0C010F48: CCITT 0x1021, register seeded 0x01A18104) of
 * its first 0x3E bytes. */
static u16 bios_crc(const u8 *p, int n) {
    u32 r0 = 0x01a18104u, r1 = p[0]; int i = 1;
    for (int k = 0; k < n; k++) {
        r0 |= r1; r1 = i < n ? p[i] : 0; i++;
        for (int b = 0; b < 8; b++) { u32 top = r0 & 0x80000000u; r0 <<= 1; if (top) r0 ^= 0x10210000u; }
    }
    for (int b = 0; b < 8; b++) { u32 top = r0 & 0x80000000u; r0 <<= 1; if (top) r0 ^= 0x10210000u; }
    return (u16)(r0 >> 16);
}
static const u8 eep_factory[64] = {     /* "BCN" (the game's ID in its ROM header) and the settings a new cabinet has */
    0x42,0x43,0x4e,0x00,0x02,0x01,0x01,0x00,0x18,0x00,0x04,0x01,0x01,0x01,0x01,0x00,
    0x21,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x06,0x00,0x00,0x00 };   /* the rest is zero; CRC at 0x3e */
/* Byte 5 is the country: 0 Japan (Japanese text), 1 USA, 2 Export, 3 Australia, 4 Korea. A blank chip gets Export. */
#define REGION_DEFAULT 2
int emu_region(void) { return !memcmp(M.mie_eep.data, eep_factory, 4) ? M.mie_eep.data[5] : REGION_DEFAULT; }
/* The BOOTROM reads the chip into its RAM as soon as it starts, so a blank one is filled before the first cycle. */
static void eep_ensure(void) { if (memcmp(M.mie_eep.data, eep_factory, 4)) emu_set_region(REGION_DEFAULT); }
void emu_set_region(int r) {
    for (int c = 0; c < 128; c += 64) {
        u8 *blk = M.mie_eep.data + c;
        if (memcmp(blk, eep_factory, 4)) memcpy(blk, eep_factory, 64);
        blk[5] = (u8)r;
        u16 crc = bios_crc(blk, 0x3e); blk[0x3e] = (u8)crc; blk[0x3f] = (u8)(crc >> 8);
    }
}
/* COIN ASSIGNMENTS (test menu), measured: byte 10 flags (bit 0 = free play), 11 the coin/credit setting
   number (1..27, 27 = FREE PLAY), 12/13 coins/credits of chute 1, 14/15 of chute 2. */
static const u8 eep_coin_freeplay[6] = { 0x01, 0x1b, 0x01, 0x05, 0x01, 0x05 };
int emu_freeplay(void) { return !memcmp(M.mie_eep.data, eep_factory, 4) && M.mie_eep.data[11] == 0x1b; }
void emu_set_freeplay(int on) {
    eep_ensure();
    for (int c = 0; c < 128; c += 64) {
        u8 *blk = M.mie_eep.data + c;
        if (on) memcpy(blk + 10, eep_coin_freeplay, 6);
        else if (blk[11] == 0x1b) memcpy(blk + 10, eep_factory + 10, 6);   /* back to 1 coin 1 credit */
        u16 crc = bios_crc(blk, 0x3e); blk[0x3e] = (u8)crc; blk[0x3f] = (u8)(crc >> 8);
    }
}
int emu_nv_load(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    int r = emu_nv_read(f); fclose(f); return r;
}
int emu_nv_save(const char *path) {
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb"); if (!f) return -1;
    int ok = emu_nv_write(f) == 0;
    if (fclose(f) != 0) ok = 0;
    if (!ok) { remove(tmp); return -1; }
    remove(path);
    return rename(tmp, path) != 0 ? -1 : 0;
}
int emu_nv_dirty(void) {
    return memcmp(nv_last, M.nvram, 0x10000) || memcmp(nv_last + 0x10000, M.eep.data, 128) || memcmp(nv_last + 0x10080, M.mie_eep.data, 128);
}
u64 emu_cycles(void) { return M.cpu[0].cycles; }

void emu_dump_regs(Cpu *c) {
    fprintf(stderr, "CPU%d pc=%08x pr=%08x sr=%08x vbr=%08x gbr=%08x spc=%08x ssr=%08x sleeping=%d\n", c->id, c->pc, c->pr, c->sr, c->vbr, c->gbr, c->spc, c->ssr, c->sleeping);
    for (int i = 0; i < 16; i++) fprintf(stderr, " r%-2d=%08x%s", i, c->r[i], (i & 3) == 3 ? "\n" : "");
}

int emu_init(const EmuConfig *cfg) {
    C = *cfg;
    sh4_init_tables();
    int r = hikaru_init(&M, C.rom); if (r) return r;
    M.log = C.logpath ? fopen(C.logpath, "w") : 0;
    for (int i = 0; i < 2; i++) sh4_reset(&M.cpu[i]);
    g_blk_ram[0] = M.ram[0]; g_blk_ram[1] = M.ram[1]; g_blk_ram_mask = 0x01ffffff; g_blk_log = M.log;
    if (C.module && C.aot) blk_module_load(C.module, "hikaru");
    blk_init(C.aot, C.verify, C.misses, C.seen);
    return 0;
}

/* idle loops: polling of a value that only an interrupt or the other CPU can change. Skipped at the
 * loop head, and only while the loop condition still says "keep waiting". */
static int is_idle(Cpu *c, u32 p) {
    if (!C.idle_skip) return 0;
    if (c->id == 0) {
        if (p == 0x0c0069fc) return (s8)bus_r8(c, c->gbr) > 0;                          /* BIOS: vblank counter wait */
        if (p == 0x0c0125ce) return (s8)bus_r8(c, c->gbr + 2) > 0 && (s8)bus_r8(c, c->gbr) > 0;   /* game: vblank counter wait */
        if (p == 0x0c01c14a && c->r[11] == 0x0c0cf2e0) {
            /* game: busy wait for a screen line, "do t = elapsed(0); while (t <= r9)" with elapsed() = (stamp - TCNT0) * k.
               The stamp table and k are read from the literal pool of elapsed() itself. */
            u32 stamp = bus_r32(c, bus_r32(c, 0x0c0cf32c)), ki = bus_r32(c, 0x0c0cf338); float k; memcpy(&k, &ki, 4);
            u32 d = stamp - c->tcnt[0];
            return (u32)((float)d * k) <= c->r[9];
        }
        if (p == 0x0c001e8e) return bus_r32(c, c->r[3]) != 0;                           /* BIOS: wait for the slave's mailbox reply */
        return 0;
    }
    if (p == 0x0c002030) return bus_r8(c, c->gbr) == 0 && !((Machine *)c->machine)->nmi_pending[1];  /* slave: BIOS mailbox poll */
    return 0;
}

/* Widescreen: the game culls models on the SH-4, before anything reaches the GPU: @0C039C20 builds four planes
 * through the eye from the field of view of a 640-pixel window (eye space at 0C289214, the same in world space
 * at 0C2891E4, 12 bytes each: left, right, bottom, top) and the tests @0C039DE0 / 0C039EA0 / 0C03A760... drop
 * every bounding sphere or box outside them. With the picture widened to 16:9 that makes characters and scenery
 * vanish while still on screen (character-select intro). When that function is done (0C039D7E: back from its last
 * call) the left and right planes are opened to the edges of the wider picture. The window need not be centred
 * (the intro projects around x = 520): with tl, tr the tangents of the two planes the window is tl + tr wide, and
 * each side gains (1 / xscale - 1) / 2 of that. Both new normals lie in the plane of the old pair, so the same
 * combination of the old world-space normals gives the new ones. Nothing is touched at 4:3. */
extern float g_gfx_xscale;
static void widen_frustum(Cpu *c) {
    static u64 done_at = ~0ULL;
    if (g_gfx_xscale >= 1.0f || g_gfx_xscale <= 0.0f || c->cycles == done_at) return;
    { u32 lit; memcpy(&lit, &M.ram[0][0x039dcc], 4); if (lit != 0x0c289214) return; }          /* not this code: leave it alone */
    float e[2][3], w[2][3]; memcpy(e, &M.ram[0][0x289214], sizeof e); memcpy(w, &M.ram[0][0x2891e4], sizeof w);
    float det = e[0][0] * e[1][2] - e[0][2] * e[1][0];
    if (!(e[0][0] > 1e-6f) || !(e[1][0] < -1e-6f) || fabsf(det) < 1e-6f) return;
    float tl = -e[0][2] / e[0][0], tr = e[1][2] / e[1][0], grow = (1.0f / g_gfx_xscale - 1.0f) * 0.5f * (tl + tr);
    if (!(tl + tr > 0)) return;
    float ne[2][3], nw[2][3];
    for (int i = 0; i < 2; i++) {
        float t = (i ? tr : tl) + grow, x = i ? -1.0f : 1.0f, z = -t, l = 1.0f / sqrtf(1.0f + t * t);
        x *= l; z *= l;
        float a = (x * e[1][2] - z * e[1][0]) / det, b = (z * e[0][0] - x * e[0][2]) / det;   /* (x, z) = a e0 + b e1 */
        ne[i][0] = x; ne[i][1] = 0; ne[i][2] = z;
        for (int k = 0; k < 3; k++) nw[i][k] = a * w[0][k] + b * w[1][k];
    }
    memcpy(&M.ram[0][0x289214], ne, sizeof ne); memcpy(&M.ram[0][0x2891e4], nw, sizeof nw);
    done_at = c->cycles;
}

static void hle_boot(Cpu *c) {
    /* game header descriptor @0x390 of the first EPROM pair: source (bus address), destination, length; entry
       point @0x3a0. Planet Harriers: 0x10000400 -> 0x0c010000, 0x300000 bytes, entry 0x0c010000. */
    u32 src, dst, len, entry;
    memcpy(&src, M.user1 + 0x390, 4); memcpy(&dst, M.user1 + 0x394, 4); memcpy(&len, M.user1 + 0x398, 4); memcpy(&entry, M.user1 + 0x3a0, 4);
    if ((src >> 24) != 0x10 || (dst & 0x1fffffff) < 0x0c000000 || (dst & 0x1fffffff) + (u64)len > 0x0e000000 || (src & 0xffffff) + (u64)len > 0x4000000) {
        fprintf(stderr, "unexpected program descriptor in the ROM header (%08x -> %08x, %x bytes)\n", src, dst, len); booted = 1; return; }
    memcpy(M.ram[0] + (dst & 0x1ffffff), M.user1 + (src & 0xffffff), len);
    blk_ram_written(0, dst & 0x1ffffff, len);
    c->pc = 0xa0000000 | (entry & 0x1fffffff); c->sr |= 0xf0; booted = 1;
    /* The BOOTROM raises the byte at GBR+20 while its own start-up runs (@0C0022FE); the game counts neither
       coins nor play time while it is set, and only clears it itself when it restarts from the test menu. */
    M.ram[0][(c->gbr + 20) & 0x1ffffff] = 0;
    /* like the BIOS: reset the slave and let it reach its mailbox poll loop */
    sh4_reset(&M.cpu[1]);
    u64 k = 0; Cpu *s1 = &M.cpu[1]; u64 sc = s1->cycles;
    while ((s1->pc & 0x1fffffff) != 0x0c00bf12 && k < 50000000) { sh4_take_irq(s1); blk_step(s1); k++; if (s1->cycles - sc >= 64) { onchip_tick(s1, (int)(s1->cycles - sc)); sc = s1->cycles; } }
    s1->cycles = c->cycles;
    if (M.log) fprintf(M.log, "[%llu] HLE boot: program loaded, jump to its entry (slave settled after %llu blocks)\n", (unsigned long long)c->cycles, (unsigned long long)k);
}

/* returns 1 when a vblank happened in this slice, -1 on stop */
static int run_slice(void) {
    { static int first = 1; if (first) { first = 0; eep_ensure(); } }
    const u64 SLICE = 256;
    t_slice += SLICE;
    for (int ci = 0; ci < (C.no_slave ? 1 : 2); ci++) {
        Cpu *c = &M.cpu[ci];
        u64 c0 = c->cycles;
        while (c->cycles < t_slice) {
            if (c->sleeping) { sh4_take_irq(c); if (c->sleeping) { c->cycles = t_slice; break; } }
            sh4_take_irq(c);
            u32 pc = c->pc, p = pc & 0x1fffffff;
            if (C.pagelog && M.log) {
                u32 pg = (p >> 12) & 0x1ffff;
                if (!visited[ci][pg]) { visited[ci][pg] = 1;
                    fprintf(M.log, "[%llu] CPU%d enters page %08x (pc=%08x pr=%08x)\n", (unsigned long long)c->cycles, ci, pc & ~0xfffu, pc, c->pr); }
            }
            if (C.hleboot && !booted && ci == 0 && p == 0x0c0069fc) { hle_boot(c); continue; }
            if (ci == 0 && p == 0x0c039d7e) widen_frustum(c);
            if (is_idle(c, p)) { g_idle_skipped[ci] += t_slice - c->cycles; c->cycles = t_slice; break; }
            if (C.exec_reset_at && c->cycles >= C.exec_reset_at && !exec_reset_done) { exec_reset_done = 1; memset(execmap, 0, sizeof execmap); }
            if (ci == C.stop_cpu && p == (C.stop_pc & 0x1fffffff) && c->cycles >= C.stop_after) { fprintf(stderr, "stop hit\n"); emu_dump_regs(c); return -1; }
            if (p >= 0x0c000000 && p < 0x0e000000) { u32 o = (p - 0x0c000000) >> 1; execmap[ci][o >> 3] |= 1 << (o & 7); }
            if (C.prof_cpu == ci && ((++n_blocks) & 63) == 0) { if (!prof) prof = calloc(1 << 22, 4); prof[(p >> 1) & 0x3fffff]++; }
            if (g_ntrace) for (int ti = 0; ti < g_ntrace; ti++) if (p == g_trace[ti] && M.log) {
                char str[96] = ""; u32 a = c->r[5] & 0x1fffffff;
                if (a >= 0x0c000000 && a < 0x0e000000) { int k = 0; for (; k < 95; k++) { u8 ch = M.ram[ci][(a - 0x0c000000) + k]; if (ch < 32 || ch > 126) break; str[k] = ch; } str[k] = 0; }
                fprintf(M.log, "TRACE f%llu CPU%d %08x pr=%08x r4=%08x r5=%08x r6=%08x r7=%08x gbr=%08x \"%s\"\n", (unsigned long long)(c->cycles / 3333333), ci, pc, c->pr, c->r[4], c->r[5], c->r[6], c->r[7], c->gbr, str);
            }
            blk_step(c);
        }
        onchip_tick(c, (int)(c->cycles - c0));
        if (ci == 0) mie_run(&M, (int)((c->cycles - c0) * 6 / 64));
    }
    if (C.no_slave) M.cpu[1].cycles = t_slice;
    /* audio at 44.1 kHz: 200 MHz / 44100 = 4535.147 SH-4 cycles per sample */
    {
        u64 due = (M.cpu[0].cycles * 44100ULL) / 200000000ULL;
        int n = (int)(due - audio_t);
        while (n > 0) {
            int k = n > 512 ? 512 : n;
            memset(mixbuf, 0, k * 8);
#ifndef _WIN32
            { struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
              hikaru_audio_run(&M, k, mixbuf);
              clock_gettime(CLOCK_MONOTONIC, &t1); g_audio_ns += (t1.tv_sec - t0.tv_sec) * 1000000000LL + (t1.tv_nsec - t0.tv_nsec); }
#else
            hikaru_audio_run(&M, k, mixbuf);
#endif
            for (int i = 0; i < k * 2; i++) { int32_t v = mixbuf[i] >> 1; if (v > 32767) v = 32767; if (v < -32768) v = -32768; g_aud[(g_aud_w * 2 + i) % (AUD_N * 2)] = (int16_t)v; }
            g_aud_w += k; audio_t += k; n -= k;
        }
    }
    if (M.cpu[0].cycles >= next_vbl) { next_vbl += 3333333; gpu_vblank(&M); return 1; }
    return 0;
}

int emu_run_frame(void) {
    for (;;) { int r = run_slice(); if (r) return r < 0 ? -1 : 0; }
}

void emu_finish(int dumps) {
    fprintf(stderr, "audio time: %.2f s\n", g_audio_ns / 1e9);
    for (int i = 0; i < 2; i++) emu_dump_regs(&M.cpu[i]);
    if (dumps) {
        FILE *f = fopen("ram_master.bin", "wb"); fwrite(M.ram[0], 1, 0x2000000, f); fclose(f);
        f = fopen("ram_slave.bin", "wb"); fwrite(M.ram[1], 1, 0x2000000, f); fclose(f);
        f = fopen("eur_vram.bin", "wb"); fwrite(g_gpu.eur_vram, 1, 0x800000, f); fclose(f);
        f = fopen("exec_master.bin", "wb"); fwrite(execmap[0], 1, sizeof execmap[0], f); fclose(f);
        f = fopen("exec_slave.bin", "wb"); fwrite(execmap[1], 1, sizeof execmap[1], f); fclose(f);
        f = fopen("mie_mem.bin", "wb"); fwrite(M.mie_mem, 1, 0x10000, f); fclose(f);
        f = fopen("shared.bin", "wb"); fwrite(M.shared, 1, 0x400000, f); fclose(f);
        f = fopen("aica0_ram.bin", "wb"); fwrite(M.aica_ram[0], 1, 0x800000, f); fclose(f);
    }
    if (M.log) gpu_dump_stats(M.log);
    mie_stats(stderr);
    { extern void aica_stats(struct Aica *, FILE *); aica_stats(M.aica[0], stderr); aica_stats(M.aica[1], stderr); }
    { extern u32 g_irqcnt[2][64]; for (int i = 0; i < 2; i++) for (int k = 0; k < 64; k++) if (g_irqcnt[i][k]) fprintf(stderr, "IRQ CPU%d evt %03x x%u\n", i, k << 5, g_irqcnt[i][k]); }
    if (prof) { for (int t = 0; t < 60; t++) { u32 best = 0, bi = 0; for (u32 i = 0; i < (1u << 22); i++) if (prof[i] > best) { best = prof[i]; bi = i; }
        if (!best) break; fprintf(stderr, "hot %08x x%u\n", bi << 1, best); prof[bi] = 0; } }
    fprintf(stderr, "frames=%llu cycles=%llu idle-skipped=%llu/%llu\n", (unsigned long long)g_gpu.frame, (unsigned long long)M.cpu[0].cycles,
            (unsigned long long)g_idle_skipped[0], (unsigned long long)g_idle_skipped[1]);
    blk_stats(stderr); blk_finish();
    if (M.log) fclose(M.log);
}

int emu_block_count(void) { return blk_table_size(); }
int emu_builder_dump(const char *dir) {
    char p[1100]; int ok = 1;
    for (int i = 0; i < 2; i++) {
        snprintf(p, sizeof p, "%s/%s", dir, i ? "ram_slave.bin" : "ram_master.bin");
        FILE *f = fopen(p, "wb"); if (!f) return -1;
        if (fwrite(M.ram[i], 1, 0x2000000, f) != 0x2000000) ok = 0;
        if (fclose(f) != 0) ok = 0;
    }
    return ok ? 0 : -1;
}

/* ---------------- save states ---------------- */
#include "state.h"
#include "state_io.h"
#include "hikaru_cp.h"
#include "gpu.h"
#include "aica.h"
static void machine_state(StateIO *s) {
    Machine keep = M;
    ST(s, M);
    M.bios = keep.bios; M.user1 = keep.user1; M.user2 = keep.user2; M.ram[0] = keep.ram[0]; M.ram[1] = keep.ram[1]; M.shared = keep.shared;
    M.aica_ram[0] = keep.aica_ram[0]; M.aica_ram[1] = keep.aica_ram[1]; M.aica[0] = keep.aica[0]; M.aica[1] = keep.aica[1]; M.log = keep.log;
    M.cpu[0].machine = keep.cpu[0].machine; M.cpu[1].machine = keep.cpu[1].machine; M.cpu[0].trace = keep.cpu[0].trace; M.cpu[1].trace = keep.cpu[1].trace;
    M.log_unmapped = keep.log_unmapped;
    st_io(s, M.ram[0], 0x2000000); st_io(s, M.ram[1], 0x2000000); st_io(s, M.shared, 0x400000);
    for (int i = 0; i < 2; i++) {
        st_io(s, M.aica_ram[i], 0x800000);
        Aica *a = M.aica[i], ak = *a;
        ST(s, *a);
        a->ram = ak.ram; a->rcount = ak.rcount; a->pchist = ak.pchist;
        a->arm.ctx = ak.arm.ctx; a->arm.read32 = ak.arm.read32; a->arm.read16 = ak.arm.read16; a->arm.read8 = ak.arm.read8;   /* code addresses differ per run */
        a->arm.write32 = ak.arm.write32; a->arm.write16 = ak.arm.write16; a->arm.write8 = ak.arm.write8; a->arm.fiq_ack = ak.arm.fiq_ack;
    }
    ST(s, t_slice); ST(s, next_vbl); ST(s, audio_t); ST(s, booted); ST(s, exec_reset_done);
    gpu_state(s); mie_state(s); crypt_state(s);
}
static const char *build_id(void) {
    /* state format 1 + the sizes of what is saved as it is in memory: Windows and Linux builds of one version share states */
    static char id[64]; snprintf(id, sizeof id, "PH1 M%u C%u A%u G%u P%u", (unsigned)sizeof(Machine), (unsigned)sizeof(Cpu), (unsigned)sizeof(Aica),
                                 (unsigned)sizeof(Gpu), (unsigned)sizeof(CpState));
    return id;
}
int emu_save_state_f(FILE *f) {
    StateIO *s = st_open(f, 0, build_id());
    machine_state(s);
    return st_close(s);
}
int emu_load_state_f(FILE *f) {
    StateIO *s = st_open(f, 1, build_id());
    int err = st_close_if_bad(s);
    if (err) return err;
    machine_state(s);
    err = st_close(s);
    blk_invalidate_all();
    return err;
}
int emu_save_state(const char *path) {
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    int r = emu_save_state_f(f); if (fclose(f)) r = -1;
    if (r) remove(path);
    return r;
}
int emu_load_state(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    int r = emu_load_state_f(f); fclose(f); return r;
}
