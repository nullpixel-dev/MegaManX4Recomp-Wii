// SPDX-License-Identifier: GPL-3.0-only
// The movie decoder: runs of numbers in, blocks of picture out
#include "psx.h"
#include <algorithm>
static const uint8_t kZag[64] = {0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
void Psx::MdecIn(uint32_t v) {
    Mdec &m = mdec;
    if (!m.left) { m.cmd = v; m.w.clear(), m.at = 0; switch (v >> 29) { case 1: m.left = static_cast<int>(v & 0xFFFF); break; case 2: m.left = v & 1 ? 32 : 16; break; case 3: m.left = 32; break; default: break; } return; }
    m.w.push_back(v);
    if (--m.left) return;
    const uint8_t *b = reinterpret_cast<const uint8_t *>(m.w.data()); (void)b;
    auto byte = [&](int i) { return static_cast<uint8_t>(m.w[static_cast<size_t>(i / 4)] >> i % 4 * 8); };
    if (m.cmd >> 29 == 2) { for (int i = 0; i < 64; i++) { m.qy[i] = byte(i); if (m.cmd & 1) m.quv[i] = byte(i + 64); } }
    else if (m.cmd >> 29 == 3) for (int i = 0; i < 64; i++) m.scale[i] = static_cast<int16_t>(byte(i * 2) | byte(i * 2 + 1) << 8), m.m[i] = m.scale[i] / 8;
    else { if (m.oat) m.outq.erase(m.outq.begin(), m.outq.begin() + static_cast<long>(m.oat)), m.oat = 0; if (m_chcr[1] & 0x01000000) Plan(kMdec, 2000); return; }
    m.w.clear(); // (a picture is made as it is asked for)
}
bool Psx::Block(size_t &i, size_t n, int *b, const uint8_t *q) {
    Mdec &m = mdec;
    auto next = [&]() -> uint32_t { const uint32_t v = m.w[i / 2] >> (i & 1) * 16 & 0xFFFF; i++; return v; };
    auto s10 = [](uint32_t v) { return static_cast<int>(v << 22) >> 22; };
    uint32_t v = 0xFE00; while (i < n && (v = next()) == 0xFE00) {}
    if (v == 0xFE00) return false;
    int t[64] = {}; const int sc = static_cast<int>(v >> 10); int k = 0, val = s10(v) * q[0]; uint32_t cols = 0;
    for (;;) {
        if (!sc) val = s10(v) * 2;
        val = std::clamp(val, -1024, 1023); const int at = sc ? kZag[k] : k; t[at] = val; if (val) cols |= 1u << (at & 7);
        if (i >= n) break;
        v = next(); k += static_cast<int>(v >> 10) + 1; if (k > 63) break;
        val = (s10(v) * q[k] * sc + 4) / 8;
    }
    // columns, those with something in them; then rows, of those columns
    int u[64], in[8], many = 0; const int *const M = m.m;
    for (int x = 0; x < 8; x++) if (cols >> x & 1) {
        in[many++] = x; int lines[8], ln = 0; for (int z = 0; z < 8; z++) if (t[z * 8 + x]) lines[ln++] = z;
        for (int y = 0; y < 8; y++) { int s = 0xFFF; for (int j = 0; j < ln; j++) s += t[lines[j] * 8 + x] * M[lines[j] * 8 + y]; u[y * 8 + x] = s >> 13; }
    }
    if (many == 1 && in[0] == 0) { for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) b[y * 8 + x] = (u[y * 8] * M[x] + 0xFFF) >> 13; return true; }
    for (int y = 0; y < 8; y++) { const int *r = u + y * 8; for (int x = 0; x < 8; x++) { int s = 0xFFF; for (int j = 0; j < many; j++) s += r[in[j]] * M[in[j] * 8 + x]; b[y * 8 + x] = s >> 13; } }
    return true;
}
void Psx::MdecRun(size_t want) { // until that many words are there, or what was sent is all used
    Mdec &m = mdec; size_t &i = m.at; if (m.left || m.cmd >> 29 != 1) return; const size_t n = m.w.size() * 2; const uint32_t depth = m.cmd >> 27 & 3, bit15 = m.cmd >> 25 & 1 ? 0x8000 : 0; const int add = m.cmd >> 26 & 1 ? 0 : 128;
    if (depth < 2) { int y[64]; while (m.outq.size() - m.oat < want && Block(i, n, y, m.qy)) { uint32_t w = 0; int k = 0; for (int p = 0; p < 64; p++) { const uint32_t v = static_cast<uint32_t>(std::clamp(y[p], -128, 127) + add) & 255; if (depth) w |= v << k, k += 8; else w |= (v >> 4) << k, k += 4; if (k == 32) m.outq.push_back(w), w = 0, k = 0; } } }
    else while (m.outq.size() - m.oat < want) {
        int cr[64], cb[64], y[4][64]; if (!Block(i, n, cr, m.quv) || !Block(i, n, cb, m.quv)) break; bool ok = true; for (auto &b : y) ok = ok && Block(i, n, b, m.qy); if (!ok) break;
        uint8_t o[16 * 16 * 3]; int at = 0;
        for (int Y = 0; Y < 16; Y++) for (int X = 0; X < 16; X++) {
            const int l = y[(Y >> 3) * 2 + (X >> 3)][(Y & 7) * 8 + (X & 7)], R = cr[(Y >> 1) * 8 + (X >> 1)], B = cb[(Y >> 1) * 8 + (X >> 1)];
            const int r = std::clamp(l + ((R * 5743 + 2048) >> 12), -128, 127) + add, g = std::clamp(l + ((-B * 1408 - R * 2926 + 2048) >> 12), -128, 127) + add, b = std::clamp(l + ((B * 7258 + 2048) >> 12), -128, 127) + add;
            o[at++] = static_cast<uint8_t>(r), o[at++] = static_cast<uint8_t>(g), o[at++] = static_cast<uint8_t>(b);
        }
        if (depth == 2) for (int p = 0; p < 768; p += 4) m.outq.push_back(o[p] | static_cast<uint32_t>(o[p + 1]) << 8 | static_cast<uint32_t>(o[p + 2]) << 16 | static_cast<uint32_t>(o[p + 3]) << 24);
        else for (int p = 0; p < 256; p += 2) { uint32_t w = 0; for (int k = 0; k < 2; k++) { const uint8_t *q = o + (p + k) * 3; w |= ((q[0] >> 3) | static_cast<uint32_t>(q[1] >> 3) << 5 | static_cast<uint32_t>(q[2] >> 3) << 10 | bit15) << k * 16; } m.outq.push_back(w); }
    }
}
void Psx::MdecPump() { // the picture to memory, once as much as asked for is there
    if (!(m_chcr[1] & 0x01000000) || !mdec.outOn) return;
    const uint32_t bs = m_bcr[1] & 0xFFFF, bn = m_bcr[1] >> 16, n = bs * (bn ? bn : 1); uint32_t a = m_madr[1] & 0x1FFFFC;
    MdecRun(n);
    if (mdec.outq.size() - mdec.oat < n) return;
    for (uint32_t i = 0; i < n; i++, a = (a + 4) & 0x1FFFFC) P32(ram + a, mdec.outq[mdec.oat++]);
    DmaDone(1);
}
