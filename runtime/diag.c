// Performance diagnosis (diag.h; docs/DESEMPENHO-DIAG.md).
//
// Wall time: every thread that passes a hook while the diagnosis is armed gets a record; each hook moves it from one
// exclusive category to another (a stack: an SVC inside a host wait goes back to the wait), and the time between two
// moves goes to the category it was in, clipped to the window. A thread's time before its first move is not
// attributed (shown as such), nor is anything outside the window.
// Addresses: the main thread, the presenting thread, the render thread and LARECOMP_DIAG_TID's threads each create
// their own timer on their own CPU clock (CLOCK_THREAD_CPUTIME_ID is the calling thread's) that signals that thread
// (SIGEV_THREAD_ID) every 1 ms of its CPU time - in practice at the kernel's tick, as CPU timers are checked there (4 ms
// at HZ 250, Android's usual), which the report shows as samples per second of CPU; the handler checks it runs on the thread the timer is for, and keeps
// pc and lr - two addresses, not a stack. The sampler runs 5 s on, 5 s off: the frame times of both halves show what it
// costs. Game code is named by its guest address (f_<addr>), the rest by module + offset with the module's build id.
#define _GNU_SOURCE
#include "diag.h"

#include <errno.h>
#include <link.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <dlfcn.h>

#include "platform.h"
#include "settings.h"  // (fase7: the scale collection alternates g_settings.shadow_scale)
#include "nvn/output_scale.h"  // (fase7: its forced scene share)

#define LOG(...) fprintf(stderr, __VA_ARGS__)

volatile int g_diag_armed;

static uint64_t clock_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
static uint64_t (*now_fn)(void) = clock_now;
static uint64_t thread_cpu(void) {
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static const char *const cat_name[DG_N] = {"run", "svc", "svc-block", "yield", "core0-wait", "host-wait", "gpu-wait",
                                           "render-idle", "render-present", "acquire", "present-call"};

// ---------------------------------------------------------------- the window
static _Atomic uint32_t g_session;
static _Atomic int g_state;                       // 0 none, 1 waiting for gameplay, 2 recording, 3 reporting, 4 done
static _Atomic uint64_t win_t0 = ~0ull, win_t1 = ~0ull;
static int g_seconds;
static char g_done_msg[1200];

// ---------------------------------------------------------------- per-thread records
#define DEPTH 16
typedef struct DiagT {
    uint32_t session;
    int tid, base, prio;
    uint64_t kid;
    uint32_t handle;
    char name[16];
    int depth, overflow;
    uint8_t cat[DEPTH], sub[DEPTH];
    uint64_t last;  // the last move (0: none yet this session)
    uint64_t cat_ns[DG_N], svc_ns[128];
    uint32_t svc_n[128];
    uint64_t moves;
    uint64_t first_wall, first_cpu, last_wall, last_cpu;  // the thread's own CPU clock, read by itself
    int slot;                                             // its sampler slot, -1 none, -2 not to be sampled
    struct DiagT *next;
} DiagT;
static DiagT *g_threads;
static pthread_mutex_t g_threads_lock = PTHREAD_MUTEX_INITIALIZER;
static __thread DiagT *t_self;
static __thread char t_name[16];
static __thread int t_base = DG_RUN;
static _Atomic uint64_t g_presenting = ~0ull;
static _Atomic int g_main_tid;  // (the main thread's tid: its CPU clock read from the render thread)

void diag_name_thread(const char *name, int base_cat) {
    snprintf(t_name, sizeof t_name, "%s", name);
    t_base = base_cat;
}
void diag_note_presenting(uint64_t kid) { g_presenting = kid; }

// ---------------------------------------------------------------- the sampler
#define SLOTS 8
#define RING 65536
typedef struct { uint64_t pc, lr; uint8_t cat; } Samp;
typedef struct {
    _Atomic int tid;
    timer_t timer;
    bool live;
    Samp *ring;
    DiagT *d;
    _Atomic uint32_t n, lost, wrong;
    _Atomic uint64_t handler_ns;
} Slot;
static Slot g_slots[SLOTS];
static _Atomic int g_nslots;
static _Atomic int g_sampler_on;  // (the current 5 s block)
static uint64_t g_extra_tids[8];
static int g_nextra = -1;

static void on_prof(int sig, siginfo_t *si, void *ucv) {
    (void)sig;
    int saved = errno;
    uint64_t a = clock_now();
    int k = si->si_value.sival_int;
    if (k >= 0 && k < SLOTS) {
        Slot *s = &g_slots[k];
        if ((int)syscall(SYS_gettid) != atomic_load_explicit(&s->tid, memory_order_relaxed)) {
            atomic_fetch_add(&s->wrong, 1);
        } else {
            ucontext_t *uc = ucv;
            uint64_t pc = 0, lr = 0;
#if defined(__aarch64__)
            pc = uc->uc_mcontext.pc, lr = uc->uc_mcontext.regs[30];
#elif defined(__x86_64__)
            pc = (uint64_t)uc->uc_mcontext.gregs[REG_RIP];
#endif
            DiagT *d = s->d;
            uint8_t cat = (uint8_t)(d && d->depth > 0 && d->depth <= DEPTH ? d->cat[d->depth - 1] : d ? d->base : DG_RUN);
            uint32_t i = atomic_fetch_add(&s->n, 1);
            if (i < RING) s->ring[i] = (Samp){pc, lr, cat};
            else atomic_fetch_add(&s->lost, 1);
        }
        atomic_fetch_add(&s->handler_ns, clock_now() - a);
    }
    errno = saved;
}

static bool wants_sampling(const DiagT *d) {
    if (g_nextra < 0) {  // LARECOMP_DIAG_TID=<id>[,<id>...]: those guest threads too
        g_nextra = 0;
        const char *e = getenv("LARECOMP_DIAG_TID");
        for (const char *p = e; p && *p && g_nextra < 8;) {
            g_extra_tids[g_nextra++] = strtoull(p, (char **)&p, 10);
            if (*p == ',') p++; else break;
        }
    }
    if (!diag_sampler_allowed()) return false;
    if (!strcmp(d->name, "render") || d->handle == 0x101 || (d->kid && d->kid == g_presenting)) return true;
    for (int i = 0; i < g_nextra; i++) if (d->kid && d->kid == g_extra_tids[i]) return true;
    return false;
}

static void arm_timer(timer_t t, bool on) {
    struct itimerspec it = {{0, on ? 1000000 : 0}, {0, on ? 1000000 : 0}};
    timer_settime(t, 0, &it, NULL);
}

// (on the thread to be sampled: the clock and the target are its own)
static void sampler_start(DiagT *d) {
    int k = atomic_fetch_add(&g_nslots, 1);
    if (k >= SLOTS) { d->slot = -2; return; }
    Slot *s = &g_slots[k];
    s->ring = calloc(RING, sizeof *s->ring);
    if (!s->ring) { d->slot = -2; return; }
    s->d = d;
    atomic_store(&s->n, 0), atomic_store(&s->lost, 0), atomic_store(&s->wrong, 0), atomic_store(&s->handler_ns, 0);
    atomic_store(&s->tid, (int)syscall(SYS_gettid));
    static struct sigaction sa;
    sa.sa_sigaction = on_prof;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGPROF, &sa, NULL);
    struct sigevent ev;
    memset(&ev, 0, sizeof ev);
    ev.sigev_notify = SIGEV_THREAD_ID;
    ev.sigev_signo = SIGPROF;
    ev.sigev_value.sival_int = k;
#ifdef sigev_notify_thread_id
    ev.sigev_notify_thread_id = (int)syscall(SYS_gettid);
#else
    ev._sigev_un._tid = (int)syscall(SYS_gettid);
#endif
    if (timer_create(CLOCK_THREAD_CPUTIME_ID, &ev, &s->timer)) { d->slot = -2; return; }
    s->live = true;
    d->slot = k;
    arm_timer(s->timer, atomic_load(&g_sampler_on));
}

// ---------------------------------------------------------------- the accounting
static DiagT *self(void) {
    DiagT *d = t_self;
    uint32_t ses = atomic_load_explicit(&g_session, memory_order_relaxed);
    if (d && d->session == ses) return d;
    if (!d) {
        d = calloc(1, sizeof *d);
        if (!d) return NULL;
        pthread_mutex_lock(&g_threads_lock);
        d->next = g_threads;
        g_threads = d;
        pthread_mutex_unlock(&g_threads_lock);
        t_self = d;
    }
    // (a new session: what this thread knew of the last one goes)
    DiagT *keep = d->next;
    memset(d, 0, sizeof *d);
    d->next = keep;
    d->session = ses;
    d->tid = (int)syscall(SYS_gettid);
    d->base = t_base;
    d->slot = -1;
    snprintf(d->name, sizeof d->name, "%s", t_name);
    int prio = 0;
    diag_thread_identity(&d->kid, &d->handle, &prio);
    d->prio = prio;
    if (d->handle == 0x101) atomic_store(&g_main_tid, d->tid);
    return d;
}

static void charge(DiagT *d, uint64_t now) {
    d->moves++;
    if (d->last) {
        uint64_t t0 = atomic_load_explicit(&win_t0, memory_order_relaxed), t1 = atomic_load_explicit(&win_t1, memory_order_relaxed);
        uint64_t a = d->last > t0 ? d->last : t0, b = now < t1 ? now : t1;
        if (b > a) {
            int top = d->depth ? d->cat[d->depth - 1] : d->base;
            d->cat_ns[top] += b - a;
            if (top == DG_SVC_BLOCK) d->svc_ns[d->sub[d->depth - 1] & 127] += b - a;
        }
        if (now >= t0 && now < t1) {  // (its own CPU clock, at most every 100 ms)
            if (!d->first_wall) d->first_wall = now, d->first_cpu = thread_cpu();
            else if (now - d->last_wall > 100000000ull) d->last_wall = now, d->last_cpu = thread_cpu();
            if (d->slot == -1) d->slot = wants_sampling(d) ? -3 : -2;
            if (d->slot == -3 && atomic_load(&g_state) == 2) sampler_start(d);
        }
    }
    d->last = now;
}

void diag_push_(int cat, int sub) {
    DiagT *d = self();
    if (!d) return;
    charge(d, now_fn());
    if (d->depth >= DEPTH) { d->overflow++; return; }
    d->cat[d->depth] = (uint8_t)cat, d->sub[d->depth] = (uint8_t)sub;
    d->depth++;
    if (cat == DG_SVC_BLOCK && d->last >= atomic_load(&win_t0) && d->last < atomic_load(&win_t1)) d->svc_n[sub & 127]++;
}

void diag_pop_(void) {
    DiagT *d = self();
    if (!d || !d->depth) return;  // (pushed before the diagnosis was armed)
    charge(d, now_fn());
    d->depth--;
}

// ---------------------------------------------------------------- frames
#define FMAX 65536  // (fase4: a 420 s collection at 120 shown a second)
static uint64_t f_interval[FMAX], f_acquire[FMAX], f_present[FMAX], f_gpu[FMAX], f_comp[FMAX];
static uint64_t f_shown[FMAX], f_last_shown;  // (the intervals between images as the compositor showed them)
static uint8_t f_shown_flags[FMAX];  // (1, and 4 with the compared feature on)
#ifdef __ANDROID__
static uint64_t g_ts0[6];  // (vulkan/exec.c diag_gpu_ts_health at the window's start)
#endif
static uint64_t rf_n, rf_ns;  // (real frames in gameplay and their time: the summary's real frames a second)
static uint64_t ab_real[2], ab_ns[2], ab_t;  // (A/B: real frames and gameplay time with the feature off / on)
static int f_nshown;
static uint8_t f_flags[FMAX];  // 1 gameplay, 2 sampler on, 4 the compared feature on (diag_request_ab)
static uint64_t f_rcpu[FMAX], f_mcpu[FMAX];  // the render thread's and the main thread's own CPU time per interval
static int f_n, f_ncomp, f_nmenu;
static uint64_t f_last, f_last_gpu, f_next_stats, f_next_block;
#define CL 8
static uint32_t cl_min[CL], cl_max[CL];
static uint32_t gpu_mhz_min, gpu_mhz_max;  // (the GPU's clock where readable: PlatDeviceStats.gpu_mhz)
static uint64_t gpu_mhz_sum;
static int gpu_mhz_n;
// The timeline every 2 s (for the driver's evidence, docs/logs/CAMPAINHA-TURNIP.md M4): real and presented frames a
// second, the screen's p50 / p95 / p99, GPU and CPU (main, render) per real frame, the clocks and the heat
typedef struct { float t, real, shown, p50, p95, p99, gpu, mcpu, rcpu, temp; uint32_t gpu_mhz, cl[3]; } TlRow;
static TlRow tl[96];
static int tl_n, tl_f, tl_shown;
static uint64_t tl_rf, tl_rf_ns, tl_t0, tl_last;
static int cmp_u64(const void *a, const void *b);
static uint64_t cl_sum[CL];
static int cl_n, cl_samples;
static float temp_min = 1e9f, temp_max = -1e9f, headroom_min = 1e9f;
static int thermal_max = -1;
static uint64_t g_move_cost_ns;
// A/B (diag_request_ab): the feature alternates every 10 s in the window, so both sides share the clocks and the heat
volatile int g_diag_ab = -1;
// (Amaral.11) the A/B's first 10 s left out of both sides: on the Odin a load's frames at ~150 a second fell into the
// first ON block and made the queue thread look +47% (24/11) - its frames flagged 8, its time and clocks not counted
static bool ab_warm;
static uint64_t ab_on_frames, ab_on_active;  // (the queue thread's A/B: ON gameplay frames, and those it really ran in)
// which feature (LARECOMP_COMPARE): 2 the queue thread (vulkan/exec.c qt_wanted; the default since Amaral.10, "queue"),
// 3 the texture checks' helper thread (textures.c, "texhelper"), 0 the early depth tests (exec.c early_z_on, "early_z"),
// 1 the game's busiest threads in the ADPF session (platform/android.c, "adpf" - also LARECOMP_AB=adpf; no gain, 30/10),
// (Amaral.26) 4 the announced attachment feedback loop instead of the in-place reads' pass breaks (vulkan/exec.c
// fbl_active, "fbloop": device.c enables the extension for it), 5 the frame's first submission after 150 draws (exec.c
// LARECOMP_VK_FIRST_PART, "firstpart")
int g_diag_ab_what = -1;
static int g_ab_want;
static uint64_t f_next_ab;
static uint64_t ab_cl_sum[2][CL];
static int ab_cl_samples[2];
static uint64_t f_last_rcpu, f_last_mcpu;

void diag_request(int seconds);
// ---------------------------------------------------------------- automatic A/B collection (fase4/fase6/fase7/fase8-odin-60)
// One request, the whole scripted sequence while the player just plays the route. The full collection is
// baseline, A/B/A per flag, baseline again. The focused collection (fase6) validates only narrowbar and
// storedc - the two promising deltas in the amaral.33 log - separately and together, in forward then
// reverse condition order, so a linear drift in scene, clocks or heat cancels in each condition's mean
// position. The scale collection (fase7) holds the camera still and alternates what reallocates - shadow
// resolution and the internal resolution's share of Match - in the same forward-then-reverse shape, so
// the reallocation hitch lands in the warm-up. Fixed windows; the first 2 s of each are warm-up (flagged,
// left out of the summary) so a switch's transition never contaminates a side. Every real frame is tagged
// with its window (RfRow.win), the [fase1-diag] counters are snapshotted at each boundary, and the report
// ends with a summary per window plus one collection file beside it, named as the collections in
// docs/logs/coletas-odin/. Nothing is sent anywhere, and no sequence changes any default.
#define COLLECT_WARM_NS 2000000000ull
static const char *const collect_flags[] = {"fblarge", "narrowbar", "bind1", "gprobe",
                                            "postint", "tilesplit", "storedc", "sgsrcas"};
#define COLLECT_NFLAGS ((int)(sizeof collect_flags / sizeof collect_flags[0]))
#define COLLECT_FULL_NWIN (2 + 3 * COLLECT_NFLAGS)  // baseline + A/B/A per flag + baseline
// Focused conditions as a mask: bit 0 narrowbar, bit 1 storedc. Forward block, then the exact reverse:
// off, narrowbar, storedc, both | both, storedc, narrowbar, off. Each condition's two windows have the
// same mean position (4.5 of 8), cancelling first-order time/scene drift between conditions.
static const uint8_t collect_focus_mask[] = {0, 1, 2, 3, 3, 2, 1, 0};
#define COLLECT_FOCUS_NWIN ((int)(sizeof collect_focus_mask / sizeof collect_focus_mask[0]))
// Scale conditions (fase7): shadow percent (g_settings.shadow_scale) and the internal resolution's forced
// share of the Match-display scene (output_scale_set_scene_share_override; 1 = Match). Forward block then
// the exact reverse, as the focused sequence: each condition's two windows share the same mean position
// (5.5 of 12). 15 s windows (13 s useful): 180 s with the camera held still.
static const struct { int shadow; double share; const char *label; } collect_scale_cond[] = {
    {100, 1.00, "base (100/100)"}, {75, 1.00, "shadow 75"}, {50, 1.00, "shadow 50"},
    {100, 0.90, "res 90%"},        {100, 0.80, "res 80%"},   {100, 0.70, "res 70%"},
};
#define COLLECT_SCALE_NCOND ((int)(sizeof collect_scale_cond / sizeof collect_scale_cond[0]))
#define COLLECT_SCALE_NWIN (2 * COLLECT_SCALE_NCOND)
static int collect_scale_cond_of_win(int w) {
    return w < COLLECT_SCALE_NCOND ? w : COLLECT_SCALE_NWIN - 1 - w;
}
// Draw conditions (fase8): the fixed cost per draw and per pass, camera held still as in the scale
// collection. Mask bits over collect_draw_flags; fx_off turns the Video > Effects toggles off for that
// window (what the post effects cost, measured instead of guessed). Forward block then the exact
// reverse, 15 s windows: 180 s. descprobe/cbdedupe are new flags (exec.c); bind1 is fase1's, only ever
// measured on a moving route. Nothing here changes a default.
static const char *const collect_draw_flags[] = {"descprobe", "cbdedupe", "bind1", "inatt", "narrowbar"};
#define COLLECT_NDRAWFLAGS ((int)(sizeof collect_draw_flags / sizeof collect_draw_flags[0]))
static const struct { int mask; bool fx_off; const char *label; } collect_draw_cond[] = {
    {0, false, "base"},        {1, false, "descprobe"}, {2, false, "cbdedupe"},
    {4, false, "bind1"},       {0, true, "effects off"}, {7, false, "all three"},
    // (fase12) local tile read: colour targets read as input attachments in the same pass (rpcompat.c
    // vk_feedback_input_att, exec.c AB("inatt")), alone and with narrow barriers. Camera still, as above.
    {8, false, "inputatt"},    {24, false, "inputatt+narrowbar"},
};
#define COLLECT_DRAW_NCOND ((int)(sizeof collect_draw_cond / sizeof collect_draw_cond[0]))
#define COLLECT_DRAW_NWIN (2 * COLLECT_DRAW_NCOND)
static int collect_draw_cond_of_win(int w) {
    return w < COLLECT_DRAW_NCOND ? w : COLLECT_DRAW_NWIN - 1 - w;
}
#define COLLECT_MAX_NWIN COLLECT_FULL_NWIN
enum { COLLECT_FULL, COLLECT_FOCUS, COLLECT_SCALE, COLLECT_DRAW };
static int g_collect_mode;  // COLLECT_*: which sequence is armed/recording
static int collect_nwin(void) {
    return g_collect_mode == COLLECT_FOCUS ? COLLECT_FOCUS_NWIN
           : g_collect_mode == COLLECT_SCALE ? COLLECT_SCALE_NWIN
           : g_collect_mode == COLLECT_DRAW  ? COLLECT_DRAW_NWIN
                                             : COLLECT_FULL_NWIN;
}
// Full window w: 0 and last the baselines (30 s, no flag); else flag (w-1)/3, side (w-1)%3 (0 A, 1 B, 2 A), 15 s.
// Focused windows are all 30 s (28 s useful after warm-up, against 13 s in the full sequence); scale, 15 s.
static int collect_win_secs(int w) {
    if (g_collect_mode == COLLECT_SCALE || g_collect_mode == COLLECT_DRAW) return 15;
    return g_collect_mode == COLLECT_FOCUS || w == 0 || w == COLLECT_FULL_NWIN - 1 ? 30 : 15;
}
static const char *collect_win_flag(int w) {
    return g_collect_mode != COLLECT_FULL || w == 0 || w == COLLECT_FULL_NWIN - 1 ? NULL : collect_flags[(w - 1) / 3];
}
static int collect_win_side(int w) {
    if (g_collect_mode == COLLECT_FOCUS) return w >= 0 && w < COLLECT_FOCUS_NWIN && collect_focus_mask[w] ? 1 : 0;
    if (g_collect_mode == COLLECT_SCALE)
        return w >= 0 && w < COLLECT_SCALE_NWIN && collect_scale_cond_of_win(w) ? 1 : 0;
    if (g_collect_mode == COLLECT_DRAW)
        return w >= 0 && w < COLLECT_DRAW_NWIN && collect_draw_cond_of_win(w) ? 1 : 0;
    return w == 0 || w == COLLECT_FULL_NWIN - 1 ? -1 : (w - 1) % 3 == 1 ? 1 : 0;
}
static int collect_total_secs(void) {
    int t = 0;
    for (int w = 0; w < collect_nwin(); w++) t += collect_win_secs(w);
    return t;
}
volatile int g_collect_active;          // (exec.c AB(): a collection is recording)
volatile int g_collect_draw_active;     // (fase8: exec.c turns its per-category CPU timing on while this records)
static _Atomic int g_collect_want;      // requested, waiting for gameplay (diag state 1)
static _Atomic int g_collect_stop_req;  // (the menu, any thread; diag_present acts on it)
static int g_collect_win = -1;          // the window recording now (-1: none)
static uint64_t g_collect_win_t0;       // its start (now_fn)
static int g_collect_done_win;          // windows finished (the summary's reach; a stop ends it early)
static bool g_collect_partial;          // stopped early
static char g_collect_gate[160];        // the 120 Hz gate's reading, for the report
#define F1_N 38  // (vulkan/exec.c vk_fase1_counters, in this order; fase8 appended the last fourteen)
static const char *const f1_name[F1_N] = {
    "bind_layout", "bind_sets", "bind_offs_v", "bind_offs_f", "bind_offs_both", "bind_ndyn", "bind_first",
    "bind_partial", "narrow_barriers", "gcopy_collisions", "gcopy_collision_kb", "gcopy_active_full",
    "gcopy_probe_hits", "att_color", "att_depth", "att_load", "att_clear", "att_store", "rt_mutable_nolist",
    "rt_view_fallbacks", "tile_defer", "tile_mrt_splits", "store_dc", "store_dc_cand",
    // (fase8) descriptor-set cache, cbuf content dedupe, pass sizes, and the render thread's CPU time by
    // category in microseconds (prof_*: only while the draw collection records, or LARECOMP_VK_PROF)
    "set_hits", "set_miss", "desc_probe_hits", "cb_dedupe_hits", "cb_dedupe_kb", "pass_empty",
    "pass_1draw", "pass_le4draw", "cpu_draw_us", "cpu_sets_us", "cpu_vtx_us", "cpu_tex_us",
    "cpu_pre_us", "cpu_submit_us"};
// (fb_large is its own pair, after these: exec.c appends copies/draws - see vk_fase1_counters)
static uint64_t g_collect_snap[COLLECT_MAX_NWIN + 1][F1_N + 2];
static bool g_collect_snap_ok;
#if defined(__ANDROID__) && !defined(DIAG_TESTING)
extern int vk_fase1_counters(uint64_t *c, int n);
#endif
static void collect_snapshot(int boundary) {
    if (boundary < 0 || boundary > collect_nwin()) return;
#if defined(__ANDROID__) && !defined(DIAG_TESTING)
    g_collect_snap_ok = vk_fase1_counters(g_collect_snap[boundary], F1_N + 2) == F1_N + 2;
#else
    memset(g_collect_snap[boundary], 0, sizeof g_collect_snap[boundary]);
#endif
}
static void collect_condition_label(int mask, char *buf, size_t n) {
    snprintf(buf, n, "%s", mask == 0 ? "off" : mask == 1 ? "narrowbar" : mask == 2 ? "storedc" : "narrowbar+storedc");
}
static void collect_win_label(int w, char *buf, size_t n) {
    if (g_collect_mode == COLLECT_FOCUS) {
        collect_condition_label(w >= 0 && w < COLLECT_FOCUS_NWIN ? collect_focus_mask[w] : 0, buf, n);
        return;
    }
    if (g_collect_mode == COLLECT_SCALE) {
        snprintf(buf, n, "%s",
                 collect_scale_cond[w >= 0 && w < COLLECT_SCALE_NWIN ? collect_scale_cond_of_win(w) : 0].label);
        return;
    }
    if (g_collect_mode == COLLECT_DRAW) {
        snprintf(buf, n, "%s",
                 collect_draw_cond[w >= 0 && w < COLLECT_DRAW_NWIN ? collect_draw_cond_of_win(w) : 0].label);
        return;
    }
    const char *f = collect_win_flag(w);
    if (!f) snprintf(buf, n, "baseline%s", w == 0 ? "" : " (final)");
    else snprintf(buf, n, "%s %s", f, collect_win_side(w) ? "B (on)" : "A (off)");
}
// (fase7) the scale collection's hold on the settings: the originals, taken at the first window (not at
// the request - the player may still change them in the launcher), and put back when the sequence ends,
// is stopped early or is superseded. Nothing is ever saved to the ini, so a process death mid-collection
// also leaves the player's settings as they were. Shadows are forced on while it runs (a base window
// with them off would measure nothing) and restored with the rest; Internal resolution itself is never
// touched - the forced share sits over it, Dynamic included, and clearing the share is the restore.
static int g_scale_saved_shadow;
static bool g_scale_saved_shadows, g_scale_applied;
static char g_scale_note[256];  // (the report header: what was saved, and any env override in the way)
static void collect_scale_restore(const char *why) {
    if (!g_scale_applied) return;
    g_settings.shadow_scale = g_scale_saved_shadow;
    g_settings.shadows = g_scale_saved_shadows;
    output_scale_set_scene_share_override(0);
    g_scale_applied = false;
    LOG("[collect] scale: shadow_scale=%d shadows=%d and the internal resolution restored (%s)\n",
        g_settings.shadow_scale, g_settings.shadows ? 1 : 0, why);
}
static void collect_scale_apply(int w) {
    if (!g_scale_applied) {
        g_scale_saved_shadow = g_settings.shadow_scale;
        g_scale_saved_shadows = g_settings.shadows;
        g_scale_applied = true;
        // LARECOMP_SHADOW_SCALE sits over g_settings.shadow_scale in textures.c: with it set, the shadow
        // windows would all run at the env's value and the summary would lie - say so in the file itself.
        // (LARECOMP_SCALE needs no warning: the forced share sits over it.)
        snprintf(g_scale_note, sizeof g_scale_note,
                 "saved: shadow_scale=%d shadows=%d res_mode=%d (restored at the end, never saved)%s",
                 g_scale_saved_shadow, g_scale_saved_shadows ? 1 : 0, g_settings.res_mode,
                 getenv("LARECOMP_SHADOW_SCALE")
                     ? "; WARNING LARECOMP_SHADOW_SCALE is set and overrides the shadow windows"
                     : "");
        LOG("[collect] scale: %s\n", g_scale_note);
    }
    int c = collect_scale_cond_of_win(w);
    g_settings.shadows = true;
    g_settings.shadow_scale = collect_scale_cond[c].shadow;
    output_scale_set_scene_share_override(collect_scale_cond[c].share);
    LOG("[collect] scale: window %d applies shadow %d, internal resolution %.0f%% of Match\n", w + 1,
        collect_scale_cond[c].shadow, collect_scale_cond[c].share * 100);
}
// (fase8) the draw collection's hold on the Video > Effects toggles, as the scale collection holds the
// shadow settings: originals taken at the first window, restored at the end/stop/supersede, never saved.
static bool g_draw_saved_fx[5], g_draw_applied;
static void collect_draw_restore(const char *why) {
    if (!g_draw_applied) return;
    g_settings.bloom = g_draw_saved_fx[0];
    g_settings.depth_of_field = g_draw_saved_fx[1];
    g_settings.ambient_occlusion = g_draw_saved_fx[2];
    g_settings.local_lights = g_draw_saved_fx[3];
    g_settings.light_shafts = g_draw_saved_fx[4];
    g_draw_applied = false;
    LOG("[collect] draw: Video > Effects restored (%s)\n", why);
}
static void collect_draw_apply(int w) {
    if (!g_draw_applied) {
        g_draw_saved_fx[0] = g_settings.bloom;
        g_draw_saved_fx[1] = g_settings.depth_of_field;
        g_draw_saved_fx[2] = g_settings.ambient_occlusion;
        g_draw_saved_fx[3] = g_settings.local_lights;
        g_draw_saved_fx[4] = g_settings.light_shafts;
        g_draw_applied = true;
    }
    bool off = collect_draw_cond[collect_draw_cond_of_win(w)].fx_off;
    g_settings.bloom = off ? false : g_draw_saved_fx[0];
    g_settings.depth_of_field = off ? false : g_draw_saved_fx[1];
    g_settings.ambient_occlusion = off ? false : g_draw_saved_fx[2];
    g_settings.local_lights = off ? false : g_draw_saved_fx[3];
    g_settings.light_shafts = off ? false : g_draw_saved_fx[4];
}
static void collect_win_begin(int w, uint64_t now) {
    char label[64];
    collect_win_label(w, label, sizeof label);
    if (g_collect_mode == COLLECT_SCALE) collect_scale_apply(w);
    if (g_collect_mode == COLLECT_DRAW) collect_draw_apply(w);
    g_collect_win = w, g_collect_win_t0 = now;
    collect_snapshot(w);
    LOG("[collect] window %d/%d START %s (%d s, first 2 s warm-up)\n", w + 1, collect_nwin(), label,
        collect_win_secs(w));
}
static void collect_win_end(int w) {
    char label[64];
    collect_win_label(w, label, sizeof label);
    collect_snapshot(w + 1);
    g_collect_done_win = w + 1;
    LOG("[collect] window %d/%d END %s\n", w + 1, collect_nwin(), label);
}
static void diag_request_collect_mode(int mode) {
    int st = atomic_load(&g_state);
    if (st == 1 || st == 2 || st == 3) return;
    collect_scale_restore("superseded by a new request");  // (a stale hold, if any: never carry it over)
    collect_draw_restore("superseded by a new request");
    atomic_store(&g_collect_stop_req, 0);
    g_collect_mode = mode;
    g_collect_win = -1, g_collect_done_win = 0, g_collect_partial = false, g_collect_gate[0] = 0;
    g_scale_note[0] = 0;
    diag_request(collect_total_secs());
    atomic_store(&g_collect_want, 1);  // (after: diag_request clears it; the 5 s gameplay wait covers the gap)
    LOG("[collect] %s collection requested: %d windows, %d s of gameplay\n",
        mode == COLLECT_FOCUS   ? "focused A/B"
        : mode == COLLECT_SCALE ? "scale (shadows + resolution)"
        : mode == COLLECT_DRAW  ? "draw cost (fixed camera)"
                                : "automatic A/B",
        collect_nwin(), collect_total_secs());
}
void diag_request_collect(void) { diag_request_collect_mode(COLLECT_FULL); }
void diag_request_collect_focus(void) { diag_request_collect_mode(COLLECT_FOCUS); }
void diag_request_collect_scale(void) { diag_request_collect_mode(COLLECT_SCALE); }
void diag_request_collect_draw(void) { diag_request_collect_mode(COLLECT_DRAW); }
void diag_collect_stop(void) {
    if (atomic_load(&g_collect_want) && atomic_load(&g_state) == 1) {  // still waiting: cancel outright
        atomic_store(&g_collect_want, 0);
        atomic_store(&g_state, 0);
        g_diag_armed = 0;
        snprintf(g_done_msg, sizeof g_done_msg, "collection cancelled");
        atomic_store(&g_state, 4);
        LOG("[collect] cancelled while waiting for gameplay\n");
        return;
    }
    if (g_collect_active) atomic_store(&g_collect_stop_req, 1);
}
int diag_collect_state(char *msg, size_t n) {
    if (msg && n) msg[0] = 0;
    if (g_collect_active) {
        if (msg && n) {
            char label[64];
            collect_win_label(g_collect_win < 0 ? 0 : g_collect_win, label, sizeof label);
            uint64_t end = g_collect_win_t0 + (uint64_t)collect_win_secs(g_collect_win < 0 ? 0 : g_collect_win) * 1000000000ull;
            uint64_t now = now_fn();
            snprintf(msg, n, "window %d/%d %s, %d s left", g_collect_win + 1, collect_nwin(), label,
                     end > now ? (int)((end - now) / 1000000000ull) + 1 : 0);
        }
        return 2;
    }
    if (atomic_load(&g_collect_want)) return 1;
    if (g_collect_done_win > 0 || g_collect_gate[0]) {
        if (msg && n) snprintf(msg, n, "%s", g_done_msg);
        return 3;
    }
    return 0;
}
int diag_collect_ab(const char *what) {
    if (!g_collect_active) return -2;
    if (!what) return -1;
    int w = g_collect_win;
    if (g_collect_mode == COLLECT_DRAW) {
        int mask = w >= 0 && w < COLLECT_DRAW_NWIN ? collect_draw_cond[collect_draw_cond_of_win(w)].mask : 0;
        for (int i = 0; i < COLLECT_NDRAWFLAGS; i++)
            if (!strcmp(what, collect_draw_flags[i])) return (mask >> i) & 1;
        // (the older listed flags stay forced off, bind1 included above; defaults untouched)
        for (int i = 0; i < COLLECT_NFLAGS; i++)
            if (!strcmp(what, collect_flags[i])) return 0;
        return -1;
    }
    // (fase8: the draw flags never leak into the older sequences through a default or the env)
    if (!strcmp(what, "descprobe") || !strcmp(what, "cbdedupe")) return 0;
    if (g_collect_mode == COLLECT_SCALE) {
        // (every listed flag forced off, narrowbar/storedc included: the scale is the only variable;
        // their defaults outside the collection are untouched, as in the focused sequence)
        for (int i = 0; i < COLLECT_NFLAGS; i++)
            if (!strcmp(what, collect_flags[i])) return 0;
        return -1;
    }
    if (g_collect_mode == COLLECT_FOCUS) {
        int mask = w >= 0 && w < COLLECT_FOCUS_NWIN ? collect_focus_mask[w] : 0;
        if (!strcmp(what, "narrowbar")) return mask & 1;
        if (!strcmp(what, "storedc")) return (mask >> 1) & 1;
        // (the other listed flags stay forced off, isolating the two under test; defaults untouched)
        for (int i = 0; i < COLLECT_NFLAGS; i++)
            if (!strcmp(what, collect_flags[i])) return 0;
        return -1;
    }
    const char *f = w >= 0 ? collect_win_flag(w) : NULL;
    for (int i = 0; i < COLLECT_NFLAGS; i++)
        if (!strcmp(what, collect_flags[i])) return f && !strcmp(what, f) ? collect_win_side(w) : 0;
    return -1;  // not in the sequence: no override, and the env A/B stays ignored while collecting
}
// (diag_present, the recording's first frame) the 120 Hz gate: in the 40/45 mode a 60 Hz screen paces the game
// to 30 and contaminates every window (the amaral.30 baseline), so the collection refuses to start there.
// Returns false when it aborted (the state is done, the reason in g_done_msg and the log).
static bool collect_gate(void) {
    double hz = 0;
    int mode = -1;
#if defined(__ANDROID__) && !defined(DIAG_TESTING)
    { extern double vk_display_hz(void); hz = vk_display_hz(); }
    { extern int fps_mode_now(void); mode = fps_mode_now(); }
#endif
    snprintf(g_collect_gate, sizeof g_collect_gate, "screen %.0f Hz, frame-rate mode %d%s", hz, mode,
             mode == 4 ? " (40/45)" : "");
    LOG("[collect] gate: %s\n", g_collect_gate);
    if (mode == 4 && hz > 0 && hz < 90) {
        snprintf(g_done_msg, sizeof g_done_msg,
                 "collection aborted: screen at %.0f Hz in 40/45 mode (needs 120 Hz) - send this log", hz);
        LOG("[collect] ABORT: %s\n", g_done_msg);
        atomic_store(&g_collect_want, 0);
        g_diag_armed = 0;
        atomic_store(&g_state, 4);
        return false;
    }
    return true;
}
// Another thread's CPU clock by its tid (Linux: the per-thread scheduler clock, as pthread_getcpuclockid makes it)
static uint64_t tid_cpu(int tid) {
    struct timespec ts;
    if (tid <= 0 || clock_gettime((clockid_t)((~(unsigned)tid << 3) | 6), &ts)) return 0;
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void report_start(void);

// ---------------------------------------------------------------- real frames (Amaral.15)
// One row per frame the game drew (diag_real_frame; with the frame generation, the generated images aside): its time
// since the previous one, the render and main threads' own CPU time, the GPU busy time (the submissions' timestamps,
// idle excluded), and the runtime's counters over it (diag_frame_counters). The report sums them; the rows go to a CSV
// beside it. Two clock reads, two CPU-clock reads and a copy of 19 numbers a frame.
enum { RC_DRAWS, RC_PASSES, RC_FLUSHES, RC_DISPATCH, RC_PIPE, RC_SETS, RC_OFFS, RC_BREAKS, RC_FBCOPY, RC_WAIT_NS, RC_SUBMIT_NS,
       RC_REUSED, RC_UP, RC_N = RC_UP + 7 };
static const char *const rc_name[RC_N] = {"draws", "passes", "flushes", "dispatches", "pipe_binds", "set_binds", "set_binds_offsets_only",
                                          "inplace_breaks", "feedback_copies", "gpu_wait_us", "submit_us", "guest_reused_kb",
                                          "up_cb_kb", "up_vertex_kb", "up_index_kb", "up_gmem_kb", "up_cbwin_kb", "up_texture_kb",
                                          "up_other_kb"};
#define RF_MAX 32768  // (fase4: a 420 s collection at 40 real frames a second)
typedef struct { uint32_t dt_us, rcpu_us, mcpu_us, gpu_us, t_ms; uint32_t c[RC_N]; uint8_t flags, win; } RfRow;  // flags: 1 play, 4 A/B on, 8 warm-up; win: the collection window (255: none); t_ms: from the recording start
static RfRow *rf_rows;
static int rf_nrows, rf_ncounters;  // (rf_ncounters: how many of c[] the runtime fills; 0: none)
static uint64_t rf_lt, rf_lrcpu, rf_lmcpu, rf_lgpu, rf_lc[RC_N];
static void rf_counters(uint64_t *c) {
    memset(c, 0, sizeof(uint64_t) * RC_N);
    rf_ncounters = diag_frame_counters ? diag_frame_counters(c, RC_N) : 0;
}
static uint32_t rf_u32(uint64_t v) { return v > 0xffffffffull ? 0xffffffffu : (uint32_t)v; }

void diag_request_ab(int seconds) {
    if (atomic_load(&g_state) == 1 || atomic_load(&g_state) == 2 || atomic_load(&g_state) == 3) return;
    const char *what = getenv("LARECOMP_COMPARE"), *ab = getenv("LARECOMP_AB");
    g_diag_ab_what = what && !strcmp(what, "early_z") ? 0 : what && !strcmp(what, "adpf") ? 1 : what && !strcmp(what, "texhelper") ? 3
                   : what && !strcmp(what, "fbloop") ? 4 : what && !strcmp(what, "firstpart") ? 5
                   : !what && ab && !strcmp(ab, "adpf") ? 1 : 2;
    g_ab_want = 1;
    diag_request(seconds);
}

void diag_request(int seconds) {
    if (atomic_load(&g_state) == 1 || atomic_load(&g_state) == 2 || atomic_load(&g_state) == 3) return;
    atomic_store(&g_collect_want, 0);
    memset(ab_cl_sum, 0, sizeof ab_cl_sum), memset(ab_cl_samples, 0, sizeof ab_cl_samples);
    ab_on_frames = ab_on_active = 0, memset(ab_real, 0, sizeof ab_real), memset(ab_ns, 0, sizeof ab_ns), ab_t = 0, rf_n = rf_ns = 0;
    gpu_mhz_min = gpu_mhz_max = 0, gpu_mhz_sum = 0, gpu_mhz_n = 0;
    tl_n = tl_f = tl_shown = 0, tl_rf = tl_rf_ns = tl_t0 = tl_last = 0;
    g_seconds = seconds > 0 ? seconds : 60;
    atomic_store(&win_t0, ~0ull);
    atomic_store(&win_t1, ~0ull);
    f_n = f_ncomp = f_nmenu = f_nshown = 0;
    rf_nrows = 0, rf_lt = 0;
    f_last_shown = 0;
    f_last = f_last_gpu = 0;
    cl_n = cl_samples = 0;
    memset(cl_min, 0, sizeof cl_min), memset(cl_max, 0, sizeof cl_max), memset(cl_sum, 0, sizeof cl_sum);
    temp_min = 1e9f, temp_max = -1e9f, headroom_min = 1e9f, thermal_max = -1;
#if defined(__ANDROID__) && !defined(DIAG_TESTING)
    { extern void vk_passprof_reset(void); vk_passprof_reset(); }  // (vulkan/exec.c: GPU per pass kind)
#endif
    atomic_fetch_add(&g_session, 1);
    atomic_store(&g_state, 1);
    g_diag_armed = 1;
    LOG("[diag] measurement of %d s requested: it starts after 5 s of gameplay\n", g_seconds);
}

int diag_status(char *msg, size_t n) {
    int s = atomic_load(&g_state);
    if (msg && n) {
        msg[0] = 0;
        if (s == 2) {
            uint64_t now = now_fn(), t1 = atomic_load(&win_t1);
            snprintf(msg, n, "%d", t1 > now ? (int)((t1 - now) / 1000000000ull) + 1 : 0);
        } else if (s == 4)
            snprintf(msg, n, "%s", g_done_msg);
    }
    return s == 3 ? 2 : s == 4 ? 3 : s;
}

bool diag_want_gpu_ts(void) { return atomic_load_explicit(&g_state, memory_order_relaxed) == 2; }

// (only between images presented one after the other: the platform keeps few past timings, and a gap over a lost one
// isn't an interval the screen showed)
void diag_displayed(uint32_t id, uint64_t t) {
    static uint32_t last_id;
    if (atomic_load(&g_state) != 2 || t <= f_last_shown) return;
    if (f_last_shown && id == last_id + 1 && t - f_last_shown < 200000000ull && f_nshown < FMAX)
        f_shown_flags[f_nshown] = (uint8_t)(1 | (g_diag_ab == 1 ? 4 : 0) | (ab_warm ? 8 : 0)), f_shown[f_nshown++] = t - f_last_shown;
    f_last_shown = t, last_id = id;
}
// (vulkan/device.c) a real frame presented - with the frame generation, the generated ones aside
void diag_real_frame(void) {
    if (atomic_load(&g_state) != 2) return;
    uint64_t now = now_fn();
    if (ab_t && now - ab_t < 250000000ull && diag_in_gameplay()) {
        rf_n++, rf_ns += now - ab_t;
        if (g_diag_ab >= 0 && !ab_warm) ab_real[g_diag_ab]++, ab_ns[g_diag_ab] += now - ab_t;
#if defined(__ANDROID__) && !defined(DIAG_TESTING)
        if (g_diag_ab == 1 && !ab_warm && g_diag_ab_what == 2) {
            extern bool vk_qt_active(void);
            ab_on_frames++, ab_on_active += vk_qt_active();
        }
#endif
    }
    ab_t = now;
    {   // (the real-frame table)
        uint64_t c[RC_N], rcpu = thread_cpu(), mcpu = tid_cpu(atomic_load(&g_main_tid)), gpu = diag_gpu_busy_total_ns();
        rf_counters(c);
        if (!rf_rows) rf_rows = calloc(RF_MAX, sizeof *rf_rows);
        if (rf_lt && rf_rows && rf_nrows < RF_MAX) {
            RfRow *r = &rf_rows[rf_nrows++];
            r->dt_us = rf_u32((now - rf_lt) / 1000);
            r->rcpu_us = rf_u32((rcpu - rf_lrcpu) / 1000);
            r->mcpu_us = rf_u32(mcpu >= rf_lmcpu ? (mcpu - rf_lmcpu) / 1000 : 0);
            r->gpu_us = rf_u32(gpu >= rf_lgpu ? (gpu - rf_lgpu) / 1000 : 0);
            for (int i = 0; i < RC_N; i++) {
                uint64_t d = c[i] >= rf_lc[i] ? c[i] - rf_lc[i] : 0;
                if (i == RC_WAIT_NS || i == RC_SUBMIT_NS) d /= 1000;           // (ns -> us)
                else if (i >= RC_REUSED) d = (d + 1023) / 1024;               // (bytes -> KB)
                r->c[i] = rf_u32(d);
            }
            uint64_t rec_t0 = atomic_load(&win_t0);
            r->t_ms = rec_t0 != ~0ull && now >= rec_t0 ? rf_u32((now - rec_t0) / 1000000ull) : 0;
            r->flags = (uint8_t)((diag_in_gameplay() ? 1 : 0) | (g_diag_ab == 1 ? 4 : 0) | (ab_warm ? 8 : 0));
            r->win = 255;
            if (g_collect_active && g_collect_win >= 0) {  // (fase4: the window, its side, its warm-up)
                r->win = (uint8_t)g_collect_win;
                if (collect_win_side(g_collect_win) == 1) r->flags |= 4;
                if (now - g_collect_win_t0 < COLLECT_WARM_NS) r->flags |= 8;
            }
        }
        rf_lt = now, rf_lrcpu = rcpu, rf_lmcpu = mcpu, rf_lgpu = gpu;
        memcpy(rf_lc, c, sizeof rf_lc);
    }
}
void diag_gpu_composition(uint64_t ns) {
    if (atomic_load(&g_state) == 2 && f_ncomp < FMAX) f_comp[f_ncomp++] = ns;
}

void diag_present(uint64_t acquire_ns, uint64_t present_ns) {
    if (!g_diag_armed) return;
    if (g_seconds == 0) {  // LARECOMP_DIAG=<seconds>: from the start
        const char *e = getenv("LARECOMP_DIAG");
        if (e && atoi(e) > 0 && atomic_load(&g_state) == 0) diag_request(atoi(e));
    }
    uint64_t now = now_fn();
    int st = atomic_load(&g_state);
    if (st == 1) {
        static uint64_t since;
        if (!diag_in_gameplay()) { since = 0; return; }
        if (!since) since = now;
        if (now - since < 5000000000ull) return;
        since = 0;
        if (atomic_load(&g_collect_want) && !collect_gate()) return;  // (fase4: 60 Hz in 40/45 aborts, state done)
        {   // (what a move costs: two clock reads and the bookkeeping, for the overhead line)
            uint64_t a = clock_now();
            for (int i = 0; i < 1000; i++) (void)now_fn();
            g_move_cost_ns = (clock_now() - a) / 1000 + 20;
        }
        atomic_store(&g_sampler_on, 1);
        f_next_block = now + 5000000000ull;
        f_next_stats = now;
        f_last = 0;
        f_last_gpu = diag_gpu_busy_total_ns();
        atomic_store(&win_t1, now + (uint64_t)g_seconds * 1000000000ull);
        atomic_store(&win_t0, now);
#ifdef __ANDROID__
        { extern void diag_gpu_ts_health(uint64_t *, uint64_t *, uint64_t *, uint64_t *, uint64_t *, uint64_t *);
          diag_gpu_ts_health(&g_ts0[0], &g_ts0[1], &g_ts0[2], &g_ts0[3], &g_ts0[4], &g_ts0[5]); }
#endif
        if (g_ab_want) g_diag_ab = 1, f_next_ab = now + 10000000000ull, ab_warm = true;
        f_last_rcpu = thread_cpu(), f_last_mcpu = tid_cpu(atomic_load(&g_main_tid));
        atomic_store(&g_state, 2);
        LOG("[diag] recording %d s from here%s\n", g_seconds, g_ab_want ? " (the compared feature alternating every 10 s)" : "");
        if (atomic_load(&g_collect_want)) {
            atomic_store(&g_collect_want, 0);
            g_collect_active = 1;
            g_collect_draw_active = g_collect_mode == COLLECT_DRAW;
            collect_win_begin(0, now);
        }
        return;
    }
    if (st != 2) return;
    uint64_t gpu = diag_gpu_busy_total_ns();
    uint64_t rcpu = thread_cpu(), mcpu = tid_cpu(atomic_load(&g_main_tid));
    if (f_last && f_n < FMAX) {
        f_rcpu[f_n] = rcpu - f_last_rcpu;
        f_mcpu[f_n] = mcpu >= f_last_mcpu ? mcpu - f_last_mcpu : 0;
        bool game = diag_in_gameplay();
        f_interval[f_n] = now - f_last;
        f_acquire[f_n] = acquire_ns;
        f_present[f_n] = present_ns;
        f_gpu[f_n] = gpu - f_last_gpu;
        f_flags[f_n] = (uint8_t)((game ? 1 : 0) | (atomic_load(&g_sampler_on) ? 2 : 0) | (g_diag_ab == 1 ? 4 : 0) | (ab_warm ? 8 : 0));
        f_nmenu += !game;
        f_n++;
    }
    f_last = now, f_last_gpu = gpu, f_last_rcpu = rcpu, f_last_mcpu = mcpu;
    if (g_diag_ab >= 0 && now >= f_next_ab) {
        f_next_ab = now + 10000000000ull;
        g_diag_ab = !g_diag_ab;
        ab_warm = false;
    }
#ifdef __ANDROID__
    if (now >= f_next_stats) {  // the clocks and the heat, every 2 s
        f_next_stats = now + 2000000000ull;
        PlatDeviceStats ds;
        memset(&ds, 0, sizeof ds);
        plat_device_stats(&ds);
        cl_n = ds.ncluster < CL ? ds.ncluster : CL;
        for (int i = 0; i < cl_n; i++) {
            uint32_t m = ds.cluster_mhz[i];
            if (!cl_samples || m < cl_min[i]) cl_min[i] = m;
            if (m > cl_max[i]) cl_max[i] = m;
            cl_sum[i] += m;
            if (g_diag_ab >= 0 && !ab_warm) ab_cl_sum[g_diag_ab][i] += m;
        }
        if (g_diag_ab >= 0 && !ab_warm) ab_cl_samples[g_diag_ab]++;
        cl_samples++;
        if (ds.gpu_mhz) {
            if (!gpu_mhz_n || ds.gpu_mhz < gpu_mhz_min) gpu_mhz_min = ds.gpu_mhz;
            if (ds.gpu_mhz > gpu_mhz_max) gpu_mhz_max = ds.gpu_mhz;
            gpu_mhz_sum += ds.gpu_mhz, gpu_mhz_n++;
        }
        if (tl_last && tl_n < (int)(sizeof tl / sizeof tl[0])) {  // (this 2 s: since the previous sample)
            TlRow *r = &tl[tl_n++];
            memset(r, 0, sizeof *r);
            double dt = (now - tl_last) / 1e9;
            uint64_t real = rf_n - tl_rf;
            r->t = (float)((now - tl_t0) / 1e9);
            r->real = rf_ns > tl_rf_ns ? (float)(real * 1e9 / (double)(rf_ns - tl_rf_ns)) : 0;
            r->shown = dt > 0 ? (float)((f_n - tl_f) / dt) : 0;
            int ns = f_nshown - tl_shown;
            if (ns > 0) {
                uint64_t *c = malloc(sizeof *c * (size_t)ns);
                if (c) {
                    memcpy(c, f_shown + tl_shown, sizeof *c * (size_t)ns);
                    qsort(c, (size_t)ns, sizeof *c, cmp_u64);
                    r->p50 = c[ns / 2] / 1e6f, r->p95 = c[(size_t)(ns * 0.95)] / 1e6f, r->p99 = c[(size_t)(ns * 0.99)] / 1e6f;
                    free(c);
                }
            }
            double g = 0, m = 0, rc = 0;
            for (int i = tl_f; i < f_n; i++) g += f_gpu[i], m += f_mcpu[i], rc += f_rcpu[i];
            if (real) r->gpu = (float)(g / 1e6 / real), r->mcpu = (float)(m / 1e6 / real), r->rcpu = (float)(rc / 1e6 / real);
            r->gpu_mhz = ds.gpu_mhz, r->temp = ds.soc_temp_c;
            for (int i = 0; i < 3 && i < cl_n; i++) r->cl[i] = ds.cluster_mhz[i];
            LOG("[diag] t+%.0fs: real %.1f/s shown %.1f/s screen p50 %.1f p95 %.1f p99 %.1f ms | per real frame GPU %.2f ms, "
                "CPU main %.2f render %.2f ms | GPU %u MHz, CPU %u/%u/%u MHz, SoC %.0f C\n", r->t, r->real, r->shown, r->p50,
                r->p95, r->p99, r->gpu, r->mcpu, r->rcpu, r->gpu_mhz, r->cl[0], r->cl[1], r->cl[2], r->temp);
        }
        if (!tl_t0) tl_t0 = now;
        tl_last = now, tl_f = f_n, tl_shown = f_nshown, tl_rf = rf_n, tl_rf_ns = rf_ns;
        if (ds.soc_temp_c > 0) {
            if (ds.soc_temp_c < temp_min) temp_min = ds.soc_temp_c;
            if (ds.soc_temp_c > temp_max) temp_max = ds.soc_temp_c;
        }
        if (ds.thermal > thermal_max) thermal_max = ds.thermal;
        if (ds.headroom >= 0 && ds.headroom < headroom_min) headroom_min = ds.headroom;
    }
#endif
    if (now >= f_next_block) {  // the sampler: 5 s on, 5 s off
        f_next_block = now + 5000000000ull;
        int on = !atomic_load(&g_sampler_on);
        atomic_store(&g_sampler_on, on);
        int n = atomic_load(&g_nslots);
        for (int i = 0; i < n && i < SLOTS; i++) if (g_slots[i].live) arm_timer(g_slots[i].timer, on);
    }
    if (g_collect_active) {  // (fase4: the sequence's windows, on the render thread like the rest of diag)
        if (atomic_load(&g_collect_stop_req)) {
            atomic_store(&g_collect_stop_req, 0);
            g_collect_partial = true;
            if (g_collect_win >= 0) collect_win_end(g_collect_win);
            g_collect_active = 0;
            g_collect_draw_active = 0;
            collect_scale_restore("stopped early");
            collect_draw_restore("stopped early");
            atomic_store(&win_t1, now);  // (the report below, with the windows finished so far)
            LOG("[collect] stopped early: %d of %d windows\n", g_collect_done_win, collect_nwin());
        } else if (g_collect_win >= 0 &&
                   now >= g_collect_win_t0 + (uint64_t)collect_win_secs(g_collect_win) * 1000000000ull) {
            int w = g_collect_win;
            collect_win_end(w);
            // (absolute schedule: each window starts where the last was due, no drift against win_t1)
            if (w + 1 < collect_nwin())
                collect_win_begin(w + 1, g_collect_win_t0 + (uint64_t)collect_win_secs(w) * 1000000000ull);
            else {
                g_collect_active = 0;
                g_collect_draw_active = 0;
                collect_scale_restore("sequence finished");
                collect_draw_restore("sequence finished");
            }
        }
    }
    if (now >= atomic_load(&win_t1)) {
        g_collect_active = 0;
        g_collect_draw_active = 0;
        collect_scale_restore("recording ended");  // (safety net: the normal paths already restored)
        collect_draw_restore("recording ended");
        int n = atomic_load(&g_nslots);
        for (int i = 0; i < n && i < SLOTS; i++) if (g_slots[i].live) arm_timer(g_slots[i].timer, false);
        g_diag_ab = -1;  // (the feature back to its normal state)
        atomic_store(&g_state, 3);
        report_start();
    }
}

// ---------------------------------------------------------------- the report
static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}
// (nearest rank, on a sorted copy)
static double percentile(const uint64_t *v, int n, double p) {
    if (n <= 0) return 0;
    uint64_t *c = malloc(sizeof *c * (size_t)n);
    if (!c) return 0;
    memcpy(c, v, sizeof *c * (size_t)n);
    qsort(c, (size_t)n, sizeof *c, cmp_u64);
    int k = (int)(p / 100.0 * n + 0.999999) - 1;
    if (k < 0) k = 0;
    if (k >= n) k = n - 1;
    double r = (double)c[k];
    free(c);
    return r;
}

static FILE *g_out;
static void out(const char *fmt, ...);
#if defined(__ANDROID__) && !defined(DIAG_TESTING)
static void out_line(const char *s) { out("%s", s); }
#endif
static void out(const char *fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    LOG("[diag] %s\n", line);
    if (g_out) fprintf(g_out, "%s\n", line);
}

// a set of values, those whose flags match (mask / want; flags NULL: all), in ms: mean, p50, p95, p99, max
static void stat_line(const char *what, const uint64_t *v, int n, const uint8_t *flags, uint8_t mask, uint8_t want) {
    uint64_t *c = malloc(sizeof *c * (size_t)(n ? n : 1));
    if (!c) return;
    int k = 0;
    double sum = 0;
    for (int i = 0; i < n; i++)
        if (!flags || (flags[i] & mask) == want) c[k++] = v[i], sum += (double)v[i];
    if (!k) { out("%s: no frames", what); free(c); return; }
    out("%s: %d frames, mean %.2f, p50 %.2f, p95 %.2f, p99 %.2f, max %.2f ms", what, k, sum / k / 1e6, percentile(c, k, 50) / 1e6,
        percentile(c, k, 95) / 1e6, percentile(c, k, 99) / 1e6, percentile(c, k, 100) / 1e6);
    free(c);
}

typedef struct { char name[24]; uint64_t base, end; char build_id[48]; } Mod;
static Mod g_mods[1024];  // (an app process maps several hundred libraries: libmain.so came after the first 64)
static int g_nmods;
static int on_phdr(struct dl_phdr_info *info, size_t size, void *arg) {
    (void)size, (void)arg;
    if (g_nmods >= 1024) return 1;
    Mod *m = &g_mods[g_nmods];
    const char *nm = info->dlpi_name && *info->dlpi_name ? strrchr(info->dlpi_name, '/') : NULL;
    snprintf(m->name, sizeof m->name, "%s", nm ? nm + 1 : info->dlpi_name && *info->dlpi_name ? info->dlpi_name : "(main)");
    uint64_t lo = ~0ull, hi = 0;
    m->build_id[0] = 0;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type == PT_LOAD) {
            uint64_t a = info->dlpi_addr + ph->p_vaddr;
            if (a < lo) lo = a;
            if (a + ph->p_memsz > hi) hi = a + ph->p_memsz;
        } else if (ph->p_type == PT_NOTE) {
            const uint8_t *p = (const uint8_t *)(uintptr_t)(info->dlpi_addr + ph->p_vaddr), *e = p + ph->p_memsz;
            while (p + 12 <= e) {
                uint32_t nsz = *(const uint32_t *)p, dsz = *(const uint32_t *)(p + 4), type = *(const uint32_t *)(p + 8);
                const uint8_t *d = p + 12 + ((nsz + 3) & ~3u);
                if (d + dsz > e) break;
                if (type == 3 /* NT_GNU_BUILD_ID */ && nsz == 4 && !memcmp(p + 12, "GNU", 4)) {
                    for (uint32_t k = 0; k < dsz && k < 20; k++) sprintf(m->build_id + 2 * k, "%02x", d[k]);
                    break;
                }
                p = d + ((dsz + 3) & ~3u);
            }
        }
    }
    if (hi <= lo) return 0;
    m->base = info->dlpi_addr ? info->dlpi_addr : lo;
    m->end = hi;
    g_nmods++;
    return 0;
}
static const Mod *mod_of(uint64_t pc) {
    for (int i = 0; i < g_nmods; i++) if (pc >= g_mods[i].base && pc < g_mods[i].end) return &g_mods[i];
    return NULL;
}

// An address's name: f_<guest address> for game code, else module + offset (the symbol, when the module exports one)
static void name_of(uint64_t pc, char *buf, size_t n, bool with_offset) {
    uint64_t off = 0;
    const char *f = pc ? diag_function_name(pc, &off) : NULL;
    if (f) { snprintf(buf, n, "%s", f); return; }
    const Mod *m = mod_of(pc);
    Dl_info di;
    if (m && dladdr((void *)(uintptr_t)pc, &di) && di.dli_sname)
        snprintf(buf, n, "%s:%s", m->name, di.dli_sname);
    else if (m && with_offset)
        snprintf(buf, n, "%s+%#llx", m->name, (unsigned long long)(pc - m->base));
    else if (m)
        snprintf(buf, n, "%s+%#llx", m->name, (unsigned long long)((pc - m->base) & ~0x3Full));  // (64-byte buckets)
    else
        snprintf(buf, n, "?%#llx", (unsigned long long)pc);
}

typedef struct { char name[80]; uint32_t n, by_cat[DG_N]; } Ent;
static int cmp_ent(const void *a, const void *b) {
    const Ent *x = a, *y = b;
    return x->n < y->n ? 1 : x->n > y->n ? -1 : 0;
}
static int cmp_addr(const void *a, const void *b) {
    const uint64_t *x = a, *y = b;  // (address << 8 | category)
    return *x < *y ? -1 : *x > *y;
}
static void top_list(const char *what, const Slot *s, uint32_t n, bool lr) {
    int cap = 8192, ne = 0;
    Ent *e = calloc((size_t)cap, sizeof *e);
    uint64_t *v = malloc(sizeof *v * n);
    if (!e || !v) { free(e); free(v); return; }
    for (uint32_t i = 0; i < n; i++) v[i] = ((lr ? s->ring[i].lr : s->ring[i].pc) << 8) | (s->ring[i].cat < DG_N ? s->ring[i].cat : 0);
    qsort(v, n, sizeof *v, cmp_addr);  // (each address named once)
    static uint32_t mod_n[1024];
    uint32_t other = 0;
    memset(mod_n, 0, sizeof mod_n);
    char nm[80];
    int k = -1;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t a = v[i] >> 8;
        if (!lr) {
            const Mod *m = mod_of(a);
            if (m) mod_n[m - g_mods]++; else other++;
        }
        if (!i || a != v[i - 1] >> 8) {
            name_of(a, nm, sizeof nm, false);
            for (k = 0; k < ne && strcmp(e[k].name, nm); k++) {}
            if (k == ne) {
                if (ne == cap) { k = -1; continue; }
                snprintf(e[ne].name, sizeof e[ne].name, "%s", nm);
                ne++;
            }
        }
        if (k < 0) continue;
        e[k].n++;
        e[k].by_cat[v[i] & 0xFF]++;
    }
    free(v);
    qsort(e, (size_t)ne, sizeof *e, cmp_ent);
    if (!lr) {
        char line[512];
        int o = snprintf(line, sizeof line, "  by module:");
        for (int i = 0; i < g_nmods && o < (int)sizeof line - 40; i++)
            if (mod_n[i] * 200 >= n)
                o += snprintf(line + o, sizeof line - o, " %s %.1f%%", g_mods[i].name, 100.0 * mod_n[i] / n);
        if (other) snprintf(line + o, sizeof line - o, " other %.1f%%", 100.0 * other / n);
        out("%s", line);
    }
    out("  %s (%s):", what, lr ? "the caller's address in lr at the sample - one address, not a stack" : "where the thread was");
    for (int i = 0; i < ne && i < (lr ? 30 : 100); i++) {
        int bc = 0;
        for (int c = 1; c < DG_N; c++) if (e[i].by_cat[c] > e[i].by_cat[bc]) bc = c;
        out("    %5.2f%%  %-60s [%s]", 100.0 * e[i].n / n, e[i].name, cat_name[bc]);
    }
    free(e);
}

static const char *svc_name(int s) {
    switch (s) {
    case 0x0A: return "ExitThread";
    case 0x0B: return "SleepThread";
    case 0x18: return "WaitSynchronization";
    case 0x1A: return "ArbitrateLock";
    case 0x1C: return "WaitProcessWideKeyAtomic";
    case 0x21: return "SendSyncRequest";
    case 0x22: return "SendSyncRequestWithUserBuffer";
    case 0x34: return "WaitForAddress";
    case 0x43: return "ReplyAndReceive";
    default: return "?";
    }
}

static void thread_lines(DiagT *d, uint64_t t0, uint64_t t1, int frames) {
    uint64_t wall = t1 - t0, sum = 0;
    for (int c = 0; c < DG_N; c++) sum += d->cat_ns[c];
    char who[64];
    if (d->kid) snprintf(who, sizeof who, "t%llu (handle %#x, prio %d%s%s)", (unsigned long long)d->kid, d->handle, d->prio,
                         d->handle == 0x101 ? ", the main thread" : "", d->kid == g_presenting ? ", presenting" : "");
    else snprintf(who, sizeof who, "%s (host thread, tid %d)", d->name[0] ? d->name : "?", d->tid);
    char line[900];
    int o = snprintf(line, sizeof line, "thread %s:", who);
    for (int c = 0; c < DG_N && o < (int)sizeof line - 48; c++)
        if (d->cat_ns[c] * 1000 >= wall)
            o += snprintf(line + o, sizeof line - o, " %s %.1f%% (%.2f ms/frame)", cat_name[c], 100.0 * d->cat_ns[c] / wall,
                          frames ? d->cat_ns[c] / 1e6 / frames : 0);
    uint64_t un = wall > sum ? wall - sum : 0;
    snprintf(line + o, sizeof line - o, " | not attributed %.1f%%", 100.0 * un / wall);
    out("%s", line);
    if (d->last_wall > d->first_wall && d->last_cpu >= d->first_cpu)
        out("  its own CPU clock: %.1f%% of %.1f s busy (%.2f ms/frame); wall minus CPU minus the waits above = time it was "
            "runnable but not running (preemption, migration)",
            100.0 * (d->last_cpu - d->first_cpu) / (d->last_wall - d->first_wall), (d->last_wall - d->first_wall) / 1e9,
            frames ? (d->last_cpu - d->first_cpu) / 1e6 / frames * ((double)wall / (d->last_wall - d->first_wall)) : 0);
    if (d->cat_ns[DG_SVC_BLOCK]) {
        o = snprintf(line, sizeof line, "  blocking SVCs:");
        for (int pass = 0; pass < 6; pass++) {  // (the six longest)
            int best = -1;
            for (int s = 0; s < 128; s++)
                if (d->svc_ns[s] && (best < 0 || d->svc_ns[s] > d->svc_ns[best])) best = s;
            if (best < 0) break;
            o += snprintf(line + o, sizeof line - o, " %02x %s %.1f ms/frame (%u calls);", best, svc_name(best),
                          frames ? d->svc_ns[best] / 1e6 / frames : 0, d->svc_n[best]);
            d->svc_ns[best] = 0;
        }
        out("%s", line);
    }
    if (d->overflow) out("  (%d moves past the category stack's depth were not counted)", d->overflow);
}

static int cmp_busy(const void *a, const void *b) {
    const DiagT *x = *(DiagT *const *)a, *y = *(DiagT *const *)b;
    uint64_t bx = x->cat_ns[DG_RUN] + x->cat_ns[DG_SVC], by = y->cat_ns[DG_RUN] + y->cat_ns[DG_SVC];
    return bx < by ? 1 : bx > by ? -1 : 0;
}

// (the report) the real-frame table: times as stat_line does (us -> ns), counters per real frame, and the slowest 5%
// of gameplay real frames against the middle half - what grows when the frame rate drops
static void rf_report(void) {
    int n = 0;
    for (int i = 0; i < rf_nrows; i++) n += rf_rows[i].flags & 1;
    out("-- real frames (each a frame the game drew, generated ones aside; times from one to the next): %d in gameplay", n);
    if (!n) return;
    uint64_t *v = malloc(sizeof *v * (size_t)n);
    if (!v) return;
    const char *tn[4] = {"real frame time", "render thread CPU per real frame", "main thread CPU per real frame",
                         "GPU busy per real frame (timestamps)"};
    for (int f = 0; f < 4; f++) {
        int k = 0;
        for (int i = 0; i < rf_nrows; i++) {
            if (!(rf_rows[i].flags & 1)) continue;
            const RfRow *r = &rf_rows[i];
            uint32_t x = f == 0 ? r->dt_us : f == 1 ? r->rcpu_us : f == 2 ? r->mcpu_us : r->gpu_us;
            v[k++] = (uint64_t)x * 1000;
        }
        stat_line(tn[f], v, k, NULL, 0, 0);
    }
    if (!rf_ncounters) { out("per real frame counters: n/a (this backend gives none)"); free(v); return; }
    // the slowest 5% (frame time at or over the 95th percentile) against the middle half (25th-75th)
    int k = 0;
    for (int i = 0; i < rf_nrows; i++) if (rf_rows[i].flags & 1) v[k++] = rf_rows[i].dt_us;
    double p25 = percentile(v, k, 25), p75 = percentile(v, k, 75), p95 = percentile(v, k, 95);
    double all[RC_N + 4] = {0}, mid[RC_N + 4] = {0}, slow[RC_N + 4] = {0};
    int na = 0, nm = 0, ns = 0;
    for (int i = 0; i < rf_nrows; i++) {
        const RfRow *r = &rf_rows[i];
        if (!(r->flags & 1)) continue;
        double x[RC_N + 4] = {r->dt_us / 1e3, r->rcpu_us / 1e3, r->mcpu_us / 1e3, r->gpu_us / 1e3};
        for (int c = 0; c < RC_N; c++) x[4 + c] = r->c[c];
        bool m = r->dt_us >= p25 && r->dt_us <= p75, sl = r->dt_us >= p95;
        for (int c = 0; c < RC_N + 4; c++) { all[c] += x[c]; if (m) mid[c] += x[c]; if (sl) slow[c] += x[c]; }
        na++, nm += m, ns += sl;
    }
    out("per real frame, mean over all gameplay real frames / the middle half (frame time %.1f-%.1f ms) / the slowest 5%% "
        "(%.1f ms and over): %d / %d / %d frames", p25 / 1e3, p75 / 1e3, p95 / 1e3, na, nm, ns);
    static const char *const tname[4] = {"frame time ms", "render CPU ms", "main CPU ms", "GPU busy ms"};
    for (int c = 0; c < RC_N + 4; c++) {
        if (c >= 4 && c - 4 >= rf_ncounters) break;
        out("  %-26s %10.2f %10.2f %10.2f", c < 4 ? tname[c] : rc_name[c - 4], all[c] / na, nm ? mid[c] / nm : 0, ns ? slow[c] / ns : 0);
    }
    free(v);
}
// (the report's copy) the real-frame rows as a CSV beside it
static void rf_csv(const char *path) {
    FILE *f = rf_nrows ? fopen(path, "w") : NULL;
    if (!f) return;
    fprintf(f, "frame,window,t_ms,gameplay,ab_on,warmup,frame_us,render_cpu_us,main_cpu_us,gpu_busy_us");
    for (int c = 0; c < RC_N; c++) fprintf(f, ",%s", rc_name[c]);
    fprintf(f, "\n");
    for (int i = 0; i < rf_nrows; i++) {
        const RfRow *r = &rf_rows[i];
        fprintf(f, "%d,%u,%u,%d,%d,%d,%u,%u,%u,%u", i, r->win, r->t_ms, r->flags & 1, (r->flags >> 2) & 1,
                (r->flags >> 3) & 1, r->dt_us, r->rcpu_us,
                r->mcpu_us, r->gpu_us);
        for (int c = 0; c < RC_N; c++) {
            if (c < rf_ncounters) fprintf(f, ",%u", r->c[c]);
            else fprintf(f, ",na");
        }
        fprintf(f, "\n");
    }
    fclose(f);
    LOG("[diag] %d real frames -> %s\n", rf_nrows, path);
}


// (fase4/fase6/fase7) the collection's summary: one line per window from the tagged real frames
// (gameplay, warm-up left out), its hitch counts and worst frames, the [fase1-diag] counters' delta
// across the window, and the same text in one collection file beside the report, named as
// docs/logs/coletas-odin/ names them, ready to upload or share. The focused and scale sequences also
// pool each condition's two windows against their base; the scale pool adds a draws-adjusted GPU (see
// below). Nothing is sent anywhere.
static char g_collect_file[1200];
static double collect_pct(const uint32_t *v, int n, double p) {
    if (n <= 0) return 0;
    uint64_t *c = malloc(sizeof *c * (size_t)n);
    if (!c) return 0;
    for (int i = 0; i < n; i++) c[i] = v[i];
    double r = percentile(c, n, p);
    free(c);
    return r;
}
static void collect_report(const char *ctx) {
    if (!g_collect_done_win && !g_collect_gate[0]) return;
    char *text = NULL;
    size_t text_n = 0;
    FILE *m = open_memstream(&text, &text_n);
    if (!m) return;
    time_t tnow = time(NULL);
    struct tm tm;
    localtime_r(&tnow, &tm);
    const char *ver = "";
#if defined(__ANDROID__) && !defined(DIAG_TESTING)
    { extern const char *launcher_app_version(void) __attribute__((weak));
      if (launcher_app_version) ver = launcher_app_version(); }
#endif
    fprintf(m, "===== %s collection (%s): %d of %d windows%s\n",
            g_collect_mode == COLLECT_FOCUS   ? "focused A/B"
            : g_collect_mode == COLLECT_SCALE ? "scale (shadows + resolution)"
            : g_collect_mode == COLLECT_DRAW  ? "draw cost (fixed camera)"
                                              : "automatic A/B",
            g_collect_mode == COLLECT_FOCUS   ? "fase6-odin-60"
            : g_collect_mode == COLLECT_SCALE ? "fase7-odin-60"
            : g_collect_mode == COLLECT_DRAW  ? "fase8-odin-60"
                                              : "fase4-odin-60",
            g_collect_done_win, collect_nwin(), g_collect_partial ? ", stopped early" : "");
    fprintf(m, "when: %04d-%02d-%02d %02d:%02d local | app %s | gate: %s\n", tm.tm_year + 1900, tm.tm_mon + 1,
            tm.tm_mday, tm.tm_hour, tm.tm_min, ver[0] ? ver : "?", g_collect_gate[0] ? g_collect_gate : "n/a");
    fprintf(m, "run: %s\n", ctx);
    if (g_collect_mode == COLLECT_FOCUS)
        fprintf(m, "windows: 30 s each (first 2 s warm-up, left out), off / narrowbar / storedc / "
                   "narrowbar+storedc, then the same four in reverse order; the other listed flags forced off, "
                   "env A/B ignored; shadows manual only; no defaults changed\n");
    else if (g_collect_mode == COLLECT_SCALE) {
        fprintf(m, "windows: 15 s each (first 2 s warm-up, left out - the reallocation hitch lands there), "
                   "base (shadow 100, res 100%% of Match) / shadow 75 / shadow 50 / res 90%% / res 80%% / "
                   "res 70%%, then the same six in reverse order; camera held still; every listed flag forced "
                   "off, env A/B ignored; no defaults changed\n");
        if (g_scale_note[0]) fprintf(m, "%s\n", g_scale_note);
    } else if (g_collect_mode == COLLECT_DRAW)
        fprintf(m, "windows: 15 s each (first 2 s warm-up, left out), base / descprobe / cbdedupe / bind1 / "
                   "effects off / all three / inputatt / inputatt+narrowbar, then the same eight in reverse order; camera held still; the older "
                   "listed flags forced off, env A/B ignored; Video > Effects restored at the end, never saved; "
                   "no defaults changed. The cpu_*_us counters are the render thread's time by category, "
                   "clocked only while this collection records - their shares compare, their sum overstates "
                   "the CPU render mean by the clock reads themselves\n");
    else
        fprintf(m, "windows: baseline 30 s, A/B/A 15 s per flag (first 2 s warm-up, left out), baseline 30 s; "
                   "listed flags forced off outside their B window, env A/B ignored; shadows manual only\n");
    uint32_t *dt = malloc(sizeof *dt * (size_t)(rf_nrows ? rf_nrows : 1));
    uint32_t *gpu = malloc(sizeof *gpu * (size_t)(rf_nrows ? rf_nrows : 1));
    uint32_t *rc = malloc(sizeof *rc * (size_t)(rf_nrows ? rf_nrows : 1));
    uint32_t *mc = malloc(sizeof *mc * (size_t)(rf_nrows ? rf_nrows : 1));
    int *idx = malloc(sizeof *idx * (size_t)(rf_nrows ? rf_nrows : 1));
    for (int w = 0; w < g_collect_done_win; w++) {
        char label[64];
        collect_win_label(w, label, sizeof label);
        int n = 0;
        double sum_dt = 0, sum_gpu = 0, sum_rc = 0, sum_mc = 0, ctr[RC_N] = {0};
        for (int i = 0; i < rf_nrows; i++) {
            const RfRow *r = &rf_rows[i];
            if (r->win != w || !(r->flags & 1) || (r->flags & 8)) continue;
            dt[n] = r->dt_us, gpu[n] = r->gpu_us, rc[n] = r->rcpu_us, mc[n] = r->mcpu_us, idx[n] = i, n++;
            sum_dt += r->dt_us, sum_gpu += r->gpu_us, sum_rc += r->rcpu_us, sum_mc += r->mcpu_us;
            for (int c = 0; c < RC_N; c++) ctr[c] += r->c[c];
        }
        if (!n) { fprintf(m, "[collect] %2d/%d %-18s no gameplay frames\n", w + 1, collect_nwin(), label); continue; }
        // 1% low: the slowest 1% of real frames, as the fps their mean interval makes
        double p99 = collect_pct(dt, n, 99), slow_sum = 0;
        int slow_n = 0;
        for (int i = 0; i < n; i++) if (dt[i] >= p99) slow_sum += dt[i], slow_n++;
        fprintf(m, "[collect] %2d/%d %-18s %5d frames | %.2f real/s, 1%% low %.1f | GPU mean %.2f p50 %.2f ms | "
                   "CPU main mean %.2f p95 %.2f, render mean %.2f p95 %.2f ms\n",
                w + 1, collect_nwin(), label, n, sum_dt > 0 ? n * 1e6 / sum_dt : 0,
                slow_n && slow_sum > 0 ? slow_n * 1e6 / slow_sum : 0, sum_gpu / n / 1e3,
                collect_pct(gpu, n, 50) / 1e3, sum_mc / n / 1e3, collect_pct(mc, n, 95) / 1e3, sum_rc / n / 1e3,
                collect_pct(rc, n, 95) / 1e3);
        fprintf(m, "           per frame: draws %.0f passes %.0f pipe_binds %.0f set_binds %.0f (offsets %.0f) "
                   "flushes %.1f dispatches %.0f submit %.2f ms gpu_wait %.2f ms feedback_copies %.2f "
                   "guest_reused %.0f KB uploads %.0f KB (cb %.0f vertex %.0f index %.0f gmem %.0f cbwin %.0f "
                   "texture %.0f other %.0f)\n",
                ctr[RC_DRAWS] / n, ctr[RC_PASSES] / n, ctr[RC_PIPE] / n, ctr[RC_SETS] / n, ctr[RC_OFFS] / n,
                ctr[RC_FLUSHES] / n, ctr[RC_DISPATCH] / n, ctr[RC_SUBMIT_NS] / n / 1e3, ctr[RC_WAIT_NS] / n / 1e3,
                ctr[RC_FBCOPY] / n, ctr[RC_REUSED] / n,
                (ctr[RC_UP] + ctr[RC_UP + 1] + ctr[RC_UP + 2] + ctr[RC_UP + 3] + ctr[RC_UP + 4] + ctr[RC_UP + 5] +
                 ctr[RC_UP + 6]) / n,
                ctr[RC_UP] / n, ctr[RC_UP + 1] / n, ctr[RC_UP + 2] / n, ctr[RC_UP + 3] / n, ctr[RC_UP + 4] / n,
                ctr[RC_UP + 5] / n, ctr[RC_UP + 6] / n);
        {   // (fase6) what dragged the 1% low: hitch counts and the worst frames, with the counters that
            // separate a GPU-heavy scene from a CPU/wait stall; t+ is from the recording start (CSV t_ms)
            int over33 = 0, over50 = 0, worst[5] = {-1, -1, -1, -1, -1};
            for (int i = 0; i < n; i++) {
                over33 += dt[i] > 33333, over50 += dt[i] > 50000;
                for (int k = 0; k < 5; k++)
                    if (worst[k] < 0 || dt[i] > dt[worst[k]]) {
                        for (int j = 4; j > k; j--) worst[j] = worst[j - 1];
                        worst[k] = i;
                        break;
                    }
            }
            fprintf(m, "           hitches: frame dt p95 %.1f p99 %.1f max %.1f ms; >33.3 ms %d, >50 ms %d; worst:",
                    collect_pct(dt, n, 95) / 1e3, collect_pct(dt, n, 99) / 1e3, collect_pct(dt, n, 100) / 1e3,
                    over33, over50);
            for (int k = 0; k < 5 && worst[k] >= 0; k++) {
                const RfRow *r = &rf_rows[idx[worst[k]]];
                double uploads = 0;
                for (int c = 0; c < 7; c++) uploads += r->c[RC_UP + c];
                fprintf(m, " [t+%.1fs dt %.1f gpu %.1f main %.1f render %.1f draws %u passes %u wait %.1f "
                           "uploads %.0fKB]",
                        r->t_ms / 1e3, r->dt_us / 1e3, r->gpu_us / 1e3, r->mcpu_us / 1e3, r->rcpu_us / 1e3,
                        r->c[RC_DRAWS], r->c[RC_PASSES], r->c[RC_WAIT_NS] / 1e3, uploads);
            }
            fprintf(m, "\n");
        }
        if (g_collect_snap_ok) {
            fprintf(m, "           [fase1-diag] delta:");
            for (int c = 0; c < F1_N; c++) {
                uint64_t d = g_collect_snap[w + 1][c] >= g_collect_snap[w][c]
                                 ? g_collect_snap[w + 1][c] - g_collect_snap[w][c] : 0;
                if (d) fprintf(m, " %s=%llu", f1_name[c], (unsigned long long)d);
            }
            uint64_t fb = g_collect_snap[w + 1][F1_N] >= g_collect_snap[w][F1_N]
                              ? g_collect_snap[w + 1][F1_N] - g_collect_snap[w][F1_N] : 0;
            uint64_t fbd = g_collect_snap[w + 1][F1_N + 1] >= g_collect_snap[w][F1_N + 1]
                               ? g_collect_snap[w + 1][F1_N + 1] - g_collect_snap[w][F1_N + 1] : 0;
            fprintf(m, " fb_large=%llu/%llu\n", (unsigned long long)fb, (unsigned long long)fbd);
        }
    }
    if (g_collect_mode == COLLECT_FOCUS) {  // each condition pooled over its two windows, delta against off
        double off_gpu = 0, off_fps = 0, off_low = 0;
        for (int mask = 0; mask < 4; mask++) {
            char label[64];
            collect_condition_label(mask, label, sizeof label);
            int n = 0;
            double sum_dt = 0, sum_gpu = 0, sum_rc = 0, sum_mc = 0, sum_draws = 0, sum_passes = 0;
            for (int i = 0; i < rf_nrows; i++) {
                const RfRow *r = &rf_rows[i];
                if (r->win >= g_collect_done_win || r->win >= COLLECT_FOCUS_NWIN ||
                    collect_focus_mask[r->win] != mask || !(r->flags & 1) || (r->flags & 8))
                    continue;
                dt[n] = r->dt_us, gpu[n] = r->gpu_us, n++;
                sum_dt += r->dt_us, sum_gpu += r->gpu_us, sum_rc += r->rcpu_us, sum_mc += r->mcpu_us;
                sum_draws += r->c[RC_DRAWS], sum_passes += r->c[RC_PASSES];
            }
            if (!n) {
                fprintf(m, "[collect] condition %-18s no gameplay frames\n", label);
                continue;
            }
            double p99 = collect_pct(dt, n, 99), slow_sum = 0;
            int slow_n = 0;
            for (int i = 0; i < n; i++) if (dt[i] >= p99) slow_sum += dt[i], slow_n++;
            double fps = sum_dt > 0 ? n * 1e6 / sum_dt : 0;
            double low = slow_n && slow_sum > 0 ? slow_n * 1e6 / slow_sum : 0;
            double gpu_mean = sum_gpu / n / 1e3;
            if (!mask) off_gpu = gpu_mean, off_fps = fps, off_low = low;
            fprintf(m, "[collect] condition %-18s %5d frames | %.2f real/s (%+.2f), 1%% low %.1f (%+.1f) | "
                       "GPU mean %.2f (%+.2f) p50 %.2f ms | CPU main %.2f render %.2f ms | draws %.0f passes %.0f\n",
                    label, n, fps, fps - off_fps, low, low - off_low, gpu_mean, gpu_mean - off_gpu,
                    collect_pct(gpu, n, 50) / 1e3, sum_mc / n / 1e3, sum_rc / n / 1e3, sum_draws / n,
                    sum_passes / n);
        }
    }
    if (g_collect_mode == COLLECT_SCALE || g_collect_mode == COLLECT_DRAW) {
        // Each condition pooled over its two windows, delta against base. Beside the raw GPU mean, a
        // draws-adjusted one: the camera is still, but the scene still breathes (animation, particles,
        // the game's own dynamic sizes), so a condition whose windows happened to draw more would look
        // slower for nothing - the amaral.34 lesson. The slope (ms per 1000 draws) comes from this
        // collection's own frames, demeaned within each condition (a fixed-effects regression: only
        // variation inside a condition identifies the slope, so the conditions' own GPU differences
        // cannot bend it), and each condition is then priced at the base condition's mean draws:
        // adjusted = mean_gpu - slope * (mean_draws - base_draws) / 1000. Limits: it assumes one linear
        // draws term for every condition and that draws proxy the scene's weight; passes, vertices and
        // overdraw are not in it, and with the camera truly still the draws spread may be too narrow to
        // identify a slope at all - then the adjusted column repeats the raw one and says so.
        typedef struct { int n, over33, over50; double dt, gpu, draws, passes, mc, rc; } ScaleAgg;
        ScaleAgg agg[COLLECT_SCALE_NCOND > COLLECT_DRAW_NCOND ? COLLECT_SCALE_NCOND : COLLECT_DRAW_NCOND];
        memset(agg, 0, sizeof agg);
        for (int i = 0; i < rf_nrows; i++) {
            const RfRow *r = &rf_rows[i];
            if (r->win >= g_collect_done_win || r->win >= collect_nwin() || !(r->flags & 1) || (r->flags & 8))
                continue;
            int ci = g_collect_mode == COLLECT_DRAW ? collect_draw_cond_of_win(r->win) : collect_scale_cond_of_win(r->win);
            if (ci < 0 || ci >= (int)(sizeof agg / sizeof agg[0])) continue;  // (fase12: stale rows of a longer sequence)
            ScaleAgg *a = &agg[ci];
            a->n++, a->dt += r->dt_us, a->gpu += r->gpu_us, a->draws += r->c[RC_DRAWS];
            a->passes += r->c[RC_PASSES], a->mc += r->mcpu_us, a->rc += r->rcpu_us;
            a->over33 += r->dt_us > 33333, a->over50 += r->dt_us > 50000;
        }
        double sxy = 0, sxx = 0;  // (gpu ms against draws in thousands, demeaned within each condition)
        for (int i = 0; i < rf_nrows; i++) {
            const RfRow *r = &rf_rows[i];
            if (r->win >= g_collect_done_win || r->win >= collect_nwin() || !(r->flags & 1) || (r->flags & 8))
                continue;
            const ScaleAgg *a = &agg[g_collect_mode == COLLECT_DRAW ? collect_draw_cond_of_win(r->win) : collect_scale_cond_of_win(r->win)];
            if (!a->n) continue;
            double dx = r->c[RC_DRAWS] / 1e3 - a->draws / a->n / 1e3;
            double dy = r->gpu_us / 1e3 - a->gpu / a->n / 1e3;
            sxy += dx * dy, sxx += dx * dx;
        }
        double slope = sxx > 1e-6 ? sxy / sxx : -1;
        bool slope_ok = slope >= 0 && slope <= 20;  // (outside that, noise, not a price per draw)
        double base_draws = agg[0].n ? agg[0].draws / agg[0].n : 0;
        if (slope_ok)
            fprintf(m, "[collect] GPU adjusted: priced at the base condition's %.0f draws/frame with this "
                       "collection's own within-condition slope %.2f ms per 1000 draws (see the method's "
                       "limits in docs/logs/fase7-odin-60.md)\n", base_draws, slope);
        else
            fprintf(m, "[collect] GPU adjusted: slope not identified in this collection (draws too steady "
                       "or slope %.2f ms per 1000 draws implausible); adjusted repeats the raw mean\n", slope);
        double base_gpu = 0, base_adj = 0, base_fps = 0, base_low = 0;
        for (int c = 0; c < (g_collect_mode == COLLECT_DRAW ? COLLECT_DRAW_NCOND : COLLECT_SCALE_NCOND); c++) {
            const char *label = g_collect_mode == COLLECT_DRAW ? collect_draw_cond[c].label
                                                               : collect_scale_cond[c].label;
            const ScaleAgg *a = &agg[c];
            if (!a->n) {
                fprintf(m, "[collect] condition %-18s no gameplay frames\n", label);
                continue;
            }
            int n = 0;
            for (int i = 0; i < rf_nrows; i++) {
                const RfRow *r = &rf_rows[i];
                if (r->win >= g_collect_done_win || r->win >= collect_nwin() ||
                    (g_collect_mode == COLLECT_DRAW ? collect_draw_cond_of_win(r->win) : collect_scale_cond_of_win(r->win)) != c || !(r->flags & 1) || (r->flags & 8))
                    continue;
                dt[n] = r->dt_us, gpu[n] = r->gpu_us, n++;
            }
            double p99 = collect_pct(dt, n, 99), slow_sum = 0;
            int slow_n = 0;
            for (int i = 0; i < n; i++) if (dt[i] >= p99) slow_sum += dt[i], slow_n++;
            double fps = a->dt > 0 ? a->n * 1e6 / a->dt : 0;
            double low = slow_n && slow_sum > 0 ? slow_n * 1e6 / slow_sum : 0;
            double gpu_mean = a->gpu / a->n / 1e3;
            double draws_mean = a->draws / a->n;
            double adj = slope_ok ? gpu_mean - slope * (draws_mean - base_draws) / 1e3 : gpu_mean;
            if (!c) base_gpu = gpu_mean, base_adj = adj, base_fps = fps, base_low = low;
            fprintf(m, "[collect] condition %-18s %5d frames | %.2f real/s (%+.2f), 1%% low %.1f (%+.1f) | "
                       "GPU mean %.2f (%+.2f) adjusted %.2f (%+.2f) p50 %.2f ms | CPU main %.2f render %.2f ms | "
                       "draws %.0f passes %.0f | hitches >33.3 ms %d, >50 ms %d\n",
                    label, a->n, fps, fps - base_fps, low, low - base_low, gpu_mean, gpu_mean - base_gpu, adj,
                    adj - base_adj, collect_pct(gpu, n, 50) / 1e3, a->mc / a->n / 1e3, a->rc / a->n / 1e3,
                    draws_mean, a->passes / a->n, a->over33, a->over50);
        }
    }
    free(dt), free(gpu), free(rc), free(mc), free(idx);
    fclose(m);
    // into the log/report, line by line, and into the one collection file
    for (char *line = text, *nl; line && *line; line = nl ? nl + 1 : NULL) {
        nl = strchr(line, '\n');
        if (nl) *nl = 0;
        out("%s", line);
    }
    const char *path = diag_report_path();
    g_collect_file[0] = 0;
    if (path && text) {
        const char *slash = strrchr(path, '/');
        int dir = slash ? (int)(slash - path) : 0;
        char vtag[48] = "app";
        const char *am = strstr(ver, "amaral.");
        if (am) snprintf(vtag, sizeof vtag, "amaral%s", am + 7);
        else if (ver[0]) {
            snprintf(vtag, sizeof vtag, "%s", ver);
            for (char *q = vtag; *q; q++) if (*q == '/' || *q == ' ') *q = '-';
        }
        snprintf(g_collect_file, sizeof g_collect_file, "%.*s/%04d-%02d-%02d_%02d%02d_%s_coleta-%s.txt", dir, path,
                 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, vtag,
                 g_collect_mode == COLLECT_FOCUS   ? "focada"
                 : g_collect_mode == COLLECT_SCALE ? "escala"
                 : g_collect_mode == COLLECT_DRAW  ? "draws"
                                                   : "ab");
        FILE *f = fopen(g_collect_file, "w");
        if (f) {
            // (the memstream text had its newlines cut above for out(): write it back line by line)
            for (char *line = text; line < text + text_n;) {
                size_t len = strlen(line);
                fwrite(line, 1, len, f);
                fputc('\n', f);
                line += len + 1;
            }
            fclose(f);
            LOG("[collect] collection file: %s\n", g_collect_file);
        } else g_collect_file[0] = 0;
    }
    free(text);
}

static void *report_main(void *arg) {
    (void)arg;
    struct timespec ts = {0, 300000000};
    nanosleep(&ts, NULL);  // (the threads' last moves)
    uint64_t t0 = atomic_load(&win_t0), t1 = atomic_load(&win_t1);
    uint32_t ses = atomic_load(&g_session);
    const char *path = diag_report_path();
    g_out = path ? fopen(path, "w") : NULL;
    g_nmods = 0;
    dl_iterate_phdr(on_phdr, NULL);
    int frames = f_n, game = f_n - f_nmenu;
    out("===== performance diagnosis: %.0f s, %d presents (%d in gameplay, %d in menus or events)", (t1 - t0) / 1e9, frames, game,
        f_nmenu);
    {   // what it ran with, and one line to compare runs by (drivers: docs/DESEMPENHO-DIAG.md)
        char ctx[768] = "n/a";
#if defined(__ANDROID__) && !defined(DIAG_TESTING)
        extern void vk_diag_context(char *buf, size_t n);
        vk_diag_context(ctx, sizeof ctx);
#endif
        out("run: %s", ctx);
        collect_report(ctx);
#if defined(__ANDROID__) && !defined(DIAG_TESTING)
        {   // (vulkan/exec.c: programs and pipelines made in play, the draws that waited for them, the warm-up)
            extern void vk_warm_summary(char *out, size_t n);
            char pw[400];
            vk_warm_summary(pw, sizeof pw);
            out("pipelines: %s", pw);
        }
        {   // (vulkan/device.c: the driver file, the system, the effective paths and caches - the driver's evidence)
            extern void vk_diag_details(char *buf, size_t n);
            char d[1400];
            vk_diag_details(d, sizeof d);
            out("details: %s", d);
        }
        {   // (vulkan/exec.c: the heaviest and the lightest 2 s windows, pass kind by pass kind)
            extern void vk_passprof_report(void (*emit)(const char *line));
            vk_passprof_report(out_line);
        }
#endif
        double gpu = 0;
        for (int i = 0; i < f_n; i++) if (f_flags[i] & 1) gpu += f_gpu[i] / 1e6;
        double p50 = 0, p95 = 0, p99 = 0;
        if (f_nshown) {
            uint64_t *c = malloc(sizeof *c * (size_t)f_nshown);
            if (c) {
                memcpy(c, f_shown, sizeof *c * (size_t)f_nshown);
                qsort(c, (size_t)f_nshown, sizeof *c, cmp_u64);
                p50 = c[f_nshown / 2] / 1e6, p95 = c[(size_t)(f_nshown * 0.95)] / 1e6, p99 = c[(size_t)(f_nshown * 0.99)] / 1e6;
                free(c);
            }
        }
        char cl[160] = "n/a";
        if (cl_samples && cl_n) {
            int o = 0;
            for (int i = 0; i < cl_n && o < (int)sizeof cl - 16; i++)
                o += snprintf(cl + o, sizeof cl - (size_t)o, "%s%llu", i ? "/" : "", (unsigned long long)(cl_sum[i] / (uint64_t)cl_samples));
        }
        out("summary: %.2f real frames a second | screen p50 %.2f p95 %.2f p99 %.2f ms | GPU %.2f ms per real frame | "
            "GPU %llu MHz | CPU clusters %s MHz | SoC %.0f-%.0f C",
            rf_ns ? rf_n * 1e9 / rf_ns : 0.0, p50, p95, p99, rf_n ? gpu / (double)rf_n : 0.0,
            (unsigned long long)(gpu_mhz_n ? gpu_mhz_sum / (uint64_t)gpu_mhz_n : 0), cl,
            temp_max > -1e8f ? temp_min : 0.0f, temp_max > -1e8f ? temp_max : 0.0f);
    }
    rf_report();
    out("-- frames (the time between two vkQueuePresentKHR on the render thread)");
    stat_line("present interval, gameplay", f_interval, f_n, f_flags, 1, 1);
    stat_line("  of which with the sampler on", f_interval, f_n, f_flags, 3, 3);
    stat_line("  of which with the sampler off", f_interval, f_n, f_flags, 3, 1);
    if (f_nshown)  // (the compositor's own times - VK_GOOGLE_display_timing - the cadence the screen really had)
        stat_line("interval between images as the screen showed them", f_shown, f_nshown, NULL, 0, 0);
    stat_line("acquire (vkAcquireNextImageKHR), gameplay", f_acquire, f_n, f_flags, 1, 1);
    stat_line("present call (vkQueuePresentKHR), gameplay", f_present, f_n, f_flags, 1, 1);
    if (g_ab_want) {
        static const char *ab_name[] = {"early depth tests, Video > Early depth test", "the game's busiest threads in the ADPF session",
                                        "the queue thread, Video > Queue thread", "the texture checks' helper thread",
                                        "the attachment feedback loop announced, no in-place pass breaks (LARECOMP_COMPARE=fbloop)",
                                        "the frame's first submission after 150 draws (LARECOMP_COMPARE=firstpart)"};
        out("-- A/B: %s (on / off, alternating every 10 s; gameplay frames)",
            g_diag_ab_what >= 0 && g_diag_ab_what <= 5 ? ab_name[g_diag_ab_what] : "?");
        out("(the first 10 s left out of both sides)");
        if (g_diag_ab_what == 2)
            out("the queue thread ran in %llu of the ON side's %llu real frames%s", (unsigned long long)ab_on_active,
                (unsigned long long)ab_on_frames, ab_on_frames && ab_on_active * 2 < ab_on_frames
                ? " - frame generation on? it keeps the queue thread off in play: this comparison doesn't test it" : "");
        for (int a = 1; a >= 0; a--)
            if (ab_ns[a]) out("real frames a second with it %s: %.2f (%llu in %.1f s)", a ? "ON " : "OFF", ab_real[a] * 1e9 / ab_ns[a],
                              (unsigned long long)ab_real[a], ab_ns[a] / 1e9);
        if (f_nshown) {
            stat_line("interval as the screen showed it, ON ", f_shown, f_nshown, f_shown_flags, 13, 5);
            stat_line("interval as the screen showed it, OFF", f_shown, f_nshown, f_shown_flags, 13, 1);
        }
        stat_line("present interval, ON ", f_interval, f_n, f_flags, 13, 5);
        stat_line("present interval, OFF", f_interval, f_n, f_flags, 13, 1);
        stat_line("render thread CPU per interval, ON ", f_rcpu, f_n, f_flags, 13, 5);
        stat_line("render thread CPU per interval, OFF", f_rcpu, f_n, f_flags, 13, 1);
        stat_line("main thread CPU per interval, ON ", f_mcpu, f_n, f_flags, 13, 5);
        stat_line("main thread CPU per interval, OFF", f_mcpu, f_n, f_flags, 13, 1);
        stat_line("GPU busy per interval (use the mean), ON ", f_gpu, f_n, f_flags, 13, 5);
        stat_line("GPU busy per interval (use the mean), OFF", f_gpu, f_n, f_flags, 13, 1);
        for (int s = 1; s >= 0; s--) {
            if (!ab_cl_samples[s] || !cl_n) continue;
            char line[256];
            int o = snprintf(line, sizeof line, "CPU clusters mean MHz with it %s:", s ? "ON " : "OFF");
            for (int i = 0; i < cl_n; i++)
                o += snprintf(line + o, sizeof line - o, " [%d] %llu", i, (unsigned long long)(ab_cl_sum[s][i] / (uint64_t)ab_cl_samples[s]));
            out("%s", line);
        }
    }
    out("-- GPU (timestamps at each submission's start and end, idle excluded)");
    // (the busy time arrives in batches, as submissions' timestamps are read back: the mean is the GPU's time per frame,
    // the percentiles are those of the batches)
    stat_line("GPU busy per present interval, gameplay (use the mean)", f_gpu, f_n, f_flags, 1, 1);
#ifdef __ANDROID__
    {   // (whether that time is whole: the submissions read in the window and those that added nothing)
        extern void diag_gpu_ts_health(uint64_t *, uint64_t *, uint64_t *, uint64_t *, uint64_t *, uint64_t *);
        uint64_t h[6];
        diag_gpu_ts_health(&h[0], &h[1], &h[2], &h[3], &h[4], &h[5]);
        out("GPU timestamps read in the window: %llu counted, %llu inside an earlier one's span (%.1f ms of their own), %llu "
            "not ready, %llu end before start, %llu never read",
            (unsigned long long)(h[0] - g_ts0[0]), (unsigned long long)(h[2] - g_ts0[2]), (h[3] - g_ts0[3]) / 1e6,
            (unsigned long long)(h[1] - g_ts0[1]), (unsigned long long)(h[4] - g_ts0[4]), (unsigned long long)(h[5] - g_ts0[5]));
#ifndef DIAG_TESTING
        {   // (vulkan/exec.c cq_resolve: the ends left out as further ahead than the host's time allows - Amaral.9;
            // since the start of the run, and the texture checks the "tex check" helper took - jobs, found differing)
            extern uint64_t vk_gpu_ts_bogus(void), vk_gpu_ts_stale(void), vk_rt_view_fallbacks(void);
            extern void vk_tex_check_stats(uint64_t *jobs, uint64_t *hits);
            uint64_t j, hh;
            vk_tex_check_stats(&j, &hh);
            out("GPU timestamps left out as ahead of the host's time (since the start): %llu, last ends left behind as "
                "stale: %llu; texture checks on the helper thread: %llu, %llu found differing; views of format-listed "
                "render targets in another format (given their own: a possible wrong colour): %llu",
                (unsigned long long)vk_gpu_ts_bogus(), (unsigned long long)vk_gpu_ts_stale(), (unsigned long long)j,
                (unsigned long long)hh, (unsigned long long)vk_rt_view_fallbacks());
        }
#endif
    }
#endif
    stat_line("final composition (the game image into the window + the menus / overlay)", f_comp, f_ncomp, NULL, 0, 0);
    out("-- device (every 2 s)");
    if (cl_samples && cl_n) {
        char line[512];
        int o = snprintf(line, sizeof line, "CPU clusters MHz (min / mean / max):");
        for (int i = 0; i < cl_n; i++)
            o += snprintf(line + o, sizeof line - o, " [%d] %u / %llu / %u", i, cl_min[i],
                          (unsigned long long)(cl_sum[i] / (uint64_t)cl_samples), cl_max[i]);
        out("%s", line);
    } else out("CPU clusters: n/a");
    if (gpu_mhz_n) out("GPU clock MHz (min / mean / max): %u / %llu / %u", gpu_mhz_min,
                       (unsigned long long)(gpu_mhz_sum / (uint64_t)gpu_mhz_n), gpu_mhz_max);
    else out("GPU clock: n/a (not readable by the app on this kernel)");
    if (temp_max > -1e8f) out("SoC temperature %.0f-%.0f C", temp_min, temp_max); else out("SoC temperature: n/a");
    if (tl_n) {
        out("-- timeline (every 2 s: real / presented frames a second, the screen's p50 / p95 / p99 ms, per real frame GPU / "
            "CPU main / CPU render ms, GPU MHz, CPU clusters MHz, SoC C)");
        for (int i = 0; i < tl_n; i++)
            out("t+%3.0fs %5.1f %5.1f | %5.1f %5.1f %5.1f | %5.2f %5.2f %5.2f | %4u | %u/%u/%u | %.0f", tl[i].t, tl[i].real,
                tl[i].shown, tl[i].p50, tl[i].p95, tl[i].p99, tl[i].gpu, tl[i].mcpu, tl[i].rcpu, tl[i].gpu_mhz, tl[i].cl[0],
                tl[i].cl[1], tl[i].cl[2], tl[i].temp);
    }
    if (thermal_max >= 0) out("Android thermal status (max): %d", thermal_max); else out("Android thermal status: n/a");
    if (headroom_min < 1e8f) out("thermal headroom (min): %.2f", headroom_min); else out("thermal headroom: n/a");
    out("-- threads (wall time in exclusive categories; the busiest first)");
    DiagT *list[256];
    int nl = 0;
    pthread_mutex_lock(&g_threads_lock);
    for (DiagT *d = g_threads; d && nl < 256; d = d->next) {
        if (d->session != ses || !d->last) continue;
        if (d->last < t1) {  // (its open interval up to the window's end)
            uint64_t a = d->last > t0 ? d->last : t0;
            int top = d->depth ? d->cat[d->depth - 1] : d->base;
            if (t1 > a) {
                d->cat_ns[top] += t1 - a;
                if (top == DG_SVC_BLOCK) d->svc_ns[d->sub[d->depth - 1] & 127] += t1 - a;
            }
        }
        list[nl++] = d;
    }
    pthread_mutex_unlock(&g_threads_lock);
    qsort(list, (size_t)nl, sizeof *list, cmp_busy);
    uint64_t pres = g_presenting;
    DiagT *main_t = NULL, *pres_t = NULL;
    for (int i = 0; i < nl; i++) {
        if (list[i]->handle == 0x101) main_t = list[i];
        if (list[i]->kid && list[i]->kid == pres) pres_t = list[i];
    }
    if (main_t && pres_t)
        out("the presenting thread is %s the main thread (t%llu, t%llu)", main_t == pres_t ? "" : "NOT", (unsigned long long)pres_t->kid,
            (unsigned long long)main_t->kid);
    uint64_t moves = 0;
    for (int i = 0; i < nl; i++) {
        moves += list[i]->moves;
        bool key = list[i] == main_t || list[i] == pres_t || !strcmp(list[i]->name, "render");
        if (i < 12 || key) thread_lines(list[i], t0, t1, frames);
    }
    out("(%d threads seen; %llu category moves, ~%.0f ms of the hooks' own time across all threads)", nl, (unsigned long long)moves,
        moves * g_move_cost_ns / 1e6);
    out("-- samples (asked for every 1 ms of the thread's own CPU time, delivered at the kernel's tick; in the 5 s blocks "
        "with the sampler on)");
    int ns = atomic_load(&g_nslots);
    for (int i = 0; i < ns && i < SLOTS; i++) {
        Slot *s = &g_slots[i];
        if (!s->live || !s->d) continue;
        uint32_t n = atomic_load(&s->n);
        if (n > RING) n = RING;
        DiagT *d = s->d;
        char who[48];
        if (d->kid) snprintf(who, sizeof who, "t%llu", (unsigned long long)d->kid);
        else snprintf(who, sizeof who, "%s", d->name);
        uint64_t hns = atomic_load(&s->handler_ns);
        uint32_t taken = atomic_load(&s->n);
        out("%s: %u samples kept, %u lost (ring full), %u on the wrong thread (dropped); the handler took %.1f us each, %.1f ms "
            "in all (the frame times with the sampler on and off above show its whole cost)", who, n, atomic_load(&s->lost),
            atomic_load(&s->wrong), taken ? hns / 1e3 / taken : 0, hns / 1e6);
        if (n) {
            top_list("functions", s, n, false);
            top_list("callers", s, n, true);
        }
    }
    out("-- modules (for offline symbols: tools/diag_symbolize.py)");
    for (int i = 0; i < g_nmods; i++)
        if (strstr(g_mods[i].name, "libmain") || strstr(g_mods[i].name, "botwgame") || strstr(g_mods[i].name, "vulkan"))
            out("%s base %#llx build-id %s", g_mods[i].name, (unsigned long long)g_mods[i].base,
                g_mods[i].build_id[0] ? g_mods[i].build_id : "-");
    out("===== end of the diagnosis");
    if (g_out) fclose(g_out);
    g_out = NULL;
    if (path) {  // (a copy by date and time, so several runs - one per driver - can be sent together)
        char copy[1200];
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        const char *dot = strrchr(path, '.');
        int stem = dot ? (int)(dot - path) : (int)strlen(path);
        snprintf(copy, sizeof copy, "%.*s-%04d%02d%02d-%02d%02d%02d.txt", stem, path, tm.tm_year + 1900, tm.tm_mon + 1,
                 tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
        FILE *in = fopen(path, "r"), *o = in ? fopen(copy, "w") : NULL;
        if (o) {
            char buf[8192];
            size_t k;
            while ((k = fread(buf, 1, sizeof buf, in)) > 0) fwrite(buf, 1, k, o);
            fclose(o);
            LOG("[diag] report copied to %s\n", copy);
        }
        if (in) fclose(in);
        {
            char csv[1200];
            snprintf(csv, sizeof csv, "%.*s-%04d%02d%02d-%02d%02d%02d-frames.csv", stem, path, tm.tm_year + 1900, tm.tm_mon + 1,
                     tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
            rf_csv(csv);
        }
#if defined(__ANDROID__) && !defined(DIAG_TESTING)
        {   // (the GPU driver's own lines in logcat - TU_DEBUG=perf, its warnings - beside the report: the driver's evidence)
            extern int plat_driver_logcat(const char *path);
            char lc[1200];
            snprintf(lc, sizeof lc, "%.*s-%04d%02d%02d-%02d%02d%02d-driver-logcat.txt", stem, path, tm.tm_year + 1900, tm.tm_mon + 1,
                     tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
            int n = plat_driver_logcat(lc);
            LOG("[diag] the driver's logcat lines: %d -> %s\n", n, n >= 0 ? lc : "(logcat unreadable)");
        }
#endif
    }
    // (the sampler stays installed, its timers stopped; the hooks stop counting)
    for (int i = 0; i < ns && i < SLOTS; i++)
        if (g_slots[i].live) { timer_delete(g_slots[i].timer); g_slots[i].live = false; free(g_slots[i].ring); g_slots[i].ring = NULL; }
    atomic_store(&g_nslots, 0);
    snprintf(g_done_msg, sizeof g_done_msg, "%s", g_collect_file[0] ? g_collect_file : path ? path : "log");
    g_diag_armed = 0;
    g_ab_want = 0;
    atomic_store(&g_state, 4);
    return NULL;
}

static void report_start(void) {
    pthread_t th;
    if (pthread_create(&th, NULL, report_main, NULL) == 0) pthread_detach(th);
    else report_main(NULL);
}

#ifdef DIAG_TESTING
double diag_test_percentile(uint64_t *v, int n, double p) { return percentile(v, n, p); }
void diag_test_set_clock(uint64_t (*fn)(void)) { now_fn = fn ? fn : clock_now; }
void diag_test_begin_window(uint64_t t0, uint64_t t1) {
    atomic_fetch_add(&g_session, 1);
    g_diag_armed = 1;
    atomic_store(&win_t0, t0);
    atomic_store(&win_t1, t1);
    atomic_store(&g_sampler_on, 1);
    atomic_store(&g_state, 2);
}
void diag_test_samples(uint32_t *n, uint32_t *lost, uint32_t *wrong, uint64_t *pc0) {
    *n = *lost = *wrong = 0, *pc0 = 0;
    for (int i = 0; i < atomic_load(&g_nslots) && i < SLOTS; i++) {
        uint32_t k = atomic_load(&g_slots[i].n);
        *n += k, *lost += atomic_load(&g_slots[i].lost), *wrong += atomic_load(&g_slots[i].wrong);
        if (k && !*pc0) *pc0 = g_slots[i].ring[0].pc;
    }
}
void diag_test_name(uint64_t pc, char *buf, size_t n) {
    g_nmods = 0;
    dl_iterate_phdr(on_phdr, NULL);
    name_of(pc, buf, n, true);
}
void diag_test_end(void) {
    for (int i = 0; i < atomic_load(&g_nslots) && i < SLOTS; i++)
        if (g_slots[i].live) { timer_delete(g_slots[i].timer); g_slots[i].live = false; free(g_slots[i].ring); g_slots[i].ring = NULL; }
    atomic_store(&g_nslots, 0);
    atomic_store(&g_state, 0);
}
void diag_test_thread_totals(uint64_t cat_ns[DG_N], uint64_t *unattributed) {
    DiagT *d = t_self;
    uint64_t sum = 0;
    for (int c = 0; c < DG_N; c++) cat_ns[c] = d ? d->cat_ns[c] : 0, sum += cat_ns[c];
    uint64_t wall = atomic_load(&win_t1) - atomic_load(&win_t0);
    *unattributed = wall > sum ? wall - sum : 0;
}
#endif
