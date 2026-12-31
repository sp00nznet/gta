/* GTA2 on Android (docs/android.md): a gamepad driven by a file, for tests.
 * The format and the rules are in gta2_android_pad.h.
 *
 * The pad is an SDL virtual joystick: this file only sets its buttons and
 * axes (SDL_JoystickSetVirtualButton/Axis, which take SDL's joystick lock),
 * and SDL hands them on at its next joystick update, as it does a physical
 * pad's. The game's gta_pad.c reads it through SDL_GameController, the same
 * path as any pad; no input goes into the game's memory from here.
 *
 * Built with GTA2_PAD_PARSE_ONLY (tests/android/android_pad_test.c, on the
 * Mac) it is the line parser alone, without SDL. */
#include "gta2_android_pad.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* s[0..n) is one or more decimal digits */
static int all_digits(const char *s, size_t n) {
    if (!n) return 0;
    for (size_t i = 0; i < n; i++)
        if (s[i] < '0' || s[i] > '9') return 0;
    return 1;
}

static int all_hex(const char *s, size_t n) {
    if (!n) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return 0;
    }
    return 1;
}

/* A signed decimal of at most 6 digits in lo..hi into *out. */
static int field_int(const char *s, size_t n, long lo, long hi, int *out) {
    char buf[16];
    size_t neg = n && s[0] == '-';
    if (n - neg > 6 || !all_digits(s + neg, n - neg)) return 0;
    memcpy(buf, s, n);
    buf[n] = 0;
    long v = strtol(buf, NULL, 10);
    if (v < lo || v > hi) return 0;
    *out = (int)v;
    return 1;
}

int gta2_android_pad_parse(const char *line, gta2_pad_line *out) {
    const char *tok[5];
    size_t len[5];
    size_t end = strlen(line);
    int nt = 0;
    while (end && (line[end - 1] == '\n' || line[end - 1] == '\r')) end--;
    /* fields split by blanks or tabs; any other character (an inner newline too) belongs to a field */
    for (size_t i = 0; i < end;) {
        if (line[i] == ' ' || line[i] == '\t') { i++; continue; }
        size_t j = i;
        while (j < end && line[j] != ' ' && line[j] != '\t') j++;
        if (nt == 5) return 0;
        tok[nt] = line + i;
        len[nt++] = j - i;
        i = j;
    }
    if (nt != 5) return 0;

    gta2_pad_line p;
    char buf[32];
    if (len[0] > 20 || !all_digits(tok[0], len[0])) return 0;
    memcpy(buf, tok[0], len[0]);
    buf[len[0]] = 0;
    errno = 0;
    unsigned long long seq = strtoull(buf, NULL, 10);
    if (errno == ERANGE) return 0;
    p.seq = (uint64_t)seq;

    const char *h = tok[1];
    size_t hn = len[1];
    if (hn > 2 && h[0] == '0' && (h[1] == 'x' || h[1] == 'X')) h += 2, hn -= 2;
    if (hn > 8 || !all_hex(h, hn)) return 0;
    memcpy(buf, h, hn);
    buf[hn] = 0;
    unsigned long b = strtoul(buf, NULL, 16);
    if (b >> GTA2_PAD_BUTTONS) return 0;
    p.buttons = (unsigned)b;

    if (!field_int(tok[2], len[2], -32768, 32767, &p.lx) || !field_int(tok[3], len[3], -32768, 32767, &p.ly)) return 0;
    if (!field_int(tok[4], len[4], 1, 30000, &p.ms)) return 0;
    *out = p;
    return 1;
}

#ifndef GTA2_PAD_PARSE_ONLY

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <SDL2/SDL.h>

#define POLL_MS 10

static SDL_Joystick *s_js;
static char s_path[1024];

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* The pad's buttons and left stick; a failure is logged once. */
static void set_state(unsigned buttons, int lx, int ly) {
    static int warned;
    int bad = 0;
    for (int i = 0; i < GTA2_PAD_BUTTONS; i++)
        bad |= SDL_JoystickSetVirtualButton(s_js, i, (buttons >> i) & 1u ? SDL_PRESSED : SDL_RELEASED) < 0;
    bad |= SDL_JoystickSetVirtualAxis(s_js, SDL_CONTROLLER_AXIS_LEFTX, (Sint16)lx) < 0;
    bad |= SDL_JoystickSetVirtualAxis(s_js, SDL_CONTROLLER_AXIS_LEFTY, (Sint16)ly) < 0;
    if (bad && !warned) {
        warned = 1;
        printf("[android] pad file: the virtual pad refused a state: %s\n", SDL_GetError());
    }
}

/* The file's whole text into buf (NUL-ended): its length, or -1 when it cannot be read (not there yet). */
static int read_file(char *buf, size_t n) {
    int fd = open(s_path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t got = 0;
    while (got < n - 1) {
        ssize_t r = read(fd, buf + got, n - 1 - got);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    buf[got] = 0;
    return (int)got;
}

static void *poll_thread(void *arg) {
    (void)arg;
    char text[256], refused[256] = "";
    uint64_t last_seq = 0, until = 0;
    int have_seq = 0, held = 0;
    /* A pad.txt already there at the first read is stale (a run that ended without stop.sh): its SEQ is
     * taken as the last one applied, so it is never pressed, and the next line written is. */
    int n = read_file(text, sizeof text);
    if (n > 0 && n < (int)sizeof text - 1) {
        gta2_pad_line p;
        if (gta2_android_pad_parse(text, &p)) {
            have_seq = 1;
            last_seq = p.seq;
            printf("[android] pad file: seq %llu was there at the start: not applied\n", (unsigned long long)p.seq);
        }
    }
    for (;;) {
        n = read_file(text, sizeof text);
        if (n > 0) {
            gta2_pad_line p;
            if (n == (int)sizeof text - 1) {
                if (strcmp(refused, "(long)")) {
                    printf("[android] pad file: a line of %d bytes or more: ignored\n", n);
                    snprintf(refused, sizeof refused, "(long)");
                }
            } else if (gta2_android_pad_parse(text, &p)) {
                refused[0] = 0;
                if (!have_seq || p.seq != last_seq) {
                    have_seq = 1;
                    last_seq = p.seq;
                    set_state(p.buttons, p.lx, p.ly);
                    held = 1;
                    until = now_ms() + (uint64_t)p.ms;
                    printf("[android] pad file: seq %llu buttons %04x stick %d %d for %d ms\n", (unsigned long long)p.seq,
                           p.buttons, p.lx, p.ly, p.ms);
                }
            } else if (strcmp(refused, text)) {
                snprintf(refused, sizeof refused, "%s", text);
                text[strcspn(text, "\r\n")] = 0;
                printf("[android] pad file: \"%s\" is not SEQ BUTTONS LX LY MS: ignored\n", text);
            }
        }
        if (held && now_ms() >= until) {
            set_state(0, 0, 0);                  /* back to neutral */
            held = 0;
        }
        struct timespec ts = { 0, POLL_MS * 1000000L };
        nanosleep(&ts, NULL);
    }
    return NULL;
}

int gta2_android_pad_start(const char *path) {
    if (!path || !*path || strlen(path) >= sizeof s_path) {
        printf("[android] pad file: no usable path in GTA2_PAD_FILE: no virtual pad\n");
        return -1;
    }
    snprintf(s_path, sizeof s_path, "%s", path);
    SDL_VirtualJoystickDesc d;
    SDL_zero(d);
    d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    d.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    d.naxes = 6;                                 /* left and right sticks, the two triggers (at rest at their minimum) */
    d.nbuttons = GTA2_PAD_BUTTONS;
    d.button_mask = (1u << GTA2_PAD_BUTTONS) - 1u;
    d.name = "GTA2 pad file";
    int index = SDL_JoystickAttachVirtualEx(&d);
    if (index < 0) {
        printf("[android] pad file %s: no virtual pad: %s\n", s_path, SDL_GetError());
        return -1;
    }
    s_js = SDL_JoystickOpen(index);
    if (!s_js) {
        printf("[android] pad file %s: the virtual pad does not open: %s\n", s_path, SDL_GetError());
        SDL_JoystickDetachVirtual(index);
        return -1;
    }
    pthread_attr_t attr;
    pthread_t th;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    int err = pthread_create(&th, &attr, poll_thread, NULL);
    pthread_attr_destroy(&attr);
    if (err) {
        printf("[android] pad file %s: no poll thread: %s\n", s_path, strerror(err));
        SDL_JoystickClose(s_js);
        s_js = NULL;
        SDL_JoystickDetachVirtual(index);
        return -1;
    }
    printf("[android] pad file %s: virtual pad attached\n", s_path);
    return 0;
}

#endif
