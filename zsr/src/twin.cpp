// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Piece 1. Twins: the menus are drawn on a copy of the final image at the game's native size.
//
// The decision is made image by image, assuming nothing about the game's chain:
//   - When a pass opens on an image with a role, the opening is held back until the first draw, when what it is going to do is already known.
//   - If it can go at full size, the twin is seeded from the small one and drawn on. From then on the twin leads, and whoever reads the image reads the twin.
//   - If something needs the small one (the depth of the scene, a copy, an odd write), the twin is given back reduced and things go on as Eden would do them.
// The state belongs to the image, not to the command list: Eden cuts the lists wherever it wants.
#include "state.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <shared_mutex>
#include <sys/stat.h>

std::unordered_map<VkImage, Twin *> twins;
std::atomic<int> leading{0};
#ifdef CLEAN
static void lower_trace_left() {}
#else
int trace_left = 0;
static int trace_asked_for = 0;
static void lower_trace_left() { if (cfg.trace != trace_asked_for) trace_asked_for = trace_left = cfg.trace; else if (trace_left > 0) trace_left--; }
#endif
long frame = 0; thread_local List *open_list = nullptr;
alignas(64) Counters stats;
void end_of_frame(); // entry.cpp

using Padlock = std::lock_guard<std::mutex>;
using Scissor = VkRect2D;
constexpr size_t MAX_TWINS = 24;
constexpr int NO_HISTORY = INT_MAX;
constexpr VkImageLayout GENERAL = VK_IMAGE_LAYOUT_GENERAL;

static std::shared_mutex list_mutex;
static std::unordered_map<VkCommandBuffer, List *> every_lists;
static std::atomic<uint64_t> list_epoch{1};

struct Copies { VkDescriptorPool pool{}; VkDescriptorSet s[64]{}; long usage[64]{}; };
static std::unordered_map<VkDescriptorSetLayout, std::vector<Copies>> every_dsets;
static std::unordered_map<VkImage, VkImage> mates;
static std::unordered_map<VkImage, Twin *> borrows;
static std::atomic<int> n_borrowed{0};
static std::vector<std::pair<long, Big>> retired;
static std::map<std::tuple<VkRenderPass, bool, int>, VkRenderPass> variants;
static long last_inside = LONG_MIN / 2;
static struct { VkImage from{}, a{}; long photo = -9, lap = -9; int times = 0; } outbound;

void reset_twin() {
    list_epoch.fetch_add(1, std::memory_order_acq_rel);
    {
        std::unique_lock<std::shared_mutex> l(list_mutex);
        for (auto &kv : every_lists) delete kv.second;
        every_lists.clear();
    }
    if (device) {
        for (auto &kv : every_dsets) {
            for (auto &c : kv.second) {
                if (c.pool && real.DestroyDescriptorPool) real.DestroyDescriptorPool(device, c.pool, nullptr);
            }
        }
        for (auto &kv : variants) {
            if (kv.second && real.DestroyRenderPass) real.DestroyRenderPass(device, kv.second, nullptr);
        }
        for (auto &r : retired) {
            if (r.second.borrowed) r.second.image = VK_NULL_HANDLE;
            r.second.borrowed = false;
            release(r.second);
        }
        for (auto &kv : twins) {
            release(kv.second->big);
            delete kv.second;
        }
    } else {
        for (auto &kv : twins) delete kv.second;
    }
    every_dsets.clear();
    variants.clear();
    retired.clear();
    twins.clear();
    mates.clear();
    borrows.clear();
    n_borrowed.store(0, std::memory_order_relaxed);
    leading.store(0, std::memory_order_relaxed);
    outbound = {};
    last_inside = LONG_MIN / 2;
    frame = 0;
    open_list = nullptr;
#ifndef CLEAN
    trace_left = 0;
    trace_asked_for = 0;
#endif
}

[[gnu::noinline]] static List *lookup_list(VkCommandBuffer c) {
    { std::shared_lock<std::shared_mutex> l(list_mutex); auto i = every_lists.find(c); if (i != every_lists.end()) return i->second; }
    std::unique_lock<std::shared_mutex> l(list_mutex); auto &x = every_lists[c]; if (!x) { x = new List; x->c = c; } return x;
}
List &list(VkCommandBuffer c) {
    static thread_local struct { uint64_t epoch; VkCommandBuffer a, b; List *x, *y; } d; auto &q = d;
    const uint64_t ep = list_epoch.load(std::memory_order_acquire);
    if (__builtin_expect(q.epoch != ep, 0)) { q = {}; q.epoch = ep; }
    if (__builtin_expect(c == q.a, 1)) return *q.x;
    if (c == q.b) std::swap(q.a, q.b), std::swap(q.x, q.y); else { q.b = q.a; q.y = q.x; q.x = lookup_list(c); q.a = c; }
    return *q.x;
}

// ---------------------------------------------------------------- copies between the small one and the twin

void barrier(VkCommandBuffer c) {
    VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
    real.CmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &m, 0, nullptr, 0, nullptr);
}
static void copy(List &l, VkImage a, uint32_t w, uint32_t h, VkImage b, uint32_t W, uint32_t H, VkFilter sampler_info) {
    if (l.conditional.active) real.CmdEndConditionalRenderingEXT(l.c);
    VkImageSubresourceLayers color{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    VkImageBlit r{color, {{0, 0, 0}, {(int)w, (int)h, 1}}, color, {{0, 0, 0}, {(int)W, (int)H, 1}}};
    barrier(l.c);
    real.CmdBlitImage(l.c, a, GENERAL, b, GENERAL, 1, &r, sampler_info);
    barrier(l.c);
    if (l.conditional.active) real.CmdBeginConditionalRenderingEXT(l.c, &l.conditional.info);
}
static void leads(Twin &g, bool v) {
    if (g.leads != v) { g.leads = v; leading += v ? 1 : -1; }
    if (v) g.big.receipt.valid = false;
    g.mirrored = false;
}
constexpr int WASTED = 8;
static bool wasted(const Twin &g) { return g.wasted >= WASTED && !g.to_cover; }
static void covered(Twin &g) {
    if (g.to_cover) g.wasted = g.upscaled != frame ? 0 : g.wasted < WASTED ? g.wasted + 1 : WASTED;
    g.to_cover = false;
}
static void seed(List &l, Twin &g, bool gets_covered) {
    constexpr int SOFT_MAX = 3;
    if (g.to_cover) g.wasted = 0;
    bool compare = g.came_back && !gets_covered && !wasted(g);
    bool soft = !g.came_back || (cfg.reseed && g.times < SOFT_MAX && compare);
    g.times++;
    g.to_cover = g.came_back && !gets_covered;
    g.upscaled = frame; TRACE("seed %ux%u back %d, role %d", g.w, g.h, g.came_back, (int)g.role);
    if (scene_mode() && !g.came_back && scene_seeding(l, g)) { stats.seedings++; return; }
    if (compare && reseed(l, g, soft)) return;
    if (g.to_cover && !compare && cfg.reseed) stats.not_compared++;
    copy(l, g.image, g.w, g.h, g.big.image, g.big.w, g.big.h, soft ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
    stats.seedings++;
}
static void give_back(List &l, Twin &g, bool with_receipt = true) {
    if (!g.leads || g.mirrored) return;
    if (cfg.neutral > 1 && g.twice) { g.mirrored = g.came_back = true; return; }
    copy(l, g.big.image, g.big.w, g.big.h, g.image, g.w, g.h, VK_FILTER_LINEAR);
    g.mirrored = g.came_back = true;
    g.big.receipt.valid = false;
    TRACE("give back %ux%u", g.w, g.h); if (with_receipt && !wasted(g)) store_receipt(l, g);
    if (g.to_cover) { g.wasted = 0; g.to_cover = false; }
    stats.returned++;
}

// ---------------------------------------------------------------- creation

static Twin *new_one(VkImage i, Role role) {
    if (Twin *g = twin(i)) {
        if (g->role == Role::Copy && role != Role::Copy) { g->role = role; g->vetoed = 0; LOG("the copy of the screen becomes %s: image of %ux%u", role == Role::Final ? "the final one" : "the presented one", g->w, g->h); }
        return g;
    }
    Image *m = lookup(images, i);
    if (!m || twins.size() >= MAX_TWINS) return nullptr;
    Twin *g = new Twin;
    g->image = i; g->w = m->ci.extent.width; g->h = m->ci.extent.height; g->role = role;
    twins[i] = g;
    LOG("%s: image of %ux%u, format %d", role == Role::Final ? "final" : role == Role::Copy ? "the copy of the screen" : "the presented one", g->w, g->h, m->ci.format);
    return g;
}

static void record_pair(VkImage a, VkImage b, uint32_t n, const VkImageBlit *r) {
    Image *A = lookup(images, a), *B = lookup(images, b);
    if (!A || !B || n != 1 || mates.count(b)) return;
    auto &x = A->ci, &y = B->ci;
    auto whole = [](const VkOffset3D *o, const VkExtent3D &e) { return !o[0].x && !o[0].y && o[1].x == (int)e.width && o[1].y == (int)e.height; };
    if (!whole(r->srcOffsets, x.extent) || !whole(r->dstOffsets, y.extent)) return;
    if (x.extent.width <= y.extent.width || x.extent.height <= y.extent.height || x.format != y.format || x.usage != y.usage || x.flags != y.flags || x.samples != y.samples || x.tiling != y.tiling || A->formats != B->formats) return;
    for (auto &p : mates) if (p.second == a) return;
    mates[b] = a; A->drawn = B->drawn = true;
}
static VkImage mate(const Twin &g) {
    VkImage *a = cfg.borrowed ? lookup(mates, g.image) : nullptr;
    if (!a || !*a || borrows.count(*a) || !lookup(images, *a)) return VK_NULL_HANDLE;
    auto &e = lookup(images, *a)->ci.extent;
    return fabsf(e.width - g.w * g.factor) < g.factor && fabsf(e.height - g.h * g.factor) < g.factor ? *a : VK_NULL_HANDLE;
}
static void give_back_borrowed(Big &t) { if (t.borrowed) { borrows.erase(t.image); n_borrowed--; } }
static bool change_due(const Twin &g) {
    if (!g.big.image) return false;
    if ((cfg.neutral != 0) != (g.big.w == g.w)) return true;
    return !cfg.neutral && (g.big.borrowed ? !cfg.borrowed : mate(g) != VK_NULL_HANDLE);
}
static void retire(Twin &g) {
    give_back_borrowed(g.big);
    retired.emplace_back(frame, std::move(g.big));
    g.big = Big();
}
static bool prepare(Twin &g) {
    Big &t = g.big;
    if (t.image) return true;
    if (t.impossible) return false;
    if (cfg.neutral) g.factor = 1;
    else if (g.factor < 1.01f || g.factor > 4.f) { stats.without_factor++; return false; }
    Image *m = lookup(images, g.image);
    if (!m) return false;
    if (VkImage a = mate(g)) {
        auto &e = lookup(images, a)->ci.extent;
        t.image = a; t.w = e.width; t.h = e.height; t.borrowed = t.ready = true;
        borrows[a] = &g; n_borrowed++; stats.borrows++;
        LOG("twin from %ux%u to %ux%u, borrowed from Eden", g.w, g.h, t.w, t.h);
        return true;
    }
    VkImageCreateInfo ci = m->ci;
    ci.extent = {(uint32_t)lroundf(g.w * g.factor), (uint32_t)lroundf(g.h * g.factor), 1};
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageFormatListCreateInfo f{VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO, nullptr, (uint32_t)m->formats.size(), m->formats.data()};
    if (f.viewFormatCount) ci.pNext = &f;
    VkDeviceSize bytes = 0;
    if (!create_image(ci, t.image, t.memory, &bytes)) { t.impossible = true; LOG("no memory for the twin of %ux%u", ci.extent.width, ci.extent.height); return false; }
    t.w = ci.extent.width; t.h = ci.extent.height; t.MB = lround(bytes / 1e6);
    stats.owned++; stats.MB_own += t.MB;
    LOG("twin from %ux%u to %ux%u, format %d, %.1f MB", g.w, g.h, t.w, t.h, ci.format, bytes / 1e6);
    return true;
}
static VkImageView view_at(Big &t, VkImageView v) {
    if (auto *x = lookup(t.views, v)) return *x;
    View *q = lookup(views, v);
    if (!q) return VK_NULL_HANDLE;
    VkImageViewUsageCreateInfo u{VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, nullptr, t.srgb ? VK_IMAGE_USAGE_SAMPLED_BIT : q->usage};
    VkImageViewCreateInfo c{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, u.usage ? &u : nullptr, 0, t.image, q->type, t.srgb ? t.srgb : q->format, q->channels, q->zone};
    VkImageView o = VK_NULL_HANDLE;
    if (real.CreateImageView(device, &c, nullptr, &o)) return VK_NULL_HANDLE;
    return t.views[v] = o;
}
static VkImageView big_view(Twin &g, VkImageView v) { return view_at(g.big, v); }
static uint32_t at_size(uint32_t x, uint32_t small, uint32_t big) { return std::min<uint64_t>(((uint64_t)x * big + small - 1) / small, big); }
static VkFramebuffer big_framebuffer(Twin &g, VkFramebuffer f) {
    if (auto *x = lookup(g.big.framebuffers, f)) return *x;
    Framebuffer *m = lookup(framebuffers, f);
    Pass *p = m ? lookup(passes, m->pass) : nullptr;
    if (!p || !p->simple) return VK_NULL_HANDLE;
    Big &t = g.big;
    VkImageView v[2] = {big_view(g, m->view[0]), VK_NULL_HANDLE};
    if (m->n == 2) {
        Mask *z = mask_of(m->image[1], p->attachment[1].format, t.w, t.h, g.w, g.h);
        if (!z) return VK_NULL_HANDLE;
        v[1] = z->view;
    }
    VkFramebufferCreateInfo c{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, m->pass, m->n, v, at_size(m->w, g.w, t.w), at_size(m->h, g.h, t.h), m->layers};
    VkFramebuffer o = VK_NULL_HANDLE;
    if (!v[0] || real.CreateFramebuffer(device, &c, nullptr, &o)) return VK_NULL_HANDLE;
    return t.framebuffers[f] = o;
}

enum class Load { Same, Reloads, Discard };
static VkRenderPass variant(VkRenderPass r, bool reloads, Load z) {
    if (!reloads && z == Load::Same) return r;
    VkRenderPass &o = variants[{r, reloads, (int)z}];
    if (o) return o;
    Pass *p = lookup(passes, r);
    if (!p || !p->simple) return VK_NULL_HANDLE;
    VkAttachmentDescription a[2] = {p->attachment[0], p->attachment[1]};
    if (reloads) { a[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; a[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE; }
    if (z == Load::Reloads) { a[1].loadOp = a[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD; a[1].storeOp = a[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE; }
    if (z == Load::Discard) { a[1].loadOp = a[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; a[1].storeOp = a[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE; a[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; }
    VkSubpassDescription s{};
    s.colorAttachmentCount = 1; s.pColorAttachments = &p->color; s.pDepthStencilAttachment = p->n == 2 ? &p->depth : nullptr;
    VkRenderPassCreateInfo c{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, p->n, a, 1, &s, (uint32_t)p->dependencies.size(), p->dependencies.data()};
    if (real.CreateRenderPass(device, &c, nullptr, &o)) o = VK_NULL_HANDLE;
    return o;
}

// ---------------------------------------------------------------- destruction

void release(Big &t) {
    for (auto &x : t.framebuffers) real.DestroyFramebuffer(device, x.second, nullptr);
    for (auto &x : t.views) real.DestroyImageView(device, x.second, nullptr);
    give_back_borrowed(t);
    forget_receipt(t.receipt);
    if (t.image) scene_forget(t.image);
    if (t.image && !t.borrowed) { real.DestroyImage(device, t.image, nullptr); release_memory(t.memory); stats.MB_own -= t.MB; }
    t = Big();
}
void forget_image(VkImage i) {
    if (Twin **g = lookup(borrows, i)) { Twin &x = **g; leads(x, false); release(x.big); }
    mates.erase(i);
    for (auto p = mates.begin(); p != mates.end();) p = p->second == i ? mates.erase(p) : std::next(p);
    if (Twin *g = twin(i)) { leads(*g, false); release(g->big); twins.erase(i); delete g; }
    for (auto &x : twins) for (auto f = x.second->big.framebuffers.begin(); f != x.second->big.framebuffers.end();) {
        Framebuffer *m = lookup(framebuffers, f->first);
        if (m && m->n == 2 && m->image[1] == i) { real.DestroyFramebuffer(device, f->second, nullptr); f = x.second->big.framebuffers.erase(f); } else ++f;
    }
    forget_masks(i);
}
void forget_view(VkImageView v) {
    scene_forget_view(v);
    View *q = lookup(views, v);
    Twin *g = q ? twin(q->image) : nullptr;
    if (VkImageView *x = g ? lookup(g->big.views, v) : nullptr) { real.DestroyImageView(device, *x, nullptr); g->big.views.erase(v); }
}
void forget_framebuffer(VkFramebuffer f) {
    for (auto &x : twins) if (auto *y = lookup(x.second->big.framebuffers, f)) { real.DestroyFramebuffer(device, *y, nullptr); x.second->big.framebuffers.erase(f); }
}
void forget_pass(VkRenderPass r) {
    for (auto i = variants.begin(); i != variants.end();) i = std::get<0>(i->first) == r ? variants.erase(i) : std::next(i);
}
static void release_old() {
    while (!retired.empty() && retired.front().first + 120 < frame) { if (retired.front().second.borrowed) retired.front().second.image = VK_NULL_HANDLE; retired.front().second.borrowed = false; release(retired.front().second); retired.erase(retired.begin()); }
    for (auto &x : twins) if (Twin &g = *x.second; g.big.image && !g.leads && g.usage + 900 < frame) { release(g.big); stats.freed++; }
    scene_release_old();
}

// ---------------------------------------------------------------- when to go up

static float pair_factor(const Twin &g) {
    VkImage *a = lookup(mates, g.image);
    Image *m = a && *a ? lookup(images, *a) : nullptr;
    return m ? (float)m->ci.extent.width / g.w : 0;
}
static void bring_up_to_date(Twin &g) {
    if (!g.factor) g.factor = pair_factor(g);
    if (g.gets_blitted ? !g.finished && frame < g.frame + 3 : g.frame == frame) return;
    g.gets_blitted = g.finished;
    g.unblitted = g.finished ? 0 : g.unblitted + 1;
    g.finished = false;
    if (g.frame >= 0) g.history[g.n_history++ & 7] = g.streaks;
    g.streaks = g.frame_draws = g.step_downs = 0;
    g.in_streak = false;
    g.frame = frame;
}
static bool never_blitted(const Twin &g) { return g.role == Role::Final && g.unblitted >= 8; }
static int turn(const Twin &g) {
    int n = std::min(g.n_history, 8);
    if (!n) return NO_HISTORY;
    auto [a, b] = std::minmax_element(g.history, g.history + n);
    return g.step_downs >= 2 ? *b : *a;
}

// ---------------------------------------------------------------- passes

static void set_viewports(List &l, bool big) {
    l.jitter_set = l.clipped = false;
    double x = 1, y = 1;
    if (big) { x = (double)l.g->big.w / l.g->w; y = (double)l.g->big.h / l.g->h; }
    VkViewport v[MAX_VIEWPORTS]; Scissor r[MAX_VIEWPORTS];
    for (uint32_t i = 0; i < l.viewports; i++) { v[i] = l.viewport[i]; v[i].x *= x; v[i].y *= y; v[i].width *= x; v[i].height *= y; }
    auto cap = [](double q) { return std::min(q, 2147483647.); };
    for (uint32_t i = 0; i < l.scissors; i++) {
        auto &q = l.scissor[i];
        double x0 = std::floor(q.offset.x * x), y0 = std::floor(q.offset.y * y), x1 = std::ceil(((double)q.offset.x + q.extent.width) * x), y1 = std::ceil(((double)q.offset.y + q.extent.height) * y);
        x0 = cap(x0); y0 = cap(y0);
        r[i] = {{(int)x0, (int)y0}, {(uint32_t)(cap(x1) - x0), (uint32_t)(cap(y1) - y0)}};
    }
    if (l.viewports) {
        if (l.used_viewport_count) real.CmdSetViewportWithCount(l.c, l.viewports, v);
        else real.CmdSetViewport(l.c, 0, l.viewports, v);
    }
    if (l.scissors) {
        if (l.used_scissor_count) real.CmdSetScissorWithCount(l.c, l.scissors, r);
        else real.CmdSetScissor(l.c, 0, l.scissors, r);
    }
}
static Scissor at_big(const Twin &g, Scissor q) {
    uint32_t x0 = (uint64_t)q.offset.x * g.big.w / g.w, y0 = (uint64_t)q.offset.y * g.big.h / g.h;
    uint32_t x1 = at_size(q.offset.x + q.extent.width, g.w, g.big.w), y1 = at_size(q.offset.y + q.extent.height, g.h, g.big.h);
    return {{(int)x0, (int)y0}, {x1 - x0, y1 - y0}};
}

static Mask *mask(const List &l) {
    if (l.is_dynamic) {
        VkFormat f = VK_FORMAT_UNDEFINED;
        if (ZBuffer *zb = lookup(zbufs, l.image[1])) f = zb->format;
        else if (View *v = lookup(views, l.small_depth_view)) f = v->format;
        return f ? mask_of(l.image[1], f, l.g->big.w, l.g->big.h, l.g->w, l.g->h) : nullptr;
    }
    Pass *p = lookup(passes, l.begin_info.renderPass);
    return p ? mask_of(l.image[1], p->attachment[1].format, l.g->big.w, l.g->big.h, l.g->w, l.g->h) : nullptr;
}

static void emit_opening(List &l, bool big, bool with_queries = true) {
    Load z = l.n < 2 || big || !l.donez ? Load::Same : Load::Reloads;
    l.zbuf_live = false;
    Mask *m = nullptr;
    if (l.n == 2) {
        m = big ? mask(l) : nullptr;
        l.zbuf_live = m && cfg.mask && (l.wants_zbuf || l.seed_kind || any_valid(*m));
        if (big) z = l.zbuf_live ? Load::Reloads : Load::Discard;
        if (l.conditional.active) real.CmdEndConditionalRenderingEXT(l.c);
        if (l.zbuf_live) { prepare_mask(l.c, *m); if (l.seed_kind) seed_mask(l.c, *m, l.image[1], l.seed_kind); }
        else { flush_masks(l.c, l.image[1]); if (!l.storez) forget_known(l.image[1]); }
        if (l.conditional.active) real.CmdBeginConditionalRenderingEXT(l.c, &l.conditional.info);
    }
    if (l.is_dynamic) {
        VkRenderingInfo ri = l.dyn_info;
        VkRenderingAttachmentInfo col = l.dyn_color;
        VkRenderingAttachmentInfo dep = l.dyn_depth;
        VkRenderingAttachmentInfo stn = l.dyn_stencil;
        if (l.done) { col.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; col.storeOp = VK_ATTACHMENT_STORE_OP_STORE; }
        if (big) {
            col.imageView = big_view(*l.g, l.small_color_view);
            col.imageLayout = GENERAL;
            ri.renderArea = at_big(*l.g, l.dyn_info.renderArea);
            set_viewports(l, true);
        }
        if (l.n == 2) {
            if (big && m) {
                if (l.has_dyn_depth) { dep.imageView = m->view; dep.imageLayout = GENERAL; }
                if (l.has_dyn_stencil) { stn.imageView = m->view; stn.imageLayout = GENERAL; }
            }
            if (z == Load::Reloads) {
                if (l.has_dyn_depth) { dep.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; dep.storeOp = VK_ATTACHMENT_STORE_OP_STORE; }
                if (l.has_dyn_stencil) { stn.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; stn.storeOp = VK_ATTACHMENT_STORE_OP_STORE; }
            } else if (z == Load::Discard) {
                if (l.has_dyn_depth) { dep.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; dep.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE; }
                if (l.has_dyn_stencil) { stn.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; stn.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE; }
            }
        }
        ri.pColorAttachments = &col;
        ri.pDepthAttachment = l.has_dyn_depth ? &dep : nullptr;
        ri.pStencilAttachment = l.has_dyn_stencil ? &stn : nullptr;
        real.CmdBeginRendering(l.c, &ri);
    } else {
        VkRenderPassBeginInfo b = l.begin_info;
        b.renderPass = variant(l.begin_info.renderPass, l.done, z);
        if (big) { b.framebuffer = big_framebuffer(*l.g, l.begin_info.framebuffer); b.renderArea = at_big(*l.g, l.begin_info.renderArea); set_viewports(l, true); }
        real.CmdBeginRenderPass(l.c, &b, VK_SUBPASS_CONTENTS_INLINE);
    }
    l.done = true;
    if (!big) l.donez = l.done_twice = true;
    if (l.conditional.pending) { real.CmdBeginConditionalRenderingEXT(l.c, &l.conditional.info); l.conditional.pending = false; l.conditional.active = true; }
    if (with_queries) for (auto &q : l.queries) if (q.how == List::Query::Pending) { real.CmdBeginQuery(l.c, q.pool, q.i, q.f); q.how = List::Query::Open; }
}
static void emit_closing(List &l) {
    for (auto &q : l.queries) if (q.how == List::Query::Open) { real.CmdEndQuery(l.c, q.pool, q.i); q.how = List::Query::Cut; }
    if (l.conditional.active && l.conditional.inside) { real.CmdEndConditionalRenderingEXT(l.c); l.conditional.active = false; l.conditional.pending = true; }
    if (l.is_dynamic) real.CmdEndRendering(l.c); else real.CmdEndRenderPass(l.c);
    if (l.pstate == PassState::Big) set_viewports(l, false);
}

enum class Covers { No, Likely, Sure };
enum class Need { Free, Scene, Mask, Effect };
static bool whole_area(const List &l) { auto &a = l.is_dynamic ? l.dyn_info.renderArea : l.begin_info.renderArea; return !a.offset.x && !a.offset.y && a.extent.width >= l.w && a.extent.height >= l.h; }
static bool is_picture(const List &l) {
    if (!cfg.picture || !l.n_reads || l.n_reads >= 8) return false;
    for (int i = 0; i < l.n_reads; i++) if (Image *m = lookup(images, l.read_image[i]); !m || m->drawn) return false;
    return true;
}
static bool reads_big(const List &l) { for (int i = 0; i < l.n_reads; i++) if (Twin *q = twin(l.read_image[i])) if (q->leads) return true; return false; }

static void open_pass(List &l, Covers covers, Need need, bool spared = false) {
    Twin &g = *l.g;
    bool total = covers == Covers::Sure && whole_area(l);
    if (covers != Covers::No) {
        if (g.role == Role::Screen && g.draws == 1 && g.n_reads == 1 && cfg.scaler) {
            if (Twin *f = new_one(g.read_image, Role::Final)) {
                if (!f->factor && g.factor >= 1.01f) f->factor = g.factor;
            }
        }
        g.draws_before = g.draws; g.draws = 0; g.n_reads = l.n_reads; g.read_image = l.n_reads ? l.read_image[0] : VK_NULL_HANDLE;
        if (spared && covers == Covers::Likely) g.n_reads = 0, stats.pardoned++;
    }
    bool can = cfg.scaler && (need == Need::Free || need == Need::Effect) && l.viewports && !l.viewports_dynamic && !l.vertex_capture && (l.n < 2 || l.donez || !l.clearz);
    if (can && g.role == Role::Screen && covers != Covers::No && !reads_big(l) && g.draws_before <= 1 && !is_picture(l)) can = false;
    if (can && g.role == Role::Copy && (!cfg.copy || g.vetoed > frame || (covers != Covers::No && !reads_big(l) && (l.n_reads || !g.leads)))) can = false;
    bool wait = can && (g.streaks < turn(g) || (need == Need::Effect && !g.leads));
    if (wait) { can = false; stats.deferred++; }
    if (can && never_blitted(g)) { can = false; stats.without_blit++; }
    if (can && change_due(g)) { give_back(l, g); leads(g, false); retire(g); }
    if (can) {
        if (l.is_dynamic) {
            can = prepare(g) && big_view(g, l.small_color_view) && (l.n < 2 || mask(l));
        } else {
            can = prepare(g) && big_framebuffer(g, l.begin_info.framebuffer) && variant(l.begin_info.renderPass, l.done, l.n == 2 ? Load::Discard : Load::Same);
        }
    }
    if (can) {
        if (!g.big.ready) {
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, g.big.image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
            real.CmdPipelineBarrier(l.c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
            g.big.ready = true;
        }
        if ((l.whole || l.corner) && scene_mode()) scene_enter(l, g);
        if (!g.leads && !total) seed(l, g, covers != Covers::No);
        if (scene_mode()) scene_not_entering(l, g);
        if (cfg.neutral) { if (!g.leads && total) neutral_poison(l, g.big.image); g.twice = !g.leads || total || g.twice; }
        leads(g, true);
        g.usage = frame;
        g.dirty = g.big.borrowed;
        stats.big_passes++; TRACE("big %ux%u, role %d, covers %d, reads %d%s", l.w, l.h, (int)g.role, (int)covers, l.n_reads, reads_big(l) ? " at full size" : "");
        emit_opening(l, true);
        l.pstate = PassState::Big;
    } else {
        if (g.leads) {
            if (!total) give_back(l, g, covers == Covers::No);
            leads(g, false);
            if (!wait) { g.step_downs++; stats.lowered++; }
        }
        stats.small_passes++;
        emit_opening(l, false);
        l.pstate = PassState::Small;
    }
    if (l.pstate == PassState::Small) TRACE("small %ux%u, role %d, covers %d, reads %d%s, needs %d, waits %d, vetoed %ld", l.w, l.h, (int)g.role, (int)covers, l.n_reads, reads_big(l) ? " at full size" : "", (int)need, wait, g.vetoed - frame);
    if (covers != Covers::No) { g.came_back = false; g.times = 0; }
}
static void downscale(List &l) {
    emit_closing(l);
    give_back(l, *l.g);
    leads(*l.g, false);
    l.g->step_downs++; stats.lowered++;
    emit_opening(l, false);
    l.pstate = PassState::Small;
}
static void upscale_midway(List &l) {
    emit_closing(l);
    open_pass(l, Covers::No, Need::Free);
    if (l.pstate == PassState::Big) stats.raised_midway++; else l.g->no_raise_until = frame + 30;
}
static bool can_go_up(const List &l) {
    const Twin &g = *l.g;
    return cfg.scaler && !never_blitted(g) && l.viewports && !l.viewports_dynamic && !l.vertex_capture && g.factor >= 1.01f && !g.big.impossible && g.no_raise_until <= frame && g.streaks >= turn(g);
}
static bool pinned(const List &l) { return !l.reloads || l.vertex_capture || (!l.queries.empty() && !l.query_waits) || (l.conditional.active && l.conditional.inside); }
template <class F> static bool outside(List &l, F action) {
    if (l.output) release_output(l);
    switch (l.pstate) {
    case PassState::None: case PassState::Held: action(); return true;
    case PassState::Small: case PassState::Big:
        if (l.vertex_capture) break;
        emit_closing(l); action(); emit_opening(l, l.pstate == PassState::Big);
        if (l.pstate == PassState::Big) l.g->mirrored = l.g->big.receipt.valid = false;
        return true;
    case PassState::Foreign: case PassState::Present:
        if (pinned(l)) break;
        if (l.is_dynamic) {
            real.CmdEndRendering(l.c);
            action();
            VkRenderingInfo ri = l.dyn_info;
            ri.pColorAttachments = ri.colorAttachmentCount ? l.dyn_colors : nullptr;
            ri.pDepthAttachment = l.has_dyn_depth ? &l.dyn_depth : nullptr;
            ri.pStencilAttachment = l.has_dyn_stencil ? &l.dyn_stencil : nullptr;
            real.CmdBeginRendering(l.c, &ri);
        } else {
            real.CmdEndRenderPass(l.c);
            action();
            real.CmdBeginRenderPass(l.c, &l.begin_info, VK_SUBPASS_CONTENTS_INLINE);
        }
        return true;
    }
    stats.doubts++;
    return false;
}
static bool give_back_now(List &l, Twin &g) {
    if (g.leads && g.mirrored && l.pstate == PassState::Foreign && g.read_inside + 120 >= frame && pinned(l)) g.read_inside = last_inside = frame;
    if (!g.leads || g.mirrored || outside(l, [&] { give_back(l, g); })) return true;
    if (g.read_inside + 600 < frame) LOG("the %ux%u one is read per pixel in a pass of %ux%u that cannot be split (reloads %d, queries %d)", g.w, g.h, l.w, l.h, l.reloads, (int)l.queries.size());
    g.read_inside = last_inside = frame;
    return false;
}
static void leave_list(List &l) {
    if (last_inside + 120 < frame) return;
    for (auto &x : twins) if (Twin &g = *x.second; g.leads && !g.mirrored && g.read_inside + 120 >= frame) { give_back(l, g); stats.in_time++; }
}

static void begin_at(List &l, uint32_t n, uint32_t w, uint32_t h) {
    open_list = &l; l.g = nullptr; l.n = n; l.w = w; l.h = h; l.z = -1; l.outside = false; l.n_reads = 0; l.reading_n = -1; l.source = false;
    l.simple = l.reloads = l.clean = l.clearz = l.done = l.donez = l.done_twice = l.follows = false; l.seed_kind = 0;
    l.is_dynamic = false; l.has_dyn_depth = l.has_dyn_stencil = false; l.small_color_view = VK_NULL_HANDLE; l.small_depth_view = VK_NULL_HANDLE;
    l.pstate = PassState::Foreign;
}
static void sentinel(List &l, uint32_t n, const VkImage *im, bool writes) {
    if (!n_borrowed.load(std::memory_order_relaxed)) return;
    for (uint32_t i = 0; i < n; i++) if (Twin **p = lookup(borrows, im[i])) {
        Twin &g = **p;
        if (g.leads) { give_back(l, g); leads(g, false); stats.sentinels++; }
        if (!writes && g.dirty) { LOG("Eden reads the image of %ux%u it had lent us: vetoed", g.big.w, g.big.h); mates[g.image] = VK_NULL_HANDLE; retire(g); stats.vetoed_n++; }
        g.dirty = g.big.receipt.valid = false;
    }
}
static void uses_scene(List &l, VkImage z) {
    if (owing.load(std::memory_order_relaxed)) flush_masks(l.c, z);
    if (menus.load(std::memory_order_relaxed)) is_scenes(z);
}
static bool clears_whole(const List &l, uint32_t m, const VkClearRect *r) {
    ZBuffer *f = m == 1 && l.z >= 0 && !l.conditional.active && !l.conditional.pending ? lookup(zbufs, l.image[l.z]) : nullptr;
    auto &q = r[0].rect;
    return f && q.offset.x <= 0 && q.offset.y <= 0 && q.offset.x + (int64_t)q.extent.width >= f->w && q.offset.y + (int64_t)q.extent.height >= f->h;
}
static int of_zbuf(uint32_t n, const VkClearAttachment *a) { int r = 0; for (uint32_t i = 0; i < n; i++) r |= (a[i].aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT ? 1 : 0) | (a[i].aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT ? 2 : 0); return r; }
static void present(List &l) {
    if (cfg.live) for (auto &f : zbufs) f.second.knows = 0;
    camera_present();
    l.pstate = PassState::Present; lower_trace_left(); TRACE("present %ld", frame + 1); frame++; stats.presented++; release_old(); if (cfg.neutral > 1) neutral_check(l); if (on_trial.load(std::memory_order_relaxed)) recount();
}

void VKAPI_CALL CmdBeginRenderPass(VkCommandBuffer c, const VkRenderPassBeginInfo *b, VkSubpassContents s) {
    List &l = list(c);
    begin_at(l, 0, 0, 0); l.first = false; l.blend.n = 0;
    if ((l.null_ = !b->framebuffer && cfg.nulls)) { stats.null_framebuffers++; return; }
    if (!watching() && !cfg.live) return real.CmdBeginRenderPass(c, b, s);
    Padlock k(mtx);
    Framebuffer *m = lookup(framebuffers, b->framebuffer);
    Pass *p = lookup(passes, b->renderPass);
    if (!m || !p) return real.CmdBeginRenderPass(c, b, s);
    l.n = m->n; l.w = m->w; l.h = m->h; l.z = p->z; l.outside = false;
    std::copy(m->image, m->image + m->n, l.image); l.source = cfg.hud && m->n && camera_is_source(l.image[0]);
    l.begin_info = *b;
    l.simple = p->simple && !b->pNext && s == VK_SUBPASS_CONTENTS_INLINE && b->clearValueCount <= MAX_ATTACHMENTS;
    l.reloads = p->reloads && !b->pNext && s == VK_SUBPASS_CONTENTS_INLINE;
    if (l.reloads) { l.begin_info.clearValueCount = 0; l.begin_info.pClearValues = nullptr; }
    if (m->n && screens.count(m->image[0])) { present(l); return real.CmdBeginRenderPass(c, b, s); }
    if (begin_output(l, *m, *p, b, s)) return;
    if (pending_n.load(std::memory_order_relaxed)) look_at_outputs(l, m->n, m->image, true);
    sentinel(l, m->n, m->image, true);
    for (uint32_t i = 0; i < m->n; i++) if (Twin *g = twin(m->image[i])) {
        if (i == 0 && l.simple && m->n == p->n && m->layers == 1) { l.g = g; continue; }
        if (g->leads) { give_back(l, *g); leads(*g, false); stats.lowered++; }
    }
    if (!l.g) leave_list(l);
    if (cfg.noblend || cfg.before || cfg.copy) blend_begin(l);
    if (!l.g && l.z >= 0) {
        VkImage z = m->image[l.z];
        uses_scene(l, z);
    }
    if (cfg.stencil & 2 && l.z >= 0) if (ZBuffer *f = lookup(zbufs, l.image[l.z]); f && f->knows) {
        auto &z = p->attachment[1];
        if (l.g ? z.loadOp != VK_ATTACHMENT_LOAD_OP_LOAD || z.stencilLoadOp != VK_ATTACHMENT_LOAD_OP_LOAD || z.storeOp != VK_ATTACHMENT_STORE_OP_STORE || z.stencilStoreOp != VK_ATTACHMENT_STORE_OP_STORE : !p->reloads) f->knows = 0;
        l.follows = !l.g && f->knows;
    }
    if (!l.g) return real.CmdBeginRenderPass(c, b, s);
    if (!l.reloads) { std::copy(b->pClearValues, b->pClearValues + b->clearValueCount, l.clears); l.begin_info.pClearValues = l.clears; }
    l.clean = p->attachment[0].loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR;
    l.storez = p->n == 2 && p->attachment[1].loadOp == VK_ATTACHMENT_LOAD_OP_LOAD && p->attachment[1].stencilLoadOp == VK_ATTACHMENT_LOAD_OP_LOAD && p->attachment[1].storeOp == VK_ATTACHMENT_STORE_OP_STORE && p->attachment[1].stencilStoreOp == VK_ATTACHMENT_STORE_OP_STORE;
    l.clearz = p->n == 2 && (p->attachment[1].loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR || p->attachment[1].stencilLoadOp == VK_ATTACHMENT_LOAD_OP_CLEAR);
    l.pstate = PassState::Held;
}
static void is_foreign(List &l, uint32_t n, const VkImage *im) {
    if (n && screens.count(im[0])) present(l);
    if (on_trial.load(std::memory_order_relaxed) || pending_n.load(std::memory_order_relaxed)) look_at_outputs(l, n, im, true);
    sentinel(l, n, im, true);
    for (uint32_t i = 0; i < n; i++) if (Twin *g = twin(im[i])) { if (g->leads) { give_back(l, *g); leads(*g, false); stats.lowered++; } } else if (zbufs.count(im[i])) { uses_scene(l, im[i]); forget_known(im[i]); }
}
void VKAPI_CALL CmdBeginRenderPass2(VkCommandBuffer c, const VkRenderPassBeginInfo *b, const VkSubpassBeginInfo *s) {
    List &l = list(c);
    begin_at(l, 0, 0, 0);
    if (watching() || cfg.live) { Padlock k(mtx); if (Framebuffer *m = lookup(framebuffers, b->framebuffer)) is_foreign(l, m->n, m->image); }
    real.CmdBeginRenderPass2(c, b, s);
}

// Vulkan 1.3 dynamic rendering interception (DM_VK_CLASSIC_RP=0).
void VKAPI_CALL CmdBeginRendering(VkCommandBuffer c, const VkRenderingInfo *b) {
    List &l = list(c);
    begin_at(l, 0, 0, 0);
    l.first = false; l.blend.n = 0;
    if (!watching() && !cfg.live) return real.CmdBeginRendering(c, b);
    Padlock k(mtx);
    uint32_t n = 0;
    VkImage im[MAX_ATTACHMENTS]{};
    uint32_t w = 0, h = 0;
    View *col0 = nullptr;
    View *dep_view = nullptr;
    View *stn_view = nullptr;
    for (uint32_t i = 0; i < b->colorAttachmentCount && n < MAX_ATTACHMENTS; i++) {
        View *v = b->pColorAttachments[i].imageView ? lookup(views, b->pColorAttachments[i].imageView) : nullptr;
        if (v) {
            im[n++] = v->image;
            if (i == 0) { col0 = v; w = v->w; h = v->h; }
            if (Image *x = lookup(images, v->image)) x->drawn = true;
        } else {
            im[n++] = VK_NULL_HANDLE;
        }
    }
    int z_idx = -1;
    if (b->pDepthAttachment && b->pDepthAttachment->imageView) dep_view = lookup(views, b->pDepthAttachment->imageView);
    if (b->pStencilAttachment && b->pStencilAttachment->imageView) stn_view = lookup(views, b->pStencilAttachment->imageView);
    if (dep_view && stn_view && dep_view->image == stn_view->image && n < MAX_ATTACHMENTS) {
        z_idx = (int)n;
        im[n++] = dep_view->image;
        if (!w) { w = dep_view->w; h = dep_view->h; }
    } else {
        if (dep_view && n < MAX_ATTACHMENTS) {
            z_idx = (int)n;
            im[n++] = dep_view->image;
            if (!w) { w = dep_view->w; h = dep_view->h; }
        }
        if (stn_view && n < MAX_ATTACHMENTS) {
            if (z_idx < 0) z_idx = (int)n;
            im[n++] = stn_view->image;
            if (!w) { w = stn_view->w; h = stn_view->h; }
        }
    }
    if (!w || !h) {
        w = (uint32_t)(b->renderArea.offset.x + b->renderArea.extent.width);
        h = (uint32_t)(b->renderArea.offset.y + b->renderArea.extent.height);
    }
    l.n = n; l.w = w; l.h = h; l.z = z_idx; l.outside = false;
    std::copy(im, im + n, l.image);
    l.source = cfg.hud && n && im[0] && camera_is_source(im[0]);

    l.is_dynamic = true;
    l.dyn_info = *b;
    l.dyn_info.pNext = nullptr;
    for (uint32_t i = 0; i < b->colorAttachmentCount && i < MAX_ATTACHMENTS; i++) {
        l.dyn_colors[i] = b->pColorAttachments[i];
        l.dyn_colors[i].pNext = nullptr;
    }
    l.dyn_color = (b->colorAttachmentCount >= 1) ? l.dyn_colors[0] : VkRenderingAttachmentInfo{};
    l.has_dyn_depth = (dep_view != nullptr);
    if (l.has_dyn_depth) { l.dyn_depth = *b->pDepthAttachment; l.dyn_depth.pNext = nullptr; }
    l.has_dyn_stencil = (stn_view != nullptr);
    if (l.has_dyn_stencil) { l.dyn_stencil = *b->pStencilAttachment; l.dyn_stencil.pNext = nullptr; }
    l.small_color_view = col0 ? b->pColorAttachments[0].imageView : VK_NULL_HANDLE;
    l.small_depth_view = dep_view ? b->pDepthAttachment->imageView : (stn_view ? b->pStencilAttachment->imageView : VK_NULL_HANDLE);

    const bool no_special_flags = !(b->flags & (VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT | VK_RENDERING_SUSPENDING_BIT | VK_RENDERING_RESUMING_BIT));
    bool all_reloads = !b->pNext && no_special_flags && b->colorAttachmentCount <= MAX_ATTACHMENTS;
    for (uint32_t i = 0; i < b->colorAttachmentCount && all_reloads; i++) {
        auto &a = b->pColorAttachments[i];
        if (a.imageView && (a.loadOp != VK_ATTACHMENT_LOAD_OP_LOAD || a.storeOp != VK_ATTACHMENT_STORE_OP_STORE)) all_reloads = false;
    }
    if (all_reloads && dep_view && (b->pDepthAttachment->loadOp != VK_ATTACHMENT_LOAD_OP_LOAD || b->pDepthAttachment->storeOp != VK_ATTACHMENT_STORE_OP_STORE)) all_reloads = false;
    if (all_reloads && stn_view && (b->pStencilAttachment->loadOp != VK_ATTACHMENT_LOAD_OP_LOAD || b->pStencilAttachment->storeOp != VK_ATTACHMENT_STORE_OP_STORE)) all_reloads = false;
    l.reloads = all_reloads;

    if (n && im[0] && screens.count(im[0])) {
        present(l);
        return real.CmdBeginRendering(c, b);
    }
    if (begin_output_dyn(l, b, im[0], w, h)) return;
    if (pending_n.load(std::memory_order_relaxed)) look_at_outputs(l, n, im, true);
    sentinel(l, n, im, true);

    const bool z_same_or_single = (!dep_view || !stn_view || b->pDepthAttachment->imageView == b->pStencilAttachment->imageView);
    const bool z_no_resolve = (!dep_view || b->pDepthAttachment->resolveMode == VK_RESOLVE_MODE_NONE) && (!stn_view || b->pStencilAttachment->resolveMode == VK_RESOLVE_MODE_NONE);
    const bool c_valid = (b->colorAttachmentCount == 1 && col0 != nullptr &&
                          b->pColorAttachments[0].resolveMode == VK_RESOLVE_MODE_NONE &&
                          b->pColorAttachments[0].storeOp == VK_ATTACHMENT_STORE_OP_STORE);
    l.simple = !b->pNext && no_special_flags && b->layerCount == 1 && b->viewMask == 0 &&
               c_valid && z_same_or_single && z_no_resolve && (n == 1 || (n == 2 && z_idx == 1));

    for (uint32_t i = 0; i < n; i++) if (im[i]) if (Twin *g = twin(im[i])) {
        if (i == 0 && l.simple) { l.g = g; continue; }
        if (g->leads) { give_back(l, *g); leads(*g, false); stats.lowered++; }
    }
    if (!l.g) leave_list(l);
    if (cfg.noblend || cfg.before || cfg.copy) blend_begin(l);
    if (!l.g && l.z >= 0 && im[l.z]) {
        uses_scene(l, im[l.z]);
    }
    if (cfg.stencil & 2 && l.z >= 0 && im[l.z]) if (ZBuffer *f = lookup(zbufs, im[l.z]); f && f->knows) {
        const bool z_loads_stores = (!l.has_dyn_depth || (l.dyn_depth.loadOp == VK_ATTACHMENT_LOAD_OP_LOAD && l.dyn_depth.storeOp == VK_ATTACHMENT_STORE_OP_STORE)) &&
                                    (!l.has_dyn_stencil || (l.dyn_stencil.loadOp == VK_ATTACHMENT_LOAD_OP_LOAD && l.dyn_stencil.storeOp == VK_ATTACHMENT_STORE_OP_STORE));
        if (l.g ? !z_loads_stores : !l.reloads) f->knows = 0;
        l.follows = !l.g && f->knows;
    }
    if (!l.g) return real.CmdBeginRendering(c, b);
    l.clean = l.dyn_color.loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR;
    l.storez = n == 2 && (!l.has_dyn_depth || (l.dyn_depth.loadOp == VK_ATTACHMENT_LOAD_OP_LOAD && l.dyn_depth.storeOp == VK_ATTACHMENT_STORE_OP_STORE)) &&
               (!l.has_dyn_stencil || (l.dyn_stencil.loadOp == VK_ATTACHMENT_LOAD_OP_LOAD && l.dyn_stencil.storeOp == VK_ATTACHMENT_STORE_OP_STORE));
    l.clearz = n == 2 && ((l.has_dyn_depth && l.dyn_depth.loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR) ||
                          (l.has_dyn_stencil && l.dyn_stencil.loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR));
    l.pstate = PassState::Held;
}

static void finished(List &l) {
    bool finish_ = l.pstate == PassState::Present;
    l.pstate = PassState::None; l.g = nullptr; l.is_dynamic = false;
    if (finish_) { if (cfg.journal) journal_frame(l); end_of_frame(); }
}

template <class F> static void already_doubled(List &l, F emit) {
    if (cfg.neutral < 2 || l.pstate != PassState::Big) return;
    if (l.conditional.active || l.vertex_capture) { l.g->twice = false; return; }
    emit_closing(l);
    barrier(l.c);
    if (l.is_dynamic) {
        VkRenderingInfo ri = l.dyn_info;
        VkRenderingAttachmentInfo col = l.dyn_color;
        VkRenderingAttachmentInfo dep = l.dyn_depth;
        VkRenderingAttachmentInfo stn = l.dyn_stencil;
        if (l.done_twice) { col.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; col.storeOp = VK_ATTACHMENT_STORE_OP_STORE; }
        if (l.n == 2 && l.donez) {
            if (l.has_dyn_depth) { dep.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; dep.storeOp = VK_ATTACHMENT_STORE_OP_STORE; }
            if (l.has_dyn_stencil) { stn.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; stn.storeOp = VK_ATTACHMENT_STORE_OP_STORE; }
        }
        ri.pColorAttachments = &col;
        ri.pDepthAttachment = l.has_dyn_depth ? &dep : nullptr;
        ri.pStencilAttachment = l.has_dyn_stencil ? &stn : nullptr;
        real.CmdBeginRendering(l.c, &ri);
        emit();
        real.CmdEndRendering(l.c);
    } else {
        VkRenderPassBeginInfo b = l.begin_info;
        b.renderPass = variant(l.begin_info.renderPass, l.done_twice, l.n < 2 || !l.donez ? Load::Same : Load::Reloads);
        real.CmdBeginRenderPass(l.c, &b, VK_SUBPASS_CONTENTS_INLINE);
        emit();
        real.CmdEndRenderPass(l.c);
    }
    barrier(l.c);
    l.done_twice = l.donez = true;
    emit_opening(l, true);
}
template <class F> static void doubles(List &l, F emit) { if (cfg.neutral > 1 && l.pstate == PassState::Big) { Padlock k(mtx); already_doubled(l, emit); } }

void VKAPI_CALL CmdEndRenderPass(VkCommandBuffer c) {
    List &l = list(c); if (l.null_) { l.null_ = false; return; }
    if (l.output) { Padlock k(mtx); finish_output(l); l.pstate = PassState::None; return; }
    if (l.pstate < PassState::Held) { real.CmdEndRenderPass(c); if (l.blend.n) blend_finish(l); if (cfg.corner && l.pstate < PassState::Present && l.n && l.viewports && camera_with_part(l)) { Padlock k(mtx); if (Image *m = lookup(images, l.image[0])) m->part_w = std::fabs(l.viewport[0].width), m->part_h = std::fabs(l.viewport[0].height); } return finished(l); }
    Padlock k(mtx);
    if (l.pstate == PassState::Held) {
        if (l.clean || l.clearz) { open_pass(l, l.clean && !l.done ? Covers::Sure : Covers::No, l.clearz && !l.donez ? Need::Scene : Need::Free); already_doubled(l, [] {}); }
        else { stats.empty_passes++; l.pstate = PassState::None; l.g = nullptr; l.is_dynamic = false; return; }
    }
    real.CmdEndRenderPass(c);
    if (l.pstate == PassState::Big) set_viewports(l, false);
    finished(l);
}
void VKAPI_CALL CmdEndRenderPass2(VkCommandBuffer c, const VkSubpassEndInfo *e) { real.CmdEndRenderPass2(c, e); finished(list(c)); }
void VKAPI_CALL CmdEndRendering(VkCommandBuffer c) {
    List &l = list(c);
    if (l.output) { Padlock k(mtx); finish_output(l); l.pstate = PassState::None; l.is_dynamic = false; return; }
    if (l.pstate < PassState::Held) {
        real.CmdEndRendering(c);
        if (l.blend.n) blend_finish(l);
        if (cfg.corner && l.pstate < PassState::Present && l.n && l.viewports && camera_with_part(l)) {
            Padlock k(mtx);
            if (Image *m = lookup(images, l.image[0])) m->part_w = std::fabs(l.viewport[0].width), m->part_h = std::fabs(l.viewport[0].height);
        }
        return finished(l);
    }
    Padlock k(mtx);
    if (l.pstate == PassState::Held) {
        if (l.clean || l.clearz) { open_pass(l, l.clean && !l.done ? Covers::Sure : Covers::No, l.clearz && !l.donez ? Need::Scene : Need::Free); already_doubled(l, [] {}); }
        else { stats.empty_passes++; l.pstate = PassState::None; l.g = nullptr; l.is_dynamic = false; return; }
    }
    real.CmdEndRendering(c);
    if (l.pstate == PassState::Big) set_viewports(l, false);
    finished(l);
}

VkResult VKAPI_CALL BeginCommandBuffer(VkCommandBuffer c, const VkCommandBufferBeginInfo *b) {
    List &l = list(c);
    l = List();
    l.c = c;
    VkResult r = real.BeginCommandBuffer(c, b);
    if (!r && (pending_n.load(std::memory_order_relaxed) || urgent.load(std::memory_order_relaxed))) { Padlock k(mtx); late_outputs(l); }
    return r;
}

// ---------------------------------------------------------------- draws

bool covers_all(const List &l) {
    if (!l.viewports) return false;
    auto &v = l.viewport[0]; auto &r = l.scissor[0];
    float w = l.w, h = l.h;
    bool visible = v.x <= 0 && v.x + v.width >= w && (v.height > 0 ? v.y <= 0 && v.y + v.height >= h : v.y >= h && v.y + v.height <= 0);
    return visible && (!l.scissors || (r.offset.x <= 0 && r.offset.y <= 0 && r.offset.x + (double)r.extent.width >= w && r.offset.y + (double)r.extent.height >= h));
}
bool covers_corner(const List &l) {
    if (!cfg.corner || !l.viewports) return false;
    auto &v = l.viewport[0]; auto &r = l.scissor[0]; const float w = v.width, h = std::fabs(v.height), y = std::min(v.y, v.y + v.height);
    if (std::fabs(v.x) >= 1 || std::fabs(y) >= 1 || w * 3 < l.w || w > l.w - 1.f || std::fabs(w * l.h - h * l.w) > 2.f * l.w) return false;
    return !l.scissors || (r.offset.x <= 0 && r.offset.y <= 0 && r.offset.x + (double)r.extent.width >= w - 1 && r.offset.y + (double)r.extent.height >= h - 1);
}
static Scissor draw_zone(const List &l) {
    int64_t x0 = 0, y0 = 0, x1 = l.w, y1 = l.h;
    if (l.scissors) { auto &r = l.scissor[0]; x0 = std::max<int64_t>(x0, r.offset.x); y0 = std::max<int64_t>(y0, r.offset.y); x1 = std::min(x1, (int64_t)r.offset.x + r.extent.width); y1 = std::min(y1, (int64_t)r.offset.y + r.extent.height); }
    return {{(int)x0, (int)y0}, {(uint32_t)std::max<int64_t>(0, x1 - x0), (uint32_t)std::max<int64_t>(0, y1 - y0)}};
}
constexpr uint32_t BYTE_FACTOR = 24;
static bool can_correct(const List &l, const Twin &g) {
    return l.factor > 0 && l.playout && (!g.big.image || (fabsf(g.big.w - g.w * l.factor) < 1 && fabsf(g.big.h - g.h * l.factor) < 1));
}
static void set_factor(List &l, float v) { real.CmdPushConstants(l.c, l.playout, l.stages, BYTE_FACTOR, 4, &v); l.placed = v; }
static void restores(List &l) { set_factor(l, l.factor); }
static void correct(List &l, const Pipe &t) {
    if (!t.coords || !(l.factor > 0)) return;
    float v = l.pstate == PassState::Big && !cfg.neutral ? 1.f : l.factor;
    if (l.pstate == PassState::Big) stats.coords++;
    if (v != l.placed) set_factor(l, v);
}
static void follows(List &l) {
    if (l.seen != l.pipe) { Padlock k(mtx); Pipe *q = lookup(pipes, l.pipe); l.seen = l.pipe; l.seen_writes = q ? q->writes : 3; }
    if (!l.seen_writes) return;
    Padlock k(mtx);
    ZBuffer *f = lookup(zbufs, l.image[l.z]);
    if (f) f->knows &= ~l.seen_writes;
    l.follows = f && f->knows;
}
static bool menu_clears(List &l, int aspects, const VkRect2D &q, const VkClearDepthStencilValue &v, Covers covers) {
    Twin &g = *l.g;
    if (owing.load(std::memory_order_relaxed) && overwrites_mask(l.image[1], aspects, q)) outside(l, [&] { flush_masks(l.c, l.image[1]); });
    record_clear(l.image[1], aspects, q);
    l.wants_zbuf = true;
    if (l.pstate == PassState::Small && can_go_up(l)) upscale_midway(l);
    else if (l.pstate == PassState::Held && g.streaks >= turn(g)) open_pass(l, covers, Need::Free);
    else if (l.pstate == PassState::Big && !l.zbuf_live) { emit_closing(l); emit_opening(l, true); }
    l.wants_zbuf = false;
    if (l.pstate != PassState::Big) return false;
    if (Mask *k = mask(l)) clear_mask(*k, aspects, q, v);
    return true;
}
static bool clear_known(List &l, int uses) {
    ZBuffer *f = lookup(zbufs, l.image[1]);
    if (!f || !f->copyable || (f->knows & uses) != uses || !whole_area(l) || l.conditional.active || l.conditional.pending) return false;
    const VkRect2D q{{0, 0}, {l.w, l.h}};
    const VkClearDepthStencilValue v = f->value;
    if (menu_clears(l, uses, q, v, l.clean && !l.done ? Covers::Sure : Covers::No)) {
        VkClearAttachment a{};
        if (uses & 1) a.aspectMask |= VK_IMAGE_ASPECT_DEPTH_BIT;
        if (uses & 2) a.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
        a.clearValue.depthStencil = v;
        VkClearRect x{at_big(*l.g, q), 0, 1};
        real.CmdClearAttachments(l.c, 1, &a, 1, &x);
    }
    stats.zbufs_known++;
    return true;
}
static void open_queries(List &l) {
    l.query_waits = false;
    for (auto &q : l.queries) if (q.how == List::Query::Pending) { real.CmdBeginQuery(l.c, q.pool, q.i, q.f); q.how = List::Query::Open; }
}
static void before_draw(List &l, uint32_t vertices) {
    if (l.first || l.blend.n) blend_on_draw(l, vertices);
    if (camera_running()) camera_draw(l, vertices);
    if (cfg.jitter || l.jitter_set) camera_shake(l, vertices);
    if (l.output) { Padlock k(mtx); release_output(l); }
    if (l.pstate < PassState::Held) { if (l.query_waits) open_queries(l); if (l.follows) follows(l); if (l.placed != l.factor) restores(l); return; }
    Padlock k(mtx);
    Twin &g = *l.g;
    Pipe *q = lookup(pipes, l.pipe);
    Pipe t = q ? *q : Pipe();
    const bool spared = cfg.title & 2 && l.n == 1 && l.z < 0 && t.uses; if (spared) t.uses = t.writes = t.looks = 0;
    if (l.factor > 0) g.factor = l.factor;
    bring_up_to_date(g);
    if (camera_running() && !(t.uses & 1) && g.role != Role::Copy) camera_in_final(l);
    bool full_screen = vertices && vertices <= 6 && t.covers && covers_all(l);
    Need need = Need::Free;
    if (t.coords && !(cfg.pixel && can_correct(l, g))) need = Need::Scene;
    if (l.n == 2 && t.uses && need == Need::Free) {
        Scissor zone = draw_zone(l);
        bool menu = cfg.mask && is_menus(l.image[1], t.uses, zone), own = menu || (cfg.mask && cfg.stencil & 2 && clear_known(l, t.uses));
        Mask *m = own && g.big.image ? mask(l) : nullptr;
        bool valid = m && valid_at(*m, t.uses, zone);
        if (menu && !valid && (cfg.stencil & 6) == 6 && clear_known(l, t.uses)) { m = g.big.image ? mask(l) : nullptr; valid = m && valid_at(*m, t.uses, zone); if (valid) stats.zbufs_remembered++; }
        if (!valid && cfg.mask && cfg.stencil & 1 && !t.looks && zbufs[l.image[1]].copyable) l.seed_kind = t.writes;
        else if (!own) { need = Need::Scene; if (menus.load(std::memory_order_relaxed)) is_scenes(l.image[1]); }
        else if (!valid) need = Need::Mask;
        else stats.masks++;
    }
    else if (full_screen && g.frame_draws && l.n_reads && !reads_big(l)) { if (is_picture(l)) stats.pictures++; else { need = Need::Effect; stats.effects++; } }
    bool streak = need == Need::Scene || need == Need::Effect;
    if (streak && !g.in_streak) g.streaks++;
    g.in_streak = streak;
    g.frame_draws++;
    if (l.pstate == PassState::Big && (need == Need::Scene || need == Need::Mask)) downscale(l);
    else if (l.pstate == PassState::Small && need == Need::Free && can_go_up(l)) upscale_midway(l);
    else if (l.pstate == PassState::Held) { l.whole = vertices && vertices <= 6 && covers_all(l) && !t.uses; l.corner = !l.whole && vertices && vertices <= 6 && !t.uses && covers_corner(l); if (l.corner && l.g) l.g->corner = frame; open_pass(l, l.clean && !l.done ? Covers::Sure : full_screen && !t.uses ? Covers::Likely : Covers::No, need, spared); l.whole = l.corner = false; }
    if (l.seed_kind && l.pstate == PassState::Big) {
        Mask *m = mask(l);
        if (!m) downscale(l);
        else if (!l.zbuf_live || !valid_at(*m, l.seed_kind, {{0, 0}, {l.w, l.h}})) { emit_closing(l); emit_opening(l, true); }
    }
    l.seed_kind = 0;
    if (l.n == 2 && t.writes && cfg.stencil & 2) forget_known(l.image[1], t.writes);
    if (l.pstate == PassState::Big && l.n == 2 && t.writes) if (Mask *m = mask(l)) write_mask(*m, t.writes);
    if (full_screen && !t.uses && l.pstate == PassState::Big) covered(g);
    if (cfg.before) copy_final(l, full_screen && !t.uses);
    correct(l, t);
    g.draws++;
}
#define DRAW(vertices, call) { if (!list(c).null_) { before_draw(list(c), vertices); call; doubles(list(c), [&] { call; }); } }
void VKAPI_CALL CmdDraw(VkCommandBuffer c, uint32_t n, uint32_t i, uint32_t v, uint32_t f) {
    List &l = list(c); if (l.null_) return; if (l.output) { Padlock k(mtx); if (record_draw(l, n, i, v, f)) return; }
    before_draw(list(c), n * i);
    real.CmdDraw(c, n, i, v, f);
    doubles(list(c), [&] { real.CmdDraw(c, n, i, v, f); });
}
void VKAPI_CALL CmdDrawIndexed(VkCommandBuffer c, uint32_t n, uint32_t i, uint32_t x, int32_t v, uint32_t f) { list(c).start = (uint64_t)(uint32_t)v << 32 | (x + 1ull); DRAW(n * i, real.CmdDrawIndexed(c, n, i, x, v, f)) list(c).start = 0; }
void VKAPI_CALL CmdDrawIndirect(VkCommandBuffer c, VkBuffer b, VkDeviceSize o, uint32_t n, uint32_t s) DRAW(0, real.CmdDrawIndirect(c, b, o, n, s))
void VKAPI_CALL CmdDrawIndexedIndirect(VkCommandBuffer c, VkBuffer b, VkDeviceSize o, uint32_t n, uint32_t s) DRAW(0, real.CmdDrawIndexedIndirect(c, b, o, n, s))
void VKAPI_CALL CmdDrawIndirectCount(VkCommandBuffer c, VkBuffer b, VkDeviceSize o, VkBuffer cb, VkDeviceSize co, uint32_t m, uint32_t s) DRAW(0, real.CmdDrawIndirectCount(c, b, o, cb, co, m, s))
void VKAPI_CALL CmdDrawIndexedIndirectCount(VkCommandBuffer c, VkBuffer b, VkDeviceSize o, VkBuffer cb, VkDeviceSize co, uint32_t m, uint32_t s) DRAW(0, real.CmdDrawIndexedIndirectCount(c, b, o, cb, co, m, s))
void VKAPI_CALL CmdDrawIndirectByteCountEXT(VkCommandBuffer c, uint32_t i, uint32_t f, VkBuffer b, VkDeviceSize o, uint32_t d, uint32_t s) DRAW(0, real.CmdDrawIndirectByteCountEXT(c, i, f, b, o, d, s))
void VKAPI_CALL CmdDrawMultiEXT(VkCommandBuffer c, uint32_t n, const VkMultiDrawInfoEXT *p, uint32_t i, uint32_t f, uint32_t s) DRAW(n == 1 ? p->vertexCount * i : 0, real.CmdDrawMultiEXT(c, n, p, i, f, s))
void VKAPI_CALL CmdDrawMultiIndexedEXT(VkCommandBuffer c, uint32_t n, const VkMultiDrawIndexedInfoEXT *p, uint32_t i, uint32_t f, uint32_t s, const int32_t *o) { list(c).start = n == 1 ? (uint64_t)(uint32_t)(o ? *o : p->vertexOffset) << 32 | (p->firstIndex + 1ull) : 0; DRAW(n == 1 ? p->indexCount * i : 0, real.CmdDrawMultiIndexedEXT(c, n, p, i, f, s, o)) list(c).start = 0; }

// ---------------------------------------------------------------- clears inside the pass

void VKAPI_CALL CmdClearAttachments(VkCommandBuffer c, uint32_t n, const VkClearAttachment *a, uint32_t m, const VkClearRect *r) {
    List &l = list(c); if (l.null_) return;
    if (l.output && n && m) { Padlock k(mtx); if (record_clear(l, n, a, m, r)) return; release_output(l); }
    if (cfg.stencil & 2 && n && m && l.z >= 0 && l.pstate >= PassState::Foreign) {
        Padlock k(mtx);
        for (uint32_t i = 0; i < n; i++) if (int as = (a[i].aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT ? 1 : 0) | (a[i].aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT ? 2 : 0)) {
            if (l.g) { forget_known(l.image[l.z], as); continue; }
            record_known(l.image[l.z], as, r[0].rect, a[i].clearValue.depthStencil, m == 1 && !l.conditional.active && !l.conditional.pending);
            l.follows = true;
        }
    }
    if (l.query_waits) open_queries(l);
    if (l.pstate < PassState::Held || !n || !m) return real.CmdClearAttachments(c, n, a, m, r);
    Padlock k(mtx);
    Twin &g = *l.g;
    bring_up_to_date(g);
    struct Record {
        List &l; uint32_t n, m; const VkClearAttachment *a; const VkClearRect *r; bool up = false;
        ~Record() {
            if (l.n == 2) for (uint32_t i = 0; i < n; i++) if (int as = of_zbuf(1, a + i)) {
                if (up || !l.storez || (cfg.stencil & 6) != 6) forget_known(l.image[1], as);
                else record_known(l.image[1], as, r[0].rect, a[i].clearValue.depthStencil, m == 1 && !l.conditional.active && !l.conditional.pending);
            }
        }
    } record{l, n, m, a, r};
    std::vector<VkClearAttachment> color, zbuf;
    for (uint32_t i = 0; i < n; i++) if (a[i].aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) { if (a[i].colorAttachment == 0) color.push_back(a[i]); } else if (l.n == 2) zbuf.push_back(a[i]);
    auto &q = r[0].rect;
    bool all = !color.empty() && q.offset.x <= 0 && q.offset.y <= 0 && q.extent.width >= l.w && q.extent.height >= l.h && !l.conditional.active && !l.conditional.pending;
    Covers covers = all || (l.clean && !l.done) ? Covers::Sure : Covers::No;
    bool origin = false;
    if (!zbuf.empty() && cfg.mask && m == 1 && !l.conditional.active && !l.conditional.pending && lookup(zbufs, l.image[1]) && zbufs[l.image[1]].copyable) {
        int aspects = 0;
        VkClearDepthStencilValue v{};
        for (auto &x : zbuf) { if (x.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) { aspects |= 1; v.depth = x.clearValue.depthStencil.depth; } if (x.aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) { aspects |= 2; v.stencil = x.clearValue.depthStencil.stencil; } }
        if (menu_clears(l, aspects, q, v, covers)) {
            record.up = true;
            VkClearRect x = *r;
            x.rect = at_big(g, q);
            real.CmdClearAttachments(c, n, a, 1, &x);
            return already_doubled(l, [&] { real.CmdClearAttachments(c, n, a, 1, r); });
        }
    }
    if (!zbuf.empty() && clears_whole(l, m, r)) pardon_masks(l.image[1], of_zbuf(zbuf.size(), zbuf.data()));
    if (l.pstate == PassState::Small) return real.CmdClearAttachments(c, n, a, m, r);
    if (!zbuf.empty()) {
        if (l.pstate == PassState::Held && g.streaks < turn(g)) { bool before = g.leads; open_pass(l, covers, Need::Scene); if (before) g.step_downs--; return real.CmdClearAttachments(c, n, a, m, r); }
        if (l.pstate == PassState::Big) { emit_closing(l); origin = true; }
        else if (l.clean && !l.done && g.leads) { if (!whole_area(l)) give_back(l, g); leads(g, false); }
        emit_opening(l, false, false);
        real.CmdClearAttachments(c, zbuf.size(), zbuf.data(), m, r);
        PassState p = l.pstate; l.pstate = PassState::Small;
        emit_closing(l);
        l.pstate = p;
        stats.clears_aside++;
    }
    if (origin) emit_opening(l, true);
    if (color.empty()) return;
    if (l.pstate == PassState::Held) open_pass(l, covers, Need::Free);
    if (l.pstate != PassState::Big) return real.CmdClearAttachments(c, color.size(), color.data(), m, r);
    std::vector<VkClearRect> x(r, r + m);
    for (auto &y : x) y.rect = at_big(g, y.rect);
    real.CmdClearAttachments(c, color.size(), color.data(), m, x.data());
    already_doubled(l, [&] { real.CmdClearAttachments(c, color.size(), color.data(), m, r); });
}

// ---------------------------------------------------------------- state that has to be followed

void VKAPI_CALL CmdBindPipeline(VkCommandBuffer c, VkPipelineBindPoint b, VkPipeline p) {
    if (b == VK_PIPELINE_BIND_POINT_GRAPHICS) { list(c).pipe = p; texturas_pipe(p); } else if (b == VK_PIPELINE_BIND_POINT_COMPUTE) list(c).compute_pipe = p;
    real.CmdBindPipeline(c, b, p);
}
void VKAPI_CALL CmdBindIndexBuffer(VkCommandBuffer c, VkBuffer b, VkDeviceSize o, VkIndexType t) { list(c).indices = {b, o, t}; real.CmdBindIndexBuffer(c, b, o, t); }
void VKAPI_CALL CmdSetViewport(VkCommandBuffer c, uint32_t f, uint32_t n, const VkViewport *v) {
    List &l = list(c);
    for (uint32_t i = 0; i < n && f + i < MAX_VIEWPORTS; i++) l.viewport[f + i] = v[i];
    l.viewports = std::min<uint32_t>(std::max(l.viewports, f + n), MAX_VIEWPORTS); l.viewports_dynamic = false; l.used_viewport_count = false;
    if (l.pstate == PassState::Big) set_viewports(l, true); else real.CmdSetViewport(c, f, n, v);
    l.jitter_set = false; if (l.clipped) camera_clip(l);
}
void VKAPI_CALL CmdSetScissor(VkCommandBuffer c, uint32_t f, uint32_t n, const VkRect2D *r) {
    List &l = list(c);
    for (uint32_t i = 0; i < n && f + i < MAX_VIEWPORTS; i++) l.scissor[f + i] = r[i];
    l.scissors = std::min<uint32_t>(std::max(l.scissors, f + n), MAX_VIEWPORTS); l.used_scissor_count = false;
    if (l.pstate == PassState::Big) set_viewports(l, true); else real.CmdSetScissor(c, f, n, r);
    if (l.clipped) { l.clipped = false; camera_clip(l); }
}
static void viewports_with_number(List &l) { if (l.output) { Padlock k(mtx); release_output(l); } l.viewports_dynamic = true; if (l.pstate == PassState::Big) { Padlock k(mtx); downscale(l); } }
void VKAPI_CALL CmdSetViewportWithCount(VkCommandBuffer c, uint32_t n, const VkViewport *v) {
    List &l = list(c);
    if (n > MAX_VIEWPORTS) { viewports_with_number(l); return real.CmdSetViewportWithCount(c, n, v); }
    for (uint32_t i = 0; i < n; i++) l.viewport[i] = v[i];
    l.viewports = n; l.viewports_dynamic = false; l.used_viewport_count = true;
    if (l.pstate == PassState::Big) set_viewports(l, true); else real.CmdSetViewportWithCount(c, n, v);
    l.jitter_set = false; if (l.clipped) camera_clip(l);
}
void VKAPI_CALL CmdSetScissorWithCount(VkCommandBuffer c, uint32_t n, const VkRect2D *r) {
    List &l = list(c);
    if (n > MAX_VIEWPORTS) { viewports_with_number(l); return real.CmdSetScissorWithCount(c, n, r); }
    for (uint32_t i = 0; i < n; i++) l.scissor[i] = r[i];
    l.scissors = n; l.used_scissor_count = true;
    if (l.pstate == PassState::Big) set_viewports(l, true); else real.CmdSetScissorWithCount(c, n, r);
    if (l.clipped) { l.clipped = false; camera_clip(l); }
}

void VKAPI_CALL CmdPushConstants(VkCommandBuffer c, VkPipelineLayout y, VkShaderStageFlags e, uint32_t o, uint32_t n, const void *p) {
    real.CmdPushConstants(c, y, e, o, n, p);
    List &l = list(c);
    if (cfg.output) {
        auto &x = l.pushc;
        int i = 0;
        constexpr int fit = sizeof x.chunk / sizeof *x.chunk;
        while (i < x.n && !(x.chunk[i].stages == e && x.chunk[i].start == o && x.chunk[i].bytes == n)) i++;
        if (i < fit && o + n <= 128) {
            if (i == x.n) x.n++;
            auto &t = x.chunk[i];
            t.playout = y; t.stages = e; t.start = o; t.bytes = n; t.turn = ++x.turn; memcpy(t.data, p, n);
        } else x.doubtful = true;
    }
    if (o == BYTE_FACTOR && n == 4 && (e & VK_SHADER_STAGE_FRAGMENT_BIT)) { float f; memcpy(&f, p, 4); l.factor = l.placed = f > .1f && f < 9.f ? f : 0; l.playout = y; l.stages = e; if (l.factor > 0) note_factor(f); }
    else if (o < BYTE_FACTOR + 4 && o + n > BYTE_FACTOR) l.factor = l.placed = 0;
}

// ---------------------------------------------------------------- queries, conditional draw and vertex capture

void VKAPI_CALL CmdBeginQuery(VkCommandBuffer c, VkQueryPool q, uint32_t i, VkQueryControlFlags f) {
    List &l = list(c);
    if (l.output) { Padlock k(mtx); release_output(l); }
    bool wait = l.pstate == PassState::Held;
    if (!wait && l.pstate == PassState::Foreign && l.reloads && l.queries.empty() && leading.load(std::memory_order_relaxed)) wait = l.query_waits = true;
    if (l.pstate != PassState::None) l.queries.push_back({wait ? List::Query::Pending : List::Query::Open, q, i, f});
    if (!wait) real.CmdBeginQuery(c, q, i, f);
}
void VKAPI_CALL CmdEndQuery(VkCommandBuffer c, VkQueryPool q, uint32_t i) {
    List &l = list(c);
    for (auto x = l.queries.begin(); x != l.queries.end(); ++x) if (x->pool == q && x->i == i) {
        auto how = x->how; auto f = x->f;
        l.queries.erase(x);
        if (l.queries.empty()) l.query_waits = false;
        if (how == List::Query::Cut) return;
        if (how == List::Query::Pending) real.CmdBeginQuery(c, q, i, f);
        break;
    }
    real.CmdEndQuery(c, q, i);
}
void VKAPI_CALL CmdBeginConditionalRenderingEXT(VkCommandBuffer c, const VkConditionalRenderingBeginInfoEXT *b) {
    List &l = list(c);
    if (l.output) { Padlock k(mtx); release_output(l); }
    if (l.query_waits) open_queries(l);
    l.conditional = {true, l.pstate != PassState::None, false, *b};
    if (b->pNext) l.conditional.info.pNext = nullptr;
    if (l.pstate == PassState::Held) { l.conditional.active = false; l.conditional.pending = true; return; }
    real.CmdBeginConditionalRenderingEXT(c, b);
}
void VKAPI_CALL CmdEndConditionalRenderingEXT(VkCommandBuffer c) {
    List &l = list(c);
    bool active = l.conditional.active;
    l.conditional = {};
    if (active) real.CmdEndConditionalRenderingEXT(c);
}
void VKAPI_CALL CmdBeginTransformFeedbackEXT(VkCommandBuffer c, uint32_t f, uint32_t n, const VkBuffer *b, const VkDeviceSize *o) {
    List &l = list(c);
    if (l.output) { Padlock k(mtx); release_output(l); }
    if (l.pstate == PassState::Held) { Padlock k(mtx); bring_up_to_date(*l.g); open_pass(l, Covers::No, Need::Scene); }
    else if (l.pstate == PassState::Big) { Padlock k(mtx); downscale(l); }
    if (l.query_waits) open_queries(l);
    if (l.g && l.n == 2) { Padlock k(mtx); forget_known(l.image[1]); }
    l.vertex_capture++;
    real.CmdBeginTransformFeedbackEXT(c, f, n, b, o);
}
void VKAPI_CALL CmdEndTransformFeedbackEXT(VkCommandBuffer c, uint32_t f, uint32_t n, const VkBuffer *b, const VkDeviceSize *o) {
    List &l = list(c);
    if (l.vertex_capture > 0) l.vertex_capture--;
    real.CmdEndTransformFeedbackEXT(c, f, n, b, o);
}

// ---------------------------------------------------------------- reads

static bool with_role(const List &l) { return l.pstate >= PassState::Held; }
static bool reads_per_pixel(const List &l, VkPipelineBindPoint b) {
    Pipe *t = lookup(pipes, b == VK_PIPELINE_BIND_POINT_COMPUTE ? l.compute_pipe : l.pipe);
    return !t || t->reads_pixel;
}
static bool repeats(const List &l, VkPipelineBindPoint b) { Pipe *t = lookup(pipes, b == VK_PIPELINE_BIND_POINT_COMPUTE ? l.compute_pipe : l.pipe); return !t || t->repeats; }
void copy_out(List &, VkImage from, VkImage a) {
    Twin *g = twin(from); if (!g || g->role != Role::Final || !g->leads || twin(a)) return;
    if (outbound.a != a || outbound.from != from) outbound = {from, a, frame, -9, 0};
    outbound.photo = frame; stats.copies_out++;
}
static void copy_comes_back(List &l) {
    if (!with_role(l) || l.g->role != Role::Final || l.g->image != outbound.from || outbound.photo != frame || outbound.lap == frame || repeats(l, VK_PIPELINE_BIND_POINT_GRAPHICS)) return;
    outbound.times = outbound.lap + 3 >= frame ? outbound.times + 1 : 1; outbound.lap = frame; stats.copies_back++;
    if (outbound.times >= 2) { new_one(outbound.a, Role::Copy); outbound = {}; }
}
bool only_textures(const List &l) {
    if (l.reading_n < 0) return false;
    Padlock k(mtx);
    for (int i = 0; i < l.reading_n; i++) { View *v = lookup(views, l.reading[i]); if (Image *m = v ? lookup(images, v->image) : nullptr; !m || m->drawn) return false; }
    return true;
}
static VkImageView which_view(List &l, VkPipelineBindPoint b, VkDescriptorType type, VkImageView v) {
    if (!v) return VK_NULL_HANDLE;
    View *q = lookup(views, v);
    if (q && !q->candidate && owing.load(std::memory_order_relaxed) && owes_mask(q->image)) outside(l, [&] { flush_masks(l.c, q->image); });
    if (!q || !q->candidate) return VK_NULL_HANDLE;
    if (type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) if (Image *m = lookup(images, q->image)) m->drawn = true;
    if (on_trial.load(std::memory_order_relaxed) || pending_n.load(std::memory_order_relaxed)) veto_output(q->image);
    if (with_role(l) && b == VK_PIPELINE_BIND_POINT_GRAPHICS && l.n_reads < 8 && q->image != l.image[0]) l.read_image[l.n_reads++] = q->image;
    if (n_borrowed.load(std::memory_order_relaxed)) if (Twin **p = lookup(borrows, q->image); p && l.g != *p) outside(l, [&] { sentinel(l, 1, &q->image, false); });
    if (cfg.copy && outbound.a == q->image && b == VK_PIPELINE_BIND_POINT_GRAPHICS) copy_comes_back(l);
    if (l.change.image == q->image && b == VK_PIPELINE_BIND_POINT_GRAPHICS) return view_at(*l.change.per, v);
    Twin *g = twin(q->image);
    if (l.pstate == PassState::Present && cfg.scaler && (!g || g->role == Role::Copy)) g = new_one(q->image, Role::Screen);
    if (g && !g->factor && l.pstate == PassState::Present && l.w > g->w && l.h > g->h) {
        const float pf = (float)l.w / (float)g->w;
        if (pf >= 1.05f && pf <= 4.f) g->factor = pf;
    }
    if (g && g != l.g && (l.pstate == PassState::Present ? g->role == Role::Screen : with_role(l) && g->role == Role::Final && l.g->role == Role::Screen)) { g->finished = g->gets_blitted = true; g->unblitted = 0; }
    if (g && g->role == Role::Copy && l.pstate != PassState::Present && (reads_per_pixel(l, b) || repeats(l, b))) g->vetoed = frame + 120;
    if (!g || !g->leads) return VK_NULL_HANDLE;
    if (l.pstate == PassState::Present) stats.crisp++;
    g->usage = frame;
    if (type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
        stats.storage++;
        if (l.g == g && l.pstate == PassState::Big) { downscale(l); return VK_NULL_HANDLE; }
        if (give_back_now(l, *g)) { leads(*g, false); return VK_NULL_HANDLE; }
    } else if (l.pstate != PassState::Present && (reads_per_pixel(l, b) || (g->role == Role::Copy && repeats(l, b)))) {
        stats.read_per_pixel++;
        if (give_back_now(l, *g)) return VK_NULL_HANDLE;
    }
    return big_view(*g, v);
}
static VkSampler which_sampler(List &l, VkPipelineBindPoint b, VkDescriptorType type, const VkDescriptorImageInfo &i) {
    if (b != VK_PIPELINE_BIND_POINT_GRAPHICS || type != VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER || !with_role(l)) return VK_NULL_HANDLE;
    SamplerInfo *f = lookup(samplers, i.sampler);
    View *q = f ? lookup(views, i.imageView) : nullptr;
    if (!q || !q->candidate || q->image == l.g->image) return VK_NULL_HANDLE;
    Image *m = lookup(images, q->image);
    if (!m || m->ci.extent.width != l.g->w || m->ci.extent.height != l.g->h) return VK_NULL_HANDLE;
    if (Twin *g = twin(q->image); g && g->leads) return VK_NULL_HANDLE;
    if (l.g->role == Role::Copy && !l.g->leads) return VK_NULL_HANDLE;
    stats.softened++;
    return f->soft;
}
static bool replace(List &l, VkPipelineBindPoint b, VkDescriptorType type, VkDescriptorImageInfo &i) {
    VkSampler f = which_sampler(l, b, type, i);
    VkImageView v = which_view(l, b, type, i.imageView);
    if (f) i.sampler = f;
    if (v) i.imageView = v;
    return f || v;
}
static bool alert_until(const List &l) { return (cfg.brief ? on_trial_readable : on_trial).load(std::memory_order_relaxed) || leading.load(std::memory_order_relaxed) || owing.load(std::memory_order_relaxed) || with_role(l) || (l.pstate == PassState::Present && cfg.scaler); }

static void push_template(List &l, VkDescriptorUpdateTemplate t, VkPipelineLayout y, uint32_t s, const void *data);
void VKAPI_CALL CmdPushDescriptorSetWithTemplateKHR(VkCommandBuffer c, VkDescriptorUpdateTemplate t, VkPipelineLayout y, uint32_t s, const void *data) {
    List &l = list(c);
    l.bound = {};
    struct Later { List &l; VkDescriptorUpdateTemplate t; const void *d; ~Later() { if (camera_running()) camera_push(l, t, d); } } later{l, t, data};
    if (camera_running()) camera_notify(l, t);
    if (l.first) blend_on_read(l, t, data);
    const bool looks = alert_until(l); if (!looks && !cfg.textures) return real.CmdPushDescriptorSetWithTemplateKHR(c, t, y, s, data);
    const Review r = texturas_review(l, t, data, looks); data = r.data; if (l.source) { l.reading_n = r.all && __builtin_popcount(r.owns) <= 8 ? 0 : -1; if (!l.reading_n) for (uint32_t q = r.owns; q; q &= q - 1) l.reading[l.reading_n++] = ((const VkDescriptorImageInfo *)((const uint8_t *)data + r.at[__builtin_ctz(q)]))->imageView; } if (!looks) return real.CmdPushDescriptorSetWithTemplateKHR(c, t, y, s, data);
    const bool store = scene_mode() && with_role(l), few_samples = r.all && (cfg.remember & 1 || !owing.load(std::memory_order_relaxed)); const uint32_t look = r.owns | r.zbufs;
    if (few_samples && !look && !store && !(cfg.remember & 16)) { l.n_reads = 0; return real.CmdPushDescriptorSetWithTemplateKHR(c, t, y, s, data); }
    Padlock k(mtx);
    if (store) if (Template *p = lookup(templates, t); p && p->point == VK_PIPELINE_BIND_POINT_GRAPHICS) { l.pushed.t = t; l.pushed.y = y; l.pushed.s = s; l.pushed.d.assign((const uint8_t *)data, (const uint8_t *)data + p->bytes); }
    if (!few_samples) { stats.tex_slow++; return push_template(l, t, y, s, data); }
    if (cfg.remember & 16 && owing.load(std::memory_order_relaxed)) if (Template *p = lookup(templates, t)) for (auto &e : p->images) for (uint32_t i = 0; i < e.n; i++) { const size_t o = e.start + i * e.step; bool current = false; for (uint32_t q = look; q; q &= q - 1) current = current || r.at[__builtin_ctz(q)] == o; View *v = current ? nullptr : lookup(views, ((const VkDescriptorImageInfo *)((const uint8_t *)data + o))->imageView); stats.tex_tried++; if (v && (v->candidate || owes_mask(v->image))) stats.tex_changing++; }
    static thread_local std::vector<uint8_t> copy_buf; const uint8_t *d = (const uint8_t *)data; l.n_reads = 0;
    for (uint32_t q = look; q; q &= q - 1) {
        const uint32_t o = r.at[__builtin_ctz(q)]; VkDescriptorImageInfo x = *(const VkDescriptorImageInfo *)(d + o); if (!replace(l, VK_PIPELINE_BIND_POINT_GRAPHICS, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, x)) continue;
        if (d == data) copy_buf.assign(d, d + r.bytes), d = copy_buf.data();
        *(VkDescriptorImageInfo *)(copy_buf.data() + o) = x;
    }
    real.CmdPushDescriptorSetWithTemplateKHR(c, t, y, s, d);
}
static void push_template(List &l, VkDescriptorUpdateTemplate t, VkPipelineLayout y, uint32_t s, const void *data) {
    static thread_local std::vector<uint8_t> copy_data;
    const uint8_t *d = (const uint8_t *)data;
    if (Template *p = lookup(templates, t)) {
        if (p->point == VK_PIPELINE_BIND_POINT_GRAPHICS) l.n_reads = 0;
        for (auto &e : p->images) for (uint32_t i = 0; i < e.n; i++) {
            size_t o = e.start + i * e.step;
            VkDescriptorImageInfo x = *(const VkDescriptorImageInfo *)(d + o);
            if (!replace(l, p->point, e.type, x)) continue;
            if (d == data) { copy_data.assign(d, d + p->bytes); d = copy_data.data(); }
            *(VkDescriptorImageInfo *)(copy_data.data() + o) = x;
        }
    }
    real.CmdPushDescriptorSetWithTemplateKHR(l.c, t, y, s, d);
}
void VKAPI_CALL CmdPushDescriptorSetKHR(VkCommandBuffer c, VkPipelineBindPoint b, VkPipelineLayout y, uint32_t s, uint32_t n, const VkWriteDescriptorSet *w) {
    List &l = list(c);
    l.bound = {};
    if (!alert_until(l)) return real.CmdPushDescriptorSetKHR(c, b, y, s, n, w);
    std::vector<VkWriteDescriptorSet> x(w, w + n);
    std::vector<std::vector<VkDescriptorImageInfo>> data(n);
    Padlock k(mtx);
    if (b == VK_PIPELINE_BIND_POINT_GRAPHICS) l.n_reads = 0;
    for (uint32_t i = 0; i < n; i++) if (w[i].descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER || w[i].descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || w[i].descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
        data[i].assign(w[i].pImageInfo, w[i].pImageInfo + w[i].descriptorCount);
        for (auto &q : data[i]) replace(l, b, w[i].descriptorType, q);
        x[i].pImageInfo = data[i].data();
    }
    real.CmdPushDescriptorSetKHR(c, b, y, s, n, x.data());
}

static VkDescriptorSet free_dset(VkDescriptorSetLayout layout, const SetLayout &k) {
    auto &v = every_dsets[layout];
    for (auto &x : v) for (int i = 0; i < 64; i++) if (x.usage[i] + 8 < frame) { x.usage[i] = frame; return x.s[i]; }
    if (v.size() >= 8) return VK_NULL_HANDLE;
    std::vector<VkDescriptorPoolSize> t;
    for (auto &e : k.slots) t.push_back({e.type, e.n * 64});
    VkDescriptorPoolCreateInfo c{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 64, (uint32_t)t.size(), t.data()};
    VkDescriptorPool p;
    if (real.CreateDescriptorPool(device, &c, nullptr, &p)) return VK_NULL_HANDLE;
    std::vector<VkDescriptorSetLayout> layouts64(64, layout);
    VkDescriptorSetAllocateInfo a{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, p, 64, layouts64.data()};
    Copies x;
    x.pool = p;
    if (real.AllocateDescriptorSets(device, &a, x.s)) { real.DestroyDescriptorPool(device, p, nullptr); return VK_NULL_HANDLE; }
    std::fill(x.usage, x.usage + 64, LONG_MIN / 2);
    x.usage[0] = frame;
    v.push_back(x);
    return x.s[0];
}
VkDescriptorSet bind_set(List &l, VkPipelineBindPoint b, VkDescriptorSet s) {
    DescSet *k = lookup(dsets, s);
    if (!k || k->images.empty()) return s;
    std::vector<std::pair<const Descriptor *, VkDescriptorImageInfo>> changes;
    for (auto &x : k->images) if (VkDescriptorImageInfo i = x.info; replace(l, b, x.type, i)) changes.push_back({&x, i});
    if (changes.empty()) return s;
    SetLayout *layout = lookup(layouts, k->layout);
    VkDescriptorSet o = layout && layout->copyable ? free_dset(k->layout, *layout) : VK_NULL_HANDLE;
    if (!o) {
        for (auto &x : changes) if (View *v = lookup(views, x.first->info.imageView)) if (Twin *g = twin(v->image)) give_back_now(l, *g);
        return s;
    }
    std::vector<VkCopyDescriptorSet> copies;
    for (auto &e : layout->slots) copies.push_back({VK_STRUCTURE_TYPE_COPY_DESCRIPTOR_SET, nullptr, s, e.slot, 0, o, e.slot, 0, e.n});
    std::vector<VkWriteDescriptorSet> w;
    for (auto &x : changes) w.push_back({VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, o, x.first->slot, x.first->element, 1, x.first->type, &x.second, nullptr, nullptr});
    real.UpdateDescriptorSets(device, 0, nullptr, copies.size(), copies.data());
    real.UpdateDescriptorSets(device, w.size(), w.data(), 0, nullptr);
    return o;
}
VkDescriptorSet dset_with(List &l, VkDescriptorSetLayout layout, const std::vector<Descriptor> &d) {
    SetLayout *k = lookup(layouts, layout);
    VkDescriptorSet o = k ? free_dset(layout, *k) : VK_NULL_HANDLE;
    if (!o) return o;
    std::vector<VkDescriptorImageInfo> x;
    std::vector<VkWriteDescriptorSet> w;
    x.reserve(d.size());
    for (auto &e : d) {
        x.push_back(e.info);
        replace(l, VK_PIPELINE_BIND_POINT_GRAPHICS, e.type, x.back());
        w.push_back({VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, o, e.slot, e.element, 1, e.type, &x.back(), nullptr, nullptr});
    }
    real.UpdateDescriptorSets(device, w.size(), w.data(), 0, nullptr);
    return o;
}
void VKAPI_CALL CmdBindDescriptorSets(VkCommandBuffer c, VkPipelineBindPoint b, VkPipelineLayout y, uint32_t f, uint32_t n, const VkDescriptorSet *s, uint32_t nd, const uint32_t *pd) {
    List &l = list(c);
    if (b == VK_PIPELINE_BIND_POINT_GRAPHICS) { if (n == 1 && !nd) l.bound = {y, f, *s, *s}; else l.bound = {}; if (camera_running() && n) camera_bind(l, *s); }
    if (l.output) return real.CmdBindDescriptorSets(c, b, y, f, n, s, nd, pd);
    if (urgent.load(std::memory_order_relaxed)) { Padlock k(mtx); outside(l, [&] { late_outputs(l); }); }
    if (!alert_until(l)) return real.CmdBindDescriptorSets(c, b, y, f, n, s, nd, pd);
    std::vector<VkDescriptorSet> x(s, s + n);
    Padlock k(mtx);
    if (b == VK_PIPELINE_BIND_POINT_GRAPHICS) l.n_reads = 0;
    for (auto &q : x) q = bind_set(l, b, q);
    if (b == VK_PIPELINE_BIND_POINT_GRAPHICS && l.bound.game) l.bound.placed = x[0];
    real.CmdBindDescriptorSets(c, b, y, f, n, x.data(), nd, pd);
}

void restore_game(List &l, VkImage reads, Big *this_one) {
    l.change.image = reads; l.change.per = this_one; l.n_reads = 0;
    restore_state(l); l.placed = l.factor; l.jitter_set = false;
    if (l.indices.b) real.CmdBindIndexBuffer(l.c, l.indices.b, l.indices.o, l.indices.t);
    if (l.bound.game) { l.bound.placed = bind_set(l, VK_PIPELINE_BIND_POINT_GRAPHICS, l.bound.game); real.CmdBindDescriptorSets(l.c, VK_PIPELINE_BIND_POINT_GRAPHICS, l.bound.playout, l.bound.first, 1, &l.bound.placed, 0, nullptr); }
    else if (l.pushed.t) push_template(l, l.pushed.t, l.pushed.y, l.pushed.s, l.pushed.d.data());
    l.change = {};
}

// ---------------------------------------------------------------- copies and clears outside the passes

static void due(VkCommandBuffer c, VkImage i, bool writes) {
    if (writes && cfg.stencil & 2) { Padlock k(mtx); forget_known(i); }
    if (writes && (cfg.before || cfg.copy)) { Padlock k(mtx); copy_paint(i); }
    if (on_trial.load(std::memory_order_relaxed) || pending_n.load(std::memory_order_relaxed)) { Padlock k(mtx); look_at_outputs(list(c), 1, &i, writes); }
    if (!leading.load(std::memory_order_relaxed) && !owing.load(std::memory_order_relaxed) && !menus.load(std::memory_order_relaxed)) return;
    Padlock k(mtx);
    if (owing.load(std::memory_order_relaxed)) { flush_masks(c, i); if (writes) forget_known(i); }
    if (writes && menus.load(std::memory_order_relaxed)) is_scenes(i);
    sentinel(list(c), 1, &i, writes);
    Twin *g = twin(i);
    if (!g || !g->leads) return;
    give_back(list(c), *g);
    if (writes) leads(*g, false);
    stats.copies++;
}
static void between(VkCommandBuffer c, VkImage a, VkImage b, uint32_t n = 0, const VkImageBlit *r = nullptr) {
    due(c, a, false); due(c, b, true);
    if (cfg.picture) { Padlock k(mtx); if (Image *q = lookup(images, b); q && !q->drawn) { Image *m = lookup(images, a); q->drawn = !m || m->drawn; } }
    if (watching()) { Padlock k(mtx); if (n) record_pair(a, b, n, r); if (auto *p = lookup(screens, b); p && *p && !screens.count(a)) screens[a] = false; }
}
void VKAPI_CALL CmdCopyImage(VkCommandBuffer c, VkImage a, VkImageLayout the, VkImage b, VkImageLayout lb, uint32_t n, const VkImageCopy *r) { between(c, a, b); real.CmdCopyImage(c, a, the, b, lb, n, r); }
void VKAPI_CALL CmdBlitImage(VkCommandBuffer c, VkImage a, VkImageLayout the, VkImage b, VkImageLayout lb, uint32_t n, const VkImageBlit *r, VkFilter f) { between(c, a, b, n, r); real.CmdBlitImage(c, a, the, b, lb, n, r, f); }
void VKAPI_CALL CmdResolveImage(VkCommandBuffer c, VkImage a, VkImageLayout the, VkImage b, VkImageLayout lb, uint32_t n, const VkImageResolve *r) { between(c, a, b); real.CmdResolveImage(c, a, the, b, lb, n, r); }
void VKAPI_CALL CmdCopyImage2(VkCommandBuffer c, const VkCopyImageInfo2 *i) { between(c, i->srcImage, i->dstImage); real.CmdCopyImage2(c, i); }
void VKAPI_CALL CmdBlitImage2(VkCommandBuffer c, const VkBlitImageInfo2 *i) { between(c, i->srcImage, i->dstImage); real.CmdBlitImage2(c, i); }
void VKAPI_CALL CmdResolveImage2(VkCommandBuffer c, const VkResolveImageInfo2 *i) { between(c, i->srcImage, i->dstImage); real.CmdResolveImage2(c, i); }
void VKAPI_CALL CmdCopyBufferToImage(VkCommandBuffer c, VkBuffer b, VkImage i, VkImageLayout y, uint32_t n, const VkBufferImageCopy *r) { due(c, i, true); real.CmdCopyBufferToImage(c, b, i, y, n, r); }
void VKAPI_CALL CmdCopyBufferToImage2(VkCommandBuffer c, const VkCopyBufferToImageInfo2 *i) { due(c, i->dstImage, true); real.CmdCopyBufferToImage2(c, i); }
void VKAPI_CALL CmdCopyImageToBuffer(VkCommandBuffer c, VkImage i, VkImageLayout y, VkBuffer b, uint32_t n, const VkBufferImageCopy *r) { due(c, i, false); real.CmdCopyImageToBuffer(c, i, y, b, n, r); }
void VKAPI_CALL CmdCopyImageToBuffer2(VkCommandBuffer c, const VkCopyImageToBufferInfo2 *i) { due(c, i->srcImage, false); real.CmdCopyImageToBuffer2(c, i); }
void VKAPI_CALL CmdClearColorImage(VkCommandBuffer c, VkImage i, VkImageLayout y, const VkClearColorValue *v, uint32_t n, const VkImageSubresourceRange *r) { due(c, i, true); real.CmdClearColorImage(c, i, y, v, n, r); }
void VKAPI_CALL CmdClearDepthStencilImage(VkCommandBuffer c, VkImage i, VkImageLayout y, const VkClearDepthStencilValue *v, uint32_t n, const VkImageSubresourceRange *r) { due(c, i, true); real.CmdClearDepthStencilImage(c, i, y, v, n, r); }
