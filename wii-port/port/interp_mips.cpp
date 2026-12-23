// SPDX-License-Identifier: GPL-3.0-only
// The R3000's instructions one at a time, stopping exactly where the translated code does: what the translation is checked against
#include "../runtime/step_mips.h"
#include <map>
#include <string>
#include <vector>
int OverlayAt(uint32_t pc); // (machine/psx.cpp: the piece loaded there, -1: the program)
static std::vector<std::map<uint32_t, uint8_t>> g_marks(1); // [0] the program's, then each piece's
void InterpretSetup(const char *marks) { FILE *f = fopen(marks, "r"); char l[80]; while (fgets(l, sizeof l, f)) { char k; unsigned a; int o = -1; if (sscanf(l, " %c %x %d", &k, &a, &o) < 2) continue; if (g_marks.size() < static_cast<size_t>(o + 2)) g_marks.resize(static_cast<size_t>(o + 2)); g_marks[static_cast<size_t>(o + 1)][a] = static_cast<uint8_t>(k); } fclose(f); }
static NativeFn Own(uint32_t a) { return Find(a); }
static uint8_t Mark(uint32_t pc) { const auto &m = g_marks[static_cast<size_t>(OverlayAt(pc) + 1)]; const auto i = m.find(pc); return i == m.end() ? 0 : i->second; }
void Interpret(Cpu &c) {
    struct Back { uint32_t to; NativeFn f; }; Back st[64]; int d = 0; NativeFn f = Own(c.pc); uint32_t pc = c.pc; uint64_t n = 0;
    for (bool first = true;; first = false) {
        if (Own(pc) || first) { c.cycles += n * 2; n = 0; const uint8_t m = Mark(pc); if (m && (c.cycles >= c.budget || (m == 'W' && Waits(c, pc)))) { c.pc = pc; return; } }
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
