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
        go64_exec(&machine, GO64_FRAME_US);
    }
}

static unsigned border(void) {
    return machine.vic.reg.ec & 15;
}

/* Start the machine with the cartridge NAME from DIRECTORY plugged in. */
static void plug(const char *name, const char *directory) {
    char description[80];
    snprintf(description, sizeof(description), "read cartridge %s", name);
    check(go64_read_crt(name, directory), description);
    go64_start(&machine, &roms, (chips_audio_callback_t){0});
}

/* Start the machine and wait for READY. */
static void boot(void) {
    go64_start(&machine, &roms, (chips_audio_callback_t){0});
    for (unsigned i = 0; i < GO64_BOOT_LIMIT && !go64_ready(&machine); i++) {
        frames(1);
    }
    check(go64_ready(&machine), "Open ROMs ready");
}

/* Type TEXT (at most 10 characters) through the keyboard buffer. */
static void type(const char *text) {
    size_t length = strlen(text);
    memcpy(machine.ram + 0x277, text, length);
    machine.ram[0xC6] = (uint8_t)length;
}

static void disks(const char *directory) {
    size_t size;
    /* BOOT is quickloaded and run; it loads PART through the KERNAL, past a
     * SEQ file of the same name. */
    check(go64_read_d64("multi.d64", directory, prg, &size), "read BOOT from multi.d64");
    boot();
    go64_load_prg(&machine, prg, size);
    frames(60);
    check(border() == 10, "BOOT loaded PART from the disk");
    check((machine.ram[0xFB] | machine.ram[0xFC] << 8) == 0xC000 + 300, "LOAD returned PART's end");
    c64_discard(&machine);

    /* LOAD"$",8 from BASIC: the directory, as a program at BASIC's start. */
    boot();
    type("LOAD\"$\",8\r");
    frames(60);
    const uint8_t *listing = machine.ram + 0x0801;
    check(listing[2] == 0 && listing[3] == 0 && listing[4] == 0x12 &&
              memcmp(listing + 6, "GO64 FIXTURE", 12) == 0, "directory header with the disk's name");
    const uint8_t *first = machine.ram + (listing[0] | listing[1] << 8);
    check(first[2] == 1 && memcmp(first + 4, "   \"BOOT\"", 9) == 0, "BOOT listed with its one block");
    c64_discard(&machine);

    check(go64_read_d64("missing.d64", directory, prg, &size), "read BOOT from missing.d64");
    boot();
    go64_load_prg(&machine, prg, size);
    frames(60);
    check(border() == 2, "LOAD of a missing file returned an error");
    c64_discard(&machine);
    go64_remove_disk();
}

static void cartridges(const char *directory) {
    size_t size;
    check(!go64_read_crt("pilot.prg", directory), "cartridge reader wants a .crt");
    check(!go64_read_crt("unsupported.crt", directory), "reject an Action Replay cartridge");
    check(!go64_read_crt("truncated.crt", directory), "reject a truncated CRT");
    check(!go64_read_program("ocean.crt", directory, prg, &size), "a CRT is no program");

    /* The KERNAL starts an 8K cartridge (CBM80 at $8004); BASIC stays. */
    plug("normal8k.crt", directory);
    frames(10);
    check(border() == 5, "8K cartridge started at reset");
    check(mem_rd(&machine.mem_cpu, 0xA000) == machine.rom_basic[0], "BASIC beside an 8K cartridge");
    /* Nothing has written $D011 or $D016: the display is off, and the VIC
     * must still draw the border over the whole screen. */
    chips_display_info_t display = c64_display_info(&machine);
    const uint8_t *pixels = display.frame.buffer.ptr;
    check((pixels[(display.screen.y + display.screen.height / 2) * display.frame.dim.width +
                  display.screen.x + display.screen.width / 2] & 15) == 5, "the VIC draws the border at power-on");
    machine.cpu_port = 0x37;
    m6502_t *cpu = &machine.cpu;
    cpu->out_cb(0x36, cpu->user_data); /* LORAM low: RAM at $8000 */
    check(mem_rd(&machine.mem_cpu, 0x8000) == machine.ram[0x8000], "LORAM low maps RAM over ROML");
    cpu->out_cb(0x37, cpu->user_data);
    check(mem_rd(&machine.mem_cpu, 0x8004) == 0xC3, "ROML back with LORAM high");
    c64_discard(&machine);

    plug("normal16k.crt", directory);
    frames(10);
    check(border() == 7, "16K cartridge ran its ROMH at $A000");
    c64_discard(&machine);

    plug("ultimax.crt", directory);
    frames(10);
    check(border() == 3, "Ultimax cartridge started from its reset vector");
    check(mem_rd(&machine.mem_vic, 0x3000) == 0x5A && mem_rd(&machine.mem_vic, 0xF000) == 0x5A,
          "the VIC sees ROMH in Ultimax mode");
    c64_discard(&machine);

    plug("ocean.crt", directory);
    frames(10);
    check(border() == 13, "Ocean cartridge switched to bank 2");
    check(mem_rd(&machine.mem_cpu, 0x9FFF) == 2 && mem_rd(&machine.mem_cpu, 0xBFFF) == 2,
          "Ocean bank 2 at ROML, mirrored at ROMH");
    c64_discard(&machine);

    plug("magicdesk.crt", directory);
    static const uint8_t loop[] = {0x4C, 0x18, 0x80}; /* JMP $8018, below the ROM */
    memcpy(machine.ram + 0x8018, loop, sizeof(loop));
    frames(10);
    uint16_t pc = m6502_pc(&machine.cpu);
    check(border() == 4 && pc >= 0x8018 && pc <= 0x801B, "Magic Desk switched banks, then itself off");
    check(mem_rd(&machine.mem_cpu, 0x8000) == machine.ram[0x8000], "RAM at $8000 once switched off");
    c64_discard(&machine);

    plug("easyflash.crt", directory);
    frames(10);
    check(border() == 14, "EasyFlash booted, ran its RAM routine, chose bank 1 in 16K mode");
    check(mem_rd(&machine.mem_cpu, 0xA000) == 0x77, "EasyFlash bank 1 ROMH at $A000");
    check(mem_rd(&machine.mem_vic, 0x1000) == machine.rom_char[0], "the VIC sees CHARGEN again");
    c64_discard(&machine);
    go64_remove_cart();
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
    go64_remove_disk();

    disks(argv[2]);

    cartridges(argv[2]);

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
