/* Save-state stream: a header, then everything deflated (miniz) in the order the modules write it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "miniz.h"
#include "state.h"
#include "state_io.h"

#define CHUNK (1 << 20)
struct StateIO {
    FILE *f; int load, err;
    mz_stream z; unsigned char *buf;
};

int st_loading(const StateIO *s) { return s->load; }

static void flush_out(StateIO *s, int finish) {
    for (;;) {
        s->z.next_out = s->buf; s->z.avail_out = CHUNK;
        int r = mz_deflate(&s->z, finish ? MZ_FINISH : MZ_NO_FLUSH);
        size_t n = CHUNK - s->z.avail_out;
        if (n && fwrite(s->buf, 1, n, s->f) != n) { s->err = -1; return; }
        if (finish ? r == MZ_STREAM_END : s->z.avail_in == 0) return;
        if (r != MZ_OK && r != MZ_BUF_ERROR) { s->err = -1; return; }
    }
}

void st_io(StateIO *s, void *p, size_t n) {
    if (s->err || !n) return;
    if (!s->load) {
        while (n) {   /* mz_stream counts in 32 bits */
            size_t k = n > 0x40000000 ? 0x40000000 : n;
            s->z.next_in = p; s->z.avail_in = (unsigned)k; flush_out(s, 0);
            p = (char *)p + k; n -= k;
        }
        return;
    }
    while (n && !s->err) {
        size_t k = n > 0x40000000 ? 0x40000000 : n;
        s->z.next_out = p; s->z.avail_out = (unsigned)k;
        while (s->z.avail_out) {
            unsigned before = s->z.avail_out;
            int r = mz_inflate(&s->z, MZ_NO_FLUSH);
            if (r == MZ_STREAM_END) { if (s->z.avail_out) { s->err = -3; return; } break; }
            if (r != MZ_OK && r != MZ_BUF_ERROR) { s->err = -3; return; }
            if (s->z.avail_out == before && !s->z.avail_in) {   /* no progress: more input */
                size_t got = fread(s->buf, 1, CHUNK, s->f); if (!got) { s->err = -3; return; }
                s->z.next_in = s->buf; s->z.avail_in = (unsigned)got;
            }
        }
        p = (char *)p + k; n -= k;
    }
}

static const char MAGIC[8] = { 'P', 'H', 'S', 'T', 'A', 'T', 'E', '1' };

StateIO *st_open(FILE *f, int load, const char *build_id) {
    StateIO *s = calloc(1, sizeof *s);
    s->load = load; s->buf = malloc(CHUNK);
    s->f = f;
    if (!s->f) { s->err = -1; return s; }
    char id[64] = { 0 }; snprintf(id, sizeof id, "%s", build_id);
    if (load) {
        char m[8], rid[64];
        if (fread(m, 1, 8, s->f) != 8 || memcmp(m, MAGIC, 8) || fread(rid, 1, 64, s->f) != 64) { s->err = -2; return s; }
        if (memcmp(rid, id, 64)) { s->err = -2; return s; }
        if (mz_inflateInit(&s->z) != MZ_OK) s->err = -3;
    } else {
        fwrite(MAGIC, 1, 8, s->f); fwrite(id, 1, 64, s->f);
        if (mz_deflateInit(&s->z, 1) != MZ_OK) s->err = -1;   /* level 1: ~150 MB of machine in about a second */
    }
    return s;
}

int st_close(StateIO *s) {
    int err = s->err;
    if (s->f) {
        if (!s->load) { if (!err) flush_out(s, 1); mz_deflateEnd(&s->z); err = s->err; if (fflush(s->f)) err = -1; }
        else mz_inflateEnd(&s->z);
    }
    free(s->buf); free(s);
    return err;
}

/* header check before anything is restored: 0 = good (the stream stays open), else the error (and s is freed) */
int st_close_if_bad(StateIO *s) {
    if (!s->err) return 0;
    return st_close(s);
}
