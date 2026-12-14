/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define CHIPS_IMPL
#include "core.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *go64_join(const char *directory, const char *name) {
    size_t length = strlen(directory);
    bool separator = length != 0 && directory[length - 1] != '/' && directory[length - 1] != ':';
    size_t size = length + (size_t)separator + strlen(name) + 1;
    char *path = malloc(size);
    if (path != NULL) {
        snprintf(path, size, "%s%s%s", directory, separator ? "/" : "", name);
    }
    return path;
}

static bool read_rom(const char *directory, const char *name, uint8_t *bytes, size_t size) {
    char *path = go64_join(directory, name);
    FILE *file = path == NULL ? NULL : fopen(path, "rb");
    bool valid = false;
    if (file != NULL) {
        valid = fread(bytes, 1, size, file) == size && fgetc(file) == EOF && !ferror(file);
        fclose(file);
    }
    if (!valid) {
        fprintf(stderr, "go64: expected a %zu-byte ROM at %s\n", size, path == NULL ? name : path);
    }
    free(path);
    return valid;
}

bool go64_read_roms(const char *directory, struct go64_roms *roms) {
    return read_rom(directory, "basic.rom", roms->basic, sizeof(roms->basic)) &&
        read_rom(directory, "kernal.rom", roms->kernal, sizeof(roms->kernal)) &&
        read_rom(directory, "chargen.rom", roms->chargen, sizeof(roms->chargen));
}

static bool has_extension(const char *path, const char *wanted) {
    const char *extension = strrchr(path, '.');
    if (extension == NULL || strlen(extension) != strlen(wanted)) {
        return false;
    }
    for (size_t i = 0; wanted[i] != '\0'; i++) {
        if (tolower((unsigned char)extension[i]) != wanted[i]) {
            return false;
        }
    }
    return true;
}

/* PATH, or a bare name in FALLBACK (the images directory). */
static FILE *open_image(const char *path, const char *fallback) {
    FILE *file = fopen(path, "rb");
    if (file == NULL && fallback != NULL && strpbrk(path, ":/") == NULL) {
        char *installed = go64_join(fallback, path);
        if (installed != NULL) {
            file = fopen(installed, "rb");
            free(installed);
        }
    }
    return file;
}

/* A program of LENGTH bytes: a load address and at least one byte, ending
 * within the 64K (the core represents the exclusive end as 16 bits). */
static bool program_fits(const uint8_t *bytes, size_t length) {
    if (length < 3) {
        return false;
    }
    unsigned address = bytes[0] | (unsigned)bytes[1] << 8;
    return length - 2 <= UINT16_MAX - address;
}

bool go64_read_prg(const char *path, const char *fallback, uint8_t *bytes, size_t *size) {
    if (!has_extension(path, ".prg")) {
        return false;
    }
    FILE *file = open_image(path, fallback);
    if (file == NULL) {
        return false;
    }
    size_t length = fread(bytes, 1, GO64_PRG_LIMIT, file);
    bool complete = fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!complete || !program_fits(bytes, length)) {
        return false;
    }
    *size = length;
    return true;
}

/* D64: 35 or 40 tracks of 256-byte sectors (21 a track to 17, 19 to 24,
 * 18 to 30, 17 beyond), optionally followed by a byte of error code a
 * sector. The directory starts at track 18, sector 1; each sector begins
 * with the next one's track and sector, or 0 and the last byte used. */
#define D64_SECTORS_35 683
#define D64_SECTORS_40 768
static uint8_t disk[D64_SECTORS_40 * 257];

static unsigned d64_sectors_in(unsigned track) {
    return track <= 17 ? 21 : track <= 24 ? 19 : track <= 30 ? 18 : 17;
}

/* The inserted disk's tracks: 35 or 40, 0 without one. */
static unsigned disk_tracks;

static const uint8_t *d64_sector(unsigned track, unsigned sector) {
    if (track == 0 || track > disk_tracks || sector >= d64_sectors_in(track)) {
        return NULL;
    }
    unsigned index = sector;
    for (unsigned t = 1; t < track; t++) {
        index += d64_sectors_in(t);
    }
    return disk + (size_t)index * 256;
}

/* A walk through the directory. An entry is 32 bytes: its type (bit 7
 * closed, bit 6 locked, 0-4 DEL, SEQ, PRG, USR, REL), the first sector,
 * the name (16 bytes padded with $A0) and at 30 its length in blocks. A
 * chain can be no longer than the disk, which also ends a loop in a
 * damaged one. */
struct d64_walk {
    unsigned track, sector, entry, steps;
};

static const uint8_t *d64_next(struct d64_walk *walk) {
    while (walk->track != 0 && walk->steps < D64_SECTORS_40) {
        const uint8_t *block = d64_sector(walk->track, walk->sector);
        if (block == NULL) {
            return NULL;
        }
        while (walk->entry < 8) {
            const uint8_t *entry = block + 32 * walk->entry++;
            if (entry[2] != 0) {
                return entry;
            }
        }
        walk->track = block[0];
        walk->sector = block[1];
        walk->entry = 0;
        walk->steps++;
    }
    return NULL;
}

static bool d64_is_program(const uint8_t *entry) {
    return (entry[2] & 0x87) == 0x82; /* a closed PRG */
}

/* The file of a directory ENTRY: its sector chain. */
static bool d64_read_file(const uint8_t *entry, uint8_t *bytes, size_t *size) {
    size_t used = 0;
    unsigned track = entry[3], sector = entry[4];
    for (unsigned steps = 0; track != 0; steps++) {
        const uint8_t *block = d64_sector(track, sector);
        if (block == NULL || steps == D64_SECTORS_40) {
            return false;
        }
        size_t count = block[0] != 0 ? 254 : block[1] >= 1 ? (size_t)block[1] - 1 : 0;
        if (used + count > GO64_PRG_LIMIT) {
            return false;
        }
        memcpy(bytes + used, block + 2, count);
        used += count;
        track = block[0];
        sector = block[1];
    }
    *size = used;
    return true;
}

void go64_remove_disk(void) {
    disk_tracks = 0;
}

bool go64_read_d64(const char *path, const char *fallback, uint8_t *bytes, size_t *size) {
    go64_remove_disk();
    if (!has_extension(path, ".d64")) {
        return false;
    }
    FILE *file = open_image(path, fallback);
    if (file == NULL) {
        return false;
    }
    size_t length = fread(disk, 1, sizeof(disk), file);
    bool complete = fgetc(file) == EOF && !ferror(file);
    fclose(file);
    unsigned tracks = length == D64_SECTORS_35 * 256 || length == D64_SECTORS_35 * 257 ? 35
        : length == D64_SECTORS_40 * 256 || length == D64_SECTORS_40 * 257 ? 40 : 0;
    if (!complete || tracks == 0) {
        return false;
    }
    disk_tracks = tracks;
    struct d64_walk walk = {18, 1, 0, 0};
    const uint8_t *entry;
    while ((entry = d64_next(&walk)) != NULL && !d64_is_program(entry)) {
    }
    if (entry == NULL || !d64_read_file(entry, bytes, size) || !program_fits(bytes, *size)) {
        go64_remove_disk();
        return false;
    }
    return true;
}

/* Whether a directory NAME matches the 1541's PATTERN of LENGTH: ? stands
 * for any character, * for the rest of the name. */
static bool d64_match(const uint8_t *pattern, size_t length, const uint8_t *name) {
    for (size_t i = 0; i < 16; i++) {
        uint8_t have = name[i] == 0xA0 ? 0 : name[i];
        if (i == length) {
            return have == 0;
        }
        if (pattern[i] == '*') {
            return true;
        }
        if (have == 0 || (pattern[i] != '?' && pattern[i] != have)) {
            return false;
        }
    }
    return length == 16 || pattern[16] == '*';
}

/* The directory as the 1541 sends it for LOAD"$": a BASIC program at $0401
 * whose line numbers are the blocks, a header with the disk's name and ID
 * (in reverse), a line a file, then the blocks free. */
static size_t d64_listing(uint8_t *bytes) {
    static const char *const types[] = {"DEL", "SEQ", "PRG", "USR", "REL"};
    const uint8_t *bam = d64_sector(18, 0);
    size_t used = 2;
    bytes[0] = 0x01;
    bytes[1] = 0x04;
    uint8_t text[40];
    unsigned blocks = 0;
    struct d64_walk walk = {18, 1, 0, 0};
    for (int line = -1;; line++) {
        size_t length = 0;
        if (line < 0) {
            text[length++] = 0x12;
            text[length++] = '"';
            memcpy(text + length, bam + 0x90, 16);
            length += 16;
            text[length++] = '"';
            text[length++] = ' ';
            for (unsigned i = 0xA2; i < 0xA7; i++) { /* the ID and DOS type */
                text[length++] = bam[i] == 0xA0 ? ' ' : bam[i];
            }
            blocks = 0;
        } else {
            const uint8_t *entry = d64_next(&walk);
            if (entry == NULL) {
                break;
            }
            blocks = entry[30] | entry[31] << 8;
            for (unsigned width = blocks < 10 ? 3 : blocks < 100 ? 2 : 1; width > 0; width--) {
                text[length++] = ' ';
            }
            text[length++] = '"';
            size_t name = 0;
            while (name < 16 && entry[5 + name] != 0xA0) {
                text[length++] = entry[5 + name++];
            }
            text[length++] = '"';
            for (; name < 16; name++) {
                text[length++] = ' ';
            }
            text[length++] = entry[2] & 0x80 ? ' ' : '*';
            memcpy(text + length, (entry[2] & 7) < 5 ? types[entry[2] & 7] : "???", 3);
            length += 3;
            text[length++] = entry[2] & 0x40 ? '<' : ' ';
        }
        unsigned next = 0x0401 + (unsigned)(used - 2) + 5 + (unsigned)length;
        uint8_t head[4] = {next & 0xFF, next >> 8, blocks & 0xFF, blocks >> 8};
        memcpy(bytes + used, head, 4);
        memcpy(bytes + used + 4, text, length);
        used += 4 + length;
        bytes[used++] = 0;
    }
    unsigned free_blocks = 0;
    for (unsigned track = 1; track <= 35; track++) {
        free_blocks += track == 18 ? 0 : bam[4 * track];
    }
    static const char blocks_free[] = "BLOCKS FREE.";
    unsigned next = 0x0401 + (unsigned)(used - 2) + 5 + (sizeof(blocks_free) - 1);
    uint8_t head[4] = {next & 0xFF, next >> 8, free_blocks & 0xFF, free_blocks >> 8};
    memcpy(bytes + used, head, 4);
    memcpy(bytes + used + 4, blocks_free, sizeof(blocks_free) - 1);
    used += 4 + sizeof(blocks_free) - 1;
    bytes[used++] = 0;
    bytes[used++] = 0;
    bytes[used++] = 0;
    return used;
}

/* What LOAD NAME (LENGTH bytes) finds on the disk, as a PRG: the
 * directory for $, or the first program the pattern matches, after an
 * optional drive (0:) and before any type (,P). 0 if there is none. */
static size_t d64_load(const uint8_t *name, size_t length, uint8_t *bytes) {
    if (length >= 2 && name[0] >= '0' && name[0] <= '9' && name[1] == ':') {
        name += 2;
        length -= 2;
    } else if (length >= 1 && name[0] == ':') {
        name++;
        length--;
    }
    const uint8_t *comma = memchr(name, ',', length);
    if (comma != NULL) {
        length = (size_t)(comma - name);
    }
    if (length >= 1 && name[0] == '$') {
        return d64_sector(18, 0) != NULL ? d64_listing(bytes) : 0;
    }
    struct d64_walk walk = {18, 1, 0, 0};
    const uint8_t *entry;
    while ((entry = d64_next(&walk)) != NULL) {
        size_t size;
        if (d64_is_program(entry) && d64_match(name, length, entry + 5)) {
            return d64_read_file(entry, bytes, &size) && size >= 2 ? size : 0;
        }
    }
    return 0;
}

bool go64_read_program(const char *path, const char *fallback, uint8_t *bytes, size_t *size) {
    return go64_read_prg(path, fallback, bytes, size) || go64_read_d64(path, fallback, bytes, size);
}

/* The expansion port. The core has none: it decodes neither the EXROM and
 * GAME lines nor I/O1 and I/O2 ($DE00-$DFFF). This file compiles the core
 * (CHIPS_IMPL), so it adds them around the core's own functions: go64_exec
 * is c64_exec's loop over _c64_tick, which then hands the cartridge the CPU's
 * accesses to I/O1 and I/O2, and the CPU port's output callback lays the
 * cartridge's ROM over the core's memory map after _c64_cpu_port_out. */
enum cart_mapper { CART_NONE, CART_NORMAL, CART_OCEAN, CART_MAGIC_DESK, CART_EASYFLASH };

static struct {
    enum cart_mapper mapper;
    /* The lines the cartridge pulls low (true: active), now and at reset. */
    bool exrom, game, reset_exrom, reset_game;
    unsigned bank, bank_mask;
    bool vic_ultimax;     /* the VIC's map holds the Ultimax ROM */
    uint8_t ram[256];     /* EasyFlash's RAM at $DF00 */
    uint8_t rom[GO64_CART_LIMIT];
} cart;

/* ROML ($8000) and ROMH ($A000 or $E000) of the selected bank: a normal
 * cartridge has one of each, Ocean and Magic Desk banks of 8K (Ocean's
 * ROMH shows the same bank), EasyFlash banks of both. */
static const uint8_t *cart_roml(void) {
    switch (cart.mapper) {
    case CART_OCEAN:
    case CART_MAGIC_DESK: return cart.rom + (size_t)cart.bank * 0x2000;
    case CART_EASYFLASH: return cart.rom + (size_t)cart.bank * 0x4000;
    default: return cart.rom;
    }
}

static const uint8_t *cart_romh(void) {
    return cart.mapper == CART_OCEAN ? cart_roml() : cart_roml() + 0x2000;
}

/* The PLA with a cartridge: 8K mode (EXROM) puts ROML at $8000 where BASIC
 * would be visible too, 16K mode (EXROM and GAME) also ROMH at $A000 in
 * place of BASIC; Ultimax (GAME) has ROML at $8000, ROMH at $E000 and I/O at
 * $D000 whatever the CPU port says, and the VIC sees ROMH's upper half at
 * $3000 of each bank. Writes under ROML and ROMH reach RAM, except in
 * Ultimax mode. Ultimax leaves the RAM at $1000-$7FFF and $C000 visible,
 * where a real machine has nothing. */
static void cart_map(c64_t *sys) {
    _c64_update_memory_map(sys);
    mem_map_ram(&sys->mem_cpu, 0, 0x8000, 0x2000, sys->ram + 0x8000);
    bool ultimax = cart.game && !cart.exrom;
    if (ultimax) {
        mem_map_rom(&sys->mem_cpu, 0, 0x8000, 0x2000, cart_roml());
        mem_map_ram(&sys->mem_cpu, 0, 0xA000, 0x2000, sys->ram + 0xA000);
        mem_map_rom(&sys->mem_cpu, 0, 0xE000, 0x2000, cart_romh());
        sys->io_mapped = true;
    } else if (cart.exrom) {
        bool hiram = (sys->cpu_port & C64_CPUPORT_HIRAM) != 0;
        bool loram = (sys->cpu_port & C64_CPUPORT_LORAM) != 0;
        if (hiram && loram) {
            mem_map_rw(&sys->mem_cpu, 0, 0x8000, 0x2000, cart_roml(), sys->ram + 0x8000);
        }
        if (cart.game && hiram) {
            mem_map_rw(&sys->mem_cpu, 0, 0xA000, 0x2000, cart_romh(), sys->ram + 0xA000);
        }
    }
    if (ultimax || cart.vic_ultimax) {
        mem_unmap_layer(&sys->mem_vic, 0);
        if (ultimax) {
            for (unsigned address = 0x3000; address < 0x10000; address += 0x4000) {
                mem_map_rom(&sys->mem_vic, 0, (uint16_t)address, 0x1000, cart_romh() + 0x1000);
            }
        } else {
            mem_map_rom(&sys->mem_vic, 0, 0x1000, 0x1000, sys->rom_char);
            mem_map_rom(&sys->mem_vic, 0, 0x9000, 0x1000, sys->rom_char);
        }
        cart.vic_ultimax = ultimax;
    }
}

static void cart_port_out(uint8_t data, void *user_data) {
    c64_t *sys = user_data;
    uint8_t before = sys->cpu_port;
    _c64_cpu_port_out(data, sys);
    if (((before ^ data) & 7) != 0) {
        cart_map(sys);
    }
}

/* EasyFlash's $DE02: bit 1 pulls EXROM low; with bit 2 set, bit 0 pulls
 * GAME low, without it the boot jumper does (Ultimax at reset). */
static void easyflash_control(uint8_t control) {
    cart.exrom = (control & 2) != 0;
    cart.game = (control & 4) == 0 || (control & 1) != 0;
}

/* The CPU's access to I/O1 or I/O2 in this cycle: the bank registers take
 * writes, and EasyFlash's RAM answers reads (the CPU takes the data bus on
 * its next tick, as from a chip). */
static void cart_io(c64_t *sys, uint64_t *pins) {
    uint16_t address = M6502_GET_ADDR(*pins);
    if (*pins & M6502_RW) {
        if (cart.mapper == CART_EASYFLASH && address >= 0xDF00) {
            M6502_SET_DATA(*pins, cart.ram[address & 0xFF]);
        }
        return;
    }
    uint8_t data = M6502_GET_DATA(*pins);
    switch (cart.mapper) {
    case CART_OCEAN:
        if (address < 0xDF00) {
            cart.bank = data & cart.bank_mask;
            cart_map(sys);
        }
        break;
    case CART_MAGIC_DESK:
        if (address < 0xDF00) {
            cart.bank = data & cart.bank_mask;
            cart.exrom = (data & 0x80) == 0; /* bit 7 switches the cartridge off */
            cart_map(sys);
        }
        break;
    case CART_EASYFLASH:
        if (address >= 0xDF00) {
            cart.ram[address & 0xFF] = data;
        } else if (address & 2) {
            easyflash_control(data);
            cart_map(sys);
        } else {
            cart.bank = data & 0x3F;
            cart_map(sys);
        }
        break;
    default:
        break;
    }
}

/* The drive: with a disk in, LOAD from device 8 reads its files. The
 * KERNAL's LOAD (the jump table's $FFD5, and $F49E behind it, which programs
 * call too) is caught as the CPU fetches it and done here, then the CPU
 * returns from it: no drive to talk to over the serial bus, so a program
 * that brings its own loader still cannot load. The KERNAL's parameters are
 * in zero page: the device at $BA, the secondary address at $B9, the name's
 * length and address at $B7 and $BB; A is 0 to load, else to verify. */
static uint8_t loaded[GO64_PRG_LIMIT];

static bool kernal_visible(const c64_t *sys) {
    bool ultimax = cart.mapper != CART_NONE && cart.game && !cart.exrom;
    return !ultimax && (sys->cpu_port & C64_CPUPORT_HIRAM) != 0;
}

static void drive_load(c64_t *sys, uint64_t *pins) {
    uint8_t *ram = sys->ram; /* zero page and the stack are always RAM */
    m6502_t *cpu = &sys->cpu;
    uint8_t name[256];
    size_t length = ram[0xB7];
    unsigned name_address = ram[0xBB] | ram[0xBC] << 8;
    for (size_t i = 0; i < length; i++) {
        name[i] = mem_rd(&sys->mem_cpu, (uint16_t)(name_address + i));
    }
    size_t size = length == 0 ? 0 : d64_load(name, length, loaded);
    if (size == 0) {
        cpu->A = length == 0 ? 8 : 4; /* MISSING FILE NAME, FILE NOT FOUND */
        cpu->P |= M6502_CF;
    } else {
        bool verify = cpu->A != 0;
        unsigned address = ram[0xB9] == 0 ? (unsigned)(cpu->X | cpu->Y << 8) : (unsigned)(loaded[0] | loaded[1] << 8);
        uint8_t status = 0x40; /* end of file */
        for (size_t i = 2; i < size && address <= 0xFFFF; i++, address++) {
            uint16_t at = (uint16_t)address;
            if (verify) {
                status |= mem_rd(&sys->mem_cpu, at) != loaded[i] ? 0x10 : 0;
            } else if (sys->io_mapped && (at & 0xF000) == 0xD000) {
                ram[at] = loaded[i]; /* under the I/O chips */
            } else {
                mem_wr(&sys->mem_cpu, at, loaded[i]);
            }
        }
        ram[0x90] |= status;
        ram[0xAE] = cpu->X = address & 0xFF; /* the end, as the KERNAL leaves it */
        ram[0xAF] = cpu->Y = (address >> 8) & 0xFF;
        cpu->P &= (uint8_t)~M6502_CF;
    }
    /* RTS, then the fetch of the caller's next instruction in place of the
     * one at the KERNAL's entry (m6502.h's way to send the CPU elsewhere). */
    uint8_t stack = cpu->S;
    uint16_t back = (uint16_t)((ram[0x100 + (uint8_t)(stack + 1)] | ram[0x100 + (uint8_t)(stack + 2)] << 8) + 1);
    cpu->S = (uint8_t)(stack + 2);
    *pins = (*pins & (M6502_IRQ | M6502_NMI | M6502_RDY | M6510_AEC)) | M6502_SYNC | M6502_RW;
    M6502_SET_ADDR(*pins, back);
    M6502_SET_DATA(*pins, mem_rd(&sys->mem_cpu, back));
    m6502_set_pc(cpu, back);
}

uint32_t go64_exec(c64_t *sys, uint32_t micro_seconds) {
    bool io = cart.mapper != CART_NONE && cart.mapper != CART_NORMAL;
    bool drive = disk_tracks != 0;
    if (!io && !drive) {
        return c64_exec(sys, micro_seconds);
    }
    uint32_t ticks = clk_us_to_ticks(C64_FREQUENCY, micro_seconds);
    uint64_t pins = sys->pins;
    for (uint32_t tick = 0; tick < ticks; tick++) {
        pins = _c64_tick(sys, pins);
        uint16_t address = M6502_GET_ADDR(pins);
        if (io && (address & 0xFE00) == 0xDE00 && sys->io_mapped) {
            cart_io(sys, &pins);
        } else if (drive && (pins & M6502_SYNC) && (address == 0xFFD5 || address == 0xF49E) &&
                   kernal_visible(sys) && sys->ram[0xBA] == 8) {
            drive_load(sys, &pins);
        }
    }
    sys->pins = pins;
    kbd_update(&sys->kbd, micro_seconds);
    return ticks;
}

static uint32_t big_endian(const uint8_t *bytes, unsigned count) {
    uint32_t value = 0;
    for (unsigned i = 0; i < count; i++) {
        value = value << 8 | bytes[i];
    }
    return value;
}

void go64_remove_cart(void) {
    cart.mapper = CART_NONE;
}

/* Where a CHIP packet of SIZE bytes for BANK at ADDRESS goes in cart.rom, or
 * -1 if this cartridge type has no such chip. */
static long chip_offset(enum cart_mapper mapper, unsigned bank, unsigned address, unsigned size) {
    switch (mapper) {
    case CART_NORMAL: {
        long offset = address == 0x8000 ? 0 : address == 0xA000 || address == 0xE000 ? 0x2000
            : address == 0xF000 ? 0x3000 : -1;
        bool fits = size == 0x1000 || size == 0x2000 || (size == 0x4000 && address == 0x8000);
        return bank == 0 && fits && offset >= 0 && offset + size <= 0x4000 ? offset : -1;
    }
    case CART_OCEAN:
    case CART_MAGIC_DESK:
        return bank < (mapper == CART_OCEAN ? 64u : 128u) && size == 0x2000 &&
            (address == 0x8000 || address == 0xA000) ? (long)bank * 0x2000 : -1;
    case CART_EASYFLASH:
        if (bank >= 64 || (size == 0x4000 && address != 0x8000)) {
            return -1;
        }
        return size == 0x4000 || (size == 0x2000 && address == 0x8000) ? (long)bank * 0x4000
            : size == 0x2000 && (address == 0xA000 || address == 0xE000) ? (long)bank * 0x4000 + 0x2000 : -1;
    default:
        return -1;
    }
}

/* CRT: a header ("C64 CARTRIDGE   ", its length, version, hardware type,
 * EXROM and GAME as the cartridge leaves them, 0 for low), then CHIP
 * packets (their length, type, bank, load address, size, the ROM), all
 * numbers big-endian. */
static bool read_crt(FILE *file, const char *path) {
    uint8_t header[64];
    if (fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, "C64 CARTRIDGE   ", 16) != 0) {
        return false;
    }
    uint32_t header_size = big_endian(header + 16, 4);
    unsigned type = big_endian(header + 22, 2);
    enum cart_mapper mapper = type == 0 ? CART_NORMAL : type == 5 ? CART_OCEAN
        : type == 19 ? CART_MAGIC_DESK : type == 32 ? CART_EASYFLASH : CART_NONE;
    if (mapper == CART_NONE) {
        fprintf(stderr, "go64: %s is a cartridge of type %u: go64 runs types 0 (normal), "
                "5 (Ocean), 19 (Magic Desk) and 32 (EasyFlash)\n", path, type);
        return false;
    }
    if (header_size > sizeof(header) && fseek(file, (long)header_size, SEEK_SET) != 0) {
        return false;
    }
    memset(cart.rom, 0xFF, sizeof(cart.rom));
    unsigned chips = 0, last_bank = 0;
    uint8_t chip[16];
    size_t count;
    while ((count = fread(chip, 1, sizeof(chip), file)) == sizeof(chip)) {
        uint32_t length = big_endian(chip + 4, 4);
        unsigned bank = big_endian(chip + 10, 2);
        unsigned address = big_endian(chip + 12, 2);
        unsigned size = big_endian(chip + 14, 2);
        long offset = chip_offset(mapper, bank, address, size);
        if (memcmp(chip, "CHIP", 4) != 0 || length < sizeof(chip) + size || offset < 0 ||
            fread(cart.rom + offset, 1, size, file) != size ||
            (length > sizeof(chip) + size && fseek(file, (long)(length - sizeof(chip) - size), SEEK_CUR) != 0)) {
            return false;
        }
        if (mapper == CART_NORMAL && size == 0x1000) {
            /* A 4K ROM is mirrored in its 8K window. */
            memcpy(cart.rom + (offset ^ 0x1000), cart.rom + offset, size);
        }
        chips++;
        last_bank = bank > last_bank ? bank : last_bank;
    }
    if (count != 0 || ferror(file) || chips == 0) {
        return false;
    }
    unsigned mask = 1;
    while (mask <= last_bank) {
        mask <<= 1;
    }
    cart.bank_mask = mask - 1;
    switch (mapper) {
    case CART_NORMAL:
        cart.reset_exrom = header[24] == 0;
        cart.reset_game = header[25] == 0;
        if (!cart.reset_exrom && !cart.reset_game) {
            return false;
        }
        break;
    case CART_OCEAN:
        /* 16K mode, ROMH showing ROML's bank, but 8K for 512K (as VICE). */
        cart.reset_exrom = true;
        cart.reset_game = last_bank < 32;
        break;
    case CART_MAGIC_DESK:
        cart.reset_exrom = true;
        cart.reset_game = false;
        break;
    default:
        cart.reset_exrom = false; /* EasyFlash boots in Ultimax mode */
        cart.reset_game = true;
        break;
    }
    cart.mapper = mapper;
    return true;
}

bool go64_read_crt(const char *path, const char *fallback) {
    go64_remove_cart();
    if (!has_extension(path, ".crt")) {
        return false;
    }
    FILE *file = open_image(path, fallback);
    if (file == NULL) {
        return false;
    }
    bool valid = read_crt(file, path);
    fclose(file);
    if (!valid) {
        go64_remove_cart();
    }
    return valid;
}

static void cart_plug(c64_t *sys) {
    cart.bank = 0;
    cart.exrom = cart.reset_exrom;
    cart.game = cart.reset_game;
    cart.vic_ultimax = false;
    memset(cart.ram, 0, sizeof(cart.ram));
    sys->cpu.out_cb = cart_port_out;
    cart_map(sys);
}

bool go64_ready(const c64_t *machine) {
    static const uint8_t ready_codes[] = {18, 5, 1, 4, 25, 46}; /* READY. in screen codes */
    for (unsigned offset = 0x400; offset + sizeof(ready_codes) <= 0x7e8; offset++) {
        if (memcmp(machine->ram + offset, ready_codes, sizeof(ready_codes)) == 0) {
            return true;
        }
    }
    return false;
}

void go64_start(c64_t *machine, const struct go64_roms *roms, chips_audio_callback_t audio) {
    c64_init(machine, &(c64_desc_t){
        .audio = {.callback = audio, .sample_rate = GO64_SAMPLE_RATE},
        .roms = {
            .basic = {(void *)roms->basic, sizeof(roms->basic)},
            .kernal = {(void *)roms->kernal, sizeof(roms->kernal)},
            .chars = {(void *)roms->chargen, sizeof(roms->chargen)},
        },
    });
    /* The upstream character map registers '0' on both layers, so the
     * shifted registration wins. Use the unshifted key for ordinary 0. */
    kbd_register_key(&machine->kbd, '0', 3, 4, 0);
    /* The VIC sets its border positions only when $D011 and $D016 are
     * written; a cartridge that never writes them would get no border. Set
     * them for the registers' power-on value, 0. */
    _m6569_io_update_border_rsel(&machine->vic.brd, 0);
    _m6569_io_update_border_csel(&machine->vic.brd, 0);
    if (cart.mapper != CART_NONE) {
        cart_plug(machine);
    }
}

void go64_load_prg(c64_t *machine, uint8_t *bytes, size_t size) {
    c64_quickload(machine, (chips_range_t){.ptr = bytes, .size = size});
    unsigned address = bytes[0] | (unsigned)bytes[1] << 8;
    if (address == GO64_BASIC_ADDRESS) {
        c64_basic_run(machine);
    }
}
