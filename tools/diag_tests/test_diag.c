// Host tests of runtime/diag.c: the percentiles, the exclusive accounting (every ns of the window in one category,
// nested moves, a pop with no push), the sampler on this thread's own CPU clock, and the naming of addresses.
// cc -DDIAG_TESTING -I runtime runtime/diag.c tools/diag_tests/test_diag.c -o test_diag -lpthread -ldl && ./test_diag
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "diag.h"
#include "settings.h"        // (fase7: the scale collection alternates g_settings.shadow_scale)
#include "nvn/output_scale.h"  // (fase7: its forced scene share, stubbed below)

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// ---- what the runtime supplies
bool diag_thread_identity(uint64_t *id, uint32_t *handle, int *prio) { (void)id, (void)handle, (void)prio; return false; }
static uint64_t g_gpu_total_ns;  // (test_collect_scale drives it: the rows' GPU time)
uint64_t diag_gpu_busy_total_ns(void) { return g_gpu_total_ns; }
// (fase7) what the runtime supplies for the scale collection: the settings and output_scale's forced share
Settings g_settings;
static double g_share_override;
void output_scale_set_scene_share_override(double share) { g_share_override = share > 0 ? share : 0; }
double output_scale_scene_share_override(void) { return g_share_override; }
bool diag_in_gameplay(void) { return true; }
bool diag_sampler_allowed(void) { return true; }
const char *diag_function_name(uint64_t pc, uint64_t *offset) { (void)pc, (void)offset; return NULL; }
static const char *g_rpath;  // (test_real_frames: a report file and its CSV)
const char *diag_report_path(void) { return g_rpath; }
// (the runtime's counters: test_real_frames drives them)
static uint64_t g_ctr[19];
int diag_frame_counters(uint64_t *c, int n) {
    int m = n < 19 ? n : 19;
    memcpy(c, g_ctr, sizeof(uint64_t) * (size_t)m);
    return m;
}

static uint64_t fake_ns;
static uint64_t fake_now(void) { return fake_ns; }

static void test_percentiles(void) {
    uint64_t v[100];
    for (int i = 0; i < 100; i++) v[i] = (uint64_t)(100 - i);  // (unsorted: 100 .. 1)
    CHECK(diag_test_percentile(v, 100, 50) == 50);
    CHECK(diag_test_percentile(v, 100, 95) == 95);
    CHECK(diag_test_percentile(v, 100, 99) == 99);
    CHECK(diag_test_percentile(v, 100, 100) == 100);
    CHECK(v[0] == 100);  // (the input is left as it was)
    uint64_t one = 7;
    CHECK(diag_test_percentile(&one, 1, 99) == 7);
    CHECK(diag_test_percentile(v, 0, 50) == 0);
}

static void test_accounting(void) {
    diag_test_set_clock(fake_now);
    fake_ns = 1000;
    diag_test_begin_window(2000, 12000);
    diag_pop_();                          // (a pop from before arming: ignored)
    diag_push_(DG_HOST_WAIT, 0);          // t=1000: first move, nothing before it is attributed
    fake_ns = 3000;
    diag_push_(DG_CORE0, 0);              // host-wait 2000-3000 (clipped to the window from 2000)
    fake_ns = 4500;
    diag_pop_();                          // core0 3000-4500
    fake_ns = 5000;
    diag_pop_();                          // host-wait 4500-5000
    fake_ns = 6000;
    diag_push_(DG_SVC_BLOCK, 0x18);       // run 5000-6000
    fake_ns = 9000;
    diag_pop_();                          // svc-block 6000-9000
    fake_ns = 15000;
    diag_push_(DG_SPIN, 0x0B);            // run 9000-12000 (clipped at the window's end)
    diag_pop_();
    uint64_t c[DG_N], un;
    diag_test_thread_totals(c, &un);
    CHECK(c[DG_HOST_WAIT] == 1500);
    CHECK(c[DG_CORE0] == 1500);
    CHECK(c[DG_SVC_BLOCK] == 3000);
    CHECK(c[DG_RUN] == 4000);
    CHECK(c[DG_SPIN] == 0);
    uint64_t sum = 0;
    for (int i = 0; i < DG_N; i++) sum += c[i];
    CHECK(sum + un == 10000);  // (exclusive: the categories and the unattributed add up to the window)
    CHECK(un == 0);
    diag_test_set_clock(NULL);
}

static void test_sampler(void) {
    diag_name_thread("render", DG_RUN);  // (a thread the sampler takes)
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t now = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
    diag_test_begin_window(now, now + 10000000000ull);
    diag_push_(DG_SVC, 1);  // (the first move of this session: no time yet)
    diag_pop_();            // (the next one, in the window: the thread starts its own timer)
    volatile uint64_t x = 0;
    struct timespec c0;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c0);
    for (;;) {  // 300 ms of this thread's CPU from here
        for (int i = 0; i < 1000000; i++) x += (uint64_t)i * 3;
        struct timespec c;
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c);
        if ((c.tv_sec - c0.tv_sec) * 1000000000ll + (c.tv_nsec - c0.tv_nsec) > 300000000ll) break;
        diag_push_(DG_SVC, 2);
        diag_pop_();
    }
    uint32_t n, lost, wrong;
    uint64_t pc0;
    diag_test_samples(&n, &lost, &wrong, &pc0);
    diag_test_end();
    fprintf(stderr, "sampler: %u samples, %u lost, %u wrong thread\n", n, lost, wrong);
    // (asked for every 1 ms of this thread's CPU; the kernel's CPU timers fire at its tick: HZ 100-1000)
    CHECK(n >= 25 && n <= 330);
    CHECK(lost == 0);
    CHECK(wrong == 0);
    char nm[96];
    diag_test_name(pc0, nm, sizeof nm);
    fprintf(stderr, "first sample: %s\n", nm);
    CHECK(strstr(nm, "(main)") != NULL || strstr(nm, "libc") != NULL || strstr(nm, "vdso") != NULL);  // (the executable: "(main)")
    diag_test_name((uint64_t)(uintptr_t)&test_sampler, nm, sizeof nm);
    CHECK(strstr(nm, "(main)") != NULL);  // (module + offset, or its symbol)
}

// The whole path: a request, 5 s of gameplay before the window, 2 s of frames, the report (to stderr) and "done"
static void test_report(void) {
    diag_test_set_clock(fake_now);
    fake_ns = 1000000000ull;
    diag_request(2);
    CHECK(diag_status(NULL, 0) == 1);
    for (int f = 0; f < 600; f++) {  // 10 s at 60 fps (the window is 2 s of it)
        fake_ns += 16666667;
        diag_push_(DG_SVC_BLOCK, 0x1C);
        fake_ns += 1000000;
        diag_pop_();
        diag_present(200000, 300000);
    }
    struct timespec ts = {1, 0};
    nanosleep(&ts, NULL);  // (the report's thread)
    char msg[256];
    CHECK(diag_status(msg, sizeof msg) == 3);
    diag_test_set_clock(NULL);
}

// The comparison: the feature alternates every 10 s inside the window, and goes back to "not compared" at its end
static void test_ab(void) {
    diag_test_set_clock(fake_now);
    fake_ns = 100000000000ull;
    diag_request_ab(30);
    CHECK(g_diag_ab == -1);  // (not before the window)
    int seen[2] = {0, 0};
    for (int f = 0; f < 60 * 40; f++) {  // 40 s at 60 fps: 5 s of waiting, then the 30 s window
        fake_ns += 16666667;
        if (g_diag_ab >= 0) seen[g_diag_ab]++;
        diag_present(100000, 200000);
    }
    CHECK(seen[0] > 500 && seen[1] > 500);
    CHECK(g_diag_ab == -1);
    struct timespec ts = {1, 0};
    nanosleep(&ts, NULL);
    CHECK(diag_status(NULL, 0) == 3);
    diag_test_set_clock(NULL);
}

// The real-frame table: 30 fps with every 20th frame slow (66 ms, more draws and passes, a bigger upload); its report
// lines and its CSV beside the report - one row a real frame, the counters as differences per frame
static void test_real_frames(void) {
    char dir[] = "/tmp/diag_rf_XXXXXX";
    if (!mkdtemp(dir)) { CHECK(0); return; }
    char rp[256];
    snprintf(rp, sizeof rp, "%s/perf-diag.txt", dir);
    g_rpath = rp;
    memset(g_ctr, 0, sizeof g_ctr);
    diag_test_set_clock(fake_now);
    fake_ns = 300000000000ull;
    diag_request(4);
    for (int f = 0; f < 400; f++) {
        bool slow = f % 20 == 19;
        fake_ns += slow ? 66666667 : 33333333;
        g_ctr[0] += slow ? 9000 : 5000;       // draws
        g_ctr[1] += slow ? 300 : 178;         // passes
        g_ctr[12] += 15u << 20;               // constant buffers copied, 15 MB
        diag_real_frame();
        diag_present(100000, 200000);
    }
    struct timespec ts = {1, 0};
    nanosleep(&ts, NULL);
    CHECK(diag_status(NULL, 0) == 3);
    // the CSV: its header, rows of 5000 draws and of 9000
    char cmd[512];
    snprintf(cmd, sizeof cmd, "ls %s/*-frames.csv 2>/dev/null | head -1", dir);
    FILE *ls = popen(cmd, "r");
    char csv[300] = "";
    if (ls) { if (!fgets(csv, sizeof csv, ls)) csv[0] = 0; pclose(ls); }
    csv[strcspn(csv, "\n")] = 0;
    FILE *f = csv[0] ? fopen(csv, "r") : NULL;
    CHECK(f != NULL);
    int rows = 0, fast = 0, slowr = 0;
    if (f) {
        char line[1024];
        CHECK(fgets(line, sizeof line, f) && strstr(line, "window,t_ms") && strstr(line, "frame_us") && strstr(line, "up_cb_kb"));
        while (fgets(line, sizeof line, f)) {
            unsigned fr, win, tms, g, a, w, dt, rc, mc, gp, dr, ps;
            if (sscanf(line, "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u", &fr, &win, &tms, &g, &a, &w, &dt, &rc, &mc,
                       &gp, &dr, &ps) == 12) {
                rows++;
                if (dr == 5000 && dt > 33000 && dt < 34000) fast++;
                if (dr == 9000 && ps == 300 && dt > 66000 && dt < 67000) slowr++;
            }
        }
        fclose(f);
    }
    CHECK(rows > 100 && fast > 90 && slowr > 4);
    // the report: the table's lines, the slowest 5% with the bigger draw count
    f = fopen(rp, "r");
    CHECK(f != NULL);
    bool head = false, slowline = false;
    if (f) {
        char line[1024];
        while (fgets(line, sizeof line, f)) {
            if (strstr(line, "-- real frames")) head = true;
            double a, m, sl;
            if (sscanf(line, " draws %lf %lf %lf", &a, &m, &sl) == 3) slowline = m > 4999 && m < 5001 && sl > 8999 && sl < 9001;
        }
        fclose(f);
    }
    CHECK(head && slowline);
    g_rpath = NULL;
    diag_test_set_clock(NULL);
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd)) {}
}

// The automatic A/B collection (fase4): the whole scripted sequence on the fake clock - baseline, A/B/A per
// flag, baseline - each listed flag forced to its window's side (off outside its B), the summary per window and
// the one collection file beside the report
static void test_collect(void) {
    char dir[] = "/tmp/diag_collect_XXXXXX";
    if (!mkdtemp(dir)) { CHECK(0); return; }
    char rp[256];
    snprintf(rp, sizeof rp, "%s/perf-diag.txt", dir);
    g_rpath = rp;
    memset(g_ctr, 0, sizeof g_ctr);
    diag_test_set_clock(fake_now);
    fake_ns = 500000000000ull;
    CHECK(diag_collect_ab("fblarge") == -2);  // no collection: vk_ab falls through to the env
    diag_request_collect();
    CHECK(diag_collect_state(NULL, 0) == 1);
    static const char *flags[] = {"fblarge", "narrowbar", "bind1", "gprobe",
                                  "postint", "tilesplit", "storedc", "sgsrcas"};
    int on[8] = {0}, off[8] = {0}, other = 0;
    for (int f = 0; f < 30 * 440; f++) {  // 5 s waiting + 420 s of windows, at 30 real frames a second
        fake_ns += 33333333;
        g_ctr[0] += 3400, g_ctr[1] += 190;  // draws, passes
        diag_real_frame();
        diag_present(100000, 200000);
        if (g_collect_active) {
            for (int i = 0; i < 8; i++) {
                int v = diag_collect_ab(flags[i]);
                if (v == 1) on[i]++;
                else if (v == 0) off[i]++;
                else other++;
            }
            CHECK(diag_collect_ab("nobarrier") == -1);  // not in the sequence: no override
        }
    }
    for (int i = 0; i < 8; i++) CHECK(on[i] > 300 && off[i] > 3000);  // B: 15 s; A + everyone else's windows
    CHECK(other == 0);
    CHECK(!g_collect_active);
    struct timespec ts = {1, 0};
    nanosleep(&ts, NULL);  // (the report's thread)
    char msg[512];
    CHECK(diag_collect_state(msg, sizeof msg) == 3);
    CHECK(strstr(msg, "_coleta-ab.txt") != NULL);
    FILE *f = fopen(msg, "r");
    CHECK(f != NULL);
    int windows = 0;
    bool base = false, fbb = false, gate = false;
    if (f) {
        char line[1024];
        while (fgets(line, sizeof line, f)) {
            if (strstr(line, "[collect]") && strstr(line, "real/s")) windows++;
            if (strstr(line, "baseline") && strstr(line, "real/s")) base = true;
            if (strstr(line, "fblarge B (on)")) fbb = true;
            if (strstr(line, "gate:")) gate = true;
        }
        fclose(f);
    }
    CHECK(windows == 26 && base && fbb && gate);
    g_rpath = NULL;
    diag_test_set_clock(NULL);
    char cmd[512];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd)) {}
}

// The focused collection (fase6): off / narrowbar / storedc / both, then the exact reverse, 30 s windows;
// the other listed flags forced off throughout, one injected hitch in the worst-frames line, each condition
// pooled in the summary and the focused collection file beside the report
static void test_collect_focus(void) {
    char dir[] = "/tmp/diag_collect_focus_XXXXXX";
    if (!mkdtemp(dir)) { CHECK(0); return; }
    char rp[256];
    snprintf(rp, sizeof rp, "%s/perf-diag.txt", dir);
    g_rpath = rp;
    memset(g_ctr, 0, sizeof g_ctr);
    diag_test_set_clock(fake_now);
    fake_ns = 900000000000ull;
    diag_request_collect_focus();
    CHECK(diag_collect_state(NULL, 0) == 1);
    static const char *others[] = {"fblarge", "bind1", "gprobe", "postint", "tilesplit", "sgsrcas"};
    int mask_frames[4] = {0}, runs[16], nruns = 0, last_mask = -1;
    for (int f = 0; f < 30 * 250; f++) {  // 5 s waiting + 240 s of windows, at 30 real frames a second
        fake_ns += 33333333;
        if (f == 4000) fake_ns += 100000000;  // one injected hitch, for the worst-frames line
        g_ctr[0] += 3400, g_ctr[1] += 190;    // draws, passes
        diag_real_frame();
        diag_present(100000, 200000);
        if (g_collect_active) {
            int mask = diag_collect_ab("narrowbar") | (diag_collect_ab("storedc") << 1);
            CHECK(mask >= 0 && mask < 4);
            if (mask >= 0 && mask < 4) mask_frames[mask]++;
            if (mask != last_mask && nruns < 16) runs[nruns++] = mask;
            last_mask = mask;
            for (int i = 0; i < 6; i++) CHECK(diag_collect_ab(others[i]) == 0);
            CHECK(diag_collect_ab("nobarrier") == -1);
        }
    }
    // forward then reverse; the two adjacent "both" windows are one run of mask 3
    static const int want_runs[] = {0, 1, 2, 3, 2, 1, 0};
    CHECK(nruns == 7 && !memcmp(runs, want_runs, sizeof want_runs));
    for (int mask = 0; mask < 4; mask++) CHECK(mask_frames[mask] > 1700 && mask_frames[mask] < 1900);
    CHECK(!g_collect_active);
    struct timespec ts = {1, 0};
    nanosleep(&ts, NULL);  // (the report's thread)
    char msg[512];
    CHECK(diag_collect_state(msg, sizeof msg) == 3);
    CHECK(strstr(msg, "_coleta-focada.txt") != NULL);
    FILE *f = fopen(msg, "r");
    CHECK(f != NULL);
    int windows = 0, conditions = 0;
    bool both = false, hitch = false, gate = false;
    if (f) {
        char line[2048];
        while (fgets(line, sizeof line, f)) {
            if (strstr(line, "[collect]") && strstr(line, "real/s") && !strstr(line, "condition")) windows++;
            if (strstr(line, "[collect] condition")) conditions++;
            if (strstr(line, "condition narrowbar+storedc")) both = true;
            if (strstr(line, "hitches:") && strstr(line, "worst:") && strstr(line, "draws 3400")) hitch = true;
            if (strstr(line, "gate:")) gate = true;
        }
        fclose(f);
    }
    CHECK(windows == 8 && conditions == 4 && both && hitch && gate);
    g_rpath = NULL;
    diag_test_set_clock(NULL);
    char cmd[512];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd)) {}
}


// The scale collection (fase7): base / shadow 75 / shadow 50 / res 90 / 80 / 70, then the same six in
// reverse (12 windows of 15 s), shadows through g_settings.shadow_scale and the resolution through the
// forced scene share, every listed flag forced off, the originals restored at the end, and the pooled
// summary's draws-adjusted GPU recovering the injected condition effects. The injected GPU is
// 9.06 ms + 3.55 ms per 1000 draws (the amaral.34 fit) plus a per-condition effect, with the draws
// breathing frame to frame as a still camera's scene does.
static void test_collect_scale(void) {
    char dir[] = "/tmp/diag_collect_scale_XXXXXX";
    if (!mkdtemp(dir)) { CHECK(0); return; }
    char rp[256];
    snprintf(rp, sizeof rp, "%s/perf-diag.txt", dir);
    g_rpath = rp;
    memset(g_ctr, 0, sizeof g_ctr);
    g_gpu_total_ns = 0;
    memset(&g_settings, 0, sizeof g_settings);
    g_settings.shadow_scale = 25;   // (not the base: the restore has something to prove)
    g_settings.shadows = false;     // (forced on while collecting, restored after)
    g_settings.res_mode = RES_DYNAMIC;  // (never touched: the forced share sits over it)
    g_share_override = 0;
    diag_test_set_clock(fake_now);
    fake_ns = 1300000000000ull;
    diag_request_collect_scale();
    CHECK(diag_collect_state(NULL, 0) == 1);
    static const char *flags[] = {"fblarge", "narrowbar", "bind1", "gprobe",
                                  "postint", "tilesplit", "storedc", "sgsrcas"};
    // the condition the applied values name, or -1 (the player's own, before/after)
    int runs[16], nruns = 0, last_cond = -2, cond_frames[6] = {0};
    for (int f = 0; f < 30 * 195; f++) {  // 5 s waiting + 180 s of windows, at 30 real frames a second
        fake_ns += 33333333;
        int draws = 3400 + (int)((f * 37) % 11) * 60;  // 3400..4000, breathing
        g_ctr[0] += (uint64_t)draws, g_ctr[1] += 190;
        double effect_ms = g_settings.shadow_scale == 75 ? -1.0 : g_settings.shadow_scale == 50 ? -2.0
                           : g_share_override == 0.9 ? -1.5 : g_share_override == 0.8 ? -3.0
                           : g_share_override == 0.7 ? -4.5 : 0;
        g_gpu_total_ns += (uint64_t)((9.06 + 3.55 * draws / 1000.0 + effect_ms) * 1e6);
        diag_real_frame();
        diag_present(100000, 200000);
        if (g_collect_active) {
            CHECK(g_settings.shadows);  // (forced on: a base window with them off would measure nothing)
            for (int i = 0; i < 8; i++) CHECK(diag_collect_ab(flags[i]) == 0);
            CHECK(diag_collect_ab("nobarrier") == -1);
            int cond = g_settings.shadow_scale == 75 ? 1 : g_settings.shadow_scale == 50 ? 2
                       : g_share_override == 0.9 ? 3 : g_share_override == 0.8 ? 4
                       : g_share_override == 0.7 ? 5 : 0;
            cond_frames[cond]++;
            if (cond != last_cond && nruns < 16) runs[nruns++] = cond;
            last_cond = cond;
        }
    }
    // forward then reverse; the two adjacent res-70 windows are one run of condition 5
    static const int want_runs[] = {0, 1, 2, 3, 4, 5, 4, 3, 2, 1, 0};
    CHECK(nruns == 11 && !memcmp(runs, want_runs, sizeof want_runs));
    for (int c = 0; c < 6; c++) CHECK(cond_frames[c] > 850 && cond_frames[c] < 950);
    CHECK(!g_collect_active);
    // the originals back, exactly: shadow scale, shadows off again, no forced share, res_mode untouched
    CHECK(g_settings.shadow_scale == 25 && !g_settings.shadows && g_share_override == 0 &&
          g_settings.res_mode == RES_DYNAMIC);
    struct timespec ts = {1, 0};
    nanosleep(&ts, NULL);  // (the report's thread)
    char msg[512];
    CHECK(diag_collect_state(msg, sizeof msg) == 3);
    CHECK(strstr(msg, "_coleta-escala.txt") != NULL);
    FILE *fp = fopen(msg, "r");
    CHECK(fp != NULL);
    int windows = 0, conditions = 0;
    double slope = 0, adj_shadow50 = 0, adj_res70 = 0;
    bool saved = false, gate = false;
    if (fp) {
        char line[2048];
        while (fgets(line, sizeof line, fp)) {
            if (strstr(line, "[collect]") && strstr(line, "real/s") && !strstr(line, "condition")) windows++;
            if (strstr(line, "[collect] condition")) conditions++;
            const char *q;
            if ((q = strstr(line, "within-condition slope")) != NULL) sscanf(q, "within-condition slope %lf", &slope);
            if (strstr(line, "condition shadow 50") && (q = strstr(line, "adjusted")) != NULL)
                sscanf(q, "adjusted %*f (%lf)", &adj_shadow50);
            if (strstr(line, "condition res 70%") && (q = strstr(line, "adjusted")) != NULL)
                sscanf(q, "adjusted %*f (%lf)", &adj_res70);
            if (strstr(line, "saved: shadow_scale=25 shadows=0")) saved = true;
            if (strstr(line, "gate:")) gate = true;
        }
        fclose(fp);
    }
    CHECK(windows == 12 && conditions == 6 && saved && gate);
    // the adjustment recovers the injected slope and effects, draws breathing notwithstanding
    CHECK(slope > 3.2 && slope < 3.9);
    CHECK(adj_shadow50 < -1.65 && adj_shadow50 > -2.35);
    CHECK(adj_res70 < -4.15 && adj_res70 > -4.85);
    g_rpath = NULL;
    diag_test_set_clock(NULL);
    char cmd[512];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd)) {}
}

// Stopping the scale collection early restores the originals too (here: inside the shadow-75 window)
static void test_collect_scale_stop(void) {
    char dir[] = "/tmp/diag_collect_scale_stop_XXXXXX";
    if (!mkdtemp(dir)) { CHECK(0); return; }
    char rp[256];
    snprintf(rp, sizeof rp, "%s/perf-diag.txt", dir);
    g_rpath = rp;
    memset(&g_settings, 0, sizeof g_settings);
    g_settings.shadow_scale = 100, g_settings.shadows = true, g_settings.res_mode = RES_MATCH;
    g_share_override = 0;
    diag_test_set_clock(fake_now);
    fake_ns = 1700000000000ull;
    diag_request_collect_scale();
    bool stopped = false;
    for (int f = 0; f < 30 * 40; f++) {
        fake_ns += 33333333;
        g_ctr[0] += 3400, g_ctr[1] += 190;
        diag_real_frame();
        diag_present(100000, 200000);
        if (!stopped && g_collect_active && g_settings.shadow_scale == 75) {
            diag_collect_stop();  // (the menu's stop, mid-window)
            stopped = true;
        }
    }
    CHECK(stopped && !g_collect_active);
    CHECK(g_settings.shadow_scale == 100 && g_settings.shadows && g_share_override == 0 &&
          g_settings.res_mode == RES_MATCH);
    struct timespec ts = {1, 0};
    nanosleep(&ts, NULL);
    char msg[512];
    CHECK(diag_collect_state(msg, sizeof msg) == 3);
    CHECK(strstr(msg, "_coleta-escala.txt") != NULL);
    g_rpath = NULL;
    diag_test_set_clock(NULL);
    char cmd[512];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd)) {}
}

// The draw-cost collection (fase8): base / descprobe / cbdedupe / bind1 / effects off / all three, then
// the same six in reverse (12 windows of 15 s, camera still), the older flags forced off, the effects
// toggles restored at the end, and the pooled summary against base.
static void test_collect_draw(void) {
    char dir[] = "/tmp/diag_collect_draw_XXXXXX";
    if (!mkdtemp(dir)) { CHECK(0); return; }
    char rp[256];
    snprintf(rp, sizeof rp, "%s/perf-diag.txt", dir);
    g_rpath = rp;
    memset(g_ctr, 0, sizeof g_ctr);
    g_settings.bloom = g_settings.depth_of_field = g_settings.ambient_occlusion = true;
    g_settings.local_lights = g_settings.light_shafts = true;
    diag_test_set_clock(fake_now);
    fake_ns = 1300000000000ull;
    diag_request_collect_draw();
    CHECK(diag_collect_state(NULL, 0) == 1);
    static const char *others[] = {"fblarge", "gprobe", "postint", "tilesplit", "storedc", "sgsrcas"};
    int cond_frames[8] = {0}, runs[20], nruns = 0, last_cond = -1;
    for (int f = 0; f < 30 * 250; f++) {  // 5 s waiting + 240 s of windows, at 30 real frames a second
        fake_ns += 33333333;
        g_ctr[0] += 3100, g_ctr[1] += 163;  // draws, passes (the amaral.35 fixed camera)
        g_gpu_total_ns += 22000000;
        diag_real_frame();
        diag_present(100000, 200000);
        if (g_collect_active) {
            CHECK(g_collect_draw_active);
            int mask = diag_collect_ab("descprobe") | (diag_collect_ab("cbdedupe") << 1) |
                       (diag_collect_ab("bind1") << 2) | (diag_collect_ab("inatt") << 3) |
                       (diag_collect_ab("narrowbar") << 4);
            int cond = !g_settings.bloom ? 4 : mask == 24 ? 7 : mask == 8 ? 6 : mask == 7 ? 5 : mask == 4 ? 3 : mask == 2 ? 2 : mask == 1 ? 1 : 0;
            CHECK(mask == 0 || mask == 1 || mask == 2 || mask == 4 || mask == 7 || mask == 8 || mask == 24);
            if (cond == 4) CHECK(!g_settings.depth_of_field && !g_settings.ambient_occlusion &&
                                 !g_settings.local_lights && !g_settings.light_shafts);
            cond_frames[cond]++;
            if (cond != last_cond && nruns < 16) runs[nruns++] = cond;
            last_cond = cond;
            for (int i = 0; i < 6; i++) CHECK(diag_collect_ab(others[i]) == 0);
            CHECK(diag_collect_ab("nobarrier") == -1);
        }
    }
    // forward then reverse; the two adjacent "all three" windows are one run
    static const int want_runs[] = {0, 1, 2, 3, 4, 5, 6, 7, 6, 5, 4, 3, 2, 1, 0};
    CHECK(nruns == 15 && !memcmp(runs, want_runs, sizeof want_runs));
    for (int c = 0; c < 8; c++) CHECK(cond_frames[c] > 850 && cond_frames[c] < 950);
    CHECK(!g_collect_active && !g_collect_draw_active);
    CHECK(g_settings.bloom && g_settings.depth_of_field && g_settings.ambient_occlusion &&
          g_settings.local_lights && g_settings.light_shafts);  // restored, never saved
    struct timespec ts = {1, 0};
    nanosleep(&ts, NULL);  // (the report's thread)
    char msg[512];
    CHECK(diag_collect_state(msg, sizeof msg) == 3);
    CHECK(strstr(msg, "_coleta-draws.txt") != NULL);
    FILE *f = fopen(msg, "r");
    CHECK(f != NULL);
    int windows = 0, conditions = 0;
    bool all = false, fx = false, per_frame = false;
    if (f) {
        char line[2048];
        while (fgets(line, sizeof line, f)) {
            if (strstr(line, "[collect]") && strstr(line, "real/s") && !strstr(line, "condition")) windows++;
            if (strstr(line, "[collect] condition")) conditions++;
            if (strstr(line, "condition all three")) all = true;
            if (strstr(line, "condition effects off")) fx = true;
            if (strstr(line, "per frame: draws 3100 passes 163")) per_frame = true;
        }
        fclose(f);
    }
    CHECK(windows == 16 && conditions == 8 && all && fx && per_frame);
    g_rpath = NULL;
    diag_test_set_clock(NULL);
    char cmd[512];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd)) {}
}

int main(void) {
    test_percentiles();
    test_accounting();
    test_sampler();
    test_report();
    test_ab();
    test_real_frames();
    test_collect();
    test_collect_focus();
    test_collect_scale();
    test_collect_scale_stop();
    test_collect_draw();
    if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
    fprintf(stderr, "all passed\n");
    return 0;
}
