// clickysound-keys: the only part with keyboard access (setgid input).
// Writes one byte per key event and never says which key it was:
//   K/k = normal key down/up, B/b = big key (space, enter, shift...) down/up
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAXDEV 32
#define HAS(bits, n) ((bits)[(n) / 8] >> ((n) % 8) & 1)

static struct pollfd p[2 + MAXDEV]; // 0 = stdout, 1 = inotify, rest = keyboards
static dev_t ids[2 + MAXDEV];
static int n = 2;

static void scan(void) {
    DIR *d = opendir("/dev/input");
    if (!d) return;
    for (struct dirent *e; (e = readdir(d)) && n < 2 + MAXDEV;) {
        if (strncmp(e->d_name, "event", 5)) continue;
        int fd = openat(dirfd(d), e->d_name, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        struct stat st;
        unsigned char bits[KEY_MAX / 8 + 1] = {0};
        int ok = !fstat(fd, &st) && ioctl(fd, EVIOCGBIT(EV_KEY, sizeof bits), bits) >= 0 &&
                 HAS(bits, KEY_A) && HAS(bits, KEY_Z) && HAS(bits, KEY_SPACE);
        for (int i = 2; ok && i < n; i++)
            if (ids[i] == st.st_rdev) ok = 0;
        if (!ok) { close(fd); continue; }
        ids[n] = st.st_rdev;
        p[n++] = (struct pollfd){.fd = fd, .events = POLLIN};
    }
    closedir(d);
}

static int big(int c) {
    return c == KEY_SPACE || c == KEY_ENTER || c == KEY_BACKSPACE || c == KEY_TAB ||
           c == KEY_LEFTSHIFT || c == KEY_RIGHTSHIFT || c == KEY_CAPSLOCK || c == KEY_KPENTER;
}

int main(void) {
    signal(SIGPIPE, SIG_DFL);
    int in = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    // IN_ATTRIB: udev fixes permissions shortly after a device appears
    if (in < 0 || inotify_add_watch(in, "/dev/input", IN_CREATE | IN_ATTRIB) < 0) {
        perror("clickysound-keys: inotify");
        return 1;
    }
    p[0] = (struct pollfd){.fd = 1};
    p[1] = (struct pollfd){.fd = in, .events = POLLIN};
    scan();
    if (n == 2) fputs("clickysound-keys: no readable keyboard (yet) - is it installed setgid input?\n", stderr);

    for (;;) {
        if (poll(p, n, -1) < 0) {
            if (errno == EINTR) continue;
            return 1;
        }
        if (p[0].revents) return 0; // the player is gone
        for (int i = n - 1; i >= 2; i--) {
            if (!p[i].revents) continue;
            struct input_event ev[64];
            ssize_t r = read(p[i].fd, ev, sizeof ev);
            if (r <= 0) {
                if (r < 0 && (errno == EAGAIN || errno == EINTR)) continue;
                close(p[i].fd); // unplugged
                n--;
                p[i] = p[n];
                ids[i] = ids[n];
                continue;
            }
            char out[64];
            int m = 0;
            for (size_t j = 0; j < r / sizeof *ev; j++)
                if (ev[j].type == EV_KEY && ev[j].code < BTN_MISC && ev[j].value != 2) // 2 = autorepeat
                    out[m++] = (big(ev[j].code) ? 'b' : 'k') - (ev[j].value ? 32 : 0);
            if (m && write(1, out, m) < 0) return 1;
        }
        if (p[1].revents) {
            char buf[4096];
            while (read(in, buf, sizeof buf) > 0) {}
            scan();
        }
    }
}
