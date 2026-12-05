#include "extra/combo_break_rush.h"

#include <GX/GXGeometry.h>
#include <GX/GXHardware.h>
#include <GX/GXPixel.h>
#include <GX/GXTev.h>
#include <GX/GXTexture.h>
#include <GX/GXTransform.h>
#include <GX/GXTypes.h>
#include <OS/OSCache.h>
#include <cstdio>
#include <ec/ec_mgr.h>
#include <ef/ef_id.h>
#include <ft/fighter.h>
#include <gf/gf_camera.h>
#include <gf/gf_draw.h>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <gf/gf_pad_status.h>
#include <gf/gf_task.h>
#include <memory.h>
#include <mt/mt_vector.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/so_kind.h>
#include <so/so_module_accesser.h>
#include <string.h>

#define TM_COMBO_BREAK_CORE_IMPL 1
#include "extra/btt_menu.h"
#include "extra/combo_break_rush_core.h"
#include "extra/curated_isolation.h"
#include "extra/drill_practice_driver.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/pplus_collision.h"
#include "extra/stage_geom.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/pad_inmatch.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/lab.h"
#include "main/savestate/savestate.h"
#include "main/services.h"
#include "main/storage/notice.h"
#include "main/ui/hud_layout.h"
#include "main/ui/match_hud.h"
#include "main/ui/menu.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/scratch_layout.h"
#include "main/ui/style.h"
#include "shared/drill_session.h"
#include "shared/game/frame.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_bits.h"
#include "shared/interface.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/pplus_addrs.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kPartPower = 0x04,
            kPartKbg = 0x1C,
            kPartFkb = 0x20,
            kPartBkb = 0x24,
            kPartWord0 = 0x34,
            kPartWord2 = 0x3C,
            kPartGroup = 0x88,
            kPosturePos = 0x0C,
            kPorts = iface::kPadCount,
            // RSBE01 rev 2 verified addresses (doldecomp/brawl config/RSBE01_02/symbols.txt):
            kGxInitTexObjAddr = addrs::dol::kGxInitTexObj,
            kDvdConvertPathAddr = addrs::dol::kDvdConvertPathToEntrynum,
            kDvdFastOpenAddr = addrs::dol::kDvdFastOpen,
            kDvdCloseAddr = addrs::dol::kDvdClose,
            kDvdReadPrioAddr = addrs::dol::kDvdReadPrio,
            kDvdChunkBytes = 4096,       // 4 KiB read chunk (~16 sync DVD calls vs ~61)
            kDvdScratchBytes = kDvdChunkBytes + kRushLzRingSize, // 8 KiB temporary pool scratch
            kDvdMaxCompRead = 80 * 1024, // STGTARGETLv5 mip1 needs ~61 KiB, Lv1 needs ~55 KiB
            kCostumeReserve = 0x110000,
            // Brawl Heap-0 resident SFX IDs (snd/snd_id.h):
            kSfxCountdownPip = 0x000A,    // snd_se_common_Countdown
            kSfxCapsuleBreak = 0x1F7A,    // snd_se_item_Capsule_break
            kSfxPunchHitL = 0x003D,       // snd_se_common_punch_hit_l
            kSfxJustImpact = 0x000D,      // snd_se_common_JustImpact
            kSfxGuardBreak = 0x0062,      // snd_se_common_GuardBreak
            kSfxNarrationNewRec = 0x1FD2, // snd_se_narration_newrecord
            kSfxNarrationTimeup = 0x1FDC, // snd_se_narration_timeup
            kSfxNarrationFive = 0x1FE3    // snd_se_narration_five (..One = 0x1FE7)
        };

        union DvdFileInfoRaw {
            u32 align;
            u8 raw[0x3C]; // sizeof(DVDFileInfo) == 0x3C (OpenRVL DVD/dvd.h), 4-byte aligned for DI
        };

        struct RushNet {
            ComboBreakState st;
            StageGeometry geom;
            drills::Session* sess;
#if TM_TEST_TELEMETRY
            ComboBreakDebugBlock debug;
#endif
            u8* targetTex; // 8 KiB GX_TF_CMPR 128x128 mip 1 from Brawl STGTARGETLv5.PAC (active only)
            float spawnX;
            float spawnY;
            float spawnLr;
            u8 geomReady;
            u8 shapeOk;
            u8 texTried;
            u8 lastSfxOk;
            u8 lastVfxOk;
            u8 cameraMode;      // 0 = Targets (cmSubject anchor), 1 = Follow P1
            u8 spawnCaptured;   // 1 once initial regular stage spawn position is captured
            u8 stageLayoutDirty;// >0 frames remaining before post-grCollision layout reset
            u8 timeUpPhase;     // 0=live, 1=TIME! banner, 2=Results modal, 3=Mode Select beat
            u8 pausedByUs;      // 1 while game::setGameplayPaused(true) is owned by BTT TIME!
            u8 waitRelease;     // 1 until all buttons released before Results input accepts
            u8 newRecPlayed;    // 1 once "NEW RECORD!" SFX played for this run
            u8 modalAnim;       // 0..8 ease-in frames for Results overlay
            u8 lastPadType;     // gfPadType for A/B vs 2/1 glyph prompt
            u8 padFresh;        // 1 on first pad hook tick
            u8 prevConn;        // connected port bitmask
            u8 prevType[kPorts];
            u16 timeUpTicks;
            u16 padAlign;
            u32 prevHeld[kPorts];
            u32 releaseMask[kPorts];
        };

        static RushNet* s_net = NULL;

        // Direct 32-byte-aligned Heaps::Network pool alloc/free (bypasses extra's s_arena
        // bump slab so repeated mid-match OFF->ON toggles never burn arena headroom, while
        // still enforcing P+'s 0x110000 costume decompression reserve).
        u8* allocNetPool32(u32 bytes)
        {
            u32 need = (bytes + 31u) & ~31u;
            if (need == 0u) return NULL;
            game::HeapUsage u;
            u.largest = 0u;
            if (!game::heapUsage(Heaps::Network, u) || u.largest < kCostumeReserve
                || u.largest - kCostumeReserve < need)
            {
                return NULL;
            }
            void* p = gfMemoryPool::alloc(gfHeapManager::getHeap(Heaps::Network), need, 32);
            return game::isRam(p) ? static_cast<u8*>(p) : NULL;
        }

        void freeNetPool32(u8*& ptr)
        {
            if (game::isRam(ptr))
            {
                free(ptr);
            }
            ptr = NULL;
        }

        // Smooth periodic approximation for gentle 3D target yaw/shatter spin (zero libm relocs).
        void unitWave16(float phase, float& outSin, float& outCos)
        {
            float scaled = phase * 16.0f;
            int idx = f2i(scaled);
            if (scaled < 0.0f) idx--;
            float frac = scaled - i2f(idx);
            float x0, y0, x1, y1;
            unitPoint16(idx, x0, y0);
            unitPoint16(idx + 1, x1, y1);
            outCos = x0 + (x1 - x0) * frac;
            outSin = y0 + (y1 - y0) * frac;
        }

        // Streams only the first ~61 KiB of Brawl's STGTARGETLv5.PAC (fallback LV1)
        // from disc via DVDReadPrio using a temporary 8 KiB 32-byte-aligned pool scratch
        // (4 KiB chunk + 4 KiB LZ77 ring, freed before return) and extracts its 128x128
        // GX_TF_CMPR bullseye mip 1 (8 KiB) into Heaps::Network.
        bool tryLoadDiscTargetTex(const char* path, u8* outTex, u8* chunk, u8* ring, u32& outFail)
        {
            typedef s32 (*ConvertFn)(const char*);
            typedef int (*FastOpenFn)(s32, DvdFileInfoRaw*);
            typedef int (*CloseFn)(DvdFileInfoRaw*);
            typedef s32 (*ReadPrioFn)(DvdFileInfoRaw*, void*, s32, s32, s32);

            s32 entry = reinterpret_cast<ConvertFn>(kDvdConvertPathAddr)(path);
            if (entry < 0) { outFail = 3u; return false; }
            DvdFileInfoRaw fi;
            memset(&fi, 0, sizeof(fi));
            if (!reinterpret_cast<FastOpenFn>(kDvdFastOpenAddr)(entry, &fi)) { outFail = 4u; return false; }

            // OpenRVL DVDFileInfo::length sits at +0x34; DVDReadPrio panics if
            // offset > fileLen or offset + length >= fileLen + 32.
            u32 fileLen = *reinterpret_cast<const u32*>(fi.raw + 0x34);
            bool ok = false;
            if (fileLen < 256u)
            {
                outFail = 10u;
            }
            else
            {
                DCFlushRange(chunk, kDvdChunkBytes);
                s32 hdrRead = reinterpret_cast<ReadPrioFn>(kDvdReadPrioAddr)(&fi, chunk, 256, 0, 2);
                u32 streamOff = 0u, compSize = 0u;
                if (hdrRead < 160)
                {
                    outFail = 5u;
                }
                else if (!rushParseOuterArcEntry1(chunk, 256u, streamOff, compSize))
                {
                    outFail = 6u;
                }
                else if (streamOff >= fileLen || (streamOff & 3u) != 0u)
                {
                    outFail = 11u;
                }
                else
                {
                    RushTexStream st;
                    rushTexStreamInit(st, ring, outTex);
                    u32 maxAvail = fileLen - streamOff;
                    u32 limit = compSize < maxAvail ? compSize : maxAvail;
                    if (limit > static_cast<u32>(kDvdMaxCompRead)) limit = static_cast<u32>(kDvdMaxCompRead);
                    u32 pos = 0u;
                    while (pos < limit && !st.done && !st.failed)
                    {
                        u32 want = limit - pos;
                        if (want > static_cast<u32>(kDvdChunkBytes)) want = static_cast<u32>(kDvdChunkBytes);
                        u32 rdLen = (want + 31u) & ~31u;
                        if (rdLen > static_cast<u32>(kDvdChunkBytes)) rdLen = static_cast<u32>(kDvdChunkBytes);
                        u32 curOff = streamOff + pos;
                        if (curOff > fileLen || (curOff & 3u) != 0u || rdLen == 0u
                            || rdLen >= (fileLen - curOff) + 32u)
                        {
                            outFail = 12u;
                            break;
                        }
                        s32 got = reinterpret_cast<ReadPrioFn>(kDvdReadPrioAddr)(
                            &fi, chunk, static_cast<s32>(rdLen), static_cast<s32>(curOff), 2);
                        if (got <= 0) { outFail = 7u; break; }
                        u32 ugot = static_cast<u32>(got);
                        u32 feed = ugot < want ? ugot : want;
                        rushTexStreamFeed(st, chunk, feed);
                        pos += feed;
                        // A short read may leave pos unaligned for DVDReadPrio's (offset >> 2) shift.
                        if (ugot < want)
                        {
                            if (!st.done) outFail = 13u;
                            break;
                        }
                    }
                    ok = (st.done != 0u);
                    if (!ok && outFail == 0u) outFail = st.failed ? 8u : 9u;
                }
            }
            reinterpret_cast<CloseFn>(kDvdCloseAddr)(&fi);
            return ok;
        }

        void releaseTargetTex(RushNet& net)
        {
            freeNetPool32(net.targetTex);
            net.texTried = 0u;
        }

        void ensureTargetTex(RushNet& net)
        {
            if (net.targetTex != NULL || net.texTried != 0u) return;
            net.texTried = 1u;
            u8* tex = allocNetPool32(kRushTexMip1Bytes);
            if (tex == NULL)
            {
                TM_LOG("combo_break_rush: tex alloc failed (8 KiB)\n");
                return;
            }
            u8* scratch = allocNetPool32(kDvdScratchBytes);
            if (scratch == NULL)
            {
                TM_LOG("combo_break_rush: scratch alloc failed (8 KiB)\n");
                freeNetPool32(tex);
                return;
            }
            u8* chunk = scratch;
            u8* ring = scratch + kDvdChunkBytes;
            u32 fail1 = 0u, fail2 = 0u;
            bool ok = tryLoadDiscTargetTex("/stage/melee/STGTARGETLv5.PAC", tex, chunk, ring, fail1)
                      || tryLoadDiscTargetTex("/stage/melee/STGTARGETLV1.PAC", tex, chunk, ring, fail2);
            freeNetPool32(scratch);
            if (!ok)
            {
                TM_LOG("combo_break_rush: disc target tex fallback (f1=%u f2=%u)\n", fail1, fail2);
                freeNetPool32(tex);
                return;
            }
            DCFlushRange(tex, kRushTexMip1Bytes);
            GXInvalidateTexAll();
            net.targetTex = tex;
        }

        u32 loadModeBest(const RushNet& net, u8 mode)
        {
            int slot = rushBestSlotForMode(mode);
            if (slot < 0 || net.sess == NULL)
            {
                return 0u;
            }
            u16 raw = drills::getPerCharBest(net.sess, slot, drills::liveHumanGmKind());
            return drills::unpackBestDisplayValue(slot, raw);
        }

        void saveBest(RushNet& net)
        {
            int slot = rushBestSlotForMode(net.st.mode);
            if (slot < 0 || net.sess == NULL || net.st.bestScore == 0u) return;
            u16 packed = drills::packBreakTargetsBest(net.st.bestScore);
            u16 m = drills::recordPerCharBest(net.sess, slot, drills::liveHumanGmKind(), packed);
            u32 unpacked = drills::unpackBestDisplayValue(slot, m);
            if (unpacked > net.st.bestScore) net.st.bestScore = unpacked;
        }

        u8 readTimeUpAction()
        {
            return ui::menuScratch()[ui::kBttTimeUpActionScratchOffset] != 0u
                       ? static_cast<u8>(kRushTimeUpModeSelect)
                       : static_cast<u8>(kRushTimeUpResults);
        }

        void clearTimeUpState(RushNet& net)
        {
            if (net.pausedByUs != 0u)
            {
                game::setGameplayPaused(false);
                net.pausedByUs = 0u;
            }
            if (net.timeUpPhase != 0u)
            {
                ui::clearTimeUpBanner();
            }
            net.timeUpPhase = 0u;
            net.timeUpTicks = 0u;
            net.waitRelease = 0u;
            net.newRecPlayed = 0u;
            net.modalAnim = 0u;
        }

#if TM_TEST_TELEMETRY
        void syncDebug(RushNet& net)
        {
            ComboBreakDebugBlock& d = net.debug;
            const ComboBreakState& st = net.st;
            d.magic = kRushDebugMagic;
            d.version = kRushDebugVersion;
            d.mode = st.mode;
            d.active = st.mode != kRushOff ? 1 : 0;
            d.finished = st.finished;
            d.multiplier = st.multiplier;
            d.activeTargets = rushCountLive(st);
            d.stagePlatforms = net.geomReady ? static_cast<u8>(net.geom.platformCount) : 0;
            d.shapeOk = net.shapeOk;
            d.score = st.score;
            d.bestScore = st.bestScore;
            d.streak = st.streak;
            d.breaks = st.breaks;
            d.chainFrames = st.chainFrames;
            d.timerFrames = st.timerFrames;
            for (int i = 0; i < kRushMaxTargets; i++)
            {
                const RushTarget& t = st.targets[i];
                bool live = (t.active == 1);
                d.targetX[i] = live ? t.x : 0.0f;
                d.targetY[i] = live ? t.y : 0.0f;
                d.targetR[i] = live ? t.radius : 0.0f;
            }
            d.texLoaded = net.targetTex != NULL ? 1u : 0u;
            d.cpuHidden = drillPracticeCpuInStandby() ? 1u : 0u;
            d.lastSfxOk = net.lastSfxOk;
            d.lastVfxOk = net.lastVfxOk;
            d.timeUpPhase = net.timeUpPhase;
            d.timeUpAction = readTimeUpAction();
            d.newBest = st.newBest;
            d.pad2 = 0u;
        }
#else
        inline void syncDebug(RushNet&) {}
#endif

        void primaryPos(float& ox, float& oy, float& olr)
        {
            ox = oy = 0.0f;
            olr = 1.0f;
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            for (int i = 0; i < n; i++)
            {
                if (!refs[i].cpu)
                {
                    const soModuleEnumeration* m = game::fighterModules(refs[i].fighter);
                    if (m != NULL && game::isRam(m->m_postureModule))
                    {
                        const float* p = reinterpret_cast<const float*>(reinterpret_cast<u32>(m->m_postureModule) + kPosturePos);
                        ox = p[0];
                        oy = p[1];
                        olr = fighterFacing(m);
                        return;
                    }
                }
            }
        }

        void spawnBreakVfx(RushNet& net, float x, float y, bool bonus)
        {
            if (!game::isRam(g_ecMgr)) return;
            Vec3f pos(x, y, 0.0f);
            Vec3f rot(0.0f, 0.0f, 0.0f);
            float sc = bonus ? 0.72f : 0.62f;
            Vec3f scl(sc, sc, sc);
            // Non-looping resident ef_common hit & flash bursts (roll back atomically on savestate load).
            u32 h1 = g_ecMgr->setEffect(ef_ptc_common_hit_normal_a, &pos, &rot, &scl);
            u32 h2 = g_ecMgr->setEffect(ef_ptc_common_smash_flash, &pos, &rot, &scl);
            if (h1 != 0u || h2 != 0u) net.lastVfxOk = 1u;
        }

        void playBreakSfx(RushNet& net, u8 ev)
        {
            int h = -1;
            if (ev == 3u)
            {
                h = game::playSound(kSfxGuardBreak, false);
                if (h < 0) ui::menuSound(game::kSoundBack);
            }
            else
            {
                h = game::playSound(kSfxCapsuleBreak, false);
                if (h < 0) h = game::playSound(kSfxPunchHitL, false);
                if (ev == 2u)
                {
                    int m = game::playSound(kSfxJustImpact, false);
                    if (m < 0) ui::menuSound(game::kSoundOpen);
                }
                else if (h < 0)
                {
                    ui::menuSound(game::kSoundConfirm);
                }
            }
            if (h >= 0) net.lastSfxOk = 1u;
        }

        void checkAttackHits(RushNet& net, const soModuleEnumeration* m)
        {
            CollPartCursor cur;
            if (m == NULL || !collOpenModule(m->m_collisionAttackModule, kCollModAttack, cur)) return;
            int id = 0;
            while (const void* part = collNextActivePart(cur, id))
            {
                if (!rushAttackPartHasKnockback(static_cast<int>(game::wordAt(part, kPartPower)),
                                                static_cast<int>(game::wordAt(part, kPartKbg)),
                                                static_cast<int>(game::wordAt(part, kPartFkb)),
                                                static_cast<int>(game::wordAt(part, kPartBkb)),
                                                game::wordAt(part, kPartWord0),
                                                game::wordAt(part, kPartWord2)))
                {
                    continue;
                }
                const void* shape = collShapeOf(cur.coll, cur.groups, id, game::wordAt(part, kPartGroup));
                if (!game::isRam(shape) || game::byteAt(shape, kCollShapeActive) != 1) continue;
                const float* sf = static_cast<const float*>(shape);
                float r = sf[3]; // kCollShapeRadius = 0x0C
                if (!(r > 0.0f && r < 500.0f)) continue;
                if (collShapeIsCapsule(shape))
                {
                    float sc = sf[28]; // kCollCapsuleScale = 0x70
                    if (sc > 0.0f && sc < 10.0f) r *= sc;
                }
                for (int k = 0; k < kRushActiveSlots; k++)
                {
                    if (rushHitboxHitsTarget(sf, sf + 13, r, net.st.targets[k]))
                    {
                        float tx = net.st.targets[k].x;
                        float ty = net.st.targets[k].y;
                        rushBreakTarget(net.st, k);
                        spawnBreakVfx(net, tx, ty, false);
                    }
                }
            }
        }

        struct RushOwnerWalkCtx {
            RushNet* net;
            const CollFighterSlot* slots;
        };

        void visitOwnedAttackTask(const soModuleEnumeration* m, int ownerSlot, void* user)
        {
            const RushOwnerWalkCtx* ctx = static_cast<const RushOwnerWalkCtx*>(user);
            if (ownerSlot >= 0 && ownerSlot < game::kMaxFighters && ctx->slots[ownerSlot].wanted)
            {
                checkAttackHits(*ctx->net, m);
            }
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void scanHumanAttackHits(RushNet& net)
        {
            game::FighterRef refs[game::kMaxFighters];
            CollFighterSlot slots[game::kMaxFighters];
            memset(slots, 0, sizeof(slots));
            int n = game::listFighters(refs, game::kMaxFighters);
            for (int i = 0; i < n; i++)
            {
                int slotIdx = refs[i].playerNo;
                if (slotIdx >= 0 && slotIdx < game::kMaxFighters)
                {
                    collFillFighterSlot(slots[slotIdx], refs[i], !refs[i].cpu);
                }
                if (!refs[i].cpu)
                {
                    checkAttackHits(net, game::fighterModules(refs[i].fighter));
                    if (refs[i].partner != NULL && refs[i].partner != refs[i].fighter)
                    {
                        checkAttackHits(net, game::fighterModules(refs[i].partner));
                    }
                }
            }
            RushOwnerWalkCtx ctx = {&net, slots};
            collWalkCategoryTasks(gfTask::Category_Weapon, StageObject_Weapon, false, true, slots,
                                  game::kMaxFighters, visitOwnedAttackTask, &ctx);
            collWalkCategoryTasks(gfTask::Category_Item, StageObject_Item, false, true, slots,
                                  game::kMaxFighters, visitOwnedAttackTask, &ctx);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        inline void vtx3d(float x, float y, float z, gfx::Rgba col)
        {
            WGPIPE.f = x;
            WGPIPE.f = y;
            WGPIPE.f = z;
            WGPIPE.ui = col;
        }

        inline void vtx3dTex(float x, float y, float z, gfx::Rgba col, float u, float v)
        {
            WGPIPE.f = x;
            WGPIPE.f = y;
            WGPIPE.f = z;
            WGPIPE.ui = col;
            WGPIPE.f = u;
            WGPIPE.f = v;
        }

        void drawRing3d(float cx, float cy, float cz, float r, gfx::Rgba col, u8 width)
        {
            GXSetZMode(TRUE, GX_LEQUAL, FALSE);
            GXSetLineWidth(width, 0);
            GXBegin(GX_LINESTRIP, GX_VTXFMT1, 17);
            for (int i = 0; i <= 16; i++)
            {
                float ux, uy;
                unitPoint16(i, ux, uy);
                vtx3d(cx + ux * r, cy + uy * r, cz, col);
            }
            GXEnd();
        }

        void drawFilledDisc3d(float cx, float cy, float zOff, float r, gfx::Rgba col)
        {
            GXBegin(GX_TRIANGLEFAN, GX_VTXFMT1, 18);
            vtx3d(cx, cy, zOff, col);
            for (int i = 0; i <= 16; i++)
            {
                float ux, uy;
                unitPoint16(i, ux, uy);
                vtx3d(cx + ux * r, cy + uy * r, zOff, col);
            }
            GXEnd();
        }

        void drawBevelRim3d(float cx, float cy, float r, float zFront, float zBack)
        {
            const gfx::Rgba topCol = 0x465260FFu;
            const gfx::Rgba botCol = 0x121820FFu;
            GXBegin(GX_QUADS, GX_VTXFMT1, 64);
            for (int i = 0; i < 16; i++)
            {
                float u0x, u0y, u1x, u1y;
                unitPoint16(i, u0x, u0y);
                unitPoint16(i + 1, u1x, u1y);
                gfx::Rgba c = (u0y + u1y >= 0.0f) ? topCol : botCol;
                float x0 = cx + u0x * r;
                float y0 = cy + u0y * r;
                float x1 = cx + u1x * r;
                float y1 = cy + u1y * r;
                vtx3d(x0, y0, zFront, c);
                vtx3d(x0, y0, zBack, botCol);
                vtx3d(x1, y1, zBack, botCol);
                vtx3d(x1, y1, zFront, c);
            }
            GXEnd();
        }

        void drawProceduralBullseye3d(float cx, float cy, float zFront, float r)
        {
            // Fallback concentric Smash bullseye if disc texture could not be read.
            static const float kFrac[5] = {1.00f, 0.80f, 0.58f, 0.38f, 0.20f};
            const gfx::Rgba red = 0xDC1C1CFFu;
            const gfx::Rgba wht = 0xFFFFFFFFu;
            for (int k = 0; k < 5; k++)
            {
                drawFilledDisc3d(cx, cy, zFront - 0.01f * i2f(4 - k), r * kFrac[k], (k & 1) ? wht : red);
            }
        }

        void drawShatterShards3d(const RushTarget& t)
        {
            float prog = 1.0f - i2f(t.animFrames) / i2f(kRushBurstFrames);
            u32 alpha = static_cast<u32>(f2i((1.0f - prog) * 245.0f)) & 0xFFu;
            float spread = t.radius * (0.45f + prog * 1.85f);
            float gravY = -3.8f * prog * prog;
            float shardR = t.radius * (0.48f - 0.16f * prog);

            // Expanding bright break shockwave ring centered on the 2D fight plane (z = 0).
            drawRing3d(t.x, t.y, 0.0f, t.radius * (0.95f + prog * 1.45f), 0xFFF4E000u | alpha, 16);

            // 6 flying tumbling Smash bullseye shards (alternating crimson/white wedges).
            GXSetZMode(TRUE, GX_LEQUAL, FALSE);
            GXBegin(GX_TRIANGLES, GX_VTXFMT1, 18);
            for (int s = 0; s < 6; s++)
            {
                float dirX, dirY;
                unitPoint16((s * 3 + 1) & 15, dirX, dirY);
                float spinS, spinC;
                unitWave16(prog * 1.4f + i2f(s) * 0.17f, spinS, spinC);
                float sx = t.x + dirX * spread;
                float sy = t.y + dirY * spread + gravY;
                float sz = (s & 1 ? 0.45f : -0.45f) * prog;
                gfx::Rgba col = ((s & 1) == 0 ? 0xE0202000u : 0xFFFFFF00u) | alpha;
                vtx3d(sx + spinC * shardR, sy + spinS * shardR, sz, col);
                vtx3d(sx - spinS * shardR * 0.85f, sy + spinC * shardR * 0.85f, sz + 0.15f, col);
                vtx3d(sx - spinC * shardR * 0.5f, sy - spinS * shardR * 0.65f, sz - 0.15f, 0x1A202800u | alpha);
            }
            GXEnd();
            GXSetZMode(TRUE, GX_LEQUAL, TRUE);
        }
        void warpP1ToRegularSpawn(RushNet& net, float& outX, float& outY)
        {
            if (!net.geomReady && queryStageGeometry(net.geom, true, true))
            {
                net.geomReady = 1;
            }
            float sx = 0.0f;
            float sy = 0.0f;
            float slr = 1.0f;
            if (net.spawnCaptured != 0u)
            {
                sx = net.spawnX;
                sy = net.spawnY;
                slr = net.spawnLr;
            }
            else if (net.geomReady && net.geom.floor.valid)
            {
                sx = 0.5f * (net.geom.floor.leftX + net.geom.floor.rightX);
                sy = net.geom.floor.centerY;
            }
            float hitY = sy;
            if (rayCheckGround(sx, sy + 12.0f, 40.0f, hitY, false))
            {
                sy = hitY;
            }
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            game::FighterRef hmnRef, cpuRef;
            bool haveHmn = false, haveCpu = false;
            if (findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu) && haveHmn)
            {
                // warpGroundClean already restores grounded LA-Basic[1]=0 and zeroes damage;
                // never call airborne refreshAirResources(..., false) after a grounded warp.
                warpGroundClean(hmnRef, sx, sy, false, 0.0f, slr, true);
            }
            outX = sx;
            outY = sy;
        }

        void syncBttIsolation(u8 mode);

        void rushRestartRun(RushNet& net, u8 mode, bool playSfx, bool saveOldBest = true)
        {
            bool wasActive = net.st.mode != kRushOff;
            if (wasActive && saveOldBest)
            {
                saveBest(net);
            }
            clearTimeUpState(net);
            net.stageLayoutDirty = 0u;
            u8 clean = mode < kRushModeCount ? mode : static_cast<u8>(kRushOff);
            if (clean == kRushOff)
            {
                rushInit(net.st, kRushOff, 0u, game::frameCounter() ^ 0x9E3779B9u);
                if (wasActive)
                {
                    if (ui::pages::practiceMenuState()->activeDrill == drills::kDrillComboBreakRush)
                    {
                        ui::pages::practiceMenuState()->activeDrill = static_cast<u8>(drills::kDrillNone);
                    }
                    drillPracticeSetExternalStandby(false);
                    syncBttIsolation(kRushOff);
                    releaseTargetTex(net);
                }
                syncDebug(net);
                return;
            }
            u32 best = loadModeBest(net, clean);
            rushInit(net.st, clean, best, game::frameCounter() ^ 0x9E3779B9u);
            ui::pages::practiceMenuState()->activeDrill = static_cast<u8>(drills::kDrillComboBreakRush);
            ui::pages::practiceMenuState()->mode = static_cast<u8>(clean >= 1u && clean <= 3u ? (clean - 1u) : 1u);
            ensureTargetTex(net);
            drillPracticeSetExternalStandby(true);
            syncBttIsolation(clean);
            stageGeomReset();
            if (queryStageGeometry(net.geom, true, true))
            {
                net.geomReady = 1;
            }
            float sx = 0.0f, sy = 0.0f;
            warpP1ToRegularSpawn(net, sx, sy);
            for (int i = 0; i < kRushActiveSlots; i++)
            {
                rushSpawnOne(net.st, i, net.geom, sx, sy);
            }
            bttMenuSyncState(clean, net.cameraMode);
            syncDebug(net);
            if (playSfx)
            {
                ui::menuSound(game::kSoundConfirm);
            }
        }

        void bttOnModeChanged(u8 rushMode)
        {
            RushNet* const net = s_net;
            if (net == NULL)
            {
                return;
            }
            rushRestartRun(*net, rushMode, false);
        }

        void bttOnCameraChanged(u8 camMode)
        {
            if (s_net != NULL)
            {
                s_net->cameraMode = camMode != 0u ? 1u : 0u;
            }
        }

        void bttOnRestartRun()
        {
            if (s_net != NULL && s_net->st.mode != kRushOff)
            {
                rushRestartRun(*s_net, s_net->st.mode, true);
            }
        }

        void bttOnResetSettings()
        {
            RushNet* const net = s_net;
            if (net == NULL)
            {
                return;
            }
            net->cameraMode = 0u;
            ui::menuScratch()[ui::kBttTimeUpActionScratchOffset] = static_cast<u8>(kRushTimeUpResults);
            curatedIsolationResetLayer2(main::settings());
            main::settings().general.gameSpeed = 0;
            main::settings().general.frameAdvance = 0;
            rushRestartRun(*net, static_cast<u8>(kRushDefaultMode), false);
            main::extraStageOptionsChanged();
            lab::frameAdvanceChanged();
            storage::notice(storage::kNoticeOk, "BTT settings reset (Home Lab & PBs kept)");
        }

        static const BttMenuCallbacks kBttCallbacks = {
            bttOnModeChanged,
            bttOnCameraChanged,
            bttOnRestartRun,
            bttOnResetSettings
        };

        u32 bttIsolationAllowFlags(u8 mode)
        {
            u32 flags = kCuratedAllowStageOptions | kCuratedResetLayer2;
            if (mode == kRushFree)
            {
                flags |= kCuratedAllowGameSpeed;
            }
            return flags;
        }

        void syncBttIsolation(u8 mode)
        {
            if (mode != kRushOff)
            {
                u32 allow = bttIsolationAllowFlags(mode);
                if (!curatedIsolationIsActive())
                {
                    if (!curatedIsolationEnterRuntime(allow))
                    {
                        return;
                    }
                }
                else
                {
                    curatedIsolationUpdateAllowRuntime(allow);
                }
                savestate::setModeBlocked(true);
                bool newly = bttMenuInstall(&kBttCallbacks, mode, s_net != NULL ? s_net->cameraMode : 0u);
                if (newly)
                {
                    lab::resetMenuState();
                }
                lab::frameAdvanceChanged();
            }
            else
            {
                bool was = bttMenuUninstall();
                savestate::setModeBlocked(false);
                curatedIsolationExitRuntime();
                if (was)
                {
                    lab::resetMenuState();
                }
            }
        }
    }

    void comboBreakRushAttach()
    {
        TM_STATIC_ASSERT(kRushBestSlot == drills::kDrillComboBreakRush, tm_rush_best_slot_matches_drill_id);
        TM_STATIC_ASSERT(kRushBestSlot30 == drills::kBestSlotBreakTargets30, tm_rush_best_slot30_matches);
        freeNetPtr(s_net);
        RushNet* const net = allocNetArray<RushNet>(1);
        s_net = net;
        if (net == NULL) return;
        net->sess = drills::sessionIn(main::services().settings());
        net->shapeOk = collShapeSupported() ? 1 : 0;
        net->padFresh = 1u;
#if TM_TEST_TELEMETRY
        net->debug.cmdMode = kRushCmdIdle;
#endif
        u8 startMode = (net->sess != NULL && net->sess->drill == drills::kDrillComboBreakRush)
                           ? static_cast<u8>(kRushDefaultMode)
                           : static_cast<u8>(kRushOff);
        u32 best = startMode != kRushOff ? loadModeBest(*net, startMode) : 0u;
        rushInit(net->st, startMode, best, 0x9E3779B9u);
        if (startMode != kRushOff)
        {
            if (net->sess != NULL) net->sess->drillRan = 1;
            ui::pages::practiceMenuState()->activeDrill = static_cast<u8>(drills::kDrillComboBreakRush);
            ui::pages::practiceMenuState()->mode = static_cast<u8>(startMode - 1u);
            ensureTargetTex(*net);
            drillPracticeSetExternalStandby(true);
            syncBttIsolation(startMode);
        }
        syncDebug(*net);
#if TM_TEST_TELEMETRY
        TM_LOG("combo_break_rush: debug block at %08x\n", reinterpret_cast<u32>(&net->debug));
#endif
    }

    void comboBreakRushDetach()
    {
        RushNet* const net = s_net;
        if (net != NULL)
        {
            bool wasActive = net->st.mode != kRushOff;
            clearTimeUpState(*net);
            if (wasActive)
            {
                saveBest(*net);
                if (ui::pages::practiceMenuState()->activeDrill == drills::kDrillComboBreakRush)
                {
                    ui::pages::practiceMenuState()->activeDrill = static_cast<u8>(drills::kDrillNone);
                }
                drillPracticeSetExternalStandby(false);
                syncBttIsolation(kRushOff);
            }
            releaseTargetTex(*net);
        }
        freeNetPtr(s_net);
    }

    void comboBreakRushReset()
    {
        RushNet* const net = s_net;
        if (net != NULL && net->st.mode != kRushOff)
        {
            rushRestartRun(*net, net->st.mode, false);
        }
    }

    void comboBreakRushSetActive(u8 mode)
    {
        RushNet* const net = s_net;
        if (net == NULL) return;
        rushRestartRun(*net, mode, false);
    }

    void comboBreakRushOnStageLayoutChanged()
    {
        RushNet* const net = s_net;
        if (net == NULL || net->st.mode == kRushOff)
        {
            return;
        }
        // Defer 2 live frames so Brawl's grCollision task updates moving-platform
        // matrices before we re-query StageGeometry and respawn targets.
        net->geomReady = 0u;
        net->spawnCaptured = 0u;
        net->stageLayoutDirty = 2u;
    }

    bool comboBreakRushActive()
    {
        return s_net != NULL && s_net->st.mode != kRushOff;
    }

    bool comboBreakRushModalOpen()
    {
        return s_net != NULL && s_net->st.mode != kRushOff && s_net->timeUpPhase != 0u;
    }

    bool comboBreakRushCameraEnabled()
    {
        return s_net != NULL && s_net->st.mode != kRushOff && s_net->cameraMode == 0u;
    }

    bool comboBreakRushCameraGoal(float& outX, float& outY)
    {
        if (!comboBreakRushCameraEnabled())
        {
            return false;
        }
        return rushCameraGoal(s_net->st, outX, outY);
    }

    void comboBreakRushPrepareSwap()
    {
        RushNet* const net = s_net;
        if (net != NULL && net->st.mode != kRushOff)
        {
            clearTimeUpState(*net);
            saveBest(*net);
            net->st.bestScore = 0u;
            net->st.startBestScore = 0u;
        }
    }

    void comboBreakRushOnFighterSwap()
    {
        RushNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        if (net->st.mode == kRushOff)
        {
            net->st.bestScore = 0u;
            syncDebug(*net);
            return;
        }
        rushRestartRun(*net, net->st.mode, false, false);
    }

    u32 comboBreakRushHook(u32 phase, gfPadStatus* pads)
    {
        RushNet* const net = s_net;
        if (net == NULL || net->st.mode == kRushOff || pads == NULL)
        {
            return 0u;
        }
        // Defer TIME!/Results ticking and input capture while Brawl's native
        // Training pause or the Lab Menu is open (otherwise match.paused hides
        // the Results modal while our hook would still swallow all pad input).
        if (game::matchState().paused || lab::menuOpen())
        {
            net->padFresh = 1u;
            return 0u;
        }
        if (phase == iface::kPadsSystem)
        {
            bool anyHeld = false;
            bool sawConn = false;
            int act = 0;
            for (int i = 0; i < kPorts; i++)
            {
                gfPadStatus& p = pads[i];
                bool conn = game::padConnectedInMatch(i, p);
                u8 bit = static_cast<u8>(1u << i);
                u32 ct = conn ? static_cast<u32>(p.m_controllerType) : 0u;
                bool same = !net->padFresh && conn && (net->prevConn & bit) != 0u && ct == net->prevType[i];
                u32 held = conn ? p.m_buttonsCurrentFrame.bits : 0u;
                u32 pr = same ? (held & ~net->prevHeld[i]) : 0u;
                net->prevHeld[i] = held;
                net->prevType[i] = static_cast<u8>(ct);
                if (conn) net->prevConn |= bit;
                else net->prevConn &= static_cast<u8>(~bit);
                net->releaseMask[i] = same ? (net->releaseMask[i] & held) : 0u;
                if (conn && held) anyHeld = true;
                if (conn && !sawConn)
                {
                    sawConn = true;
                    net->lastPadType = static_cast<u8>(ct);
                }
                if (net->timeUpPhase == 2u && !net->waitRelease && !act && pr)
                {
                    act = (pr & game::kPadA) ? 1 : (pr & game::kPadB) ? 2 : 0;
                    if (act) net->lastPadType = static_cast<u8>(ct);
                }
            }
            net->padFresh = 0u;

            if (net->timeUpPhase != 0u)
            {
                if (net->timeUpTicks < 6000u) net->timeUpTicks++;
                u8 action = readTimeUpAction();
                if (net->timeUpPhase == 1u)
                {
                    if ((!ui::timeUpBannerActive() && net->timeUpTicks >= 18u) || net->timeUpTicks >= 64u)
                    {
                        ui::clearTimeUpBanner();
                        if (net->st.newBest != 0u && net->newRecPlayed == 0u)
                        {
                            game::playSound(kSfxNarrationNewRec, false);
                            net->newRecPlayed = 1u;
                        }
                        net->timeUpPhase = (action == kRushTimeUpModeSelect) ? 3u : 2u;
                        net->timeUpTicks = 0u;
                        net->waitRelease = 1u;
                        net->modalAnim = 0u;
                    }
                }
                else if (net->timeUpPhase == 2u)
                {
                    if (net->waitRelease && !anyHeld)
                    {
                        net->waitRelease = 0u;
                    }
                    else if (act)
                    {
                        memcpy(net->releaseMask, net->prevHeld, sizeof(net->releaseMask));
                        lab::latchButtonsUntilReleased(pads);
                        if (act == 1)
                        {
                            rushRestartRun(*net, net->st.mode, true);
                        }
                        else
                        {
                            clearTimeUpState(*net);
                            if (net->sess != NULL) net->sess->drillRan = 1;
                            ui::menuSound(game::kSoundBack);
                            lab::exitMatch();
                        }
                    }
                }
                else if (net->timeUpPhase == 3u)
                {
                    if (net->timeUpTicks >= 60u)
                    {
                        clearTimeUpState(*net);
                        if (net->sess != NULL) net->sess->drillRan = 1;
                        lab::exitMatch();
                    }
                }
                syncDebug(*net);
            }
        }
        else if (phase == iface::kPadsGame)
        {
            bool m = net->timeUpPhase != 0u;
            if (m != (net->pausedByUs != 0u))
            {
                game::setGameplayPaused(m);
                net->pausedByUs = m ? 1u : 0u;
            }
            if (m)
            {
                game::trackerStepRuns(false);
            }
        }

        bool modal = net->timeUpPhase != 0u;
        for (int i = 0; i < kPorts; i++)
        {
            u32 mask = modal ? 0xFFFFFFFFu : net->releaseMask[i];
            if (mask)
            {
                gfPadStatus& p = pads[i];
                game::clearPadBits(p, mask);
                if (modal)
                {
                    p.m_lTriggerAnalog = p.m_rTriggerAnalog = 0;
                    p.m_stickX = p.m_stickY = 0;
                    p.m_subStickX = p.m_subStickY = 0;
                }
            }
        }
        return modal ? 1u : 0u;
    }

    void comboBreakRushFrame()
    {
        if (s_net == NULL) return;
        RushNet& net = *s_net;
        int curSlot = rushBestSlotForMode(net.st.mode);
        if (curSlot >= 0 && net.sess != NULL && net.sess->resetBestsPending != 0u && net.st.bestScore > 0u
            && drills::getPerCharBest(net.sess, curSlot, drills::liveHumanGmKind()) == 0u)
        {
            net.st.bestScore = 0u;
            net.st.startBestScore = 0u;
            net.st.newBest = 0u;
        }
#if TM_TEST_TELEMETRY
        u8 cmd = net.debug.cmdMode;
        if (cmd != kRushCmdIdle)
        {
            net.debug.cmdMode = kRushCmdIdle;
            if (cmd < kRushModeCount)
            {
                rushRestartRun(net, cmd, false);
            }
            else if (cmd == kRushCmdSnapTarget && net.st.mode != kRushOff)
            {
                float fx, fy, flr;
                primaryPos(fx, fy, flr);
                RushTarget& t = net.st.targets[0];
                t.x = fx + 10.0f * flr;
                t.y = fy + 8.5f;
                t.radius = 4.8f;
                t.active = 1;
                t.tier = 0;
                t.animFrames = 12;
                t.cooldown = 0;
            }
            else if (cmd == kRushCmdForceFinish && net.st.mode != kRushOff && net.st.mode != kRushFree
                     && !net.st.finished && net.timeUpPhase == 0u)
            {
                net.st.timerFrames = 1u;
            }
        }
#endif
        if (net.st.mode == kRushOff || net.timeUpPhase != 0u)
        {
            syncDebug(net);
            return;
        }

        if (net.stageLayoutDirty > 0u)
        {
            net.stageLayoutDirty--;
            if (net.stageLayoutDirty == 0u)
            {
                rushRestartRun(net, net.st.mode, false);
                return;
            }
        }

        bool needSpawnGeom = false;
        for (int i = 0; i < kRushActiveSlots; i++)
        {
            if (net.st.targets[i].active == 0 && net.st.targets[i].cooldown == 0)
            {
                needSpawnGeom = true;
                break;
            }
        }
        if ((!net.geomReady || needSpawnGeom || (net.st.tickCount % 12u) == 0u)
            && queryStageGeometry(net.geom, needSpawnGeom, true))
        {
            net.geomReady = 1;
        }
        float fx, fy, flr;
        primaryPos(fx, fy, flr);
        if (net.spawnCaptured == 0u && net.geomReady && !isOffstageGeom(net.geom, fx, fy, 4.0f))
        {
            net.spawnX = fx;
            net.spawnY = fy;
            net.spawnLr = flr;
            net.spawnCaptured = 1u;
        }

        u16 prevTimer = net.st.timerFrames;
        u8 prevFinished = net.st.finished;
        rushStepFrame(net.st, net.geom, fx, fy);

        if (net.st.mode != kRushFree && !net.st.finished && prevTimer > net.st.timerFrames
            && net.st.timerFrames > 0u && net.st.timerFrames <= 300u && (net.st.timerFrames % 60u) == 0u)
        {
            u32 secs = static_cast<u32>(net.st.timerFrames) / 60u;
            if (secs >= 1u && secs <= 5u)
            {
                game::playSound(kSfxNarrationFive + (5u - secs), false);
                game::playSound(kSfxCountdownPip, false);
            }
        }

        if (!net.st.finished && net.shapeOk)
        {
            scanHumanAttackHits(net);
        }

        if (prevFinished == 0u && net.st.finished != 0u)
        {
            saveBest(net);
            ui::triggerTimeUpBanner();
            int h = game::playSound(kSfxNarrationTimeup, false);
            if (h >= 0) net.lastSfxOk = 1u;
            else game::playSound(kSfxGuardBreak, false);
            net.timeUpPhase = 1u;
            net.timeUpTicks = 0u;
            net.waitRelease = 1u;
            net.newRecPlayed = 0u;
            net.modalAnim = 0u;
            net.st.hitEvent = 0u;
        }
        else if (net.st.hitEvent != 0)
        {
            playBreakSfx(net, net.st.hitEvent);
            saveBest(net);
        }
        syncDebug(net);
    }

    void comboBreakRushDraw3d(const game::MatchState& match)
    {
        if (s_net == NULL || s_net->st.mode == kRushOff || !match.running || match.paused || lab::menuOpen()) return;
        gfCameraManager* camMgr = beginWorld3dPass();
        if (camMgr == NULL) return;
        RushNet& net = *s_net;

        float rads[kRushActiveSlots];
        const float zFront = 0.0f;
        const float zBack = -0.50f;

        // Pass 1: Static front-facing 3D target rims, fallback faces, and shatter shards
        // depth-tested against Brawl's EFB on the 2D fight plane (z in [-0.50, 0.00]).
        GXSetZMode(TRUE, GX_LEQUAL, TRUE);
        for (int i = 0; i < kRushActiveSlots; i++)
        {
            const RushTarget& t = net.st.targets[i];
            rads[i] = t.radius * (t.animFrames < 8 ? (0.4f + 0.075f * i2f(t.animFrames)) : 1.0f);
            if (t.active == 1)
            {
                drawFilledDisc3d(t.x, t.y, zBack, rads[i] * 1.03f, 0x161D26FFu);
                drawBevelRim3d(t.x, t.y, rads[i] * 1.03f, zFront, zBack);
                if (net.targetTex == NULL)
                {
                    drawProceduralBullseye3d(t.x, t.y, zFront, rads[i]);
                }
            }
            else if (t.active == 2)
            {
                drawShatterShards3d(t);
            }
        }

        // Pass 2: Real Brawl STGTARGET CMPR 128x128 bullseye mapped onto each live front face at z = 0.
        if (net.targetTex != NULL)
        {
            typedef void (*GxInitTexObjFn)(GXTexObj*, void*, u16, u16, GXTexFmt, GXTexWrapMode, GXTexWrapMode, GXBool);
            gfDrawSetVtxPosColorTexPrimEnvironment();
            GXSetCullMode(GX_CULL_NONE);
            GXLoadPosMtxImm(*reinterpret_cast<const Mtx*>(&camMgr->m_cameras[0]), GX_PNMTX0);
            GXSetZMode(TRUE, GX_LEQUAL, TRUE);
            GXSetZCompLoc(FALSE);
            GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_ALWAYS, 0);
            GXSetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
            GXSetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);

            GXTexObj texObj;
            reinterpret_cast<GxInitTexObjFn>(kGxInitTexObjAddr)(&texObj, net.targetTex, kRushTexWidth, kRushTexHeight,
                                                                GX_TF_CMPR, GX_CLAMP, GX_CLAMP, FALSE);
            GXInitTexObjLOD(&texObj, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, FALSE, FALSE, GX_ANISO_1);
            GXLoadTexObj(&texObj, GX_TEXMAP0);
            // Overwriting GX_TEXMAP0 invalidates Brawl's ms::CharWriter static font texture cache.
            *reinterpret_cast<volatile u32*>(addrs::dol::kCharWriterTexCache) = GX_TEXMAP_NULL;

            for (int i = 0; i < kRushActiveSlots; i++)
            {
                const RushTarget& t = net.st.targets[i];
                if (t.active != 1) continue;
                const gfx::Rgba tint = 0xFFFFFFFFu;
                float r = rads[i];
                GXBegin(GX_TRIANGLEFAN, GX_VTXFMT1, 18);
                vtx3dTex(t.x, t.y, zFront, tint, 0.5f, 0.5f);
                for (int k = 0; k <= 16; k++)
                {
                    float ux, uy;
                    unitPoint16(k, ux, uy);
                    // Radius 0.455 samples the outer crimson ring cleanly inside the circular disc.
                    vtx3dTex(t.x + ux * r, t.y + uy * r, zFront, tint, 0.5f + ux * 0.455f, 0.5f - uy * 0.455f);
                }
                GXEnd();
            }
            gfx::forgetState();
            gfx::prepare();
        }

        // Pass 3: Crisp front bevel rim outline for 480i CRT readability against bright skies.
        for (int i = 0; i < kRushActiveSlots; i++)
        {
            const RushTarget& t = net.st.targets[i];
            if (t.active != 1) continue;
            drawRing3d(t.x, t.y, zFront + 0.02f, rads[i] * 1.02f, 0x0B121AF0u, 12);
        }

        endWorld3dPass(camMgr, true);
#if TM_TEST_TELEMETRY
        net.debug.draw3dCalls++;
#endif
    }

    namespace {
#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void fillGradH(float x, float y, float w, float h, gfx::Rgba leftCol, gfx::Rgba rightCol)
        {
            gfx::prepare();
            GXBegin(GX_QUADS, GX_VTXFMT1, 4);
            gfx::vertex(x, y, leftCol);
            gfx::vertex(x + w, y, rightCol);
            gfx::vertex(x + w, y + h, rightCol);
            gfx::vertex(x, y + h, leftCol);
            GXEnd();
        }

        gfx::Rgba brAlpha(gfx::Rgba c, float a)
        {
            return ui::style::scaleAlpha(c, a);
        }

        float drawArcadeNum(float x, float capY, const char* s, gfx::Rgba top, gfx::Rgba bot, float cap, float alpha,
                            int align)
        {
            float sc = ui::style::displayScaleForCap(cap);
            float w = gfx::displayTextWidth(s, sc);
            if (align == 1) x -= w * 0.5f;
            else if (align == 2) x -= w;
            gfx::displayText(x, ui::style::displayYForCap(capY, sc), s, brAlpha(top, alpha), brAlpha(bot, alpha), sc,
                             sc, 1.35f, brAlpha(kHudOutlineEdge, alpha));
            return w;
        }

        // Full-width Stadium Scoreboard Ribbon: frameless arcade broadcast banner with
        // Solo-Gold top rail, P+ Teal bottom rail, giant DisplayFont score, and 3-column stats.
        void drawBttResultsOverlay(const RushNet& net, float alpha)
        {
            using namespace ui::style;
            const ComboBreakState& st = net.st;
            const float xs = ui::layout::xsOf(gfx::widescreen());
            const float ribY = 144.0f, ribH = 176.0f, statTop = ribY + 104.0f;
            const float colSpan = 360.0f * xs, colLeft = 320.0f - colSpan * 0.5f, colW = colSpan / 3.0f;

            gfx::fillRect(0.0f, 0.0f, 640.0f, 480.0f, brAlpha(0x0509109Cu, alpha));
            gfx::fillGradV(0.0f, ribY, 640.0f, ribH, brAlpha(0x0A121EE8u, alpha), brAlpha(0x060A12F0u, alpha));
            gfx::fillRect(0.0f, ribY, 640.0f, 2.5f, brAlpha(0xFFCA3AFFu, alpha));
            gfx::fillRect(0.0f, ribY + ribH - 2.5f, 640.0f, 2.5f, brAlpha(0x1AD2B4FFu, alpha));
            gfx::Rgba ruleCol = brAlpha(0xDCE8F434u, alpha);
            gfx::fillRect(colLeft, statTop - 6.0f, colSpan, 1.0f, ruleCol);
            gfx::fillRect(colLeft + colW, statTop + 2.0f, xs, 30.0f, ruleCol);
            gfx::fillRect(colLeft + colW * 2.0f, statTop + 2.0f, xs, 30.0f, ruleCol);

            char buf[32];
            drawOutlinedCapCenter(320.0f, ribY + 14.0f,
                                  st.mode == kRushTimed30 ? "BREAK THE TARGETS! 30S" : "BREAK THE TARGETS! 60S",
                                  0x1AD2B4FFu, 10.5f, 0.0f, alpha);
            snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(st.score));
            drawArcadeNum(320.0f, ribY + 34.0f, buf, st.newBest ? 0xFFF090FFu : 0xFFFFFFFFu,
                          st.newBest ? 0xF59E0BFFu : 0xB8CEE2FFu, 34.0f, alpha, 1);
            if (st.newBest)
            {
                drawOutlinedCapCenter(320.0f, ribY + 76.0f, "NEW PERSONAL BEST!", kHudGold, 10.0f, 0.0f, alpha);
            }

            static const char* const kColLabels[3] = {"PERSONAL BEST", "TARGETS", "BEST CHAIN"};
            const u32 vals[3] = {st.bestScore, st.breaks, st.bestStreak};
            for (int c = 0; c < 3; c++)
            {
                float cx = colLeft + (i2f(c) + 0.5f) * colW;
                drawOutlinedCapCenter(cx, statTop + 2.0f, kColLabels[c], kHudTextLabel, 8.5f, 0.0f, alpha);
                snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(vals[c]));
                bool gld = (c == 0 && st.newBest != 0u);
                drawArcadeNum(cx, statTop + 16.0f, buf, gld ? 0xFFF090FFu : 0xFFFFFFFFu,
                              gld ? 0xF59E0BFFu : 0xB8CEE2FFu, 14.0f, alpha, 1);
            }

            const char* foot = net.timeUpPhase == 3u
                                   ? "Returning to Mode Select..."
                                   : (net.lastPadType == gfPadType::WIIMOTE ? "2 Play Again   1 Mode Select"
                                                                            : "A Play Again   B Mode Select");
            drawOutlinedCapCenter(320.0f, ribY + ribH + 14.0f, foot, kHudTextValue, kTypeMeta, 0.0f, alpha);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
    }

    void comboBreakRushDraw(const game::MatchState& match)
    {
        RushNet* const net = s_net;
        if (net == NULL || net->st.mode == kRushOff || !match.running || match.paused || lab::menuOpen()
            || gfx::lineHeight(0.5f) <= 0.0f)
        {
            return;
        }
        const ComboBreakState& st = net->st;
        if (st.mode != kRushFree && !st.finished && st.timerFrames > 0u && st.timerFrames <= 300u)
        {
            ui::showMatchCountdown(static_cast<s32>(st.timerFrames));
        }
        if (net->timeUpPhase >= 2u)
        {
            if (net->modalAnim < 8u) net->modalAnim++;
            float alpha = ui::style::easeOutCubic(i2f(net->modalAnim) * 0.125f);
            drawBttResultsOverlay(*net, alpha);
#if TM_TEST_TELEMETRY
            net->debug.draw2dCalls++;
#endif
            return;
        }

        // Split Broadcast Corners / Open Top-Center Sky:
        // Keeps the entire upper-center target airspace (x = 200..440) 100% open while
        // anchoring feathered arcade corner wings inside the 5% CRT safe margin.
        const bool wide = gfx::widescreen();
        const float xs = ui::layout::xsOf(wide);
        const float topY = 26.0f;
        const float wingH = 44.0f;
        const float leftEdge = 34.0f;
        const float rightEdge = 606.0f;
        const float barW = 3.0f * xs;
        const float leftScrimW = 186.0f * xs;
        const float rightScrimW = 148.0f * xs;
        const float lx = leftEdge + barW + 6.0f * xs;
        const float rx = rightEdge - barW - 6.0f * xs;

        const bool timed = (st.mode != kRushFree);
        unsigned secs = timed ? ((static_cast<unsigned>(st.timerFrames) + 59u) / 60u) : 0u;
        const bool urgent = timed && (st.finished || secs <= 5u);

        // Pass 1: feathered corner scrim wings + vertical accent bars + crisp chain decay track.
        fillGradH(leftEdge, topY, leftScrimW, wingH, 0x070C14DCu, 0x070C1400u);
        gfx::fillRect(leftEdge, topY, barW, wingH, st.newBest != 0u ? 0xFFE052FFu : 0xFFCA3AFFu);

        fillGradH(rightEdge - rightScrimW, topY, rightScrimW, wingH, 0x070C1400u, 0x070C14DCu);
        gfx::fillRect(rightEdge - barW, topY, barW, wingH, urgent ? 0xFF4D5EFFu : 0x1AD2B4FFu);

        // Crisp 3.5px chain decay bar directly beneath the hero score.
        const float chainW = 132.0f * xs;
        const float chainY = topY + 25.0f;
        gfx::fillRect(lx - xs, chainY - 1.0f, chainW + 2.0f * xs, 5.5f, 0x04070CD8u);
        gfx::fillRect(lx, chainY, chainW, 3.5f, 0x263446B8u);
        if (st.chainFrames > 0)
        {
            float fw = chainW * i2f(st.chainFrames) / i2f(kRushChainMaxFrames);
            gfx::Rgba fillCol = st.multiplier >= 7 ? kHudRed : (st.multiplier >= 4 ? kHudGold : kHudGreen);
            gfx::fillRect(lx, chainY, fw, 3.5f, fillCol);
            if (fw >= 2.5f * xs)
            {
                gfx::fillRect(lx + fw - 2.0f * xs, chainY, 2.0f * xs, 3.5f, 0xFFFFFFE8u);
            }
        }

        // Pass 2: batched arcade typography (DisplayFont score/multiplier/clock + crisp outlined meta).
        char buf[36];
        const float metaSc = ui::style::scaleForCap(9.0f);
        snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(st.score));
        float sw = drawArcadeNum(lx, topY + 2.5f, buf, st.newBest != 0u ? 0xFFF090FFu : 0xFFFFFFFFu,
                                 st.newBest != 0u ? 0xF59E0BFFu : 0xB8CEE2FFu, 19.0f, 1.0f, 0);

        snprintf(buf, sizeof(buf), "x%u", static_cast<unsigned>(st.multiplier));
        int tier = st.multiplier >= 7 ? 3 : (st.multiplier >= 4 ? 2 : (st.multiplier >= 2 ? 1 : 0));
        static const gfx::Rgba kMultTop[4] = {0xB8C6D6FFu, 0x7CF4A8FFu, 0xFFF090FFu, 0xFF7B85FFu};
        static const gfx::Rgba kMultBot[4] = {0x7A8CA0FFu, 0x16A34AFFu, 0xEA8C00FFu, 0xDC2626FFu};
        drawArcadeNum(lx + sw + 7.0f * xs, topY + 7.5f, buf, kMultTop[tier], kMultBot[tier], 13.0f, 1.0f, 0);

        gfx::Rgba metaCol = st.newBest != 0u ? kHudGold : 0xDCE8F4FFu;
        const char* leftFmt = !timed ? "BREAKS %u  CHAIN %u"
                                     : (st.newBest != 0u ? "NEW BEST %u" : (st.bestScore > 0u ? "BEST %u  CHAIN %u" : "BEST --  CHAIN %u"));
        u32 arg1 = !timed ? st.breaks : (st.bestScore > 0u ? st.bestScore : st.streak);
        snprintf(buf, sizeof(buf), leftFmt, static_cast<unsigned>(arg1), static_cast<unsigned>(st.streak));
        drawOutlinedText(lx, ui::style::textYForCap(topY + 32.0f, metaSc), buf, metaCol, metaSc, metaSc);

        gfx::Rgba cTop = !timed ? 0x7CF4E0FFu : (urgent ? 0xFF8892FFu : 0xFFFFFFFFu);
        gfx::Rgba cBot = !timed ? 0x14B8A6FFu : (urgent ? 0xDC2626FFu : 0xB8CEE2FFu);
        if (!timed || st.finished) strcpy(buf, timed ? "TIME UP!" : "INFINITE");
        else snprintf(buf, sizeof(buf), "%u:%02u", secs / 60u, secs % 60u);
        drawArcadeNum(rx, timed ? (topY + 2.5f) : (topY + 6.5f), buf, cTop, cBot, timed ? 19.5f : 14.0f, 1.0f, 2);

        snprintf(buf, sizeof(buf), timed ? "%u TARGETS" : "FREE PLAY", static_cast<unsigned>(st.breaks));
        drawOutlinedText(rx - gfx::textWidth(buf, metaSc), ui::style::textYForCap(topY + 30.0f, metaSc), buf,
                         0xDCE8F4FFu, metaSc, metaSc);
#if TM_TEST_TELEMETRY
        net->debug.draw2dCalls++;
#endif
    }
}
}
