#include "extra/ui_assets.h"

#include <GX/GXGeometry.h>
#include <GX/GXHardware.h>
#include <GX/GXPixel.h>
#include <GX/GXTev.h>
#include <GX/GXTexture.h>
#include <GX/GXTransform.h>
#include <cstdio>
#include <gf/gf_camera.h>
#include <gf/gf_draw.h>
#include <mu/menu.h>
#include <string.h>

#include "extra/di_display.h"
#include "extra/fighter_swap.h"
#include "extra/fighter_swap_core.h"
#include "extra/mini_css_core.h"
#include "extra/net_alloc.h"
#include "extra/ui_assets_core.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/ui/menu.h"
#include "main/ui/pages/fighter_swap.h"
#include "main/ui/pages/pages.h"
#include "main/ui/style.h"
#include "shared/game/mem.h"
#include "shared/ui_icons.h"

// Native Brawl / Project+ UI button emblem and MEM2 stock-icon renderer.
// Draws zero text of its own (only shapes and resident CI8/CI4 textures).
namespace tm {
namespace extra {
    namespace {
        enum {
            kIfMngrAddr = 0x805A02D0,      // g_IfMngr pointer (MEM1)
            kIfMngrBrresOff = 0x1C,        // main info_training.pac BRRES
            kStockHandleAddr = 0x8053EEC0, // P+ permanent MEM2 StockFaceTex handle
            kFileReqSizeOff = 0x08,        // gfFileIORequest::m_size
            kFileReqBufOff = 0x0C,         // gfFileIORequest::m_buffer
            k2dCameraIndex = 4,
            kMuStockTableSize = 61
        };

        struct StockSlotCache {
            const u8* brres;
            u8 gmKind;
            u8 costumeIdx;
            bool resolved;
            CiAsset asset;
        };

        const char kSheetNames[] = "InfPauseButton00\0InfButton04ClBtn01\0InfButton04NnBtn01";

        const UiQuadUv kFullQuadUv = {
            {0.0f, 1.0f, 1.0f, 0.0f},
            {0.0f, 0.0f, 1.0f, 1.0f}
        };

        struct UiAssetsNet {
            const u8* infoBrres;
            CiAsset sheets[kUiSheetCount];
            StockSlotCache stockCache[2];
            StockSlotCache gridCache[kFighterSwapCount];
        };

        UiAssetsNet* s_net = NULL;

        void clearCaches()
        {
            if (s_net != NULL)
            {
                memset(s_net, 0, sizeof(*s_net));
            }
        }

        // Resolves and caches the 3 CI8 button sheets from resident info_training BRRES.
        void refreshInfoSheets()
        {
            if (s_net == NULL)
            {
                return;
            }
            const u8* mngr = *reinterpret_cast<const u8* const*>(kIfMngrAddr);
            const u8* brres = NULL;
            if (game::isRam(mngr))
            {
                const u8* candidate = reinterpret_cast<const u8*>(game::wordAt(mngr, kIfMngrBrresOff));
                if (game::isRam(candidate) && game::wordAt(candidate, 0) == kBrresMagic)
                {
                    brres = candidate;
                }
            }
            if (brres == s_net->infoBrres)
            {
                return;
            }
            s_net->infoBrres = brres;
            memset(s_net->sheets, 0, sizeof(s_net->sheets));
            if (brres == NULL)
            {
                return;
            }
            u32 fileSize = math::be32(brres + 0x08);
            if (fileSize < 0x30u || fileSize > kBrresMaxFileSize || !game::isRam(brres + fileSize - 1))
            {
                return;
            }
            BrresView view;
            if (!brresOpen(brres, fileSize, view))
            {
                return;
            }
            const char* name = kSheetNames;
            for (int i = 0; i < kUiSheetCount; i++)
            {
                if (brresFindCiAsset(view, name, s_net->sheets[i]))
                {
                    u16 expW = 0;
                    u16 expH = 0;
                    bool okSize = uiIconSheetExpectedSize(i, expW, expH) && s_net->sheets[i].tex.width == expW
                                  && s_net->sheets[i].tex.height == expH;
                    bool okTlut = s_net->sheets[i].tex.gxFmt != kGxTfC14X2 && s_net->sheets[i].plt.entryCount <= 256u;
                    if (!okSize || !okTlut)
                    {
                        s_net->sheets[i].valid = false;
                    }
                }
                while (*name++ != '\0') {}
            }
        }

        // Opens the permanent MEM2 StockFaceTex.brres view.
        bool openStockBrres(BrresView& out)
        {
            const u8* req = *reinterpret_cast<const u8* const*>(kStockHandleAddr);
            if (!game::isRam(req))
            {
                return false;
            }
            u32 sizeBytes = game::wordAt(req, kFileReqSizeOff);
            const u8* brres = reinterpret_cast<const u8*>(game::wordAt(req, kFileReqBufOff));
            if (!game::isRam(brres) || sizeBytes < 0x30u || sizeBytes > kBrresMaxFileSize)
            {
                return false;
            }
            if (!game::isRam(brres + sizeBytes - 1) || game::wordAt(brres, 0) != kBrresMagic)
            {
                return false;
            }
            return brresOpen(brres, sizeBytes, out);
        }

        // Resolves (with per-slot caching) a fighter's stock icon from StockFaceTex.brres.
        const CiAsset* resolveStockIconEntry(StockSlotCache& cache, const BrresView& view, u8 gmKind, u8 costumeIdx)
        {
            if (cache.resolved && cache.brres == view.base && cache.gmKind == gmKind
                && cache.costumeIdx == costumeIdx)
            {
                return cache.asset.valid ? &cache.asset : NULL;
            }
            cache.brres = view.base;
            cache.gmKind = gmKind;
            cache.costumeIdx = costumeIdx;
            cache.resolved = true;
            cache.asset.valid = false;

            int tblIdx = muMenu::exchangeGmCharacterKind2MuStockchkind(static_cast<int>(gmKind));
            int cosmeticId = (tblIdx >= 0 && tblIdx < kMuStockTableSize)
                                 ? muMenu::exchangeGmCharacterKind2Something(tblIdx)
                                 : -1;
            char name[kStockNameBufSize];
            stockIconName(cosmeticId, static_cast<int>(costumeIdx), name);
            if (!brresFindCiAsset(view, name, cache.asset))
            {
                stockFallbackName(name);
                brresFindCiAsset(view, name, cache.asset);
            }
            if (cache.asset.valid && (cache.asset.tex.gxFmt == kGxTfC14X2 || cache.asset.plt.entryCount > 256u))
            {
                cache.asset.valid = false;
            }
            return cache.asset.valid ? &cache.asset : NULL;
        }

        const CiAsset* resolveStockIcon(int slot, const BrresView& view, u8 gmKind, u8 costumeIdx)
        {
            if (s_net == NULL)
            {
                return NULL;
            }
            return resolveStockIconEntry(s_net->stockCache[slot], view, gmKind, costumeIdx);
        }

        // Exact GX state for CI8/CI4 textured quads inside a 2D pass (including
        // the 5 states omitted by gfDrawSetVtxPosColorTexPrimEnvironment).
#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void setupTexturedQuadGx()
        {
            gfDrawSetVtxPosColorTexPrimEnvironment();
            GXSetCullMode(GX_CULL_NONE);
            GXLoadPosMtxImm(
                *reinterpret_cast<const Mtx*>(&gfCameraManager::getManager()->m_cameras[k2dCameraIndex]),
                GX_PNMTX0);
            GXSetZMode(FALSE, GX_ALWAYS, FALSE);
            GXSetZCompLoc(FALSE);
            GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_ALWAYS, 0);
            GXSetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
            GXSetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);
        }

        void drawBoundCiQuad(const CiAsset& asset, GXTexFilter filter, float x, float y, float w, float h, u32 rgba,
                             const UiQuadUv& uv)
        {
            GXTlutObj tlutObj;
            GXInitTlutObj(&tlutObj, const_cast<u8*>(asset.plt.data),
                          static_cast<GXTlutFmt>(asset.plt.fmt), asset.plt.entryCount);
            GXLoadTlut(&tlutObj, GX_TLUT0);

            GXTexObj texObj;
            GXInitTexObjCI(&texObj, const_cast<u8*>(asset.tex.data), asset.tex.width, asset.tex.height,
                           static_cast<GXTexFmt>(asset.tex.gxFmt), GX_CLAMP, GX_CLAMP, FALSE, GX_TLUT0);
            GXInitTexObjLOD(&texObj, filter, filter, 0.0f, 0.0f, 0.0f, FALSE, FALSE, GX_ANISO_1);
            GXLoadTexObj(&texObj, GX_TEXMAP0);

            GXBegin(GX_QUADS, GX_VTXFMT1, 4);
            for (int i = 0; i < 4; i++)
            {
                WGPIPE.f = (i == 1 || i == 2) ? (x + w) : x;
                WGPIPE.f = (i >= 2) ? (y + h) : y;
                WGPIPE.f = 0.0f;
                WGPIPE.ui = rgba;
                WGPIPE.f = uv.u[i];
                WGPIPE.f = uv.v[i];
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        void drawMiniCssGrid(bool railMode, const ui::pages::FighterSwapMenuState& st)
        {
            const MiniCssLayout lo = miniCssLayout(railMode);
            const bool isP1 = (st.gridOpen == 1);
            const int side = isP1 ? 0 : 1;
            const u8 curCell = st.gridCursor < kMiniCssCount ? st.gridCursor : 0u;
            const u8 targetCostume = isP1 ? st.p1Costume : st.cpuCostume;
            const u8 maxCostume = fighterSwapMaxCostume(side);
            const int p1Cell = static_cast<int>(miniCssCellForRoster(st.p1Fighter));
            const int cpuCell = static_cast<int>(miniCssCellForRoster(st.cpuFighter));

            const float px = ui::style::cx(lo.panelL);
            const float pw = ui::style::w(lo.panelR - lo.panelL);
            const float py = lo.panelT;
            const float ph = lo.panelB - lo.panelT;
            const float b2 = ui::style::w(2.0f);

            const gfx::Rgba accent = isP1 ? 0xD83838FFu : 0x3E7EC4FFu;
            const gfx::Rgba accentHi = isP1 ? 0xFF7A7AC0u : 0x8AC0ECC0u;

            // 1. Batched geometric chrome: outer well, header strip, and 45 framed cells.
            gfx::fillRect(px, py, pw, ph, 0x05080DF2u);
            gfx::fillRect(px + b2, py + 2.0f, pw - 2.0f * b2, ph - 4.0f, 0x2F3F52FFu);
            gfx::fillGradV(px + 2.0f * b2, py + 4.0f, pw - 4.0f * b2, ph - 8.0f, 0x111720F4u, 0x0A0E15F4u);
            gfx::fillGradV(px + 2.0f * b2, py + 4.0f, pw - 4.0f * b2, lo.hdrH - 4.0f, 0x182230F6u, 0x101722F6u);
            gfx::fillRect(px + b2, py + 2.0f, pw - 2.0f * b2, 3.0f, accent);
            gfx::fillRect(px + b2, py + 2.0f, pw - 2.0f * b2, 1.5f, accentHi);
            gfx::fillRect(px + 2.0f * b2, py + lo.hdrH, pw - 4.0f * b2, 2.0f, 0x2C3B4EFFu);

            // Side badge pill inside header.
            float badgeX = ui::style::cx(lo.panelL + 10.0f);
            float badgeW = ui::style::w(isP1 ? 24.0f : 30.0f);
            float badgeY = py + 8.0f;
            float badgeH = 15.0f;
            gfx::fillRect(badgeX, badgeY, badgeW, badgeH, accent);
            gfx::fillRect(badgeX, badgeY, badgeW, 1.5f, accentHi);

            const float cw = ui::style::w(lo.cellW);
            const float ch = lo.cellH;
            const float insetX = ui::style::w(2.0f);
            for (int c = 0; c < kMiniCssCount; c++)
            {
                float vx = 0.0f, vy = 0.0f;
                miniCssCellRect(lo, c, vx, vy);
                float cx0 = ui::style::cx(vx);
                bool focused = (c == static_cast<int>(curCell));
                gfx::Rgba border = focused ? ui::style::kHudGold : 0x2B3A4CFFu;
                gfx::Rgba fillTop = focused ? 0x2A394BF4u : 0x182230E8u;
                gfx::Rgba fillBot = focused ? 0x1B2635F4u : 0x101822E8u;
                gfx::fillRect(cx0, vy, cw, ch, border);
                gfx::fillGradV(cx0 + insetX, vy + 2.0f, cw - 2.0f * insetX, ch - 4.0f, fillTop, fillBot);
                if (focused)
                {
                    gfx::fillRect(cx0 + insetX, vy + 2.0f, cw - 2.0f * insetX, 2.0f, 0xFFF29AFFu);
                }
                if (c == p1Cell)
                {
                    gfx::fillRect(cx0 + insetX, vy + 2.0f, ui::style::w(9.0f), 4.0f, 0xE23E3EFFu);
                }
                if (c == cpuCell)
                {
                    gfx::fillRect(cx0 + cw - insetX - ui::style::w(9.0f), vy + 2.0f, ui::style::w(9.0f), 4.0f,
                                  0x4A9CEEFFu);
                }
            }

            // 2. Batched live stock icons from permanent MEM2 StockFaceTex.brres.
            BrresView stockView;
            bool hasBrres = openStockBrres(stockView);
            const u8* gmKinds = miniCssGmKinds();
            if (hasBrres && s_net != NULL)
            {
                const float iw = ui::style::w(lo.iconSize);
                const float ih = lo.iconSize;
                setupTexturedQuadGx();
                for (int c = 0; c < kMiniCssCount; c++)
                {
                    u8 cosIdx = (c == static_cast<int>(curCell)) ? targetCostume : 0u;
                    const CiAsset* asset = resolveStockIconEntry(s_net->gridCache[c], stockView, gmKinds[c], cosIdx);
                    if (asset == NULL)
                    {
                        continue;
                    }
                    float vx = 0.0f, vy = 0.0f;
                    miniCssCellRect(lo, c, vx, vy);
                    float cx0 = ui::style::cx(vx);
                    drawBoundCiQuad(*asset, GX_NEAR, cx0 + (cw - iw) * 0.5f, vy + (ch - ih) * 0.5f, iw, ih,
                                    0xFFFFFFFFu, kFullQuadUv);
                }
                gfx::forgetState();
            }

            // 3. Header typography: side tag, hovered fighter name, and costume indicator.
            float badgeScale = ui::style::scaleForCap(8.5f);
            float badgeTy = ui::style::textYForCap(badgeY + (badgeH - 8.5f) * 0.5f, badgeScale);
            const char* sideLbl = isP1 ? "P1" : "CPU";
            float sideW = gfx::textWidth(sideLbl, badgeScale) * ui::style::menuScale();
            gfx::text(badgeX + (badgeW - sideW) * 0.5f, badgeTy, sideLbl, 0xFFFFFFFFu,
                      badgeScale * ui::style::menuScale(), badgeScale);

            const FighterSwapEntry* curEntry = fighterSwapAt(miniCssRosterIndex(curCell));
            const char* fName = (curEntry != NULL && curEntry->name != NULL) ? curEntry->name : "";
            float nameScale = ui::style::scaleForCap(10.5f);
            float nameTy = ui::style::textYForCap(py + 4.0f + (lo.hdrH - 4.0f - 10.5f) * 0.5f, nameScale);
            gfx::text(badgeX + badgeW + ui::style::w(8.0f), nameTy, fName, ui::style::kHudTextPrimary,
                      nameScale * ui::style::menuScale(), nameScale);

            char cosBuf[24];
            snprintf(cosBuf, sizeof(cosBuf), "Cos %u/%u", static_cast<unsigned>(targetCostume + 1u),
                     static_cast<unsigned>(maxCostume + 1u));
            float cosScale = ui::style::scaleForCap(9.0f);
            float cosTy = ui::style::textYForCap(py + 4.0f + (lo.hdrH - 4.0f - 9.0f) * 0.5f, cosScale);
            float cosW = gfx::textWidth(cosBuf, cosScale) * ui::style::menuScale();
            gfx::text(ui::style::cx(lo.panelR - 10.0f) - cosW, cosTy, cosBuf,
                      maxCostume > 0 ? ui::style::kHudGold : ui::style::kHudTextLabel,
                      cosScale * ui::style::menuScale(), cosScale);
        }

        void drawStockCard(float x, float y, float tw, float th, gfx::Rgba accent, gfx::Rgba accentHi)
        {
            float px2 = ui::style::w(2.0f);
            gfx::fillRect(x, y, tw, th, 0x000000E8);
            gfx::fillRect(x + px2, y + 2.0f, tw - 2.0f * px2, th - 4.0f, 0x3A5868FF);
            gfx::fillGradV(x + 2.0f * px2, y + 4.0f, tw - 4.0f * px2, th - 8.0f, 0x182E3AF0, 0x0A151DF0);
            gfx::fillRect(x + px2, y + 2.0f, tw - 2.0f * px2, 4.0f, accent);
            gfx::fillRect(x + px2, y + 2.0f, tw - 2.0f * px2, 2.0f, accentHi);
            gfx::fillRect(x + px2, y + th - 4.0f, tw - 2.0f * px2, 2.0f, 0x264454B0);
        }
    }

    void uiAssetsAttach()
    {
        freeNetPtr(s_net);
        s_net = allocNetArray<UiAssetsNet>(1);
        clearCaches();
    }

    void uiAssetsDetach()
    {
        clearCaches();
        freeNetPtr(s_net);
    }

    bool uiAssetsDrawIcon(u8 iconId, float x, float y, float w, float h, u32 rgba)
    {
        if (s_net == NULL || w <= 0.0f || h <= 0.0f)
        {
            return false;
        }
        const UiIconRect* rect = uiIconRect(iconId);
        if (rect == NULL || rect->sheet >= kUiSheetCount)
        {
            return false;
        }
        refreshInfoSheets();
        const CiAsset& sheet = s_net->sheets[rect->sheet];
        if (!sheet.valid)
        {
            return false;
        }
        UiQuadUv uv;
        if (!computeIconUv(*rect, sheet.tex.width, sheet.tex.height, uv))
        {
            return false;
        }
        setupTexturedQuadGx();
        drawBoundCiQuad(sheet, GX_LINEAR, x, y, w, h, rgba, uv);
        gfx::forgetState();
        return true;
    }

    void uiAssetsDrawPageOverlay(u8 pageId, bool railMode)
    {
        if (pageId == ui::pages::P_CPU_DI)
        {
            diDrawCustomPickerOverlay(railMode);
            return;
        }
        if (pageId != ui::pages::P_FIGHTER_SWAP)
        {
            return;
        }
        const ui::pages::FighterSwapMenuState* st = ui::pages::fighterSwapMenuState();
        if (st == NULL)
        {
            return;
        }
        if (st->gridOpen != 0)
        {
            drawMiniCssGrid(railMode, *st);
            return;
        }
        const FighterSwapEntry* entries[2] = {fighterSwapAt(st->p1Fighter), fighterSwapAt(st->cpuFighter)};
        if (entries[0] == NULL || entries[1] == NULL)
        {
            return;
        }

        // Center inside the active options pane below row 5 ("Apply Swap").
        // Rail pane: x 208..576 (mid 392), row 5 bottom ~198 -> y 216..270.
        // Tabs subpage pane: x 56..574 (mid 315), row 5 bottom ~220 -> y 228..282.
        float paneCenter = railMode ? 392.0f : 315.0f;
        float topY = railMode ? 216.0f : 228.0f;
        float tileW = 54.0f;
        float tileH = 54.0f;
        float gap = 36.0f;

        float cardX[2] = {ui::style::cx(paneCenter - gap * 0.5f - tileW), ui::style::cx(paneCenter + gap * 0.5f)};
        float tw = ui::style::w(tileW);

        // 1. Batched geometric chrome: framed P1/CPU cards and center diamond divider.
        static const gfx::Rgba kAcc[2][2] = {{0xD83838FF, 0xFF7A7AC0}, {0x4E86B8FF, 0x8AC0ECC0}};
        for (int s = 0; s < 2; s++)
        {
            drawStockCard(cardX[s], topY, tw, tileH, kAcc[s][0], kAcc[s][1]);
        }

        float midX = ui::style::cx(paneCenter);
        float midY = topY + tileH * 0.5f;
        float diaRx = ui::style::w(6.0f);
        float wingW = ui::style::w(7.0f);
        float wingGap = ui::style::w(3.0f);
        gfx::fillRect(midX - diaRx - wingGap - wingW, midY - 1.0f, wingW, 2.0f, 0x3A5868CC);
        gfx::fillRect(midX + diaRx + wingGap, midY - 1.0f, wingW, 2.0f, 0x3A5868CC);
        static const float kDiaR[2] = {6.0f, 3.5f};
        static const gfx::Rgba kDiaCol[2][2] = {{0x2A4656FF, 0x162A36FF}, {ui::style::kHudGold, 0xC89E00FF}};
        for (int d = 0; d < 2; d++)
        {
            float rx = ui::style::w(kDiaR[d]);
            float ry = kDiaR[d];
            gfx::fillTri(midX, midY - ry, midX + rx, midY, midX - rx, midY, kDiaCol[d][0]);
            gfx::fillTri(midX, midY + ry, midX - rx, midY, midX + rx, midY, kDiaCol[d][1]);
        }

        // 2. Live 32x32 stock icons from permanent MEM2 StockFaceTex.brres (GX_NEAR).
        BrresView stockView;
        if (!openStockBrres(stockView))
        {
            return;
        }
        const u8 cosIdx[2] = {st->p1Costume, st->cpuCostume};
        const CiAsset* assets[2] = {
            resolveStockIcon(0, stockView, entries[0]->gmKind, cosIdx[0]),
            resolveStockIcon(1, stockView, entries[1]->gmKind, cosIdx[1])
        };
        if (assets[0] == NULL && assets[1] == NULL)
        {
            return;
        }

        float iconW = ui::style::w(32.0f);
        float iconH = 32.0f;
        float iconY = topY + 4.0f + (tileH - 5.0f - iconH) * 0.5f;
        setupTexturedQuadGx();
        for (int s = 0; s < 2; s++)
        {
            if (assets[s] != NULL)
            {
                drawBoundCiQuad(*assets[s], GX_NEAR, cardX[s] + (tw - iconW) * 0.5f, iconY, iconW, iconH, 0xFFFFFFFF,
                                kFullQuadUv);
            }
        }
        gfx::forgetState();
    }
}
}
