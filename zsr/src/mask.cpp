// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Piece 5. Crisp masks: the menus clipped with their own depth or stencil also go at full size.
//
// The depth of the scene only exists small, and a draw that looks at it has to go there. But when the menu clears an area and draws its mask in it,
// whatever is in that area no longer belongs to the scene: it can be carried in the twin without assuming anything.
#include "state.h"
#include <algorithm>
#include <array>
#include <cmath>

static std::map<std::tuple<VkImage, uint32_t, uint32_t>, Mask> masks; // by depth of the game and size
static std::unordered_map<VkImage, std::array<VkRect2D, 2>> menu;           // area cleared by the menu, by aspect
std::atomic<int> owing{0}, menus{0};

void reset_masks() {
    if (device) {
        for (auto &kv : masks) {
            Mask &m = kv.second;
            if (m.view && real.DestroyImageView) real.DestroyImageView(device, m.view, nullptr);
            if (m.image && real.DestroyImage) real.DestroyImage(device, m.image, nullptr);
            if (m.memory) release_memory(m.memory);
        }
    }
    masks.clear();
    menu.clear();
    owing.store(0, std::memory_order_relaxed);
    menus.store(0, std::memory_order_relaxed);
}

bool create_image(const VkImageCreateInfo &ci, VkImage &i, VkDeviceMemory &m, VkDeviceSize *bytes) {
    if (real.CreateImage(device, &ci, nullptr, &i)) { i = VK_NULL_HANDLE; return false; }
    VkMemoryRequirements r;
    real.GetImageMemoryRequirements(device, i, &r);
    VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, (uint32_t)__builtin_ctz(r.memoryTypeBits)};
    if (bytes) *bytes = r.size;
    if (!need(&a, &m)) {
        if (!real.BindImageMemory(device, i, m, 0)) return true;
        release_memory(m);
    }
    real.DestroyImage(device, i, nullptr);
    i = VK_NULL_HANDLE; m = VK_NULL_HANDLE;
    return false;
}

Mask *mask_of(VkImage z, VkFormat f, uint32_t w, uint32_t h, uint32_t pw, uint32_t ph) {
    Mask &o = masks[{z, w, h}];
    if (o.view || o.image || o.wait > frame) return o.view ? &o : nullptr;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, f, {w, h, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                         VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    VkDeviceSize bytes = 0;
    if (!create_image(ci, o.image, o.memory, &bytes)) { o.wait = frame + 600; LOG("no memory for the depth of %ux%u", w, h); return nullptr; }
    bool with_stencil = f == VK_FORMAT_D16_UNORM_S8_UINT || f == VK_FORMAT_D24_UNORM_S8_UINT || f == VK_FORMAT_D32_SFLOAT_S8_UINT;
    o.w = w; o.h = h; o.pw = pw; o.ph = ph;
    o.aspects = VK_IMAGE_ASPECT_DEPTH_BIT | (with_stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
    VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, o.image, VK_IMAGE_VIEW_TYPE_2D, f, {}, {o.aspects, 0, 1, 0, 1}};
    if (real.CreateImageView(device, &v, nullptr, &o.view)) o.view = VK_NULL_HANDLE;
    o.MB = lround(bytes / 1e6); stats.MB_own += o.MB;
    LOG("depth of %ux%u, format %d, %.1f MB", w, h, f, bytes / 1e6);
    return o.view ? &o : nullptr;
}

void forget_masks(VkImage z) {
    for (auto i = masks.lower_bound({z, 0, 0}); i != masks.end() && std::get<0>(i->first) == z; i = masks.erase(i)) {
        Mask &m = i->second;
        if (m.owes) owing--;
        stats.MB_own -= m.MB;
        if (m.view) real.DestroyImageView(device, m.view, nullptr);
        if (m.image) real.DestroyImage(device, m.image, nullptr);
        if (m.memory) release_memory(m.memory);
    }
    is_scenes(z);
}

// ---------------------------------------------------------------- areas

bool empty_zone(const VkRect2D &a) { return !a.extent.width || !a.extent.height; }
bool zone_inside(const VkRect2D &a, const VkRect2D &b) {
    return a.offset.x >= b.offset.x && a.offset.y >= b.offset.y && (int64_t)a.offset.x + a.extent.width <= (int64_t)b.offset.x + b.extent.width && (int64_t)a.offset.y + a.extent.height <= (int64_t)b.offset.y + b.extent.height;
}
void record_clear(VkImage z, int aspects, const VkRect2D &zone) {
    auto &m = menu[z];
    menus = menu.size();
    for (int a = 0; a < 2; a++) if ((aspects & 1 << a) && (empty_zone(m[a]) || !zone_inside(zone, m[a]))) m[a] = zone;
}
bool is_menus(VkImage z, int uses, const VkRect2D &zone) {
    auto *m = lookup(menu, z);
    if (!m) return false;
    for (int a = 0; a < 2; a++) if ((uses & 1 << a) && (empty_zone((*m)[a]) || !zone_inside(zone, (*m)[a]))) return false;
    return true;
}
void is_scenes(VkImage z) { menu.erase(z); menus = menu.size(); }

// ---------------------------------------------------------------- content

bool any_valid(const Mask &m) { return !empty_zone(m.valid[0].zone) || !empty_zone(m.valid[1].zone); }
bool valid_at(const Mask &m, int uses, const VkRect2D &zone) {
    for (int a = 0; a < 2; a++) if ((uses & 1 << a) && (empty_zone(m.valid[a].zone) || !zone_inside(zone, m.valid[a].zone))) return false;
    return true;
}
void prepare_mask(VkCommandBuffer c, Mask &m) {
    if (m.ready) return;
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, m.image, {m.aspects, 0, 1, 0, 1}};
    real.CmdPipelineBarrier(c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    m.ready = true;
}
static void set_owes(Mask &m, bool v) { if (m.owes != v) { m.owes = v; owing += v ? 1 : -1; } }
void clear_mask(Mask &m, int aspects, const VkRect2D &zone, const VkClearDepthStencilValue &v) {
    for (int a = 0; a < 2; a++) if (aspects & 1 << a) {
        auto &q = m.valid[a];
        if (empty_zone(q.zone) || !zone_inside(zone, q.zone)) { q.zone = zone; q.flat = true; }
        else if (!zone_inside(q.zone, zone)) q.flat = false; // only a part: it no longer holds a single value
        else q.flat = true;
        if (a) m.value.stencil = v.stencil; else m.value.depth = v.depth;
    }
    set_owes(m, true);
}
void write_mask(Mask &m, int aspects) {
    for (int a = 0; a < 2; a++) if (aspects & 1 << a) m.valid[a].flat = false;
    if (aspects) set_owes(m, true);
}
static void zbuf_barrier(VkCommandBuffer c) {
    VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
    real.CmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &m, 0, nullptr, 0, nullptr);
}
bool owes_mask(VkImage z) {
    for (auto i = masks.lower_bound({z, 0, 0}); i != masks.end() && std::get<0>(i->first) == z; ++i) if (i->second.owes) return true;
    return false;
}
bool overwrites_mask(VkImage z, int aspects, const VkRect2D &zone) {
    for (auto i = masks.lower_bound({z, 0, 0}); i != masks.end() && std::get<0>(i->first) == z; ++i)
        for (int a = 0; a < 2; a++) if (i->second.owes && (aspects & 1 << a))
            if (auto &q = i->second.valid[a].zone; !empty_zone(q) && !zone_inside(zone, q) && !zone_inside(q, zone)) return true;
    return false;
}
// The small one is going to be cleared whole: what the twin owed it is no longer needed.
void pardon_masks(VkImage z, int aspects) {
    for (auto i = masks.lower_bound({z, 0, 0}); i != masks.end() && std::get<0>(i->first) == z; ++i) if (Mask &m = i->second; m.owes) {
        for (int a = 0; a < 2; a++) if (aspects & 1 << a) m.valid[a] = {};
        if (!any_valid(m)) { set_owes(m, false); stats.masks_pardoned++; }
    }
}
void flush_masks(VkCommandBuffer c, VkImage z) {
    ZBuffer *f = lookup(zbufs, z);
    for (auto i = masks.lower_bound({z, 0, 0}); i != masks.end() && std::get<0>(i->first) == z; ++i) {
        Mask &m = i->second;
        if (m.owes && f) {
            zbuf_barrier(c);
            for (int a = 0; a < 2; a++) {
                VkImageAspectFlags as = m.aspects & (a ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT);
                auto &q = m.valid[a].zone;
                if (!as || empty_zone(q)) continue;
                int x0 = q.offset.x, y0 = q.offset.y, x1 = std::min<int64_t>((int64_t)x0 + q.extent.width, f->w), y1 = std::min<int64_t>((int64_t)y0 + q.extent.height, f->h);
                if (x1 <= x0 || y1 <= y0) continue;
                if (m.valid[a].flat && !x0 && !y0 && x1 == (int)f->w && y1 == (int)f->h) { // it was only cleared: the small one is cleared too, without copying anything
                    VkImageSubresourceRange r{as, 0, 1, 0, 1};
                    real.CmdClearDepthStencilImage(c, z, VK_IMAGE_LAYOUT_GENERAL, &m.value, 1, &r);
                    if ((cfg.stencil & 6) == 6) { f->knows |= 1 << a; if (a) f->value.stencil = m.value.stencil; else f->value.depth = m.value.depth; } // and it is remembered: whoever writes afterwards forgets it
                    continue;
                }
                auto X = [&](int x) { return (int)((int64_t)x * m.w / m.pw); };
                auto Y = [&](int y) { return (int)((int64_t)y * m.h / m.ph); };
                VkImageBlit r{{as, 0, 0, 1}, {{X(x0), Y(y0), 0}, {X(x1), Y(y1), 1}}, {as, 0, 0, 1}, {{x0, y0, 0}, {x1, y1, 1}}};
                real.CmdBlitImage(c, m.image, VK_IMAGE_LAYOUT_GENERAL, z, VK_IMAGE_LAYOUT_GENERAL, 1, &r, VK_FILTER_NEAREST);
            }
            zbuf_barrier(c);
            stats.masks_returned++;
        }
        set_owes(m, false);
        m.valid[0] = {}; m.valid[1] = {};
    }
}

// ---------------------------------------------------------------- piece 8, known stencil

// A draw that writes without looking goes at full size. First, what the small one holds is taken to the mask, repeating pixels: when it is given back, whatever has not been touched returns just as it was.
void seed_mask(VkCommandBuffer c, Mask &m, VkImage z, int need) {
    const VkRect2D all_{{0, 0}, {m.pw, m.ph}};
    int lacking = 0, found = 0;
    bool part = false;
    for (int a = 0; a < 2; a++) {
        if (!(m.aspects & (a ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT))) continue;
        auto &q = m.valid[a].zone;
        if (!empty_zone(q)) found |= 1 << a;
        if (!(need & 1 << a) || (!empty_zone(q) && zone_inside(all_, q))) continue;
        lacking |= 1 << a;
        part |= !empty_zone(q);
    }
    if (!lacking) return;
    if (part || (!m.owes && owes_mask(z))) { flush_masks(c, z); lacking |= found; } // the small one does not have everything: first, let it have it
    zbuf_barrier(c);
    for (int a = 0; a < 2; a++) if (lacking & 1 << a) {
        VkImageAspectFlags as = a ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT;
        VkImageBlit r{{as, 0, 0, 1}, {{0, 0, 0}, {(int)m.pw, (int)m.ph, 1}}, {as, 0, 0, 1}, {{0, 0, 0}, {(int)m.w, (int)m.h, 1}}};
        real.CmdBlitImage(c, z, VK_IMAGE_LAYOUT_GENERAL, m.image, VK_IMAGE_LAYOUT_GENERAL, 1, &r, VK_FILTER_NEAREST);
        m.valid[a].zone = all_; m.valid[a].flat = false;
    }
    zbuf_barrier(c);
    set_owes(m, true);
    stats.zbufs_seeded++;
}
void forget_known(VkImage z, int aspects) { if (ZBuffer *f = lookup(zbufs, z)) f->knows &= ~aspects; }
// Somebody clears: if it is whole, what is left is known. If it is a part, it is still known only if it held the same.
void record_known(VkImage z, int aspects, const VkRect2D &q, const VkClearDepthStencilValue &v, bool sure) {
    ZBuffer *f = lookup(zbufs, z);
    if (!f) return;
    bool all_ = sure && q.offset.x <= 0 && q.offset.y <= 0 && q.offset.x + (int64_t)q.extent.width >= f->w && q.offset.y + (int64_t)q.extent.height >= f->h;
    if (aspects & 1) { if (all_) { f->knows |= 1; f->value.depth = v.depth; } else if (f->value.depth != v.depth) f->knows &= ~1; }
    if (aspects & 2) { if (all_) { f->knows |= 2; f->value.stencil = v.stencil; } else if (f->value.stencil != v.stencil) f->knows &= ~2; }
}
