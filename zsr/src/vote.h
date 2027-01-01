// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 2, piece 2. The bridge by vote, with nothing of Vulkan. Each draw is compared with itself in the previous frame: matrix_before · matrix_now⁻¹.
// If the object is still, its position cancels out and the camera's movement is left, the same for all. It does not matter whether the matrix is just the camera or includes the object (L.A. Noire).
// What moves on its own does not match the others and loses the vote.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
namespace vote {
struct Sample { uint64_t k; double x[4], y[4], w[4], a, b; bool centered; uint32_t s = 0; uint32_t id = 0; }; // rows x, y, w; the depth one: z = a·w + b; whether the center of the lens is that of the screen; which spot of the blocks it came from, and a number derived from the matrix: two draws with the same camera carry the same one
struct Bridge { double m[3][4]; };                             // from (x·w, y·w, w) now to the same thing before
inline Sample sampled(uint64_t k, const float *m, int step, uint32_t spot = 0) {
    const int f = step == 1 ? 4 : 1; Sample s; s.k = k; s.s = spot; double z[4];
    for (int i = 0; i < 4; i++) { s.x[i] = m[i * step]; s.y[i] = m[f + i * step]; z[i] = m[2 * f + i * step]; s.w[i] = m[3 * f + i * step]; }
    s.a = (z[0] * s.w[0] + z[1] * s.w[1] + z[2] * s.w[2]) / (s.w[0] * s.w[0] + s.w[1] * s.w[1] + s.w[2] * s.w[2]); s.b = z[3] - s.a * s.w[3];
    s.centered = std::fabs(s.x[0] * s.w[0] + s.x[1] * s.w[1] + s.x[2] * s.w[2]) < 2e-5 && std::fabs(s.y[0] * s.w[0] + s.y[1] * s.w[1] + s.y[2] * s.w[2]) < 2e-5; // half a hundredth of a pixel
    uint64_t h = 0; for (auto *f_ : {s.x, s.y, s.w}) for (int i = 0; i < 4; i++) { uint64_t u; memcpy(&u, f_ + i, 8); h = (h ^ u) * 0x9E3779B97F4A7C15ull; h ^= h >> 32; } s.id = (uint32_t)h;
    return s;
}
inline bool same_one(const Sample &a, const Sample &b) { return a.id == b.id && !memcmp(a.x, b.x, sizeof a.x) && !memcmp(a.y, b.y, sizeof a.y) && !memcmp(a.w, b.w, sizeof a.w); }
inline bool bridge(const Sample &before, const Sample &now, Bridge &p) {
    const double *r[3] = {now.x, now.y, now.w}, *q[3] = {before.x, before.y, before.w}; double c[3][3];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { const double *u = r[(i + 1) % 3], *v = r[(i + 2) % 3]; c[j][i] = u[(j + 1) % 3] * v[(j + 2) % 3] - u[(j + 2) % 3] * v[(j + 1) % 3]; } // adjugate
    double d = r[0][0] * c[0][0] + r[0][1] * c[1][0] + r[0][2] * c[2][0];
    if (!(std::fabs(d) > 1e-12)) return false;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) p.m[i][j] = (q[i][0] * c[0][j] + q[i][1] * c[1][j] + q[i][2] * c[2][j]) / d;
        p.m[i][3] = q[i][3] - p.m[i][0] * r[0][3] - p.m[i][1] * r[1][3] - p.m[i][2] * r[2][3];
    }
    return true;
}
constexpr int POINTS = 10; // five spots of the screen, at two distances
struct Fingerprint { float v[POINTS * 2]; };
struct Group { Fingerprint h{}; uint32_t s = 0; int votes = 0; };   // a bridge, the spot almost all of its draws come from and how many there are
struct Result { int samples = 0, mates = 0, votes = 0, second = 0, every = 0, centered_n = 0; /* the ones that could be compared, and how many of them bring the lens at the center */ Bridge p{}; double a = 0, b = 0; Group g[2]{}; float tol = 0; uint32_t say[6]{}; /* the spots that agree with the winner */ };
inline Fingerprint fingerprint(const Bridge &p, double near) {
    static const double P[5][2] = {{0, 0}, {-.7, -.7}, {.7, -.7}, {-.7, .7}, {.7, .7}}; Fingerprint h;
    for (int i = 0; i < POINTS; i++) {
        double w = i < 5 ? near * 50 : near * 1000, x = P[i % 5][0], y = P[i % 5][1], q[3];
        for (int j = 0; j < 3; j++) q[j] = p.m[j][0] * x * w + p.m[j][1] * y * w + p.m[j][2] * w + p.m[j][3];
        bool ok = q[2] > w * 1e-3; h.v[2 * i] = ok ? (float)(q[0] / q[2] - x) : 9.f; h.v[2 * i + 1] = ok ? (float)(q[1] / q[2] - y) : 9.f;
    }
    return h;
}
inline bool same(const Fingerprint &a, const Fingerprint &b, float tol) { for (int i = 0; i < POINTS * 2; i++) if (std::fabs(a.v[i] - b.v[i]) > tol) return false; return true; }
inline int mutual_n(const std::vector<Sample> &a, const std::vector<Sample> &b) { int k = 0; for (size_t i = 0, j = 0; i < b.size(); i++) { while (j < a.size() && a[j].k < b[i].k) j++; if (j == a.size()) break; k += a[j].k == b[i].k; } return k; }
// The two lists, sorted by key. width: that of the scene in pixels; two bridges are the same if they differ by less than 0.1
inline Result stats(const std::vector<Sample> &before, const std::vector<Sample> &now, float width, std::vector<float> *outside = nullptr, bool merge = true) {
    Result r; r.samples = (int)now.size();
    // joins: many draws share the same camera before and now, and their bridge is the same: it is worked out once and votes as many times as draws bring it
    struct Face { const Sample *before, *now; int times; bool centered; };
    static thread_local std::vector<Bridge> P; static thread_local std::vector<Fingerprint> H; static thread_local std::vector<const Sample *> M; static thread_local std::vector<Face> C; static thread_local std::vector<int> D; P.clear(); H.clear(); M.clear(); C.clear(); D.clear();
    int16_t table[256]; if (merge) memset(table, -1, sizeof table);
    for (size_t i = 0, j = 0; i < now.size(); i++) {
        while (j < before.size() && before[j].k < now[i].k) j++;
        if (j == before.size()) break;
        if (before[j].k != now[i].k) continue;
        int c = -1; uint32_t q = (before[j].id * 31 + now[i].id) & 255;
        if (merge) for (; table[q] >= 0; q = (q + 1) & 255) if (auto &x = C[table[q]]; same_one(*x.before, before[j]) && same_one(*x.now, now[i])) { c = table[q]; break; }
        if (Bridge p; c < 0) { if (!bridge(before[j], now[i], p)) continue; c = (int)P.size(); P.push_back(p); C.push_back({&before[j], &now[i], 0, now[i].centered}); if (merge && c < 192) table[q] = (int16_t)c; }
        C[c].times++; D.push_back(c); M.push_back(&now[i]);
    }
    const int n = r.mates = (int)M.size(), u = (int)P.size(); if (!n) return r;
    static thread_local std::vector<double> t; t.clear(); for (auto *m : M) t.push_back(std::fabs(m->b)); std::nth_element(t.begin(), t.begin() + n / 2, t.end());
    const double near = t[n / 2] > 1e-9 ? t[n / 2] : .1; for (auto &p : P) H.push_back(fingerprint(p, near));
    const float tol = .1f * 2 / width; static thread_local std::vector<char> seen; seen.assign(u, 0); int best = -1, other_one = -1, centered_n = 0;
    // If the game brings the same camera with and without its own jitter (Xenoblade 2), the one that does not jitter wins: it is that of the image it has already smoothed
    for (auto *m : M) centered_n += m->centered;
    r.every = n; r.centered_n = centered_n;
    const bool only = centered_n * 4 >= n && centered_n >= 3;
    if (only) r.mates = centered_n; // the ones that jitter do not vote: neither for nor against
    for (int i = 0; i < u; i++) if (!seen[i] && (!only || C[i].centered)) {
        int v = 0; for (int j = 0; j < u; j++) if (!seen[j] && same(H[i], H[j], tol)) { v += C[j].times; if (j > i) seen[j] = 1; }
        if (v > r.votes) { r.second = r.votes; other_one = best; r.votes = v; best = i; } else if (v > r.second) r.second = v, other_one = i;
    }
    r.tol = tol;
    for (int q = 0; q < 2; q++) if (int i = q ? other_one : best; i >= 0) {
        r.g[q].h = H[i]; r.g[q].votes = q ? r.second : r.votes; int c = 0; // the most repeated spot, by Boyer-Moore majority
        std::vector<char> &yes = seen; yes.assign(u, 0); for (int j = 0; j < u; j++) yes[j] = same(H[i], H[j], tol);
        for (int j = 0; j < n; j++) if (yes[D[j]]) { if (!c) r.g[q].s = M[j]->s, c = 1; else c += M[j]->s == r.g[q].s ? 1 : -1; }
    }
    r.p = {}; int k = 0; // the average of those that agree
    for (int j = 0; j < u; j++) seen[j] = same(H[best], H[j], tol);
    for (int j = 0; j < n; j++) { const int c = D[j]; if (seen[c]) { k++; for (auto &s : r.say) { if (!s) s = M[j]->s; if (s == M[j]->s) break; } r.a += M[j]->a; r.b += M[j]->b; for (int f = 0; f < 12; f++) r.p.m[f / 4][f % 4] += P[c].m[f / 4][f % 4]; } else if (outside) { float d = 0; for (int q = 0; q < POINTS * 2; q++) d = std::max(d, std::fabs(H[best].v[q] - H[c].v[q])); outside->push_back(d * width / 2); } }
    r.a /= k; r.b /= k; for (int f = 0; f < 12; f++) r.p.m[f / 4][f % 4] /= k;
    return r;
}
// Some games also keep an earlier camera (Splatoon 2, that of two frames ago; Resident Evil and Skyrim, the previous one). If it comes from another spot of the blocks, it gives a late bridge and may tie with the good one.
// It gives itself away: what it says now is what another spot said a while ago, and now that other one says something else. Returns the late spot, or 0.
inline uint32_t is_late(const Result &before, const Result &now) {
    for (int i = 0; i < 2; i++) {
        const Group &x = now.g[i], &y = now.g[1 - i]; // x, the suspect; y, the one that is up to date
        if (x.votes * 5 < now.mates || y.votes * 5 < now.mates || x.s == y.s || same(x.h, y.h, now.tol * 5)) continue;
        for (auto &q : before.g) if (q.votes && q.s == y.s && same(x.h, q.h, now.tol)) return x.s;
    }
    return 0;
}
// A late spot cannot say anything new. If nobody has said in the stored chunks what wins now, the spots that say it are up to date
inline bool said(const Result &before, const Result &now) { for (auto &q : before.g) if (q.votes && same(now.g[0].h, q.h, now.tol * 5)) return true; return false; }
// ---- The advance, in the games that place the world around the camera (Skyrim). There the camera's matrix only brings the rotation: the advance is in the position of each object, and the same thing changes in all the still ones.
struct Place { uint64_t k; uint32_t s; double p[3]; };   // which draw, in which spot of its blocks and where it is
struct Advance { int mates = 0, votes = 0; double d[3]{}; };   // how much the still ones have moved with respect to the camera
inline bool relative(const Sample &m) { return std::fabs(m.x[3]) + std::fabs(m.y[3]) + std::fabs(m.w[3]) < 1e-6; }   // the camera, at the origin
inline bool positioned(const float *m) {   // a 3 x 4 matrix that rotates, scales and places
    double g[3]; for (int i = 0; i < 3; i++) { g[i] = (double)m[4 * i] * m[4 * i] + (double)m[4 * i + 1] * m[4 * i + 1] + (double)m[4 * i + 2] * m[4 * i + 2]; if (!(g[i] > 1e-6 && g[i] < 1e6)) return false; }
    for (int i = 0; i < 3; i++) { const int j = (i + 1) % 3; const double e = (double)m[4 * i] * m[4 * j] + (double)m[4 * i + 1] * m[4 * j + 1] + (double)m[4 * i + 2] * m[4 * j + 2]; if (e * e > 1e-6 * g[i] * g[j]) return false; }
    const double t = std::fabs(m[3]) + std::fabs(m[7]) + std::fabs(m[11]); return t > 1e-3 && t < 1e7;
}
// good: the spots already known to go with the camera; there "it has not moved" counts too. If there are none they are searched for: the spots where more than half change by the same amount, other than zero, are valid (tables that never change say nothing)
// all_spots: every spot has been read, and not only the good ones. The good ones vote; if they do not agree, all of them vote; and the ones that say the same are added to the good ones
inline Advance advance(const std::vector<Place> &before, const std::vector<Place> &now, std::vector<uint32_t> &good, bool all_spots = false) {
    struct D { double d[3], t; uint32_t s; bool b; }; std::vector<D> L; Advance a;
    for (size_t i = 0, j = 0; i < now.size() && L.size() < 256; i++) {
        while (j < before.size() && before[j].k < now[i].k) j++;
        if (j == before.size()) break;
        if (before[j].k != now[i].k) continue;
        D d; d.s = now[i].s; double g = 0; for (int q = 0; q < 3; q++) d.d[q] = now[i].p[q] - before[j].p[q], g = std::max(g, std::fabs(now[i].p[q]));
        d.t = 3e-3 + 6e-7 * g; d.b = std::find(good.begin(), good.end(), d.s) != good.end(); if (good.empty() || d.b || all_spots) L.push_back(d);
    }
    auto same = [](const D &x, const D &y) { for (int q = 0; q < 3; q++) if (!(std::fabs(x.d[q] - y.d[q]) <= x.t + y.t)) return false; return true; };
    auto still_bridge = [](const D &x) { return std::fabs(x.d[0]) + std::fabs(x.d[1]) + std::fabs(x.d[2]) < 4 * x.t; };
    int best = -1; bool lookup = good.empty();
    auto tally = [&] {
        a.mates = a.votes = 0; best = -1; for (auto &o : L) a.mates += lookup || o.b;
        for (size_t i = 0; i < L.size(); i++) {
            if (lookup ? still_bridge(L[i]) : !L[i].b) continue;
            int n = 0, owns_ = 0, of = 0; for (auto &o : L) if (lookup || o.b) { const bool ig = same(o, L[i]); n += ig; if (o.s == L[i].s) of++, owns_ += ig; }
            if (n > a.votes && (!lookup || (owns_ >= 4 && owns_ * 2 > of))) a.votes = n, best = (int)i;
        }
        return best >= 0 && a.votes >= 8 && (lookup || a.votes * 3 >= a.mates);
    };
    bool found = tally(); if (!found && all_spots && !lookup) lookup = true, found = tally();
    if (!found) { a.votes = 0; return a; }
    int n = 0; for (auto &o : L) if ((lookup || o.b) && same(o, L[best])) { n++; for (int q = 0; q < 3; q++) a.d[q] += o.d[q]; }
    for (double &q : a.d) q /= n;
    std::vector<uint32_t> seen_n; // each new spot is counted once
    if (lookup || all_spots) for (auto &o : L) if (good.size() < 8 && std::find(good.begin(), good.end(), o.s) == good.end() && std::find(seen_n.begin(), seen_n.end(), o.s) == seen_n.end()) { // every spot where that advance rules is kept
        seen_n.push_back(o.s); int owns_ = 0, of = 0; for (auto &x : L) if (x.s == o.s) of++, owns_ += same(x, L[best]) && !still_bridge(x); // with a tiny advance, a fixed table also "matches"
        if (owns_ >= 3 && owns_ * 2 > of) good.push_back(o.s);
    }
    return a;
}
}
