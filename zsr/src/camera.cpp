// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 2: finding out how much the camera has moved from one frame to the next. It does not touch the image.
//   Piece 1, finder (scaler_camera): where in the constant blocks the game keeps the matrices it uses to place things.
//   Piece 2, bridge (scaler_bridge): which camera movement explains the change in those matrices, by vote (vote.h).
//   Piece 3, jitter (scaler_jitter): moves the scene by half a screen position, to a different spot each frame, so that several frames together show all the detail.
// A "chunk" is what the game draws of the scene between two openings of the final image. The bridge always goes from one chunk to another.
#include "camera_rule.h"
#include "state.h"
#include "vote.h"
#include <algorithm>
#include <chrono>
#include <sys/stat.h>

static void write_cards(long n_, long pair, bool fails); static void write_draws(long n_, bool fails);
namespace {
constexpr size_t CAP = 4096;
constexpr size_t FEW_SAMPLES = 8;
struct Memory { uint8_t *p = nullptr; uint32_t type = 0; };
struct Buffer { VkDeviceMemory m{}; VkDeviceSize o = 0, t = 0; bool cache = false; };
struct Noted { VkBuffer b{}; uint8_t *p = nullptr; uint32_t from = 0; bool cache = false; } schedule[256]; uint32_t changes = 1;
struct Copied { VkDeviceSize d, t; const uint8_t *s; };
struct Spot { VkDeviceSize dim; uint32_t start; int order; int votes; uint32_t name() const { return (uint32_t)dim << 14 | start; } };
std::mutex my_mutex;
std::unordered_map<VkDeviceMemory, Memory> memories;
std::unordered_map<VkBuffer, Buffer> buffers;
std::unordered_map<VkBuffer, std::vector<Copied>> copied;

struct Framing { uint32_t w = 0, h = 0; VkImage z{}; VkViewport v{}; int votes = 0; } framing, framings[8]; int has_framings = 0;
std::vector<vote::Sample> samples; std::vector<uint32_t> marks;
std::vector<vote::Place> places;
std::unordered_map<uint64_t, int> kinds;
struct Times { uint16_t g, n; } times[4096];
uint32_t lap = 1;
long n = 0, draws = 0, read_count = 0, blind = 0, by_copy = 0, direct_n = 0;
int convention[4]{};
double us = 0, stopped = 0; bool jitter_on = false;

std::vector<Spot> spots;
struct Fame { int late_n = 0, fresh = 0; bool is_vetoed() const { return late_n >= 2 && (!cfg.vetoes || late_n * 4 > fresh); } };
std::unordered_map<uint32_t, Fame> late_spots;
bool search_due = true;
uint32_t sieve = 1, skip = 0, sieve_cap = 4; long no_sieve = 0;
uint32_t grid = 1;
struct Chunk { std::vector<vote::Place> l; std::vector<vote::Sample> m; long n = -1; vote::Result r; } chunks[6];
struct ShortScene { std::vector<decltype(vote::Sample::id)> m; long n = -1, photo = -9; VkImage z{}; int consecutive = 0; } short_scene;
long fills = LONG_MIN / 2, of_few = LONG_MIN / 2; uint32_t final_w = 0, final_h = 0;
int chunk = 0, phase = 0; long full = 0, good_one = -100, cut_at = -1; bool phase_due = false;
bool around = false; int no_advance = 0; std::vector<uint32_t> with_camera; uint32_t grid_l = 4;
int opened = 0; long has_opened = -1000, wait = 61;
struct Gap { VkDeviceSize dim; uint32_t start; int order, votes; }; std::vector<Gap> gaps; float own[2] = {}; int own_check = 0; bool own_has = false; long with_own = LONG_MIN / 2;
int moved_n = 0, views_in_review = 0, muted = 0; long own_until = -1, alert_until = -1; constexpr long TRUST = 900; std::atomic<long> trust{-1};
constexpr int LISTEN = 6;
bool jitters = false; float tx = 0, ty = 0;
struct Step { float x, y; }; Step foreign_spots[16]; long n_foreign = 0; Step cycle[8]; int cycle_start = -1, cycle_side = 0; Step lacks[2][8];
bool near_(Step a, Step b) { return std::fabs(a.x - b.x) < .01f && std::fabs(a.y - b.y) < .01f; }
int deal(const std::vector<Step> &spots_, int outside, Step *o) {
    int q[9]; int m = 0; for (int i = 0; i < (int)spots_.size(); i++) if (i != outside) q[m++] = i;
    auto cost = [&](int k, int s) { const float x = std::fabs(spots_[s].x - cycle[k].x), y = std::fabs(spots_[s].y - cycle[k].y); return x * x + y * y + (x > .4f || y > .4f ? 100 : 0); };
    int p[9]; float fewer = 1e9f; for (int g = 0; g < m; g++) {
        int t[9]; for (int i = 0; i < m; i++) t[i] = q[(i + g) % m];
        for (bool better = true; better;) { better = false; for (int a = 0; a < 8; a++) for (int b = a + 1; b < m; b++) { const float current = cost(a, t[a]) + (b < 8 ? cost(b, t[b]) : 0), yes = cost(a, t[b]) + (b < 8 ? cost(b, t[a]) : 0); if (yes < current - 1e-4f) std::swap(t[a], t[b]), better = true; } }
        float c = 0; for (int k = 0; k < 8; k++) c += cost(k, t[k]); if (c < fewer - 1e-4f) fewer = c, std::copy(t, t + m, p);
    }
    std::copy(p, p + m, q);
    for (int k = 0; k < 8; k++) { o[k] = {spots_[q[k]].x - cycle[k].x, spots_[q[k]].y - cycle[k].y}; if (std::fabs(o[k].x) > .4f || std::fabs(o[k].y) > .4f) o[k] = {}; }
    return m > 8 ? q[8] : -1;
}
bool complete(float &x, float &y, int side) {
    if (n_foreign < 16) return false;
    for (int i = 1; i <= 8; i++) if (!near_(foreign_spots[(n_foreign - i) & 15], foreign_spots[(n_foreign - i - 8) & 15])) return false;
    if (cycle_start < 0 || side != cycle_side || !near_(cycle[(n_foreign - cycle_start) & 7], foreign_spots[(n_foreign - 8) & 15])) {
        cycle_start = n_foreign & 15; cycle_side = side; for (int i = 0; i < 8; i++) cycle[i] = foreign_spots[(n_foreign - 8 + i) & 15];
        std::vector<Step> s; for (int v = 0; v < (side == 2 ? 2 : 1); v++) for (int i = 0; i < side * side; i++) s.push_back({(i % side + .5f) / side - .5f, (i / side + .5f) / side - .5f});
        const int spare = deal(s, -1, lacks[0]); if (spare < 0) memcpy(lacks[1], lacks[0], sizeof lacks[0]); else { std::swap(s[spare], s[8]); deal(s, 4, lacks[1]); }
        LOG_VERBOSE("jitter: the game gives eight spots; up to %.2f is added to land on %d x %d", std::fabs(lacks[0][0].x), side, side);
    }
    const int k = (n_foreign - cycle_start) & 7; const Step &p = lacks[(n_foreign - cycle_start) >> 3 & 1][k]; x = p.x; y = p.y; return true;
}
Path path;

// Persistent locals hoisted to namespace for clean reset on DestroyDevice
struct { vote::Bridge p; long draws = 0; } cut_big;
long cut_last_cr = -1000;
int cut_poor = 0;
int cut_spent_said_n = 0;
int cut_late_said_n = 0;
long cut_with_scene = 0, cut_touched = 0;
int cut_weak = 0, cut_fewer = 0, cut_silent = 0;
long cut_cameras = 0, cut_shifted_n = 0;
long cut_review = 0;
int cut_lost = 0;
double cut_so_far = 0, cut_count_p = 0;
struct RecentCam { VkBuffer b{}; VkDeviceSize o = 0; uint32_t start = 0; long n = -1; bool valid = false; float m[16]{}; } draw_recent[16];
struct SeenSkim { VkBuffer b{}; VkDeviceSize o = 0; long n = -1; } draw_seen[256];
int draw_skim_said_n = 0;
int cap_warnings = 0;
long hud_said_n = 0;
uint32_t pipe_nth = 0;

uint64_t blend(uint64_t x) { x ^= x >> 31; x *= 0x9E3779B97F4A7C15ull; x ^= x >> 29; x *= 0xBF58476D1CE4E5B9ull; return x ^ x >> 32; }
double now() { return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
#ifdef __aarch64__
double tick() { uint64_t v; asm volatile("mrs %0, cntvct_el0" : "=r"(v)); static const double k = [] { uint64_t f; asm volatile("mrs %0, cntfrq_el0" : "=r"(f)); return 1e6 / (double)f; }(); return v * k; }
#else
double tick() { return now(); }
#endif
enum Part { Copying, Naming, Looking, Cutting, Jittering }; double by_part[5]{};
void sum(Part p, double t, double cap, float k = 1) { const double x = std::min(t, cap) * k; us += x; by_part[p] += x; if (t > cap) stopped += t - cap; }
double empty = 0;
struct Measurement { Part p; double t0; float k, cap; Measurement(Part p_, float k_, float cap_) : p(p_), t0(k_ > 0 ? tick() : 0), k(k_), cap(cap_) {} ~Measurement() { if (k > 0) sum(p, std::max(0., tick() - t0 - empty), cap, k); } };
double clock_us = 0; long copies = 0, names = 0, questions = 0, askable = 0;
struct Rnd { uint32_t x; uint32_t one() { x = x * 1664525u + 1013904223u; return x >> 26; } };
template <class F> void measure(Part p, Rnd &a, F f) {
    if (!cfg.report) return f();
    const uint32_t c = a.one();
    if (c > 1) return f();
    double t0 = tick(); asm volatile("" ::: "memory");
    if (!c) { f(); asm volatile("" ::: "memory"); return sum(p, tick() - t0, 3, 64); }
    const double s = std::min(tick() - t0, 3.), t = s * 64; empty += (s - empty) * .02; us -= t; by_part[p] -= t; clock_us += t;
    f();
}

const uint8_t *where(const Block &b) {
    Noted &a = schedule[blend((uint64_t)b.b) & 255];
    if (a.b == b.b && a.from == changes && !a.cache) { direct_n++; return a.p + b.o; }
    auto *q = lookup(buffers, b.b);
    if (!q) return nullptr;
    if (q->cache) {
        auto *v = lookup(copied, b.b);
        if (v) for (size_t i = v->size(); i--;) if ((*v)[i].d <= b.o && b.o + b.t <= (*v)[i].d + (*v)[i].t) { by_copy++; return (*v)[i].s + (b.o - (*v)[i].d); }
        return nullptr;
    }
    auto *m = lookup(memories, q->m);
    if (!m || !m->p) return nullptr;
    direct_n++; a = {b.b, m->p + q->o, changes, false};
    return m->p + q->o + b.o;
}

struct Camera { float m[16]; int votes, first, last_; uint32_t w, h; Spot s; };
std::vector<Camera> views_; FILE *diary = nullptr; std::string folder;
struct Capture { VkBuffer b; VkDeviceMemory m; uint8_t *p; VkFormat f[3]; size_t t[3]; uint32_t w, h; long n; };
std::vector<Capture> captures; int requested = 0, requests = 0, done_n = 0, built = 0, forgotten = 0; float peak = 0; long last_capture = -100; bool captured = false;
bool open_diary() {
    if (!cfg.diary) return false;
    if (diary) return true;
    const char *e = from_env("SCALER_DIR");
    folder = e ? e : "/data/data/dev.eden.eden_emulator/files/scaler";
    mkdir(folder.c_str(), 0777);
    diary = fopen((folder + "/camera.txt").c_str(), "a");
    if (!diary) LOG_VERBOSE("camera: cannot write to %s", folder.c_str());
    else { setvbuf(diary, nullptr, _IOFBF, 1 << 18); fprintf(diary, "START\n"); }
    return diary;
}
void record(const float *m, const List &l, const Spot &s) {
    if (!cfg.diary) return;
    for (auto &c : views_) if (c.w == l.w && c.h == l.h && !memcmp(c.m, m, 64)) { c.votes++; c.last_ = (int)draws; return; }
    Camera c{}; memcpy(c.m, m, 64); c.votes = 1; c.first = c.last_ = (int)draws; c.w = l.w; c.h = l.h; c.s = s; views_.push_back(c);
}
uint32_t bytes_color(VkFormat f) { switch ((int)f) { case 9: return 1; case 16: case 70: case 76: return 2; case 97: case 83: return 8; case 109: return 16; default: return 4; } }
void write_captures() {
    static const char *name_[3] = {"_c.raw", "_g.raw", "_z.raw"};
    for (auto &t : captures) {
        const uint8_t *p = t.p;
        for (int i = 0; i < 3; p += t.t[i++]) if (t.t[i]) if (FILE *f = fopen((folder + "/v" + std::to_string(t.n) + name_[i]).c_str(), "wb")) { fwrite(p, 1, t.t[i], f); fclose(f); }
        fprintf(diary, "V|%ld|%d|%d|%u|%u|%d\n", t.n, t.f[0], t.f[2], t.w, t.h, t.f[1]);
        release_memory(t.m); real.DestroyBuffer(device, t.b, nullptr);
    }
    LOG_VERBOSE("camera: %zu captures written", captures.size());
    captures.clear(); fflush(diary);
}
void write_chunk(const char *per, const vote::Result &v, const vote::Advance &av, const Chunk *pair, bool rel) {
    fprintf(diary, "F|%ld|%ld|%.0f|%s|%ld|0|0|%ld|%ld|%ld|%ld|0|%.1f|%d|%d", n, frame, now() / 1000, per, draws, read_count, direct_n, by_copy, blind, us, search_due, captured ? 1 : 0);
    std::sort(views_.begin(), views_.end(), [](const Camera &a, const Camera &b) { return a.votes != b.votes ? a.votes > b.votes : a.first < b.first; });
    fprintf(diary, "|S%zu", views_.size());
    for (size_t i = 0; i < views_.size() && i < 6; i++) {
        auto &c = views_[i]; fprintf(diary, ";%d,%d,%d,%u,%u,%llu,%u,%d,1", c.votes, c.first, c.last_, c.w, c.h, (unsigned long long)c.s.dim, c.s.start, c.s.order);
        for (float x : c.m) fprintf(diary, ",%.9g", x);
    }
    fprintf(diary, "|B0|P%d,%d,%d,%d,0,%ld,%u,%d,%d", v.samples, v.mates, v.votes, v.second, draws, grid, v.every - v.centered_n, convention[1] > convention[2] + convention[3] ? 1 : convention[2] >= convention[3] ? 2 : 3);
    for (auto &f : v.p.m) for (double x : f) fprintf(diary, ",%.12g", x);
    fprintf(diary, ",%.12g,%.12g,%zu,%g,%g,%g,%g,%ld,%u,%d,%u,%d,%d", v.a, v.b, spots.size(), framing.v.x, framing.v.y, framing.v.width, framing.v.height, pair ? pair->n : -1L, v.g[0].s, v.g[0].votes, v.g[1].s, v.g[1].votes, (tx > 0) | (ty > 0) << 1);
    fprintf(diary, ",%d,%d,%d,%zu,%.9g,%.9g,%.9g,%d%d%d\n", rel, av.votes, av.mates, with_camera.size(), av.d[0], av.d[1], av.d[2], path.valid, path.rotates, path.still);
    if (n % 64 == 0) fflush(diary);
}

std::atomic<uint32_t> cam_epoch{1};
thread_local RawBlocks raws[8]; thread_local uint32_t raw_n = 0; thread_local uint32_t raw_epoch = 0;
struct alignas(64) Near { VkDescriptorUpdateTemplate t{}; uint8_t found = 0, n = 0; struct { uint16_t start, slot; } v[13]; };
constexpr uint32_t NEAR = 16384; Near near[NEAR]; uint32_t near_n = 0;
Near *gap(VkDescriptorUpdateTemplate t) {
    for (uint32_t i = blend((uint64_t)t) & (NEAR - 1);; i = (i + 1) & (NEAR - 1)) if (const auto q = __atomic_load_n(&near[i].t, __ATOMIC_ACQUIRE); q == t || !q) return &near[i];
}
bool copy(VkDescriptorUpdateTemplate t, const void *data, RawBlocks &c) {
    const Near &p = *gap(t); int k = 0;
    if (!p.found) return false;
    for (int i = 0; i < p.n; i++) { auto &b = *(const VkDescriptorBufferInfo *)((const uint8_t *)data + p.v[i].start); if (b.range >= 48) c.b[k++] = {b.buffer, b.offset, b.range, p.v[i].slot}; }
    c.n = k;
    return true;
}

void measure_path(Path &c) {
    const double near_d = std::fabs(c.b) * 10; int inside = 0, total = 0; double rotation = 0, moves = 0;
    for (int i = 0; i < 25; i++) {
        const double x = -.96 + .48 * (i % 5), y = -.96 + .48 * (i / 5); double q[2][2]; bool ok[2];
        for (int k = 0; k < 2; k++) { const double iw = k ? 1 / near_d : 0; double r[3]; for (int j = 0; j < 3; j++) r[j] = c.p[j][0] * x + c.p[j][1] * y + c.p[j][2] + c.p[j][3] * iw; ok[k] = r[2] > 1e-3; q[k][0] = r[0] / r[2]; q[k][1] = r[1] / r[2]; }
        total++; inside += ok[0] && std::fabs(q[0][0]) <= 1 && std::fabs(q[0][1]) <= 1;
        if (!ok[0] || !ok[1]) { rotation = moves = 9; continue; }
        rotation = std::max(rotation, std::max(std::fabs(q[1][0] - q[0][0]) * 960, std::fabs(q[1][1] - q[0][1]) * 540));
        for (int k = 0; k < 2; k++) moves = std::max(moves, std::max(std::fabs(q[k][0] - x) * 960, std::fabs(q[k][1] - y) * 540));
    }
    c.valid = inside * 2 >= total;
    c.rotates = rotation < .15; c.still = moves < .01;
}
struct Source { VkImage i{}; long photo = LONG_MIN / 2; } sources[4];
struct Card { uint64_t name, pipe; uint32_t vertices, nth, spot; }; std::vector<Card> cards; struct { long n = -1; std::vector<Card> f; } from_before[6];
struct Draw { uint64_t pipe, ib; uint32_t o, start, vertices, sieved; }; std::vector<Draw> census_draws[2]; int census_v = 0, census_n = 0;
struct alignas(32) SeenN { std::atomic<uint32_t> x[8]; } seen_n[128];
std::unordered_map<uint64_t, int> marked;
} // namespace

std::atomic<long> reduced{0}, whole{LONG_MIN / 2};
std::atomic<bool> awake{true}, aside{false};
static long three = 0;

void reset_camera() {
    std::lock_guard<std::mutex> g(my_mutex);
    if (diary) { fclose(diary); diary = nullptr; }
    if (device) {
        for (auto &t : captures) {
            if (t.b && real.DestroyBuffer) real.DestroyBuffer(device, t.b, nullptr);
            if (t.m) release_memory(t.m);
        }
    }
    captures.clear();
    memories.clear();
    buffers.clear();
    copied.clear();
    std::fill(std::begin(schedule), std::end(schedule), Noted{});
    changes = 1;
    framing = {};
    std::fill(std::begin(framings), std::end(framings), Framing{});
    has_framings = 0;
    samples.clear(); marks.clear(); places.clear(); kinds.clear();
    std::fill(std::begin(times), std::end(times), Times{});
    lap = 1; n = draws = read_count = blind = by_copy = direct_n = 0;
    std::fill(std::begin(convention), std::end(convention), 0);
    us = stopped = 0; jitter_on = false;
    spots.clear(); late_spots.clear();
    search_due = true; sieve = 1; skip = 0; sieve_cap = 4; no_sieve = 0; grid = 1;
    for (auto &q : chunks) { q.l.clear(); q.m.clear(); q.n = -1; q.r = {}; }
    short_scene = {};
    fills = LONG_MIN / 2; of_few = LONG_MIN / 2; final_w = final_h = 0;
    chunk = phase = 0; full = 0; good_one = -100; cut_at = -1; phase_due = false;
    around = false; no_advance = 0; with_camera.clear(); grid_l = 4;
    opened = 0; has_opened = -1000; wait = 61;
    gaps.clear(); own[0] = own[1] = 0; own_check = 0; own_has = false; with_own = LONG_MIN / 2;
    moved_n = views_in_review = muted = 0; own_until = -1; alert_until = -1;
    trust.store(-1, std::memory_order_relaxed);
    jitters = false; tx = ty = 0;
    std::fill(std::begin(foreign_spots), std::end(foreign_spots), Step{});
    n_foreign = 0;
    std::fill(std::begin(cycle), std::end(cycle), Step{});
    cycle_start = -1; cycle_side = 0;
    memset(lacks, 0, sizeof lacks);
    path = {};
    cut_big = {}; cut_last_cr = -1000; cut_poor = 0; cut_spent_said_n = 0; cut_late_said_n = 0;
    cut_with_scene = 0; cut_touched = 0; cut_weak = 0; cut_fewer = 0; cut_silent = 0;
    cut_cameras = 0; cut_shifted_n = 0; cut_review = 0; cut_lost = 0; cut_so_far = 0; cut_count_p = 0;
    std::fill(std::begin(draw_recent), std::end(draw_recent), RecentCam{});
    std::fill(std::begin(draw_seen), std::end(draw_seen), SeenSkim{});
    draw_skim_said_n = 0; cap_warnings = 0; hud_said_n = 0; pipe_nth = 0;
    std::fill(std::begin(by_part), std::end(by_part), 0.0);
    empty = 0; clock_us = 0; copies = names = questions = askable = 0;
    views_.clear(); requested = requests = done_n = built = forgotten = 0; peak = 0; last_capture = -100; captured = false;
    for (auto &x : near) { x.t = VK_NULL_HANDLE; x.found = x.n = 0; }
    near_n = 0;
    cam_epoch.fetch_add(1, std::memory_order_acq_rel);
    for (auto &s : sources) s = {};
    cards.clear();
    for (auto &f : from_before) { f.n = -1; f.f.clear(); }
    census_draws[0].clear(); census_draws[1].clear(); census_v = 0; census_n = 0;
    for (auto &sn : seen_n) for (auto &x : sn.x) x.store(0, std::memory_order_relaxed);
    marked.clear();
    reduced.store(0, std::memory_order_relaxed);
    whole.store(LONG_MIN / 2, std::memory_order_relaxed);
    awake.store(true, std::memory_order_relaxed);
    aside.store(false, std::memory_order_relaxed);
    three = 0;
}

// ---------------------------------------------------------------- memories and buffers
VkResult VKAPI_CALL CreateBuffer(VkDevice d, const VkBufferCreateInfo *c, const VkAllocationCallbacks *a, VkBuffer *o) {
    VkResult r = real.CreateBuffer(d, c, a, o);
    if (!r) { std::lock_guard<std::mutex> l(my_mutex); changes++; buffers[*o] = {VK_NULL_HANDLE, 0, c->size, (c->usage & VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT) != 0}; }
    return r;
}
void VKAPI_CALL DestroyBuffer(VkDevice d, VkBuffer b, const VkAllocationCallbacks *a) { { std::lock_guard<std::mutex> l(my_mutex); changes++; buffers.erase(b); copied.erase(b); } real.DestroyBuffer(d, b, a); }
VkResult VKAPI_CALL AllocateMemory(VkDevice d, const VkMemoryAllocateInfo *c, const VkAllocationCallbacks *a, VkDeviceMemory *o) {
    VkResult r = real.AllocateMemory(d, c, a, o);
    if (!r) { std::lock_guard<std::mutex> l(my_mutex); changes++; memories[*o] = {nullptr, c->memoryTypeIndex}; }
    return r;
}
void VKAPI_CALL FreeMemory(VkDevice d, VkDeviceMemory m, const VkAllocationCallbacks *a) { { std::lock_guard<std::mutex> l(my_mutex); changes++; memories.erase(m); } real.FreeMemory(d, m, a); }
static void une(VkBuffer b, VkDeviceMemory m, VkDeviceSize o) { std::lock_guard<std::mutex> l(my_mutex); changes++; auto &x = buffers[b]; x.m = m; x.o = o; }
VkResult VKAPI_CALL BindBufferMemory(VkDevice d, VkBuffer b, VkDeviceMemory m, VkDeviceSize o) { une(b, m, o); return real.BindBufferMemory(d, b, m, o); }
VkResult VKAPI_CALL BindBufferMemory2(VkDevice d, uint32_t k, const VkBindBufferMemoryInfo *b) { for (uint32_t i = 0; i < k; i++) une(b[i].buffer, b[i].memory, b[i].memoryOffset); return real.BindBufferMemory2(d, k, b); }
VkResult VKAPI_CALL MapMemory(VkDevice d, VkDeviceMemory m, VkDeviceSize o, VkDeviceSize t, VkMemoryMapFlags f, void **p) {
    VkResult r = real.MapMemory(d, m, o, t, f, p);
    if (!r) { std::lock_guard<std::mutex> l(my_mutex); changes++; memories[m].p = (uint8_t *)*p - o; }
    return r;
}
void VKAPI_CALL UnmapMemory(VkDevice d, VkDeviceMemory m) { { std::lock_guard<std::mutex> l(my_mutex); changes++; memories[m].p = nullptr; } real.UnmapMemory(d, m); }
void VKAPI_CALL CmdCopyBuffer(VkCommandBuffer c, VkBuffer a, VkBuffer b, uint32_t k, const VkBufferCopy *r) {
    if (camera_running()) {
        std::lock_guard<std::mutex> l(my_mutex);
        auto *q = lookup(buffers, a), *w = lookup(buffers, b);
        auto *m = q && w && w->cache && !q->cache ? lookup(memories, q->m) : nullptr;
        if (m && m->p) { auto &v = copied[b]; for (uint32_t i = 0; i < k; i++) v.push_back({r[i].dstOffset, r[i].size, m->p + q->o + r[i].srcOffset}); }
    }
    real.CmdCopyBuffer(c, a, b, k, r);
}

static void frame_view(const List &l) {
    const VkViewport &v = l.viewport[0]; if (std::fabs(v.maxDepth - v.minDepth) < 1e-4f) return;
    int i = 0; for (; i < has_framings; i++) if (auto &e = framings[i]; e.z == l.image[l.z] && e.w == l.w && !memcmp(&e.v, &v, sizeof v)) break;
    if (i == has_framings) { if (i == 8) return; framings[has_framings++] = {l.w, l.h, l.image[l.z], v}; }
    Framing &e = framings[i]; e.votes++;
    if (e.w > framing.w || (e.w == framing.w && e.votes > framing.votes)) framing = e;
}

static uint32_t mark_of(const List &l) { return (uint32_t)(l.indices.b ? blend((uint64_t)l.indices.b ^ blend(l.indices.o + 1)) : blend((uint64_t)l.pipe)); }
void camera_notify(List &l, VkDescriptorUpdateTemplate t) { l.mark = mark_of(l); l.sieved = skip & l.mark; if (l.z >= 0 && !l.outside && !l.sieved) __builtin_prefetch(&near[blend((uint64_t)t) & (NEAR - 1)]); }
void camera_push(List &l, VkDescriptorUpdateTemplate t, const void *data) {
    if (l.z < 0 || l.outside || l.sieved) { l.raw = nullptr; return; }
    static Rnd a{1}; copies++; measure(Copying, a, [&] { l.raw = copy(t, data, l.blocks) ? &l.blocks : nullptr; });
}
static void sync_raw_epoch() {
    uint32_t ep = cam_epoch.load(std::memory_order_acquire);
    if (raw_epoch != ep) {
        for (auto &r : raws) r = {};
        raw_n = 0;
        raw_epoch = ep;
    }
}
void camera_fill(VkDescriptorSet s, VkDescriptorUpdateTemplate t, const void *data) {
    sync_raw_epoch();
    static thread_local Rnd a{2};
    copies++;
    measure(Copying, a, [&] { RawBlocks &c = raws[raw_n & 7]; if (copy(t, data, c)) c.s = s, raw_n++; });
}
void camera_template(VkDescriptorUpdateTemplate t, const Template &p) {
    Near *c = gap(t); if (!c->t && near_n >= NEAR * 3 / 4) return;
    if (!c->t) near_n++;
    c->n = 0; c->found = !p.blocks.empty();
    for (int i = 0; i < p.vertices && c->n < 13; i++) if (p.vertex[i].start < 65536) c->v[c->n++] = {(uint16_t)p.vertex[i].start, (uint16_t)p.vertex[i].slot};
    __atomic_store_n(&c->t, t, __ATOMIC_RELEASE);
}
void camera_bind(List &l, VkDescriptorSet s) {
    sync_raw_epoch();
    l.raw = nullptr; l.mark = mark_of(l); l.sieved = false;
    for (uint32_t i = 1; i <= 8; i++) if (auto &c = raws[(raw_n - i) & 7]; c.s == s) { l.raw = &c; break; }
}

const Path &camera_path() { return path; }
void note_bridge(long n_, const float *e, int how_many, bool found, bool still, int stretch) {
    if (done_n >= requests || !open_diary()) return;
    fprintf(diary, "E|%ld|%d|%d|%d", n_, found, still, stretch); for (int i = 0; i < how_many; i++) fprintf(diary, "|%.9g", e[i]); fputc('\n', diary);
}
static void with_few() {
    if (frame - fills <= 8 || short_scene.photo == frame) { if (short_scene.photo != frame) short_scene.consecutive = 0; return; }
    std::vector<decltype(vote::Sample::id)> seen_ids; for (auto &m : samples) if (std::find(seen_ids.begin(), seen_ids.end(), m.id) == seen_ids.end()) seen_ids.push_back(m.id);
    std::sort(seen_ids.begin(), seen_ids.end());
    const bool whole_sc = framing.z && framing.w == final_w && framing.h == final_h && std::fabs(framing.v.width) >= framing.w && std::fabs(framing.v.height) >= framing.h;
    const bool same = whole_sc && samples.size() >= 3 && short_scene.photo + 2 >= frame && short_scene.z == framing.z && short_scene.m == seen_ids;
    const long before = short_scene.n; short_scene.consecutive = same ? short_scene.consecutive + 1 : 0; short_scene.m = seen_ids; short_scene.n = n; short_scene.photo = frame; short_scene.z = framing.z;
    if (short_scene.consecutive < 2 && !(jitter_on && whole_sc)) return;
    Path c; c.n = n; c.photo = frame; c.before = short_scene.consecutive >= 2 ? before : -1; for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) c.p[i][j] = i == j;
    c.a = samples[0].a; c.b = samples[0].b; c.convention = convention[1] > convention[2] + convention[3] ? 1 : 2; c.z = framing.z; c.w = framing.w; c.h = framing.h; c.v = framing.v; c.tx = jitter_on ? tx : 0; c.ty = jitter_on ? ty : 0; c.foreign = false;
    if (short_scene.consecutive >= 2) measure_path(c), of_few = frame; else c.valid = false;
    path = c; good_one = frame; ++(short_scene.consecutive >= 2 ? stats.few_enter : stats.few_leave);
}
void camera_cut(const char *per) {
    if (!cfg.camera || !draws) return;
    const double t0 = tick(); const long owns_ = draws;
    const bool sparse = samples.size() < FEW_SAMPLES; stats.sparse_n += sparse && samples.size() >= 3 && final_w && framing.w == final_w && framing.h == final_h && std::fabs(framing.v.width) >= framing.w && std::fabs(framing.v.height) >= framing.h;
    if (!sparse) fills = frame, short_scene.consecutive = 0; else if (cfg.title & 1 && final_w && (samples.size() >= 3 || (jitter_on && !samples.empty()))) with_few();
    const Chunk *pair = nullptr; vote::Result v; vote::Advance av; bool rel = false;
    v.samples = (int)samples.size(); bool inherits = false;
    if (cfg.bridge && !sparse) {
        std::sort(samples.begin(), samples.end(), [](const vote::Sample &a, const vote::Sample &b) { return a.k < b.k; });
        std::sort(places.begin(), places.end(), [](const vote::Place &a, const vote::Place &b) { return a.k < b.k; });
        const long wants = scene_stored(); int mutual_n = 0; auto enough = [&](int k) { return k >= (int)FEW_SAMPLES && k * 4 >= (int)samples.size(); };
        if (wants >= 0) for (auto &q : chunks) if (q.n == wants && enough(vote::mutual_n(q.m, samples))) pair = &q;
        for (int i = 0; i < 6 && !pair && wants < 0; i++) { const Chunk &q = chunks[(chunk + 5 - i) % 6]; const int k = q.n < 0 ? 0 : vote::mutual_n(q.m, samples); if (k > mutual_n) mutual_n = k; if (enough(k)) pair = &q; }
        if (!pair) { mutual_n = 0; for (int i = 0; i < 6; i++) if (const Chunk &q = chunks[(chunk + 5 - i) % 6]; q.n >= 0) if (int k = vote::mutual_n(q.m, samples); k > mutual_n) mutual_n = k, pair = &q; }
        static const std::vector<vote::Sample> none;
        v = vote::stats(pair ? pair->m : none, samples, framing.w ? framing.w : 960, nullptr, true);
        bool valid = pair && v.mates >= (int)FEW_SAMPLES && v.votes * 3 >= v.mates;
        const vote::Bridge raw = v.p; const double near_d = std::fabs(v.b) > 1e-9 ? std::fabs(v.b) : .1;
        const bool spent = path.n >= 0 && path.n == wants, is_own = spent && valid; const long from_before_d = cut_big.draws;
        if (const long so_far = frame - path.photo; !is_own && so_far >= 0 && so_far <= 1) for (auto &q : chunks) if (q.n == path.n) {
            const size_t m = samples.size(), g = q.m.size(); const bool small = draws * 2 <= cut_big.draws; if (!small && (so_far || m > g)) break;
            const vote::Result w = pair == &q ? v : vote::stats(q.m, samples, framing.w ? framing.w : 960, nullptr, true);
            static const vote::Bridge still_bridge = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}}; const double z = std::fabs(w.b) > 1e-9 ? std::fabs(w.b) : .1;
            if (w.mates >= 3) inherits = (small || (size_t)w.mates * 2 <= g) && w.votes * 3 >= w.mates * 2 && vote::same(vote::fingerprint(w.p, z), vote::fingerprint(still_bridge, z), w.tol);
            else inherits = valid ? path.valid && vote::same(vote::fingerprint(v.p, near_d), vote::fingerprint(cut_big.p, near_d), v.tol) : small;
            break;
        }
        if (valid && !inherits) {
            const vote::Sample *c = nullptr; for (auto &m : pair->m) if (m.s == v.g[0].s) { c = &m; break; }
            const bool cr = c && vote::relative(*c); if (cr) cut_last_cr = frame; if (c) around = cr || frame - cut_last_cr < 120;
            if (cr) {
                rel = true; const size_t knew = with_camera.size(); av = vote::advance(pair->l, places, with_camera, opened > 0);
                cut_poor = !with_camera.empty() && av.mates < 24 ? cut_poor + 1 : 0;
                if (knew && with_camera.size() > knew) { wait = 61; LOG_VERBOSE("camera: the advance is read in %zu spots, before in %zu", with_camera.size(), knew); }
                if (cut_poor > 1 && !opened && with_camera.size() < 8 && frame - has_opened >= wait) opened = 4, has_opened = frame, wait = std::min(976l, wait * 2);
                if (av.votes) { no_advance = 0; const double *f[3] = {c->x, c->y, c->w}; for (int i = 0; i < 3; i++) v.p.m[i][3] -= f[i][0] * av.d[0] + f[i][1] * av.d[1] + f[i][2] * av.d[2]; }
                else { valid = false; if (!with_camera.empty() && ++no_advance > 30) { no_advance = 0; with_camera.clear(); } }
            }
        }
        Path c; c.n = n; c.photo = frame; c.before = pair ? pair->n : -1; memcpy(c.p, v.p.m, sizeof c.p); c.a = v.a; c.b = v.b; c.convention = convention[1] > convention[2] + convention[3] ? 1 : 2; c.z = framing.z; c.w = framing.w; c.h = framing.h; c.v = framing.v; c.tx = (jitter_on ? tx : 0) + (own_has ? own[0] * c.v.width / 2 : 0); c.ty = (jitter_on ? ty : 0) + (own_has ? own[1] * c.v.height / 2 : 0); c.foreign = own_has; stats.own_read += own_has;
        if (valid) measure_path(c);
        if (inherits) { stats.inherited++; stats.late_batches += path.n == scene_stored(); if (path.valid) good_one = frame; } else {
        path = c; cut_big = {raw, draws}; ++(c.valid ? stats.with_bridge : stats.no_bridge); if (own_has && c.valid) with_own = frame; if (own_has) foreign_spots[n_foreign++ & 15] = {own[0] * c.v.width / 2, own[1] * c.v.height / 2}; stats.still_n += c.valid && c.still; stats.own_still += own_has && c.valid && c.still; stats.only_rotate += c.valid && c.rotates && !c.still; if (valid && !c.valid) stats.shot_cuts++; }
        if (valid && !inherits) good_one = frame;
        if (spent && owns_ * 2 <= from_before_d) { stats.own_batches += !inherits; if (cut_spent_said_n++ < 40) LOG_VERBOSE("camera: short chunk after storing (%s): n %ld, %ld draws of %ld, %d samples, %d pairs, %d votes, %s, %s; frame %ld, stored one %ld, cut %ld", per, n, owns_, from_before_d, v.samples, v.mates, v.votes, inherits ? "inherits" : "alone", valid ? "valid" : "not valid", frame, wants, cut_at); }
        if (built && valid && !inherits) {
            const vote::Fingerprint h = vote::fingerprint(v.p, std::fabs(v.b)); float m = 0; for (int i = vote::POINTS; i < vote::POINTS * 2; i++) m = std::max(m, std::fabs(h.v[i]) * framing.w / 2); peak = std::max(peak, m);
            if (peak > 1 && m < peak * .6f) { LOG_VERBOSE("camera: slowing down (%.2f of %.2f px), %d captures requested", m, peak, built); requests = built; built = 0; done_n = 0; }
        }
    } else if (!sparse) good_one = frame;
    TRACE("cut %s: n %ld, %ld draws, %zu samples, %s%s, at %ux%u, jitter %d", per, n, owns_, samples.size(), sparse ? "sparse" : inherits ? "inherits" : "own", path.valid ? "" : " no bridge", framing.w, framing.h, jitter_on);
    if (!sparse && !inherits) stats.chunks++;
    if (open_diary()) write_chunk(per, v, av, pair, rel), write_cards(n, pair ? pair->n : -1, !sparse && (v.mates < (int)FEW_SAMPLES || v.mates * 2 < v.samples)), write_draws(n, !sparse && pair && v.mates * 2 < v.samples);
    uint32_t late_n = 0; for (int i = 0; i < 6 && !late_n && !inherits; i++) if (auto &q = chunks[(chunk + 5 - i) % 6]; q.n >= 0) late_n = vote::is_late(q.r, v);
    if (cfg.vetoes && path.valid && !sparse && !inherits && v.votes) { bool d = false; int found = 0; for (auto &q : chunks) if (q.n >= 0 && q.r.votes) found++, d = d || vote::said(q.r, v); if (found > 1 && !d) for (uint32_t s : v.say) if (s) late_spots[s].fresh++; }
    if (bool before = late_n && late_spots[late_n].is_vetoed(); late_n && (late_spots[late_n].late_n++, !before && late_spots[late_n].is_vetoed())) { LOG_VERBOSE("camera: spot %u+%u brings the previous camera (%d times, and %d something new)", late_n >> 14, late_n & 16383, late_spots[late_n].late_n, late_spots[late_n].fresh); for (auto &q : chunks) { q.n = -1; q.m.clear(); } samples.clear(); }
    else if (late_n && cut_late_said_n++ < 12) LOG_VERBOSE("camera: spot %u+%u was read with the previous camera: %d so far, and %d something new", late_n >> 14, late_n & 16383, late_spots[late_n].late_n, late_spots[late_n].fresh);
    if (samples.size() >= FEW_SAMPLES && inherits) { Chunk &q = chunks[chunk]; q.r = v; q.m.swap(samples); q.l.swap(places); q.n = n; chunk = (chunk + 1) % 6; }
    else if (samples.size() >= FEW_SAMPLES) { cut_with_scene = frame; Chunk &q = chunks[chunk]; q.r = v; q.m.swap(samples); q.l.swap(places); q.n = n; chunk = (chunk + 1) % 6; full++; if (opened) opened--; else if (around) {
        const size_t k = q.l.size(), few = with_camera.empty() ? 128 : 45, many = with_camera.empty() ? 512 : 110; if (k > many) grid_l = std::min(256u, grid_l * 2); else if (k < few && grid_l > 1) grid_l /= 2; } }
    size_t most = 0; for (auto &q : chunks) if (q.n >= 0) most = std::max(most, q.m.size());
    const long base_l = std::max(24, cfg.sieve * 3 / 8); uint32_t adjust = 1; while (adjust < 32u && draws > base_l * (long)adjust) adjust *= 2;
    const uint32_t cap = !cfg.sieve ? 1 : frame < no_sieve ? sieve_cap : 32, wants = std::min<uint32_t>(cap, adjust);
    if (!sparse && !inherits) cut_weak = sieve > 1 && marks.size() < 8 ? cut_weak + 1 : 0;
    if (draws >= 24) cut_fewer = wants < sieve ? cut_fewer + (sparse ? 15 : 1) : 0;
    if (sparse ? draws > cfg.sieve : good_one != frame) cut_silent++; else if (!sparse) cut_silent = 0;
    const uint32_t before = sieve;
    if (sieve > 1 && ((!sparse && !inherits && marks.size() < 4) || cut_silent > 6)) { no_sieve = frame + 300, grid *= sieve, grid_l = std::min(256u, grid_l * sieve), sieve = sieve_cap = 1, cut_silent = 0; }
    else if (cut_weak >= 4) no_sieve = frame + 300, grid *= 2, grid_l = std::min(256u, grid_l * 2), sieve /= 2, sieve_cap = sieve, cut_weak = 0;
    else if (full - cut_touched >= 6 && wants > sieve) sieve *= 2, grid = std::max(1u, grid / 2), grid_l = std::max(1u, grid_l / 2), cut_touched = full;
    else if (cut_fewer >= 60) sieve /= 2, grid *= 2, grid_l = std::min(256u, grid_l * 2), cut_touched = full, cut_fewer = 0;
    if (sieve != before) LOG_VERBOSE("camera: looking at the draws of 1 of every %u objects (%ld draws, %zu in the sample)", sieve, draws, marks.size());
    marks.clear();
    if (search_due) {
        cut_cameras += views_in_review; cut_shifted_n += moved_n; stats.lens_reviews++;
        if (moved_n) alert_until = frame + 120;
        if (cut_shifted_n >= 2 && cut_shifted_n * 48 >= cut_cameras) { if (own_until < frame) LOG_VERBOSE("camera: the game already moves the lens (%ld of %ld): no jitter of ours", cut_shifted_n, cut_cameras); own_until = frame + 1800; }
        if (cut_shifted_n && cut_shifted_n >= 2 && cut_shifted_n * 48 >= cut_cameras) trust.store(frame + TRUST, std::memory_order_relaxed);
        if (cut_shifted_n && cut_shifted_n * 64 >= cut_cameras) muted = 0; else if (views_in_review) muted++;
        if (cut_cameras >= 256) cut_cameras /= 2, cut_shifted_n /= 2;
        views_in_review = moved_n = 0;
    }
    if (full - cut_touched >= 6) { if (most > 64) grid *= 2, cut_touched = full; else if (most < 24 && grid > 1) grid /= 2, cut_touched = full; }
    if (frame - cut_with_scene > 120) muted = 0;
    if (frame - cut_with_scene > 6 && grid > 1) grid /= 2, cut_with_scene = frame;
    if (!sparse) for (auto &s : spots) s.votes -= s.votes / 8 + 1;
    for (auto &s : spots) if (auto *k = lookup(late_spots, s.name()); k && k->is_vetoed()) s.votes = 0;
    std::sort(spots.begin(), spots.end(), [](const Spot &a, const Spot &b) { return a.votes != b.votes ? a.votes > b.votes : a.start < b.start; });
    while (spots.size() > 16 || (!spots.empty() && spots.back().votes <= 0)) spots.pop_back();
    if (search_due && !sparse) cut_review = frame;
    search_due = frame - good_one >= 4 || frame - cut_review >= (cfg.jitter && own_until < frame && (muted < LISTEN || frame < alert_until) ? 8 : 61);
    skip = search_due ? 0 : sieve - 1;
    cut_lost = sparse ? cut_lost + 1 : 0;
    if (cut_lost > 8 && (cut_lost & 15) >= 2 && cfg.sieve && draws * 4 > cfg.sieve) skip = ~0u;
    n++; lap++; cut_at = frame;
    samples.clear(); places.clear(); kinds.clear(); views_.clear(); if (diary && has_framings > 1) { fprintf(diary, "E|%ld", n); for (int i = 0; i < has_framings; i++) { auto &e = framings[i]; ZBuffer *z = lookup(zbufs, e.z); fprintf(diary, "|%u,%d,%d,%g,%g,%g,%d", e.w, z ? (int)z->format : 0, e.votes, e.v.width, e.v.minDepth, e.v.maxDepth, e.z == framing.z); } fputc('\n', diary); }
    stats.jittered += jitter_on; own_has = false; own_check = 0; own[0] = own[1] = 0; if (own_until < frame) gaps.clear(); framing = {}; has_framings = 0; jitter_on = captured = false; std::fill(convention, convention + 4, 0);
    draws = read_count = blind = by_copy = direct_n = 0;
    sum(Cutting, tick() - t0, 500); cut_so_far += us; cut_count_p += stopped; us = stopped = 0; if (cut_so_far > 100) { stats.camera_us += (long)cut_so_far; cut_so_far -= (long)cut_so_far; } if (cut_count_p > 100) { stats.camera_stopped_us += (long)cut_count_p; cut_count_p -= (long)cut_count_p; }
    std::atomic<long> *cu[5] = {&stats.cam_copy_us, &stats.cam_name_us, &stats.cam_look_us, &stats.cam_cut_us, &stats.jitter_us}; for (int i = 0; i < 5; i++) if (by_part[i] > 100) { const long k = (long)by_part[i]; *cu[i] += k; by_part[i] -= k; }
    if (clock_us > 100) { const long k = (long)clock_us; stats.cam_clock_us += k; clock_us -= k; } stats.cam_copies += copies; stats.cam_names += names; stats.jitter_draws += askable; stats.jitter_pipes += questions; copies = names = questions = askable = 0;
}
static const long RESTS = 300;
void camera_present() {
    if (!cfg.camera) return;
    if (three) stats.draws_3d += three, three = 0;
    { const bool whole_now = whole.load(std::memory_order_relaxed) >= frame - 60 && frame - reduced.load(std::memory_order_relaxed) >= RESTS, only = cfg.brief && camera_foreign() && !blend_seen() && frame < trust.load(std::memory_order_relaxed), does = !cfg.brief || !(whole_now || only); aside.store(only, std::memory_order_relaxed); awake.store(does, std::memory_order_relaxed); stats.cam_rests += !does; }
    phase_due = true;
    if (cut_at != frame - 1 && cut_at != frame) camera_cut("present");
    { std::lock_guard<std::mutex> l(my_mutex); if (frame % 3 == 0) copied.clear(); }
    if (!cfg.diary) return;
    if (cfg.dump != requested) { requested = cfg.dump; requests = std::max(0, requested); built = std::max(0, -requested); peak = 0; done_n = 0; if (requests) LOG_VERBOSE("camera: %d captures requested", requests); }
    if (cfg.forget != forgotten) { forgotten = cfg.forget; spots.clear(); late_spots.clear(); with_camera.clear(); opened = 0, has_opened = -1000, wait = 61; around = false; for (auto &q : chunks) q.n = -1; good_one = -100; samples.clear(); search_due = true; if (open_diary()) fprintf(diary, "O|%ld|%.0f\n", n, now() / 1000); }
    if (!captures.empty() && (done_n >= requests || frame > last_capture + 60) && frame > last_capture + 12) write_captures();
}
static void capture(List &l) {
    if (done_n >= requests || captured || !framing.z || (samples.size() < FEW_SAMPLES && of_few + 2 < frame) || !open_diary()) return;
    ZBuffer *z = lookup(zbufs, framing.z); VkImage im[2]{}; Capture t{}; t.w = framing.w; t.h = framing.h; t.n = n;
    auto measure_im = [&](VkImage i, int k) { Image *m = lookup(images, i); if (m && m->ci.extent.width == t.w && m->ci.extent.height == t.h) { im[k] = i; t.f[k] = m->ci.format; t.t[k] = (size_t)t.w * t.h * bytes_color(t.f[k]); } };
    for (int i = 0; i < l.n_reads && !im[0]; i++) measure_im(l.read_image[i], 0);
    if (l.g && !l.g->leads) measure_im(l.g->image, 1);
    if ((!im[0] && !im[1]) || !z || z->w != t.w || z->h != t.h) { if (cap_warnings++ < 5) LOG_VERBOSE("camera: capture without color or depth (%d %d, %ux%u, reads %d)", im[0] != VK_NULL_HANDLE, z != nullptr, t.w, t.h, l.n_reads); return; }
    t.f[2] = z->format; t.t[2] = (size_t)t.w * t.h * 4;
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, t.t[0] + t.t[1] + t.t[2], VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
    if (real.CreateBuffer(device, &bi, nullptr, &t.b)) return;
    VkMemoryRequirements r; real.GetBufferMemoryRequirements(device, t.b, &r);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, (uint32_t)__builtin_ctz(r.memoryTypeBits)};
    if (need(&ai, &t.m) || real.BindBufferMemory(device, t.b, t.m, 0) || real.MapMemory(device, t.m, 0, VK_WHOLE_SIZE, 0, (void **)&t.p)) { LOG_VERBOSE("camera: no memory for the capture"); return; }
    barrier(l.c); VkDeviceSize o = 0;
    for (int i = 0; i < 3; o += t.t[i++]) if (t.t[i]) {
        VkBufferImageCopy x{o, 0, 0, {(VkImageAspectFlags)(i < 2 ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT), 0, 0, 1}, {0, 0, 0}, {t.w, t.h, 1}};
        real.CmdCopyImageToBuffer(l.c, i < 2 ? im[i] : framing.z, VK_IMAGE_LAYOUT_GENERAL, t.b, 1, &x);
    }
    barrier(l.c);
    captures.push_back(t); done_n++; captured = true; last_capture = frame;
}
void camera_in_final(List &l) { if (draws < (jitter_on && of_few + 3 >= frame ? 1 : 3)) return; if (l.pstate == PassState::Held) capture(l); final_w = l.g->w; final_h = l.g->h; if (covers_corner(l)) final_w = (uint32_t)lround(l.viewport[0].width), final_h = (uint32_t)lround(std::fabs(l.viewport[0].height)); camera_cut("final"); final_w = 0; path.final = l.g->image; }

static bool of_scene(const List &l) {
    if (l.z < 0 || l.w < 320 || l.h < 180 || !l.viewports) return false;
    if (const float p = (float)l.w / l.h; p < 1.2f || p > 2.6f) return false;
    const float a = l.viewport[0].width, b = std::fabs(l.viewport[0].height);
    return b > 0 && a / b >= 1.2f && a / b <= 2.6f && a >= l.w * .5f;
}
static void write_cards(long n_, long pair, bool fails) {
    if (fails) for (int k = 0; k < 2; k++) { const std::vector<Card> *q = nullptr; long from = n_; if (k) q = &cards; else for (auto &d : from_before) if (d.n >= 0 && d.n < n_ && d.f.size() >= 8 && (!q || d.n > from)) q = &d.f, from = d.n; if (!q) continue;
        fprintf(diary, "N|%ld|%d|%ld|%ld", n_, k, from, pair); for (auto &x : *q) fprintf(diary, "|%llx,%llx,%u,%u,%u", (unsigned long long)x.name & 0xffffffff, (unsigned long long)x.pipe, x.vertices, x.nth, x.spot); fputc('\n', diary); }
    auto &d = from_before[n_ % 6]; if (cards.size() >= 8) d.n = n_, d.f.swap(cards); cards.clear();
}
static void write_draws(long n_, bool fails) {
    auto &b = census_draws[census_v], &a = census_draws[census_v ^ 1];
    if (fails && a.size() > 200 && b.size() > 200 && census_n < 24) { census_n++; for (int k = 0; k < 2; k++) { fprintf(diary, "L|%ld|%d", n_, k); for (auto &x : k ? b : a) fprintf(diary, "|%llx,%llx,%x,%x,%u,%u", (unsigned long long)x.pipe, (unsigned long long)x.ib, x.o, x.start, x.vertices, x.sieved); fputc('\n', diary); } }
    if (b.size() > 200) census_v ^= 1; census_draws[census_v].clear();
}
struct Mark { std::atomic<uint32_t> *s; uint32_t stamp; uint64_t whole; };
#ifndef MARK_BITS
#define MARK_BITS ~7u
#endif
static Mark mark_of(VkPipeline p) { const uint64_t h = blend((uint64_t)p), row = h >> 41 & 127; const uint32_t stamp = (uint32_t)h & MARK_BITS; return {seen_n[row].x, stamp, row << 32 | stamp}; }
void pipe_born(VkPipeline p, bool born) {
    const Mark m = mark_of(p); for (int i = 0; i < 8; i++) if ((m.s[i].load(std::memory_order_relaxed) & ~7u) == m.stamp) m.s[i].store(0, std::memory_order_relaxed);
    if (born) marked[m.whole]++; else if (auto i = marked.find(m.whole); i != marked.end() && --i->second <= 0) marked.erase(i);
}
static uint32_t the_pipe(VkPipeline p, bool with_lock) {
    const Mark m = mark_of(p); auto *s = m.s;
    { uint32_t r = 0; for (int i = 0; i < 8; i++) { const uint32_t y = s[i].load(std::memory_order_relaxed); r |= (y & ~7u) == m.stamp ? y & 7u : 0; } if (r) return r & 4 ? r : 0; }
    std::unique_lock<std::mutex> k(mtx, std::defer_lock); if (!with_lock) k.lock();
    const Pipe *t = lookup(pipes, p); if (!t) return 0;
    const uint32_t says = t->uses & 1 ? 4 | (t->convention & 3) : 0;
    if (auto i = marked.find(m.whole); i != marked.end() && i->second == 1) { int h = -1; for (int k_ = 0; k_ < 8 && h < 0; k_++) if (!s[k_].load(std::memory_order_relaxed)) h = k_; if (h < 0) h = ++pipe_nth & 7; s[h].store(m.stamp | (says ? says : 1), std::memory_order_relaxed); }
    stats.jitter_looks += !with_lock; return says;
}
bool camera_jitter(float &x, float &y) {
    std::lock_guard<std::mutex> g(my_mutex); if (!own_has) { x = path.tx; y = path.ty; return path.photo == frame && path.foreign; }
    x = (jitter_on ? tx : 0) + own[0] * framing.v.width / 2; y = (jitter_on ? ty : 0) + own[1] * framing.v.height / 2; return framing.v.width != 0;
}
void camera_draw(List &l, uint32_t vertices) {
    l.outside = !of_scene(l);
    if (cfg.journal && !l.outside && vertices > 6 && l.pstate < PassState::Big) { if (l.asked != l.pipe) l.asked_looks = the_pipe(l.pipe, false) != 0, l.asked = l.pipe; three += l.asked_looks; }
    if (l.outside || (!l.raw && !l.sieved)) return;
    if (diary) { std::lock_guard<std::mutex> g(my_mutex); if (census_draws[census_v].size() < 4096) census_draws[census_v].push_back({(uint64_t)l.pipe, (uint64_t)l.indices.b, (uint32_t)l.indices.o, (uint32_t)l.start, vertices, (uint32_t)l.sieved}); }
    if (!draws++ && phase_due) {
        phase++; phase_due = false; jitters = cfg.jitter && scene_alive() && (own_until < frame ? muted >= LISTEN || of_few + 2 >= frame : cfg.noblend >= 2 && blend_removed()) && path.valid; tx = (phase ^ phase >> 1) & 1 ? .25f : -.25f; ty = phase & 1 ? .25f : -.25f;
        if (cfg.spots && scene_quarters()) { static const uint8_t B[16] = {0, 10, 2, 8, 5, 15, 7, 13, 1, 11, 3, 9, 4, 14, 6, 12}; tx = ((B[phase & 15] & 3) + .5f) / 4 - .5f; ty = ((B[phase & 15] >> 2) + .5f) / 4 - .5f; }
        if (jitters && own_until >= frame && cfg.noblend >= 3) jitters = complete(tx, ty, scene_side());
    }
    if (!l.raw && l.start) return;
    uint64_t name;
    static Rnd rnd{3}; names++; uint32_t nth = 0;
    measure(Naming, rnd, [&] { const uint64_t k0 = l.start ? blend((uint64_t)l.indices.b ^ (uint64_t)vertices << 40) + blend(l.indices.o * 31 + l.start) : blend((uint64_t)l.pipe ^ (uint64_t)vertices << 40); auto &vz = times[k0 & 4095]; if (vz.g != (uint16_t)lap) vz = {(uint16_t)lap, 0}; name = blend(k0 + ++vz.n); nth = vz.n; });
    if (!l.raw) return;
    const bool own_ = !(l.mark & (sieve - 1)), due = own_ && !(name & (grid - 1)), situate = own_ && cfg.bridge && around && (with_camera.empty() || places.size() < 256u) && !(name & (grid_l - 1));
    const bool skim = search_due && !((draws + n) & 7);
    const bool reads_its_own = reads_own() && own_until >= frame && !own_has && own_check < 24 && !gaps.empty();
    if (!due && !situate && !skim && !reads_its_own) return;
    Measurement measurement(Looking, cfg.report ? 1 : 0, 60);
    std::lock_guard<std::mutex> k(mtx);
    const uint32_t q = the_pipe(l.pipe, true);
    if (!q) return;
    const RawBlocks &b = *l.raw;
    const float pv = l.viewport[0].width / l.viewport[0].height, p2 = pv * pv, i2 = cfg.bars ? camera::stretched(l.viewport[0].x, l.viewport[0].y, l.viewport[0].width, l.viewport[0].height, (float)l.w, (float)l.h) : (float)l.w / l.h * ((float)l.w / l.h); const bool other = std::fabs(p2 / i2 - 1) > .02f;
    std::lock_guard<std::mutex> g(my_mutex);
    bool done = false;
    if (reads_its_own) for (int i = 0; i < b.n && !own_has; i++) for (auto &u = b.b[i]; auto &s : gaps) if (s.dim == u.t) {
        const uint8_t *p = where(u); if (!p) break;
        alignas(16) float m[16]; memcpy(m, p + s.start, 64); own_check++; read_count++;
        if ((camera::shape(m, s.order, p2) || (other && camera::shape(m, s.order, i2))) && camera::moved(m, s.order, l.viewport[0].width, l.viewport[0].height)) { camera::center(m, s.order, own); own_has = true; break; }
    }
    if (!due && !situate && !skim) return;
    for (int i = 0; i < b.n; i++) {
        auto &u = b.b[i];
        if (u.t < 64) continue;
        if (due && !done) for (auto &s : spots) if (s.dim == u.t) {
            auto &current = draw_recent[(blend((uint64_t)u.b ^ (uint64_t)u.o << 20) + s.start / 16) & 15];
            if (current.n != n || current.b != u.b || current.o != u.o || current.start != s.start) {
                const uint8_t *p = where(u); if (!p) { blind++; break; }
                memcpy(current.m, p + s.start, 64); read_count++; current.b = u.b; current.o = u.o; current.start = s.start; current.n = n;
                current.valid = (camera::shape(current.m, s.order, p2) || (other && camera::shape(current.m, s.order, i2))) && !camera::lens(current.m, s.order);
                if (current.valid && reads_own() && own_until >= frame && camera::moved(current.m, s.order, l.viewport[0].width, l.viewport[0].height)) { float d[2]; camera::center(current.m, s.order, d); camera::center_of(current.m, s.order, d); if (!own_has) own[0] = d[0], own[1] = d[1], own_has = true; }
            }
            if (!current.valid) continue;
            s.votes++; done = true; record(current.m, l, s);
            if (sieve > 1 && marks.size() < 8 && std::find(marks.begin(), marks.end(), l.mark) == marks.end()) marks.push_back(l.mark);
            samples.push_back(vote::sampled(name, current.m, s.order, s.name())); if (diary && cards.size() < 256) cards.push_back({name, (uint64_t)l.pipe, vertices, nth, (uint32_t)s.name()}); convention[q & 3]++;
            frame_view(l);
            break;
        }
        if (skim && u.t <= 512) {
            auto &y = draw_seen[blend((uint64_t)u.b ^ (uint64_t)u.o << 20) & 255];
            if (y.b != u.b || y.o != u.o || y.n != n) { if (y = {u.b, u.o, n}; const uint8_t *p = where(u)) { stats.lens_blocks++;
                alignas(16) float m[128]; const size_t t = (size_t)u.t; memcpy(m, p, t); bool yes = false;
                for (size_t o = 0; o + 64 <= t && !yes; o += 16) for (int step : {1, 4}) if (camera::shape(m + o / 4, step, p2) || (other && camera::shape(m + o / 4, step, i2))) { stats.lens_cameras++, views_in_review++; if (camera::moved(m + o / 4, step, l.viewport[0].width, l.viewport[0].height)) { yes = true; if (cfg.own || cfg.noblend) { Gap *h = nullptr; for (auto &x : gaps) if (x.dim == u.t && x.start == o && x.order == step) h = &x; if (h) h->votes++; else if (gaps.size() < 8) gaps.push_back({u.t, (uint32_t)o, step, 1}); }
                    if (draw_skim_said_n++ < 24) LOG_VERBOSE("camera: lens shifted %.3f px (draw %ld, block of %zu at %zu)", camera::shifted(m + o / 4, step, l.viewport[0].width, l.viewport[0].height), draws, t, o); } }
                moved_n += yes; stats.lens_moved += yes;
            } else stats.lens_blind++; }
        }
        if (skim && kinds[(uint64_t)u.slot << 40 | u.t]++ < 1) {
            const uint8_t *p = where(u); if (!p) { blind++; continue; }
            const size_t t = std::min<size_t>(u.t, CAP); alignas(16) float m[CAP / 4]; memcpy(m, p, t); read_count++;
            for (size_t o = 0; o + 64 <= t; o += 16) {
                int w = camera::looks(m + o / 4, p2); if (!w && other) w = camera::looks(m + o / 4, i2); if (!w) continue;
                bool this_one = false; for (auto &s : spots) if (s.dim == u.t && s.start == o && s.order == w) { s.votes++; this_one = true; }
                if (!this_one && spots.size() < 64) { const Spot x{u.t, (uint32_t)o, w, 1000}; if (auto *k = cfg.vetoes ? lookup(late_spots, x.name()) : nullptr; !k || !k->is_vetoed()) spots.push_back(x); }
            }
        }
    }
    if (situate) for (int i = 0, q = 0; i < b.n && q < 6; i++) {
        auto &u = b.b[i]; if (u.t > 1024) continue;
        auto spot = [&](size_t o) { return (uint32_t)(u.slot & 127) << 25 | (uint32_t)u.t << 14 | (uint32_t)o; };
        const bool all_spots = with_camera.empty() || opened; if (!all_spots) { bool fits = false; for (uint32_t s : with_camera) fits |= s >> 14 == spot(0) >> 14; if (!fits) continue; }
        const uint8_t *p = where(u); if (!p) continue;
        alignas(16) float m[256]; const size_t t = (size_t)u.t; if (all_spots) memcpy(m, p, t);
        for (size_t o = 0; o + 48 <= t && q < 6; o += 16) {
            if (!all_spots) { if (std::find(with_camera.begin(), with_camera.end(), spot(o)) == with_camera.end()) continue; memcpy(m + o / 4, p + o, 48); }
            if (const float *w = m + o / 4; vote::positioned(w)) { places.push_back({blend(name ^ spot(o)), spot(o), {w[3], w[7], w[11]}}); q++; }
        }
        read_count++;
    }
}
long camera_with_own() { return with_own; }
bool camera_aside() { return aside.load(std::memory_order_relaxed); }
bool camera_foreign() { return cfg.jitter && !cfg.own && !blend_removed() && own_until >= frame; }
void camera_source(VkImage i) { int k = 0; for (int j = 0; j < 4; j++) { if (sources[j].i == i) { k = j; break; } if (sources[j].photo < sources[k].photo) k = j; } sources[k] = {i, frame}; }
bool camera_with_part(const List &l) { return l.w == path.w && l.h == path.h && (std::fabs(path.v.width) + 1 < path.w || std::fabs(path.v.height) + 1 < path.h); }
bool camera_is_source(VkImage i) { for (auto &f : sources) if (f.i == i && f.photo + 8 > frame) return true; return false; }
void camera_shake(List &l, uint32_t vertices) {
    bool wants = false;
    if (l.source && cfg.hud && jitter_on && l.pstate < PassState::Big && l.w == framing.w && l.h == framing.h) {
        if (l.asked != l.pipe) { l.asked_looks = the_pipe(l.pipe, false) != 0; l.asked = l.pipe; }
        wants = (l.z < 0 || !l.asked_looks) && only_textures(l);
        if (wants) { stats.huds++; if (hud_said_n++ < 3) LOG_VERBOSE("hud: a draw of %u vertices, on top of the scene, jitters with it", vertices); }
    }
    if (jitters && l.pstate < PassState::Big && vertices > 6 && !l.outside) {
        static Rnd rnd{4};
        measure(Jittering, rnd, [&] {
            if (l.asked != l.pipe) { l.asked_looks = the_pipe(l.pipe, false) != 0; l.asked = l.pipe; questions++; } wants = l.asked_looks; });
        askable++;
    }
    if (wants == l.jitter_set) return;
    VkViewport v[MAX_VIEWPORTS]; std::copy(l.viewport, l.viewport + l.viewports, v);
    if (wants) { jitter_on = true; for (uint32_t i = 0; i < l.viewports; i++) { v[i].x += tx; v[i].y += ty; } }
    if (l.used_viewport_count) real.CmdSetViewportWithCount(l.c, l.viewports, v);
    else real.CmdSetViewport(l.c, 0, l.viewports, v);
    l.jitter_set = wants; if (l.clipped || (wants && cfg.bars)) camera_clip(l);
}
void camera_clip(List &l) {
    VkRect2D r[MAX_VIEWPORTS]; bool inside = false; std::copy(l.scissor, l.scissor + l.scissors, r);
    for (uint32_t i = 0; l.jitter_set && i < std::min(l.scissors, l.viewports); i++) {
        const VkViewport &v = l.viewport[i]; const long x0 = lround(v.x), y0 = lround(std::min(v.y, v.y + v.height)), x1 = lround(v.x + v.width), y1 = lround(std::max(v.y, v.y + v.height)); if (x0 <= 0 && y0 <= 0 && x1 >= (long)l.w && y1 >= (long)l.h) continue;
        const long a = std::max<long>(r[i].offset.x, x0), b = std::max<long>(r[i].offset.y, y0), p = std::min<long>((long)r[i].offset.x + r[i].extent.width, x1), q = std::min<long>((long)r[i].offset.y + r[i].extent.height, y1);
        r[i] = {{(int32_t)std::max(a, 0l), (int32_t)std::max(b, 0l)}, {(uint32_t)std::max(p - std::max(a, 0l), 0l), (uint32_t)std::max(q - std::max(b, 0l), 0l)}}; inside = true;
    }
    if (inside || l.clipped) {
        if (l.used_scissor_count) real.CmdSetScissorWithCount(l.c, l.scissors, r);
        else real.CmdSetScissor(l.c, 0, l.scissors, r);
    }
    l.clipped = inside;
}
bool camera_reads(const Block &b, uint32_t start, float &o) { std::lock_guard<std::mutex> g(my_mutex); if (start + 4 > b.t) return false; const uint8_t *p = where(b); if (!p) return false; memcpy(&o, p + start, 4); return true; }
