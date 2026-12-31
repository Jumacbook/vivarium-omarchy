// What the parts of the Linux host share. Blood only knows the viv_* functions, the same as on macOS.
#pragma once
#include <EGL/egl.h>
#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { PUSH, GATHER, FEED, DRAW, NOTHING, NUDGE, ERASE };
enum { SPECIES = 12, ALL_SPECIES = (1u << SPECIES) - 1 };

typedef struct {
    float speed, crowd, tall, ground, tool, scene, mood, dim, shade, tab;
    uint32_t species;            // one bit per name in the panel, starting with flowers
    bool rest_on_battery;
    bool paused;                 // never kept from one launch to the next
} Settings;
extern Settings settings;

// control.c: the settings, kept in a file and changed through a socket by the panel.
// Actions are delivered once, even if several clicks precede the next frame.
typedef struct { bool renew, wipe; uint32_t checked; } Actions;
bool control_open(void);                    // false if a wallpaper is already running
Actions control_take_actions(void);
void control_tell(void);                    // sends the state to every panel
void control_save(void);                    // at once, before leaving
bool own_folder(char *to, size_t size, const char *variable, const char *usual);     // made in $variable, or in ~/usual

// host_linux.c: the screens.
void request_frame(void);                   // draw again even if paused
void screens_changed(void);                 // whether to show them, or the tool of the mouse, may have changed
// What takes the place of the wallpaper on a screen: something in full screen, another wallpaper, and the bar along its
// edges. Compared byte by byte, so without any gap.
typedef struct { int covered, buried; float left, top, right, bottom; } Space;
void set_space(const char *screen, Space space);
EGLContext context(EGLDisplay display, EGLConfig config);

// hyprland.c: what only Hyprland can tell. Without it, the wallpaper lives but ignores the pointer.
void hypr_open(void);
void hypr_pointer(int *x, int *y);          // in points, over all the screens; without an answer, they stay as they are

// omarchy.c: the vivarium is one of the wallpapers to choose from. It lives while a picture of it is the current one.
void omarchy_open(void);
bool omarchy_shows(void);
void omarchy_show(bool on);
void omarchy_new_still(void);               // the scenery, the screen or the bar has changed: take another picture soon
bool omarchy_wants_still(void);
void omarchy_take_still(unsigned char *pixels, int w, int h);      // RGBA from the bottom left, or NULL; frees them

// shot.c: pictures without a screen.
bool headless(void);
bool save_png(const char *path, unsigned char *pixels, int w, int h, bool alpha);   // RGBA from the bottom left; scrambles them

// loop.c: one place to wait for everything but the compositor.
enum { WATCHED = 32 };
typedef void Handler(int fd);
void watch(int fd, Handler *handler);       // calls it each time there is something to read
void unwatch(int fd);
int timer(Handler *handler);                // at rest until it is rung
void ring(int timer, int milliseconds);     // once, that long from now; again before that starts over
int gather(struct pollfd to[static WATCHED]);
void serve(const struct pollfd *from, int n);
int run_command(const char *const command[]);      // without waiting for it: something to watch for its end, or -1

int viv_open(float scale, float *size, size_t n);
int viv_wait(uint64_t life, float *frame, size_t n, int idle);
void viv_draw(const float *drops, size_t floats, float unit, float margin, float time);
void viv_walls(const float *solid, size_t n, unsigned cols, unsigned rows);
int viv_shoot(const float *drops, size_t floats, float w, float h, float unit, float margin, float time, float scale, float scene, float mood, float dim, const char *path, size_t path_len);
int viv_panel(const char *text, size_t n, uint32_t tab);
