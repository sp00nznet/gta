/* GTA2 on Android (docs/android.md): the touch overlay's gamepad, "GTA2
 * touch". The rules are in gta2_android_touch.h.
 *
 * The state is set with SDL_JoystickSetVirtualButton/Axis on an open handle,
 * as the test pad's (gta2_android_pad.c) is, and SDL hands it on at its next
 * joystick update. Everything runs under s_lock: the JNI calls come on
 * Android's UI thread, gta2_android_touch_start on SDL's thread. */
#include "gta2_android_touch.h"
#include "gta2_controls3d_host.h"

#include <jni.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <SDL2/SDL.h>

#define TOUCH_BUTTONS 15                     /* SDL_CONTROLLER_BUTTON_A .. DPAD_RIGHT, as the test pad */
#define PENDING_LINES 32
#define LINE_MAX_LEN 512

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static int s_started;                        /* gta2_android_touch_start has run: the log is up, SDL's pads too */
static int s_want;                           /* the overlay is shown: the pad should be attached */
static SDL_Joystick *s_js;                   /* the open pad while attached */
static unsigned s_buttons;                   /* the overlay's last state, applied at an attach */
static int s_lx, s_ly;
static char s_pending[PENDING_LINES][LINE_MAX_LEN];
static int s_npending, s_dropped;

static Sint16 clamp16(int v) { return (Sint16)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }

/* The pad's buttons and left stick; a refusal is logged once. Under s_lock, attached. */
static void apply_state(void) {
    static int warned;
    int bad = 0;
    for (int i = 0; i < TOUCH_BUTTONS; i++)
        bad |= SDL_JoystickSetVirtualButton(s_js, i, (s_buttons >> i) & 1u ? SDL_PRESSED : SDL_RELEASED) < 0;
    bad |= SDL_JoystickSetVirtualAxis(s_js, SDL_CONTROLLER_AXIS_LEFTX, clamp16(s_lx)) < 0;
    bad |= SDL_JoystickSetVirtualAxis(s_js, SDL_CONTROLLER_AXIS_LEFTY, clamp16(s_ly)) < 0;
    if (bad && !warned) {
        warned = 1;
        printf("[touch] the virtual pad refused a state: %s\n", SDL_GetError());
    }
}

/* Attaches and opens the pad, with the overlay's last state. Under s_lock. 0, or -1 with a log line. */
static int attach(void) {
    SDL_VirtualJoystickDesc d;
    SDL_zero(d);
    d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    d.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    d.naxes = 6;                             /* left and right sticks, the two triggers (at rest at their minimum) */
    d.nbuttons = TOUCH_BUTTONS;
    d.button_mask = (1u << TOUCH_BUTTONS) - 1u;
    d.name = "GTA2 touch";
    int index = SDL_JoystickAttachVirtualEx(&d);
    if (index < 0) {
        printf("[touch] no virtual pad: %s\n", SDL_GetError());
        return -1;
    }
    s_js = SDL_JoystickOpen(index);
    if (!s_js) {
        printf("[touch] the virtual pad does not open: %s\n", SDL_GetError());
        SDL_JoystickDetachVirtual(index);
        return -1;
    }
    apply_state();
    printf("[touch] virtual pad attached (GTA2 touch)\n");
    return 0;
}

/* Neutral, closed and detached. Under s_lock, attached. */
static void detach(void) {
    SDL_JoystickID id = SDL_JoystickInstanceID(s_js);
    s_buttons = 0, s_lx = 0, s_ly = 0;
    apply_state();
    SDL_JoystickClose(s_js);
    s_js = NULL;
    int index = -1;
    for (int i = 0, n = SDL_NumJoysticks(); i < n && index < 0; i++)
        if (SDL_JoystickGetDeviceInstanceID(i) == id) index = i;
    if (index < 0 || SDL_JoystickDetachVirtual(index) < 0)
        printf("[touch] the virtual pad (instance %d) did not detach: %s\n", (int)id,
               index < 0 ? "SDL no longer lists it" : SDL_GetError());
    else
        printf("[touch] virtual pad detached (GTA2 touch)\n");
}

int gta2_android_touch_start(void) {
    int rc;
    pthread_mutex_lock(&s_lock);
    s_started = 1;
    for (int i = 0; i < s_npending; i++) printf("[touch] %s\n", s_pending[i]);
    if (s_dropped) printf("[touch] %d more lines from before the log was up were dropped\n", s_dropped);
    s_npending = s_dropped = 0;
    if (!SDL_WasInit(SDL_INIT_JOYSTICK)) {
        printf("[touch] no SDL joystick subsystem: no touch pad\n");
        rc = -1;
    } else if (!s_want) {
        printf("[touch] waiting: the overlay is hidden or not made yet\n");
        rc = 1;
    } else {
        rc = s_js || attach() == 0 ? 0 : -1;
    }
    pthread_mutex_unlock(&s_lock);
    return rc;
}

JNIEXPORT void JNICALL Java_io_github_gta2recomp_TouchPad_nativeAttach(JNIEnv *env, jclass cls) {
    (void)env, (void)cls;
    pthread_mutex_lock(&s_lock);
    s_want = 1;
    if (s_started && !s_js && SDL_WasInit(SDL_INIT_JOYSTICK)) attach();
    pthread_mutex_unlock(&s_lock);
}

JNIEXPORT void JNICALL Java_io_github_gta2recomp_TouchPad_nativeDetach(JNIEnv *env, jclass cls) {
    (void)env, (void)cls;
    pthread_mutex_lock(&s_lock);
    s_want = 0;
    s_buttons = 0, s_lx = 0, s_ly = 0;
    if (s_js) detach();
    pthread_mutex_unlock(&s_lock);
}

JNIEXPORT void JNICALL Java_io_github_gta2recomp_TouchPad_nativeState(JNIEnv *env, jclass cls, jint buttons, jint lx,
                                                                      jint ly) {
    (void)env, (void)cls;
    pthread_mutex_lock(&s_lock);
    s_buttons = (unsigned)buttons & ((1u << TOUCH_BUTTONS) - 1u);
    s_lx = lx, s_ly = ly;
    if (s_js) apply_state();
    pthread_mutex_unlock(&s_lock);
}

JNIEXPORT void JNICALL Java_io_github_gta2recomp_TouchPad_nativeLog(JNIEnv *env, jclass cls, jstring line) {
    (void)cls;
    const char *s = line ? (*env)->GetStringUTFChars(env, line, NULL) : NULL;
    if (!s) return;
    pthread_mutex_lock(&s_lock);
    if (s_started)
        printf("[touch] %s\n", s);
    else if (s_npending < PENDING_LINES)
        snprintf(s_pending[s_npending++], LINE_MAX_LEN, "%s", s);
    else
        s_dropped++;
    pthread_mutex_unlock(&s_lock);
    (*env)->ReleaseStringUTFChars(env, line, s);
}

/* The 3D camera's touch input and the game's state for the layout (gta2_controls3d_host.h's bridge, its own lock). */
JNIEXPORT void JNICALL Java_io_github_gta2recomp_TouchPad_nativeLook(JNIEnv *env, jclass cls, jfloat dYaw, jfloat dPitch) {
    (void)env, (void)cls;
    gta2_controls3d_touch_look(dYaw, dPitch);
}

JNIEXPORT void JNICALL Java_io_github_gta2recomp_TouchPad_nativeCamAction(JNIEnv *env, jclass cls, jint action) {
    (void)env, (void)cls;
    gta2_controls3d_touch_cam(action);
}

JNIEXPORT jint JNICALL Java_io_github_gta2recomp_TouchPad_nativeGameState(JNIEnv *env, jclass cls) {
    (void)env, (void)cls;
    return (jint)gta2_controls3d_state_bits();
}
