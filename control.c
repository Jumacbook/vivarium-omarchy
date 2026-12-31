// The settings. The panel says {"mood": 0.7} on a socket, one line for each change, and receives the whole state
// in return, as every other panel does. A file keeps them for the next launch.
#include "host.h"
#include <dirent.h>
#include <errno.h>
#include <json-c/json.h>
#include <limits.h>
#include <linux/netlink.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

Settings settings;
// What a first launch gives. The panel shows a population of 80 %, a size of 60 % and colours of 55 %:
// its 100 % are a crowd of .16 and 80 cells in the height of the screen.
static const Settings USUAL = {.speed = 1, .species = ALL_SPECIES, .crowd = .8f * .16f, .tall = 80 / .6f, .mood = .55f, .shade = .73f, .rest_on_battery = true};
static const struct { const char *name; float *at; float least, most; bool whole; } NUMBERS[] = {
    {"speed", &settings.speed, .25f, 4, false}, {"crowd", &settings.crowd, .05f, .30f, false}, {"tall", &settings.tall, 45, 140, false},
    {"ground", &settings.ground, 0, 2, true},   {"tool", &settings.tool, 0, ERASE, true},      {"scene", &settings.scene, 0, 2, true},
    {"mood", &settings.mood, 0, 1, false},      {"dim", &settings.dim, 0, 1, false},           {"shade", &settings.shade, 0, 1, false},
    {"tab", &settings.tab, 0, 3, true},
};
enum { NUMBER_COUNT = sizeof NUMBERS / sizeof *NUMBERS };

static Actions pending;
static bool on_battery, paused_for_battery, unsaved;
static int telling, saving;                    // timers: a slider sends dozens of changes in a row
static char socket_path[108], file[512];

enum { PANELS = 16 };                          // the bar of each screen keeps one open, and a command comes for a moment
static struct { int fd; size_t n; char text[2048]; } panels[PANELS];

Actions control_take_actions(void) {
    const Actions actions = pending;
    pending = (Actions){0};
    return actions;
}

static int state(char *text, size_t size, bool whole) {
    int n = snprintf(text, size, "{");
    if (whole) n += snprintf(text + n, size - (size_t)n, "\"shown\":%s,\"paused\":%s,\"resting\":%s,", omarchy_shows() ? "true" : "false",
                             settings.paused ? "true" : "false", paused_for_battery ? "true" : "false");
    for (int i = 0; i < NUMBER_COUNT; i++) n += snprintf(text + n, size - (size_t)n, "\"%s\":%.4g,", NUMBERS[i].name, (double)*NUMBERS[i].at);
    return n + snprintf(text + n, size - (size_t)n, "\"species\":%u,\"restOnBattery\":%s}\n", settings.species, settings.rest_on_battery ? "true" : "false");
}

static void drop(int i) { unwatch(panels[i].fd); close(panels[i].fd); panels[i].fd = 0; }

static void tell(int) {
    char text[1024];
    const int n = state(text, sizeof text, true);
    for (int i = 0; i < PANELS; i++)
        if (panels[i].fd && send(panels[i].fd, text, (size_t)n, MSG_NOSIGNAL | MSG_DONTWAIT) != n) drop(i);
}
void control_tell(void) { ring(telling, 30); }

static void save(int) {
    unsaved = false;
    char text[1024], to[PATH_MAX], fresh[sizeof to + 4];
    const int n = state(text, sizeof text, false);
    if (!realpath(file, to)) strcpy(to, file);     // a link to your dotfiles stays one
    snprintf(fresh, sizeof fresh, "%s.new", to);
    FILE *f = fopen(fresh, "we");
    bool good = f && fwrite(text, 1, (size_t)n, f) == (size_t)n;
    if (f) good &= !fclose(f);
    if (!good || rename(fresh, to)) fprintf(stderr, "vivarium: can't write %s\n", file);
}

void control_save(void) { if (unsaved) save(0); }

// React only to transitions. A manual resume on battery lasts until the next unplug, and plugging in again
// never cancels a manual pause.
static void battery_pause(void) {
    const bool rest = on_battery && settings.rest_on_battery;
    if (rest ? settings.paused : !paused_for_battery) return;
    settings.paused = paused_for_battery = rest;
}

static void apply(json_object *wish) {
    const float scene = settings.scene;
    json_object_object_foreach(wish, name, value) {
        // A word in place of a number, or of a yes, is a mistake: it changes nothing.
        const json_type type = json_object_get_type(value);
        const bool number = type == json_type_int || type == json_type_double;
        for (int i = 0; number && i < NUMBER_COUNT; i++) {
            if (strcmp(name, NUMBERS[i].name)) continue;
            float v = (float)json_object_get_double(value);
            v = v >= NUMBERS[i].least ? v <= NUMBERS[i].most ? v : NUMBERS[i].most : NUMBERS[i].least;
            *NUMBERS[i].at = NUMBERS[i].whole ? (float)(int)v : v;
        }
        if (number && !strcmp(name, "species")) {
            const uint32_t now = (uint32_t)json_object_get_int(value) & ALL_SPECIES;
            pending.checked = (pending.checked | (now & ~settings.species)) & now;
            settings.species = now;
        }
        if (type != json_type_boolean) continue;
        const bool yes = json_object_get_boolean(value);
        if (!strcmp(name, "restOnBattery")) { settings.rest_on_battery = yes; battery_pause(); }
        if (!strcmp(name, "paused")) { paused_for_battery = false; settings.paused = yes; }
        if (!strcmp(name, "shown")) omarchy_show(yes);
        if (!strcmp(name, "renew")) pending.renew |= yes;
        if (!strcmp(name, "wipe")) pending.wipe |= yes;
        if (!strcmp(name, "reset") && yes) {
            // The desktop itself stays as it was chosen, as on macOS.
            const Settings old = settings;
            settings = USUAL;
            settings.shade = old.shade; settings.rest_on_battery = old.rest_on_battery; settings.tab = old.tab;
            pending.checked = 0;
            paused_for_battery = false;
        }
    }
    if (settings.scene != scene) omarchy_new_still();
}

static void hear(int fd) {
    int i = 0;
    while (i < PANELS && panels[i].fd != fd) i++;
    if (i == PANELS) return;
    char *text = panels[i].text;
    const ssize_t got = recv(fd, text + panels[i].n, sizeof panels[i].text - 1 - panels[i].n, MSG_DONTWAIT);
    if (got < 0 && errno == EAGAIN) return;        // nothing yet
    if (got <= 0) { drop(i); return; }
    text[panels[i].n += (size_t)got] = 0;
    char *line = text;
    for (char *end; (end = strchr(line, '\n')); line = end + 1) {
        *end = 0;
        json_object *wish = json_tokener_parse(line);
        const bool clear = json_object_is_type(wish, json_type_object);
        if (clear) apply(wish);
        json_object_put(wish);
        if (!clear) { drop(i); return; }           // no answer: `vivarium set` says that it needs settings
    }
    panels[i].n -= (size_t)(line - text);
    if (panels[i].n == sizeof panels[i].text - 1) { drop(i); return; }     // no request is this long
    memmove(text, line, panels[i].n);
    request_frame();
    screens_changed();
    control_tell();
    unsaved = true;
    ring(saving, 800);
}

static void greet(int fd) {
    const int guest = accept4(fd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (guest < 0) return;
    for (int i = 0; i < PANELS; i++) {
        if (panels[i].fd) continue;
        panels[i].fd = guest;
        panels[i].n = 0;
        watch(guest, hear);
        control_tell();
        return;
    }
    close(guest);
}

static bool reads(const char *supply, const char *name, const char *expected) {
    char path[512], text[32] = "";
    snprintf(path, sizeof path, "/sys/class/power_supply/%s/%s", supply, name);
    FILE *f = fopen(path, "re");
    if (!f) return false;
    if (!fgets(text, sizeof text, f)) *text = 0;
    fclose(f);
    text[strcspn(text, "\n")] = 0;
    return !strcmp(text, expected);
}

// A laptop with nothing plugged in. The batteries of mice and headsets don't count.
static void look_at_power(void) {
    bool battery = false, plugged = false;
    DIR *all = opendir("/sys/class/power_supply");
    for (struct dirent *e; all && (e = readdir(all));) {
        if (*e->d_name == '.') continue;
        if (reads(e->d_name, "type", "Battery")) battery |= !reads(e->d_name, "scope", "Device") && !reads(e->d_name, "present", "0");
        else plugged |= reads(e->d_name, "online", "1");
    }
    if (all) closedir(all);
    if (on_battery == (battery && !plugged)) return;
    on_battery = !on_battery;
    battery_pause();
    request_frame();
    control_tell();
}

// The kernel tells everyone when a power supply changes.
static void power(int fd) {
    char text[8192];
    bool changed = false;
    for (ssize_t n; (n = recv(fd, text, sizeof text - 1, MSG_DONTWAIT)) > 0;) {
        text[n] = 0;
        for (char *line = text; line < text + n; line += strlen(line) + 1) changed |= !strcmp(line, "SUBSYSTEM=power_supply");
    }
    if (changed) look_at_power();
}

static int reach(void) {
    struct sockaddr_un at = {.sun_family = AF_UNIX};
    const char *dir = getenv("XDG_RUNTIME_DIR");
    if (!dir || snprintf(at.sun_path, sizeof at.sun_path, "%s/vivarium.sock", dir) >= (int)sizeof at.sun_path) return -1;
    strcpy(socket_path, at.sun_path);
    const int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s >= 0 && connect(s, (struct sockaddr *)&at, sizeof at) < 0) { close(s); return -1; }
    return s;
}

bool own_folder(char *to, size_t size, const char *variable, const char *usual) {
    const char *base = getenv(variable), *home = getenv("HOME");
    if (base && *base) snprintf(to, size, "%s/vivarium", base);
    else snprintf(to, size, "%s/%s/vivarium", home ? home : "", usual);
    for (char *end = to; (end = strchr(end + 1, '/')); *end = '/') { *end = 0; mkdir(to, 0755); }
    return !mkdir(to, 0755) || errno == EEXIST;
}

bool control_open(void) {
    settings = USUAL;
    char dir[480];
    own_folder(dir, sizeof dir, "XDG_CONFIG_HOME", ".config");
    snprintf(file, sizeof file, "%s/settings.json", dir);
    json_object *kept = access(file, R_OK) ? NULL : json_object_from_file(file);
    if (json_object_is_type(kept, json_type_object)) apply(kept);
    json_object_put(kept);
    pending = (Actions){0};
    if ((int)settings.tool == DRAW || (int)settings.tool == ERASE) settings.tool = PUSH;     // never start with the desktop out of reach

    const int other = reach();
    if (other >= 0) { close(other); fprintf(stderr, "vivarium: already running\n"); return false; }
    telling = timer(tell);
    saving = timer(save);
    struct sockaddr_un at = {.sun_family = AF_UNIX};
    strcpy(at.sun_path, socket_path);
    unlink(socket_path);
    const int door = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (door >= 0 && !bind(door, (struct sockaddr *)&at, sizeof at) && !listen(door, PANELS)) watch(door, greet);
    else fprintf(stderr, "vivarium: no panel, can't open %s\n", socket_path);

    const int kernel = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
    if (kernel >= 0 && !bind(kernel, (struct sockaddr *)&(struct sockaddr_nl){.nl_family = AF_NETLINK, .nl_groups = 1}, sizeof(struct sockaddr_nl))) watch(kernel, power);
    look_at_power();
    return true;
}

// Behind `vivarium set`: `build/vivarium panel '{"paused": true}'` says the same as the panel would, then prints the state.
int viv_panel(const char *text, size_t n, uint32_t) {
    const int s = reach();
    if (s < 0) { fprintf(stderr, "vivarium: not running\n"); return 0; }
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &(struct timeval){.tv_sec = 10}, sizeof(struct timeval));
    char *line = malloc(n + 1), answer[1024];
    for (size_t i = 0; i < n; i++) line[i] = text[i] == '\n' ? ' ' : text[i];        // one request is one line
    line[n] = '\n';
    // The state comes once for the visit, then once for the change. Even too busy to greet, it hears the change later.
    recv(s, answer, sizeof answer, 0);
    const ssize_t got = send(s, line, n + 1, MSG_NOSIGNAL) == (ssize_t)(n + 1) ? recv(s, answer, sizeof answer, 0) : -1;
    free(line);
    close(s);
    if (got > 0) fwrite(answer, 1, (size_t)got, stdout);
    return got > 0;
}
