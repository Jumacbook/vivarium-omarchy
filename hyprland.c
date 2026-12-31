// What only Hyprland can tell: where the pointer is, which screens a full-screen window covers, where the bar is.
#include "host.h"
#include <json-c/json.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int reach(const char *socket_name) {
    struct sockaddr_un to = {.sun_family = AF_UNIX};
    const char *dir = getenv("XDG_RUNTIME_DIR"), *instance = getenv("HYPRLAND_INSTANCE_SIGNATURE");
    if (!dir || !instance || snprintf(to.sun_path, sizeof to.sun_path, "%s/hypr/%s/%s", dir, instance, socket_name) >= (int)sizeof to.sun_path) return -1;
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (s >= 0 && connect(s, (struct sockaddr *)&to, sizeof to) < 0) { close(s); s = -1; }
    return s;
}

// It answers from its main loop, within some dozens of microseconds unless it is drawing. Never wait much for it.
static char *ask(const char *question) {
    int s = reach(".socket.sock");
    if (s < 0) return NULL;
    size_t size = 4096, n = 0;
    char *text = malloc(size);
    ssize_t got = send(s, question, strlen(question), MSG_NOSIGNAL);
    while (got > 0) {
        if (n + 1 == size) text = realloc(text, size *= 2);
        got = poll(&(struct pollfd){s, POLLIN, 0}, 1, 100) > 0 ? read(s, text + n, size - n - 1) : -1;
        if (got > 0) n += (size_t)got;
    }
    close(s);
    if (got < 0) { free(text); return NULL; }
    text[n] = 0;
    return text;
}
static json_object *ask_for(json_type type, const char *question) {
    char *text = ask(question);
    json_object *reply = text ? json_tokener_parse(text) : NULL;
    free(text);
    if (json_object_is_type(reply, type)) return reply;
    json_object_put(reply);
    return NULL;
}

static int looking, again, events = -1;

void hypr_pointer(int *x, int *y) {
    // Hyprland says nothing when the bar hides or changes its size: look every two seconds too, as long as frames are drawn.
    static int frames;
    if (events >= 0 && ++frames % 60 == 0) ring(looking, 0);
    char *text = ask("cursorpos");
    if (text) sscanf(text, "%d, %d", x, y);
    free(text);
}

static const char *text_of(json_object *of, const char *key) {
    const char *text = json_object_get_string(json_object_object_get(of, key));
    return text ? text : "";
}
static const char *workspace(json_object *of, const char *key) { return text_of(json_object_object_get(of, key), "name"); }

// The place of a layer on its level, from "0" for the wallpapers to "3" for what covers everything. The highest place
// is the nearest to the eye, and -1 means that it isn't there.
static int rank(json_object *layers, const char *screen, const char *level, const char *name) {
    json_object *levels = json_object_object_get(json_object_object_get(layers, screen), "levels"), *all = json_object_object_get(levels, level);
    int i = all ? (int)json_object_array_length(all) : 0;
    while (i-- && strcmp(text_of(json_object_array_get_idx(all, (size_t)i), "namespace"), name)) {}
    return i;
}

static void look(int) {
    json_object *all = ask_for(json_type_array, "j/monitors"), *windows = ask_for(json_type_array, "j/clients"), *layers = ask_for(json_type_object, "j/layers");
    if (all && windows && layers) {
        for (size_t i = 0; i < json_object_array_length(all); i++) {
            json_object *screen = json_object_array_get_idx(all, i), *taken = json_object_object_get(screen, "reserved");
            const char *name = text_of(screen, "name");
            const int ours = rank(layers, name, "0", "vivarium");
            // The shell opens its still wallpaper above ours when it restarts, or when a screen appears.
            Space s = {.covered = rank(layers, name, "3", "org.omarchy.screensaver") >= 0, .buried = ours >= 0 && rank(layers, name, "0", "omarchy-background") > ours};
            if (json_object_is_type(taken, json_type_array) && json_object_array_length(taken) == 4)
                for (size_t j = 0; j < 4; j++) (&s.left)[j] = (float)json_object_get_int(json_object_array_get_idx(taken, j));
            for (size_t j = 0; j < json_object_array_length(windows); j++) {
                json_object *w = json_object_array_get_idx(windows, j);
                // 1 is a window enlarged between the gaps, 2 a real full screen.
                if (!(json_object_get_int(json_object_object_get(w, "fullscreen")) & 2)) continue;
                const char *on = workspace(w, "workspace");
                s.covered |= *on && (!strcmp(on, workspace(screen, "activeWorkspace")) || !strcmp(on, workspace(screen, "specialWorkspace")));
            }
            set_space(name, s);
        }
        screens_changed();                         // the compositor may have closed one of ours
    } else if (events >= 0) ring(looking, 1000);   // too busy to answer
    json_object_put(all); json_object_put(windows); json_object_put(layers);
}

static void hear(int fd) {
    static const char *const moves[] = {"fullscreen>", "workspace", "activespecial", "openwindow>", "closewindow>", "movewindow", "moveworkspace", "monitor", "configreloaded>", "openlayer>", "closelayer>"};
    static char text[4096];
    static size_t n;
    ssize_t got;
    while ((got = recv(fd, text + n, sizeof text - 1 - n, MSG_DONTWAIT)) > 0) {
        text[n += (size_t)got] = 0;
        char *line = text;
        for (char *end; (end = strchr(line, '\n')); line = end + 1) {
            *end = 0;
            // A change comes as a burst of events: look once, just after. And once more: the bar moves some time after the
            // menu that moves it has closed.
            for (size_t i = 0; i < sizeof moves / sizeof *moves; i++) if (!strncmp(line, moves[i], strlen(moves[i]))) { ring(looking, 100); ring(again, 2000); }
        }
        n -= (size_t)(line - text);
        if (n == sizeof text - 1) n = 0;           // only the title of a window is this long
        memmove(text, line, n);
    }
    if (got == 0) { unwatch(fd); close(fd); events = -1; }
}

void hypr_open(void) {
    looking = timer(look);
    again = timer(look);
    watch(events = reach(".socket2.sock"), hear);
    look(0);
}
