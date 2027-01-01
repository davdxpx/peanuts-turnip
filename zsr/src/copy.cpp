// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 6. Copies made by the game. Two pieces come from here: if it stretches its scene with a clean copy, how much it stretches is read from its constant (scaler_before); and if it copies the screen to paint it back, the copy also goes at full size (scaler_copy).
// A clean copy: a program that reads one image only once and leaves every channel in its place. If it also adds or multiplies constants of the game, their values have to be 0 or 1: in L.A. Noire, the draw that stretches adds four.
#include "state.h"
#include <algorithm>
#include <cstring>
#include <functional>
namespace {
std::unordered_map<VkShaderModule, Copier> modules_; std::unordered_map<VkPipeline, Copier> pipes_;
struct Made { VkImage from{}, a{}; long photo = -9; float width = 1, height = 1; } done_n[8]; int so_far = 0;
float last_said = -1;
}
void reset_copy() {
    modules_.clear();
    pipes_.clear();
    std::fill(std::begin(done_n), std::end(done_n), Made{});
    so_far = 0;
    last_said = -1;
}
bool copy_examine(const uint32_t *p, size_t n, Copier &o) {
    if (n < 6 || n > 6000 || p[3] > 20000) return false;
    struct Datum { uint16_t op = 0; uint32_t a = 0, b = 0, c = 0, length = 0; }; static thread_local std::vector<Datum> d; d.assign(p[3], {});
    static thread_local std::vector<uint32_t> slot, spot, stride_, type; slot.assign(p[3], ~0u); spot.assign(p[3], ~0u); stride_.assign(p[3], 0); type.assign(p[3], 0);
    int read_count = 0; uint32_t position = ~0u; std::vector<std::pair<uint32_t, uint32_t>> leave; const uint32_t N = p[3]; o = {};
    for (size_t i = 5; i < n;) {
        const uint32_t op = p[i] & 0xffff, l = p[i] >> 16; if (!l || i + l > n) return false;
        auto x = [&](uint32_t k) { return k < l ? p[i + k] : 0u; };
        if (op == 71) { if (x(1) >= N) return false; if (x(2) == 30) spot[x(1)] = x(3); else if (x(2) == 33) slot[x(1)] = x(3); else if (x(2) == 6) stride_[x(1)] = x(3); else if (x(2) == 11 && x(3) == 15) position = x(1); } // Location, Binding, ArrayStride
        else if (op == 32 || op == 28 || op == 30) { if (x(1) >= N) return false; d[x(1)] = {(uint16_t)op, x(2), x(3), 0, l}; } // pointers, arrays and structures; of these, the first field
        else if (op == 62) leave.push_back({x(1), x(2)}); // OpStore
        else if (op == 252 || op == 4416 || op == 5380 || op == 99 || op == 250 || op == 251) return false; // discards, writes to images or decides per pixel
        else if (op >= 86 && op <= 107 && op != 86 && op != 100) { if (op != 87 && op != 88) return false; if (x(2) >= N || ++read_count > 1 || (l > 5 && x(5) & 0x38)) return false; d[x(2)] = {(uint16_t)op, x(3), x(4), 0, l}; }
        else if ((op == 59 || op == 43 || op == 61 || op == 65 || op == 66 || op == 80 || op == 81 || op == 129 || op == 133 || op == 136 || op == 86) && l >= 4) { if (x(2) >= N) return false; d[x(2)] = {(uint16_t)op, x(3), x(4), x(5), l}; type[x(2)] = x(1); }
        i += l;
    }
    if (read_count != 1) return false;
    auto chain = [&](uint32_t v) { return v < N && (d[v].op == 65 || d[v].op == 66); };
    auto constant = [&](uint32_t v, uint32_t &x) { if (v >= N || d[v].op != 43) return false; x = d[v].a; return true; };
    auto block_mem = [&](uint32_t v, Copier::Term &c) { // a single number from one of the game's blocks: block[0].array[i]
        if (v >= N || d[v].op != 61 || !chain(d[v].a)) return false; const Datum &k = d[d[v].a]; if (k.a >= N || d[k.a].op != 59 || d[k.a].a != 2 || slot[k.a] == ~0u || k.length != 6) return false; // class 2: Uniform
        uint32_t field, i, t = type[k.a]; if (!constant(k.b, field) || field || !constant(k.c, i) || t >= N || d[t].op != 32) return false; t = d[t].b; if (t >= N || d[t].op != 30) return false; t = d[t].a; if (t >= N || d[t].op != 28 || stride_[t] != 4) return false;
        c.slot = slot[k.a]; c.start = i * 4; return true; };
    std::function<int(uint32_t)> channel = [&](uint32_t v) -> int { // which channel of the sample this value comes from
        if (v >= N) return -1; const Datum &k = d[v];
        if (k.op == 81 && k.a < N && (d[k.a].op == 87 || d[k.a].op == 88)) return (int)k.b;
        if (k.op != 129 && k.op != 133) return -1;
        for (int q = 0; q < 2; q++) { Copier::Term c{0, 0, k.op == 133}; if (block_mem(q ? k.a : k.b, c)) { const int r = channel(q ? k.b : k.a); if (r < 0 || o.n >= 8) return -1; o.stats[o.n++] = c; return r; } }
        return -1; };
    int ok = 0;
    for (auto &[q, v] : leave) {
        if (q >= N) return false; uint32_t var = q, k = ~0u; if (chain(q)) { var = d[q].a; if (!constant(d[q].b, k)) return false; }
        if (var >= N || d[var].op != 59 || d[var].a != 3) continue; // class 3: Output
        if (spot[var]) return false; // only the first output
        if (k == ~0u) { if (v < N && (d[v].op == 87 || d[v].op == 88)) { ok |= 7; continue; } return false; }
        if (k > 2) continue; // the fourth channel is not shown
        if (channel(v) != (int)k) return false;
        ok |= 1 << k;
    }
    if (ok != 7) return false;
    for (uint32_t v = 0; v < N; v++) if (d[v].op == 87 || d[v].op == 88) { uint32_t s = d[v].a; if (s < N && d[s].op == 86) s = d[s].a; if (s < N && d[s].op == 61) s = d[s].a; if (s >= N || slot[s] == ~0u) return false; o.slot = slot[s];
        // and where it reads: the usual position, or the position times a constant, one number per axis
        const uint32_t q = d[v].b; if (q >= N) return false;
        for (int e = 0; e < 2; e++) { o.scale[e] = {~0u, 0, true}; if (d[q].op == 61 && d[q].a < N && d[d[q].a].op == 59 && d[d[q].a].a == 1) continue;
            uint32_t w = d[q].op == 80 ? (e ? d[q].b : d[q].a) : N; if (w >= N) return false;
            // simplified: the position, multiplied by constants of the game and by the perspective correction, which goes away in the division
            struct Sum { int axis = 0, w = 0, n = 0; Copier::Term u{}; bool ok = true; } m;
            std::function<void(uint32_t, int)> extract = [&](uint32_t r, int sign) {
                if (r >= N) { m.ok = false; return; } const Datum &k = d[r]; uint32_t c; Copier::Term u{0, 0, true};
                if (k.op == 133) { extract(k.a, sign); extract(k.b, sign); }
                else if (k.op == 136) { extract(k.a, sign); extract(k.b, -sign); }
                else if (k.op == 43 && k.a == 0x3f800000) {}
                else if (block_mem(r, u) && sign > 0 && !m.n) m.n = 1, m.u = u;
                else if (k.op == 61 && chain(k.a) && d[k.a].a < N && d[d[k.a].a].op == 59 && d[d[k.a].a].a == 1 && constant(d[k.a].b, c)) { if (d[k.a].a == position) { if (c == 3) m.w += sign; else m.ok = false; } else if ((int)c == e) m.axis += sign; else m.ok = false; }
                else m.ok = false; };
            extract(w, 1); if (!m.ok || m.axis != 1 || m.w) return false; if (m.n) o.scale[e] = m.u, o.scale[e].product = true; } }
    return true;
}
void copy_module(VkShaderModule m, const Copier *o) { if (o) modules_[m] = *o; else modules_.erase(m); } // with the lock; the examination, before taking it
void copy_forget_pipe(VkPipeline p) { pipes_.erase(p); }
void copy_pipe(VkPipeline p, const VkGraphicsPipelineCreateInfo &c) {
    pipes_.erase(p); if (modules_.empty()) return; const Copier *o = nullptr;
    for (uint32_t i = 0; i < c.stageCount; i++) { if (c.pStages[i].stage == VK_SHADER_STAGE_FRAGMENT_BIT) o = c.pStages[i].pSpecializationInfo ? nullptr : lookup(modules_, c.pStages[i].module); }
    auto *b = c.pColorBlendState; if (!o || !b || b->attachmentCount != 1 || b->logicOpEnable || b->pAttachments[0].blendEnable || (b->pAttachments[0].colorWriteMask & 7) != 7 || (c.pMultisampleState && c.pMultisampleState->alphaToCoverageEnable) || (c.pRasterizationState && c.pRasterizationState->rasterizerDiscardEnable)) return;
    if (auto *y = c.pDynamicState) for (uint32_t i = 0; i < y->dynamicStateCount; i++) if (const int e = y->pDynamicStates[i]; e == VK_DYNAMIC_STATE_COLOR_BLEND_ENABLE_EXT || e == VK_DYNAMIC_STATE_COLOR_WRITE_MASK_EXT || e == VK_DYNAMIC_STATE_LOGIC_OP_ENABLE_EXT || e == VK_DYNAMIC_STATE_COLOR_WRITE_ENABLE_EXT) return;
    pipes_[p] = *o;
}
void copy_paint(VkImage i) { for (auto &h : done_n) if (h.from == i || h.a == i) h = {}; }
static Made *of_one(VkImage i) { for (auto &h : done_n) if (h.a == i && h.photo == frame) return &h; return nullptr; }
Stretch copy_measured(VkImage i) { Stretch o; for (int v = 0; v < 3; v++) { Made *h = of_one(i); if (!h) break; if (!v) o = {1, 1}; i = h->from; o.width *= h->width; o.height *= h->height; } return o; }
void copy_final(List &l, bool alone) {
    const VkImage a = l.image[0]; copy_paint(a);
    if (!alone || l.n_reads != 1) return; // a lone draw that reads an identical image: the geometry does not change (the edge smoothing of L.A. Noire)
    Image *m = lookup(images, a), *from = lookup(images, l.read_image[0]); if (!m || !from || !of_one(l.read_image[0]) || m->ci.extent.width != from->ci.extent.width || m->ci.extent.height != from->ci.extent.height) return;
    done_n[so_far++ & 7] = {l.read_image[0], a, frame, 1, 1};
}
// First draw of a foreign pass with a single image, the size of the scene. With the lock held
void copy_stretch(List &l) {
    const Copier *o = lookup(pipes_, l.pipe); if (!o) return; const Pipe *t = lookup(pipes, l.pipe);
    if (!(l.n == 1 || (l.n == 2 && l.z == 1)) || !t || (l.z >= 0 && t->uses) || l.blend.reads != 1 || !covers_all(l)) return;
    Image *a = lookup(images, l.image[0]), *from = lookup(images, l.blend.read_image[0]); if (!a || !from || a == from || a->ci.format != from->ci.format || a->ci.extent.width != from->ci.extent.width || a->ci.extent.height != from->ci.extent.height) return;
    for (int i = 0; i < o->n; i++) {
        const auto &c = o->stats[i]; const Block *b = nullptr; for (int q = 0; q < l.blend.nb; q++) if (l.blend.block[q].slot == c.slot) b = &l.blend.block[q];
        float v = 9; const bool read_image = b && camera_reads(*b, c.start, v);
        if (!read_image || v != (c.product ? 1.f : 0.f)) { stats.before_nonzero++; return; }
    }
    float part[2] = {1, 1}; for (int e = 0; e < 2; e++) if (o->scale[e].slot != ~0u) { const Block *b = nullptr; for (int q = 0; q < l.blend.nb; q++) if (l.blend.block[q].slot == o->scale[e].slot) b = &l.blend.block[q]; if (!b || !camera_reads(*b, o->scale[e].start, part[e])) return; }
    if (last_said != part[0]) { last_said = part[0]; LOG_VERBOSE("copy: the game stretches %.3f x %.3f of an image of %ux%u", part[0] * a->ci.extent.width, part[1] * a->ci.extent.height, a->ci.extent.width, a->ci.extent.height); }
    if (!(part[0] > .25f && part[0] <= 1 && part[1] > .25f && part[1] <= 1)) return;
    done_n[so_far++ & 7] = {l.blend.read_image[0], l.image[0], frame, part[0], part[1]};
    if (cfg.copy && part[0] == 1 && part[1] == 1) copy_out(l, l.blend.read_image[0], l.image[0]);
}
