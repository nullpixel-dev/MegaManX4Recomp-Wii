// SPDX-License-Identifier: GPL-3.0-only
// The R3000's instructions one at a time, stopping exactly where the translated code does: what the translation is checked against
#include "../runtime/mips.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
constexpr uint32_t kB = 0x80010000, kN = (0x800EE410 - 0x80010000) / 4;
static std::vector<NativeFn> own(kN); static std::vector<uint8_t> mark(kN);
void InterpretSetup(const char *marks) { for (uint32_t i = 0; i < kEntryCount; i++) own[(kEntries[i].address - kB) / 4] = kEntries[i].fn; FILE *f = fopen(marks, "r"); char k; unsigned a; while (fscanf(f, " %c %x", &k, &a) == 2) mark[(a - kB) / 4] = static_cast<uint8_t>(k); fclose(f); }
static NativeFn Own(uint32_t a) { return a - kB < kN * 4 && !(a & 3) ? own[(a - kB) / 4] : nullptr; }
static void One(Cpu &c, uint32_t v) {
    uint32_t *r = c.r; const uint32_t op = v >> 26, s = r[v >> 21 & 31], t = r[v >> 16 & 31], rt = v >> 16 & 31, rd = v >> 11 & 31, sh = v >> 6 & 31, im = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v))), ui = v & 0xFFFF, ad = s + im; const int32_t ss = static_cast<int32_t>(s), st = static_cast<int32_t>(t);
    switch (op) {
    case 0: switch (v & 63) {
        case 0: r[rd] = t << sh; break; case 2: r[rd] = t >> sh; break; case 3: r[rd] = static_cast<uint32_t>(st >> sh); break; case 4: r[rd] = t << (s & 31); break; case 6: r[rd] = t >> (s & 31); break; case 7: r[rd] = static_cast<uint32_t>(st >> (s & 31)); break;
        case 16: r[rd] = c.hi; break; case 17: c.hi = s; break; case 18: r[rd] = c.lo; break; case 19: c.lo = s; break;
        case 24: { const int64_t p = static_cast<int64_t>(ss) * st; c.lo = static_cast<uint32_t>(p), c.hi = static_cast<uint32_t>(p >> 32); break; } case 25: { const uint64_t p = static_cast<uint64_t>(s) * t; c.lo = static_cast<uint32_t>(p), c.hi = static_cast<uint32_t>(p >> 32); break; }
        case 26: Div(c, s, t); break; case 27: DivU(c, s, t); break;
        case 32: case 33: r[rd] = s + t; break; case 34: case 35: r[rd] = s - t; break; case 36: r[rd] = s & t; break; case 37: r[rd] = s | t; break; case 38: r[rd] = s ^ t; break; case 39: r[rd] = ~(s | t); break; case 42: r[rd] = ss < st; break; case 43: r[rd] = s < t; break;
        default: printf("op %08X\n", v); abort(); } break;
    case 8: case 9: r[rt] = ad; break; case 10: r[rt] = ss < static_cast<int32_t>(im); break; case 11: r[rt] = s < im; break; case 12: r[rt] = s & ui; break; case 13: r[rt] = s | ui; break; case 14: r[rt] = s ^ ui; break; case 15: r[rt] = ui << 16; break;
    case 16: if ((v >> 21 & 31) == 0) r[rt] = c.cop0[rd]; else if ((v >> 21 & 31) == 4) SetCop0(c, static_cast<int>(rd), t); else Rfe(c); break;
    case 18: if (v >> 25 & 1) Gte(c, v); else { const uint32_t k = v >> 21 & 31; if (k == 0 || k == 2) r[rt] = GteRead(c, static_cast<int>(rd + (k == 2 ? 32 : 0))); else GteWrite(c, static_cast<int>(rd + (k == 6 ? 32 : 0)), t); } break;
    case 32: { const uint32_t x = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(R8(c, ad)))); r[rt] = x; break; } case 33: { const uint32_t x = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(R16(c, ad)))); r[rt] = x; break; }
    case 34: r[rt] = LoadLeft(c, ad, t); break; case 35: r[rt] = R32(c, ad); break; case 36: r[rt] = R8(c, ad); break; case 37: r[rt] = R16(c, ad); break; case 38: r[rt] = LoadRight(c, ad, t); break;
    case 40: W8(c, ad, t); break; case 41: W16(c, ad, t); break; case 42: StoreLeft(c, ad, t); break; case 43: W32(c, ad, t); break; case 46: StoreRight(c, ad, t); break;
    case 50: GteWrite(c, static_cast<int>(rt), R32(c, ad)); break; case 58: W32(c, ad, GteRead(c, static_cast<int>(rt))); break;
    default: printf("op %08X\n", v); abort();
    }
    r[0] = 0;
}
void Interpret(Cpu &c) {
    struct Back { uint32_t to; NativeFn f; }; Back st[64]; int d = 0; NativeFn f = Own(c.pc); uint32_t pc = c.pc; uint64_t n = 0;
    for (bool first = true;; first = false) {
        if (Own(pc) || first) { c.cycles += n * 2; n = 0; const uint8_t m = mark[(pc - kB) / 4]; if (m && (c.cycles >= c.budget || (m == 'W' && Waits(c, pc)))) { c.pc = pc; return; } }
        const uint32_t v = M32(c, pc), op = v >> 26, s = c.r[v >> 21 & 31], t = c.r[v >> 16 & 31], fn = v & 63;
        bool branch = false, go = true, call = false, leave = false; uint32_t to = 0;
        if (op == 1) { const int32_t x = static_cast<int32_t>(s); branch = true, go = (v >> 16 & 1) ? x >= 0 : x < 0, call = v >> 20 & 1; }
        else if (op >= 4 && op < 8) { const int32_t x = static_cast<int32_t>(s); branch = true, go = op == 4 ? s == t : op == 5 ? s != t : op == 6 ? x <= 0 : x > 0; }
        else if (op == 2 || op == 3) branch = true, call = op == 3, to = (pc & 0xF0000000) | (v & 0x3FFFFFF) << 2;
        else if (op == 0 && (fn == 8 || fn == 9)) branch = true, call = fn == 9, to = s, leave = fn == 8 && (v >> 21 & 31) == 31;
        else if (op == 0 && (fn == 12 || fn == 13)) { c.cycles += (n + 1) * 2, c.pc = pc; if (fn == 12) Syscall(c); else Break(c); return; }
        if (!branch) { One(c, v); n++, pc += 4; if (op == 16) { c.cycles += n * 2, c.pc = pc; return; } continue; }
        if (op == 1 || (op >= 4 && op < 8)) to = pc + 4 + (static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v))) << 2);
        const uint32_t ret = pc + 8; if (call) c.r[op == 0 ? v >> 11 & 31 : 31] = ret;
        One(c, M32(c, pc + 4)); n += 2; c.cycles += n * 2, n = 0;
        if (!go) to = ret, call = false;
        if (call) { c.pc = to; const NativeFn g = Own(to); if (!g || c.depth >= 48) return; c.depth++; st[d++] = {ret, f}; f = g; pc = to; continue; }
        if (!leave && Own(to) == f && f) { pc = to; continue; }
        c.pc = to; if (!d || st[d - 1].to != to) return; // (a return: to where it was called from, or all the way out)
        f = st[--d].f, c.depth--, pc = to;
    }
}
