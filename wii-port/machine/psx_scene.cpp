// SPDX-License-Identifier: GPL-3.0-only
#include "psx_scene.h"
#include <algorithm>
#include <cmath>
PsxScene::PsxScene(const uint16_t *vram, uint8_t *sheet, uint8_t *colours) : m_sheet(sheet), m_colours(colours), m_vram(vram) {
    for (auto &r : m_row) r = 1;
    for (Box &b : m_dirty[0]) b = {0, 0, 64, 256, true};
    for (Box &b : m_dirty[1]) b = {0, 0, 128, 256, true};
}
void PsxScene::Wrote(int x, int y, int w, int h) {
    m_stamp++;
    for (int j = 0; j < h; j++) m_row[(y + j) & 511] = m_stamp;
    if (y + h > 512 || x + w > 1024) x = y = 0, w = 1024, h = 512; // (round the edge: all of it)
    for (int r = y >> 8; r <= (y + h - 1) >> 8; r++) for (int c = x >> 6; c <= (x + w - 1) >> 6; c++) {
        const int x0 = std::max(x - c * 64, 0), x1 = std::min(x + w - c * 64, 64), y0 = std::max(y - r * 256, 0), y1 = std::min(y + h - r * 256, 256);
auto add = [&](Box &b, int by) { if (!b.any) b = {x0 + by, y0, x1 + by, y1, true}; else b.x0 = std::min(b.x0, x0 + by), b.y0 = std::min(b.y0, y0), b.x1 = std::max(b.x1, x1 + by), b.y1 = std::max(b.y1, y1); };
        add(m_dirty[0][r * 16 + c], 0), add(m_dirty[1][r * 16 + c], 0), add(m_dirty[1][r * 16 + ((c - 1) & 15)], 64); // (a page of 256 colours is two columns)
    }
}
// What was written of a page since it was last drawn with, made into blocks: 8 x 8 texels, 32 bytes, the left texel in the high four bits
void PsxScene::Page(int p, bool wide) {
    Box &b = m_dirty[wide][p]; if (!b.any) return;
    if (m_state.page == p && m_state.wide == wide) Flush();
    if (m_used[wide] >> p & 1) Wait(), m_used[0] = m_used[1] = 0, waits++;
    b.any = false; pages++;
    if (wide) { // 8 x 4 texels, 32 bytes
        const uint16_t *line = m_vram + (p >> 4) * 256 * 1024; const int px = (p & 15) * 64; uint8_t *to = m_sheet + 32 * kPageBytes + p * kWidePage;
        for (int by = b.y0 >> 2; by < (b.y1 + 3) >> 2; by++) for (int bx = b.x0 >> 2; bx < (b.x1 + 3) >> 2; bx++) {
            uint8_t *o = to + (by * 32 + bx) * 32; const uint16_t *i = line + by * 4 * 1024 + ((px + bx * 4) & 1023);
            for (int y = 0; y < 4; y++, i += 1024) for (int k = 0; k < 4; k++) *o++ = static_cast<uint8_t>(i[k]), *o++ = static_cast<uint8_t>(i[k] >> 8);
        }
        const int r0 = b.y0 >> 2, r1 = (b.y1 + 3) >> 2; Changed(to + r0 * 1024, (r1 - r0) * 1024); return;
    }
    const uint16_t *from = m_vram + (p >> 4) * 256 * 1024 + (p & 15) * 64; uint8_t *to = m_sheet + p * kPageBytes;
    for (int by = b.y0 >> 3; by < (b.y1 + 7) >> 3; by++) for (int bx = b.x0 >> 1; bx < (b.x1 + 1) >> 1; bx++) {
        uint8_t *o = to + (by * 32 + bx) * 32; const uint16_t *i = from + by * 8 * 1024 + bx * 2;
        for (int y = 0; y < 8; y++, i += 1024) for (int k = 0; k < 2; k++) { const uint32_t v = i[k]; *o++ = static_cast<uint8_t>((v & 15) << 4 | (v >> 4 & 15)); *o++ = static_cast<uint8_t>((v >> 8 & 15) << 4 | v >> 12); }
    }
    const int r0 = b.y0 >> 3, r1 = (b.y1 + 7) >> 3; Changed(to + r0 * 1024, (r1 - r0) * 1024);
}
const PsxScene::Set &PsxScene::Colours(uint32_t clut, bool wide) {
    clut &= 0x7FFF; const uint32_t row = clut >> 6;
    uint32_t h = (clut * 40503u >> 4) & 2047; while (m_sets[wide][h].clut != clut && m_sets[wide][h].clut != ~0u) h = (h + 1) & 2047;
    Set &s = m_sets[wide][h]; const int n = wide ? 256 : 16, first = wide ? kColours : 0;
    if (s.clut == clut && s.stamp == m_row[row]) return s;
    s.clut = clut, s.stamp = m_row[row], s.solid = s.seen = -1;
    const uint16_t *c = m_vram + row * 1024 + (clut & 63) * 16;
    for (int kind = 0; kind < 2; kind++) { // the colours without the top bit, and those with it
        if (m_given[wide] == (wide ? kWideColours : kColours)) { odd++, what = "too many sets of colours in a frame"; return s; }
        uint8_t *o = m_colours + ColoursAt(first + m_given[wide]); bool any = false;
        for (int i = 0; i < n; i++) { const uint32_t v = c[i]; const bool in = v && (v >> 15) == static_cast<uint32_t>(kind); any |= in; const uint32_t g = in ? 0x8000 | (v & 31) << 10 | (v & 0x3E0) | (v >> 10 & 31) : 0; *o++ = static_cast<uint8_t>(g >> 8), *o++ = static_cast<uint8_t>(g); }
        if (any) Changed(m_colours + ColoursAt(first + m_given[wide]), n * 2), (kind ? s.seen : s.solid) = first + m_given[wide]++;
    }
    return s;
}
void PsxScene::NextFrame() {
    m_used[0] = m_used[1] = 0;
    if (m_given[0] < kColours * 3 / 4 && m_given[1] < kWideColours * 3 / 4) return; // (sets of colours are kept from frame to frame while there is room)
    Flush(); m_given[0] = m_given[1] = 0; for (auto &k : m_sets) for (Set &s : k) s = {};
}
void PsxScene::Fill(int x, int y, int w, int h, uint16_t c) { Flush(); if (x + w <= 320 && y + h <= 480) { Clear(x, y, w, h, c); return; } if (x < 320 && y < 480) Clear(x, y, std::min(w, 320 - x), std::min(h, 480 - y), c); Wrote(x, y, w, h); }
template <class F> void PsxScene::Textured(bool semi, uint32_t clut, uint32_t page, bool quads, F put) {
    static const Blend kinds[4] = {kHalf, kAdd, kSubtract, kQuarter};
    if ((page >> 7 & 3) > 1) odd++, what = "a texture of true colours";
    const int p = page & 31; const bool wide = page >> 7 & 1; Page(p, wide); const Set &c = Colours(clut, wide); State s; s.tex = true, s.wide = wide, s.page = static_cast<uint8_t>(p), s.quads = quads;
    // (seen through: only the texels whose colour has the top bit)
    if (c.solid >= 0) { s.pal = c.solid, s.blend = kSolid; Use(s); put(); }
    if (c.seen >= 0) { s.pal = c.seen, s.blend = semi ? kinds[page >> 5 & 3] : kSolid; Use(s); put(); }
}
static inline uint32_t Rgba(int r, int g, int b) { return static_cast<uint32_t>(r) << 24 | static_cast<uint32_t>(g) << 16 | static_cast<uint32_t>(b) << 8 | 255; }
static PsxScene::Blend Flat(bool semi, uint32_t mode) { static const PsxScene::Blend k[4] = {PsxScene::kHalf, PsxScene::kAdd, PsxScene::kSubtract, PsxScene::kQuarter}; return semi ? k[mode >> 5 & 3] : PsxScene::kSolid; }
void PsxScene::Rect(int x, int y, int w, int h, int u, int v, uint32_t col, bool tex, bool semi, bool raw, uint32_t clut, uint32_t mode) {
    auto four = [&](int u0, int v0, int u1, int v1, uint32_t c) {
        Vertex *o = m_v + m_n; const auto s = [](int n) { return static_cast<int16_t>(n); };
        o[0] = {s(x), s(y), s(u0), s(v0), c}, o[1] = {s(x + w), s(y), s(u1), s(v0), c}, o[2] = {s(x + w), s(y + h), s(u1), s(v1), c}, o[3] = {s(x), s(y + h), s(u0), s(v1), c}; m_n += 4;
    };
    if (!tex) { State s; s.blend = Flat(semi, mode); Use(s); four(0, 0, 0, 0, Rgba(col & 255, col >> 8 & 255, col >> 16 & 255)); return; }
    if (!raw && (col & 0xFFFFFF) != 0x808080) odd++, what = "a tinted texture";
    if (mode & 0x3000) odd++, what = "a turned rectangle";
    Textured(semi, clut, mode, true, [&] { four(u * 64, v * 64, (u + w) * 64, (v + h) * 64, 0); });
}
void PsxScene::Poly(const PsxVertex *p, int n, bool shade, bool tex, bool semi, bool raw, uint32_t clut, uint32_t page) {
    if (!tex) {
        State s; s.blend = Flat(semi, page), s.quads = false; Use(s);
        for (int t = 0; t < n - 2; t++) for (int k = 0; k < 3; k++) { const PsxVertex &q = p[t + k], &c = shade ? q : p[0]; m_v[m_n++] = {static_cast<int16_t>(q.x), static_cast<int16_t>(q.y), 0, 0, Rgba(c.r, c.g, c.b)}; }
        return;
    }
    if (!raw && (shade || p[0].r != 128 || p[0].g != 128 || p[0].b != 128)) odd++, what = "a tinted texture";
    Textured(semi, clut, page, false, [&] {
        for (int t = 0; t < n - 2; t++) {
            // The PlayStation takes the texel at a pixel's corner, the Wii at its middle: the difference, along each way
            const PsxVertex &a = p[t], &b = p[t + 1], &c = p[t + 2]; const float d = static_cast<float>((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)); if (d == 0) continue;
            auto off = [&](int A, int B, int C) {
                const float gx = static_cast<float>((B - A) * (c.y - a.y) - (C - A) * (b.y - a.y)) / d, gy = static_cast<float>((C - A) * (b.x - a.x) - (B - A) * (c.x - a.x)) / d;
                auto whole = [](float g) { return g == 0 || g == 1 || g == -1; };
                return static_cast<int>(std::lround(64 * ((whole(gx) && whole(gy) ? 0.5f : 0.03f) - 0.5f * (gx + gy))));
            };
            const int du = off(a.u, b.u, c.u), dv = off(a.v, b.v, c.v);
            for (int k = 0; k < 3; k++) { const PsxVertex &q = p[t + k]; m_v[m_n++] = {static_cast<int16_t>(q.x), static_cast<int16_t>(q.y), static_cast<int16_t>(q.u * 64 + du), static_cast<int16_t>(q.v * 64 + dv), 0}; }
        }
    });
}
