// SPDX-License-Identifier: GPL-3.0-only
// Mega Man X4 and X5 drawn by the Wii's GX as the game sends its picture (machine/psx_scene.h). The CPU makes no pixel, a movie's apart.
#include "gx_psx.h"
#include <gccore.h>
#include <malloc.h>
#include <string.h>
#include <new>
namespace {
enum { kSlots = 384, kWideSlots = 8 }; // (places in the texture memory's last 256 KB for sets of 16 colours, then of 256)
GXTlutRegion g_regions[kSlots + kWideSlots];
GXTlutRegion *Region(u32 name) { return &g_regions[name]; }
GXTexObj g_page[2][32], g_film;
uint8_t *g_filmPixels;

class GxScene final : public PsxScene {
public:
    GxScene(Psx &m, uint8_t *sheet, uint8_t *colours) : PsxScene(m.vram, sheet, colours) { Forget(); }
    void Forget() { memset(m_slot, -1, sizeof m_slot), memset(m_in, -1, sizeof m_in); }
    void Begin() {
        GX_ClearVtxDesc();
        GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XY, GX_S16, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_TEX0, GX_TEX_ST, GX_S16, 14); // (a page is 1: a texel 64)
        Mtx44 p;
        guOrtho(p, 0, 480, 0, 320, 0, 1);
        GX_LoadProjectionMtx(p, GX_ORTHOGRAPHIC);
        GX_SetViewport(0, 0, 640, 480, 0, 1);
        GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
        GX_SetColorUpdate(GX_TRUE);
        GX_SetNumTevStages(1);
        GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GX_SetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_ALWAYS, 0);
        m_kind = m_blend = -1, m_texture = ~0u;
        Scissor();
    }
    u32 vertices = 0;

private:
    int16_t m_slot[kColours + kWideColours], m_in[kSlots + kWideSlots]; int m_next[2] = {};  // where a set of colours is, what a place has
    int m_kind = -1, m_blend = -1; uint32_t m_texture = ~0u; // what the chip is set to
    int m_area[4] = {0, 0, 319, 239};
    void Scissor() {
        int x0 = m_area[0], y0 = m_area[1], x1 = m_area[2] + 1, y1 = m_area[3] + 1;
        x0 = x0 > 319 ? 319 : x0, y0 = y0 > 479 ? 479 : y0, x1 = x1 > 320 ? 320 : x1 <= x0 ? x0 + 1 : x1, y1 = y1 > 480 ? 480 : y1 <= y0 ? y0 + 1 : y1;
        GX_SetScissor(static_cast<u32>(x0 * 2), static_cast<u32>(y0), static_cast<u32>((x1 - x0) * 2), static_cast<u32>(y1 - y0));
    }
    void SetArea(int x0, int y0, int x1, int y1) override { m_area[0] = x0, m_area[1] = y0, m_area[2] = x1, m_area[3] = y1; Scissor(); }
    void Kind(int k) {
        if (k == m_kind) return;
        m_kind = k;
        GX_ClearVtxDesc();
        GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
        if (k) {
            GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
            GX_SetNumChans(0);
            GX_SetNumTexGens(1);
            GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL);
            GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
            GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
        } else {
            GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
            GX_SetNumChans(1);
            GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_VTX, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
            GX_SetNumTexGens(0);
            GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
            GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
        }
    }
    void Over(int b) {
        if (b == m_blend) return;
        m_blend = b;
        const u8 a = b == kHalf ? 128 : b == kQuarter ? 64 : 255;
        const GXColor c = {0, 0, 0, a};
        GX_SetTevColor(GX_TEVREG0, c);
        switch (b) {
        case kSolid: GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR); break;
        case kHalf: GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR); break;
        case kAdd: GX_SetBlendMode(GX_BM_BLEND, GX_BL_ONE, GX_BL_ONE, GX_LO_CLEAR); break;
        case kSubtract: GX_SetBlendMode(GX_BM_SUBTRACT, GX_BL_ONE, GX_BL_ONE, GX_LO_CLEAR); break;
        default: GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_CLEAR); break;
        }
    }
    void Texture(int page, bool wide, int pal) {
        int s = m_slot[pal];
        if (s < 0) { // (a place for these colours, the one given longest ago)
            s = wide ? kSlots + m_next[1] : m_next[0], m_next[wide] = (m_next[wide] + 1) % (wide ? kWideSlots : kSlots);
            if (m_in[s] >= 0) m_slot[m_in[s]] = -1;
            m_in[s] = static_cast<int16_t>(pal), m_slot[pal] = static_cast<int16_t>(s);
            GXTlutObj t;
            GX_InitTlutObj(&t, m_colours + ColoursAt(pal), GX_TL_RGB5A3, wide ? 256 : 16);
            GX_LoadTlut(&t, static_cast<u32>(s));
            m_texture = ~0u;
        }
        const uint32_t want = static_cast<uint32_t>(page + (wide ? 32 : 0)) << 16 | static_cast<uint32_t>(s);
        if (want == m_texture) return;
        m_texture = want;
        GX_InitTexObjTlut(&g_page[wide][page], static_cast<u32>(s));
        GX_LoadTexObj(&g_page[wide][page], GX_TEXMAP0);
    }
    void Run(const State &s, const Vertex *v, int n) override {
        Kind(s.tex);
        Over(s.blend);
        vertices += static_cast<u32>(n);
        if (s.tex) {
            Texture(s.page, s.wide, s.pal);
            GX_Begin(s.quads ? GX_QUADS : GX_TRIANGLES, GX_VTXFMT1, static_cast<u16>(n));
            for (const Vertex *e = v + n; v != e; v++) GX_Position2s16(v->x, v->y), GX_TexCoord2s16(v->u, v->v);
        } else {
            GX_Begin(s.quads ? GX_QUADS : GX_TRIANGLES, GX_VTXFMT0, static_cast<u16>(n));
            for (const Vertex *e = v + n; v != e; v++) GX_Position2s16(v->x, v->y), GX_Color1u32(v->rgba);
        }
        GX_End();
    }
    void Clear(int x, int y, int w, int h, uint16_t c) override {
        GX_SetScissor(0, 0, 640, 480);
        Kind(0);
        Over(kSolid);
        const u32 k = static_cast<u32>((c & 31) << 27 | (c >> 5 & 31) << 19 | (c >> 10 & 31) << 11 | 255);
        const s16 x0 = static_cast<s16>(x), y0 = static_cast<s16>(y), x1 = static_cast<s16>(x + w), y1 = static_cast<s16>(y + h);
        GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
        GX_Position2s16(x0, y0), GX_Color1u32(k), GX_Position2s16(x1, y0), GX_Color1u32(k), GX_Position2s16(x1, y1), GX_Color1u32(k), GX_Position2s16(x0, y1), GX_Color1u32(k);
        GX_End();
        Scissor();
    }
    void Wait() override { GX_DrawDone(); }
    void Changed(uint8_t *p, int bytes) override {
        DCFlushRange(p, static_cast<u32>(bytes));
        if (p >= m_colours && p < m_colours + kColourBytes) { const int at = static_cast<int>(p - m_colours), k = at < kColours * 32 ? at / 32 : kColours + (at - kColours * 32) / 512, s = m_slot[k]; if (s >= 0) m_in[s] = -1, m_slot[k] = -1; }
        else GX_InvalidateTexAll();
    }
};
GxScene *g_scene;
} // namespace

PsxScene *GxPsxInit(Psx &m) {
    auto *sheet = static_cast<uint8_t *>(memalign(32, PsxScene::kSheetBytes)), *colours = static_cast<uint8_t *>(memalign(32, PsxScene::kColourBytes));
    g_filmPixels = static_cast<uint8_t *>(memalign(32, 320 * 240 * 4));
    void *p = memalign(32, sizeof(GxScene));
    if (!sheet || !colours || !g_filmPixels || !p) return nullptr;
    memset(sheet, 0, PsxScene::kSheetBytes);
    DCFlushRange(sheet, PsxScene::kSheetBytes);
    for (int i = 0; i < kSlots; i++) GX_InitTlutRegion(&g_regions[i], 0xC0000 + static_cast<u32>(i) * 512, GX_TLUT_16);
    for (int i = 0; i < kWideSlots; i++) GX_InitTlutRegion(&g_regions[kSlots + i], 0xC0000 + kSlots * 512 + static_cast<u32>(i) * 8192, GX_TLUT_256);
    GX_SetTlutRegionCallback(Region);
    for (int i = 0; i < 32; i++) {
        GX_InitTexObjCI(&g_page[0][i], sheet + i * PsxScene::kPageBytes, 256, 256, GX_TF_CI4, GX_REPEAT, GX_REPEAT, GX_FALSE, 0);
        GX_InitTexObjCI(&g_page[1][i], sheet + 32 * PsxScene::kPageBytes + i * PsxScene::kWidePage, 256, 256, GX_TF_CI8, GX_REPEAT, GX_REPEAT, GX_FALSE, 0);
        GX_InitTexObjFilterMode(&g_page[0][i], GX_NEAR, GX_NEAR);
        GX_InitTexObjFilterMode(&g_page[1][i], GX_NEAR, GX_NEAR);
    }
    GX_InitTexObj(&g_film, g_filmPixels, 320, 240, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjFilterMode(&g_film, GX_NEAR, GX_NEAR);
    g_scene = new (p) GxScene(m, sheet, colours);
    return g_scene;
}
void GxPsxBegin() { g_scene->Begin(); }
void GxPsxDrawn() { g_scene->Flush(); GX_DrawDone(); g_scene->NextFrame(); }

bool GxPsxMovie(const Psx &m) {
    if (!m.disp24) return false;
    static uint32_t made; static int madeAt = -1;
    if (made != g_scene->Written() || madeAt != m.dispY) { // (three bytes a pixel into 4 x 4 blocks of alpha and red, then green and blue)
        made = g_scene->Written(), madeAt = m.dispY;
        uint8_t *o = g_filmPixels;
        for (int y = 0; y < 240; y += 4) {
            const uint16_t *r[4];
            for (int j = 0; j < 4; j++) r[j] = m.vram + ((m.dispY + y + j) & 511) * 1024 + m.dispX;
            for (int x = 0; x < 320; x += 4, o += 64)
                for (int j = 0; j < 4; j++) {
                    const uint16_t *h = r[j]; r[j] += 6;
                    uint8_t *a = o + j * 8, *b = a + 32;
                    for (int k = 0; k < 2; k++, h += 3, a += 4, b += 4) {
                        a[0] = a[2] = 255;
                        a[1] = static_cast<uint8_t>(h[0]), b[0] = static_cast<uint8_t>(h[0] >> 8), b[1] = static_cast<uint8_t>(h[1]);
                        a[3] = static_cast<uint8_t>(h[1] >> 8), b[2] = static_cast<uint8_t>(h[2]), b[3] = static_cast<uint8_t>(h[2] >> 8);
                    }
                }
        }
        DCFlushRange(g_filmPixels, 320 * 240 * 4);
        GX_InvalidateTexAll();
    }
    GX_SetScissor(0, 0, 640, 480);
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetNumChans(0);
    GX_SetNumTexGens(1);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL);
    GX_SetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GX_LoadTexObj(&g_film, GX_TEXMAP0);
    const s16 y0 = static_cast<s16>(m.dispY >= 240 ? 240 : 0), y1 = static_cast<s16>(y0 + 240);
    GX_Begin(GX_QUADS, GX_VTXFMT1, 4);
    GX_Position2s16(0, y0), GX_TexCoord2s16(0, 0), GX_Position2s16(320, y0), GX_TexCoord2s16(16384, 0), GX_Position2s16(320, y1), GX_TexCoord2s16(16384, 16384), GX_Position2s16(0, y1), GX_TexCoord2s16(0, 16384);
    GX_End();
    g_scene->Begin();
    return true;
}
