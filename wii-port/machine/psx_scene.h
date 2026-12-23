// SPDX-License-Identifier: GPL-3.0-only
// Mega Man X4's and X5's drawing in terms of a chip that has the PlayStation's textures as the GameCube's keeps them: 32 pages of
// 256 x 256, four bits a texel in blocks of 8 x 8 or eight in blocks of 8 x 4, and sets of 16 or 256 colours as RGB5A3. The games have
// no other kind of texture, tint none and test no mask; what they do that this cannot is counted in `odd`. Gives runs of quads and
// triangles to Run, in order.
#pragma once
#include "psx.h"
class PsxScene : public PsxPainter {
public:
    enum Blend : uint8_t { kSolid, kHalf, kAdd, kSubtract, kQuarter };   // over what is there: as is, (B + F) / 2, B + F, B - F, B + F / 4
    enum { kPageBytes = 32768, kColours = 1024, kWidePage = 65536, kWideColours = 64, kSheetBytes = 32 * (kPageBytes + kWidePage), kColourBytes = kColours * 32 + kWideColours * 512 };
    static int ColoursAt(int pal) { return pal < kColours ? pal * 32 : kColours * 32 + (pal - kColours) * 512; } // (a set of 256: from kColours up)
    struct Vertex { int16_t x, y, u, v; uint32_t rgba; };                // u and v in 64ths of a texel
    struct State { bool tex = false, quads = true, wide = false; Blend blend = kSolid; uint8_t page = 0; int pal = 0; bool operator==(const State &) const = default; };
    PsxScene(const uint16_t *vram, uint8_t *sheet, uint8_t *colours);    // sheet: kSheetBytes, the pages of 16 colours, then those of 256; colours: kColourBytes
    void Flush() { if (m_n) { if (m_state.tex) m_used[m_state.wide] |= 1u << m_state.page; Run(m_state, m_v, m_n); runs++, verts += static_cast<uint64_t>(m_n); m_n = 0; } }
    uint32_t Written() const { return m_stamp; }                         // (changes whenever the video memory is written)
    void NextFrame();                                                    // everything drawn has been: the sets of colours may be written again
    uint64_t odd = 0, runs = 0, verts = 0, pages = 0, waits = 0; const char *what = "";
    void Fill(int x, int y, int w, int h, uint16_t colour) override;
    void Area(int x0, int y0, int x1, int y1) override { Flush(); SetArea(x0, y0, x1, y1); }
    void Poly(const PsxVertex *p, int n, bool shade, bool tex, bool semi, bool raw, uint32_t clut, uint32_t page) override;
    void Rect(int x, int y, int w, int h, int u, int v, uint32_t colour, bool tex, bool semi, bool raw, uint32_t clut, uint32_t mode) override;
    void Wrote(int x, int y, int w, int h) override;
protected:
    virtual void Run(const State &s, const Vertex *v, int n) = 0;
    virtual void SetArea(int x0, int y0, int x1, int y1) = 0;
    virtual void Clear(int x, int y, int w, int h, uint16_t colour) = 0;
    virtual void Wait() = 0;                                             // until all that Run was given is drawn
    virtual void Changed(uint8_t *p, int bytes) = 0;                     // the sheet's or the colours' memory written: to where the chip sees it
    uint8_t *m_sheet, *m_colours;
private:
    const uint16_t *m_vram;
    enum { kMost = 2048 };
    Vertex m_v[kMost + 8]; int m_n = 0; State m_state;
    uint32_t m_used[2] = {};                                              // the pages that what is not surely drawn yet has
    struct Box { int x0 = 0, y0 = 0, x1 = 0, y1 = 0; bool any = true; } m_dirty[2][32];
    uint32_t m_stamp = 1, m_row[512];
    struct Set { uint32_t clut = ~0u, stamp = 0; int solid = -1, seen = -1; }; // where its colours of each kind are: -1 none
    Set m_sets[2][2048]; int m_given[2] = {};
    void Use(const State &s) { if (!(s == m_state) || m_n >= kMost) { Flush(); m_state = s; } }
    void Page(int p, bool wide); const Set &Colours(uint32_t clut, bool wide);
    template <class F> void Textured(bool semi, uint32_t clut, uint32_t page, bool quads, F put);
};
