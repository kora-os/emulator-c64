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

static const uint8_t *d64_sector(unsigned tracks, unsigned track, unsigned sector) {
    if (track == 0 || track > tracks || sector >= d64_sectors_in(track)) {
        return NULL;
    }
    unsigned index = sector;
    for (unsigned t = 1; t < track; t++) {
        index += d64_sectors_in(t);
    }
    return disk + (size_t)index * 256;
}

bool go64_read_d64(const char *path, const char *fallback, uint8_t *bytes, size_t *size) {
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
    /* The first closed PRG in the directory. A chain can be no longer than
     * the disk, which also ends a loop in a damaged one. */
    unsigned start_track = 0, start_sector = 0;
    unsigned track = 18, sector = 1;
    for (unsigned steps = 0; track != 0 && start_track == 0 && steps < D64_SECTORS_40; steps++) {
        const uint8_t *block = d64_sector(tracks, track, sector);
        if (block == NULL) {
            return false;
        }
        for (unsigned entry = 0; entry < 8; entry++) {
            const uint8_t *e = block + entry * 32;
            if ((e[2] & 0x87) == 0x82) {
                start_track = e[3];
                start_sector = e[4];
                break;
            }
        }
        track = block[0];
        sector = block[1];
    }
    if (start_track == 0) {
        return false;
    }
    size_t used = 0;
    track = start_track;
    sector = start_sector;
    for (unsigned steps = 0; track != 0; steps++) {
        const uint8_t *block = d64_sector(tracks, track, sector);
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
    if (!program_fits(bytes, used)) {
        return false;
    }
    *size = used;
    return true;
}

bool go64_read_program(const char *path, const char *fallback, uint8_t *bytes, size_t *size) {
    return go64_read_prg(path, fallback, bytes, size) || go64_read_d64(path, fallback, bytes, size);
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
}

void go64_load_prg(c64_t *machine, uint8_t *bytes, size_t size) {
    c64_quickload(machine, (chips_range_t){.ptr = bytes, .size = size});
    unsigned address = bytes[0] | (unsigned)bytes[1] << 8;
    if (address == GO64_BASIC_ADDRESS) {
        c64_basic_run(machine);
    }
}
