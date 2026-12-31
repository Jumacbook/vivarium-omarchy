#include "host.h"
#include <signal.h>
#include <spawn.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

extern char **environ;
static struct { int fd; Handler *handler; bool timer; } watched[WATCHED];
static int count;

static void add(int fd, Handler *handler, bool is_timer) {
    if (fd < 0 || count == WATCHED) return;
    watched[count].fd = fd; watched[count].handler = handler; watched[count++].timer = is_timer;
}
void watch(int fd, Handler *handler) { add(fd, handler, false); }
void unwatch(int fd) {
    for (int i = 0; i < count; i++) if (watched[i].fd == fd) { watched[i] = watched[--count]; return; }
}

int timer(Handler *handler) {
    int fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    add(fd, handler, true);
    return fd;
}
void ring(int fd, int ms) {
    timerfd_settime(fd, 0, &(struct itimerspec){.it_value = {ms / 1000, ms % 1000 * 1000000L + 1}}, NULL);
}

int gather(struct pollfd to[static WATCHED]) {
    for (int i = 0; i < count; i++) to[i] = (struct pollfd){watched[i].fd, POLLIN, 0};
    return count;
}
void serve(const struct pollfd *from, int n) {
    // The last to come first: a visitor is heard, or leaves its place, before the door opens and the news go out.
    while (n--) {
        if (!from[n].revents) continue;
        // One handler may have stopped watching what another was about to read.
        for (int i = 0; i < count; i++) {
            if (watched[i].fd != from[n].fd) continue;
            uint64_t rings;
            if (!watched[i].timer || read(from[n].fd, &rings, sizeof rings) == sizeof rings) watched[i].handler(from[n].fd);
            break;
        }
    }
}

int run_command(const char *const command[]) {
    // Give it back the signals that we ignore, and let the system forget it when it ends.
    signal(SIGCHLD, SIG_IGN);
    posix_spawnattr_t how;
    sigset_t usual;
    sigemptyset(&usual);
    sigaddset(&usual, SIGCHLD); sigaddset(&usual, SIGPIPE); sigaddset(&usual, SIGHUP);
    posix_spawnattr_init(&how);
    posix_spawnattr_setsigdefault(&how, &usual);
    posix_spawnattr_setflags(&how, POSIX_SPAWN_SETSIGDEF);
    int child;
    const bool lost = pidfd_spawnp(&child, command[0], NULL, &how, (char *const *)command, environ);
    posix_spawnattr_destroy(&how);
    return lost ? -1 : child;
}
