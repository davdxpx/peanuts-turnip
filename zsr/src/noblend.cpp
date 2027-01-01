// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 5, piece 4, "Without its blend". Some games already join their frames on their own (Xenoblade 2): they move the lens and blend what they have just drawn with what they stored. With a third of the samples, that blend erases the detail, and no more can be recovered from what is left.
// It is recognized without checking which game it is: a full-screen draw, alone in its pass and the size of the scene, reads the color image that the same pipeline wrote in the previous frame and that nobody has painted since; it also reads another identical one, painted in this frame; and it writes another identical one. If there are several, the last of the frame wins.
// The game blends as always, and when the pass ends what it had drawn is copied on top. From there on the history is ours, with the game's jitter. Only if the camera is being followed and that jitter has been read: otherwise the game's blend stays.
#include "state.h"
#include <algorithm>
namespace {
using Padlock = std::lock_guard<std::mutex>;
struct Own { struct Nth { long n = -9; int n_of = 0; VkImage leaves[MAX_ATTACHMENTS] = {}; } current, before; }; // what each pipeline wrote the last time, and the last one of the previous frame
std::unordered_map<VkPipeline, Own> owns_;
VkPipeline chosen{}, last{}; long view = -9; int consecutive = 0;
std::atomic<long> seen{-9}, removed{-9};
constexpr long HOLDS = 8; // frames to wait for the camera, for the jitter or for the blend before giving up
bool of_color(VkFormat f) { return f == VK_FORMAT_B10G11R11_UFLOAT_PACK32 || f == VK_FORMAT_R16G16B16A16_SFLOAT || (f >= VK_FORMAT_R8G8B8A8_UNORM && f <= VK_FORMAT_A8B8G8R8_SRGB_PACK32) || f == VK_FORMAT_A2R10G10B10_UNORM_PACK32 || f == VK_FORMAT_A2B10G10R10_UNORM_PACK32; }
bool how(const Image &a, const Image &b) { return a.ci.format == b.ci.format && a.ci.extent.width == b.ci.extent.width && a.ci.extent.height == b.ci.extent.height; }
constexpr VkImageUsageFlags COPY = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
}
void reset_noblend() {
    owns_.clear();
    chosen = VK_NULL_HANDLE;
    last = VK_NULL_HANDLE;
    view = -9;
    consecutive = 0;
    seen.store(-9, std::memory_order_relaxed);
    removed.store(-9, std::memory_order_relaxed);
}
bool blend_seen() { return cfg.noblend && seen.load(std::memory_order_relaxed) + HOLDS >= frame; }  // the game is blending: the camera has to be followed and its jitter read
bool blend_removed() { return cfg.noblend && removed.load(std::memory_order_relaxed) + 2 >= frame; }      // and it is being removed
// When a pass opens, with the lock held: what is painted and whether it may be the blend's
void blend_begin(List &l) {
    for (uint32_t i = 0; i < l.n; i++) if (Image *m = lookup(images, l.image[i])) { m->painted = frame; if (!l.g || i) copy_paint(l.image[i]); }
    const Path &c = camera_path(); l.blend.n = 0; l.blend.reads = 0; l.first = !l.g && l.n && l.w == c.w && l.h == c.h; l.blend.from_final = false;
    if (cfg.copy && !l.g && l.n && !l.first) if (Twin *g = twin(c.final); g && g->w == l.w && g->h == l.h) l.first = l.blend.from_final = true; // in Zelda the screen is larger than the scene
}
// What the first draw of that pass is going to read
void blend_on_read(List &l, VkDescriptorUpdateTemplate t, const void *data) {
    Padlock k(mtx); Template *p = lookup(templates, t); if (!p || p->point != VK_PIPELINE_BIND_POINT_GRAPHICS) return; l.blend.reads = 0;
    for (auto &e : p->images) for (uint32_t i = 0; i < e.n && l.blend.reads < 16; i++) {
        const VkDescriptorImageInfo &x = *(const VkDescriptorImageInfo *)((const uint8_t *)data + e.start + i * e.step); View *v = x.imageView && x.imageLayout == VK_IMAGE_LAYOUT_GENERAL ? lookup(views, x.imageView) : nullptr;
        if (v && v->candidate) l.blend.read_image[l.blend.reads++] = v->image;
    }
    l.blend.nb = 0; if (cfg.before || cfg.copy) for (auto &e : p->blocks) for (uint32_t i = 0; i < e.n && l.blend.nb < 6; i++) { const VkDescriptorBufferInfo &x = *(const VkDescriptorBufferInfo *)((const uint8_t *)data + e.start + i * e.step); if (x.buffer) l.blend.block[l.blend.nb++] = {x.buffer, x.offset, x.range, e.slot + i}; }
}
// With each draw of the pass while needed: the first one is looked at, and if another arrives it is no longer alone
void blend_on_draw(List &l, uint32_t vertices) {
    if (!l.first) { l.blend.n = 0; return; }
    l.first = false; if (!vertices || vertices > 6 || !l.pipe) return;
    Padlock k(mtx); if (cfg.before || cfg.copy) copy_stretch(l);
    if (!cfg.noblend || l.blend.from_final) return;
    Own &s = owns_[l.pipe];
    // Eden presents from another thread: sometimes two game frames fall in the same count. The pipeline already known to blend, once per frame, is always checked against its last time
    const Own::Nth v = s.current.n < frame || l.pipe == chosen ? s.current : s.before; if (s.current.n < frame) s.before = s.current;
    s.current.n = frame; s.current.n_of = std::min<int>(l.n, MAX_ATTACHMENTS); std::copy(l.image, l.image + s.current.n_of, s.current.leaves);
    if (v.n < frame - 2) return;
    VkImage new_one[4], old[4]; int nn = 0, nv = 0; const Image *how_it_is = nullptr; auto &z = l.blend;
    auto leaves = [&](VkImage i) { return std::find(l.image, l.image + l.n, i) != l.image + l.n; };
    for (int i = 0; i < v.n_of; i++) { // the old ones, in the order it wrote them
        const VkImage x = v.leaves[i]; if (std::find(z.read_image, z.read_image + z.reads, x) == z.read_image + z.reads || leaves(x)) continue;
        const Image *m = lookup(images, x); if (!m || !of_color(m->ci.format) || (m->ci.usage & COPY) != COPY || m->painted > v.n || (how_it_is && !how(*m, *how_it_is))) continue;
        bool same = false; for (uint32_t j = 0; j < l.n; j++) if (const Image *y = lookup(images, l.image[j])) same |= how(*m, *y) && (y->ci.usage & COPY) == COPY;
        if (same && nv < 4) { how_it_is = m; old[nv++] = x; }
    }
    if (!nv) return;
    for (int i = 0; i < z.reads; i++) { // and the new ones, in the order it reads them
        const VkImage x = z.read_image[i]; if (std::find(old, old + nv, x) != old + nv || std::find(new_one, new_one + nn, x) != new_one + nn || leaves(x)) continue;
        const Image *m = lookup(images, x); if (m && how(*m, *how_it_is) && (m->ci.usage & COPY) == COPY && m->painted >= frame - 1 && nn < 4) new_one[nn++] = x;
    }
    if (nn != nv) return;
    z.returns = 0; for (int i = 0; i < v.n_of; i++) if (std::find(old, old + nv, v.leaves[i]) != old + nv) z.returns |= 1u << i; // the ones it will read in the next frame
    if (view != frame) { consecutive = view >= frame - 2 ? consecutive + 1 : 0; chosen = last; view = frame; } last = l.pipe;
    if (l.pipe != chosen || consecutive < 3) return;
    seen.store(frame, std::memory_order_relaxed); stats.blends_seen++;
    if (camera_with_own() + HOLDS < frame || !cfg.scene) { stats.blends_left++; return; }
    z.n = nn; std::copy(new_one, new_one + nn, z.new_one);
}
// When the pass closes: what the game had drawn, on top of what it has blended. Each image into the output of its order, and the first one into the remaining identical ones: the third of Xenoblade 2 is identical to the first
void blend_finish(List &l) {
    Padlock k(mtx); const int n = l.blend.n; l.blend.n = 0; const Image *m = lookup(images, l.blend.new_one[0]); if (!m) return;
    if (cfg.noblend >= 4) { l.blend.n = n; const bool yes = scene_merge(l, *m); l.blend.n = 0; if (yes) { restore_game(l, VK_NULL_HANDLE, nullptr); stats.blends_removed++; removed.store(frame, std::memory_order_relaxed); return; } }
    const VkExtent3D e = m->ci.extent; int j = 0; barrier(l.c);
    for (uint32_t i = 0; i < l.n; i++) if (Image *y = lookup(images, l.image[i]); y && how(*y, *m)) {
        VkImageCopy r{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {e.width, e.height, 1}};
        real.CmdCopyImage(l.c, l.blend.new_one[j < n ? j : 0], VK_IMAGE_LAYOUT_GENERAL, l.image[i], VK_IMAGE_LAYOUT_GENERAL, 1, &r); j++;
    }
    barrier(l.c); stats.blends_removed++; removed.store(frame, std::memory_order_relaxed);
}
