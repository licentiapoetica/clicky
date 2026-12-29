// clickysound: plays a Cherry MX Blue click for every byte from clickysound-keys.
// Settings: ~/.config/clickysound/config ("sound NAME", "reverb 0-100", "echo 0-100"), re-read on SIGHUP.
// Sounds:   ~/.local/share/clickysound/NAME/{key,big}_{down,up}.s16
// usage: clickysound [-]     "-" reads events from stdin instead (for testing)
#include <math.h>
#include <pipewire/pipewire.h>
#include <signal.h>
#include <spa/param/audio/format-utils.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef HELPER
#define HELPER "/usr/local/bin/clickysound-keys"
#endif
#define FRAMES 5760 // per click, 48 kHz stereo
#define VOICES 32
#define RING 256
#ifndef IDLE_SECS
#define IDLE_SECS 30
#endif
#define WET_MAX 0.5f // reverb gain at "reverb 100"
#define ECHO_MAX 1.2f // echo gain at "echo 100"

typedef int16_t click[FRAMES][2];
enum { KEY_DOWN, KEY_UP, BIG_DOWN, BIG_UP, POOLS };
static const char *const pool_file[POOLS] = {"key_down", "key_up", "big_down", "big_up"};

struct pack {
    struct pack *next; // loaded packs stay loaded, their clicks may still be playing
    char name[64];
    struct { click *c; int n; } pool[POOLS];
};
static struct pack *packs, *pack;

static struct pw_main_loop *loop;
static struct pw_stream *stream;
static struct spa_source *idle;
static bool active = true;
static int status;

// main thread -> audio thread
static const click *ring[RING];
static atomic_uint head, tail;

// audio thread only
static struct { const click *c; int pos; } voice[VOICES];
static int next_voice;

// Small-room reverb: pre-delay, 4 allpass diffusers (turn the click into a soft
// swell instead of a hard echo), then 8 damped feedback delay lines.
#define LINES 8
#define DECAY_SECS 0.55f
static const int ap_len[4] = {142, 379, 107, 277};
static const int line_len[LINES] = {1187, 1361, 1523, 1693, 1867, 2039, 2203, 2389};
static float ap[4][512], line[LINES][2400], lp[LINES], line_gain[LINES], pre[960];
static int ap_pos[4], line_pos[LINES], pre_pos;
static float wet;              // glides towards wet_target, so changes never click
static _Atomic float wet_target;

static void reverb_init(void) {
    for (int i = 0; i < LINES; i++) line_gain[i] = powf(10.f, -3.f * line_len[i] / (48000 * DECAY_SECS));
}

static void reverb(float *out, uint32_t n) {
    float target = atomic_load_explicit(&wet_target, memory_order_relaxed);
    for (uint32_t i = 0; i < n; i++) {
        float x = pre[pre_pos] + 1e-18f; // offset: keeps slow denormals away
        pre[pre_pos] = (out[2 * i] + out[2 * i + 1]) * .5f;
        pre_pos = (pre_pos + 1) % 960; // 20 ms
        for (int k = 0; k < 4; k++) {
            float d = ap[k][ap_pos[k]], v = x + .65f * d;
            ap[k][ap_pos[k]] = v;
            x = d - .65f * v;
            ap_pos[k] = (ap_pos[k] + 1) % ap_len[k];
        }
        float sum = 0, l = 0, r = 0;
        for (int k = 0; k < LINES; k++) {
            lp[k] += .45f * (line[k][line_pos[k]] - lp[k]); // walls soak up treble
            sum += lp[k];
            *(k & 1 ? &r : &l) += k & 2 ? -lp[k] : lp[k];
        }
        for (int k = 0; k < LINES; k++) {
            line[k][line_pos[k]] = x + line_gain[k] * (lp[k] - sum * (2.f / LINES));
            line_pos[k] = (line_pos[k] + 1) % line_len[k];
        }
        wet += (target - wet) * .0007f; // ~30 ms
        out[2 * i] += wet * l;
        out[2 * i + 1] += wet * r;
    }
}

// Soft echo: repeats bounce left, right, left... Each pass through the loop loses
// treble and is smeared by an allpass, so repeats melt away instead of clicking again.
#define ECHO_LEN 5280 // 110 ms
#define ECHO_FEEDBACK .45f
static const int echo_ap_len[2] = {331, 419};
static float echo_line[2][ECHO_LEN], echo_ap[2][512], echo_lp[2], echo_wet;
static int echo_pos, echo_ap_pos[2];
static _Atomic float echo_target;

static void echo(float *out, uint32_t n) {
    float target = atomic_load_explicit(&echo_target, memory_order_relaxed);
    for (uint32_t i = 0; i < n; i++) {
        float x = (out[2 * i] + out[2 * i + 1]) * .5f + 1e-18f, e[2];
        for (int k = 0; k < 2; k++) {
            echo_lp[k] += .35f * (echo_line[k][echo_pos] - echo_lp[k]);
            float d = echo_ap[k][echo_ap_pos[k]], v = echo_lp[k] + .6f * d;
            echo_ap[k][echo_ap_pos[k]] = v;
            e[k] = d - .6f * v;
            echo_ap_pos[k] = (echo_ap_pos[k] + 1) % echo_ap_len[k];
        }
        echo_line[0][echo_pos] = x + ECHO_FEEDBACK * e[1];
        echo_line[1][echo_pos] = ECHO_FEEDBACK * e[0];
        echo_pos = (echo_pos + 1) % ECHO_LEN;
        echo_wet += (target - echo_wet) * .0007f;
        // some of each repeat in the other ear too: hard panning is tiring on headphones
        out[2 * i] += echo_wet * (e[0] + .4f * e[1]);
        out[2 * i + 1] += echo_wet * (e[1] + .4f * e[0]);
    }
}

static void process(void *data) {
    struct pw_buffer *b = pw_stream_dequeue_buffer(stream);
    if (!b) return;
    struct spa_data *d = &b->buffer->datas[0];
    float *out = d->data;
    if (!out) { pw_stream_queue_buffer(stream, b); return; }
    uint32_t n = d->maxsize / 8;
    if (b->requested && b->requested < n) n = b->requested;
    memset(out, 0, n * 8);

    unsigned t = atomic_load_explicit(&tail, memory_order_relaxed);
    unsigned h = atomic_load_explicit(&head, memory_order_acquire);
    for (; t != h; t++) {
        voice[next_voice].c = ring[t % RING];
        voice[next_voice].pos = 0;
        next_voice = (next_voice + 1) % VOICES;
    }
    atomic_store_explicit(&tail, t, memory_order_release);

    for (int v = 0; v < VOICES; v++) {
        if (!voice[v].c) continue;
        const int16_t(*s)[2] = *voice[v].c;
        int pos = voice[v].pos;
        for (uint32_t i = 0; i < n && pos < FRAMES; i++, pos++) {
            out[2 * i] += s[pos][0] / 32768.f;
            out[2 * i + 1] += s[pos][1] / 32768.f;
        }
        voice[v].pos = pos;
        if (pos >= FRAMES) voice[v].c = NULL;
    }
    echo(out, n); // first, so the reverb softens the repeats too
    reverb(out, n);
    for (uint32_t i = 0; i < 2 * n; i++) out[i] = SPA_CLAMPF(out[i], -1.f, 1.f);
    d->chunk->offset = 0;
    d->chunk->stride = 8;
    d->chunk->size = n * 8;
    pw_stream_queue_buffer(stream, b);
}

static void arm_idle(void) {
    struct timespec ts = {.tv_sec = IDLE_SECS};
    pw_loop_update_timer(pw_main_loop_get_loop(loop), idle, &ts, NULL, false);
}

// Not typing: stop the stream so the sound card can sleep.
static void on_idle(void *data, uint64_t n) {
    active = false;
    pw_stream_set_active(stream, false);
}

static void play(int pool) {
    unsigned h = atomic_load_explicit(&head, memory_order_relaxed);
    if (h - atomic_load_explicit(&tail, memory_order_acquire) >= RING) return;
    ring[h % RING] = &pack->pool[pool].c[rand() % pack->pool[pool].n];
    atomic_store_explicit(&head, h + 1, memory_order_release);
}

static void wake(void) {
    if (!active) {
        active = true;
        pw_stream_set_active(stream, true);
    }
    arm_idle();
}

static void on_keys(void *data, int fd, uint32_t mask) {
    char buf[64];
    ssize_t r = read(fd, buf, sizeof buf);
    if (r <= 0) {
        fputs("clickysound: key helper stopped\n", stderr);
        status = 1;
        pw_main_loop_quit(loop);
        return;
    }
    for (ssize_t i = 0; i < r; i++) switch (buf[i]) {
        case 'K': play(KEY_DOWN); break;
        case 'k': play(KEY_UP); break;
        case 'B': play(BIG_DOWN); break;
        case 'b': play(BIG_UP); break;
    }
    wake();
}

static const char *path(char *buf, size_t n, const char *xdg, const char *fallback, const char *rest) {
    const char *x = getenv(xdg), *home = getenv("HOME");
    if (x && *x) snprintf(buf, n, "%s/clickysound/%s", x, rest);
    else snprintf(buf, n, "%s/%s/clickysound/%s", home ? home : "", fallback, rest);
    return buf;
}

static struct pack *load_pack(const char *name) {
    for (struct pack *p = packs; p; p = p->next)
        if (!strcmp(p->name, name)) return p;
    struct pack *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    snprintf(p->name, sizeof p->name, "%s", name);
    for (int i = 0; i < POOLS; i++) {
        char rel[128], file[4096];
        snprintf(rel, sizeof rel, "%s/%s.s16", name, pool_file[i]);
        FILE *f = fopen(path(file, sizeof file, "XDG_DATA_HOME", ".local/share", rel), "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long n = ftell(f) / (long)sizeof(click);
            rewind(f);
            if (n > 0 && (p->pool[i].c = malloc(n * sizeof(click))))
                p->pool[i].n = fread(p->pool[i].c, sizeof(click), n, f);
            fclose(f);
        }
        if (!p->pool[i].n) {
            fprintf(stderr, "clickysound: can't load %s\n", file);
            for (int j = 0; j <= i; j++) free(p->pool[j].c);
            free(p);
            return NULL;
        }
    }
    p->next = packs;
    return packs = p;
}

static void load_config(void) {
    char file[4096], text[128], name[64] = "blue";
    int amount = 10, echo_amount = 1; // same defaults as in clicky
    FILE *f = fopen(path(file, sizeof file, "XDG_CONFIG_HOME", ".config", "config"), "r");
    if (f) {
        while (fgets(text, sizeof text, f)) {
            sscanf(text, "sound %63[A-Za-z0-9_-]", name);
            sscanf(text, "reverb %d", &amount);
            sscanf(text, "echo %d", &echo_amount);
        }
        fclose(f);
    }
    struct pack *p = load_pack(name);
    if (!p && !pack) p = load_pack("blue");
    if (p) pack = p;
    atomic_store(&wet_target, SPA_CLAMP(amount, 0, 100) / 100.f * WET_MAX);
    atomic_store(&echo_target, SPA_CLAMP(echo_amount, 0, 100) / 100.f * ECHO_MAX);
}

static void on_reload(void *data, int sig) {
    load_config();
    play(KEY_DOWN); // preview
    wake();
}

static void on_state(void *data, enum pw_stream_state old, enum pw_stream_state s, const char *err) {
    if (s == PW_STREAM_STATE_ERROR || (s == PW_STREAM_STATE_UNCONNECTED && old > s)) {
        fprintf(stderr, "clickysound: audio lost: %s\n", err ? err : "disconnected");
        status = 1; // systemd restarts us
        pw_main_loop_quit(loop);
    }
}

static void on_signal(void *data, int sig) { pw_main_loop_quit(loop); }

static const struct pw_stream_events events = {
    PW_VERSION_STREAM_EVENTS, .process = process, .state_changed = on_state};

int main(int argc, char **argv) {
    reverb_init();
    load_config();
    if (!pack) return 1;
    int fd = 0;
    if (argc < 2 || strcmp(argv[1], "-")) {
        int p[2];
        if (pipe(p)) return perror("pipe"), 1;
        pid_t pid = fork();
        if (pid < 0) return perror("fork"), 1;
        if (!pid) {
            dup2(p[1], 1);
            close(p[0]);
            close(p[1]);
            execl(HELPER, HELPER, (char *)NULL);
            perror(HELPER);
            _exit(127);
        }
        close(p[1]);
        fd = p[0];
    }
    srand(getpid());
    pw_init(&argc, &argv);
    loop = pw_main_loop_new(NULL);
    struct pw_loop *l = pw_main_loop_get_loop(loop);
    pw_loop_add_signal(l, SIGINT, on_signal, NULL);
    pw_loop_add_signal(l, SIGTERM, on_signal, NULL);
    pw_loop_add_signal(l, SIGHUP, on_reload, NULL);
    idle = pw_loop_add_timer(l, on_idle, NULL);

    stream = pw_stream_new_simple(l, "clickysound",
        pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback",
                          PW_KEY_APP_NAME, "clickysound", PW_KEY_NODE_NAME, "clickysound",
                          PW_KEY_NODE_LATENCY, "128/48000", NULL),
        &events, NULL);
    uint8_t buf[1024];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof buf);
    const struct spa_pod *params[] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat,
        &SPA_AUDIO_INFO_RAW_INIT(.format = SPA_AUDIO_FORMAT_F32, .channels = 2, .rate = 48000,
                                 .position = {SPA_AUDIO_CHANNEL_FL, SPA_AUDIO_CHANNEL_FR}))};
    int r = pw_stream_connect(stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
        PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS, params, 1);
    if (r < 0) return fprintf(stderr, "clickysound: %s\n", strerror(-r)), 1;
    pw_loop_add_io(l, fd, SPA_IO_IN | SPA_IO_HUP, false, on_keys, NULL);
    arm_idle();
    pw_main_loop_run(loop);
    return status;
}
