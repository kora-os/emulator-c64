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

static bool prg_extension(const char *path) {
    const char *extension = strrchr(path, '.');
    return extension != NULL && strlen(extension) == 4 &&
        tolower((unsigned char)extension[1]) == 'p' &&
        tolower((unsigned char)extension[2]) == 'r' &&
        tolower((unsigned char)extension[3]) == 'g';
}

bool go64_read_prg(const char *path, const char *fallback, uint8_t *bytes, size_t *size) {
    if (!prg_extension(path)) {
        return false;
    }
    FILE *file = fopen(path, "rb");
    if (file == NULL && fallback != NULL && strpbrk(path, ":/") == NULL) {
        char *installed = go64_join(fallback, path);
        if (installed != NULL) {
            file = fopen(installed, "rb");
            free(installed);
        }
    }
    if (file == NULL) {
        return false;
    }
    size_t length = fread(bytes, 1, GO64_PRG_LIMIT, file);
    bool complete = length >= 3 && fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!complete) {
        return false;
    }
    unsigned address = bytes[0] | (unsigned)bytes[1] << 8;
    /* The core represents the exclusive end address as a 16-bit value. */
    if (length - 2 > UINT16_MAX - address) {
        return false;
    }
    *size = length;
    return true;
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
