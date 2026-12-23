// SPDX-License-Identifier: GPL-3.0-only
// The Wii front end for Capcom's Mega Man X4 and X5 (PlayStation, US; Astro Arcade), built once for each: the disc read from
// <home>/mmx4 or mmx5 (its .bin) by a thread that keeps ahead of the game, the machine in machine/psx.h with the game's own code
// translated, its picture drawn by GX as the game sends it (gx_psx.cpp), the sound at the DSP's own 48 kHz. No frame is ever skipped.
// Log: <home>/mmx4.log; the memory card: <home>/mmx4.mcr, as emulators keep one (or mmx5).
#include <fat.h>
#include <fcntl.h>
#include <dirent.h>
#include <gccore.h>
#include <malloc.h>
#include <ogc/lwp_watchdog.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wiiuse/wpad.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <new>
#include <string>
#include <vector>

#include "../machine/psx.h"
#include "gx_psx.h"

#include "astropad.h"
#include "bootdol.h"
#include "home.h"

size_t Mem2Used();
size_t Mem2Peak();

#ifdef PSX_MMX5
#define ID "mmx5"
#define NAME "Mega Man X5"
constexpr PsxGame kGame = {"SLUS_013.34", "Mega Man X5's US disc (SLUS-01334)"};
#else
#define ID "mmx4"
#define NAME "Mega Man X4"
constexpr PsxGame kGame = {"SLUS_005.61", "Mega Man X4's US disc (SLUS-00561)"};
#endif

namespace {
enum { kH = 240, kFb = 640 };
void *g_xfbs[2];
int g_cur;
GXRModeObj g_mode;
volatile bool g_quit;

// ---- the log: kept in memory while the game runs, written by a thread of its own (no frame waits for the drive) ----
bool g_hold;
char g_held[24000];
volatile int g_heldN;
volatile bool g_flush;
void WriteHeld() {
    g_flush = false;
    const int n = g_heldN;
    if (!n) return;
    if (FILE *f = fopen(HP("/" ID ".log"), "a")) {
        fwrite(g_held, 1, n, f);
        fclose(f);
    }
    const u32 level = IRQ_Disable();
    if (g_heldN >= n) {
        memmove(g_held, g_held + n, g_heldN - n);
        g_heldN = g_heldN - n;
    }
    IRQ_Restore(level);
}
void Log(const char *fmt, ...) {
    char line[420];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > static_cast<int>(sizeof line) - 2) n = sizeof line - 2;
    line[n++] = '\n';
    if (g_heldN + n > static_cast<int>(sizeof g_held)) return;
    memcpy(g_held + g_heldN, line, n);
    g_heldN = g_heldN + n;
    if (g_hold) return;
    fwrite(line, 1, n, stdout);
    WriteHeld();
}

// ---- the writing thread: the log, and the saved games when the game has changed them ----
uint8_t g_card[0x20000];
volatile bool g_saveNow, g_writing = true;
lwp_t g_writer = LWP_THREAD_NULL;
void SaveCard() { // (to a file beside the old one first: a stick pulled out half way costs neither)
    g_saveNow = false;
    FILE *f = fopen(HP("/" ID ".new"), "wb");
    if (!f) return;
    const bool good = fwrite(g_card, 1, sizeof g_card, f) == sizeof g_card;
    if (fclose(f) || !good) return;
    remove(HP("/" ID ".mcr"));
    rename(HP("/" ID ".new"), HP("/" ID ".mcr"));
}

// ---- the disc: a place in the .bin, read ahead by a thread ----
class WiiDisc final : public Disc {
public:
    enum { kRaw = 2352, kPart = 16, kHeld = 256 }; // (sectors: read at a time, kept: 1.7 seconds at double speed)
    unsigned waits = 0, worst = 0, bad = 0, read_ = 0, seeks = 0;
    bool Open(const char *bin) {
        LWP_MutexInit(&m_lock, false);
        m_file = open(bin, O_RDONLY);
        m_held = static_cast<uint8_t *>(memalign(32, kHeld * kRaw));
        if (m_file < 0 || !m_held) return false;
        sectors = static_cast<uint32_t>(lseek(m_file, 0, SEEK_END) / kRaw);
        m_on = true;
        LWP_CreateThread(&m_thread, Run, this, nullptr, 32 * 1024, 80);
        return true;
    }
    void Close() {
        m_on = false;
        if (m_thread != LWP_THREAD_NULL) LWP_JoinThread(m_thread, nullptr);
        m_thread = LWP_THREAD_NULL;
    }
    void Seek(uint32_t lba) override {
        LWP_MutexLock(m_lock);
        if (lba < m_from || lba > m_to) m_from = m_to = lba, m_again++, seeks++;
        else m_from = lba;
        m_want = true;
        LWP_MutexUnlock(m_lock);
    }
    bool Ready(uint32_t lba) override {
        if (lba >= sectors) return true;
        if (m_want && lba >= m_from && lba < m_to) return true;
        if (!m_want || lba < m_from || lba > m_to) Seek(lba);
        waits++;
        return false;
    }
    bool Read(uint32_t lba, uint8_t *to) override { // (before the game runs: waited for)
        for (int t = 0; !Ready(lba); t++) { if (t > 2000) return false; usleep(2000); }
        if (lba >= sectors) return false;
        memcpy(to, m_held + (lba % kHeld) * kRaw, kRaw);
        m_from = lba + 1;
        return true;
    }

private:
    int m_file = -1;
    uint8_t *m_held = nullptr;                       // sector n at n % kHeld
    volatile uint32_t m_from = 0, m_to = 0, m_again = 0; // held: from up to to
    volatile bool m_want = false, m_on = false;
    mutex_t m_lock = LWP_MUTEX_NULL;
    lwp_t m_thread = LWP_THREAD_NULL;
    static void *Run(void *p) {
        WiiDisc &d = *static_cast<WiiDisc *>(p);
        while (d.m_on) {
            LWP_MutexLock(d.m_lock);
            const uint32_t at = d.m_to, again = d.m_again;
            const bool room = d.m_want && at < d.sectors && at + kPart <= d.m_from + kHeld;
            LWP_MutexUnlock(d.m_lock);
            if (!room) { usleep(3000); continue; }
            uint32_t n = kPart - at % kPart; // (up to the ring's own parts: never past its end)
            if (n > d.sectors - at) n = d.sectors - at;
            const u64 was = gettime();
            const off_t place = static_cast<off_t>(at) * kRaw;
            const int bytes = static_cast<int>(n * kRaw);
            uint8_t *to = d.m_held + (at % kHeld) * kRaw;
            const bool good = lseek(d.m_file, place, SEEK_SET) == place && read(d.m_file, to, bytes) == bytes;
            const unsigned us = static_cast<unsigned>(ticks_to_microsecs(gettime() - was));
            if (us > d.worst) d.worst = us;
            if (!good) d.bad++, memset(to, 0, bytes);
            d.read_ += n;
            LWP_MutexLock(d.m_lock);
            if (d.m_again == again) d.m_to = at + n; // (or it was sent elsewhere meanwhile)
            LWP_MutexUnlock(d.m_lock);
        }
        return nullptr;
    }
};
WiiDisc g_disc;
void *Writing(void *) {
    while (g_writing) {
        if (g_saveNow) SaveCard();
        if (g_flush) WriteHeld();
        usleep(50000);
    }
    return nullptr;
}

// ---- the sound out: 48 kHz ----
constexpr uint32_t kBlock = 512, kBytes = kBlock * 4, kRing = 8192;
uint8_t g_dma[2][kBytes] __attribute__((aligned(32)));
int16_t g_ring[kRing * 2];
volatile uint32_t g_head, g_tail, g_dry, g_blocks;
int g_block;
bool g_sound;
void BlockDone() {
    g_block ^= 1;
    int16_t *out = reinterpret_cast<int16_t *>(g_dma[g_block]);
    const uint32_t have = g_head - g_tail, n = have < kBlock ? have : kBlock;
    g_blocks = g_blocks + 1;
    if (n < kBlock) g_dry = g_dry + 1;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t at = (g_tail + i) & (kRing - 1);
        out[2 * i] = g_ring[2 * at];
        out[2 * i + 1] = g_ring[2 * at + 1];
    }
    if (n < kBlock) memset(out + 2 * n, 0, (kBlock - n) * 4);
    g_tail = g_tail + n;
    DCFlushRange(out, kBytes);
    AUDIO_InitDMA(reinterpret_cast<u32>(out), kBytes);
}
void SoundOpen() {
    AUDIO_Init(nullptr);
    AUDIO_SetDSPSampleRate(AI_SAMPLERATE_48KHZ);
    memset(g_dma, 0, sizeof g_dma);
    DCFlushRange(g_dma, sizeof g_dma);
    AUDIO_RegisterDMACallback(BlockDone);
    AUDIO_InitDMA(reinterpret_cast<u32>(g_dma[0]), kBytes);
    AUDIO_StartDMA();
    g_sound = true;
}
void SoundClose() {
    if (!g_sound) return;
    AUDIO_RegisterDMACallback(nullptr);
    AUDIO_StopDMA();
    g_sound = false;
}
// A frame's sound (about 801 pairs) into as many as the TV's frame lasts (about 802), by cubics between the samples. The count
// follows the ring's level, slowly: no change of pitch is heard
void SoundPush(const std::vector<int16_t> &in, float frame) {
    static int16_t last[3 * 2];             // (the three pairs before `in`)
    static float level = 1600, at = 0;      // (at: where the next one made is, from last[1])
    const int n = static_cast<int>(in.size() / 2);
    if (!n) return;
    level += (static_cast<float>(g_head - g_tail) - level) * (1.0f / 64);
    float make = 802.3f + (1600.0f - level) * (1.0f / 128);
    make = make < 790 ? 790 : make > 815 ? 815 : make;
    const float step = frame / make;
    static std::vector<int16_t> all;
    all.resize(6 + in.size());
    memcpy(all.data(), last, sizeof last);
    memcpy(all.data() + 6, in.data(), in.size() * 2);
    uint32_t head = g_head;
    while (at < n) {
        const int i = static_cast<int>(at);
        const float t = at - static_cast<float>(i);
        const int16_t *p = &all[2 * i];
        if (head - g_tail < kRing) {
            for (int c = 0; c < 2; c++) {
                const float a = p[c], b = p[2 + c], d = p[4 + c], e = p[6 + c];
                const float v = b + 0.5f * t * (d - a + t * (2 * a - 5 * b + 4 * d - e + t * (3 * (b - d) + e - a)));
                g_ring[2 * (head & (kRing - 1)) + c] = static_cast<int16_t>(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
            head++;
        }
        at += step;
    }
    at -= static_cast<float>(n);
    g_head = head;
    memcpy(last, all.data() + all.size() - 6, sizeof last);
}

void PowerCb() { g_quit = true; }
volatile unsigned g_retraces;
void Retraced(u32) { g_retraces = g_retraces + 1; }

void BackToLauncher() {
    g_writing = false;
    if (g_writer != LWP_THREAD_NULL) LWP_JoinThread(g_writer, nullptr);
    g_writer = LWP_THREAD_NULL;
    if (g_saveNow) SaveCard();
    WriteHeld();
    SoundClose();
    g_disc.Close();
    astropad::Stop();
    const char *err = BootDol(BootDolPath(), [](u32 sz) -> void * { return ::operator new(sz, std::nothrow); });
    g_hold = false;
    Log("could not return to the launcher: %s", err ? err : "?");
}
void WaitHome() {
    g_hold = false;
    Log("Press HOME to leave.");
    while (!g_quit) {
        WPAD_ScanPads();
        PAD_ScanPads();
        if ((WPAD_ButtonsDown(0) & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) || (PAD_ButtonsDown(0) & PAD_BUTTON_START)) break;
        VIDEO_WaitVSync();
    }
    BackToLauncher();
    exit(0);
}

// ---- settings: cps2.cfg, as every game here ----
int g_want = 1, g_alignX, g_alignY; // 0 480i, 1 240p, 2 480p
bool g_defl = true;
void ReadCfg() {
    char line[200];
    if (FILE *f = fopen(HP("/cps2.cfg"), "r")) {
        while (fgets(line, sizeof line, f)) {
            if (line[0] == '#') continue;
            const char *q = strchr(line, '=');
            if (!strncmp(line, "deflicker", 9) && q) g_defl = atoi(q + 1) != 0;
            if (!strncmp(line, "alignx", 6) && q) g_alignX = atoi(q + 1);
            if (!strncmp(line, "aligny", 6) && q) g_alignY = atoi(q + 1);
            if (!strstr(line, "video")) continue;
            if (strstr(line, "480i")) g_want = 0;
            else if (strstr(line, "240")) g_want = 1;
            else if (strstr(line, "480p")) g_want = 2;
        }
        fclose(f);
    }
}
void VideoStart() {
    VIDEO_Init();
    const bool pal = VIDEO_GetCurrentTvMode() == VI_PAL;
    switch (g_want) {
    case 1: g_mode = pal ? TVEurgb60Hz240Ds : TVNtsc240Ds; break;
    case 2: g_mode = pal ? TVEurgb60Hz480Prog : TVNtsc480Prog; break;
    default: g_mode = pal ? TVEurgb60Hz480IntDf : TVNtsc480IntDf; break;
    }
    // Two of the frame buffer's pixels to each of the 320 the game shows: as wide on the TV as a PlayStation's
    g_mode.fbWidth = kFb;
    g_mode.viWidth = 640;
    int x = (720 - 640) / 2 + g_alignX;
    x = x < 0 ? 0 : x > 80 ? 80 : x;
    g_mode.viXOrigin = static_cast<u16>(x & ~1);
    for (void *&b : g_xfbs) {
        b = SYS_AllocateFramebuffer(&g_mode);
        VIDEO_ClearFrameBuffer(&g_mode, b, COLOR_BLACK);
    }
    VIDEO_Configure(&g_mode);
    console_init(g_xfbs[0], 20, 20, g_mode.fbWidth, g_mode.xfbHeight - 20, g_mode.fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_SetNextFramebuffer(g_xfbs[0]);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (g_mode.viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();
    printf("\x1b[2;0H");
}

// ---- GX: the game draws straight into the EFB, which holds both its frame buffers; the one it shows is copied out ----
void GxStart() {
    void *fifo = memalign(32, 512 * 1024);
    memset(fifo, 0, 512 * 1024);
    GX_Init(fifo, 512 * 1024);
    const GXColor black = {0, 0, 0, 255};
    GX_SetCopyClear(black, GX_MAX_Z24);
    GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetFieldMode(GX_FALSE, GX_DISABLE);
    GX_SetCullMode(GX_CULL_NONE);
    GX_SetDither(GX_FALSE);
    GX_SetDispCopyGamma(GX_GM_1_0);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    Mtx id;
    guMtxIdentity(id);
    GX_LoadPosMtxImm(id, GX_PNMTX0);
    GX_SetCurrentMtx(GX_PNMTX0);
}
void Present(const Psx &m) {
    static u8 flat[7] = {0, 0, 21, 22, 21, 0, 0}, soft[7] = {8, 8, 10, 12, 10, 8, 8};
    const int tall = g_mode.xfbHeight, times = tall >= 448 ? 2 : 1, lines = tall / times < kH ? tall / times : kH;
    const bool d = !(g_mode.viTVMode & VI_NON_INTERLACE) && g_want == 0 && g_defl;
    GX_SetCopyFilter(GX_FALSE, nullptr, GX_TRUE, d ? soft : flat);
    int y = m.dispY >= 240 ? 240 : 0;
    GX_SetDispCopySrc(0, static_cast<u16>(y), kFb, static_cast<u16>(lines));
    GX_SetDispCopyYScale(static_cast<f32>(times));
    GX_SetDispCopyDst(kFb, static_cast<u16>(lines * times));
    g_cur ^= 1;
    GX_CopyDisp(g_xfbs[g_cur], GX_FALSE);
    GxPsxDrawn();
}

// ---- the controls, held as the game's own: square fires, cross jumps, circle dashes, triangle the giant attack or special,
// L1 and R1 change the weapon, START its menu. GameCube pad: B, A, X, Y; L and R; Z is L2. Classic Controller: Y, B, A, X as they
// lie; L and R; ZL and ZR L2 and R2. Astro City pad: fire, jump, dash above, triangle, L1, R1 below. Wii Remote held sideways: 1
// fires, 2 jumps, B dashes, A changes the weapon; with a Nunchuk: B, A, Z, C, 1 and 2. HOME (GameCube: L+R+START) leaves ----
enum { kSel = 1, kStart = 8, kUp = 0x10, kRight = 0x20, kDown = 0x40, kLeft = 0x80, kL2 = 0x100, kR2 = 0x200, kL1 = 0x400, kR1 = 0x800, kTri = 0x1000, kO = 0x2000, kX = 0x4000, kSq = 0x8000 };
uint32_t Stick(int x, int y) { return (x < -40 ? kLeft : x > 40 ? kRight : 0) | (y > 40 ? kUp : y < -40 ? kDown : 0); }
uint32_t DecodePad(u32 p) {
    uint32_t b = 0;
    if (p & PAD_BUTTON_UP) b |= kUp;
    if (p & PAD_BUTTON_DOWN) b |= kDown;
    if (p & PAD_BUTTON_LEFT) b |= kLeft;
    if (p & PAD_BUTTON_RIGHT) b |= kRight;
    if (p & PAD_BUTTON_B) b |= kSq;
    if (p & PAD_BUTTON_A) b |= kX;
    if (p & PAD_BUTTON_X) b |= kO;
    if (p & PAD_BUTTON_Y) b |= kTri;
    if (p & PAD_TRIGGER_L) b |= kL1;
    if (p & PAD_TRIGGER_R) b |= kR1;
    if (p & PAD_TRIGGER_Z) b |= kL2;
    if (p & PAD_BUTTON_START) b |= kStart;
    return b;
}
uint32_t DecodeClassic(u32 w) {
    uint32_t b = 0;
    if (w & WPAD_CLASSIC_BUTTON_UP) b |= kUp;
    if (w & WPAD_CLASSIC_BUTTON_DOWN) b |= kDown;
    if (w & WPAD_CLASSIC_BUTTON_LEFT) b |= kLeft;
    if (w & WPAD_CLASSIC_BUTTON_RIGHT) b |= kRight;
    if (w & WPAD_CLASSIC_BUTTON_Y) b |= kSq;
    if (w & WPAD_CLASSIC_BUTTON_B) b |= kX;
    if (w & WPAD_CLASSIC_BUTTON_A) b |= kO;
    if (w & WPAD_CLASSIC_BUTTON_X) b |= kTri;
    if (w & WPAD_CLASSIC_BUTTON_FULL_L) b |= kL1;
    if (w & WPAD_CLASSIC_BUTTON_FULL_R) b |= kR1;
    if (w & WPAD_CLASSIC_BUTTON_ZL) b |= kL2;
    if (w & WPAD_CLASSIC_BUTTON_ZR) b |= kR2;
    if (w & WPAD_CLASSIC_BUTTON_PLUS) b |= kStart;
    if (w & WPAD_CLASSIC_BUTTON_MINUS) b |= kSel;
    return b;
}
uint32_t DecodeAstro(unsigned a) {
    uint32_t b = 0;
    if (a & astropad::kUp) b |= kUp;
    if (a & astropad::kDown) b |= kDown;
    if (a & astropad::kLeft) b |= kLeft;
    if (a & astropad::kRight) b |= kRight;
    if (a & astropad::kB1) b |= kSq;
    if (a & astropad::kB2) b |= kX;
    if (a & astropad::kB3) b |= kO;
    if (a & astropad::kB4) b |= kTri;
    if (a & astropad::kB5) b |= kL1;
    if (a & astropad::kB6) b |= kR1;
    if (a & astropad::kStart) b |= kStart;
    return b;
}
void ReadInputs(Psx &m) { // (one player: every controller plays)
    if (astropad::Poll()) Log("astro pad: %s", astropad::g_status);
    if ((astropad::Bits(0) | astropad::Bits(1)) & astropad::kHome) g_quit = true;
    const u32 on = PAD_ScanPads();
    WPAD_ScanPads();
    uint32_t b = 0;
    for (int a = 0; a < astropad::kPads; a++) if (astropad::Found(a)) b |= DecodeAstro(astropad::Bits(a));
    for (int c = 0; c < 4; c++) {
        if (on & (1u << c)) {
            const u32 p = PAD_ButtonsHeld(c), all = PAD_TRIGGER_L | PAD_TRIGGER_R | PAD_BUTTON_START;
            if ((p & all) == all) g_quit = true;
            b |= DecodePad(p) | Stick(PAD_StickX(c), PAD_StickY(c));
        }
        u32 type;
        if (WPAD_Probe(c, &type) != WPAD_ERR_NONE) continue;
        const u32 w = WPAD_ButtonsHeld(c);
        if (w & (WPAD_CLASSIC_BUTTON_HOME | WPAD_BUTTON_HOME)) g_quit = true;
        const WPADData *d = WPAD_Data(c);
        if (type == WPAD_EXP_CLASSIC) {
            const joystick_t &j = d->exp.classic.ljs;
            b |= DecodeClassic(w) | Stick((static_cast<int>(j.pos.x) - static_cast<int>(j.center.x)) * 4, (static_cast<int>(j.pos.y) - static_cast<int>(j.center.y)) * 4);
        } else if (type == WPAD_EXP_NUNCHUK) {
            const joystick_t &j = d->exp.nunchuk.js;
            b |= Stick(static_cast<int>(j.pos.x) - static_cast<int>(j.center.x), static_cast<int>(j.pos.y) - static_cast<int>(j.center.y));
            if (w & WPAD_BUTTON_UP) b |= kUp;
            if (w & WPAD_BUTTON_DOWN) b |= kDown;
            if (w & WPAD_BUTTON_LEFT) b |= kLeft;
            if (w & WPAD_BUTTON_RIGHT) b |= kRight;
            if (w & WPAD_BUTTON_B) b |= kSq;
            if (w & WPAD_BUTTON_A) b |= kX;
            if (w & WPAD_NUNCHUK_BUTTON_Z) b |= kO;
            if (w & WPAD_NUNCHUK_BUTTON_C) b |= kTri;
            if (w & WPAD_BUTTON_1) b |= kL1;
            if (w & WPAD_BUTTON_2) b |= kR1;
        } else {
            if (w & WPAD_BUTTON_RIGHT) b |= kUp;
            if (w & WPAD_BUTTON_LEFT) b |= kDown;
            if (w & WPAD_BUTTON_UP) b |= kLeft;
            if (w & WPAD_BUTTON_DOWN) b |= kRight;
            if (w & WPAD_BUTTON_1) b |= kSq;
            if (w & WPAD_BUTTON_2) b |= kX;
            if (w & WPAD_BUTTON_B) b |= kO;
            if (w & WPAD_BUTTON_A) b |= kR1;
        }
        if (type != WPAD_EXP_CLASSIC) {
            if (w & WPAD_BUTTON_PLUS) b |= kStart;
            if (w & WPAD_BUTTON_MINUS) b |= kSel;
        }
    }
    if (b & kUp && b & kDown) b &= ~(kUp | kDown);
    if (b & kLeft && b & kRight) b &= ~(kLeft | kRight);
    m.pads[0] = static_cast<uint16_t>(~b);
}

// The largest .bin of the game's folder
std::string FindBin() {
    std::string found;
    off_t most = 0;
    if (DIR *d = opendir(HP("/" ID))) {
        while (dirent *e = readdir(d)) {
            const size_t n = strlen(e->d_name);
            if (e->d_name[0] == '.' || n < 5 || (strcasecmp(e->d_name + n - 4, ".bin") && strcasecmp(e->d_name + n - 4, ".img"))) continue;
            const std::string p = std::string(HP("/" ID "/")) + e->d_name;
            struct stat st;
            if (!stat(p.c_str(), &st) && st.st_size > most) most = st.st_size, found = p;
        }
        closedir(d);
    }
    return found;
}

unsigned Us(u64 t) { return static_cast<unsigned>(ticks_to_microsecs(t)); }

void *Main(void *) {
    fatInitDefault();
    InitHome();
    astropad::g_keepUsb = strcmp(g_dev, "usb:") == 0;
    mkdir(HP(""), 0777);
    mkdir(HP("/" ID), 0777);
    ReadCfg();
    VideoStart();
    PAD_Init();
    WPAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC);
    VIDEO_SetPostRetraceCallback(Retraced);
    SYS_SetPowerCallback(PowerCb);
    printf(NAME " for the Wii\n\n");
    Log("---- build %s %s ---- " NAME " (Capcom, PlayStation), MEM1 arena %u KB, MEM2 free %u KB", __DATE__, __TIME__,
        static_cast<unsigned>((reinterpret_cast<u32>(SYS_GetArena1Hi()) - reinterpret_cast<u32>(SYS_GetArena1Lo())) >> 10),
        static_cast<unsigned>((reinterpret_cast<u32>(SYS_GetArena2Hi()) - reinterpret_cast<u32>(SYS_GetArena2Lo())) >> 10));

    const std::string bin = FindBin();
    if (bin.empty()) {
        Log("No disc: put " NAME "'s .bin (PlayStation, US) in %s/" ID, g_home);
        WaitHome();
    }
    if (!g_disc.Open(bin.c_str())) {
        Log("The disc could not be read: no memory, or no file");
        WaitHome();
    }
    Log("disc: %s, %u sectors", bin.c_str(), static_cast<unsigned>(g_disc.sectors));
    static Psx m(g_disc, kGame); // (in MEM1, its memory with it)
    m.log = [](const char *t) { Log("%s", t); };
    if (FILE *f = fopen(HP("/" ID ".mcr"), "rb")) {
        if (fread(m.card, 1, sizeof m.card, f) != sizeof m.card) memset(m.card, 0, sizeof m.card);
        else Log("the memory card's file read");
        fclose(f);
    }
    if (IOS_GetVersion() == 58) astropad::Start();
    Log("astro pad: %s", astropad::g_status);
    std::string error;
    if (!m.Boot(&error)) {
        Log("This disc will not do: %s", error.c_str());
        WaitHome();
    }
    GxStart();
    PsxScene *const scene = GxPsxInit(m);
    if (!scene) {
        Log("not enough memory for the textures");
        WaitHome();
    }
    m.painter = scene;
    m.blank = ReadInputs;
    GxPsxBegin();
    SoundOpen();
    LWP_CreateThread(&g_writer, Writing, nullptr, nullptr, 32 * 1024, 40);
    Log("running; video %dx%d (efb %d); MEM2 used %u KB", g_mode.fbWidth, g_mode.xfbHeight, g_mode.efbHeight, static_cast<unsigned>(Mem2Used() >> 10));
    g_hold = true;

    u64 sumRun = 0, sumGpu = 0, sumRest = 0, worstRun = 0, worst = 0;
    unsigned n = 0, over = 0, missed = 0, retrace = g_retraces, settle = 0;
    uint64_t runs = 0, verts = 0, pages = 0, waits = 0, prims = 0, hops = 0, odd = 0;
    bool dark = false;
    try {
        while (!g_quit) {
            const u64 a = gettime();
            m.Frame();
            if (m.stopped) break;
            scene->Flush();
            const u64 b = gettime();
            GxPsxMovie(m);
            Present(m);
            const u64 c = gettime();
            VIDEO_SetNextFramebuffer(g_xfbs[g_cur]);
            if (dark == m.dispOn) dark = !m.dispOn, VIDEO_SetBlack(dark);
            VIDEO_Flush();
            SoundPush(m.out, static_cast<float>(Psx::kLine * Psx::kLines / 768.0));
            if (m.cardChanged) m.cardChanged = false, settle = 60;
            if (settle && !--settle) { // (a second after the game's last write to it)
                if (g_saveNow) settle = 1; else memcpy(g_card, m.card, sizeof g_card), g_saveNow = true;
            }
            const u64 d = gettime();
            sumRun += b - a;
            sumGpu += c - b;
            sumRest += d - c;
            if (b - a > worstRun) worstRun = b - a;
            if (d - a > worst) worst = d - a;
            if (Us(d - a) > 16600) {
                over++;
                static unsigned told;
                if (n > 60 && told < 200) told++, Log("slow frame %u: %u us = game %u, gpu %u, rest %u%s; %s", n, Us(d - a), Us(b - a), Us(c - b), Us(d - c), m.disp24 ? " (a movie)" : "", m.State().c_str());
            }
            if (scene->odd != odd) {
                static unsigned told;
                if (told < 40) told++, Log("frame %u: not drawn as it should be: %s", n, scene->what);
                odd = scene->odd;
            }
            if (g_retraces == retrace) VIDEO_WaitVSync();
            const unsigned now = g_retraces;
            if (n && now - retrace > 1) missed += now - retrace - 1;
            retrace = now;
            if (++n % 300 == 0) {
                Log("frame %u: game %u us (worst %u), gpu %u, rest %u; worst frame %u, %u over, %u refreshes missed; %u pieces, %u runs, %u vertices, %u texture pages and %u waits in all; code entered %u times%s; disc: %u sectors, %u seeks, slowest %u us, %u failed, waited for %u; audio ring %u, dry %u of %u", n,
                    Us(sumRun) / 300, Us(worstRun), Us(sumGpu) / 300, Us(sumRest) / 300, Us(worst), over, missed,
                    static_cast<unsigned>((m.prims - prims) / 300), static_cast<unsigned>((scene->runs - runs) / 300), static_cast<unsigned>((scene->verts - verts) / 300), static_cast<unsigned>(scene->pages - pages), static_cast<unsigned>(scene->waits - waits), static_cast<unsigned>((m.hops - hops) / 300), m.walked ? " (some not translated)" : "",
                    g_disc.read_, g_disc.seeks, g_disc.worst, g_disc.bad, g_disc.waits, g_head - g_tail, g_dry, g_blocks);
                prims = m.prims, runs = scene->runs, verts = scene->verts, pages = scene->pages, waits = scene->waits, hops = m.hops, g_disc.worst = 0;
                sumRun = sumGpu = sumRest = worstRun = worst = 0;
                over = missed = 0;
                g_flush = true;
            }
        }
        if (settle || m.cardChanged) {
            while (g_saveNow) usleep(5000);
            memcpy(g_card, m.card, sizeof g_card), g_saveNow = true;
        }
        VIDEO_SetBlack(FALSE);
        if (m.stopped) {
            g_hold = false;
            Log("the game stopped at frame %u: %s", n, m.why.c_str());
            WaitHome();
        }
        Log("stopped after %u frames", n);
    } catch (const std::exception &e) {
        g_hold = false;
        Log("the game stopped: %s", e.what());
        WaitHome();
    }
    BackToLauncher();
    WaitHome();
    return nullptr;
}
} // namespace

int main() { // (a stack of its own)
    lwp_t t;
    void *stack = memalign(32, 512 * 1024);
    LWP_CreateThread(&t, Main, nullptr, stack, 512 * 1024, 64);
    LWP_JoinThread(t, nullptr);
    return 0;
}
