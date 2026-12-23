// SPDX-License-Identifier: GPL-3.0-only
// The video chip, drawn exactly and slowly: what the machine is checked with. (The Wii draws the same commands with its own chip)
#include "psx.h"
#include <algorithm>
#include <cstdlib>
static inline int S11(uint32_t v) { return static_cast<int>(v << 21) >> 21; }
static const int kDither[4][4] = {{-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2}};

void Psx::Gp0(uint32_t v) {
    if (m_load) { // pixels coming
        for (int k = 0; k < 2 && m_load; k++, v >>= 16) {
            uint16_t &p = vram[((m_ly + m_lj) & 511) * 1024 + ((m_lx + m_li) & 1023)];
            if (!(m_maskTest && (p & 0x8000))) p = static_cast<uint16_t>(v | (m_maskSet ? 0x8000 : 0));
            if (++m_li == m_lw && (m_li = 0, ++m_lj == m_lh)) { m_load = 0; if (painter) painter->Wrote(m_lx, m_ly, m_lw, m_lh); }
        }
        return;
    }
    if (m_poly) { // the lines of a chain
        const bool shade = m_fifo[0] & 0x10000000;
        if ((v & 0xF000F000) == 0x50005000 && !(shade && m_pst)) { m_poly = false; return; }
        if (shade && !m_pst) { m_fifo[2] = v, m_pst = 1; return; }
        const uint32_t col = shade ? m_fifo[2] : m_fifo[0];
        auto at = [&](uint32_t p, uint32_t c) { return V{S11(p) + m_ox, S11(p >> 16) + m_oy, 0, 0, static_cast<int>(c & 255), static_cast<int>(c >> 8 & 255), static_cast<int>(c >> 16 & 255)}; };
        Line(at(m_pxy, m_pcol), at(v, col), shade, m_fifo[0] & 0x02000000);
        m_pxy = v, m_pcol = col, m_pst = 0;
        return;
    }
    if (!m_fn) {
        const uint32_t c = v >> 24;
        if (c == 0x02) m_fneed = 3;
        else if (c >= 0x20 && c < 0x40) m_fneed = 1 + (c & 8 ? 4 : 3) * (1 + (c >> 2 & 1)) + (c & 16 ? (c & 8 ? 3 : 2) : 0);
        else if (c >= 0x40 && c < 0x60) m_fneed = c & 16 ? 4 : 3;
        else if (c >= 0x60 && c < 0x80) m_fneed = 2 + (c >> 2 & 1) + (c >> 3 & 3 ? 0 : 1);
        else if (c >= 0x80 && c < 0xA0) m_fneed = 4;
        else if (c >= 0xA0 && c < 0xE0) m_fneed = 3;
        else m_fneed = 1;
    }
    m_fifo[m_fn++] = v;
    if (m_fn >= m_fneed) m_fn = 0, Do();
}
void (*g_census)(Psx &, const uint32_t *f, uint32_t mode, const int *area);
void Psx::Do() {
    if (g_census) { const int a[6] = {m_cx0, m_cy0, m_cx1, m_cy1, m_ox, m_oy}; g_census(*this, m_fifo, m_mode | (m_maskSet ? 1u << 16 : 0) | (m_maskTest ? 1u << 17 : 0) | (m_tw ? 1u << 18 : 0), a); }
    const uint32_t *f = m_fifo, w = f[0], c = w >> 24;
    auto rgb = [](V &p, uint32_t v) { p.r = v & 255, p.g = v >> 8 & 255, p.b = v >> 16 & 255; };
    if (c == 0x02) {
        const int x = f[1] & 0x3F0, y = f[1] >> 16 & 511, wd = ((f[2] & 0x3FF) + 15) & ~15, h = f[2] >> 16 & 511; const uint16_t p = static_cast<uint16_t>((w >> 3 & 31) | (w >> 11 & 31) << 5 | (w >> 19 & 31) << 10);
        if (painter) painter->Fill(x, y, wd, h, p);
        for (int j = 0; j < h; j++) for (int i = 0; i < wd; i++) vram[((y + j) & 511) * 1024 + ((x + i) & 1023)] = p;
        prims++;
    } else if (c >= 0x20 && c < 0x40) {
        const int n = c & 8 ? 4 : 3; V p[4]; uint32_t clut = 0, page = m_mode & 0x9FF; int k = 1;
        for (int i = 0; i < n; i++) {
            rgb(p[i], w); if ((c & 16) && i) rgb(p[i], f[k++]);
            p[i].x = S11(f[k]), p[i].y = S11(f[k] >> 16), k++;
            p[i].u = p[i].v = 0;
            if (c & 4) { p[i].u = f[k] & 255, p[i].v = f[k] >> 8 & 255; if (i == 0) clut = f[k] >> 16; if (i == 1) page = f[k] >> 16 & 0x9FF; k++; }
        }
        if (c & 4) m_mode = (m_mode & ~0x9FFu) | page;
        prims++;
        if (!draw) return;
        if (painter) {
            for (int i = 0; i < n; i++) p[i].x += m_ox, p[i].y += m_oy;
            painter->Poly(p, n, c & 16, c & 4, c & 2, c & 1, clut, m_mode);
            if (!both) return;
            for (int i = 0; i < n; i++) p[i].x -= m_ox, p[i].y -= m_oy;
        }
        for (int t = 0; t < n - 2; t++) {
            const V &a = p[t], &b = p[t + 1], &d = p[t + 2];
            const int x0 = std::min({a.x, b.x, d.x}), x1 = std::max({a.x, b.x, d.x}), y0 = std::min({a.y, b.y, d.y}), y1 = std::max({a.y, b.y, d.y});
            if (x1 - x0 > 1023 || y1 - y0 > 511) continue;
            V q[3] = {a, b, d}; for (V &e : q) e.x += m_ox, e.y += m_oy;
            Tri(q[0], q[1], q[2], c & 16, c & 4, c & 2, c & 1, clut, page);
        }
    } else if (c >= 0x40 && c < 0x60) {
        V a{S11(f[1]) + m_ox, S11(f[1] >> 16) + m_oy, 0, 0, 0, 0, 0}, b = a; rgb(a, w); const uint32_t c2 = c & 16 ? f[2] : w, p2 = c & 16 ? f[3] : f[2]; b.x = S11(p2) + m_ox, b.y = S11(p2 >> 16) + m_oy; rgb(b, c2);
        Line(a, b, c & 16, c & 2);
        if (c & 8) m_poly = true, m_pst = 0, m_pxy = p2, m_pcol = c2;
    } else if (c >= 0x60 && c < 0x80) {
        const bool tex = c & 4; const int s = c >> 3 & 3; int wd = s == 1 ? 1 : s == 2 ? 8 : 16, h = wd; if (!s) { const uint32_t z = f[tex ? 3 : 2]; wd = z & 0x3FF, h = z >> 16 & 0x1FF; }
        prims++;
        if (draw && painter) painter->Rect(S11(f[1] + static_cast<uint32_t>(m_ox)), S11((f[1] >> 16) + static_cast<uint32_t>(m_oy)), wd, h, tex ? f[2] & 255 : 0, tex ? f[2] >> 8 & 255 : 0, w, tex, c & 2, c & 1, tex ? f[2] >> 16 : 0, m_mode);
        if (draw && (!painter || both)) Rect(S11(f[1] + static_cast<uint32_t>(m_ox)), S11((f[1] >> 16) + static_cast<uint32_t>(m_oy)), wd, h, tex ? f[2] & 255 : 0, tex ? f[2] >> 8 & 255 : 0, w, tex, c & 2, c & 1, tex ? f[2] >> 16 : 0);
    } else if (c >= 0x80 && c < 0xA0) {
        const int sx = f[1] & 1023, sy = f[1] >> 16 & 511, dx = f[2] & 1023, dy = f[2] >> 16 & 511, wd = ((f[3] - 1) & 1023) + 1, h = (((f[3] >> 16) - 1) & 511) + 1;
        for (int j = 0; j < h; j++) for (int i = 0; i < wd; i++) { uint16_t &p = vram[((dy + j) & 511) * 1024 + ((dx + i) & 1023)]; if (!(m_maskTest && (p & 0x8000))) p = static_cast<uint16_t>(vram[((sy + j) & 511) * 1024 + ((sx + i) & 1023)] | (m_maskSet ? 0x8000 : 0)); }
        if (painter) painter->Wrote(dx, dy, wd, h);
    } else if (c >= 0xA0 && c < 0xC0) m_lx = f[1] & 1023, m_ly = f[1] >> 16 & 511, m_lw = ((f[2] - 1) & 1023) + 1, m_lh = (((f[2] >> 16) - 1) & 511) + 1, m_li = m_lj = 0, m_load = 1;
    else if (c >= 0xC0 && c < 0xE0) m_sx = f[1] & 1023, m_sy = f[1] >> 16 & 511, m_sw = ((f[2] - 1) & 1023) + 1, m_sh = (((f[2] >> 16) - 1) & 511) + 1, m_si = 0, m_store = 1;
    else switch (c) {
        case 0x1F: m_gpuIrq = true; Irq(1); break;
        case 0xE1: m_mode = w & 0x3FFF; break;
        case 0xE2: m_tw = w & 0xFFFFF; break;
        case 0xE3: m_cx0 = w & 1023, m_cy0 = w >> 10 & 511; break;
        case 0xE4: m_cx1 = w & 1023, m_cy1 = w >> 10 & 511; if (painter) painter->Area(m_cx0, m_cy0, m_cx1, m_cy1); break;
        case 0xE5: m_ox = S11(w), m_oy = S11(w >> 11); break;
        case 0xE6: m_maskSet = w & 1, m_maskTest = w & 2; break;
        default: break;
    }
}
uint32_t Psx::GpuRead() {
    if (!m_store) return m_read;
    if (painter && m_si == 0 && m_sx < 320 && m_sy < 480) Unknown("the screen read back", static_cast<uint32_t>(m_sx), static_cast<uint32_t>(m_sy));
    uint32_t v = 0;
    for (int k = 0; k < 2 && m_store; k++) { v |= static_cast<uint32_t>(vram[((m_sy + m_si / m_sw) & 511) * 1024 + ((m_sx + m_si % m_sw) & 1023)]) << k * 16; if (++m_si == m_sw * m_sh) m_store = 0; }
    return v;
}
uint32_t Psx::GpuStat() {
    const uint32_t line = static_cast<uint32_t>((Now() / kLine) & 1);
    uint32_t s = (m_mode & 0x7FF) | (m_mode >> 11 & 1) << 15 | (m_maskSet ? 0x800 : 0) | (m_maskTest ? 0x1000 : 0) | 0x2000 | (m_dispmode & 0x3F) << 17 | (m_dispmode >> 6 & 1) << 16 | (dispOn ? 0 : 1u << 23) | (m_gpuIrq ? 1u << 24 : 0) | 7u << 26 | m_dmadir << 29;
    if (!m_store) s &= ~(1u << 27);
    if (m_dmadir) s |= 1u << 25;
    return s | (m_dispmode & 0x20 ? m_field : line) << 31;
}
void Psx::Gp1(uint32_t v) {
    switch (v >> 24 & 0x3F) {
    case 0: m_fn = 0, m_load = m_store = 0, m_poly = false, m_mode = 0, m_tw = 0, m_cx0 = m_cy0 = m_cx1 = m_cy1 = m_ox = m_oy = 0, m_maskSet = m_maskTest = false, dispOn = false, m_dispmode = 0, m_dmadir = 0, m_dispStart = 0; break;
    case 1: m_fn = 0, m_load = 0, m_poly = false; break;
    case 2: m_gpuIrq = false; break;
    case 3: dispOn = !(v & 1); break;
    case 4: m_dmadir = v & 3; break;
    case 5: if (m_dispStart != (v & 0x7FFFF)) { m_flipped = true; if (m_at[kShow] != ~0ull && !(m_dispmode & 16) && Now() - m_blankAt > uint64_t{kLine} * 22) Plan(kShow, 0); } m_dispStart = v & 0x7FFFF; break;
    case 7: { const int h = static_cast<int>(v >> 10 & 1023) - static_cast<int>(v & 1023); if (h > 0 && h <= 288) m_rows = h; break; }
    case 8: m_dispmode = v & 0xFF; break;
    case 0x10: switch (v & 15) { case 2: m_read = m_tw; break; case 3: m_read = static_cast<uint32_t>(m_cx0 | m_cy0 << 10); break; case 4: m_read = static_cast<uint32_t>(m_cx1 | m_cy1 << 10); break; case 5: m_read = (static_cast<uint32_t>(m_ox) & 0x7FF) | (static_cast<uint32_t>(m_oy) & 0x7FF) << 11; break; case 7: m_read = 2; break; default: break; } break;
    default: break;
    }
}
void Psx::Show() {
    static const int w[4] = {256, 320, 512, 640};
    dispX = m_dispStart & 1023, dispY = m_dispStart >> 10 & 511, dispW = m_dispmode & 64 ? 368 : w[m_dispmode & 3], dispH = (m_dispmode & 0x24) == 0x24 ? m_rows * 2 : m_rows, disp24 = m_dispmode & 16;
}
int Psx::Texel(int u, int v, uint32_t clut, uint32_t page) {
    const int mx = (m_tw & 31) * 8, my = (m_tw >> 5 & 31) * 8; u = (u & 255 & ~mx) | ((m_tw >> 10 & 31) * 8 & mx), v = (v & 255 & ~my) | ((m_tw >> 15 & 31) * 8 & my);
    const int px = (page & 15) * 64, py = (page >> 4 & 1) * 256; const uint16_t *row = vram + ((py + v) & 511) * 1024, *pal = vram + (clut >> 6 & 511) * 1024;
    const int cx = (clut & 63) * 16;
    switch (page >> 7 & 3) {
    case 0: return pal[(cx + (row[(px + (u >> 2)) & 1023] >> (u & 3) * 4 & 15)) & 1023];
    case 1: return pal[(cx + (row[(px + (u >> 1)) & 1023] >> (u & 1) * 8 & 255)) & 1023];
    default: return row[(px + u) & 1023];
    }
}
void Psx::Put(int x, int y, int r, int g, int b, int texel, bool semi, int mode, bool dith) { // colours of 8 bits
    uint16_t &p = vram[y * 1024 + x];
    if (m_maskTest && (p & 0x8000)) return;
    if (dith) { const int d = kDither[y & 3][x & 3]; r += d, g += d, b += d; }
    r = std::clamp(r, 0, 255) >> 3, g = std::clamp(g, 0, 255) >> 3, b = std::clamp(b, 0, 255) >> 3;
    if (semi) {
        const int R = p & 31, G = p >> 5 & 31, B = p >> 10 & 31;
        switch (mode) {
        case 0: r = (R + r) >> 1, g = (G + g) >> 1, b = (B + b) >> 1; break;
        case 1: r = std::min(31, R + r), g = std::min(31, G + g), b = std::min(31, B + b); break;
        case 2: r = std::max(0, R - r), g = std::max(0, G - g), b = std::max(0, B - b); break;
        default: r = std::min(31, R + (r >> 2)), g = std::min(31, G + (g >> 2)), b = std::min(31, B + (b >> 2)); break;
        }
    }
    p = static_cast<uint16_t>(r | g << 5 | b << 10 | (texel & 0x8000) | (m_maskSet ? 0x8000 : 0));
    pixels++;
}
void Psx::Rect(int x, int y, int w, int h, int u, int v, uint32_t col, bool tex, bool semi, bool raw, uint32_t clut) {
    const int r = col & 255, g = col >> 8 & 255, b = col >> 16 & 255, mode = m_mode >> 5 & 3; const bool fx = m_mode & 0x1000, fy = m_mode & 0x2000;
    for (int j = 0; j < h; j++) { const int Y = y + j; if (Y < m_cy0 || Y > m_cy1) continue;
        for (int i = 0; i < w; i++) { const int X = x + i; if (X < m_cx0 || X > m_cx1) continue;
            if (!tex) { Put(X, Y, r, g, b, 0, semi, mode, false); continue; }
            const int t = Texel(fx ? (u | 1) - i : u + i, fy ? v - j : v + j, clut, m_mode); if (!t) continue;
            int R = (t & 31) << 3, G = (t >> 5 & 31) << 3, B = (t >> 10 & 31) << 3; if (!raw) R = R * r >> 7, G = G * g >> 7, B = B * b >> 7;
            Put(X, Y, R, G, B, t, semi && (t & 0x8000), mode, false);
        }
    }
}
void Psx::Tri(V a, V b, V c, bool shade, bool tex, bool semi, bool raw, uint32_t clut, uint32_t page) {
    int64_t area = static_cast<int64_t>(b.x - a.x) * (c.y - a.y) - static_cast<int64_t>(b.y - a.y) * (c.x - a.x);
    if (!area) return;
    if (area < 0) std::swap(b, c), area = -area;
    const int x0 = std::max(m_cx0, std::min({a.x, b.x, c.x})), x1 = std::min(m_cx1, std::max({a.x, b.x, c.x})), y0 = std::max(m_cy0, std::min({a.y, b.y, c.y})), y1 = std::min(m_cy1, std::max({a.y, b.y, c.y}));
    auto top = [](const V &p, const V &q) { return p.y == q.y ? q.x > p.x : q.y < p.y; };
    const int ta = top(b, c) ? 0 : 1, tb = top(c, a) ? 0 : 1, tc = top(a, b) ? 0 : 1;
    const bool dith = (m_mode & 0x200) && (shade || (tex && !raw)); const int mode = page >> 5 & 3;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        const int64_t wa = static_cast<int64_t>(c.x - b.x) * (y - b.y) - static_cast<int64_t>(c.y - b.y) * (x - b.x), wb = static_cast<int64_t>(a.x - c.x) * (y - c.y) - static_cast<int64_t>(a.y - c.y) * (x - c.x), wc = area - wa - wb;
        if (wa < ta || wb < tb || wc < tc) continue;
        auto mix = [&](int p, int q, int r) { return static_cast<int>((wa * p + wb * q + wc * r) / area); };
        int R = shade ? mix(a.r, b.r, c.r) : a.r, G = shade ? mix(a.g, b.g, c.g) : a.g, B = shade ? mix(a.b, b.b, c.b) : a.b, t = 0;
        if (tex) { t = Texel(mix(a.u, b.u, c.u), mix(a.v, b.v, c.v), clut, page); if (!t) continue; const int tr = (t & 31) << 3, tg = (t >> 5 & 31) << 3, tb2 = (t >> 10 & 31) << 3; if (raw) R = tr, G = tg, B = tb2; else R = R * tr >> 7, G = G * tg >> 7, B = B * tb2 >> 7; }
        Put(x, y, R, G, B, t, semi && (!tex || (t & 0x8000)), mode, dith);
    }
}
void Psx::Line(V a, V b, bool shade, bool semi) {
    prims++; if (!draw) return;
    const int dx = b.x - a.x, dy = b.y - a.y, n = std::max(std::abs(dx), std::abs(dy)); if (std::abs(dx) > 1023 || std::abs(dy) > 511) return;
    for (int i = 0; i <= n; i++) { auto at = [&](int p, int q) { return n ? p + static_cast<int>((static_cast<int64_t>(q - p) * i * 2 + n) / (2 * n)) : p; }; const int x = at(a.x, b.x), y = at(a.y, b.y); if (x < m_cx0 || x > m_cx1 || y < m_cy0 || y > m_cy1) continue; Put(x, y, shade ? at(a.r, b.r) : a.r, shade ? at(a.g, b.g) : a.g, shade ? at(a.b, b.b) : a.b, 0, semi, m_mode >> 5 & 3, m_mode & 0x200); }
}
// Pixels from memory, whole rows of them at a time
uint32_t Psx::Load(uint32_t a, uint32_t n) {
    uint32_t did = 0;
    while (m_load && !(m_li & 1) && !m_maskTest && !m_maskSet && n - did && m_lx + m_lw <= 1024) {
        const uint32_t k = std::min(n - did, static_cast<uint32_t>(m_lw - m_li) / 2); if (!k) break;
        if (((a + did * 4) & 0x1FFFFC) + k * 4 > 0x200000) break;
        const uint8_t *i = ram + ((a + did * 4) & 0x1FFFFC); uint16_t *o = vram + ((m_ly + m_lj) & 511) * 1024 + m_lx + m_li;
        for (uint32_t j = 0; j < k * 2; j++, i += 2) *o++ = static_cast<uint16_t>(L16(i));
        did += k, m_li += static_cast<int>(k * 2);
        if (m_li == m_lw && (m_li = 0, ++m_lj == m_lh)) { m_load = 0; if (painter) painter->Wrote(m_lx, m_ly, m_lw, m_lh); }
    }
    return did;
}
