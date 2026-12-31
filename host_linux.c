// The Linux side: one surface per screen on the background layer, and OpenGL to draw the particles as liquid.
// Blood owns the loop: it calls wait(), moves the world, then calls draw().
#include "host.h"
#include "render_gl.h"
#include "cursor-shape-v1.h"
#include "viewporter.h"
#include "wlr-layer-shell-unstable-v1.h"
#include "xdg-output-unstable-v1.h"
#include <EGL/eglext.h>
#include <errno.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-egl.h>

enum { FPS = 30, SCREENS = 16 };
static const int64_t SECOND = 1000000000;

typedef struct {
    struct wl_output *output;
    uint32_t id;
    char name[64];
    int x, y;                        // in points, among the other screens
    int real_w, real_h;              // in pixels of the screen
    int64_t period;                  // between two refreshes, in nanoseconds
    struct zxdg_output_v1 *place;
    Space space;

    struct wl_surface *surface;      // what follows lives and dies with the surface
    struct zwlr_layer_surface_v1 *layer;
    struct wp_viewport *viewport;
    struct wl_callback *shown;       // pending until the compositor wants another picture
    struct wl_egl_window *window;
    EGLSurface egl;
    Glass glass;
    int w, h;                        // in points
    int px, py;                      // in pixels of the picture
    unsigned drawn;                  // the last request that it shows
    enum { NONE, AROUND, ALL } takes;        // which hands, the mouse and the fingers, instead of leaving them to the desktop below
} Screen;

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct zwlr_layer_shell_v1 *shell;
static struct wp_viewporter *viewporter;
static struct zxdg_output_manager_v1 *places;
static struct wl_seat *seat;
static struct wl_pointer *pointer;
static struct wl_touch *touch;       // only with a screen that feels fingers
static struct wp_cursor_shape_manager_v1 *shapes;
static Screen *screens[SCREENS];     // the first one gives its size to the desktop
static int screen_count;
static EGLDisplay egl;
static EGLConfig config;
static EGLContext gl;
static int wake = -1;                // where a signal asks to leave
static int resting;                  // timer: gives the memory back once nothing moves
static unsigned wanted = 1, taken;   // counts the requests, and those that this frame answers: a screen that is busy or hidden catches up later
static int64_t started, touched;     // the last frame, the last sign of a finger
static struct { int x, y; int64_t moved; } mouse = {-10000, -10000, 0};      // over all the screens, and its last move
static struct { bool on; int frames; int64_t since, thinking; double simulation; } stats;

void request_frame(void) { wanted++; }

static int64_t now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * SECOND + t.tv_nsec;
}

// A button of the mouse, or a finger, on the wallpaper. A finger has a screen, and its place there in points. It keeps them
// once it is gone, until the mouse moves.
static struct { bool down, digging, fresh, given; const Screen *finger; int32_t id; float x, y; } press;
static void press_on(const Screen *finger, bool digging) {
    press.finger = finger;
    press.digging = digging;
    press.down = press.fresh = true;
    request_frame();
}
static void press_off(void) { press.down = false; request_frame(); }
static void press_forget(void) { press.down = press.fresh = false; press.finger = NULL; }
// Whether it is down for this frame. One that is too quick for the frames still gets one, and two in a row stay apart.
static bool pressed(void) {
    press.given = press.fresh ? !press.given : press.down;
    if (press.given) press.fresh = false;
    if (press.fresh || press.given != press.down) request_frame();
    return press.given;
}

static void quit(int) {
    const int e = errno;
    if (write(wake, &(uint64_t){1}, 8) < 0) {}
    errno = e;
}
static void leave(int) { control_save(); exit(0); }

EGLContext context(EGLDisplay d, EGLConfig c) {
    eglBindAPI(EGL_OPENGL_ES_API);
    // The desktop goes before its wallpaper, where the driver knows how to choose.
    const char *all = eglQueryString(d, EGL_EXTENSIONS);
    const bool ranks = all && strstr(all, "EGL_IMG_context_priority");
    EGLContext made = eglCreateContext(d, c, EGL_NO_CONTEXT, (EGLint[]){EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0,
        ranks ? EGL_CONTEXT_PRIORITY_LEVEL_IMG : EGL_NONE, EGL_CONTEXT_PRIORITY_LOW_IMG, EGL_NONE});
    if (made == EGL_NO_CONTEXT) fprintf(stderr, "vivarium: no OpenGL ES 3 here (0x%x)\n", (unsigned)eglGetError());
    return made;
}

// The picture is as sharp as the screen up to this many pixels. Beyond, it has one pixel per point, or fewer on a
// desktop larger than that, and the compositor enlarges it, as on macOS: the creatures are soft, and four times the
// pixels cost four times the GPU.
static const double MOST_PIXELS = 3.7e6;
static void measure(Screen *s) {
    double w = s->real_w, h = s->real_h;
    if ((w > h) != (s->w > s->h)) { w = s->real_h; h = s->real_w; }      // a screen turned on its side
    if (w * h > MOST_PIXELS) { w = s->w; h = s->h; }
    const double fit = fmin(1, sqrt(MOST_PIXELS / (w * h)));
    s->px = (int)fmax(1, round(w * fit));
    s->py = (int)fmax(1, round(h * fit));
    if (s->window) wl_egl_window_resize(s->window, s->px, s->py, 0, 0);
    request_frame();
}

static void hide(Screen *s) {
    if (press.finger == s) press_forget();
    if (s->shown) wl_callback_destroy(s->shown);
    if (s->egl) {
        eglMakeCurrent(egl, s->egl, s->egl, gl);
        render_forget_glass(&s->glass);
        eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, gl);
        eglDestroySurface(egl, s->egl);
    }
    if (s->window) wl_egl_window_destroy(s->window);
    if (s->viewport) wp_viewport_destroy(s->viewport);
    if (s->layer) zwlr_layer_surface_v1_destroy(s->layer);
    if (s->surface) wl_surface_destroy(s->surface);
    s->shown = NULL; s->egl = NULL; s->window = NULL; s->viewport = NULL; s->layer = NULL; s->surface = NULL;
    s->w = s->h = 0;
}

// The mouse goes through to the desktop below, except to draw and erase walls. A surface can't take the fingers alone: for the
// other tools, on a screen that feels them, it takes both once the mouse rests, but not where it rests. So a double click still
// finds the desktop.
static bool walls(void) { return (int)settings.tool == DRAW || (int)settings.tool == ERASE; }
static void take_hands(Screen *s) {
    const bool fingers = touch && (int)settings.tool != NOTHING && !settings.paused && now() - mouse.moved > SECOND;
    const int takes = walls() ? ALL : !fingers ? NONE : mouse.moved > touched ? AROUND : ALL;
    if (takes == (int)s->takes) return;
    s->takes = takes;
    struct wl_region *hands = wl_compositor_create_region(compositor);
    if (takes != NONE) wl_region_add(hands, 0, 0, INT32_MAX, INT32_MAX);
    if (takes == AROUND) wl_region_subtract(hands, mouse.x - s->x - 16, mouse.y - s->y - 16, 32, 32);
    wl_surface_set_input_region(s->surface, hands);
    wl_region_destroy(hands);
}

// The first screen gives its shape to the world, and the others show the middle of it. After one on its side, the creatures
// would be huge on all of them: a wide one goes first. One without a mode, a monitor that is switched off, goes last.
static int rank(const Screen *s) { return !s->real_w ? 0 : s->w <= s->h ? 1 : 2; }
static void order(void) {
    for (int i = 1; i < screen_count; i++) {
        Screen *s = screens[i];
        if (rank(s) > rank(screens[0])) { screens[i] = screens[0]; screens[0] = s; }
    }
}

static void configure(void *data, struct zwlr_layer_surface_v1 *layer, uint32_t serial, uint32_t w, uint32_t h) {
    Screen *s = data;
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    if (!w || !h) return;
    s->w = (int)w; s->h = (int)h;
    order();                         // Hyprland says nothing else of a screen that is turned while it is on
    measure(s);
    wp_viewport_set_destination(s->viewport, s->w, s->h);
    struct wl_region *all = wl_compositor_create_region(compositor);
    wl_region_add(all, 0, 0, s->w, s->h);
    wl_surface_set_opaque_region(s->surface, all);
    wl_region_destroy(all);
    if (s->window) return;
    s->window = wl_egl_window_create(s->surface, s->px, s->py);
    s->egl = eglCreatePlatformWindowSurface(egl, config, s->window, NULL);
    eglMakeCurrent(egl, s->egl, s->egl, gl);
    eglSwapInterval(egl, 0);         // the compositor's callback gives the rhythm
}
static void closed(void *data, struct zwlr_layer_surface_v1 *) { hide(data); }

static void show(Screen *s) {
    static const struct zwlr_layer_surface_v1_listener on_layer = {configure, closed};
    s->surface = wl_compositor_create_surface(compositor);
    s->viewport = wp_viewporter_get_viewport(viewporter, s->surface);
    s->takes = ALL;                  // as any new surface
    take_hands(s);
    s->layer = zwlr_layer_shell_v1_get_layer_surface(shell, s->surface, s->output, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "vivarium");
    zwlr_layer_surface_v1_set_anchor(s->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                               ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(s->layer, -1);
    zwlr_layer_surface_v1_add_listener(s->layer, &on_layer, s);
    wl_surface_commit(s->surface);
}

static void output_geometry(void *, struct wl_output *, int32_t, int32_t, int32_t, int32_t, int32_t, const char *, const char *, int32_t) {}
static void output_mode(void *data, struct wl_output *, uint32_t flags, int32_t w, int32_t h, int32_t refresh) {
    Screen *s = data;
    if (!(flags & WL_OUTPUT_MODE_CURRENT)) return;
    s->real_w = w; s->real_h = h;
    if (refresh > 0) s->period = 1000 * SECOND / refresh;
}
static void output_done(void *data, struct wl_output *) {
    Screen *s = data;
    if (!strcmp(s->name, "FALLBACK")) s->real_w = 0;     // what Hyprland keeps when every monitor has gone: nobody sees it
    order();
    if (!s->surface && s->real_w && omarchy_shows()) show(s);
    if (s->window) measure(s);       // its new pixels may be announced after its new size in points
}
static void output_scale(void *, struct wl_output *, int32_t) {}
static void output_name(void *data, struct wl_output *, const char *name) { Screen *s = data; snprintf(s->name, sizeof s->name, "%s", name); }
static void output_description(void *, struct wl_output *, const char *) {}
static const struct wl_output_listener on_output = {output_geometry, output_mode, output_done, output_scale, output_name, output_description};

static void place_position(void *data, struct zxdg_output_v1 *, int32_t x, int32_t y) { Screen *s = data; s->x = x; s->y = y; }
static void place_size(void *, struct zxdg_output_v1 *, int32_t, int32_t) {}
static void place_done(void *, struct zxdg_output_v1 *) {}
static void place_text(void *, struct zxdg_output_v1 *, const char *) {}
static const struct zxdg_output_v1_listener on_place = {place_position, place_size, place_done, place_text, place_text};

static void pointer_enter(void *, struct wl_pointer *p, uint32_t serial, struct wl_surface *, wl_fixed_t, wl_fixed_t) {
    if (!shapes) return;
    struct wp_cursor_shape_device_v1 *shape = wp_cursor_shape_manager_v1_get_pointer(shapes, p);
    wp_cursor_shape_device_v1_set_shape(shape, serial, walls() ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CROSSHAIR : WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
    wp_cursor_shape_device_v1_destroy(shape);
}
static void pointer_leave(void *, struct wl_pointer *, uint32_t, struct wl_surface *) { if (!press.finger) press_off(); }
static void pointer_motion(void *, struct wl_pointer *, uint32_t, wl_fixed_t, wl_fixed_t) { if (press.down) request_frame(); }
static void pointer_button(void *, struct wl_pointer *, uint32_t, uint32_t, uint32_t button, uint32_t state) {
    if (!walls()) { mouse.moved = now(); return; }       // it was for the desktop, which gets the next ones once the mouse has moved
    if (button != BTN_LEFT && button != BTN_RIGHT) return;
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) press_on(NULL, button == BTN_RIGHT);
    else press_off();
}
static void pointer_axis(void *, struct wl_pointer *, uint32_t, uint32_t, wl_fixed_t) {}

// One finger has the hand at a time, the first to land. Hyprland never makes a mouse of it. A finger has the smallest number that is
// free. When another one touches something else, Hyprland may not say that ours has gone: the next finger alone, number 0, takes its place.
static void touch_motion(void *, struct wl_touch *, uint32_t, int32_t id, wl_fixed_t x, wl_fixed_t y) {
    if (!press.down || !press.finger || press.id != id) return;
    press.x = (float)wl_fixed_to_double(x); press.y = (float)wl_fixed_to_double(y);
    touched = now();
    request_frame();
}
static void touch_down(void *, struct wl_touch *t, uint32_t, uint32_t time, struct wl_surface *surface, int32_t id, wl_fixed_t x, wl_fixed_t y) {
    if (press.down && press.finger && press.id < id) return;
    for (int i = 0; i < screen_count; i++) {
        if (!surface || screens[i]->surface != surface) continue;
        press_on(screens[i], false);
        press.id = id;
        touch_motion(NULL, t, time, id, x, y);
    }
}
static void touch_up(void *, struct wl_touch *, uint32_t, uint32_t, int32_t id) {
    if (!press.finger || press.id != id) return;
    touched = now();
    press_off();
}
static void touch_frame(void *, struct wl_touch *) {}
static void touch_cancel(void *, struct wl_touch *) { if (press.finger) press_off(); }

static void seat_abilities(void *, struct wl_seat *s, uint32_t able) {
    static const struct wl_pointer_listener on_pointer = {.enter = pointer_enter, .leave = pointer_leave, .motion = pointer_motion, .button = pointer_button, .axis = pointer_axis};
    static const struct wl_touch_listener on_touch = {.down = touch_down, .up = touch_up, .motion = touch_motion, .frame = touch_frame, .cancel = touch_cancel};
    if ((able & WL_SEAT_CAPABILITY_POINTER) && !pointer) wl_pointer_add_listener(pointer = wl_seat_get_pointer(s), &on_pointer, NULL);
    if (!(able & WL_SEAT_CAPABILITY_POINTER) && pointer) { wl_pointer_destroy(pointer); pointer = NULL; if (!press.finger) press_off(); }
    if ((able & WL_SEAT_CAPABILITY_TOUCH) && !touch) wl_touch_add_listener(touch = wl_seat_get_touch(s), &on_touch, NULL);
    if (!(able & WL_SEAT_CAPABILITY_TOUCH) && touch) { wl_touch_destroy(touch); touch = NULL; if (press.finger) press_off(); }
}
static const struct wl_seat_listener on_seat = {.capabilities = seat_abilities};

static void appeared(void *, struct wl_registry *registry, uint32_t id, const char *type, uint32_t version) {
    #define BIND(object, kind, most) if (!strcmp(type, kind.name)) object = wl_registry_bind(registry, id, &kind, version < most ? version : most)
    BIND(compositor, wl_compositor_interface, 4);
    BIND(shell, zwlr_layer_shell_v1_interface, 2);
    BIND(viewporter, wp_viewporter_interface, 1);
    BIND(places, zxdg_output_manager_v1_interface, 3);
    BIND(shapes, wp_cursor_shape_manager_v1_interface, 1);
    if (!seat && !strcmp(type, wl_seat_interface.name)) {
        BIND(seat, wl_seat_interface, 1);
        wl_seat_add_listener(seat, &on_seat, NULL);
    }
    if (!strcmp(type, wl_output_interface.name) && screen_count < SCREENS) {
        Screen *s = screens[screen_count++] = calloc(1, sizeof *s);
        *s = (Screen){.id = id, .period = SECOND / 60};
        BIND(s->output, wl_output_interface, 4);
        wl_output_add_listener(s->output, &on_output, s);
        if (places) zxdg_output_v1_add_listener(s->place = zxdg_output_manager_v1_get_xdg_output(places, s->output), &on_place, s);
    }
    #undef BIND
}
static void vanished(void *, struct wl_registry *, uint32_t id) {
    for (int i = 0; i < screen_count; i++) {
        Screen *s = screens[i];
        if (s->id != id) continue;
        hide(s);
        if (s->place) zxdg_output_v1_destroy(s->place);
        wl_output_destroy(s->output);
        free(s);
        memmove(screens + i, screens + i + 1, (size_t)(--screen_count - i) * sizeof *screens);
        order();
        request_frame();
        return;
    }
}

void set_space(const char *screen, Space space) {
    for (int i = 0; i < screen_count; i++) {
        Screen *s = screens[i];
        if (strcmp(s->name, screen)) continue;
        // Hyprland puts the last to join a layer above the others. Nothing shows, as another wallpaper hides ours.
        // Moving the surface to another layer and back isn't sure: Hyprland may take both moves at once, as none.
        if (space.buried && s->surface) { hide(s); show(s); }
        if (memcmp(&space, &s->space, sizeof space)) request_frame();
        // Omarchy reads our still, not the screen: its dark band must be where the bar is now.
        if (s == screens[0] && (space.left > s->space.left || space.top > s->space.top || space.right > s->space.right || space.bottom > s->space.bottom)) omarchy_new_still();
        s->space = space;
    }
}

void screens_changed(void) {
    static float tool;
    if (tool != settings.tool) press_forget();
    tool = settings.tool;
    for (int i = 0; i < screen_count; i++) {
        Screen *s = screens[i];
        if (omarchy_shows() && !s->surface && s->real_w) show(s);
        else if (!omarchy_shows() && s->surface) hide(s);
    }
}

// Handles what has arrived, after waiting for it up to `wait` nanoseconds, or for good if negative.
static void pump(int64_t wait) {
    if (wl_display_dispatch_pending(display) >= 0 && wl_display_prepare_read(display) == 0) {
        wl_display_flush(display);
        struct pollfd from[1 + WATCHED] = {{wl_display_get_fd(display), POLLIN, 0}};
        const int n = gather(from + 1);
        ppoll(from, (nfds_t)n + 1, wait < 0 ? NULL : &(struct timespec){wait / SECOND, wait % SECOND}, NULL);
        if (from[0].revents) wl_display_read_events(display);
        else wl_display_cancel_read(display);
        // Only now: what they do may draw, and drawing reads events too.
        serve(from + 1, n);
    }
    if (wl_display_dispatch_pending(display) >= 0) return;
    fprintf(stderr, "vivarium: the desktop is gone\n");
    control_save();
    exit(1);
}

static void rest(int) {
    for (int i = 0; i < screen_count; i++) render_forget_glass(&screens[i]->glass);
    render_release();
}

int viv_open(float, float *size, size_t n) {
    if (n < 2) return 0;
    stats.on = getenv("VIVARIUM_STATS") != NULL;
    wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    watch(wake, leave);
    signal(SIGINT, quit);
    signal(SIGTERM, quit);
    signal(SIGHUP, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    if (!control_open()) return 0;

    display = wl_display_connect(NULL);
    if (!display) { fprintf(stderr, "vivarium: no Wayland session\n"); return 0; }
    static const struct wl_registry_listener on_registry = {appeared, vanished};
    wl_registry_add_listener(wl_display_get_registry(display), &on_registry, NULL);
    omarchy_open();
    // The screens may be announced before the manager of their places.
    wl_display_roundtrip(display);
    if (!compositor || !shell || !viewporter) { fprintf(stderr, "vivarium: this desktop has no background layer\n"); return 0; }
    for (int i = 0; i < screen_count; i++) {
        Screen *s = screens[i];
        if (places && !s->place) zxdg_output_v1_add_listener(s->place = zxdg_output_manager_v1_get_xdg_output(places, s->output), &on_place, s);
    }

    egl = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, NULL);
    EGLint found = 0;
    if (!eglInitialize(egl, NULL, NULL) ||
        !eglChooseConfig(egl, (EGLint[]){EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE}, &config, 1, &found) || !found) {
        fprintf(stderr, "vivarium: no EGL here (0x%x)\n", (unsigned)eglGetError());
        return 0;
    }
    gl = context(egl, config);
    if (gl == EGL_NO_CONTEXT || !eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, gl) || !render_setup()) return 0;
    resting = timer(rest);
    wl_display_roundtrip(display);               // Hyprland calls the screens by their names, which have only come now
    hypr_open();
    while (!screen_count || !screens[0]->w) pump(-1);
    size[0] = (float)screens[0]->w; size[1] = (float)screens[0]->h;
    stats.since = now();
    return 1;
}

// Every screen looks at the same world, and cuts what goes beyond its own shape: the part of the desktop it shows,
// from the top left, and how much it is enlarged.
typedef struct { float x, y, w, h, fit; } Part;
static Part part(const Screen *s) {
    const float w = (float)screens[0]->w, h = (float)screens[0]->h;
    const float fit = fmaxf((float)s->w / w, (float)s->h / h), own_w = (float)s->w / fit, own_h = (float)s->h / fit;
    return (Part){(w - own_w) / 2, (h - own_h) / 2, own_w, own_h, fit};
}

// How long a frame lasts, in nanoseconds: the whole number of refreshes that comes nearest to FPS.
static int64_t pace(const Screen *s) {
    int64_t n = (SECOND / FPS + s->period / 2) / s->period;
    return (n < 1 ? 1 : n) * s->period;
}

// Where the mouse or the finger is on the desktop, in points from the bottom left, and whether it presses. Far away when there
// is nobody.
typedef struct { float x, y; bool pressed; } Hand;
static Hand find_hand(void) {
    const int from_x = mouse.x, from_y = mouse.y;
    hypr_pointer(&mouse.x, &mouse.y);        // too busy to answer: the mouse rests where it was
    // The mouse takes over from the finger, unless it only shakes with the desk under it, or had moved before the finger landed.
    const bool shakes = (press.down && press.finger) || now() - touched < SECOND / 2;
    if (abs(mouse.x - from_x) + abs(mouse.y - from_y) > (shakes ? 8 : 0)) {
        mouse.moved = now();
        if (press.finger && !press.fresh) press_forget();
    }
    Hand hand = {-1e4f, -1e4f, pressed()};
    for (int i = 0; i < screen_count; i++) {
        const Screen *s = screens[i];
        const float x = press.finger ? press.x : (float)(mouse.x - s->x), y = press.finger ? press.y : (float)(mouse.y - s->y);
        if (press.finger ? !hand.pressed || s != press.finger : x < 0 || y < 0 || x >= (float)s->w || y >= (float)s->h) continue;
        const Part p = part(s);
        hand.x = p.x + x / p.fit;
        hand.y = (float)screens[0]->h - p.y - y / p.fit;
        break;
    }
    return hand;
}

int viv_wait(uint64_t, float *frame, size_t n, int idle) {
    for (int64_t wait = 0;;) {
        pump(wait);
        wait = -1;
        bool ready = false;
        for (int i = 0; i < screen_count; i++) {
            const Screen *s = screens[i];
            ready |= s->egl && !s->space.covered && !s->shown && (!idle || s->drawn != wanted);
        }
        if (!ready) continue;
        const Screen *s = screens[0];
        if (!s->w) continue;                     // the first screen has just left, another one takes its place
        static int w, h;                         // Omarchy reads our still, not the screen: its dark band must fit the bar on this one
        if (w && (s->w != w || s->h != h)) omarchy_new_still();
        w = s->w; h = s->h;
        const int64_t t = now(), next = started + pace(s);
        if (t < next) { wait = next - t; continue; }
        started = t - next < pace(s) ? next : t;
        ring(resting, 5000);                     // not on short pauses, nor while walls are drawn
        taken = wanted;
        const Hand hand = find_hand();           // may ask for another frame
        const Actions actions = control_take_actions();
        const float all[] = {hand.x, hand.y, hand.pressed && !press.digging, hand.pressed && press.digging, (float)s->w, (float)s->h, settings.paused ? 0 : settings.speed, (float)settings.species,
                             settings.crowd, settings.tall, settings.ground, settings.tool, settings.scene, settings.mood, settings.dim,
                             actions.renew, actions.wipe, (float)actions.checked};
        if (n != sizeof all / sizeof *all) abort();        // main.blood reads another list than this one
        memcpy(frame, all, sizeof all);
        stats.thinking = now();
        return 1;
    }
}

static void presented(void *data, struct wl_callback *callback, uint32_t) {
    Screen *s = data;
    wl_callback_destroy(callback);
    s->shown = NULL;
}

void viv_walls(const float *solid, size_t n, unsigned cols, unsigned rows) {
    if ((!display && !headless()) || n < (size_t)cols * rows) return;
    render_walls(solid, cols, rows);
}

void viv_draw(const float *drops, size_t floats, float unit, float margin, float time) {
    static const struct wl_callback_listener on_shown = {presented};
    stats.simulation += (double)(now() - stats.thinking);
    const float w = (float)screens[0]->w, h = (float)screens[0]->h;
    bool ready = false;
    for (int i = 0; i < screen_count; i++) {
        Screen *s = screens[i];
        if (!s->egl || s->space.covered || s->shown || !eglMakeCurrent(egl, s->egl, s->egl, gl)) continue;
        const Part p = part(s);
        const View view = {.w = w, .h = h, .unit = unit, .margin = margin, .time = time, .scale = (float)s->px / p.w, .scene = settings.scene,
                           .mood = settings.mood, .dim = settings.dim, .x = p.x, .y = p.y, .own_w = p.w, .own_h = p.h,
                           .left = s->space.left / p.fit, .top = s->space.top / p.fit, .right = s->space.right / p.fit, .bottom = s->space.bottom / p.fit, .shade = settings.shade};
        if (!ready) render_particles(drops, floats, view);
        ready = true;
        if (s == screens[0] && omarchy_wants_still()) {
            // Omarchy reads this picture instead of the screen. Its bar must find a dark band behind it, whoever swims there.
            View still = view;
            still.shade = fmaxf(view.shade, .73f);
            omarchy_take_still(render_picture(s->px, s->py, still), s->px, s->py);
        }
        render_liquid(&s->glass, s->px, s->py, view);
        take_hands(s);                           // sent with the picture
        wl_callback_add_listener(s->shown = wl_surface_frame(s->surface), &on_shown, s);
        s->drawn = taken;
        if (eglSwapBuffers(egl, s->egl)) continue;
        // Nothing was sent, so the compositor won't ask for another picture.
        wl_callback_destroy(s->shown);
        s->shown = NULL;
        request_frame();
    }
    stats.frames++;
    const double span = (double)(now() - stats.since) / 1e9;
    if (stats.on && span >= 5) {
        struct rusage used;
        getrusage(RUSAGE_SELF, &used);
        static double before;
        const double cpu = (double)(used.ru_utime.tv_sec + used.ru_stime.tv_sec) + (double)(used.ru_utime.tv_usec + used.ru_stime.tv_usec) / 1e6;
        fprintf(stderr, "%.1f fps   simulation %.2f ms   processor %.1f%%\n", stats.frames / span, stats.simulation / stats.frames / 1e6, (cpu - before) / span * 100);
        before = cpu; stats.frames = 0; stats.simulation = 0; stats.since = now();
    }
}
