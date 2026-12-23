// SPDX-License-Identifier: GPL-3.0-only
// A PlayStation for one game, Capcom's Mega Man X4 (1997, US): its program translated (runtime/mips.h), and in place of the BIOS
// what the game calls of it. Sources: Martin Korth's nocash PSX specifications; the code is ours.
#pragma once
#include "../runtime/mips.h"
#include <memory>
#include <string>
#include <vector>

struct Disc { virtual ~Disc() = default; virtual bool Read(uint32_t lba, uint8_t *raw2352) = 0; virtual void Seek(uint32_t) {} virtual bool Ready(uint32_t) { return true; } uint32_t sectors = 0; };

struct PsxVertex { int x, y, u, v; int r, g, b; };
// Something else to draw with than the chip here (the Wii's own): told what the game draws, in order
struct PsxPainter {
    virtual ~PsxPainter() = default;
    virtual void Fill(int x, int y, int w, int h, uint16_t colour) = 0;
    virtual void Area(int x0, int y0, int x1, int y1) = 0;                // drawn within, both ends of it too
    virtual void Poly(const PsxVertex *p, int n, bool shade, bool tex, bool semi, bool raw, uint32_t clut, uint32_t page) = 0;
    virtual void Rect(int x, int y, int w, int h, int u, int v, uint32_t colour, bool tex, bool semi, bool raw, uint32_t clut, uint32_t mode) = 0;
    virtual void Wrote(int x, int y, int w, int h) = 0;                   // the video memory written from outside
};
struct PsxGame { const char *program, *disc; }; // its program's file on the disc, what to call the disc
class Psx {
public:
    PsxPainter *painter = nullptr;
    void (*blank)(Psx &) = nullptr;   // the vertical blank begins: the pads are read after this
    static constexpr uint32_t kClock = 33868800, kLine = 2146, kLines = 263;
    Psx(Disc &d, const PsxGame &g);
    ~Psx();
    bool Boot(std::string *problem);
    void Frame();                 // from one picture shown to the next: 22 lines after the vertical blank begins, or when the game has said which if it is late
    uint16_t pads[2] = {0xFFFF, 0xFFFF}; bool plugged[2] = {true, false}; // the buttons, 0 held: SELECT L3 R3 START up right down left L2 R2 L1 R1 triangle circle cross square
    std::vector<int16_t> out;     // the frame's sound, pairs at 44,100
    uint8_t card[0x20000]; bool cardChanged = false; void FormatCard();
    bool stopped = false; std::string why;
    uint64_t frames = 0, shown = 0, hops = 0, skipped = 0, idle = 0, walked = 0, pieces = 0;
    void (*log)(const char *) = nullptr; void Say(const char *f, ...);
    // the picture: what the video chip shows
    uint16_t *vram;               // 1024 x 512
    int dispX = 0, dispY = 0, dispW = 320, dispH = 240; bool dispOn = false, disp24 = false;
    Cpu cpu;
    uint8_t ram[0x200000], pad[0x400];
    std::string State();
    bool draw = true, both = false; // (both: with a painter, drawn here too)
    uint64_t prims = 0, pixels = 0;

    uint32_t In(uint32_t a, int size); void Out(uint32_t a, uint32_t v, int size);
    void Rfe(); void Sys(); bool Wait(uint32_t a);
private:
    Disc &m_disc; PsxGame m_game;
    uint32_t m_istat = 0, m_imask = 0; void Irq(int n) { m_istat |= 1u << n; if (Pending()) cpu.budget = 0; }
    bool Pending() const { return (m_istat & m_imask) && (cpu.cop0[12] & 0x401) == 0x401; }
    uint64_t m_now = 0; uint64_t Now() const { return cpu.cycles; }
    // the scheduler
    enum { kVblank, kCd, kCdRead, kSpu, kTimer0, kTimer1, kTimer2, kMdec, kCardEv, kShow, kSio, kEvents };
    uint64_t m_at[kEvents]; void Plan(int e, uint64_t after) { m_at[e] = Now() + after; if (m_at[e] < cpu.budget) cpu.budget = m_at[e]; }
    void RunUntil(uint64_t t); void Happen(int e);
    // timers
    struct { uint32_t mode = 0, target = 0; uint64_t base = 0; bool fired = false; } m_t[3]; uint32_t TimerRead(int i); void TimerPlan(int i); uint32_t Period(int i) const;
    // DMA
    uint32_t m_madr[7] = {}, m_bcr[7] = {}, m_chcr[7] = {}, m_dpcr = 0x07654321, m_dicr = 0; void Dma(int ch); void DmaDone(int ch);
    // the video chip
    uint32_t m_fifo[16]; int m_fn = 0, m_fneed = 0; int m_load = 0, m_lx = 0, m_ly = 0, m_lw = 0, m_lh = 0, m_li = 0, m_lj = 0; uint32_t Load(uint32_t a, uint32_t n); int m_store = 0, m_sx = 0, m_sy = 0, m_sw = 0, m_sh = 0, m_si = 0; bool m_poly = false; int m_rows = 240; uint32_t m_pcol = 0, m_pxy = 0; int m_pst = 0;
    uint32_t m_mode = 0, m_tw = 0, m_read = 0, m_dispmode = 0, m_dmadir = 0, m_dispStart = 0; int m_cx0 = 0, m_cy0 = 0, m_cx1 = 0, m_cy1 = 0, m_ox = 0, m_oy = 0; bool m_maskSet = false, m_maskTest = false, m_field = false, m_gpuIrq = false, m_flipped = false; uint64_t m_blankAt = 0;
    void Gp0(uint32_t v); void Gp1(uint32_t v); void Do(); uint32_t GpuRead(); uint32_t GpuStat();
    using V = PsxVertex;
    void Tri(V a, V b, V c, bool shade, bool tex, bool semi, bool raw, uint32_t clut, uint32_t page); void Rect(int x, int y, int w, int h, int u, int v, uint32_t col, bool tex, bool semi, bool raw, uint32_t clut); void Line(V a, V b, bool shade, bool semi);
    void Put(int x, int y, int r, int g, int b, int texel, bool semi, int mode, bool dith); int Texel(int u, int v, uint32_t clut, uint32_t page); void Show();
    // the CD
    struct Cd { uint8_t index = 0, ie = 31, iflag = 0, stat = 0x02, mode = 0, filterFile = 0, filterCh = 0; std::vector<uint8_t> param, resp; size_t rat = 0; std::vector<uint8_t> data; size_t dat = 0; bool want = false; uint32_t loc = 0, pos = 0, last = 0; bool setloc = false, reading = false, playing = false, seeking = false, mute = false; int cmd = -1, second = -1; struct Q { int irq; std::vector<uint8_t> r; }; std::vector<Q> queue; uint8_t sector[2352]; bool ready = false; uint8_t vol[4] = {0x80, 0, 0x80, 0}, nvol[4] = {0x80, 0, 0x80, 0}; uint8_t header[8] = {}; } cd;
    void CdOut(int r, uint8_t v); uint8_t CdIn(int r); void CdCommand(uint8_t c); void CdDeliver(); void CdPush(int irq, std::vector<uint8_t> r, uint32_t delay); void CdSector(); uint32_t CdStep() const { return kClock / (cd.mode & 0x80 ? 150 : 75); }
    void Xa(const uint8_t *s); int m_xaOld[2][2] = {}; std::vector<int16_t> m_xa; size_t m_xaAt = 0; uint32_t m_xaFrac = 0, m_xaRate = 37800;
    // the sound chip
    struct Spu; std::unique_ptr<Spu> spu; void Sound(uint64_t until); uint64_t m_soundAt = 0; uint32_t SpuIn(uint32_t a); void SpuOut(uint32_t a, uint32_t v); void SpuDma(uint32_t a, uint32_t n, bool in); void Mix(int n); int m_xaHold = 0;
    // the movie decoder
    struct Mdec { uint32_t cmd = 0; int left = 0; std::vector<uint16_t> in; std::vector<uint32_t> outq; size_t oat = 0; uint8_t qy[64] = {}, quv[64] = {}; int16_t scale[64] = {}; std::vector<uint32_t> w; size_t at = 0; int m[64] = {}; bool outOn = false, inOn = false; } mdec; void MdecIn(uint32_t v); void MdecRun(size_t want); bool Block(size_t &i, size_t n, int *b, const uint8_t *q); void MdecPump();
    // the controllers' port
    uint8_t m_sioData = 0xFF; int m_sioState = 0; uint16_t m_sioCtrl = 0, m_sioStat = 5, m_sioMode = 0, m_sioBaud = 0; void SioByte(uint8_t v); void SioNow(); uint8_t m_sioIn = 0xFF; uint64_t m_sioAt = 0, m_ackAt = 0;
    struct Pad { uint8_t cmd = 0, analog = 0, config = 0, next = 0, map[6] = {255, 255, 255, 255, 255, 255}, out[6] = {}; int n = 0, len = 2; } m_pads[2];
    // the BIOS
    struct Event { uint32_t cls = 0, spec = 0, mode = 0, func = 0; int state = 0; } m_ev[32]; void Deliver(uint32_t cls, uint32_t spec);
    struct Thread { uint32_t r[32], hi, lo, pc, sr; bool used = false; } m_th[8]; int m_cur = 0; void Save(Thread &t); void Load(const Thread &t);
    uint32_t m_hook = 0, m_chain[4] = {}; uint32_t m_padBuf[2] = {}, m_padLen[2] = {}; bool m_padOn = false; void Exception(); uint32_t Guest(uint32_t pc, uint32_t a0 = 0, uint32_t a1 = 0); void Bios(char table, uint32_t fn);
    struct File { bool open = false; int block = 0, pos = 0, size = 0; bool async = false; uint32_t mode = 0; } m_file[16]; int CardFind(const char *n); std::string Str(uint32_t a); int m_dir = 0; uint32_t m_cardSaid = 4, m_rand = 0; std::string m_pat; bool m_inEx = false, m_waited = false; bool m_clearVb = true;
    void Unknown(const char *what, uint32_t a, uint32_t v); int m_told = 0;
};
