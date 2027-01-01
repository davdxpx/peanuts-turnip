// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 7, piece 1: the travel journal (scaler_log). Only active in non-CLEAN debug builds.
#include "state.h"
#ifndef CLEAN
#include <algorithm>
#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
namespace {
constexpr uint32_t FIT = 256, FW = 480, FH = 270; constexpr long ENOUGH = 30;
enum Cause { NOTHING, ASIDE, NO_CAMERA, FEW_DRAWS, NOT_REACHING, NOT_FOLLOWED, BLURRED, CAUSES };
const char *TEXT[CAUSES] = {"", "the game joins its own frames and the scaler steps aside", "the camera is not found", "the scene has very few draws", "the scene does not reach the final image", "the camera is lost from one frame to the next", "the game shows the scene out of focus: not a fault"};
struct Note { char what; int seg, a, b, c, d, e, f; };
Note queue[FIT]; std::atomic<uint32_t> sets{0}, extract{0}; std::atomic<long> lost{0}; std::atomic<bool> run{false}, finish{false}; pthread_t writer; std::string spot, name;
void leave(const Note &a) { const uint32_t p = sets.load(std::memory_order_relaxed); if (p - extract.load(std::memory_order_acquire) >= FIT) { lost.fetch_add(1, std::memory_order_relaxed); return; } queue[p % FIT] = a; sets.store(p + 1, std::memory_order_release); }
struct Photo { VkImage i{}; VkBuffer b{}; const uint8_t *d{}; long asked_for = -1; int seg = 0; std::atomic<int> list{0}; } photo[2];
int photo_ok = 0;
bool prepare_photos() {
    if (photo_ok) return photo_ok > 0;
    photo_ok = -1;
    for (auto &f : photo) {
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, {FW, FH, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, FW * FH * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr}; VkMemoryRequirements r; VkDeviceMemory m;
        if (real.CreateImage(device, &ci, nullptr, &f.i)) return false;
        real.GetImageMemoryRequirements(device, f.i, &r); VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, (uint32_t)__builtin_ctz(r.memoryTypeBits)};
        if (need(&a, &m) || real.BindImageMemory(device, f.i, m, 0) || real.CreateBuffer(device, &bi, nullptr, &f.b)) return false;
        real.GetBufferMemoryRequirements(device, f.b, &r); a.allocationSize = r.size; a.memoryTypeIndex = (uint32_t)__builtin_ctz(r.memoryTypeBits);
        if (need(&a, &m) || real.BindBufferMemory(device, f.b, m, 0) || real.MapMemory(device, m, 0, VK_WHOLE_SIZE, 0, (void **)&f.d)) return false;
    }
    photo_ok = 1; return true;
}
void make_photo(const List &l, int seg) {
    static int last = -100, done_n = 0; if (seg < last + 10 || done_n >= 40 || !l.n || !l.w || !prepare_photos()) return;
    Photo *f = !photo[0].list.load(std::memory_order_acquire) ? &photo[0] : !photo[1].list.load(std::memory_order_acquire) ? &photo[1] : nullptr; if (!f) return;
    last = seg; done_n++;
    VkImageMemoryBarrier e{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, f->i, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    barrier(l.c); real.CmdPipelineBarrier(l.c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &e);
    VkImageBlit x{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{0, 0, 0}, {(int)l.w, (int)l.h, 1}}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{0, 0, 0}, {(int)FW, (int)FH, 1}}};
    real.CmdBlitImage(l.c, l.image[0], VK_IMAGE_LAYOUT_GENERAL, f->i, VK_IMAGE_LAYOUT_GENERAL, 1, &x, VK_FILTER_LINEAR); barrier(l.c);
    VkBufferImageCopy y{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {FW, FH, 1}}; real.CmdCopyImageToBuffer(l.c, f->i, VK_IMAGE_LAYOUT_GENERAL, f->b, 1, &y); barrier(l.c);
    f->asked_for = frame; f->seg = seg; f->list.store(1, std::memory_order_release);
}
void write_photo(FILE *t, Photo &f) {
    char n[64], a[512], b[512]; snprintf(n, sizeof n, "%s_%05d.bmp", name.c_str(), f.seg); snprintf(a, sizeof a, "%s/%s", spot.c_str(), n); snprintf(b, sizeof b, "%s.n", a);
    if (FILE *o = fopen(b, "wb")) {
        const uint32_t t_ = FW * FH * 3 + 54; uint8_t h[54] = {'B', 'M', (uint8_t)t_, (uint8_t)(t_ >> 8), (uint8_t)(t_ >> 16), 0, 0, 0, 0, 0, 54, 0, 0, 0, 40, 0, 0, 0, (uint8_t)FW, (uint8_t)(FW >> 8), 0, 0, (uint8_t)FH, (uint8_t)(FH >> 8), 0, 0, 1, 0, 24}; fwrite(h, 1, 54, o);
        static uint8_t row[FW * 3]; for (int y = FH - 1; y >= 0; y--) { const uint8_t *p = f.d + (size_t)y * FW * 4; for (uint32_t x = 0; x < FW; x++) row[3 * x] = p[4 * x + 2], row[3 * x + 1] = p[4 * x + 1], row[3 * x + 2] = p[4 * x]; fwrite(row, 1, sizeof row, o); }
        const bool whole = !ferror(o); if (!fclose(o) && whole && !rename(b, a)) fprintf(t, "F %d %s\n", f.seg, n); else unlink(b);
    }
    f.list.store(0, std::memory_order_release);
}
bool which_game(FILE *t) {
    static std::vector<std::pair<std::string, long long>> before; std::vector<std::pair<std::string, long long>> found;
    DIR *d = opendir("/proc/self/fd"); if (!d) return true;
    while (dirent *e = readdir(d)) {
        char a[300], b[512]; snprintf(a, sizeof a, "/proc/self/fd/%s", e->d_name); const ssize_t n = readlink(a, b, sizeof b - 1); if (n < 5) continue;
        b[n] = 0; const char *x = b + n - 4, *f = strrchr(b, '/');
        if (!f || (strcasecmp(x, ".xci") && strcasecmp(x, ".nsp") && strcasecmp(x, ".nsz") && strcasecmp(x, ".xcz") && strcasecmp(x, ".nca")) || strstr(b, "/registered/")) continue;
        const long long does = lseek(atoi(e->d_name), 0, SEEK_CUR); auto q = std::find_if(found.begin(), found.end(), [&](auto &h) { return h.first == f + 1; });
        if (q == found.end()) found.push_back({f + 1, does}); else q->second += does;
    }
    closedir(d); const std::string *is = found.size() == 1 ? &found[0].first : nullptr;
    if (!is && !before.empty()) for (auto &h : found) if (std::find(before.begin(), before.end(), h) == before.end()) { is = &h.first; break; }
    if (is) fprintf(t, "J %s\n", is->c_str()); else before = found;
    return is || found.empty();
}
void *writes(void *) {
    FILE *t = nullptr; long sum[5]{}; int so_far = 0; bool said = false;
    for (;;) {
        const bool last = finish.load(std::memory_order_acquire); const uint32_t p = sets.load(std::memory_order_acquire); uint32_t s = extract.load(std::memory_order_relaxed);
        if (s != p && !t) { t = fopen((spot + "/" + name + ".txt").c_str(), "a"); if (!t) { LOG("journal: cannot write to %s", spot.c_str()); return nullptr; } }
        for (; s != p; extract.store(++s, std::memory_order_release)) {
            const Note a = queue[s % FIT];
            switch (a.what) {
            case 'C': { time_t h = time(nullptr); tm m; localtime_r(&h, &m); char x[32]; strftime(x, sizeof x, "%Y-%m-%d %H:%M:%S", &m); fprintf(t, "C %s . scaler=%d scene=%d . version 2\n", x, a.a, a.b); break; }
            case 'S': fprintf(t, "S %d %d %d %d %d %d %d\n", a.seg, a.a, a.b, a.c, a.d, a.e, a.f); sum[0] = a.seg; sum[1] += a.c; sum[2] += a.d; if (++so_far % 60 == 0) fprintf(t, "T %ld %ld %ld %ld %ld %ld\n", sum[0], sum[1], sum[2], sum[3], sum[4], lost.load()); break;
            case 'A': sum[3]++; fprintf(t, "A %d %s . draws %d, chunks %d, with bridge %d, no bridge %d, missing samples %d\n", a.seg, TEXT[a.a], a.b, a.c, a.d, a.e, a.f); break;
            case 'D': sum[4]++; fprintf(t, "D %d %d %d\n", a.seg, a.a, a.b); break;
            case 'R': fprintf(t, "R %d %d %d %d %d\n", a.seg, a.a, a.b, a.c, a.d); break;
            default: fprintf(t, "%c %d %d\n", a.what, a.seg, a.a);
            }
        }
        if (t && !said) said = which_game(t);
        for (auto &f : photo) if (t && f.list.load(std::memory_order_acquire) == 2) write_photo(t, f);
        if (t) fflush(t);
        if (last) { if (t) fclose(t); return nullptr; }
        timespec d{0, 250000000}; nanosleep(&d, nullptr);
    }
}
bool boots() {
    static bool tried = false; if (tried) return run;
    tried = true; const char *e = from_env("SCALER_DIR"); char who[128] = ""; if (FILE *f = fopen("/proc/self/cmdline", "r")) { if (!fgets(who, sizeof who, f)) *who = 0; fclose(f); } spot = e ? e : std::string("/data/data/") + who + "/files/scaler"; mkdir(spot.c_str(), 0777); spot += "/journal"; mkdir(spot.c_str(), 0777);
    time_t h = time(nullptr); tm m; localtime_r(&h, &m); char x[32]; strftime(x, sizeof x, "trip_%Y%m%d-%H%M%S", &m); name = x;
    if (pthread_create(&writer, nullptr, writes, nullptr)) return false;
    run = true; LOG("journal: %s/%s.txt", spot.c_str(), x); leave({'C', 0, cfg.scaler, cfg.scene, 0, 0, 0, 0}); return true;
}
double wall_time() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
}
void journal_frame(const List &l) {
    if (!cfg.journal || !boots()) return;
    struct Measure { double a = cfg.report ? wall_time() : 0; ~Measure() { if (cfg.report) stats.journal_ns += (long)((wall_time() - a) * 1e9); } } measure_;
    struct Count { long chunks, scenes, with, without, three, sparse_n, us, far; }; const Count y{stats.chunks, stats.scenes, stats.with_bridge, stats.no_bridge, stats.draws_3d, stats.sparse_n, stats.tex_us, stats.from_far};
    static Count before = y; static double started = wall_time(), cut = started; static int n = 0, with = 0, ok = 0; static long draw_n = 0, us = 0, cam[4]{}, far = 0;
    for (auto &f : photo) if (f.list.load(std::memory_order_relaxed) == 1 && f.asked_for + 8 <= frame) f.list.store(2, std::memory_order_release);
    const long tr = y.chunks - before.chunks, d = y.three - before.three; const bool step_aside = camera_aside();
    const bool found = tr > 0 || d >= ENOUGH || y.sparse_n != before.sparse_n || step_aside;
    n++; with += found; ok += (int)(y.scenes - before.scenes); draw_n += d; us += y.us - before.us; cam[0] += tr; cam[1] += y.with - before.with; cam[2] += y.without - before.without; cam[3] += y.sparse_n - before.sparse_n; far += y.far - before.far; before = y;
    const double t = wall_time(); if (t - cut < 1) return;
    const int seg = (int)(t - started), fps = (int)(n / (t - cut) + .5); leave({'S', seg, fps, n, with, std::min(ok, with), (int)(draw_n / n), (int)(us / n)});
    { static uint32_t w = 0, h = 0, W = 0; const Path &q = camera_path(); if (q.n >= 0 && q.w && (q.w != w || q.h != h || l.w != W)) w = q.w, h = q.h, W = l.w, leave({'R', seg, (int)w, (int)h, (int)W, (int)l.h, 0, 0}); }
    static int bad_run = 0, lacking = 0, warned = -1, good = 0; const bool bad = cfg.scaler > 1 && with >= 3 && with * 5 >= n * 2 && ok * 2 < with;
    bad_run = bad ? bad_run + 1 : 0; lacking = bad ? lacking + with : 0; good = bad ? 0 : good + 1;
    if (bad_run >= 2 && lacking >= 30 && warned < 0) {
        const int cause = step_aside ? ASIDE : cam[3] > with / 2 && cam[0] < with / 2 ? FEW_DRAWS : cam[0] < with / 2 ? NO_CAMERA : cam[2] > cam[1] ? NOT_FOLLOWED : far > with / 2 ? BLURRED : NOT_REACHING;
        warned = seg - bad_run + 1; leave({'A', warned, cause, (int)(draw_n / n), (int)cam[0], (int)cam[1], (int)cam[2], (int)cam[3]}); make_photo(l, seg);
    } else if (warned >= 0 && good == 2) { leave({'B', seg - 1, seg - 1 - warned, 0, 0, 0, 0, 0}); warned = -1; }
    static int row[30], so_far = 0, slow = -1; if (so_far >= 10) {
        int o[30]; const int k = std::min(so_far, 30); std::copy(row, row + k, o); std::nth_element(o, o + k / 2, o + k); const int normal = o[k / 2];
        if (slow < 0 && fps * 5 < normal * 4) { slow = seg; leave({'D', seg, fps, normal, 0, 0, 0, 0}); } else if (slow >= 0 && fps * 5 >= normal * 4) { leave({'E', seg, seg - slow, 0, 0, 0, 0, 0}); slow = -1; }
    }
    row[so_far++ % 30] = fps; if (so_far >= 60) so_far = 30 + so_far % 30;
    cut = t; n = with = ok = 0; draw_n = us = far = 0; cam[0] = cam[1] = cam[2] = cam[3] = 0;
}
void journal_close() { if (!run.exchange(false)) return; finish.store(true, std::memory_order_release); pthread_join(writer, nullptr); }
#else
void journal_frame(const List &) {}
void journal_close() {}
#endif
