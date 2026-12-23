// SPDX-License-Identifier: GPL-3.0-only
// The sound chip: 24 voices, the echo, and the disc's own sound mixed in
#include "psx.h"
#include <algorithm>
static const int16_t kGauss[512] = {
#include "psx_gauss.inc"
};
static constexpr int kChunk = 256;
struct Psx::Spu {
    uint8_t mem[0x80000]; uint16_t reg[0x200];
    struct Env { int level = 0, wait = 0; };
    struct Voice { uint32_t at = 0, loop = 0, count = 0; int16_t s[31]; int o0 = 0, o1 = 0, phase = 0; bool last = false; Env e, l, r; } v[24];
    uint32_t endx = 0, to = 0, echoAt = 0; int noise = 1, noiseT = 0; bool irq = false; int echoL = 0, echoR = 0, half = 0, inL = 0, inR = 0; int32_t prev[kChunk]; int32_t xl = 0, xr = 0, yl = 0, yr = 0;
    uint16_t R(uint32_t a) const { return reg[(a & 0x3FF) >> 1]; }
};
Psx::Psx(Disc &d, const PsxGame &g) : vram(new uint16_t[1024 * 512]), m_disc(d), m_game(g), spu(new Spu) { std::memset(spu->mem, 0, sizeof spu->mem), std::memset(spu->reg, 0, sizeof spu->reg); std::memset(card, 0, sizeof card); }
Psx::~Psx() { delete[] vram; }
static inline void Step(Psx *, int &level, int &wait, bool expo, bool down, int shift, int step) {
    int cyc = 1 << std::max(0, shift - 11), st = (down ? step - 8 : 7 - step) * (1 << std::max(0, 11 - shift));
    if (expo && !down && level > 0x6000) cyc *= 4;
    if (expo && down) st = st * level >> 15;
    level = std::clamp(level + st, 0, 32767), wait = cyc;
}
uint32_t Psx::SpuIn(uint32_t a) {
    Spu &s = *spu;
    if (a < 0x1F801D80) { const uint32_t n = (a - 0x1F801C00) >> 4; if ((a & 15) == 12) return static_cast<uint32_t>(s.v[n].e.level); if ((a & 15) == 14) return s.v[n].loop >> 3; return s.R(a); }
    if (a >= 0x1F801E00) { const uint32_t n = (a - 0x1F801E00) >> 2; if (n < 24) return static_cast<uint32_t>(a & 2 ? s.v[n].r.level : s.v[n].l.level) & 0xFFFF; return 0; }
    switch (a) {
    case 0x1F801D9C: return s.endx & 0xFFFF;
    case 0x1F801D9E: return s.endx >> 16;
    case 0x1F801DAE: { const uint32_t c = s.R(0x1F801DAA); return (c & 0x3F) | (c & 0x20) << 2 | (s.irq ? 0x40 : 0) | ((c >> 4 & 3) == 2 ? 0x100 : 0) | ((c >> 4 & 3) == 3 ? 0x200 : 0); }
    default: return s.R(a);
    }
}
void Psx::SpuOut(uint32_t a, uint32_t v) {
    Spu &s = *spu; s.reg[(a & 0x3FF) >> 1] = static_cast<uint16_t>(v);
    if (a < 0x1F801D80) {
        Spu::Voice &x = s.v[(a - 0x1F801C00) >> 4];
        switch (a & 15) { case 0: if (!(v & 0x8000)) x.l.level = static_cast<int16_t>(v << 1); x.l.wait = 0; break; case 2: if (!(v & 0x8000)) x.r.level = static_cast<int16_t>(v << 1); x.r.wait = 0; break; case 12: x.e.level = static_cast<int16_t>(v); break; case 14: x.loop = v << 3; break; default: break; }
        return;
    }
    switch (a) {
    case 0x1F801D88: case 0x1F801D8A: for (int i = 0; i < 16; i++) if (v >> i & 1) { const int n = i + (a & 2 ? 16 : 0); if (n >= 24 || !(s.R(0x1F801DAA) & 0x8000)) continue; Spu::Voice &x = s.v[n]; x.at = static_cast<uint32_t>(s.R(0x1F801C06 + static_cast<uint32_t>(n) * 16)) << 3, x.loop = x.at, x.count = 28u << 12, x.o0 = x.o1 = 0, std::memset(x.s, 0, sizeof x.s), x.phase = 1, x.last = false, x.e = {}, s.endx &= ~(1u << n); } break;
    case 0x1F801D8C: case 0x1F801D8E: for (int i = 0; i < 16; i++) if (v >> i & 1) { const int n = i + (a & 2 ? 16 : 0); if (n < 24 && s.v[n].phase) s.v[n].phase = 4, s.v[n].e.wait = 0; } break;
    case 0x1F801DA2: s.echoAt = v << 3; break;
    case 0x1F801DA6: s.to = v << 3; break;
    case 0x1F801DA8: P16(s.mem + (s.to & 0x7FFFE), v); s.to += 2; break;
    case 0x1F801DAA: if (!(v & 0x40)) s.irq = false; if (!(v & 0x8000)) for (auto &x : s.v) x.phase = 0, x.e.level = 0; break;
    default: break;
    }
}
void Psx::SpuDma(uint32_t a, uint32_t n, bool in) {
    Spu &s = *spu;
    for (; n; n--, a = (a + 4) & 0x1FFFFC, s.to += 4) { uint8_t *m = s.mem + (s.to & 0x7FFFC); if (in) std::memcpy(m, ram + a, 4); else std::memcpy(ram + a, m, 4); }
}
void Psx::Sound(uint64_t until) {
    const uint64_t to = until / 768; int64_t n = static_cast<int64_t>(to - m_soundAt); if (n <= 0) return;
    m_soundAt = to; while (n > 0) { const int k = static_cast<int>(std::min<int64_t>(n, kChunk)); Mix(k); n -= k; }
}
void Psx::Mix(int n) {
    Spu &s = *spu; static const int k0[5] = {0, 60, 115, 98, 122}, k1[5] = {0, 0, -52, -55, -60};
    int32_t L[kChunk] = {}, R[kChunk] = {}, el[kChunk] = {}, er[kChunk] = {}, nz[kChunk];
    const uint32_t cnt = s.R(0x1F801DAA), non = s.R(0x1F801D94) | static_cast<uint32_t>(s.R(0x1F801D96)) << 16, pm = s.R(0x1F801D90) | static_cast<uint32_t>(s.R(0x1F801D92)) << 16, eon = s.R(0x1F801D98) | static_cast<uint32_t>(s.R(0x1F801D9A)) << 16;
    if (non) for (int i = 0; i < n; i++) { s.noiseT -= static_cast<int>(cnt >> 8 & 3) + 4; if (s.noiseT < 0) { const int p = (s.noise >> 15 ^ s.noise >> 12 ^ s.noise >> 11 ^ s.noise >> 10 ^ 1) & 1; s.noise = static_cast<int16_t>(s.noise * 2 + p); const int re = 0x20000 >> (cnt >> 10 & 15); s.noiseT += re; if (s.noiseT < 0) s.noiseT += re; } nz[i] = s.noise; }
    const uint32_t irqAt = static_cast<uint32_t>(s.R(0x1F801DA4)) << 3;
    for (int k = 0; k < 24; k++) {
        Spu::Voice &x = s.v[k]; const bool mod = k && (pm >> k & 1), feeds = k < 23 && (pm >> (k + 1) & 1);
        if (!x.phase) { if (feeds) std::memset(s.prev, 0, sizeof s.prev); continue; }
        const uint32_t base = 0x1F801C00 + static_cast<uint32_t>(k) * 16, adl = s.R(base + 8), adh = s.R(base + 10), pitch = s.R(base + 4), vl = s.R(base), vr = s.R(base + 2); const bool echo = eon >> k & 1;
        const int sus = std::min(32767, static_cast<int>((adl & 15) + 1) * 0x800);
        for (int i = 0; i < n; i++) {
            while (x.count >= 28u << 12 && x.phase) { // the next block
                x.count -= 28u << 12;
                if (x.last) { x.last = false; x.at = x.loop; }
                x.at &= 0x7FFF0;
                const uint8_t *b = s.mem + x.at; int sh = b[0] & 15; if (sh > 12) sh = 9; const int f = std::min(4, b[0] >> 4); const int fl = b[1];
                if ((cnt & 0x40) && irqAt - x.at < 16 && !s.irq) s.irq = true, Irq(9);
                if (fl & 4) x.loop = x.at;
                x.s[0] = x.s[28], x.s[1] = x.s[29], x.s[2] = x.s[30];
                for (int j = 0; j < 28; j++) { const int d = b[2 + j / 2] >> (j & 1) * 4 & 15; int t = (static_cast<int16_t>(d << 12) >> sh) + ((x.o0 * k0[f] + x.o1 * k1[f] + 32) >> 6); t = std::clamp(t, -32768, 32767); x.o1 = x.o0, x.o0 = t, x.s[3 + j] = static_cast<int16_t>(t); }
                x.at += 16;
                if (fl & 1) { s.endx |= 1u << k; x.last = true; if (!(fl & 2)) x.phase = 4, x.e.level = 0, x.e.wait = 0; }
            }
            int o;
            if (non >> k & 1) o = nz[i];
            else { const int g = x.count >> 4 & 255; const int16_t *p = x.s + (x.count >> 12); o = (kGauss[255 - g] * p[0] >> 15) + (kGauss[511 - g] * p[1] >> 15) + (kGauss[256 + g] * p[2] >> 15) + (kGauss[g] * p[3] >> 15); }
            o = o * x.e.level >> 15;
            // the envelope
            if (x.e.wait > 1) x.e.wait--;
            else switch (x.phase) {
            case 1: Step(this, x.e.level, x.e.wait, adl >> 15 & 1, false, adl >> 10 & 31, adl >> 8 & 3); if (x.e.level >= 32767) x.phase = 2; break;
            case 2: Step(this, x.e.level, x.e.wait, true, true, adl >> 4 & 15, 0); if (x.e.level <= sus) x.phase = 3; break;
            case 3: Step(this, x.e.level, x.e.wait, adh >> 15 & 1, adh >> 14 & 1, adh >> 8 & 31, adh >> 6 & 3); break;
            case 4: Step(this, x.e.level, x.e.wait, adh >> 5 & 1, true, adh & 31, 0); if (!x.e.level) x.phase = 0; break;
            default: break;
            }
            if (vl & 0x8000) { if (x.l.wait > 1) x.l.wait--; else Step(this, x.l.level, x.l.wait, vl >> 14 & 1, vl >> 13 & 1, vl >> 2 & 31, vl & 3); }
            if (vr & 0x8000) { if (x.r.wait > 1) x.r.wait--; else Step(this, x.r.level, x.r.wait, vr >> 14 & 1, vr >> 13 & 1, vr >> 2 & 31, vr & 3); }
            const int a = o * x.l.level >> 15, b = o * x.r.level >> 15; L[i] += a, R[i] += b; if (echo) el[i] += a, er[i] += b;
            int st = static_cast<int>(pitch); if (mod) st = (static_cast<int16_t>(pitch) * (s.prev[i] + 0x8000) >> 15) & 0xFFFF; x.count += static_cast<uint32_t>(std::min(st, 0x4000));
            if (feeds) s.prev[i] = o;
            if (!x.phase) { if (feeds) for (int j = i + 1; j < n; j++) s.prev[j] = 0; break; }
        }
    }
    // the disc
    if (m_xa.size() - m_xaAt >= 2 || m_xaHold || s.xl || s.xr) {
        const int cl = static_cast<int16_t>(s.R(0x1F801DB0)), cr = static_cast<int16_t>(s.R(0x1F801DB2)); const uint32_t step = static_cast<uint32_t>(static_cast<uint64_t>(m_xaRate) * 65536 / 44100);
        for (int i = 0; i < n; i++) {
            if (m_xaHold) { m_xaHold--; continue; }
            m_xaFrac += step; while (m_xaFrac >= 65536) { m_xaFrac -= 65536; s.xl = s.yl, s.xr = s.yr; if (m_xa.size() - m_xaAt >= 2) s.yl = m_xa[m_xaAt], s.yr = m_xa[m_xaAt + 1], m_xaAt += 2; else s.yl = s.yr = 0; }
            const int f = static_cast<int>(m_xaFrac >> 2), l = s.xl + ((s.yl - s.xl) * f >> 14), r = s.xr + ((s.yr - s.xr) * f >> 14);
            if (cd.mute || !(cnt & 1)) continue;
            const int A = std::clamp((l * cd.vol[0] + r * cd.vol[3]) >> 7, -32768, 32767) * cl >> 15, B = std::clamp((r * cd.vol[2] + l * cd.vol[1]) >> 7, -32768, 32767) * cr >> 15;
            L[i] += A, R[i] += B; if (cnt & 4) el[i] += A, er[i] += B;
        }
    }
    // the echo, at half the rate
    const uint32_t mb = static_cast<uint32_t>(s.R(0x1F801DA2)) << 3; const int vol = static_cast<int16_t>(s.R(0x1F801D84)), vor = static_cast<int16_t>(s.R(0x1F801D86));
    if ((cnt & 0x80) || vol || vor) {
        auto rg = [&](int i) { return s.reg[0xE0 + i]; }; auto sv = [&](int i) { return static_cast<int>(static_cast<int16_t>(rg(i))); }; const uint32_t size = 0x80000 - mb;
        auto wh = [&](uint32_t o) { uint32_t p = s.echoAt + o; while (p >= 0x80000) p -= size; return p & 0x7FFFE; };
        auto rd = [&](int i, int d = 0) { return static_cast<int>(static_cast<int16_t>(L16(s.mem + wh((static_cast<uint32_t>(rg(i)) << 3) + (d < 0 ? size - 2 : 0))))); };
        auto rs = [&](int i, int d) { return static_cast<int>(static_cast<int16_t>(L16(s.mem + wh(((static_cast<uint32_t>(rg(i)) - static_cast<uint32_t>(rg(d))) << 3 & 0x7FFFF) % size)))); };
        auto wr = [&](int i, int v) { if (cnt & 0x80) P16(s.mem + wh(static_cast<uint32_t>(rg(i)) << 3), static_cast<uint32_t>(std::clamp(v, -32768, 32767)) & 0xFFFF); };
        auto c16 = [](int v) { return std::clamp(v, -32768, 32767); };
        const int iir = sv(2), wall = sv(7), a1 = sv(8), a2 = sv(9);
        for (int i = 0; i < n; i++) {
            if (s.half ^= 1) { s.inL = el[i], s.inR = er[i]; }
            else {
                const int li = c16((s.inL + el[i]) / 2) * sv(30) >> 15, ri = c16((s.inR + er[i]) / 2) * sv(31) >> 15;
                auto refl = [&](int in, int src, int dst) { const int old = rd(dst, -1); wr(dst, c16((c16(in + (rd(src) * wall >> 15) - old) * iir >> 15) + old)); };
                refl(li, 16, 10), refl(ri, 17, 11), refl(li, 25, 18), refl(ri, 24, 19);
                int l = c16((sv(3) * rd(12) >> 15) + (sv(4) * rd(14) >> 15) + (sv(5) * rd(20) >> 15) + (sv(6) * rd(22) >> 15)), r = c16((sv(3) * rd(13) >> 15) + (sv(4) * rd(15) >> 15) + (sv(5) * rd(21) >> 15) + (sv(6) * rd(23) >> 15));
                auto apf = [&](int &v, int m, int d, int g) { const int q = rs(m, d); v = c16(v - (g * q >> 15)); wr(m, v); v = c16((v * g >> 15) + q); };
                apf(l, 26, 0, a1), apf(r, 27, 0, a1), apf(l, 28, 1, a2), apf(r, 29, 1, a2);
                s.echoL = l * vol >> 15, s.echoR = r * vor >> 15;
                s.echoAt += 2; if (s.echoAt >= 0x80000) s.echoAt = mb;
            }
            L[i] += s.echoL, R[i] += s.echoR;
        }
    }
    const int ml = static_cast<int16_t>(s.R(0x1F801D80) << 1), mr = static_cast<int16_t>(s.R(0x1F801D82) << 1); const bool on = cnt & 0x4000;
    for (int i = 0; i < n; i++) { const int l = std::clamp<int>(L[i], -32768, 32767), r = std::clamp<int>(R[i], -32768, 32767); out.push_back(static_cast<int16_t>(on ? l * ml >> 15 : 0)), out.push_back(static_cast<int16_t>(on ? r * mr >> 15 : 0)); }
}
