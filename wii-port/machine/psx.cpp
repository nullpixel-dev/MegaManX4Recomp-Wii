// SPDX-License-Identifier: GPL-3.0-only
// The board: memory, interrupts, timers, DMA, the CD drive, the controllers, and the BIOS's stand-in
#include "psx.h"
#include "../runtime/step_mips.h"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

static Psx *g_psx;
void (*g_instead)(Cpu &); // (a check's: the same code another way)
constexpr uint32_t kBack = 0x80000040; // (where a routine called from here returns to)
// Where a routine is: the program's own by its address, and those of the pieces loaded over one another where they are now
static std::vector<NativeFn> g_code, g_late; static uint32_t g_lateLo, g_lateHi; static std::vector<int8_t> g_piece;
static uint32_t g_wait[4]; static int g_waits; static bool g_loaded; // (places something was loaded to that has not been looked at)
static uint32_t Sum(const NativeOverlay &o, const uint8_t *ram) { uint32_t h = 0x811C9DC5; for (uint32_t r = 0; r < o.runs; r++) for (uint32_t a = o.code[2 * r]; a < o.code[2 * r + 1]; a += 4) h = (h ^ L32(ram + (a & 0x1FFFFF))) * 0x01000193; return h; }
static void Loaded(uint32_t a, uint32_t bytes) { // written from the disc
    a |= 0x80000000u; if (!kOverlayCount || a >= g_lateHi || a + bytes <= g_lateLo) return;
    for (uint32_t p = std::max(a, g_lateLo) & ~3u; p < std::min(a + bytes, g_lateHi); p += 4) g_late[(p - g_lateLo) / 4] = nullptr;
    for (uint32_t i = 0; i < kOverlayCount; i++) { const uint32_t b = kOverlays[i].base; if (b < a || b >= a + bytes) continue; bool in = false; for (int k = 0; k < g_waits; k++) in |= g_wait[k] == b; if (!in && g_waits < 4) g_wait[g_waits++] = b; }
    g_loaded = g_waits != 0;
}
static void Look() {
    g_loaded = false;
    for (int k = 0; k < g_waits; k++) {
        const uint32_t first = L32(g_psx->ram + (g_wait[k] & 0x1FFFFF)); const NativeOverlay *o = nullptr;
        for (uint32_t i = 0; i < kOverlayCount; i++) if (kOverlays[i].base == g_wait[k] && kOverlays[i].first == first) o = &kOverlays[i];
        if (!o || Sum(*o, g_psx->ram) != o->sum) continue; // (not all of it yet)
        for (uint32_t p = o->base; p < o->base + o->size; p += 4) g_late[(p - g_lateLo) / 4] = nullptr, g_piece[(p - g_lateLo) / 4] = static_cast<int8_t>(o->number);
        for (uint32_t i = 0; i < o->count; i++) g_late[(o->entries[i].address - g_lateLo) / 4] = o->entries[i].fn;
        g_psx->Say("piece %d of the program in at %08X", o->number, o->base); g_psx->pieces++;
        g_wait[k--] = g_wait[--g_waits];
    }
}
int OverlayAt(uint32_t pc) { return pc - g_lateLo < g_lateHi - g_lateLo ? g_piece[(pc - g_lateLo) / 4] : -1; }
NativeFn Find(uint32_t pc) {
    if (pc & 3) return nullptr;
    if (pc - kCode[0] < kCode[1] - kCode[0]) return g_code[(pc - kCode[0]) / 4];
    if (pc - g_lateLo < g_lateHi - g_lateLo) { if (g_loaded) Look(); return g_late[(pc - g_lateLo) / 4]; }
    return nullptr;
}
// Code that was not found when the rest was translated: an instruction at a time, to a place that was. Kept in the log
static void Walk(Cpu &c) {
    for (int n = 0; n < 4000 && c.cycles < c.budget; n++) {
        if (n && Find(c.pc)) return;
        const uint32_t v = M32(c, c.pc), op = v >> 26, s = c.r[v >> 21 & 31], t = c.r[v >> 16 & 31], fn = v & 63; const int32_t x = static_cast<int32_t>(s);
        c.cycles += 2;
        bool go = false, link = false; uint32_t to = c.pc + 4 + (static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v))) << 2);
        if (op == 1) go = v >> 16 & 1 ? x >= 0 : x < 0, link = v >> 20 & 1;
        else if (op >= 4 && op < 8) go = op == 4 ? s == t : op == 5 ? s != t : op == 6 ? x <= 0 : x > 0;
        else if (op == 2 || op == 3) go = true, link = op == 3, to = (c.pc & 0xF0000000) | (v & 0x3FFFFFF) << 2;
        else if (!op && (fn == 8 || fn == 9)) go = true, link = fn == 9, to = s;
        else if (!op && fn == 12) { Syscall(c); return; }
        else if (!op && fn == 13) { Break(c); return; }
        else { One(c, v); c.pc += 4; if (op == 16) return; continue; }
        if (link) c.r[op ? 31 : v >> 11 & 31] = c.pc + 8;
        One(c, M32(c, c.pc + 4)); c.cycles += 2; c.pc = go ? to : c.pc + 8;
        if (go && c.pc == kBack) return;
        const uint32_t p = c.pc & 0x1FFFFFFF; if (p < 0x10000 || p >= 0x200000) return;
    }
}
void NotHere(Cpu &c, uint32_t f) { std::fprintf(stderr, "routine %08X entered at %08X, where it has no block\n", static_cast<unsigned>(f), static_cast<unsigned>(c.pc)); std::abort(); }
uint32_t I8(Cpu &, uint32_t a) { return g_psx->In(a, 1) & 0xFF; }
uint32_t I16(Cpu &, uint32_t a) { return g_psx->In(a, 2) & 0xFFFF; }
uint32_t I32(Cpu &, uint32_t a) { return g_psx->In(a, 4); }
void O8(Cpu &, uint32_t a, uint32_t v) { g_psx->Out(a, v & 0xFF, 1); }
void O16(Cpu &, uint32_t a, uint32_t v) { g_psx->Out(a, v & 0xFFFF, 2); }
void O32(Cpu &, uint32_t a, uint32_t v) { g_psx->Out(a, v, 4); }
bool Waits(Cpu &, uint32_t a) { return g_psx->Wait(a); }
void Syscall(Cpu &) { g_psx->Sys(); }
void Break(Cpu &c) { g_psx->stopped = true; g_psx->why = "a break at " + std::to_string(c.pc); c.budget = 0; }
void Rfe(Cpu &) { g_psx->Rfe(); }
void SetCop0(Cpu &c, int n, uint32_t v) { c.cop0[n] = v; if (n == 12) c.budget = 0; }
void Gte(Cpu &, uint32_t) {}
void GteWrite(Cpu &, int, uint32_t) {}
uint32_t GteRead(Cpu &, int) { return 0; }

void Psx::Say(const char *f, ...) { if (!log) return; char b[300]; va_list v; va_start(v, f); vsnprintf(b, sizeof b, f, v); va_end(v); log(b); }
void Psx::Unknown(const char *what, uint32_t a, uint32_t v) { if (m_told++ < 60) Say("%s %08X %08X (pc %08X)", what, a, v, cpu.pc); }

bool Psx::Boot(std::string *problem) {
    g_psx = this;
    g_code.assign((kCode[1] - kCode[0]) / 4, nullptr);
    for (uint32_t i = 0; i < kEntryCount; i++) g_code[(kEntries[i].address - kCode[0]) / 4] = kEntries[i].fn;
    g_lateLo = kOverlayCount ? ~0u : 0, g_lateHi = 0;
    for (uint32_t i = 0; i < kOverlayCount; i++) g_lateLo = std::min(g_lateLo, kOverlays[i].base), g_lateHi = std::max(g_lateHi, kOverlays[i].base + ((kOverlays[i].size + 3) & ~3u));
    g_late.assign((g_lateHi - g_lateLo) / 4, nullptr), g_piece.assign((g_lateHi - g_lateLo) / 4, -1), g_waits = 0;
    std::memset(ram, 0, sizeof ram), std::memset(pad, 0, sizeof pad), std::memset(vram, 0, 1024 * 512 * 2);
    cpu.ram = ram, cpu.pad = pad;
    // the program: found by the disc's own directory
    auto sector = [&](uint32_t l, uint8_t *to) { uint8_t raw[2352]; if (!m_disc.Read(l, raw)) return false; std::memcpy(to, raw + 24, 2048); return true; };
    uint8_t s[2048];
    if (!sector(16, s) || std::memcmp(s + 1, "CD001", 5)) { *problem = "not a PlayStation disc"; return false; }
    uint32_t lba = L32(s + 158), at = 0, size = 0;
    if (!sector(lba, s)) return false;
    for (uint32_t o = 0; o < 2048 && s[o]; o += s[o]) if (s[o + 32] >= 11 && !std::memcmp(s + o + 33, m_game.program, 11)) at = L32(s + o + 2), size = L32(s + o + 10);
    if (!at) { *problem = std::string("not ") + m_game.disc; return false; }
    sector(at, s);
    const uint32_t entry = L32(s + 16), to = L32(s + 24) & 0x1FFFFF;
    if (std::memcmp(s, "PS-X EXE", 8) || !Find(entry) || to + size > 0x200000) { *problem = "the program on the disc is another"; return false; }
    for (uint32_t i = 1; i * 2048 < size; i++) if (!sector(at + i, ram + to + (i - 1) * 2048)) { *problem = "the program could not be read"; return false; }
    cpu.pc = entry;
    cpu.r[29] = cpu.r[30] = 0x801FFF00;
    cpu.r[4] = 1;
    cpu.cop0[12] = 0x40000000 | 0x401;
    m_th[0].used = true;
    for (auto &e : m_at) e = ~0ull;
    Plan(kVblank, uint64_t{kLine} * 240);
    if (std::memcmp(card, "MC", 2)) FormatCard();
    // the tables GetB0Table and GetC0Table give: to somewhere harmless
    for (uint32_t i = 0; i < 0x180; i++) P32(ram + 0x8000 + i * 4, 0x80009000);
    P32(ram + 0x150, 0x8000B000), P32(ram + 0x154, 0x50), P32(ram + 0xB000, 0x8000B080), std::memcpy(ram + 0xB080, "bu", 3); // (its list of devices: the memory card, which the library looks for)
    P32(ram + 0x100, 0x8000A000), P32(ram + 0x108, 0x8000A100), P32(ram + 0x110, 0x8000A200), P32(ram + 0xA100, 0x8000A100);
    return true;
}
std::string Psx::State() { char b[300]; snprintf(b, sizeof b, "frame %llu pc %08X ra %08X sp %08X sr %08X istat %03X mask %03X thread %d cd %02X read %d lba %u disp %d,%d %dx%d on %d", static_cast<unsigned long long>(frames), cpu.pc, cpu.r[31], cpu.r[29], cpu.cop0[12], m_istat, m_imask, m_cur, cd.stat, cd.reading, cd.pos, dispX, dispY, dispW, dispH, dispOn); return b; }

// ---- running ----
void Psx::RunUntil(uint64_t t) {
    while (cpu.cycles < t && !stopped) {
        int e = 0; for (int i = 1; i < kEvents; i++) if (m_at[i] < m_at[e]) e = i;
        if (m_at[e] <= cpu.cycles) { m_at[e] = ~0ull; Happen(e); continue; }
        if (Pending() && !m_inEx) Exception();
        cpu.budget = std::min(t, m_at[e]);
        const uint32_t p = cpu.pc & 0x1FFFFFFF;
        if (const NativeFn f = Find(cpu.pc)) { cpu.depth = 0; hops++; if (g_instead) g_instead(cpu); else f(cpu); }
        else if (p == 0xA0 || p == 0xB0 || p == 0xC0) Bios(static_cast<char>('A' + ((p >> 4) - 10)), cpu.r[9] & 0xFF);
        else if (cpu.pc == kBack) return;
        else if (p - 0x9000 < 0x1000) cpu.pc = cpu.r[31]; // (two routines inside the BIOS the library looks up for itself: the pads' reading on and off)
        else if (p >= 0x10000 && p < 0x200000 && !(p & 3)) { if (walked++ < 200) Say("not translated: %08X (from %08X)", cpu.pc, cpu.r[31]); Walk(cpu); }
        else { stopped = true; char b[80]; snprintf(b, sizeof b, "no code at %08X (from %08X)", cpu.pc, cpu.r[31]); why = b; }
    }
}
void Psx::Frame() {
    out.clear();
    const uint64_t f = shown;
    while (shown == f && !stopped) RunUntil(cpu.cycles + kLine * 16);
}
void Psx::Happen(int e) {
    switch (e) {
    case kVblank:
        Plan(kVblank, uint64_t{kLine} * kLines);
        Sound(Now());
        m_field = !m_field;
        if (blank) blank(*this);
        Irq(0);
        Plan(kShow, kLine * 22);
        frames++, m_blankAt = Now(), m_flipped = false;
        break;
    case kShow: // (the game loads something first now and then, and is late to say: waited for, half a picture at most. A movie changes its picture when it will)
        if (!m_flipped && !(m_dispmode & 16) && Now() - m_blankAt < uint64_t{kLine} * 150) { Plan(kShow, kLine * 2); break; }
        shown++; Show(); break;
    case kCd: CdDeliver(); break;
    case kCdRead: CdSector(); break;
    case kTimer0: case kTimer1: case kTimer2: { const int i = e - kTimer0; if (m_t[i].mode & 0x30) { if (!m_t[i].fired || (m_t[i].mode & 0x40)) Irq(4 + i), Deliver(0xF2000000 + static_cast<uint32_t>(i), 2); m_t[i].fired = true; } TimerPlan(i); break; }
    case kMdec: MdecPump(); break;
    case kSio: SioNow(); break;
    case kCardEv: Deliver(0xF4000001, m_cardSaid); Deliver(0xF0000011, m_cardSaid); m_cardSaid = 4; break; // (no card in the second slot: nothing answers)
    default: break;
    }
}
// The code is at a place where it waits for the blank: on to whatever happens next
bool Psx::Wait(uint32_t) { if ((m_waited = !m_waited) == false) return false; skipped++; if (cpu.budget > cpu.cycles) idle += cpu.budget - cpu.cycles; cpu.cycles = std::max(cpu.cycles, cpu.budget); return true; }
void Psx::Rfe() { uint32_t &s = cpu.cop0[12]; s = (s & ~0xFu) | (s >> 2 & 0xF); cpu.budget = 0; }
void Psx::Sys() { // EnterCriticalSection, ExitCriticalSection
    uint32_t &s = cpu.cop0[12];
    if (cpu.r[4] == 1) cpu.r[2] = (s & 0x401) == 0x401, s &= ~0x401u;
    else if (cpu.r[4] == 2) s |= 0x401;
    cpu.pc += 4;
}

// ---- interrupts, as the BIOS deals with them ----
void Psx::Save(Thread &t) { std::memcpy(t.r, cpu.r, sizeof t.r), t.hi = cpu.hi, t.lo = cpu.lo, t.pc = cpu.pc, t.sr = cpu.cop0[12]; }
void Psx::Load(const Thread &t) { std::memcpy(cpu.r, t.r, sizeof t.r), cpu.hi = t.hi, cpu.lo = t.lo, cpu.pc = t.pc, cpu.cop0[12] = t.sr; }
uint32_t Psx::Guest(uint32_t pc, uint32_t a0, uint32_t a1) { // a routine of the game's, to its end, in the exception's own time
    cpu.pc = pc, cpu.r[4] = a0, cpu.r[5] = a1, cpu.r[31] = kBack;
    const uint64_t limit = cpu.cycles + 20000000;
    while (cpu.pc != kBack && !stopped) {
        cpu.budget = ~0ull;
        const uint32_t p = cpu.pc & 0x1FFFFFFF;
        if (const NativeFn f = Find(cpu.pc)) { cpu.depth = 0; if (g_instead) g_instead(cpu); else f(cpu); }
        else if (p == 0xA0 || p == 0xB0 || p == 0xC0) Bios(static_cast<char>('A' + ((p >> 4) - 10)), cpu.r[9] & 0xFF);
        else if (p - 0x9000 < 0x1000) cpu.pc = cpu.r[31];
        else if (p >= 0x10000 && p < 0x200000 && !(p & 3)) { if (walked++ < 200) Say("not translated: %08X (from %08X)", cpu.pc, cpu.r[31]); Walk(cpu); }
        else { stopped = true; why = "an interrupt's routine went astray"; }
        if (cpu.cycles > limit) stopped = true, why = "an interrupt's routine did not end";
    }
    return cpu.r[2];
}
void Psx::Exception() {
    Save(m_th[m_cur]);
    m_inEx = true;
    cpu.cop0[13] = 0x400;
    cpu.cop0[12] = (cpu.cop0[12] & ~0x3Fu) | (cpu.cop0[12] << 2 & 0x3C);
    cpu.r[29] = cpu.r[30] = 0x8000DF00;
    const uint32_t now = m_istat & m_imask;
    if (now & 1) { // the blank: the controllers read, its event
        if (m_padOn) for (int p = 0; p < 2; p++) if (m_padBuf[p]) {
            uint8_t *b = At(cpu, m_padBuf[p]);
            b[0] = plugged[p] ? 0 : 0xFF;
            if (plugged[p]) b[1] = 0x41, b[2] = static_cast<uint8_t>(pads[p]), b[3] = static_cast<uint8_t>(pads[p] >> 8);
        }
        Deliver(0xF2000003, 2);
    }
    for (int q = 0; q < 4 && !stopped; q++) for (uint32_t s = m_chain[q]; s && !stopped;) {
        const uint32_t next = L32(At(cpu, s)), second = L32(At(cpu, s + 4)), first = L32(At(cpu, s + 8));
        const uint32_t v = first ? Guest(first) : 0;
        if (v && second) Guest(second, v);
        s = next;
    }
    if (m_hook) { // longjmp to the game's own
        uint8_t *b = At(cpu, m_hook);
        cpu.pc = L32(b), cpu.r[29] = L32(b + 4), cpu.r[30] = L32(b + 8);
        for (int i = 0; i < 8; i++) cpu.r[16 + i] = L32(b + 12 + 4 * i);
        cpu.r[28] = L32(b + 44), cpu.r[2] = 1;
    } else { if (m_clearVb) m_istat &= ~now; m_inEx = false; Load(m_th[m_cur]); }
}
void Psx::Deliver(uint32_t cls, uint32_t spec) {
    for (Event &e : m_ev) if (e.state == 2 && e.cls == cls && e.spec == spec) {
        if (e.mode == 0x1000 && e.func) { Thread t; Save(t); Guest(e.func); const uint32_t sr = t.sr; Load(t); cpu.cop0[12] = sr; }
        else e.state = 4;
    }
}
std::string Psx::Str(uint32_t a) { std::string s; for (int i = 0; i < 256; i++) { const char c = static_cast<char>(R8(cpu, a + static_cast<uint32_t>(i))); if (!c) break; s += c; } return s; }
void Psx::Bios(char table, uint32_t fn) {
    uint32_t *const r = cpu.r, a0 = r[4], a1 = r[5], a2 = r[6];
    uint32_t v = 0;
    cpu.cycles += 60;
    auto name = [&](const std::string &s) { return s.size() >= 5 && s[0] == 'b' && s[1] == 'u' && s[2] == '0' ? std::string(s.c_str() + 5) : std::string(); };
    const uint32_t key = static_cast<uint32_t>(table - 'A') << 8 | fn;
    switch (key) {
    case 0x013: { uint8_t *b = At(cpu, a0); P32(b, r[31]), P32(b + 4, r[29]), P32(b + 8, r[30]); for (int i = 0; i < 8; i++) P32(b + 12 + 4 * i, r[16 + i]); P32(b + 44, r[28]); break; } // setjmp
    case 0x019: { uint32_t i = 0; for (uint32_t c = 1; c; i++) c = R8(cpu, a1 + i), W8(cpu, a0 + i, c); v = a0; break; } // strcpy
    case 0x02A: for (uint32_t i = 0; i < a2; i++) W8(cpu, a0 + i, R8(cpu, a1 + i)); v = a0; break; // memcpy
    case 0x02B: for (uint32_t i = 0; i < a2; i++) W8(cpu, a0 + i, a1); v = a0; break; // memset
    case 0x017: case 0x018: { uint32_t n = fn == 0x18 ? a2 : ~0u; if (!a0 || !a1) { v = a0 == a1 ? 0 : a0 ? 1 : ~0u; break; } for (uint32_t i = 0; i < n; i++) { const uint32_t x = R8(cpu, a0 + i), y = R8(cpu, a1 + i); if (x != y) { v = x - y; break; } if (!x) break; } break; } // strcmp, strncmp
    case 0x015: { uint32_t i = 0, k = 0; while (R8(cpu, a0 + i)) i++; for (uint32_t c = 1; c; k++) c = R8(cpu, a1 + k), W8(cpu, a0 + i + k, c); v = a0; break; } // strcat
    case 0x01A: { uint32_t c = 1; for (uint32_t i = 0; i < a2; i++) { if (c) c = R8(cpu, a1 + i); W8(cpu, a0 + i, c); } v = a0; break; } // strncpy
    case 0x01B: while (R8(cpu, a0 + v)) v++; break; // strlen
    case 0x028: for (uint32_t i = 0; i < a1; i++) W8(cpu, a0 + i, 0); v = a0; break; // bzero
    case 0x02D: for (uint32_t i = 0; i < a2 && !v; i++) v = R8(cpu, a0 + i) - R8(cpu, a1 + i); break; // memcmp
    case 0x02F: m_rand = m_rand * 0x41C64E6D + 0x3039, v = m_rand >> 16 & 0x7FFF; break; // rand
    case 0x030: m_rand = a0; break; // srand
    case 0x039: case 0x044: case 0x070: case 0x072: break; // InitHeap, FlushCache, _bu_init, CdRemove
    case 0x03F: { std::string s = Str(a0); while (!s.empty() && s.back() == '\n') s.pop_back(); Say("the game says: %s (%08X %08X %08X)", s.c_str(), a1, a2, r[7]); break; }
    case 0x049: Gp0(a0); break;
    case 0x0AB: case 0x0AC: m_cardSaid = a0 & 0x10 ? 0x100 : 4; Plan(kCardEv, kLine * 40); v = 1; break; // _card_info, _card_load
    case 0x107: Deliver(a0, a1); break;
    case 0x108: { v = ~0u; for (uint32_t i = 0; i < 32; i++) if (!m_ev[i].state) { m_ev[i] = {a0, a1, a2, r[7], 1}; v = 0xF1000000 | i; break; } break; }
    case 0x109: m_ev[a0 & 31].state = 0; v = 1; break;
    case 0x10A: case 0x10B: { Event &e = m_ev[a0 & 31]; v = e.state == 4; if (v) e.state = 2; if (fn == 10 && !v) { cpu.cycles = std::max(cpu.cycles, cpu.budget); if (e.state == 2) return; } break; } // WaitEvent (come to again until it happens), TestEvent
    case 0x10C: if (m_ev[a0 & 31].state) m_ev[a0 & 31].state = 2; v = 1; break;
    case 0x10D: if (m_ev[a0 & 31].state) m_ev[a0 & 31].state = 1; v = 1; break;
    case 0x10E: { v = ~0u; for (uint32_t i = 1; i < 8; i++) if (!m_th[i].used) { Thread &t = m_th[i]; t = {}; t.used = true, t.pc = a0, t.r[29] = t.r[30] = a1, t.r[28] = a2, t.sr = cpu.cop0[12]; v = 0xFF000000 | i; break; } break; } // OpenTh
    case 0x10F: m_th[a0 & 7].used = false; v = 1; break;
    case 0x110: { r[2] = 1; cpu.pc = r[31]; const uint32_t to = a0 & 7; if (static_cast<int>(to) != m_cur && m_th[to].used) { const uint32_t sr = cpu.cop0[12]; Save(m_th[m_cur]); m_cur = static_cast<int>(to); if (!m_inEx) { Load(m_th[to]); cpu.cop0[12] = sr; } } return; } // ChangeTh
    case 0x112: case 0x115: m_padBuf[0] = a0, m_padBuf[1] = fn == 0x12 ? a2 : 0; m_padLen[0] = a1, m_padLen[1] = r[7]; if (fn == 0x15) Say("PAD_init"); v = 1; break;
    case 0x113: m_padOn = true; v = 1; break;
    case 0x114: m_padOn = false; break;
    case 0x117: m_inEx = false; Load(m_th[m_cur]); cpu.budget = 0; return; // ReturnFromException
    case 0x118: m_hook = 0; break;
    case 0x119: m_hook = a0; break;
    case 0x132: { // open
        const std::string n = name(Str(a0)); v = ~0u;
        int at = n.empty() ? -1 : CardFind(n.c_str());
        if (at < 0 && !n.empty() && (a1 & 0x200)) { // create: a run of free blocks
            const int want = static_cast<int>(a1 >> 16); std::vector<int> got;
            for (int i = 1; i < 16 && static_cast<int>(got.size()) < want; i++) if ((this->card[i * 128] & 0xF0) == 0xA0) got.push_back(i);
            if (static_cast<int>(got.size()) == want && want) {
                for (int i = 0; i < want; i++) { uint8_t *e = this->card + got[static_cast<size_t>(i)] * 128; std::memset(e, 0, 128); e[0] = i == 0 ? 0x51 : i == want - 1 ? 0x53 : 0x52; if (!i) P32(e + 4, static_cast<uint32_t>(want) * 8192), std::strncpy(reinterpret_cast<char *>(e + 10), n.c_str(), 20); P16(e + 8, i == want - 1 ? 0xFFFF : static_cast<uint32_t>(got[static_cast<size_t>(i) + 1] - 1)); uint8_t x = 0; for (int k = 0; k < 127; k++) x ^= e[k]; e[127] = x; }
                at = got[0]; cardChanged = true;
            }
        }
        if (at > 0 && !((a1 & 0x200) && !(a1 >> 16))) for (uint32_t i = 2; i < 16; i++) if (!m_file[i].open) { m_file[i] = {true, at, 0, static_cast<int>(L32(this->card + at * 128 + 4)), (a1 & 0x8000) != 0, a1}; v = i; break; }
        Say("card open %s mode %X: %d", n.c_str(), a1, static_cast<int>(v));
        break;
    }
    case 0x133: if (m_file[a0 & 15].open) { File &f = m_file[a0 & 15]; f.pos = static_cast<int>(a2 == 1 ? static_cast<uint32_t>(f.pos) + a1 : a1); v = static_cast<uint32_t>(f.pos); } break;
    case 0x134: case 0x135: { // read, write
        File &f = m_file[a0 & 15];
        if (a0 < 2 || !f.open) { v = ~0u; break; }
        int n = std::min(static_cast<int>(a2), f.size - f.pos);
        for (int i = 0; i < n; i++) { int b = f.block; for (int k = (f.pos + i) / 8192; k > 0; k--) b = static_cast<int>(L16(this->card + b * 128 + 8)) + 1; uint8_t *at = this->card + b * 8192 + (f.pos + i) % 8192; if (fn == 0x34) W8(cpu, a1 + static_cast<uint32_t>(i), *at); else *at = static_cast<uint8_t>(R8(cpu, a1 + static_cast<uint32_t>(i))); }
        f.pos += n; if (fn == 0x35) cardChanged = true;
        if (f.async) Plan(kCardEv, kLine * 60), v = 0; else v = static_cast<uint32_t>(n);
        break;
    }
    case 0x136: if (a0 < 16) m_file[a0].open = false; v = a0; break;
    case 0x13F: Say("the game says: %s", Str(a0).c_str()); break;
    case 0x141: if (Str(a0).compare(0, 3, "bu0")) break; FormatCard(); cardChanged = true; v = 1; break;
    case 0x142: m_pat = name(Str(a0)); m_dir = 0; r[4] = 0; [[fallthrough]];
    case 0x143: { // firstfile, nextfile
        const uint32_t to = fn == 0x42 ? a1 : a0;
        for (m_dir++; m_dir < 16; m_dir++) { const uint8_t *e = this->card + m_dir * 128; if (e[0] != 0x51) continue; bool ok = true; const std::string n(reinterpret_cast<const char *>(e + 10)); for (size_t i = 0; i < m_pat.size() && m_pat[i] != '*'; i++) if (m_pat[i] != '?' && (i >= n.size() || n[i] != m_pat[i])) ok = false; if (!ok) continue; for (uint32_t i = 0; i < 20; i++) W8(cpu, to + i, i < n.size() ? static_cast<uint8_t>(n[i]) : 0); W32(cpu, to + 20, 0x50), W32(cpu, to + 24, L32(e + 4)), W32(cpu, to + 32, static_cast<uint32_t>(m_dir)); v = to; break; }
        break;
    }
    case 0x145: { const int at = CardFind(name(Str(a0)).c_str()); if (at > 0) { for (int b = at;;) { uint8_t *e = this->card + b * 128; const uint32_t next = L16(e + 8); e[0] = static_cast<uint8_t>(0xA0 | (e[0] & 15)); uint8_t x = 0; for (int k = 0; k < 127; k++) x ^= e[k]; e[127] = x; if (next == 0xFFFF) break; b = static_cast<int>(next) + 1; } cardChanged = true, v = 1; } break; }
    case 0x14A: case 0x14B: case 0x14C: case 0x150: case 0x15B: v = 1; break;
    case 0x14E: { const uint32_t sector = a1; if (sector < 1024) for (uint32_t i = 0; i < 128; i++) this->card[sector * 128 + i] = static_cast<uint8_t>(R8(cpu, a2 + i)); cardChanged = true; Plan(kCardEv, kLine * 40); v = 1; break; }
    case 0x14F: { if (a1 < 1024) for (uint32_t i = 0; i < 128; i++) W8(cpu, a2 + i, this->card[a1 * 128 + i]); Plan(kCardEv, kLine * 40); v = 1; break; }
    case 0x156: v = 0x80008000; break;
    case 0x157: v = 0x80008200; break;
    case 0x202: P32(At(cpu, a1), m_chain[a0 & 3]); m_chain[a0 & 3] = a1; break;
    case 0x203: { uint32_t s = m_chain[a0 & 3]; if (s == a1) m_chain[a0 & 3] = L32(At(cpu, a1)); else for (; s; s = L32(At(cpu, s))) if (L32(At(cpu, s)) == a1) { P32(At(cpu, s), L32(At(cpu, a1))); break; } v = a1; break; }
    case 0x20A: if (a0 == 3) m_clearVb = a1; break;
    default: Unknown(table == 'A' ? "BIOS A0" : table == 'B' ? "BIOS B0" : "BIOS C0", fn, a0); break;
    }
    r[2] = v;
    cpu.pc = r[31];
}
void Psx::FormatCard() {
    std::memset(card, 0, sizeof card);
    card[0] = 'M', card[1] = 'C', card[127] = 0x0E;
    for (int i = 1; i < 16; i++) card[i * 128] = 0xA0, card[i * 128 + 8] = card[i * 128 + 9] = 0xFF, card[i * 128 + 127] = 0xA0;
    for (int i = 16; i < 36; i++) std::memset(card + i * 128, 0xFF, 4), card[i * 128 + 8] = card[i * 128 + 9] = 0xFF;
    std::memcpy(card + 63 * 128, card, 128);
}
int Psx::CardFind(const char *n) { for (int i = 1; i < 16; i++) if (card[i * 128] == 0x51 && !std::strncmp(reinterpret_cast<const char *>(card + i * 128 + 10), n, 20)) return i; return -1; }

// ---- the chips' registers ----
uint32_t Psx::In(uint32_t a, int size) {
    a &= 0x1FFFFFFF;
    cpu.cycles += 2;
    if (m_sioAt | m_ackAt) SioNow();
    switch (a & ~3u) {
    case 0x1F801040: if (!(a & 3)) { m_sioStat &= ~2; return m_sioData; } break;
    case 0x1F801044: return m_sioStat;
    case 0x1F801048: return (a & 2) ? m_sioCtrl : m_sioMode;
    case 0x1F80104C: return m_sioBaud;
    case 0x1F801070: return m_istat >> (a & 3) * 8;
    case 0x1F801074: return m_imask >> (a & 3) * 8;
    case 0x1F8010F0: return m_dpcr >> (a & 3) * 8;
    case 0x1F8010F4: return m_dicr >> (a & 3) * 8;
    case 0x1F801800: return CdIn(static_cast<int>(a & 3)) | (size > 1 ? CdIn(static_cast<int>(a & 3)) << 8 : 0);
    case 0x1F801810: return GpuRead();
    case 0x1F801814: return GpuStat();
    case 0x1F801820: { if (mdec.oat >= mdec.outq.size()) MdecRun(1); if (mdec.oat < mdec.outq.size()) return mdec.outq[mdec.oat++]; return 0; }
    case 0x1F801824: return (mdec.oat >= mdec.outq.size() && mdec.at >= mdec.w.size() * 2 ? 0x80000000u : 0) | (mdec.outOn ? 0x08000000u : 0) | (mdec.inOn ? 0x10000000u : 0) | (mdec.cmd >> 25 & 15) << 23 | 0x40000 | ((static_cast<uint32_t>(mdec.left) - 1) & 0xFFFF);
    default: break;
    }
    if (a - 0x1F801080 < 0x70) { const int ch = static_cast<int>(a >> 4 & 7); switch (a & 12) { case 0: return m_madr[ch]; case 4: return m_bcr[ch] >> (a & 2) * 8; case 8: return m_chcr[ch]; default: return 0; } }
    if (a - 0x1F801100 < 0x30) { const int i = static_cast<int>(a >> 4 & 3); switch (a & 12) { case 0: return TimerRead(i); case 4: { const uint32_t v = m_t[i].mode; m_t[i].mode &= ~0x1800u; return v; } default: return m_t[i].target; } }
    if (a - 0x1F801C00 < 0x400) { Sound(Now()); const uint32_t v = SpuIn(a & ~1u); return size == 4 ? v | SpuIn(a + 2) << 16 : a & 1 ? v >> 8 : v; }
    if (a - 0x1F801000 < 0x24 || a == 0x1F801060) return 0;
    if (a - 0x1FC00000 < 0x80000) return 0;
    Unknown("read", a, static_cast<uint32_t>(size));
    return 0;
}
void Psx::Out(uint32_t a, uint32_t v, int size) {
    a &= 0x1FFFFFFF;
    switch (a & ~3u) {
    case 0x1F801040: SioByte(static_cast<uint8_t>(v)); return;
    case 0x1F801048: if (a & 2) { m_sioCtrl = static_cast<uint16_t>(v); if (v & 0x10) m_sioStat &= ~0x208; if (v & 0x40) m_sioCtrl = 0, m_sioStat = 5, m_sioAt = m_ackAt = 0; if (!(v & 2)) m_sioState = 0; } else { m_sioMode = static_cast<uint16_t>(v); if (size == 4) Out(a + 2, v >> 16, 2); } return;
    case 0x1F80104C: m_sioBaud = static_cast<uint16_t>(v); return;
    case 0x1F801070: m_istat &= v; return;
    case 0x1F801074: m_imask = v & 0x7FF; if (Pending()) cpu.budget = 0; return;
    case 0x1F8010F0: m_dpcr = v; return;
    case 0x1F8010F4: { if (size < 4) { const uint32_t s = (a & 3) * 8, m = (size == 1 ? 0xFFu : 0xFFFFu) << s; v = (m_dicr & ~m & 0xFFFFFF) | (v << s & m); } m_dicr = (v & 0xFFFFFF) | (m_dicr & 0x7F000000 & ~(v & 0x7F000000)); if ((m_dicr & 0x8000) || ((m_dicr & 0x800000) && (m_dicr >> 16 & m_dicr >> 24 & 0x7F))) m_dicr |= 0x80000000u; return; }
    case 0x1F801800: CdOut(static_cast<int>(a & 3), static_cast<uint8_t>(v)); return;
    case 0x1F801810: Gp0(v); return;
    case 0x1F801814: Gp1(v); return;
    case 0x1F801820: MdecIn(v); return;
    case 0x1F801824: if (v & 0x80000000u) mdec.w.clear(), mdec.at = 0, mdec.outq.clear(), mdec.oat = 0, mdec.left = 0, mdec.cmd = 0; mdec.inOn = v & 0x40000000, mdec.outOn = v & 0x20000000; MdecPump(); return;
    default: break;
    }
    if (a - 0x1F801080 < 0x70) {
        const int ch = static_cast<int>(a >> 4 & 7);
        switch (a & 12) {
        case 0: m_madr[ch] = v & 0xFFFFFF; break;
        case 4: if (size == 2) m_bcr[ch] = a & 2 ? (m_bcr[ch] & 0xFFFF) | v << 16 : (m_bcr[ch] & 0xFFFF0000u) | v; else m_bcr[ch] = v; break;
        default: m_chcr[ch] = v; if ((v & 0x01000000) && (m_dpcr >> (ch * 4 + 3) & 1) && ((v >> 9 & 3) || (v & 0x10000000) || ch == 6)) Dma(ch); break;
        }
        return;
    }
    if (a - 0x1F801100 < 0x30) {
        const int i = static_cast<int>(a >> 4 & 3);
        switch (a & 12) {
        case 0: m_t[i].base = Now() - static_cast<uint64_t>(v & 0xFFFF) * Period(i); break;
        case 4: m_t[i].mode = (v & 0x3FF) | 0x400, m_t[i].base = Now(), m_t[i].fired = false; break;
        default: m_t[i].target = v & 0xFFFF; break;
        }
        TimerPlan(i);
        return;
    }
    if (a - 0x1F801C00 < 0x400) { Sound(Now()); SpuOut(a & ~1u, v & 0xFFFF); if (size == 4) SpuOut(a + 2, v >> 16); return; }
    if (a - 0x1F801000 < 0x24 || a == 0x1F801060 || a == 0x1FFE0130) return;
    Unknown("write", a, v);
}

// ---- the timers ----
uint32_t Psx::Period(int i) const { const uint32_t m = m_t[i].mode >> 8 & 3; if (i == 0) return m & 1 ? 5 : 1; if (i == 1) return m & 1 ? kLine : 1; return m & 2 ? 8 : 1; }
uint32_t Psx::TimerRead(int i) {
    auto &t = m_t[i]; const uint64_t n = (Now() - t.base) / Period(i);
    if ((t.mode & 8) && t.target) return static_cast<uint32_t>(n % (t.target + 1));
    return static_cast<uint32_t>(n & 0xFFFF);
}
void Psx::TimerPlan(int i) {
    auto &t = m_t[i]; m_at[kTimer0 + i] = ~0ull;
    if (!(t.mode & 0x30)) return;
    const uint64_t round = (t.mode & 8) && t.target ? t.target + 1 : 0x10000, goal = t.mode & 0x10 ? (t.target ? t.target : round) : round;
    const uint64_t n = (Now() - t.base) / Period(i); uint64_t next = n / round * round + goal; if (next <= n) next += round;
    m_at[kTimer0 + i] = t.base + next * Period(i);
    if (m_at[kTimer0 + i] < cpu.budget) cpu.budget = m_at[kTimer0 + i];
}

// ---- DMA: at once (its time given to the clock) ----
void Psx::DmaDone(int ch) {
    m_chcr[ch] &= ~0x11000000u;
    if (m_dicr >> (16 + ch) & 1) { m_dicr |= 1u << (24 + ch); if (m_dicr & 0x800000) { if (!(m_dicr & 0x80000000u)) Irq(3); m_dicr |= 0x80000000u; } }
}
void Psx::Dma(int ch) {
    uint32_t a = m_madr[ch] & 0x1FFFFC; const uint32_t c = m_chcr[ch]; const uint32_t bs = m_bcr[ch] & 0xFFFF, bn = m_bcr[ch] >> 16; const int step = c & 2 ? -4 : 4;
    uint32_t n = (c >> 9 & 3) == 1 ? bs * (bn ? bn : 0x10000) : bs ? bs : 0x10000;
    switch (ch) {
    case 0: for (; n; n--, a = (a + static_cast<uint32_t>(step)) & 0x1FFFFC) MdecIn(L32(ram + a)); DmaDone(0); return;
    case 1: Plan(kMdec, n * 28); return; // (done when that much picture is there)
    case 2:
        if ((c >> 9 & 3) == 2) { // a list of packets
            for (int guard = 0; guard < 200000; guard++) { const uint32_t h = L32(ram + (a & 0x1FFFFC)); for (uint32_t i = 1; i <= h >> 24; i++) Gp0(L32(ram + ((a + i * 4) & 0x1FFFFC))); cpu.cycles += 2 + (h >> 24); a = h & 0xFFFFFF; if (a & 0x800000) break; }
        } else if (c & 1) { while (n) { if (step == 4) { const uint32_t k = Load(a, n); n -= k, a = (a + k * 4) & 0x1FFFFC, cpu.cycles += k; if (!n) break; } Gp0(L32(ram + a)), cpu.cycles++, n--, a = (a + static_cast<uint32_t>(step)) & 0x1FFFFC; } }
        else for (; n; n--, a = (a + static_cast<uint32_t>(step)) & 0x1FFFFC) P32(ram + a, GpuRead()), cpu.cycles++;
        DmaDone(2); return;
    case 3: { const uint32_t words = n; for (; n; n--, a = (a + 4) & 0x1FFFFC) { uint32_t v = 0; for (int i = 0; i < 4; i++) v |= static_cast<uint32_t>(cd.dat < cd.data.size() ? cd.data[cd.dat++] : 0) << i * 8; P32(ram + a, v); cpu.cycles += 4; } Loaded(m_madr[3] & 0x1FFFFC, words * 4); DmaDone(3); return; }
    case 4: Sound(Now()); SpuDma(a, n, c & 1); cpu.cycles += n; DmaDone(4); return;
    case 6: for (; n; n--, a = (a - 4) & 0x1FFFFC) P32(ram + a, n == 1 ? 0xFFFFFF : (a - 4) & 0x1FFFFF), cpu.cycles++; DmaDone(6); return;
    default: DmaDone(ch); return;
    }
}

// ---- the controllers, a byte at a time: a DualShock, its light off until the game asks (its buttons then come after 0x73) ----
void Psx::SioByte(uint8_t v) {
    SioNow();
    m_sioStat &= ~2; m_sioData = 0xFF;
    if (!(m_sioCtrl & 2)) return;
    const int port = m_sioCtrl >> 13 & 1; Pad &p = m_pads[port]; bool ack = false; uint8_t o = 0xFF; const int at = m_sioState;
    if (at == 0) { if (v == 1 && plugged[port]) ack = true; }
    else if (at == 1) {
        p.cmd = v, p.n = 0; const bool full = p.config || p.analog; p.len = p.config ? 6 : p.analog ? 6 : 2;
        o = p.config ? 0xF3 : p.analog ? 0x73 : 0x41; ack = v == 0x42 || v == 0x43 || (p.config && v >= 0x40 && v < 0x50); (void)full;
        std::memset(p.out, 0, sizeof p.out);
        if (v == 0x42 || (v == 0x43 && !p.config)) p.out[0] = static_cast<uint8_t>(pads[port]), p.out[1] = static_cast<uint8_t>(pads[port] >> 8), std::memset(p.out + 2, 0x80, 4);
        else if (v == 0x45) { const uint8_t r[6] = {1, 2, p.analog, 2, 1, 0}; std::memcpy(p.out, r, 6); }
        else if (v == 0x47) { const uint8_t r[6] = {0, 0, 2, 0, 1, 0}; std::memcpy(p.out, r, 6); }
        else if (v == 0x4D) std::memcpy(p.out, p.map, 6);
    } else if (at == 2) o = 0x5A, ack = true;
    else if (at - 3 < p.len) {
        const int i = at - 3; o = p.out[i]; ack = i + 1 < p.len;
        if (p.cmd == 0x43 && i == 0) p.next = v == 1; else if (p.cmd == 0x44 && i == 0 && v < 2) p.analog = v;
        else if (p.cmd == 0x4D) p.map[i] = v;
        else if (i == 0 && p.cmd == 0x46) { const uint8_t r[2][6] = {{0, 0, 1, 2, 0, 10}, {0, 0, 1, 1, 1, 20}}; std::memcpy(p.out, r[v & 1], 6); }
        else if (i == 0 && p.cmd == 0x4C) p.out[3] = v ? 7 : 4;
        if (i + 1 == p.len && p.cmd == 0x43) p.config = p.next;
    }
    m_sioState = ack ? at + 1 : 99;
    const uint32_t byte = 8u * std::max<uint32_t>(m_sioBaud, 16);
    m_sioStat &= ~4; m_sioIn = o; m_sioAt = Now() + byte, m_ackAt = ack ? m_sioAt + 200 : 0; Plan(kSio, byte + 200);
}
void Psx::SioNow() { // (what has come by now: looked at whenever it matters, for the game waits for it with interrupts off)
    if (m_sioAt && Now() >= m_sioAt) m_sioAt = 0, m_sioData = m_sioIn, m_sioStat |= 7;
    if (m_ackAt && Now() >= m_ackAt) { m_ackAt = 0; if (m_sioCtrl & 0x1000) m_sioStat |= 0x200, Irq(7); }
}

// ---- the CD drive ----
namespace { inline int Bin(uint8_t v) { return (v >> 4) * 10 + (v & 15); } inline uint8_t Bcd(uint32_t v) { return static_cast<uint8_t>(v / 10 << 4 | v % 10); } }
uint8_t Psx::CdIn(int r) {
    switch (r) {
    case 0: return static_cast<uint8_t>(cd.index | (cd.param.empty() ? 8 : 0) | (cd.param.size() < 16 ? 16 : 0) | (cd.rat < cd.resp.size() ? 32 : 0) | (cd.dat < cd.data.size() ? 64 : 0) | (cd.cmd >= 0 ? 128 : 0));
    case 1: return cd.rat < cd.resp.size() ? cd.resp[cd.rat++] : 0;
    case 2: return cd.dat < cd.data.size() ? cd.data[cd.dat++] : 0;
    default: return static_cast<uint8_t>(0xE0 | (cd.index & 1 ? cd.iflag : cd.ie));
    }
}
void Psx::CdOut(int r, uint8_t v) {
    if (r == 0) { cd.index = v & 3; return; }
    switch (r * 4 + cd.index) {
    case 4: CdCommand(v); break;
    case 8: cd.param.push_back(v); break;
    case 12: if (v & 0x80) { if (!cd.want) { const bool whole = cd.mode & 0x20; cd.data.assign(cd.sector + (whole ? 12 : 24), cd.sector + (whole ? 2352 : 2072)); cd.dat = 0, cd.want = true; } } else cd.data.clear(), cd.dat = 0, cd.want = false; break;
    case 9: cd.ie = v & 31; break;
    case 13: cd.iflag &= static_cast<uint8_t>(~v & 31); if (v & 0x40) cd.param.clear(); if (!cd.iflag && !cd.queue.empty()) Plan(kCd, 2000); break;
    case 10: cd.nvol[0] = v; break;
    case 14: cd.nvol[1] = v; break;
    case 7: cd.nvol[2] = v; break;
    case 11: cd.nvol[3] = v; break;
    case 15: if (v & 0x20) std::memcpy(cd.vol, cd.nvol, 4); break;
    default: break;
    }
}
void Psx::CdPush(int irq, std::vector<uint8_t> r, uint32_t delay) {
    cd.queue.push_back({irq, std::move(r)});
    if (cd.queue.size() == 1 && !cd.iflag) Plan(kCd, delay); else if (m_at[kCd] == ~0ull && !cd.iflag) Plan(kCd, delay);
}
void Psx::CdDeliver() {
    if (cd.queue.empty() || cd.iflag) return;
    Cd::Q q = std::move(cd.queue.front()); cd.queue.erase(cd.queue.begin());
    cd.resp = std::move(q.r), cd.rat = 0, cd.iflag = static_cast<uint8_t>(q.irq), cd.cmd = -1;
    if (q.irq == 1) cd.want = false;
    if (cd.iflag & cd.ie) Irq(2);
}
void Psx::CdCommand(uint8_t c) {
    std::vector<uint8_t> p; p.swap(cd.param);
    const uint8_t st = cd.stat; constexpr uint32_t kAck = 25000, kLong = kClock / 30;
    auto ack = [&] { CdPush(3, {cd.stat}, kAck); };
    // (a new command: the sectors told of and not yet taken are forgotten)
    cd.cmd = c;
    (void)st;
    switch (c) {
    case 0x01: case 0x0B: case 0x0C: if (c != 1) cd.mute = c == 0x0B; ack(); break;
    case 0x02: if (p.size() >= 3) cd.loc = static_cast<uint32_t>((Bin(p[0]) * 60 + Bin(p[1])) * 75 + Bin(p[2]) - 150), cd.setloc = true; ack(); break;
    case 0x06: case 0x1B: { uint32_t wait = CdStep() * 6; if (cd.setloc) { if (cd.loc != cd.pos) wait += kClock / 20; cd.pos = cd.loc, cd.setloc = false; } m_disc.Seek(cd.pos); cd.reading = true, cd.stat = 0x22; ack(); Plan(kCdRead, wait + kAck); break; }
    case 0x08: case 0x09: ack(); cd.reading = false, m_at[kCdRead] = ~0ull; cd.stat = c == 8 ? 0 : 2; for (size_t i = 0; i < cd.queue.size();) if (cd.queue[i].irq == 1) cd.queue.erase(cd.queue.begin() + static_cast<long>(i)); else i++; CdPush(2, {cd.stat}, kLong); break;
    case 0x0A: cd.reading = false, m_at[kCdRead] = ~0ull, cd.mode = 0x20, cd.stat = 2, cd.mute = false; ack(); CdPush(2, {cd.stat}, kLong); break;
    case 0x0D: if (p.size() >= 2) cd.filterFile = p[0], cd.filterCh = p[1]; ack(); break;
    case 0x0E: if (!p.empty()) cd.mode = p[0]; ack(); break;
    case 0x0F: CdPush(3, {cd.stat, cd.mode, 0, cd.filterFile, cd.filterCh}, kAck); break;
    case 0x10: CdPush(3, std::vector<uint8_t>(cd.header, cd.header + 8), kAck); break;
    case 0x11: { const uint32_t t = cd.last + 150; CdPush(3, {1, 1, Bcd(cd.last / 4500), Bcd(cd.last / 75 % 60), Bcd(cd.last % 75), Bcd(t / 4500), Bcd(t / 75 % 60), Bcd(t % 75)}, kAck); break; }
    case 0x13: CdPush(3, {cd.stat, 1, 1}, kAck); break;
    case 0x14: { const uint32_t t = p.empty() || !p[0] ? m_disc.sectors + 150 : 150; CdPush(3, {cd.stat, Bcd(t / 4500), Bcd(t / 75 % 60)}, kAck); break; }
    case 0x15: case 0x16: ack(); if (cd.setloc) cd.pos = cd.loc, cd.setloc = false; cd.reading = false, m_at[kCdRead] = ~0ull; cd.stat = 2; m_disc.Seek(cd.pos); CdPush(2, {cd.stat}, kLong); break;
    case 0x19: CdPush(3, {0x94, 0x09, 0x19, 0xC0}, kAck); break;
    case 0x1A: ack(); CdPush(2, {2, 0, 0x20, 0, 'S', 'C', 'E', 'A'}, kLong); break;
    case 0x1E: ack(); CdPush(2, {cd.stat}, kLong); break;
    case 0x03: ack(); break;
    default: Unknown("CD command", c, 0); CdPush(5, {static_cast<uint8_t>(cd.stat | 1), 0x40}, kAck);
    }
}
void Psx::CdSector() {
    if (!cd.reading) return;
    if (!m_disc.Ready(cd.pos)) { Plan(kCdRead, CdStep() / 8); return; }
    uint8_t s[2352];
    if (!m_disc.Read(cd.pos, s)) std::memset(s, 0, sizeof s);
    cd.last = cd.pos++;
    Plan(kCdRead, CdStep());
    std::memcpy(cd.header, s + 12, 8);
    if ((cd.mode & 0x40) && (s[18] & 0x44) == 0x44) { // sound: to the mixer, not the game
        if (!(cd.mode & 8) || (s[16] == cd.filterFile && s[17] == cd.filterCh)) Xa(s);
        return;
    }
    if ((cd.mode & 8) && (s[18] & 0x44) == 0x44) return;
    std::memcpy(cd.sector, s, sizeof s);
    for (size_t i = 0; i < cd.queue.size();) if (cd.queue[i].irq == 1) cd.queue.erase(cd.queue.begin() + static_cast<long>(i)); else i++;
    CdPush(1, {cd.stat}, 500);
}
void Psx::Xa(const uint8_t *s) {
    static const int k0[4] = {0, 60, 115, 98}, k1[4] = {0, 0, -52, -55};
    const uint8_t code = s[19]; const bool stereo = code & 1, eight = code & 0x10; m_xaRate = code & 4 ? 18900 : 37800;
    const uint8_t *g = s + 24; const int ch = stereo ? 2 : 1;
    if (m_xaAt > 40000) m_xa.erase(m_xa.begin(), m_xa.begin() + static_cast<long>(m_xaAt)), m_xaAt = 0;
    if (m_xa.size() - m_xaAt > 80000) return;
    if (m_xa.size() - m_xaAt < 2) m_xaHold = 440; // (a hundredth of a second in hand)
    for (int b = 0; b < 18; b++, g += 128) {
        int16_t o[8][28];
        for (int u = 0; u < (eight ? 4 : 8); u++) {
            const uint8_t h = g[4 + u]; int sh = h & 15; if (sh > 12) sh = 9; const int f = h >> 4 & 3; int *old = m_xaOld[stereo ? u & 1 : 0];
            for (int i = 0; i < 28; i++) {
                const uint8_t d = g[16 + i * 4 + (eight ? u : u >> 1)]; int t = eight ? static_cast<int16_t>(d << 8) : static_cast<int16_t>((u & 1 ? d >> 4 : d & 15) << 12);
                t = (t >> sh) + ((old[0] * k0[f] + old[1] * k1[f] + 32) >> 6); t = std::clamp<int>(t, -32768, 32767); old[1] = old[0], old[0] = t, o[u][i] = static_cast<int16_t>(t);
            }
        }
        for (int u = 0; u < (eight ? 4 : 8); u += ch) for (int i = 0; i < 28; i++) m_xa.push_back(o[u][i]), m_xa.push_back(o[u + ch - 1][i]);
    }
}
