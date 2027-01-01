// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 3, piece 4: the textures, with the detail of 1x. The GPU chooses the level of a texture by the space it takes in the image being drawn, and at half resolution it picks the next one, with half the detail.
// Here what Eden has reduced the image by is subtracted (to half, one level; to 0.75, 0.4), but only from the textures the game brings ready-made. They are known because they are compressed (BCn, ASTC): the GPU cannot draw on a compressed image. The ones computed every frame (fog, light, reflections) are also read by levels, and there the change shows: with the level subtracted from all of them, Zelda lost its haze.
// And only while drawing on a reduced image: the menus already go at their size.
// It is done when the descriptors of each draw are handed over, so it cannot look anything up with the lock held: a small table says, for each texture with its sampler, which sampler it gets. It also says which images the game can draw on, so the twin swaps do not have to look up all the others again.
#include "state.h"
#include <chrono>
#include <cmath>
namespace {
double now() { return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
using Padlock = std::lock_guard<std::mutex>;
uint64_t blend(uint64_t x) { x ^= x >> 31; x *= 0x9E3779B97F4A7C15ull; x ^= x >> 29; x *= 0xBF58476D1CE4E5B9ull; return x ^ x >> 32; }
constexpr uint32_t TEMPLATES = 4096;
// Where in a template's data the images with their sampler are. all: it has no more images than those. drop: in which ones the shader of the pipeline it is used with chooses the level
constexpr uint32_t GAPS = 32;
struct alignas(64) Spots { std::atomic<uint64_t> t, pipe; std::atomic<uint32_t> drop; uint16_t bytes; uint8_t n; bool all; uint16_t at[GAPS]; } templates_[TEMPLATES]; uint32_t placed_n = 0;
// What each sampler of the game is like. The pair is created the first time it is needed, because until the first draw how much Eden reduces is not known. own: its number in fine_, or 0
struct Mold { VkSamplerCreateInfo c; VkSamplerCustomBorderColorCreateInfoEXT edge; VkSamplerReductionModeCreateInfo mode; const VkAllocationCallbacks *a; uint32_t own_; }; std::unordered_map<VkSampler, Mold> molds;
enum : uint32_t { LACKS, NOTHING, OWN, ZBUF, FINE }; // ZBUF: a depth, which only has to be checked while a menu holds a full-size mask that the small one lacks. what is known of a texture with its sampler: nothing yet; nothing to do; the game can draw on it (and it may have a twin); from FINE on, it is the game's and its sampler has a pair in fine_
std::atomic<uint64_t> fine_[256]; std::vector<uint8_t> free_slots; uint32_t used_n = FINE;
// 56 bits that say which ones they are and 8 with the answer. The view chooses the row, so when it dies emptying its own is enough. If it is not there, it is looked up with the lock and recorded
struct alignas(32) Pairs { std::atomic<uint64_t> x[4]; } pairs_[512];
// The same as Spots, but per pipeline and in a single memory line: Eden binds the pipeline a little before sending the descriptors, so the line is requested in time. Each thread has its own. says: 1, it has no more images; 2, drop is already known
struct alignas(64) Shortcut { uint64_t k, t; uint32_t drop, version; uint16_t bytes; uint8_t n, says; uint16_t at[18]; }; static_assert(sizeof(Shortcut) == 64); thread_local Shortcut shortcuts_[512]; std::atomic<uint32_t> version_{1}; // the version goes up when the driver repeats the number of a template
std::atomic<float> last_reduce_factor{0};
bool mate_said = false;
uint32_t pair_nth = 0;
int diff_said_n = 0;
inline Shortcut &shortcut(VkPipeline p) { return shortcuts_[(uint64_t)p * 0x9E3779B97F4A7C15ull >> 55]; }
struct Pair { std::atomic<uint64_t> *x; uint64_t stamp; };
inline Pair pair_of(uint64_t s, uint64_t v) { const uint64_t h = v * 0x9E3779B97F4A7C15ull; return {pairs_[h >> 55].x, (h + s * 0xC2B2AE3D27D4EB4Full) & ~255ull}; }
void is_empty() { for (auto &f : pairs_) for (auto &x : f.x) x.store(0, std::memory_order_relaxed); }
void empty_row(VkImageView v) { const uint64_t f = (uint64_t)v * 0x9E3779B97F4A7C15ull >> 55; for (auto &x : pairs_[f].x) x.store(0, std::memory_order_relaxed); }
template <class T, uint32_t N> T *gap(T (&v)[N], std::atomic<uint64_t> T::*key, uint64_t k) { for (uint32_t i = blend(k) & (N - 1);; i = (i + 1) & (N - 1)) { const uint64_t x = (v[i].*key).load(std::memory_order_acquire); if (x == k || !x) return &v[i]; } }
}

void reset_textures() {
    if (device && real.DestroySampler) {
        for (auto &kv : molds) {
            if (const uint32_t k = kv.second.own_) {
                if (const uint64_t f = fine_[k].exchange(0); f && f != (uint64_t)kv.first) {
                    real.DestroySampler(device, (VkSampler)f, kv.second.a);
                }
            }
        }
    }
    for (auto &f : fine_) f.store(0, std::memory_order_relaxed);
    molds.clear();
    free_slots.clear();
    used_n = FINE;
    for (auto &s : templates_) {
        s.t.store(0, std::memory_order_relaxed);
        s.pipe.store(0, std::memory_order_relaxed);
        s.drop.store(0, std::memory_order_relaxed);
        s.bytes = 0; s.n = 0; s.all = false;
    }
    placed_n = 0;
    is_empty();
    version_.fetch_add(1, std::memory_order_acq_rel);
    last_reduce_factor.store(0, std::memory_order_relaxed);
    mate_said = false;
    pair_nth = 0;
    diff_said_n = 0;
}

// When a sampler with levels is created, what it is like is recorded, to make its pair with the level subtracted later. With the lock released
void texturas_sampler(VkSampler s, const VkSamplerCreateInfo &c, const VkAllocationCallbacks *a) {
    if ((!cfg.textures && !cfg.live) || c.maxLod <= .5f || c.compareEnable || c.unnormalizedCoordinates) return;
    Mold m{c, {}, {}, a, 0}; m.c.pNext = nullptr;
    for (auto *x = (const VkBaseInStructure *)c.pNext; x; x = x->pNext) if (x->sType == VK_STRUCTURE_TYPE_SAMPLER_CUSTOM_BORDER_COLOR_CREATE_INFO_EXT) m.edge = *(const VkSamplerCustomBorderColorCreateInfoEXT *)x; else if (x->sType == VK_STRUCTURE_TYPE_SAMPLER_REDUCTION_MODE_CREATE_INFO) m.mode = *(const VkSamplerReductionModeCreateInfo *)x; else return; // it carries something we do not know how to copy: it is left as it is
    Padlock l(mtx); molds[s] = m;
}
static VkSampler mate(uint32_t k, VkSampler s, float factor) { // created the first time somebody uses it
    Padlock l(mtx); if (const uint64_t y = fine_[k].load()) return (VkSampler)y;
    auto i = molds.find(s); if (i == molds.end()) return s;
    Mold &m = i->second; VkSamplerCreateInfo n = m.c; if (m.edge.sType) m.edge.pNext = n.pNext, n.pNext = &m.edge; if (m.mode.sType) m.mode.pNext = n.pNext, n.pNext = &m.mode;
    n.mipLodBias = std::max(-8.f, n.mipLodBias - std::log2(factor) * cfg.lod / 100.f); VkSampler f; if (real.CreateSampler(device, &n, m.a, &f)) f = s; else stats.tex_samplers++;
    if (!mate_said) { mate_said = true; LOG("textures: Eden draws at %.2fx: %.2f levels subtracted", 1 / factor, std::log2(factor) * cfg.lod / 100.f); }
    fine_[k].store((uint64_t)f, std::memory_order_release); return f;
}
// Only to check (+16): the right answer, without tables and without recording anything
static uint32_t for_real(const VkDescriptorImageInfo &q) {
    Padlock l(mtx); const View *v = lookup(views, q.imageView); if (!v) return NOTHING; if (v->candidate) return OWN; if (v->format >= VK_FORMAT_D16_UNORM && v->format <= VK_FORMAT_D32_SFLOAT_S8_UINT) return ZBUF;
    if (v->format < VK_FORMAT_BC1_RGB_UNORM_BLOCK || v->format > VK_FORMAT_ASTC_12x12_SRGB_BLOCK || (v->type != VK_IMAGE_VIEW_TYPE_2D && v->type != VK_IMAGE_VIEW_TYPE_2D_ARRAY)) return NOTHING;
    auto i = molds.find(q.sampler); return i != molds.end() && i->second.own_ ? i->second.own_ : NOTHING;
}
static uint32_t what_is(const VkDescriptorImageInfo &q) { // it is not in the table: it is looked up and recorded
    Padlock l(mtx); const View *v = lookup(views, q.imageView); if (!v) return NOTHING; // unknown: neither changed nor recorded
    uint32_t r = v->candidate ? OWN : v->format >= VK_FORMAT_D16_UNORM && v->format <= VK_FORMAT_D32_SFLOAT_S8_UINT ? ZBUF : NOTHING;
    if (!v->candidate && v->format >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && v->format <= VK_FORMAT_ASTC_12x12_SRGB_BLOCK && (v->type == VK_IMAGE_VIEW_TYPE_2D || v->type == VK_IMAGE_VIEW_TYPE_2D_ARRAY)) // cube reflections store a roughness in each level, not a size
        if (auto i = molds.find(q.sampler); i != molds.end()) {
            uint32_t &k = i->second.own_; if (!k) { if (!free_slots.empty()) k = free_slots.back(), free_slots.pop_back(); else if (used_n < 256) k = used_n++; }
            if (k) r = k;
        }
    Pair p = pair_of((uint64_t)q.sampler, (uint64_t)q.imageView); int h = -1; for (int k = 0; k < 4 && h < 0; k++) if (!p.x[k].load(std::memory_order_relaxed)) h = k;
    p.x[h < 0 ? ++pair_nth & 3 : h].store(p.stamp | r, std::memory_order_relaxed); stats.tex_views++; return r;
}
// When a sampler or a view dies what was recorded is cleared, because the driver repeats numbers. With the lock held
void texturas_forget(VkSampler s, const VkAllocationCallbacks *a) {
    is_empty(); auto i = molds.find(s); if (i == molds.end()) return;
    if (const uint32_t k = i->second.own_) { if (const uint64_t f = fine_[k].exchange(0); f && f != (uint64_t)s) real.DestroySampler(device, (VkSampler)f, a); free_slots.push_back((uint8_t)k); }
    molds.erase(i);
}
void texturas_forget(VkImageView v) { empty_row(v); }
void texturas_template(VkDescriptorUpdateTemplate t, const Template &p) { // with the lock held
    Spots *s = gap(templates_, &Spots::t, (uint64_t)t); if (!s->t.load()) { if (placed_n >= TEMPLATES * 3 / 4) return; placed_n++; } else version_.fetch_add(1);
    s->pipe.store(0); s->n = 0; s->bytes = (uint16_t)std::min<size_t>(p.bytes, 65535); s->all = p.point == VK_PIPELINE_BIND_POINT_GRAPHICS && p.bytes < 65535;
    if (s->all) for (auto &e : p.images) for (uint32_t i = 0; i < e.n; i++) { if (e.type == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER && s->n < GAPS) s->at[s->n++] = (uint16_t)(e.start + i * e.step); else s->all = false; }
    s->t.store((uint64_t)t, std::memory_order_release);
}
// How much Eden reduces what this list draws: 2 = to half. 0 = the textures must not be touched
static float reduce(const List &l) {
    if (!cfg.textures || l.pstate == PassState::Big || l.pstate == PassState::Present || l.pstate == PassState::None || (l.pstate == PassState::Held && l.z < 0)) return 0;
    float f = l.factor; if (f > 0) { if (last_reduce_factor.load(std::memory_order_relaxed) != f) last_reduce_factor.store(f, std::memory_order_relaxed); } else f = last_reduce_factor.load(std::memory_order_relaxed); // some draws do not bring the constant: the last one is valid
    return f > 1.01f && f < 9 ? f : 0; // otherwise it is not known yet, or Eden reduces nothing
}
// Some shaders choose the level with a calculation of their own: a reflection in a flat texture, where each level is a roughness, or a level the game sets according to the distance. At 1x they would ask for the same one, so nothing is subtracted (Splatoon 2: a slab came out 17 % darker). Eden makes one template per pipeline: it is recorded the first time
static void by_hand(VkPipeline pipe, VkDescriptorUpdateTemplate t, Spots *s, uint64_t k) {
    Padlock l(mtx); const Pipe *q = lookup(pipes, pipe); const Template *p = lookup(templates, t); uint32_t drop = 0, n = 0;
    if (q && p) for (auto &e : p->images) for (uint32_t i = 0; i < e.n; i++) if (e.type == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER && n < GAPS) drop |= (uint32_t)(q->by_hand >> std::min(e.slot, 63u) & 1) << n++;
    s->drop.store(q && p ? drop : ~0u, std::memory_order_relaxed); if (q && p) s->pipe.store(k, std::memory_order_release);
    stats.tex_by_hand += __builtin_popcount(drop);
}
// Looks at all the textures of a draw at once: changes the samplers that need it and says which ones the game can draw on, the only ones that can have a twin. The copy is valid until this thread's next call
static Review review_all(const List &l, VkDescriptorUpdateTemplate t, const void *data, bool looks) {
    if (cfg.brief && !looks && !reduce(l)) return {data}; // nothing has to be sharpened here, and nobody asks what the draw reads
    Review o{data}; Spots *s = nullptr; Shortcut &c = shortcut(l.pipe); const uint64_t k = (uint64_t)l.pipe + ((uint64_t)dead_pipes.load(std::memory_order_relaxed) << 48); const uint32_t version = version_.load(std::memory_order_relaxed); int n; const uint16_t *at;
    const bool does = c.k == k && c.t == (uint64_t)t && c.version == version; if (does) n = c.n, at = c.at, o.bytes = c.bytes, o.all = c.says & 1;
    else {
        s = gap(templates_, &Spots::t, (uint64_t)t); if (!s->t.load(std::memory_order_relaxed)) return o;
        n = s->n; at = s->at; o.bytes = s->bytes; o.all = s->all;
        if (n <= 18 && (n || s->all)) { c.k = k; c.t = (uint64_t)t; c.version = version; c.n = (uint8_t)n; c.bytes = s->bytes; c.says = s->all; memcpy(c.at, s->at, sizeof c.at); at = c.at; }
    }
    o.at = at; if (!n) return o;
    const uint8_t *d = (const uint8_t *)data; uint8_t r[GAPS]; uint32_t changing = 0, lacking = 0; const int rec = cfg.remember;
    for (int i = 0; i < n; i++) { // consecutive and without jumps: the processor brings the missing lines at the same time
        const VkDescriptorImageInfo &q = *(const VkDescriptorImageInfo *)(d + at[i]); const Pair p = pair_of((uint64_t)q.sampler, (uint64_t)q.imageView);
        const uint64_t a = std::min(p.x[0].load(std::memory_order_relaxed) ^ p.stamp, p.x[1].load(std::memory_order_relaxed) ^ p.stamp), b = std::min(p.x[2].load(std::memory_order_relaxed) ^ p.stamp, p.x[3].load(std::memory_order_relaxed) ^ p.stamp), m = std::min(a, b);
        const uint32_t x = m < 256 ? (uint32_t)m : LACKS; r[i] = (uint8_t)x; changing |= (uint32_t)(x >= FINE) << i; o.owns |= (uint32_t)(x == OWN) << i; lacking |= (uint32_t)(x == LACKS) << i;
    }
    for (; lacking; lacking &= lacking - 1) { const int i = __builtin_ctz(lacking); const VkDescriptorImageInfo &q = *(const VkDescriptorImageInfo *)(d + at[i]); if (!q.imageView) continue; const uint32_t x = what_is(q); r[i] = (uint8_t)x; changing |= (uint32_t)(x >= FINE) << i; o.owns |= (uint32_t)(x == OWN) << i; }
    if (owing.load(std::memory_order_relaxed)) for (int i = 0; i < n; i++) o.zbufs |= (uint32_t)(r[i] == ZBUF) << i;
    if (rec & 16) { static thread_local uint32_t nth = 0; if (!(++nth & 3)) for (int i = 0; i < n; i++) { const VkDescriptorImageInfo &q = *(const VkDescriptorImageInfo *)(d + at[i]); if (!q.imageView) continue; stats.tex_tried++; if (const uint32_t y = for_real(q); y != r[i]) { stats.tex_changing++; if (diff_said_n++ < 10) LOG("textures: different: view %llx, sampler %llx: %u and it is %u", (unsigned long long)q.imageView, (unsigned long long)q.sampler, r[i], y); } } }
    const float factor = changing ? reduce(l) : 0; if (!factor) return o;
    uint32_t drop; if (at == c.at && c.says & 2) drop = c.drop;
    else {
        if (!s) s = gap(templates_, &Spots::t, (uint64_t)t); if (s->pipe.load(std::memory_order_acquire) != k) by_hand(l.pipe, t, s, k);
        drop = s->drop.load(std::memory_order_relaxed); if (at == c.at && s->pipe.load(std::memory_order_acquire) == k) c.drop = drop, c.says |= 2;
    }
    if (!(changing &= ~drop)) return o;
    alignas(16) static thread_local uint8_t copy[65536]; memcpy(copy, d, o.bytes); o.data = copy;
    static thread_local uint32_t so_far = 0, data_ = 0; so_far += __builtin_popcount(changing); if (++data_ >= 64) stats.tex_data += data_, stats.tex_sharpened += so_far, data_ = so_far = 0;
    for (; changing; changing &= changing - 1) { const int i = __builtin_ctz(changing); VkSampler &q = ((VkDescriptorImageInfo *)(copy + at[i]))->sampler; const uint64_t f = fine_[r[i]].load(std::memory_order_acquire); q = f ? (VkSampler)f : mate(r[i], q, factor); }
    return o;
}
static uint32_t length(const List &l, VkDescriptorUpdateTemplate t) { const Shortcut &c = shortcut(l.pipe); if (c.t == (uint64_t)t && c.version == version_.load(std::memory_order_relaxed)) return c.n ? c.bytes : 0; const Spots *s = gap(templates_, &Spots::t, (uint64_t)t); return s->t.load(std::memory_order_relaxed) && s->n ? s->bytes : 0; }
void texturas_pipe(VkPipeline p) { if (cfg.textures || cfg.live) __builtin_prefetch(&shortcut(p)); }
Review texturas_review(const List &l, VkDescriptorUpdateTemplate t, const void *data, bool looks) {
    static thread_local uint32_t nth = 0; if ((!cfg.report && !cfg.journal) || (++nth * 0x9E3779B9u >> 26)) return review_all(l, t, data, looks); // one of every 64 times is measured, and the cost of looking at the time is subtracted
    // Eden writes the data in another thread: the first one to read it waits for it to arrive. The driver would pay for that wait if we did not come first, so it has its own counter (tex_wait_us)
    static thread_local double so_far = 0, wait = 0; const bool short_scene = cfg.brief && !looks && !reduce(l); /* the shortcut does not look up the template: neither does the meter */ const double a = now(), b = now(); const uint32_t n = short_scene ? 0 : length(l, t);
    const double c = now(); [[maybe_unused]] uint32_t x = 0; for (uint32_t i = 0; i < n; i += 64) x += ((const volatile uint8_t *)data)[i];
    const double d = now(); const Review o = review_all(l, t, data, looks); const double e = now(), wall_time = b - a; static thread_local double spare = 0;
    if (wall_time < 1) so_far += (std::min(std::max(0., c - b - wall_time), 5.) + std::min(std::max(0., e - d - wall_time), 5.)) * 64, wait += std::min(std::max(0., d - c - wall_time), 5.) * 64; // if the system stops the thread between two readings, that time is not counted
    if (wall_time < 1 && !looks && !reduce(l)) stats.tex_excess += 64, spare += std::min(std::max(0., e - d - wall_time), 5.) * 64; if (spare > 100) { stats.tex_excess_us += (long)spare; spare -= (long)spare; }
    if (so_far > 100) { stats.tex_us += (long)so_far; so_far -= (long)so_far; } if (wait > 100) { stats.tex_wait_us += (long)wait; wait -= (long)wait; } return o;
}
