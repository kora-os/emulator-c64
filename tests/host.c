/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static c64_t machine;
static struct go64_roms roms;
static uint8_t prg[GO64_PRG_LIMIT];
static size_t samples;

static void check(bool result, const char *description) {
    if (!result) {
        fprintf(stderr, "FAIL: %s\n", description);
        exit(1);
    }
}

static void count_samples(const float *pcm, int count, void *unused) {
    (void)pcm;
    (void)unused;
    samples += (size_t)count;
}

static void frames(unsigned count) {
    for (unsigned i = 0; i < count; i++) {
        c64_exec(&machine, GO64_FRAME_US);
    }
}

int main(int argc, char **argv) {
    check(argc == 3, "ROM and fixture directories supplied");
    check(go64_read_roms(argv[1], &roms), "read open ROM set");
    go64_start(&machine, &roms, (chips_audio_callback_t){.func = count_samples});
    frames(GO64_BOOT_FRAMES);
    check(go64_ready(&machine), "default Open ROMs reached READY");
    check(samples > 60000, "core produced 48 kHz mono samples");

    size_t size;
    check(!go64_read_prg("overflow.prg", argv[2], prg, &size), "reject wrapping PRG");
    check(go64_read_prg("pilot.prg", argv[2], prg, &size), "find pilot PRG in images directory");
    go64_load_prg(&machine, prg, size);
    frames(60);
    check((machine.vic.reg.ec & 15) == 2, "BASIC fixture ran after quickload");
    c64_discard(&machine);

    /* A D64's first PRG (after a SEQ file), spread over two sectors. */
    check(!go64_read_d64("pilot.prg", argv[2], prg, &size), "D64 reader wants a .d64");
    check(!go64_read_program("short.d64", argv[2], prg, &size), "reject a D64 of the wrong size");
    check(!go64_read_program("loop.d64", argv[2], prg, &size), "reject a D64 whose chain loops");
    check(go64_read_program("pilot.d64", argv[2], prg, &size) && size == 264 &&
              prg[0] == 0x01 && prg[1] == 0x08, "read the PRG from pilot.d64");
    go64_start(&machine, &roms, (chips_audio_callback_t){0});
    for (unsigned i = 0; i < GO64_BOOT_LIMIT && !go64_ready(&machine); i++) {
        frames(1);
    }
    check(go64_ready(&machine), "Open ROMs ready again");
    go64_load_prg(&machine, prg, size);
    frames(60);
    check((machine.vic.reg.ec & 15) == 2, "D64 program ran after quickload");
    c64_discard(&machine);

    char *override = go64_join(argv[2], "override");
    check(override != NULL && go64_read_roms(override, &roms), "load all three override ROMs");
    free(override);
    go64_start(&machine, &roms, (chips_audio_callback_t){0});
    frames(3);
    check(machine.rom_basic[0] == 0x42 && machine.rom_char[0] == 0x81, "use replacement BASIC and CHARGEN");
    check((machine.vic.reg.ec & 15) == 7, "CPU executed the replacement KERNAL reset vector");
    c64_discard(&machine);
    puts("go64 host smoke passed");
    return 0;
}
