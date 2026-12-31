// Omarchy looks at the file of the current wallpaper, never at the screen, to choose a colour that can be read for the
// text of its bar and to paint its lock screen. So the vivarium takes its place among the wallpapers: a picture of it
// becomes the current one, and it lives as long as this picture stays. Choosing another wallpaper puts it to sleep.
#include "host.h"
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <unistd.h>

static bool omarchy;                       // false on another desktop, where the vivarium always shows
static bool shows = true, wants_still, taking;
static char current[PATH_MAX], stills[PATH_MAX], theme[256];
static char seen[PATH_MAX];                // the wallpaper we know of: any other one is somebody's choice
static int looking = -1, waiting = -1, written = -1;
// One picture at a time, written by a thread. `over` is the wallpaper that it replaces.
static struct { unsigned char *pixels; int w, h; bool good; char path[PATH_MAX + 32], over[PATH_MAX]; } still;

bool omarchy_shows(void) { return shows; }
bool omarchy_wants_still(void) { return shows && wants_still && !taking; }
void omarchy_new_still(void) { if (omarchy && shows) ring(waiting, 2500); }
static void want_still(int) { wants_still = true; request_frame(); }

static void read_wallpaper(char to[static PATH_MAX]) {
    char path[PATH_MAX + 32];
    snprintf(path, sizeof path, "%s/background", current);
    const ssize_t n = readlink(path, to, PATH_MAX - 1);
    to[n > 0 ? n : 0] = 0;
}
static void read_line(char *to, size_t size, const char *dir, const char *name) {
    char path[PATH_MAX + 300];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "re");
    if (!f || !fgets(to, (int)size, f)) *to = 0;
    if (f) fclose(f);
    to[strcspn(to, "\n")] = 0;
}
static bool ours(const char *picture) { const size_t n = strlen(stills); return !strncmp(picture, stills, n) && picture[n] == '/'; }

// Two of Omarchy's commands at once could overtake each other. So one at a time, and the last wish waits for its turn.
static int setting = -1;
static bool wishes;
static char wish[sizeof still.path];       // the wallpaper to set, or nothing for the next one of the theme
static char coming[4][sizeof wish];        // what the commands are bringing, the oldest first: it may come after they end
static int comings;
static void forget(int n) { comings -= n; memmove(coming, coming + n, (size_t)comings * sizeof *coming); }
static void set_wish(int done) {
    if (done >= 0) { unwatch(done); close(done); }
    setting = -1;
    if (!wishes) return;
    wishes = false;
    if (comings == 4) forget(1);
    strcpy(coming[comings++], wish);
    const char *const set[] = {"omarchy-theme-bg-set", wish, NULL}, *const next[] = {"omarchy-theme-bg-next", NULL};
    setting = run_command(*wish ? set : next);
    if (setting >= 0) watch(setting, set_wish);
}
static void set_wallpaper(const char *picture) {
    if (!realpath(picture, wish)) strcpy(wish, picture);     // as Omarchy will write it
    wishes = true;
    if (setting < 0) set_wish(-1);
}

// Each theme has its own wallpaper to go back to.
static void keep_previous(const char *picture) {
    char path[PATH_MAX + 300];
    snprintf(path, sizeof path, "%s/previous-%s", stills, theme);
    FILE *f = fopen(path, "we");
    if (!f) return;
    fprintf(f, "%s\n", picture);
    fclose(f);
}
// Omarchy remembers the last wallpaper of each theme. Without its picture, a sleeping vivarium stays asleep.
static void forget_stills(void) {
    char path[PATH_MAX + 32];
    for (int i = 1; i <= 2; i++) { snprintf(path, sizeof path, "%s/vivarium-%d.png", stills, i); unlink(path); }
}

// The wallpaper from before the vivarium, or the next one of the theme.
static void give_back(void) {
    char name[sizeof theme + 16], picture[PATH_MAX];
    snprintf(name, sizeof name, "previous-%s", theme);
    read_line(picture, sizeof picture, stills, name);
    if (access(picture, R_OK)) *picture = 0;
    set_wallpaper(picture);
}

static void look(int) {
    if (setting >= 0) { ring(looking, 1200); return; }     // we are changing it ourselves: what is there now is about to go
    comings = 0;
    char picture[PATH_MAX], name[sizeof theme];
    read_wallpaper(picture);
    read_line(name, sizeof name, current, "theme.name");
    const bool other_theme = strcmp(name, theme), other_picture = strcmp(picture, seen);
    strcpy(theme, name);
    strcpy(seen, picture);
    if (!ours(picture)) {
        keep_previous(picture);
        // A theme brings its own wallpaper, and the vivarium takes its place again. Any other one is a choice.
        if (other_picture && !other_theme) shows = false;
        if (shows) want_still(0);
        else forget_stills();
    } else if (!shows) give_back();                // Omarchy was busy, and has kept it for later
    // It remembers the last wallpaper of each theme: this picture may be an old one, or gone.
    else if ((other_theme && other_picture) || access(picture, R_OK)) want_still(0);
    screens_changed();
    control_tell();
}

// Whether we brought this one. Those before it have come too, or never will.
static bool came(const char *picture) {
    for (int i = 0; i < comings; i++)
        if (*coming[i] ? !strcmp(coming[i], picture) : !ours(picture)) { forget(i + 1); return true; }
    return false;
}
// Somebody may choose another wallpaper while one of ours is on its way, which would take its place in turn. Theirs comes
// back after it.
static void make_way(void) {
    char picture[PATH_MAX], name[sizeof theme];
    read_wallpaper(picture);
    read_line(name, sizeof name, current, "theme.name");
    if (!*picture || strcmp(name, theme)) return;            // a theme brings its own
    if (came(picture)) strcpy(seen, picture);
    if (ours(picture) || !strcmp(picture, seen) || !(wishes || comings)) return;
    strcpy(seen, picture);
    shows = false;
    set_wallpaper(picture);
}

static void moved(int fd) {
    alignas(struct inotify_event) char text[4096];
    for (ssize_t n; (n = read(fd, text, sizeof text)) > 0;)
        for (const struct inotify_event *e = (void *)text; (const char *)e < text + n; e = (const void *)(e->name + e->len)) {
            if (!e->len) continue;
            // Omarchy writes the name of a theme first, and brings its wallpaper later: some seconds on a busy machine.
            if (!strcmp(e->name, "theme.name")) ring(looking, 6000);
            if (!strcmp(e->name, "background")) { make_way(); ring(looking, 1200); }
        }
}

void omarchy_show(bool on) {
    if (on == shows) return;
    shows = on;
    if (on) wants_still = omarchy;
    else if (omarchy) { give_back(); ring(looking, 2000); }
    screens_changed();
}

static void *write_still(void *) {
    char fresh[sizeof still.path + 4];
    snprintf(fresh, sizeof fresh, "%s.new", still.path);
    still.good = save_png(fresh, still.pixels, still.w, still.h, false) && !rename(fresh, still.path);
    free(still.pixels);
    ring(written, 0);
    return NULL;
}
static void publish_still(int) {
    taking = false;
    if (wants_still) request_frame();              // wanted again meanwhile, and a paused vivarium draws no other frame
    char picture[PATH_MAX];
    read_wallpaper(picture);
    // Meanwhile, somebody may have turned the vivarium off or chosen another wallpaper: look() is about to know.
    if (still.good && shows && !strcmp(picture, still.over)) set_wallpaper(still.path);
    else if (!shows && strcmp(picture, still.path)) unlink(still.path);       // awake, another theme may come back to it
}
void omarchy_take_still(unsigned char *pixels, int w, int h) {
    wants_still = false;
    if (!pixels) return;
    taking = true;
    still.pixels = pixels; still.w = w; still.h = h;
    strcpy(still.over, seen);
    // Omarchy doesn't look twice at the same file: take the other name each time.
    char picture[PATH_MAX], one[PATH_MAX + 32];
    read_wallpaper(picture);
    snprintf(one, sizeof one, "%s/vivarium-1.png", stills);
    snprintf(still.path, sizeof still.path, "%s/vivarium-%d.png", stills, strcmp(picture, one) ? 1 : 2);
    pthread_t writer;
    if (pthread_create(&writer, NULL, write_still, NULL)) write_still(NULL);
    else pthread_detach(writer);
}

void omarchy_open(void) {
    const char *home = getenv("HOME");
    if (!home) return;
    snprintf(current, sizeof current, "%s/.local/state/omarchy/current", home);
    const int changes = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (inotify_add_watch(changes, current, IN_CREATE | IN_MOVED_TO | IN_CLOSE_WRITE | IN_ONLYDIR) < 0) { close(changes); return; }
    omarchy = true;
    char dir[PATH_MAX];
    // Omarchy's link holds the real path of a wallpaper, whatever links lead there.
    if (!own_folder(dir, sizeof dir, "XDG_STATE_HOME", ".local/state") || !realpath(dir, stills)) { fprintf(stderr, "vivarium: can't write in %s\n", dir); strcpy(stills, dir); }
    looking = timer(look);
    waiting = timer(want_still);
    written = timer(publish_still);
    watch(changes, moved);
    read_line(theme, sizeof theme, current, "theme.name");
    read_wallpaper(seen);
    shows = ours(seen);
    look(0);
}
