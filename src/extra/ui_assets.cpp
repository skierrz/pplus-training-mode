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
#include "extra/net_alloc.h"
#include "extra/ui_assets_core.h"
#include "main/gfx/draw.h"
#include "main/ui/menu.h"
#include "main/ui/pages/pages.h"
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
            kMuStockTableSize = 61,
            kStockCacheSlots = 47          // 0..1 = P1/CPU cards, 2..46 = 45-cell Mini-CSS grid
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
            StockSlotCache stockCache[kStockCacheSlots];
        };

        UiAssetsNet* s_net = NULL;
        BrresView s_activeStockView;
        bool s_stockBatchOpen = false;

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
            return (s_net != NULL && slot >= 0 && slot < kStockCacheSlots)
                       ? resolveStockIconEntry(s_net->stockCache[slot], view, gmKind, costumeIdx)
                       : NULL;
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
    }

    void uiAssetsAttach()
    {
        freeNetPtr(s_net);
        s_net = allocNetArray<UiAssetsNet>(1);
        s_stockBatchOpen = false;
        clearCaches();
    }

    void uiAssetsDetach()
    {
        s_stockBatchOpen = false;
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

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool uiAssetsStockBegin()
    {
        s_stockBatchOpen = false;
        if (s_net == NULL || !openStockBrres(s_activeStockView) || !setupTexturedQuadGx())
        {
            return false;
        }
        s_stockBatchOpen = true;
        return true;
    }

    void uiAssetsDrawStockIcon(int cacheSlot, u8 gmKind, u8 costumeIdx, float x, float y, float w, float h, u32 tint)
    {
        if (!s_stockBatchOpen)
        {
            return;
        }
        const CiAsset* asset = resolveStockIcon(cacheSlot, s_activeStockView, gmKind, costumeIdx);
        if (asset != NULL)
        {
            drawBoundCiQuad(*asset, GX_NEAR, x, y, w, h, tint, kFullQuadUv);
        }
    }

    void uiAssetsStockEnd()
    {
        if (s_stockBatchOpen)
        {
            s_stockBatchOpen = false;
            gfx::forgetState();
        }
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    void uiAssetsDrawPageOverlay(u8 pageId, bool railMode)
    {
        if (pageId == ui::pages::P_CPU
            || ui::menuScratch()[ui::kDiPickActiveScratchOffset] != 0)
        {
            diDrawCustomPickerOverlay(railMode);
        }
    }
}
}
