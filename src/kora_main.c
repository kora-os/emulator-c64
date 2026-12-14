/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "core.h"
#include "libscreen/screen.h"

#include <stdio.h>
#include <string.h>

#define C64_ROOT "emulators:c64/"
#define OPEN_ROM_DIR C64_ROOT "roms/open"
#define PCM_CAPACITY 2048

static c64_t machine;
static struct go64_roms roms;
static uint8_t prg[GO64_PRG_LIMIT];
static uint8_t held[256];
static uint8_t key_count[256];
/* The numeric keypad is a joystick: 8 4 6 2 and the corners move, 0, 5 and
 * Enter fire. Its keys are not the C64's (which has no keypad); the core's
 * own keyboard joystick would take Space and the cursor keys instead. */
static uint8_t joystick_held[256];
static unsigned joystick_port = 2;
static bool sound_enabled;
static int16_t pcm[PCM_CAPACITY * 2];
static size_t pcm_frames;

static void draw(screen_t *screen) {
    chips_display_info_t display = c64_display_info(&machine);
    const uint32_t *palette = display.palette.ptr;
    uint32_t rgb[16];
    for (unsigned i = 0; i < 16; i++) {
        uint32_t color = palette[i];
        rgb[i] = ((color & 0xFF) << 16) | (color & 0xFF00) | ((color >> 16) & 0xFF);
    }
    const uint8_t *frame = display.frame.buffer.ptr;
    int stride = display.frame.dim.width;
    for (int y = 0; y < display.screen.height; y++) {
        const uint8_t *source = frame + (display.screen.y + y) * stride + display.screen.x;
        unsigned *dest = screen->pixels + y * (screen->pitch / sizeof(*dest));
        for (int x = 0; x < display.screen.width; x++) {
            dest[x] = rgb[source[x] & 15];
        }
    }
    screen_damage(screen, 0, 0, display.screen.width, display.screen.height);
}

static void audio(const float *samples, int count, void *unused) {
    (void)unused;
    if (!sound_enabled) {
        return;
    }
    for (int i = 0; i < count && pcm_frames < PCM_CAPACITY; i++) {
        float sample = samples[i];
        if (sample < -1.0f) {
            sample = -1.0f;
        } else if (sample > 1.0f) {
            sample = 1.0f;
        }
        pcm[2 * pcm_frames] = pcm[2 * pcm_frames + 1] = (int16_t)(sample * 32767.0f);
        pcm_frames++;
    }
}

static void play_audio(void) {
    if (pcm_frames == 0) {
        return;
    }
    struct sound_info info;
    if (sound_info(&info) != 0) {
        sound_enabled = false;
    } else if (info.queued_frames < info.queue_frames) {
        size_t available = info.queue_frames - info.queued_frames;
        size_t count = pcm_frames < available ? pcm_frames : available;
        sound_enabled = sound_write(pcm, count) >= 0;
    }
    pcm_frames = 0;
}

static uint8_t c64_key(const struct input_event *event) {
    unsigned hid = event->keycode;
    bool shift = (event->modifiers & INPUT_MOD_SHIFT) != 0;
    if (hid >= KEY_A && hid < KEY_A + 26) {
        return (uint8_t)((shift ? 'a' : 'A') + hid - KEY_A);
    }
    if (hid >= KEY_F1 && hid < KEY_F1 + 8) {
        return (uint8_t)(C64_KEY_F1 + hid - KEY_F1);
    }
    switch (hid) {
    case KEY_ENTER: return C64_KEY_RETURN;
    case 0x2a: return shift ? C64_KEY_INST : C64_KEY_DEL;
    case 0x2b: return shift ? C64_KEY_RUN : C64_KEY_STOP;
    case 0x2c: return C64_KEY_SPACE;
    case 0x49: return C64_KEY_INST;
    case 0x4a: return shift ? C64_KEY_CLR : C64_KEY_HOME;
    case 0x4b: return C64_KEY_RESTORE;
    case 0x4c: return C64_KEY_DEL;
    case 0x4f: return C64_KEY_CSRRIGHT;
    case 0x50: return C64_KEY_CSRLEFT;
    case 0x51: return C64_KEY_CSRDOWN;
    case 0x52: return C64_KEY_CSRUP;
    case KEY_LEFT_CTRL:
    case 0xe4: return C64_KEY_CTRL;
    case 0xe2:
    case 0xe6: return C64_KEY_CBM;
    default:
        if (event->codepoint == 0xa3) {
            return '~'; /* Core shorthand for the C64 pound sign. */
        }
        return event->codepoint >= 33 && event->codepoint <= 126 ? (uint8_t)event->codepoint : 0;
    }
}

static uint8_t joystick_bits(unsigned hid) {
    switch (hid) {
    case 0x60: return C64_JOYSTICK_UP;
    case 0x5a: return C64_JOYSTICK_DOWN;
    case 0x5c: return C64_JOYSTICK_LEFT;
    case 0x5e: return C64_JOYSTICK_RIGHT;
    case 0x5f: return C64_JOYSTICK_UP | C64_JOYSTICK_LEFT;
    case 0x61: return C64_JOYSTICK_UP | C64_JOYSTICK_RIGHT;
    case 0x59: return C64_JOYSTICK_DOWN | C64_JOYSTICK_LEFT;
    case 0x5b: return C64_JOYSTICK_DOWN | C64_JOYSTICK_RIGHT;
    case 0x62:
    case 0x5d:
    case 0x58: return C64_JOYSTICK_BTN;
    default: return 0;
    }
}

static void update_joystick(void) {
    uint8_t mask = 0;
    for (unsigned hid = 0; hid < sizeof(joystick_held); hid++) {
        mask |= joystick_held[hid];
    }
    c64_joystick(&machine, joystick_port == 1 ? mask : 0, joystick_port == 2 ? mask : 0);
}

static void release(unsigned hid) {
    if (joystick_held[hid] != 0) {
        joystick_held[hid] = 0;
        update_joystick();
    }
    uint8_t key = held[hid];
    if (key != 0 && --key_count[key] == 0) {
        c64_key_up(&machine, key);
    }
    held[hid] = 0;
}

static bool events(screen_t *screen) {
    struct input_event event;
    while (screen_event(screen, &event)) {
        if (event.type == SCREEN_EVENT_FOCUS_LOST) {
            for (unsigned hid = 0; hid < sizeof(held); hid++) {
                release(hid);
            }
        } else if (event.keycode < sizeof(held) && event.type == INPUT_EVENT_KEY_UP) {
            release(event.keycode);
        } else if (event.keycode < sizeof(held) && event.type == INPUT_EVENT_KEY_DOWN &&
                   (event.flags & INPUT_FLAG_REPEAT) == 0 && held[event.keycode] == 0) {
            if (event.keycode == KEY_ESCAPE) {
                return false;
            }
            uint8_t bits = joystick_bits(event.keycode);
            if (bits != 0) {
                joystick_held[event.keycode] = bits;
                update_joystick();
                continue;
            }
            uint8_t key = c64_key(&event);
            if (key != 0) {
                held[event.keycode] = key;
                if (key_count[key]++ == 0) {
                    c64_key_down(&machine, key);
                }
            }
        }
    }
    return true;
}

static void usage(FILE *stream) {
    fputs("Usage: go64 [--rom open|DIR] [--joystick 1|2] [--mute] [PROGRAM.prg|DISK.d64|CARTRIDGE.crt]\n", stream);
}

int main(int argc, char **argv) {
    const char *rom_dir = OPEN_ROM_DIR;
    const char *image = NULL;
    bool mute = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0) {
            usage(stdout);
            return 0;
        }
        if (strcmp(argv[i], "--rom") == 0 && i + 1 < argc && argv[i + 1][0] != '-' &&
            argv[i + 1][0] != '\0') {
            rom_dir = argv[++i];
            if (strcmp(rom_dir, "open") == 0) {
                rom_dir = OPEN_ROM_DIR;
            }
        } else if (strcmp(argv[i], "--joystick") == 0 && i + 1 < argc &&
                   (strcmp(argv[i + 1], "1") == 0 || strcmp(argv[i + 1], "2") == 0)) {
            joystick_port = (unsigned)(argv[++i][0] - '0');
        } else if (strcmp(argv[i], "--mute") == 0) {
            mute = true;
        } else if (argv[i][0] != '-' && image == NULL) {
            image = argv[i];
        } else {
            usage(stderr);
            return 2;
        }
    }

    if (!go64_read_roms(rom_dir, &roms)) {
        return 1;
    }
    size_t prg_size = 0;
    if (image != NULL && !go64_read_crt(image, C64_ROOT "images") &&
        !go64_read_program(image, C64_ROOT "images", prg, &prg_size)) {
        fprintf(stderr, "go64: cannot load C64 image %s\n", image);
        return 1;
    }

    struct sound_info info;
    sound_enabled = !mute && sound_info(&info) == 0 && info.channels == 2 && info.rate == GO64_SAMPLE_RATE;
    go64_start(&machine, &roms, (chips_audio_callback_t){.func = audio});
    chips_display_info_t display = c64_display_info(&machine);
    screen_t *screen = screen_open_size("Commodore 64", display.screen.width, display.screen.height);
    if (screen == NULL || screen_watch_focus(screen) != 0) {
        fputs("go64: a screen manager with keyboard focus events is required\n", stderr);
        if (screen != NULL) {
            screen_close(screen);
        }
        c64_discard(&machine);
        return 1;
    }

    unsigned boot_frames = 0;
    unsigned long next = uptime_us();
    while (!screen_gone(screen) && events(screen)) {
        go64_exec(&machine, GO64_FRAME_US);
        /* The program goes in once BASIC is ready for it: before, the
         * KERNAL's start would clear it. */
        if (prg_size != 0 && ++boot_frames >= GO64_BOOT_FRAMES &&
            (go64_ready(&machine) || boot_frames >= GO64_BOOT_LIMIT)) {
            go64_load_prg(&machine, prg, prg_size);
            prg_size = 0;
        }
        draw(screen);
        play_audio();
        next += GO64_FRAME_US;
        unsigned long now = uptime_us();
        if (next > now) {
            msleep((next - now + 999) / 1000);
        } else if (now - next > GO64_FRAME_US * 2) {
            next = now;
            msleep(0);
        }
    }
    int status = screen_gone(screen) ? 1 : 0;
    screen_close(screen);
    c64_discard(&machine);
    return status;
}
