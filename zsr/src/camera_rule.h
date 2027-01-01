// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 2, piece 1. The shape of a camera (lens × view), with nothing of Vulkan: the finder uses it, and so do its tests on the PC and on the consoles.
// Rule: the w row is unitary; the x and y rows, without their part along the view direction, are perpendicular and keep the proportions of the viewport; the z row is parallel to the view direction. Off-center lenses are accepted.
#pragma once
#include <cmath>
#include <cstring>
namespace camera {
// step 1: the matrix goes by rows; 4: by columns. aspect2 = (width / height)²
inline bool shape(const float *m, int step, float aspect2) {
    const int f = step == 1 ? 4 : 1; // from one row to the next
    auto X = [&](int row, int i) { return m[row * f + i * step]; };
    float a = X(3, 0), b = X(3, 1), c = X(3, 2), n = a * a + b * b + c * c;
    if (!(n > .996f && n < 1.004f)) return false; // almost everything leaves here
    float d0 = X(0, 0) * a + X(0, 1) * b + X(0, 2) * c, d1 = X(1, 0) * a + X(1, 1) * b + X(1, 2) * c;
    if (!(d0 * d0 < 1 && d1 * d1 < 1)) return false; // the center of the lens falls inside the screen. Without this an inverse view read backwards slips in (L.A. Noire)
    float g0[3] = {X(0, 0) - d0 * a, X(0, 1) - d0 * b, X(0, 2) - d0 * c}, g1[3] = {X(1, 0) - d1 * a, X(1, 1) - d1 * b, X(1, 2) - d1 * c};
    float n0 = g0[0] * g0[0] + g0[1] * g0[1] + g0[2] * g0[2], n1 = g1[0] * g1[0] + g1[1] * g1[1] + g1[2] * g1[2];
    if (!(n0 > 1e-6f && n1 > 1e-6f)) return false;
    float r = n1 / n0 / aspect2;
    if (!(r > .9604f && r < 1.0404f)) return false; // ± 2 % in the proportions
    float p = g0[0] * g1[0] + g0[1] * g1[1] + g0[2] * g1[2];
    if (p * p > 4e-6f * n0 * n1) return false;
    float x = X(2, 1) * c - X(2, 2) * b, y = X(2, 2) * a - X(2, 0) * c, z = X(2, 0) * b - X(2, 1) * a, k = X(2, 0) * X(2, 0) + X(2, 1) * X(2, 1) + X(2, 2) * X(2, 2);
    return x * x + y * y + z * z <= 4e-6f * k + 1e-9f;
}
// The proportion (squared) of what will be seen if the game stretches its viewport to fill the image. A centered side means bars, and bars are not stretched.
inline float stretched(float x, float y, float w, float h, float W, float H) {
    if (h < 0) y += h, h = -h; // upside down
    const bool up = y > 1 && std::fabs(2 * y + h - H) <= 2, sides = x > 1 && std::fabs(2 * x + w - W) <= 2; const float p = (sides ? w : W) / (up ? h : H); return p * p;
}
// A lens alone, without a view: it looks along an axis and is nowhere.
inline bool lens(const float *m, int step) {
    const int f = step == 1 ? 4 : 1;
    auto X = [&](int row, int i) { return std::fabs(m[row * f + i * step]); };
    int axes = 0, axis = 0, others = 0;
    for (int i = 0; i < 3; i++) if (X(3, i) > 1e-5f) axes++, axis = i;
    // in each row, one number and, if the lens carries jitter, its part on the view axis (Xenoblade 2)
    for (int q = 0; q < 2; q++) { int k = 0; for (int i = 0; i < 3; i++) k += i != axis && X(q, i) > 1e-5f; others = k > others ? k : others; }
    return axes == 1 && X(0, 3) < 1e-6f && X(1, 3) < 1e-6f && others <= 1;
}
// Is the center shifted by less than a pixel and a half? That is the game's own jitter: in Xenoblade 2 half of the draws bring it, some in the camera and others in a separate lens; in the other seven, none
inline void center(const float *m, int step, float d[2]) { // how much, with its sign; 2 = the whole width of the screen
    const int f = step == 1 ? 4 : 1; d[0] = d[1] = 0;
    for (int q = 0; q < 2; q++) for (int i = 0; i < 3; i++) d[q] += m[q * f + i * step] * m[3 * f + i * step];
}
inline float shifted(const float *m, int step, float width, float height) { // how many pixels. The viewport may come upside down, with a negative height: until day 5, a purely vertical jitter was not seen
    float d[2]; center(m, step, d); const float x = std::fabs(d[0] * width) / 2, y = std::fabs(d[1] * height) / 2; return x > y ? x : y;
}
inline void center_of(float *m, int step, const float d[2]) { const int f = step == 1 ? 4 : 1; for (int q = 0; q < 2; q++) for (int i = 0; i < 4; i++) m[q * f + i * step] -= d[q] * m[3 * f + i * step]; } // the same camera, without the shift
inline bool moved(const float *m, int step, float width, float height) { const float k = shifted(m, step, width, height); return k > .01f && k < 1.5f; }
// 0 = nothing; 1 = camera by rows; 4 = by columns
inline int looks(const float *m, float aspect2) {
    if (shape(m, 1, aspect2)) return lens(m, 1) ? 0 : 1;
    if (shape(m, 4, aspect2)) return lens(m, 4) ? 0 : 4;
    return 0;
}
}
