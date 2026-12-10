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
#include "extra/drill_practice_driver.h"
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
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/ui_icons.h"

// Native Brawl / Project+ UI button emblem and MEM2 stock-icon renderer.
namespace tm {
namespace extra {
    namespace {
        enum {
            kIfMngrAddr = addrs::dol::kIfMngrPtr,      // g_IfMngr pointer (MEM1)
            kIfMngrBrresOff = 0x1C,        // main info_training.pac BRRES
            kStockHandleAddr = addrs::pplus::kStock50ccHandle, // P+ permanent MEM2 StockFaceTex handle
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
            StockSlotCache gridCache[kMiniCssCount];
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
            UiAssetsNet* const net = s_net;
            if (net == NULL)
            {
                return;
            }
            const u8* mngr = *reinterpret_cast<const u8* const*>(kIfMngrAddr);
            const u8* brres = NULL;
            if (game::isRamWord(mngr, kIfMngrBrresOff))
            {
                const u8* candidate = reinterpret_cast<const u8*>(game::wordAt(mngr, kIfMngrBrresOff));
                if (game::isRamWord(candidate, 0x08) && game::wordAt(candidate, 0) == kBrresMagic)
                {
                    brres = candidate;
                }
            }
            if (brres == net->infoBrres)
            {
                return;
            }
            net->infoBrres = brres;
            memset(net->sheets, 0, sizeof(net->sheets));
            if (brres == NULL)
            {
                return;
            }
            u32 fileSize = math::be32(brres + 0x08);
            if (fileSize < 0x30u || fileSize > kBrresMaxFileSize
                || !game::isRamSpan(reinterpret_cast<u32>(brres), fileSize))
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
                if (brresFindCiAsset(view, name, net->sheets[i]))
                {
                    u16 expW = 0;
                    u16 expH = 0;
                    bool okSize = uiIconSheetExpectedSize(i, expW, expH) && net->sheets[i].tex.width == expW
                                  && net->sheets[i].tex.height == expH;
                    bool okTlut = net->sheets[i].tex.gxFmt != kGxTfC14X2 && net->sheets[i].plt.entryCount <= 256u;
                    if (!okSize || !okTlut)
                    {
                        net->sheets[i].valid = false;
                    }
                }
                while (*name++ != '\0') {}
            }
        }

        // Opens the permanent MEM2 StockFaceTex.brres view.
        bool openStockBrres(BrresView& out)
        {
            u32 handleAddr = game::code_probe::resolve50ccStockHandle();
            if (handleAddr == 0u)
            {
                return false;
            }
            const u8* req = *reinterpret_cast<const u8* const*>(handleAddr);
            if (!game::isRamWord(req, kFileReqSizeOff) || !game::isRamWord(req, kFileReqBufOff))
            {
                return false;
            }
            u32 sizeBytes = game::wordAt(req, kFileReqSizeOff);
            const u8* brres = reinterpret_cast<const u8*>(game::wordAt(req, kFileReqBufOff));
            if (sizeBytes < 0x30u || sizeBytes > kBrresMaxFileSize || !game::isRamWord(brres, 0)
                || !game::isRamSpan(reinterpret_cast<u32>(brres), sizeBytes))
            {
                return false;
            }
            if (game::wordAt(brres, 0) != kBrresMagic)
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
            return s_net != NULL ? resolveStockIconEntry(s_net->stockCache[slot], view, gmKind, costumeIdx) : NULL;
        }

        // Exact GX state for CI8/CI4 textured quads inside a 2D pass (including
        // the 5 states omitted by gfDrawSetVtxPosColorTexPrimEnvironment).
#ifdef __MWERKS__
#pragma dont_inline on
#endif
        bool setupTexturedQuadGx()
        {
            gfCameraManager* camMgr = gfCameraManager::getManager();
            if (!game::isRam(camMgr))
            {
                return false;
            }
            gfDrawSetVtxPosColorTexPrimEnvironment();
            GXSetCullMode(GX_CULL_NONE);
            GXLoadPosMtxImm(
                *reinterpret_cast<const Mtx*>(&camMgr->m_cameras[k2dCameraIndex]),
                GX_PNMTX0);
            GXSetZMode(FALSE, GX_ALWAYS, FALSE);
            GXSetZCompLoc(FALSE);
            GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_ALWAYS, 0);
            GXSetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
            GXSetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);
            return true;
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
            // Overwriting GX_TEXMAP0 invalidates Brawl's ms::CharWriter static font texture cache.
            *reinterpret_cast<volatile u32*>(addrs::dol::kCharWriterTexCache) = GX_TEXMAP_NULL;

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

        // Clean Brawl Lab card frame: crisp obsidian outer border + subtle vertical
        // bevel gradient on the port-colored 4-sided frame + inner dark lip + lifted
        // mid-dark slate gradient so dark stock icons (Mr. G&W, Meta Knight) pop cleanly.
        // Interactive 8x6 Mini-CSS Stock-Icon Grid in our P+ Menu palette
        // (deep kLab* slate, P+ Teal header strip, Solo-Gold P1 / bold Crimson CPU cursor ring,
        // and ~30% dimmed ineligible icons under curated cast filters).
#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void drawMiniCssGrid(bool railMode, const ui::pages::FighterSwapMenuState& st)
        {
            const MiniCssLayout lo = miniCssLayout(railMode);
            const bool isP1 = (st.gridOpen == 1u);
            const int side = isP1 ? 0 : 1;
            const u8 curCell = st.gridCursor < kMiniCssCount ? st.gridCursor : 0u;
            const u8 targetCostume = isP1 ? st.p1Costume : st.cpuCostume;
            const u8 maxCostume = fighterSwapMaxCostume(side);
            const bool solo = drillPracticeCpuInStandby();
            const int p1Cell = static_cast<int>(miniCssCellForRoster(st.p1Fighter));
            const int cpuCell = solo ? -1 : static_cast<int>(miniCssCellForRoster(st.cpuFighter));

            const float px = ui::style::cx(lo.panelL);
            const float py = lo.panelT;
            const float pw = ui::style::w(lo.panelR - lo.panelL);
            const float ph = lo.panelB - lo.panelT;
            const float bx = ui::style::gw(ui::style::kFibHair);
            const float by = ui::style::kFibHair;

            // 1. Batched panel frame + P+ Lab header strip + 45 cells.
            gfx::fillRect(px - bx, py - by, pw + 2.0f * bx, ph + 2.0f * by, 0x05080DF8u);
            gfx::fillGradV(px, py, pw, ph, 0x131B26F8u, 0x0C111AF8u);
            // P+ Lab slate header strip & clean 2px CRT-safe rules (no glowing cyan stripe).
            gfx::fillGradV(px, py, pw, lo.hdrH, 0x1A293AF8u, 0x121D2BF8u);
            gfx::fillRect(px, py, pw, by, 0x2C4056FFu);
            gfx::fillRect(px, py + lo.hdrH - by, pw, by, 0x2C4056FFu);

            // Side badge pill (Solo-Gold P1 vs bold Crimson CPU).
            const float hdrMid = py + lo.hdrH * 0.5f;
            const float badgeW = ui::style::gw(32.0f);
            const float badgeH = 16.0f;
            const float badgeX = px + ui::style::gw(8.0f);
            const float badgeY = hdrMid - badgeH * 0.5f;
            const gfx::Rgba cursorCol = isP1 ? 0xFFD400FFu : 0xFF424EFFu;
            const gfx::Rgba badgeBot = isP1 ? 0xC89E00FFu : 0xC4202CFFu;
            gfx::fillGradV(badgeX, badgeY, badgeW, badgeH, cursorCol, badgeBot);

            const float cw = ui::style::w(lo.cellW);
            const float ch = lo.cellH;
            const float insetX = ui::style::gw(2.0f);
            const float tabW = ui::style::gw(9.0f);
            const u8* gmKinds = miniCssGmKinds();
            for (int c = 0; c < kMiniCssCount; c++)
            {
                float vx = 0.0f, vy = 0.0f;
                miniCssCellRect(lo, c, vx, vy);
                float cx0 = ui::style::cx(vx);
                const bool focused = (c == static_cast<int>(curCell));
                const bool elig = fighterSwapCellEligible(side, gmKinds[c]);
                gfx::Rgba border = focused ? cursorCol : (elig ? 0x2C3E52FFu : 0x1A222ECCu);
                gfx::Rgba fillTop = focused ? 0x2A394BF4u : (elig ? 0x1A2432ECu : 0x10151EE0u);
                gfx::Rgba fillBot = focused ? 0x1B2635F4u : (elig ? 0x111924ECu : 0x0A0E14E0u);
                gfx::fillRect(cx0, vy, cw, ch, border);
                gfx::fillGradV(cx0 + insetX, vy + 2.0f, cw - 2.0f * insetX, ch - 4.0f, fillTop, fillBot);
                if (focused)
                {
                    gfx::fillRect(cx0 + insetX, vy + 2.0f, cw - 2.0f * insetX, 2.0f,
                                  isP1 ? 0xFFF39AFFu : 0xFF8A92FFu);
                }
                if (c == p1Cell)
                {
                    gfx::fillRect(cx0 + insetX, vy + 2.0f, tabW, 4.0f, 0xFFD400FFu);
                }
                if (c == cpuCell)
                {
                    gfx::fillRect(cx0 + cw - insetX - tabW, vy + 2.0f, tabW, 4.0f, 0xFF424EFFu);
                }
            }

            // 2. Batched live stock icons from permanent MEM2 StockFaceTex.brres.
            BrresView stockView;
            bool hasBrres = openStockBrres(stockView);
            if (hasBrres && s_net != NULL)
            {
                const float iw = ui::style::gw(lo.iconSize);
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
                    u32 tint = fighterSwapCellEligible(side, gmKinds[c]) ? 0xFFFFFFFFu : 0xFFFFFF4Du;
                    drawBoundCiQuad(*asset, GX_NEAR, cx0 + (cw - iw) * 0.5f, vy + (ch - ih) * 0.5f, iw, ih, tint,
                                    kFullQuadUv);
                }
                gfx::forgetState();
            }

            // 3. Header typography: side tag, fighter name, cast-filter tag or "Costume N / M" pill.
            float badgeScale = ui::style::scaleForCap(8.5f);
            float badgeTy = ui::style::textYForCap(hdrMid - 8.5f * 0.5f, badgeScale);
            const char* sideLbl = isP1 ? "P1" : "CPU";
            float sideW = gfx::textWidth(sideLbl, badgeScale);
            gfx::text(badgeX + (badgeW - sideW) * 0.5f, badgeTy, sideLbl, isP1 ? 0x10141CFFu : 0xFFFFFFFFu,
                      badgeScale, badgeScale);

            const FighterSwapEntry* curEntry = fighterSwapAt(miniCssRosterIndex(curCell));
            const char* fName = (curEntry != NULL && curEntry->name != NULL) ? curEntry->name : "";
            const bool curElig = curEntry == NULL || fighterSwapCellEligible(side, curEntry->gmKind);
            float nameScale = ui::style::scaleForCap(10.5f);
            float nameTy = ui::style::textYForCap(hdrMid - 10.5f * 0.5f, nameScale);

            char rightBuf[28];
            gfx::Rgba rightCol = maxCostume > 0 ? 0xFFD400FFu : 0xA8B6C8FFu;
            if (!curElig)
            {
                strcpy(rightBuf, "Not eligible in this mode");
                rightCol = 0xFF6B6BFFu;
            }
            else
            {
                snprintf(rightBuf, sizeof(rightBuf), "Costume %u / %u", static_cast<unsigned>(targetCostume + 1u),
                         static_cast<unsigned>(maxCostume + 1u));
            }
            float cosScale = ui::style::scaleForCap(8.5f);
            float cosTy = ui::style::textYForCap(hdrMid - 8.5f * 0.5f, cosScale);
            float cosW = gfx::textWidth(rightBuf, cosScale);
            float cosX = (px + pw) - ui::style::gw(8.0f) - cosW;
            float nameX = badgeX + badgeW + ui::style::gw(8.0f);
            float nameMaxW = cosX - ui::style::gw(8.0f) - nameX;
            float nameW = gfx::textWidth(fName, nameScale);
            float nameSx = (nameMaxW > 4.0f && nameW > nameMaxW && nameW > 0.0f) ? (nameScale * nameMaxW / nameW)
                                                                                 : nameScale;
            gfx::text(nameX, nameTy, fName, curElig ? 0xF4F8FCFFu : 0x8C9AB0FFu, nameSx, nameScale);
            gfx::text(cosX, cosTy, rightBuf, rightCol, cosScale, cosScale);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        void drawStockCard(float x, float y, float tw, float th, gfx::Rgba frameTop, gfx::Rgba frameBot)
        {
            float px2 = ui::style::gw(2.0f);
            float px1 = ui::style::gw(1.0f);
            gfx::fillRect(x, y, tw, th, 0x05080DF8u);
            gfx::fillGradV(x + px2, y + 2.0f, tw - 2.0f * px2, th - 4.0f, frameTop, frameBot);
            gfx::fillRect(x + 2.0f * px2, y + 4.0f, tw - 4.0f * px2, th - 8.0f, 0x05080DF0u);
            gfx::fillGradV(x + 2.0f * px2 + px1, y + 5.0f, tw - 4.0f * px2 - 2.0f * px1, th - 10.0f,
                           0x364456F8u, 0x243040F8u);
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
        if (!setupTexturedQuadGx())
        {
            return false;
        }
        drawBoundCiQuad(sheet, GX_LINEAR, x, y, w, h, rgba, uv);
        gfx::forgetState();
        return true;
    }

    void uiAssetsDrawPageOverlay(u8 pageId, bool railMode)
    {
        if (pageId == ui::pages::P_CPU
            || ui::menuScratch()[ui::kDiPickActiveScratchOffset] != 0)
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

        // Center inside the active options pane below "Apply Swap".
        // Solo standby modes (e.g. BTT) hide CPU Fighter/Costume and center a single P1 card.
        const bool solo = drillPracticeCpuInStandby();
        const int sides = solo ? 1 : 2;
        float paneCenter = railMode ? 392.0f : 315.0f;
        float topY = solo ? (railMode ? 174.0f : 186.0f) : (railMode ? 216.0f : 228.0f);
        float tileW = 54.0f;
        float tileH = 54.0f;
        float gap = 36.0f;
        float tw = ui::style::gw(tileW);
        float gapPx = ui::style::gw(gap);
        float midX = ui::style::cx(paneCenter);

        float cardX[2] = {
            solo ? (midX - tw * 0.5f) : (midX - gapPx * 0.5f - tw),
            midX + gapPx * 0.5f
        };

        // 1. Batched geometric chrome: subtle beveled P1 crimson & CPU cobalt framed cards.
        static const gfx::Rgba kFrameTop[2] = {0xF25860FFu, 0x5AB2FCFFu};
        static const gfx::Rgba kFrameBot[2] = {0xB2242CFFu, 0x2470C4FFu};
        for (int s = 0; s < sides; s++)
        {
            drawStockCard(cardX[s], topY, tw, tileH, kFrameTop[s], kFrameBot[s]);
        }

        if (!solo)
        {
            float midX = ui::style::cx(paneCenter);
            float midY = topY + tileH * 0.5f;
            const float vsCap = 11.5f;
            float vsSc = ui::style::displayScaleForCap(vsCap);
            float vsW = gfx::displayTextWidth("VS", vsSc);
            float vsY = ui::style::displayYForCap(midY - vsCap * 0.5f, vsSc);
            gfx::displayText(midX - vsW * 0.5f, vsY, "VS", 0xE6F0F8FFu, 0x8FA4B8FFu, vsSc, vsSc, 1.25f, 0x05080DF0u);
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
            solo ? NULL : resolveStockIcon(1, stockView, entries[1]->gmKind, cosIdx[1])
        };
        if (assets[0] == NULL && assets[1] == NULL)
        {
            return;
        }

        float iconW = ui::style::gw(32.0f);
        float iconH = 32.0f;
        float iconY = topY + (tileH - iconH) * 0.5f;
        if (!setupTexturedQuadGx())
        {
            return;
        }
        for (int s = 0; s < sides; s++)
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
