/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef GO64_CORE_H
#define GO64_CORE_H

#include "chips/chips_common.h"
#include "chips/m6502.h"
#include "chips/m6526.h"
#include "chips/m6569.h"
#include "chips/m6581.h"
#include "chips/kbd.h"
#include "chips/mem.h"
#include "chips/clk.h"
#include "systems/c1530.h"
#include "chips/m6522.h"
#include "systems/c1541.h"
#include "systems/c64.h"

/* A PAL frame has 312 lines of 63 cycles at the core's 985248 Hz. */
#define GO64_FRAME_US 19951
/* A program loads once BASIC says READY (the Commodore KERNAL's memory test
 * takes about three seconds, the Open ROMs' far less), or after ten seconds
 * for firmware that never does. */
#define GO64_BOOT_FRAMES 75
#define GO64_BOOT_LIMIT 500
#define GO64_SAMPLE_RATE 48000
#define GO64_PRG_LIMIT 65537
#define GO64_BASIC_ADDRESS 0x0801

struct go64_roms {
    uint8_t basic[8192];
    uint8_t kernal[8192];
    uint8_t chargen[4096];
};

char *go64_join(const char *directory, const char *name);
bool go64_read_roms(const char *directory, struct go64_roms *roms);
bool go64_read_prg(const char *path, const char *fallback, uint8_t *bytes, size_t *size);
/* The first program on a D64 disk image, as a PRG (load address first). */
bool go64_read_d64(const char *path, const char *fallback, uint8_t *bytes, size_t *size);
/* A .prg file, or the first program of a .d64. */
bool go64_read_program(const char *path, const char *fallback, uint8_t *bytes, size_t *size);
/* True once READY. is on the text screen at $0400. */
bool go64_ready(const c64_t *machine);
void go64_start(c64_t *machine, const struct go64_roms *roms, chips_audio_callback_t audio);
void go64_load_prg(c64_t *machine, uint8_t *bytes, size_t size);

#endif
