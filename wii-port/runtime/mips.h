// SPDX-License-Identifier: GPL-3.0-only
// What the translated R3000 code (tools/recomp_mips.py) is written in terms of
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

struct Cpu {
    uint32_t r[32] = {}, hi = 0, lo = 0, pc = 0;
    uint32_t cop0[16] = {};       // 12 SR, 13 CAUSE, 14 EPC
    uint64_t cycles = 0, budget = 0; // the code stops at the first loop or routine that begins at or after budget
    unsigned depth = 0;           // of routines on the host's stack
    uint8_t *ram = nullptr;       // 2 MB, little-endian as the game has it
    uint8_t *pad = nullptr;       // the scratch pad, 1 KB
};
using NativeFn = void (*)(Cpu &);
struct NativeEntry { uint32_t address; NativeFn fn; };
extern const NativeEntry kEntries[];
extern const uint32_t kEntryCount, kCode[2]; // (where the program's own code can be)
// A piece of code the game loads from the disc while it runs, over others: known by its first word, sure when all its code is there
struct NativeOverlay { int number; uint32_t base, size, first, sum; const NativeEntry *entries; uint32_t count; const uint32_t *code; uint32_t runs; };
extern const NativeOverlay kOverlays[];
extern const uint32_t kOverlayCount;
[[noreturn]] void NotHere(Cpu &c, uint32_t routine);
bool Waits(Cpu &c, uint32_t address);
void Syscall(Cpu &c), Break(Cpu &c), Rfe(Cpu &c), SetCop0(Cpu &c, int n, uint32_t v);
void Gte(Cpu &c, uint32_t op), GteWrite(Cpu &c, int n, uint32_t v);
uint32_t GteRead(Cpu &c, int n);
uint32_t I8(Cpu &c, uint32_t a), I16(Cpu &c, uint32_t a), I32(Cpu &c, uint32_t a);
void O8(Cpu &c, uint32_t a, uint32_t v), O16(Cpu &c, uint32_t a, uint32_t v), O32(Cpu &c, uint32_t a, uint32_t v);

#if defined(__BIG_ENDIAN__) || (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
inline uint32_t L16(const uint8_t *p) { uint16_t v; std::memcpy(&v, p, 2); return __builtin_bswap16(v); }
inline uint32_t L32(const uint8_t *p) { uint32_t v; std::memcpy(&v, p, 4); return __builtin_bswap32(v); }
inline void P16(uint8_t *p, uint32_t v) { const uint16_t x = __builtin_bswap16(static_cast<uint16_t>(v)); std::memcpy(p, &x, 2); }
inline void P32(uint8_t *p, uint32_t v) { const uint32_t x = __builtin_bswap32(v); std::memcpy(p, &x, 4); }
#else
inline uint32_t L16(const uint8_t *p) { uint16_t v; std::memcpy(&v, p, 2); return v; }
inline uint32_t L32(const uint8_t *p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
inline void P16(uint8_t *p, uint32_t v) { const uint16_t x = static_cast<uint16_t>(v); std::memcpy(p, &x, 2); }
inline void P32(uint8_t *p, uint32_t v) { std::memcpy(p, &v, 4); }
#endif
// where an address is: the work RAM at 0, 80000000 and A0000000 (four times over), the scratch pad, or a chip
inline uint8_t *At(Cpu &c, uint32_t a) {
    a &= 0x1FFFFFFF;
    if (a < 0x800000) return c.ram + (a & 0x1FFFFF);
    if (a - 0x1F800000 < 0x400) return c.pad + (a & 0x3FF);
    return nullptr;
}
#define ACCESS(n, T) \
    inline uint32_t R##n(Cpu &c, uint32_t a) { const uint8_t *p = At(c, a); return p ? T(p) : I##n(c, a); } \
    inline uint32_t M##n(Cpu &c, uint32_t a) { return T(c.ram + (a & 0x1FFFFF)); } \
    inline uint32_t S##n(Cpu &c, uint32_t a) { return T(c.pad + (a & 0x3FF)); }
inline uint32_t L8(const uint8_t *p) { return *p; }
inline void P8(uint8_t *p, uint32_t v) { *p = static_cast<uint8_t>(v); }
ACCESS(8, L8) ACCESS(16, L16) ACCESS(32, L32)
#undef ACCESS
#define ACCESS(n) \
    inline void W##n(Cpu &c, uint32_t a, uint32_t v) { if (uint8_t *p = At(c, a)) P##n(p, v); else O##n(c, a, v); } \
    inline void N##n(Cpu &c, uint32_t a, uint32_t v) { P##n(c.ram + (a & 0x1FFFFF), v); } \
    inline void T##n(Cpu &c, uint32_t a, uint32_t v) { P##n(c.pad + (a & 0x3FF), v); }
ACCESS(8) ACCESS(16) ACCESS(32)
#undef ACCESS
inline uint32_t LoadLeft(Cpu &c, uint32_t a, uint32_t v) { const uint32_t w = R32(c, a & ~3u), s = (a & 3) * 8; return s == 24 ? w : (v & (0x00FFFFFFu >> s)) | w << (24 - s); }
inline uint32_t LoadRight(Cpu &c, uint32_t a, uint32_t v) { const uint32_t w = R32(c, a & ~3u), s = (a & 3) * 8; return s ? (v & (0xFFFFFF00u << (24 - s))) | w >> s : w; }
inline void StoreLeft(Cpu &c, uint32_t a, uint32_t v) { const uint32_t w = R32(c, a & ~3u), s = (a & 3) * 8; W32(c, a & ~3u, s == 24 ? v : (w & (0xFFFFFF00u << s)) | v >> (24 - s)); }
inline void StoreRight(Cpu &c, uint32_t a, uint32_t v) { const uint32_t w = R32(c, a & ~3u), s = (a & 3) * 8; W32(c, a & ~3u, s ? (w & (0xFFFFFFu >> (24 - s))) | v << s : v); }
inline void Div(Cpu &c, uint32_t a, uint32_t b) {
    if (!b) c.lo = static_cast<int32_t>(a) >= 0 ? ~0u : 1, c.hi = a;
    else if (a == 0x80000000u && b == ~0u) c.lo = a, c.hi = 0;
    else c.lo = static_cast<uint32_t>(static_cast<int32_t>(a) / static_cast<int32_t>(b)), c.hi = static_cast<uint32_t>(static_cast<int32_t>(a) % static_cast<int32_t>(b));
}
inline void DivU(Cpu &c, uint32_t a, uint32_t b) { if (!b) c.lo = ~0u, c.hi = a; else c.lo = a / b, c.hi = a % b; }

NativeFn Find(uint32_t pc);
#define BLOCK(a) if (c.cycles >= c.budget) { c.pc = a; return; }
#define WAIT(a) if (c.cycles >= c.budget || Waits(c, a)) { c.pc = a; return; }
// a call: on the host's stack too while that is not deep. What comes back somewhere else goes all the way out
#define CALL(to, back, fn) { c.pc = to; if (c.depth >= 48) return; c.depth++; fn(c); if (c.pc != back) return; c.depth--; }
#define CALLR(to, back) { c.pc = to; const NativeFn f = Find(to); if (!f || c.depth >= 48) return; c.depth++; f(c); if (c.pc != back) return; c.depth--; }
