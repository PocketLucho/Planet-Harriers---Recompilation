#pragma once
#include "state.h"
#include <stdio.h>
StateIO *st_open(FILE *f, int load, const char *build_id);   /* the caller opens and closes f */
int st_close(StateIO *s);   /* the error code (see emu_save_state) */
int st_close_if_bad(StateIO *s);
