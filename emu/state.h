/* Save states: the whole machine (both SH-4s, RAM, GPU, sound boards, MIE, protection) in one compressed file.
 * A state belongs to the build that wrote it (the layout of the structures is saved as they are in memory). */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct StateIO StateIO;
void st_io(StateIO *s, void *p, size_t n);      /* saves or restores n bytes */
int  st_loading(const StateIO *s);
#define ST(s, v) st_io((s), &(v), sizeof(v))

/* per module (each saves its own state) */
void gpu_state(StateIO *s);
void mie_state(StateIO *s);
void crypt_state(StateIO *s);
void blk_invalidate_all(void);

/* 0 = ok; -1 cannot open / write, -2 not a state of this build, -3 damaged. The _f versions take a file the
   caller opened in binary mode (wide paths on Windows). A failed load leaves the machine as it was only if it
   fails on the header (-1 / -2); a damaged file (-3) needs a reset. */
#include <stdio.h>
int emu_save_state(const char *path);
int emu_load_state(const char *path);
int emu_save_state_f(FILE *f);
int emu_load_state_f(FILE *f);
