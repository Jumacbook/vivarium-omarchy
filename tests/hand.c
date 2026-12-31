// What the creatures get of the mouse and of a finger, frame by frame. Hyprland, its cursor and the time are stand-ins.
#include "../host.h"
#include <assert.h>
#include <math.h>
#include <time.h>
#include <wayland-client.h>

static struct { int x, y; } cursor;
static int64_t time_, hole_x, hole_y;
#define clock_gettime(which, to) (*(to) = (struct timespec){.tv_sec = time_ / 1000, .tv_nsec = time_ % 1000 * 1000000})
#define hypr_pointer(across, down) (*(across) = cursor.x, *(down) = cursor.y)
#define omarchy_shows() true
#define wl_compositor_create_region(from) ((struct wl_region *)(from))
#define wl_region_add(region, x, y, w, h) ((void)(region))
#define wl_region_subtract(region, x, y, w, h) (hole_x = (x) + (w) / 2, hole_y = (y) + (h) / 2)
#define wl_surface_set_input_region(surface, region) ((void)(region))
#define wl_region_destroy(region) ((void)(region))
#include "../host_linux.c"

// Two screens side by side. The second one shows the middle of the same desktop.
static Screen first = {.surface = (struct wl_surface *)&first, .w = 1800, .h = 1125};
static Screen second = {.surface = (struct wl_surface *)&second, .x = 1800, .w = 900, .h = 1125};

static void move(int x, int y) { cursor.x = x; cursor.y = y; pointer_motion(NULL, NULL, 0, 0, 0); }
static void button(uint32_t which, bool down) { pointer_button(NULL, NULL, 0, 0, which, down); }
static void land(Screen *s, int id, int x, int y) { touch_down(NULL, NULL, 0, 0, s->surface, id, wl_fixed_from_int(x), wl_fixed_from_int(y)); }
static void slide(int id, int x, int y) { touch_motion(NULL, NULL, 0, id, wl_fixed_from_int(x), wl_fixed_from_int(y)); }
static void lift(int id) { touch_up(NULL, NULL, 0, 0, id); }
static void choose(int tool) { settings.tool = (float)tool; screens_changed(); }

static Hand frame(void) { time_ += 33; return find_hand(); }
static bool is(Hand h, bool pressed, float x, float y) { return h.pressed == pressed && fabsf(h.x - x) < .01f && fabsf(1125 - h.y - y) < .01f; }
static bool away(Hand h) { return !h.pressed && h.x < 0; }
#define expect(pressed, x, y) assert(is(frame(), pressed, x, y))
#define nobody() assert(away(frame()))
static int takes(void) { frame(); take_hands(&first); return first.takes; }

int main(void) {
    screens[0] = &first; screens[1] = &second; screen_count = 2;
    move(500, 500);

    // The buttons of the mouse are for the walls only.
    choose(PUSH);
    button(BTN_LEFT, true); expect(false, 500, 500); button(BTN_LEFT, false);
    choose(DRAW);
    expect(false, 500, 500);
    button(BTN_LEFT, true); expect(true, 500, 500);
    button(BTN_MIDDLE, true); button(BTN_MIDDLE, false); move(600, 510); expect(true, 600, 510);
    button(BTN_LEFT, false); expect(false, 600, 510);
    button(BTN_RIGHT, true); expect(true, 600, 510); assert(press.digging); button(BTN_RIGHT, false); expect(false, 600, 510);
    move(1900, 100); expect(false, 550, 100);

    // A finger, on either screen. It leaves nobody behind, until the mouse moves.
    land(&first, 0, 10, 20); expect(true, 10, 20); assert(!press.digging);
    slide(0, 90, 70); expect(true, 90, 70);
    lift(0); nobody(); nobody();
    move(700, 300); expect(false, 700, 300);
    land(&second, 0, 10, 20); expect(true, 460, 20); lift(0); nobody();

    // It may stay as long as it likes, even on a desk that shakes. The mouse only takes over when it really moves.
    choose(GATHER);
    land(&first, 0, 300, 300);
    for (int i = 0; i < 100; i++) { cursor.x = 700 + i % 2; expect(true, 300, 300); }
    slide(0, 340, 300); expect(true, 340, 300);
    move(800, 300); expect(false, 800, 300);
    slide(0, 380, 300); expect(false, 800, 300); lift(0);
    // While all is paused, nobody looks at the mouse: it may have moved long before the finger lands.
    move(100, 900); land(&first, 0, 300, 300); expect(true, 300, 300); slide(0, 310, 300); expect(true, 310, 300); lift(0); nobody();

    // Too quick for the frames, a tap still gets one. Two in a row stay apart.
    choose(DRAW);
    land(&first, 0, 50, 50); lift(0); expect(true, 50, 50); land(&first, 0, 900, 50); lift(0);
    nobody(); expect(true, 900, 50); nobody();

    // Another finger doesn't count, unless Hyprland has forgotten to say that the first one has gone.
    land(&first, 0, 200, 200); expect(true, 200, 200);
    land(&first, 1, 700, 700); slide(1, 710, 700); expect(true, 200, 200); lift(1); expect(true, 200, 200); lift(0); nobody();
    land(&first, 1, 700, 700); expect(true, 700, 700);
    land(&first, 0, 250, 200); frame(); expect(true, 250, 200); lift(0); nobody();
    // Another tool forgets what was pressed.
    land(&first, 0, 200, 200); expect(true, 200, 200); choose(ERASE); expect(false, 100, 900); slide(0, 210, 200); expect(false, 100, 900); lift(0);

    // Whom the wallpaper takes from the desktop: everybody for the walls, or else nobody but the fingers, once the mouse rests.
    assert(takes() == ALL);
    choose(PUSH); assert(takes() == NONE);
    touch = (struct wl_touch *)&first; time_ += 1000; assert(takes() == ALL);      // the last hand was a finger
    move(700, 300); assert(takes() == NONE);
    time_ += 1000; assert(takes() == AROUND && hole_x == 700 && hole_y == 300);
    settings.paused = true; assert(takes() == NONE); settings.paused = false;
    choose(NOTHING); assert(takes() == NONE);
    puts("The mouse and a finger do the same, one at a time, and the desktop keeps the mouse.");
}
