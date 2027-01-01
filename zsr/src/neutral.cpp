// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Piece 4, neutral. Not for playing: it checks that taking the menus to the twin changes nothing by itself.
// The twin is made the same size as the small one. With the synthetic test, comparing the screen with that of the driver without the scaler is enough.
// In a game no two sessions are alike: each draw is also emitted in the small one, and if the redirection is faithful both end up identical byte by byte.
// Before an opening that claims to cover everything, the twin is painted black, white or magenta: if anything were left uncovered, it would show in the count.
#include "state.h"
#include <algorithm>
#include <cmath>

static struct { VkBuffer b{}; VkDeviceMemory m{}; uint8_t *d = nullptr; VkDeviceSize n = 0; long start = -1; uint32_t w, h; VkFormat f; bool impossible = false; } bank;
static std::unordered_map<VkImage, long> when; // last time each one was compared

void reset_neutral() {
    if (device) {
        if (bank.b && real.DestroyBuffer) real.DestroyBuffer(device, bank.b, nullptr);
        if (bank.m) release_memory(bank.m);
    }
    bank = {};
    when.clear();
}

static bool prepare_bank(VkDeviceSize n) {
    if (bank.n >= n) return true;
    if (bank.impossible || bank.n) return false; // it changes size with the game running: it is not compared
    VkBufferCreateInfo c{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, n, VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkMemoryRequirements r;
    bank.impossible = true;
    if (real.CreateBuffer(device, &c, nullptr, &bank.b)) return false;
    real.GetBufferMemoryRequirements(device, bank.b, &r);
    VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, (uint32_t)__builtin_ctz(r.memoryTypeBits)};
    if (need(&a, &bank.m) || real.BindBufferMemory(device, bank.b, bank.m, 0) || real.MapMemory(device, bank.m, 0, VK_WHOLE_SIZE, 0, (void **)&bank.d)) return false;
    bank.impossible = false; bank.n = n;
    return true;
}
// Largest difference between the channels of two 4-byte pixels.
static int levels(VkFormat f, uint32_t a, uint32_t b) {
    int d = 0;
    if (f == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || f == VK_FORMAT_A2R10G10B10_UNORM_PACK32)
        for (int i = 0; i < 32; i += 10) d = std::max(d, abs(int(a >> i & 1023) - int(b >> i & 1023)));
    else for (int i = 0; i < 32; i += 8) d = std::max(d, abs(int(a >> i & 255) - int(b >> i & 255)));
    return d;
}
static void compare() {
    size_t t = (size_t)bank.w * bank.h;
    auto *a = (const uint32_t *)bank.d, *b = a + t;
    long n = 0, first = -1; int worst = 0;
    if (memcmp(a, b, t * 4)) for (size_t i = 0; i < t; i++) if (a[i] != b[i]) { n++; if (first < 0) first = i; worst = std::max(worst, levels(bank.f, a[i], b[i])); }
    stats.neutrals++;
    if (n) {
        stats.neutrals_different++; stats.neutrals_pixels += n; if (worst > stats.neutrals_levels) stats.neutrals_levels = worst;
        LOG("neutral, frame %ld: %ld different pixels of %ux%u, up to %d levels, the first at %ld,%ld", bank.start, n, bank.w, bank.h, worst, first % bank.w, first / bank.w);
    }
}
// Before presenting, outside a pass: copies the two versions of an image, and they are compared once the GPU has surely finished.
void neutral_check(List &l) {
    if (bank.start >= 0) {
        if (frame < bank.start + std::min(8, cfg.neutral)) return; // with fewer than 8 the test has to wait for the GPU in every frame
        compare();
        bank.start = -1;
    }
    if (frame % std::max(1, cfg.neutral)) return;
    Twin *g = nullptr;
    for (auto &x : twins) if (x.second->leads && x.second->twice && x.second->usage + 1 >= frame && (!g || when[x.first] < when[g->image])) g = x.second;
    if (!g || g->big.w != g->w || g->big.h != g->h) return;
    VkDeviceSize t = (VkDeviceSize)g->w * g->h * 4;
    VkFormat f = lookup(images, g->image)->ci.format;
    if (f == VK_FORMAT_R16G16B16A16_SFLOAT || !prepare_bank(2 * t)) return; // only 4-byte pixels
    VkBufferImageCopy r{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {g->w, g->h, 1}};
    barrier(l.c);
    real.CmdCopyImageToBuffer(l.c, g->image, VK_IMAGE_LAYOUT_GENERAL, bank.b, 1, &r);
    r.bufferOffset = t;
    real.CmdCopyImageToBuffer(l.c, g->big.image, VK_IMAGE_LAYOUT_GENERAL, bank.b, 1, &r);
    barrier(l.c);
    when[g->image] = frame;
    bank.start = frame; bank.w = g->w; bank.h = g->h; bank.f = f;
}
void neutral_poison(List &l, VkImage i) {
    static const VkClearColorValue color[3] = {{{0, 0, 0, 0}}, {{1, 1, 1, 1}}, {{1, 0, 1, 1}}};
    VkImageSubresourceRange z{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    barrier(l.c);
    real.CmdClearColorImage(l.c, i, VK_IMAGE_LAYOUT_GENERAL, &color[frame % 3], 1, &z);
    barrier(l.c);
}
