// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Piece 3, deferred output. Every frame Eden paints a second image of 1280 x 720, in case a console menu opens, and hardly anybody ever reads it.
// General rule, without looking at sizes: an image that is painted whole again frame after frame without anybody reading it is not painted, it is recorded. If somebody asks for it, it is painted at that moment.
// What is recorded replaces that of the previous frame. If what it reads is going to change earlier, it is painted earlier: whoever reads it always finds the same as with the piece off.
#include "state.h"
#include <algorithm>

struct Stroke { // a draw, with everything it needs
    VkPipeline pipe;
    List::PushConst pushc;
    VkPipelineLayout playout;
    uint32_t first;
    VkDescriptorSetLayout layout;
    std::vector<Descriptor> images;
    std::vector<VkViewport> viewports; // the game sets 16 and Eden, for this, only changes the first
    std::vector<VkRect2D> scissors;
    bool used_viewport_count = false, used_scissor_count = false;
    uint32_t n, i, v, f;
};
struct Note { // a whole pass
    bool dynamic = false;
    VkRenderPassBeginInfo begin_info{};
    VkRenderingInfo dyn_info{};
    VkRenderingAttachmentInfo dyn_color{};
    bool clean = false;
    VkClearAttachment color{};
    VkClearRect zone{};
    std::vector<Stroke> strokes;
};
struct Output {
    VkImage image{};
    uint32_t w = 0, h = 0;
    int consecutive = 0;     // frames in a row being painted without anybody reading it
    int tries = 0;     // times it has been read before being trusted
    int wait = 1;       // frames without deferring after the game overwrites what it copies: doubled if it happens again
    long last_ = -1;     // when it was last painted
    bool vetoed = false;  // a shader reads it: it is not one of these
    bool readable = true;  // can a shader read it? If it can only be copied, there is no need to look at the draws
    bool pending = false;
    Note stored, fresh;
};
static std::unordered_map<VkImage, Output> outputs;
std::atomic<int> pending_n{0}, on_trial{0}, on_trial_readable{0};
std::atomic<bool> urgent{false}; // they have to be painted as soon as possible

void reset_output() {
    outputs.clear();
    pending_n.store(0, std::memory_order_relaxed);
    on_trial.store(0, std::memory_order_relaxed);
    on_trial_readable.store(0, std::memory_order_relaxed);
    urgent.store(false, std::memory_order_relaxed);
}

static void pending(Output &s, bool v) { if (s.pending != v) { s.pending = v; pending_n += v ? 1 : -1; } }
static int needed() { return cfg.output > 1 ? cfg.output : 120; }
// While there is one on trial every read of the GPU is looked at, and that has a cost: only the ones being painted that have not earned trust yet.
// With a single screen image (L.A. Noire) the trial never ends: that is why the ones that can only be copied go apart.
void recount() { int n = 0, k = 0; if (cfg.output) for (auto &x : outputs) if (const Output &s = x.second; !s.vetoed && s.consecutive < needed() && s.last_ + 2 >= frame) n++, k += s.readable; on_trial = n; on_trial_readable = k; }

// In the order they were set: one chunk may overwrite part of another.
static void push(VkCommandBuffer c, const List::PushConst &e) {
    const List::PushConst::Chunk *o[sizeof e.chunk / sizeof *e.chunk];
    for (int i = 0; i < e.n; i++) o[i] = &e.chunk[i];
    std::sort(o, o + e.n, [](auto *a, auto *b) { return a->turn < b->turn; });
    for (int i = 0; i < e.n; i++) real.CmdPushConstants(c, o[i]->playout, o[i]->stages, o[i]->start, o[i]->bytes, o[i]->data);
}
// Leaves the command list as the game had it.
void restore_state(List &l) {
    if (l.pipe) real.CmdBindPipeline(l.c, VK_PIPELINE_BIND_POINT_GRAPHICS, l.pipe);
    if (l.viewports && !l.viewports_dynamic) {
        if (l.used_viewport_count) real.CmdSetViewportWithCount(l.c, l.viewports, l.viewport);
        else real.CmdSetViewport(l.c, 0, l.viewports, l.viewport);
    }
    if (l.scissors && !l.viewports_dynamic) {
        if (l.used_scissor_count) real.CmdSetScissorWithCount(l.c, l.scissors, l.scissor);
        else real.CmdSetScissor(l.c, 0, l.scissors, l.scissor);
        l.clipped = false;
    }
    push(l.c, l.pushc);
    if (l.bound.placed) real.CmdBindDescriptorSets(l.c, VK_PIPELINE_BIND_POINT_GRAPHICS, l.bound.playout, l.bound.first, 1, &l.bound.placed, 0, nullptr);
}
// Opens the pass, draws what was recorded and leaves it open.
static bool open_and_paint(List &l, const Note &a) {
    std::vector<VkDescriptorSet> sets;
    auto pstate = l.pstate; auto pipe = l.pipe;
    l.pstate = PassState::None; // the copy of a twin, if needed, goes before opening
    for (auto &t : a.strokes) { l.pipe = t.pipe; if (VkDescriptorSet d = dset_with(l, t.layout, t.images)) sets.push_back(d); }
    l.pstate = pstate; l.pipe = pipe;
    if (a.dynamic) {
        VkRenderingInfo ri = a.dyn_info;
        VkRenderingAttachmentInfo col = a.dyn_color;
        ri.pColorAttachments = &col;
        ri.pDepthAttachment = nullptr;
        ri.pStencilAttachment = nullptr;
        real.CmdBeginRendering(l.c, &ri);
    } else {
        real.CmdBeginRenderPass(l.c, &a.begin_info, VK_SUBPASS_CONTENTS_INLINE);
    }
    if (a.clean) real.CmdClearAttachments(l.c, 1, &a.color, 1, &a.zone);
    if (sets.size() != a.strokes.size()) { stats.doubts++; return false; } // no free sets: 512 in flight, it should not happen
    for (size_t i = 0; i < sets.size(); i++) {
        auto &t = a.strokes[i];
        real.CmdBindPipeline(l.c, VK_PIPELINE_BIND_POINT_GRAPHICS, t.pipe);
        if (t.used_viewport_count) real.CmdSetViewportWithCount(l.c, t.viewports.size(), t.viewports.data());
        else real.CmdSetViewport(l.c, 0, t.viewports.size(), t.viewports.data());
        if (t.used_scissor_count) real.CmdSetScissorWithCount(l.c, t.scissors.size(), t.scissors.data());
        else real.CmdSetScissor(l.c, 0, t.scissors.size(), t.scissors.data());
        push(l.c, t.pushc);
        real.CmdBindDescriptorSets(l.c, VK_PIPELINE_BIND_POINT_GRAPHICS, t.playout, t.first, 1, &sets[i], 0, nullptr);
        real.CmdDraw(l.c, t.n, t.i, t.v, t.f);
    }
    return true;
}
static void paint(List &l, Output &s) { // outside a pass
    if (!s.pending) return;
    pending(s, false);
    barrier(l.c);
    open_and_paint(l, s.stored);
    if (s.stored.dynamic) real.CmdEndRendering(l.c);
    else real.CmdEndRenderPass(l.c);
    barrier(l.c);
    restore_state(l);
    stats.paints++;
}
static bool reads(const Note &a, VkImage i) {
    for (auto &t : a.strokes) for (auto &d : t.images) if (View *v = lookup(views, d.info.imageView); v && v->image == i) return true;
    return false;
}

// ---------------------------------------------------------------- recording

bool begin_output(List &l, const Framebuffer &m, const Pass &p, const VkRenderPassBeginInfo *b, VkSubpassContents c) {
    if (!cfg.output || m.n != 1 || m.layers != 1) return false;
    Image *q = lookup(images, m.image[0]);
    if (!q) return false;
    // All the images of the game have a mutable format and can be read by a shader. The ones Eden creates for itself lack one of the two: the 1280 x 720 one can only be copied.
    constexpr VkImageUsageFlags read_image = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
    if ((q->ci.flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) && (q->ci.usage & read_image)) return false;
    auto &a = b->renderArea;
    if (b->pNext || c != VK_SUBPASS_CONTENTS_INLINE || !p.deferrable || a.offset.x || a.offset.y || a.extent.width < m.w || a.extent.height < m.h) return false;
    Output &s = outputs[m.image[0]];
    s.image = m.image[0]; s.w = m.w; s.h = m.h; s.readable = q->ci.usage & read_image;
    if (s.vetoed || !l.queries.empty() || l.conditional.active || l.vertex_capture) return false;
    if (s.last_ != frame) s.consecutive = s.last_ == frame - 1 ? s.consecutive + 1 : 0;
    s.last_ = frame;
    recount();
    if (s.consecutive < needed()) return false;
    s.tries = 0;
    s.fresh = {};
    s.fresh.dynamic = false;
    s.fresh.begin_info = *b; s.fresh.begin_info.clearValueCount = 0; s.fresh.begin_info.pClearValues = nullptr;
    l.output = &s;
    return true;
}

bool begin_output_dyn(List &l, const VkRenderingInfo *b, VkImage img, uint32_t w, uint32_t h) {
    if (!cfg.output || !img || b->colorAttachmentCount != 1 || b->layerCount != 1 || b->viewMask != 0) return false;
    if (b->pDepthAttachment && b->pDepthAttachment->imageView) return false;
    if (b->pStencilAttachment && b->pStencilAttachment->imageView) return false;
    if (b->pNext || (b->flags & (VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT | VK_RENDERING_SUSPENDING_BIT | VK_RENDERING_RESUMING_BIT))) return false;
    auto &col = b->pColorAttachments[0];
    if (col.resolveMode != VK_RESOLVE_MODE_NONE || col.storeOp != VK_ATTACHMENT_STORE_OP_STORE) return false;
    if (col.loadOp != VK_ATTACHMENT_LOAD_OP_LOAD && col.loadOp != VK_ATTACHMENT_LOAD_OP_DONT_CARE) return false;
    Image *q = lookup(images, img);
    if (!q) return false;
    constexpr VkImageUsageFlags read_image = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
    if ((q->ci.flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) && (q->ci.usage & read_image)) return false;
    auto &a = b->renderArea;
    if (a.offset.x || a.offset.y || a.extent.width < w || a.extent.height < h) return false;
    Output &s = outputs[img];
    s.image = img; s.w = w; s.h = h; s.readable = q->ci.usage & read_image;
    if (s.vetoed || !l.queries.empty() || l.conditional.active || l.vertex_capture) return false;
    if (s.last_ != frame) s.consecutive = s.last_ == frame - 1 ? s.consecutive + 1 : 0;
    s.last_ = frame;
    recount();
    if (s.consecutive < needed()) return false;
    s.tries = 0;
    s.fresh = {};
    s.fresh.dynamic = true;
    s.fresh.dyn_info = *b; s.fresh.dyn_info.pNext = nullptr;
    s.fresh.dyn_color = col; s.fresh.dyn_color.pNext = nullptr;
    l.output = &s;
    return true;
}

// Something we do not know how to record has arrived: the pass opens with what it had and goes on as Eden does it.
void release_output(List &l) {
    Output &s = *l.output;
    if (stats.outputs_dropped < 4) LOG("output dropped: viewports %u scissors %u dynamic %d constants %d doubtful %d set %d draws %zu", l.viewports, l.scissors, l.viewports_dynamic, l.pushc.n, l.pushc.doubtful, l.bound.game != VK_NULL_HANDLE, s.fresh.strokes.size());
    l.output = nullptr;
    paint(l, s); // whatever it had before may show underneath
    l.pstate = PassState::None;
    if (l.bound.game) l.bound.placed = bind_set(l, VK_PIPELINE_BIND_POINT_GRAPHICS, l.bound.game);
    l.pstate = PassState::Foreign;
    barrier(l.c);
    open_and_paint(l, s.fresh);
    restore_state(l);
    s.consecutive = 0;
    stats.outputs_dropped++;
    recount();
}
bool record_clear(List &l, uint32_t n, const VkClearAttachment *a, uint32_t m, const VkClearRect *r) {
    Output &s = *l.output;
    auto &q = r->rect;
    if (n != 1 || m != 1 || a->aspectMask != VK_IMAGE_ASPECT_COLOR_BIT || a->colorAttachment || !s.fresh.strokes.empty() || q.offset.x || q.offset.y || q.extent.width < s.w || q.extent.height < s.h) return false;
    s.fresh.clean = true; s.fresh.color = *a; s.fresh.zone = *r;
    return true;
}
bool record_draw(List &l, uint32_t n, uint32_t i, uint32_t v, uint32_t f) {
    DescSet *k = l.bound.game ? lookup(dsets, l.bound.game) : nullptr;
    SetLayout *layout = k ? lookup(layouts, k->layout) : nullptr;
    if (!layout || !layout->copyable || !l.pipe || !l.viewports || !l.scissors || l.viewports_dynamic || l.pushc.doubtful) return false;
    for (auto &e : layout->slots) if (e.type != VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER || e.n != 1) return false; // if it read a buffer, its content would have to be stored
    if (k->images.size() != layout->slots.size()) return false;
    l.output->fresh.strokes.push_back({l.pipe, l.pushc, l.bound.playout, l.bound.first, k->layout, k->images, {l.viewport, l.viewport + l.viewports}, {l.scissor, l.scissor + l.scissors}, l.used_viewport_count, l.used_scissor_count, n, i, v, f});
    return true;
}
void finish_output(List &l) {
    Output &s = *l.output;
    l.output = nullptr;
    if (!s.fresh.clean) paint(l, s); // it does not cover all of the previous content
    else if (s.pending) s.wait = std::max(s.wait / 2, 1); // the previous one was not needed
    s.stored = std::move(s.fresh);
    s.fresh = {};
    pending(s, true);
    if (!s.stored.clean) { paint(l, s); s.consecutive = 0; recount(); return; }
    stats.outputs_recorded++;
}

// ---------------------------------------------------------------- who asks for it

// With the list outside a pass, somebody is going to read or write these images.
void look_at_outputs(List &l, uint32_t n, const VkImage *im, bool writes) {
    bool any = false;
    for (auto &x : outputs) for (uint32_t i = 0; i < n; i++) {
        Output &s = x.second;
        if (im[i] == s.image) { if (!s.pending && ++s.tries > 8) s.vetoed = true; paint(l, s); s.consecutive = 0; any = true; } // the one that is always read is not one of these
        else if (writes && s.pending && reads(s.stored, im[i])) { // nobody reads it, but the game is going to overwrite what it copies. Some games have a single screen image: there it always happens and there is nothing to save
            paint(l, s); any = true;
            s.consecutive = needed() - s.wait; s.wait = std::min(2 * s.wait, needed());
        }
    }
    if (any) recount();
}
void veto_output(VkImage i) {
    Output *s = lookup(outputs, i);
    if (!s || s->vetoed) return;
    s->vetoed = true;
    if (s->pending) urgent = true;
    recount();
}
// At the start of a command list there is no state to spoil: what has been requested is painted, and what has gone three frames without a replacement.
void late_outputs(List &l) {
    bool u = urgent.exchange(false) || !cfg.output;
    for (auto &x : outputs) if (Output &s = x.second; s.pending && (u || s.last_ + 3 < frame)) { paint(l, s); s.consecutive = 0; }
    recount();
}
// Something that was needed to paint it is destroyed.
void forget_outputs(uint64_t what) {
    for (auto x = outputs.begin(); x != outputs.end();) {
        Output &s = x->second;
        auto is = [&](auto h) { return (uint64_t)h == what; };
        bool lacks = s.pending && ((!s.stored.dynamic && (is(s.stored.begin_info.renderPass) || is(s.stored.begin_info.framebuffer))) || (s.stored.dynamic && is(s.stored.dyn_color.imageView)));
        if (s.pending) for (auto &t : s.stored.strokes) { lacks |= is(t.pipe) || is(t.playout) || is(t.layout); for (auto &d : t.images) lacks |= is(d.info.imageView) || is(d.info.sampler); }
        if (lacks) { pending(s, false); s.consecutive = 0; stats.outputs_lost++; }
        if (is(s.image)) { pending(s, false); x = outputs.erase(x); recount(); } else ++x;
    }
}
