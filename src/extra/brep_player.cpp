#include "extra/brep_player.h"

#ifdef __MWERKS__
#include <OS/OSInterrupt.h>
#include <gf/gf_task_scheduler.h>
#include <gm/gm_global.h>
#include <memory.h>
#include <revolution/FA.h>
#endif
#include <stddef.h>
#include <string.h>

#include "extra/brep_orphan.h"
#include "extra/net_alloc.h"
#include "main/game/brep_tramp.h"
#include "main/game/freeze.h"
#include "main/game/replay_takeover_core.h"
#include "main/record/slots.h"
#include "shared/brep_core.h"
#include "shared/brep_inflate.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"
#include "shared/replay_bridge.h"
#include "shared/version.h"

namespace tm {
namespace extra {
#ifdef __MWERKS__
    namespace {
        enum {
            kCompBufBytes = 16384u,
            kRawBufBytes = 32768u,
            kMaxLiveTasks = 256u
        };

        struct BrepRuntime {
            replay::SdBrepHandoff* handoff;
            FAHandle* fh;
            bool watching;
            bool simStarted;
            bool eofReached;
            bool padsSwapped;
            bool injectedValid;
            bool wasFrozen;
            bool crcSuppressed;
            // Set from the injection at updateGame's entry until ipSwitch has built the
            // fighters' controls from the pads (0x8004AB30); see brepPlayerPostStep.
            bool midStep;
            // Prior step in a multi-step render pass whose checksum is verified when
            // the tracker hands it over inside brepPlayerPostStep.
            bool pendValid;
            u32 curReplayIdx;
            u32 preStepFc;
            u32 savedFc;
            u32 savedPc;
            u32 savedApp;
            u32 injectedReplayIdx;
            u32 injectedExpectedCrc;
            u32 pendReplayIdx;
            u32 pendExpectedCrc;
            u32 pendPreStepFc;
            // Current decoded FRMS chunk (decoded in-place inside rawBuf).
            u32 chunkFileOff;
            u32 nextChunkFileOff;
            brep::FrmsHeader chunkHdr;
            u32 chunkPortBase[4]; // byte offset into rawBuf for each active port, else 0
            u32 chunkCrcOff;      // byte offset into rawBuf for count * u32 LE checksums
            bool chunkLoaded;
            u8 countdownPads[4][brep::kPadBytes];
            u8 savedRawPads[8 * brep::kPadBytes];
            u8 liveRawPadsSnap[8 * brep::kPadBytes];
            u8 injectedRawPads[8 * brep::kPadBytes];
            u8 savedSysPads[8 * brep::kPadBytes];
            brep::InflateWork inflateWork;
            // Pad so compBuf/rawBuf sit on a 32-byte boundary (bp is 32B-aligned)
            // for Brawl FA's multi-block CMD18 SD DMA path while keeping hot fields
            // within single-instruction PowerPC 16-bit displacement range.
            u8 dmaAlignPad[30];
            u8 compBuf[kCompBufBytes];
            u8 rawBuf[kRawBufBytes];
            // Multi-port .brep Original Inputs stream state during active Takeover
            // (placed after rawBuf to keep 32B DMA alignment untouched).
            bool multiActive;
            u32 multiStartIdx;
            u16 multiMaxFrames;
            u16 multiLastOff;
            u8 multiValidMask;
            bool multiPrevC[4];
            float multiPrevL[4];
            float multiPrevR[4];
            record::Input multiInputs[4];
        };
        TM_STATIC_ASSERT((offsetof(BrepRuntime, compBuf) & 31u) == 0u, brep_compbuf_aligned32);
        TM_STATIC_ASSERT((offsetof(BrepRuntime, rawBuf) & 31u) == 0u, brep_rawbuf_aligned32);

        static BrepRuntime* s_bp = NULL;

        static void pinSubstageFromHandoff(const replay::SdBrepHandoff* ho)
        {
            if (ho == NULL || !game::isRam(g_GameGlobal) || !game::isRam(g_GameGlobal->m_modeMelee))
            {
                return;
            }
            u8* mm = reinterpret_cast<u8*>(g_GameGlobal->m_modeMelee);
            // Re-apply SETP.init at kSceneStart (before scMelee::start()) preserving
            // exact recorded flags (incl. mm[0x0C] bit 0x80) and substage byte.
            memcpy(mm + 0x08u, ho->init, 32u);
            mm[0x1Cu] = ho->init[0x14];
            const u8* stex = reinterpret_cast<const u8*>(addrs::pplus::kStexMagicAddr);
            if (brep::readBe32(stex) == 0x53544558u) // "STEX"
            {
                u16 stexStage = *reinterpret_cast<const u16*>(addrs::pplus::kStexStage);
                u16 mmStage = *reinterpret_cast<const u16*>(mm + 0x1Au);
                u16 flags = brep::readBe16(stex + 0x14u);
                u8 op = stex[0x16u];
                u8 range = stex[0x17u];
                if (stexStage == mmStage && (flags & 0x28u) == 0u && op != 0u && op != 0xFFu && range > 0u
                    && ho->init[0x14] < range)
                {
                    *reinterpret_cast<u8*>(addrs::pplus::kStexPicked) = ho->init[0x14];
                }
            }
        }

        static void disarmKeyRecorder()
        {
            typedef void* (*GetSwitchFn)();
            u8* sw = reinterpret_cast<u8*>(reinterpret_cast<GetSwitchFn>(addrs::dol::kIpSwitchGetInstance)());
            if (!game::isRam(sw))
            {
                return;
            }
            sw[0x24u] &= static_cast<u8>(~0x80u);
            u32* keyRec = *reinterpret_cast<u32* const*>(sw + 0x18u);
            if (game::isRam(keyRec) && *keyRec != 0u)
            {
                *keyRec = 0u;
            }
        }

        static void setPadSystemUseQueue(bool useQueue)
        {
            u8* padSys = *reinterpret_cast<u8* const*>(addrs::dol::kPadSystemPtr);
            if (!game::isRam(padSys))
            {
                return;
            }
            const u8 want = useQueue ? 0x08u : 0x00u;
            if ((padSys[0x34u] & 0x08u) == want)
            {
                return;
            }
            // PAD OSThread (prio 14) and WPAD sync callbacks RMW bits 0x04/0x40 on +0x34.
            int irq = OSDisableInterrupts();
            if (useQueue)
            {
                padSys[0x34u] |= 0x08u;
            }
            else
            {
                padSys[0x34u] &= static_cast<u8>(~0x08u);
            }
            OSRestoreInterrupts(irq);
        }

        // ---- Filtered ApplyTaskOrder (skips absent offline tasks like muWifiIterface) ----

        struct TaskRelinkCtx {
            u8* sched;
            u32 headOff;
            u32 prevOff;
            u32 nextOff;
            u32 liveAddr[kMaxLiveTasks];
            const char* liveName[kMaxLiveTasks];
            u8 used[kMaxLiveTasks];
            u32 order[kMaxLiveTasks];
            u32 liveCount;
            u32 outCount;
            u32 curList;
            bool loaded;
            bool overflowed;
        };

        static void taskListOffsets(u32 listIdx, u32& headOff, u32& prevOff, u32& nextOff)
        {
            if (listIdx < 17u)
            {
                headOff = 0x14u + listIdx * 4u;
                prevOff = 0x04u;
                nextOff = 0x08u;
            }
            else if (listIdx < 57u)
            {
                headOff = 0x58u + (listIdx - 17u) * 4u;
                prevOff = 0x0Cu;
                nextOff = 0x10u;
            }
            else
            {
                headOff = 0xF8u + (listIdx - 57u) * 4u;
                prevOff = 0x14u;
                nextOff = 0x18u;
            }
        }

        static void loadTaskList(TaskRelinkCtx& ctx, u32 listIdx)
        {
            ctx.curList = listIdx;
            ctx.liveCount = 0u;
            ctx.outCount = 0u;
            ctx.loaded = true;
            ctx.overflowed = false;
            taskListOffsets(listIdx, ctx.headOff, ctx.prevOff, ctx.nextOff);
            u32 t = *reinterpret_cast<const u32*>(ctx.sched + ctx.headOff);
            while (t != 0u && game::isRam(reinterpret_cast<const void*>(t)) && ctx.liveCount < kMaxLiveTasks)
            {
                const char* nm = *reinterpret_cast<const char* const*>(t);
                ctx.liveAddr[ctx.liveCount] = t;
                ctx.liveName[ctx.liveCount] = game::isRam(nm) ? nm : "";
                ctx.used[ctx.liveCount] = 0u;
                ctx.liveCount++;
                t = *reinterpret_cast<const u32*>(t + ctx.nextOff);
            }
            if (t != 0u)
            {
                ctx.overflowed = true;
            }
        }

        static void onSetpTaskName(u32 listIdx, const char* wantName, void* rawCtx)
        {
            TaskRelinkCtx& ctx = *static_cast<TaskRelinkCtx*>(rawCtx);
            if (!ctx.loaded || ctx.curList != listIdx)
            {
                loadTaskList(ctx, listIdx);
            }
            for (u32 j = 0u; j < ctx.liveCount; j++)
            {
                if (ctx.used[j] == 0u && strcmp(ctx.liveName[j], wantName) == 0)
                {
                    ctx.used[j] = 1u;
                    ctx.order[ctx.outCount++] = ctx.liveAddr[j];
                    return;
                }
            }
        }

        static void onSetpTaskListEnd(u32 listIdx, void* rawCtx)
        {
            TaskRelinkCtx& ctx = *static_cast<TaskRelinkCtx*>(rawCtx);
            if (!ctx.loaded || ctx.curList != listIdx)
            {
                ctx.loaded = false;
                return;
            }
            ctx.loaded = false;
            if (ctx.overflowed || ctx.liveCount <= 1u)
            {
                return;
            }
            for (u32 j = 0u; j < ctx.liveCount; j++)
            {
                if (ctx.used[j] == 0u)
                {
                    ctx.order[ctx.outCount++] = ctx.liveAddr[j];
                }
            }
            if (ctx.outCount != ctx.liveCount)
            {
                return;
            }
            bool diff = false;
            for (u32 k = 0u; k < ctx.liveCount; k++)
            {
                if (ctx.order[k] != ctx.liveAddr[k])
                {
                    diff = true;
                    break;
                }
            }
            if (!diff)
            {
                return;
            }
            int irq = OSDisableInterrupts();
            *reinterpret_cast<u32*>(ctx.sched + ctx.headOff) = ctx.order[0];
            for (u32 k = 0u; k < ctx.liveCount; k++)
            {
                u8* node = reinterpret_cast<u8*>(ctx.order[k]);
                *reinterpret_cast<u32*>(node + ctx.prevOff) = k > 0u ? ctx.order[k - 1u] : 0u;
                *reinterpret_cast<u32*>(node + ctx.nextOff) = (k + 1u < ctx.liveCount) ? ctx.order[k + 1u] : 0u;
            }
            OSRestoreInterrupts(irq);
        }

#pragma dont_inline on
        static bool decodeChunkPayload(BrepRuntime* bp, u32 flags, u32 storedLen, u32 expectedRawLen, u32& outLen)
        {
            outLen = 0u;
            if ((flags & brep::kChunkFlagDeflate) != 0u)
            {
                return brep::zlibInflate(bp->compBuf, storedLen, bp->rawBuf, kRawBufBytes, &bp->inflateWork, outLen);
            }
            if (storedLen != expectedRawLen || storedLen > kRawBufBytes)
            {
                return false;
            }
            memcpy(bp->rawBuf, bp->compBuf, storedLen);
            outLen = storedLen;
            return true;
        }

        static void applyFilteredTaskOrder(BrepRuntime* bp)
        {
            const replay::SdBrepHandoff* ho = bp->handoff;
            u8* sched = *reinterpret_cast<u8* const*>(addrs::dol::kTaskSchedulerPtr);
            if (!game::isRam(sched) || bp->fh == NULL || ho->setpStoredLen == 0u || ho->setpRawLen == 0u)
            {
                return;
            }
            if (ho->setpStoredLen > kCompBufBytes || ho->setpRawLen > kRawBufBytes)
            {
                TM_LOG("brep: SETP exceeds buffer (stored=%u raw=%u)\n", ho->setpStoredLen, ho->setpRawLen);
                return;
            }
            if (FAFseek(bp->fh, static_cast<s32>(ho->setpFileOff), 0) != 0
                || FAFread(bp->compBuf, 1, static_cast<int>(ho->setpStoredLen), bp->fh)
                       != static_cast<int>(ho->setpStoredLen))
            {
                return;
            }
            u32 outLen = 0u;
            if (!decodeChunkPayload(bp, ho->setpFlags, ho->setpStoredLen, ho->setpRawLen, outLen))
            {
                return;
            }
            TaskRelinkCtx* ctx = static_cast<TaskRelinkCtx*>(allocNetTransientZero(static_cast<u32>(sizeof(TaskRelinkCtx))));
            if (ctx == NULL)
            {
                return;
            }
            ctx->sched = sched;
            brep::walkSetpTasks(reinterpret_cast<const char*>(bp->rawBuf), outLen, onSetpTaskName, onSetpTaskListEnd,
                                ctx);
            void* slot = ctx;
            freeNetSlot(&slot);
        }

        // ---- Streaming FRMS chunk loader (FAFseek skips FTRM >91% of file) ----

        static bool loadFrmsChunkAt(BrepRuntime* bp, u32 startOff)
        {
            const replay::SdBrepHandoff* ho = bp->handoff;
            if (bp->fh == NULL || ho == NULL)
            {
                return false;
            }
            u32 off = startOff;
            while (off <= ho->fileSize && brep::kChunkHdrSize <= ho->fileSize - off)
            {
                u8 chBuf[brep::kChunkHdrSize];
                if (FAFseek(bp->fh, static_cast<s32>(off), 0) != 0
                    || FAFread(chBuf, 1, brep::kChunkHdrSize, bp->fh) != static_cast<int>(brep::kChunkHdrSize))
                {
                    return false;
                }
                if (chBuf[0] == 'B' && chBuf[1] == 'R' && chBuf[2] == 'P' && chBuf[3] == 'T')
                {
                    return false;
                }
                brep::ChunkHeader ch;
                brep::parseChunkHeader(chBuf, sizeof(chBuf), ch);
                u32 payOff = off + brep::kChunkHdrSize;
                if (ch.storedLen > ho->fileSize - payOff)
                {
                    return false;
                }
                u32 nextOff = payOff + ch.storedLen;
                if (!brep::tagEquals(ch.tag, "FRMS"))
                {
                    // Skip FTRM / ENDG / other chunks via O(1) FAFseek!
                    off = nextOff;
                    continue;
                }
                if (ch.storedLen == 0u || ch.storedLen > kCompBufBytes || ch.rawLen < 8u || ch.rawLen > kRawBufBytes)
                {
                    TM_LOG("brep: FRMS chunk rejected (stored=%u raw=%u)\n", ch.storedLen, ch.rawLen);
                    return false;
                }
                if (FAFread(bp->compBuf, 1, static_cast<int>(ch.storedLen), bp->fh) != static_cast<int>(ch.storedLen))
                {
                    return false;
                }
                if (replay::crc32Compute(bp->compBuf, ch.storedLen) != ch.crc32)
                {
                    return false;
                }
                u32 rawLen = 0u;
                if (!decodeChunkPayload(bp, ch.flags, ch.storedLen, ch.rawLen, rawLen) || rawLen < 8u)
                {
                    return false;
                }
                brep::FrmsHeader hdr;
                hdr.firstFrame = brep::readLe32(bp->rawBuf + 0u);
                hdr.count = brep::readLe16(bp->rawBuf + 4u);
                hdr.ports = bp->rawBuf[6];
                hdr.reserved = bp->rawBuf[7];
                if (hdr.count == 0u || hdr.count > brep::kMaxFrmsCount || hdr.ports == 0u || (hdr.ports & ~0x0Fu) != 0u)
                {
                    return false;
                }
                u32 activePorts = 0u;
                for (int p = 0; p < 4; p++)
                {
                    if ((hdr.ports & (1u << p)) != 0u) activePorts++;
                }
                u32 padBytes = activePorts * static_cast<u32>(hdr.count) * brep::kPadBytes;
                u32 crcBytes = static_cast<u32>(hdr.count) * 4u;
                if (padBytes > rawLen - 8u || crcBytes > (rawLen - 8u) - padBytes)
                {
                    return false;
                }
                // XOR-undelta each active port in-place inside bp->rawBuf!
                u32 curOff = 8u;
                for (int p = 0; p < 4; p++)
                {
                    if ((hdr.ports & (1u << p)) == 0u)
                    {
                        bp->chunkPortBase[p] = 0u;
                        continue;
                    }
                    bp->chunkPortBase[p] = curOff;
                    for (u32 f = 1u; f < static_cast<u32>(hdr.count); f++)
                    {
                        u8* dst = bp->rawBuf + curOff + f * brep::kPadBytes;
                        const u8* prev = dst - brep::kPadBytes;
                        for (u32 k = 0u; k < brep::kPadBytes; k++)
                        {
                            dst[k] = static_cast<u8>(dst[k] ^ prev[k]);
                        }
                    }
                    curOff += static_cast<u32>(hdr.count) * brep::kPadBytes;
                }
                bp->chunkHdr = hdr;
                bp->chunkCrcOff = curOff;
                bp->chunkFileOff = off;
                bp->nextChunkFileOff = nextOff;
                bp->chunkLoaded = true;
                return true;
            }
            return false;
        }

        static bool ensureReplayIdxLoaded(BrepRuntime* bp, u32 replayIdx)
        {
            if (bp->chunkLoaded && replayIdx >= bp->chunkHdr.firstFrame
                && replayIdx < bp->chunkHdr.firstFrame + static_cast<u32>(bp->chunkHdr.count))
            {
                return true;
            }
            u32 startOff = (!bp->chunkLoaded || replayIdx < bp->chunkHdr.firstFrame) ? bp->handoff->firstFrmsFileOff
                                                                                     : bp->nextChunkFileOff;
            while (loadFrmsChunkAt(bp, startOff))
            {
                if (replayIdx >= bp->chunkHdr.firstFrame
                    && replayIdx < bp->chunkHdr.firstFrame + static_cast<u32>(bp->chunkHdr.count))
                {
                    return true;
                }
                if (bp->chunkHdr.firstFrame > replayIdx)
                {
                    return false;
                }
                startOff = bp->nextChunkFileOff;
            }
            return false;
        }

        static void applySimStartBarrier(BrepRuntime* bp)
        {
            const replay::SdBrepHandoff* ho = bp->handoff;
            game::brepRemoveStageCreateHook();

            // 1. Apply g_PadConfig layouts + reverse map for all 4 players.
            typedef void (*SetPlayerPadFn)(void*, int, int, const u8*);
            SetPlayerPadFn setPad = reinterpret_cast<SetPlayerPadFn>(addrs::dol::kIpPadConfigSetPlayer);
            void* padCfg = reinterpret_cast<void*>(addrs::dol::kPadConfigAddr);
            for (int i = 0; i < 4; i++)
            {
                int padNo = (ho->portPad[i] != 0xFFu) ? static_cast<int>(ho->portPad[i]) : -1;
                setPad(padCfg, i, padNo, ho->padLayouts[i]);
            }

            // 2. Write SETP.sync selectively (frameCounter, persistentFrameCounter, finite delta, app, RNG, serial, start_pos).
            if (ho->hasSync != 0u)
            {
                *reinterpret_cast<u32*>(addrs::dol::kGameFrameCounter) = brep::readBe32(ho->syncGameFrame + 0x04u);
                *reinterpret_cast<u32*>(addrs::dol::kGameFramePersist) = brep::readBe32(ho->syncGameFrame + 0x14u);
                u32 deltaWord = brep::readBe32(ho->syncGameFrame + 0x0Cu);
                if ((deltaWord & 0x7F800000u) != 0x7F800000u)
                {
                    *reinterpret_cast<u32*>(addrs::dol::kGameFrameDelta) = deltaWord;
                }
                u8* app = *reinterpret_cast<u8* const*>(addrs::dol::kGfAppPtr);
                if (game::isRam(app))
                {
                    *reinterpret_cast<u32*>(app + 0x100u) = ho->syncApp;
                }
                *reinterpret_cast<u32*>(addrs::dol::kRngSeed) = ho->syncRng[0];
                *reinterpret_cast<u32*>(addrs::dol::kRngOtherSeed) = ho->syncRng[1];
                *reinterpret_cast<u32*>(addrs::dol::kLibcRandSeed) = ho->syncRng[2];
                *reinterpret_cast<u32*>(addrs::dol::kObjSerialCounter) = ho->syncSerial;

                if (ho->hasStartPos != 0u)
                {
                    u8* stg = *reinterpret_cast<u8* const*>(addrs::rel::kStStagePtr);
                    if (game::isRam(stg))
                    {
                        u32* liveSp = reinterpret_cast<u32*>(stg + 0x1B4u);
                        bool used[4] = {false, false, false, false};
                        bool isPerm = true;
                        for (int k = 0; k < 4; k++)
                        {
                            bool found = false;
                            for (int j = 0; j < 4; j++)
                            {
                                if (!used[j] && liveSp[j] == ho->syncStartPos[k])
                                {
                                    used[j] = true;
                                    found = true;
                                    break;
                                }
                            }
                            if (!found)
                            {
                                isPerm = false;
                                break;
                            }
                        }
                        if (isPerm)
                        {
                            for (int k = 0; k < 4; k++)
                            {
                                liveSp[k] = ho->syncStartPos[k];
                            }
                        }
                    }
                }
            }

            // 3. Filtered ApplyTaskOrder (skips absent muWifiIterface offline).
            if (ho->syncTaskOrder != 0u)
            {
                applyFilteredTaskOrder(bp);
            }

            // 4. Prime first FRMS chunk & ensure stock ipKeyRecorder stays disarmed.
            disarmKeyRecorder();
            bp->chunkLoaded = false;
            loadFrmsChunkAt(bp, ho->firstFrmsFileOff);
            setPadSystemUseQueue(false);
            bp->wasFrozen = false;
            bp->simStarted = true;
            TM_LOG("brep: IsSimStart barrier applied (stageHits=%u, chunk0=%u..%u)\n", game::brepStageCreateHits(),
                   bp->chunkLoaded ? bp->chunkHdr.firstFrame : 0u,
                   bp->chunkLoaded ? (bp->chunkHdr.firstFrame + bp->chunkHdr.count) : 0u);
        }

        static void injectFourPadsTo(u8* gcBase, u8* wiiBase, const u8 pads[4][brep::kPadBytes])
        {
            for (int p = 0; p < 4; p++)
            {
                u8 rec[brep::kPadBytes];
                memcpy(rec, pads[p], brep::kPadBytes);
                brep::sanitizeBrepPad(rec, true);
                u8* gcDst = gcBase + static_cast<u32>(p) * brep::kPadBytes;
                u8* wiiDst = wiiBase + static_cast<u32>(p) * brep::kPadBytes;
                if (brep::isWiiBrepPad(rec))
                {
                    memcpy(wiiDst, rec, brep::kPadBytes);
                    memset(gcDst, 0, brep::kPadBytes);
                    gcDst[0x38] = 0xFFu;
                    gcDst[0x3F] = 0u;
                }
                else
                {
                    memcpy(gcDst, rec, brep::kPadBytes);
                    memset(wiiDst, 0, brep::kPadBytes);
                    wiiDst[0x38] = 0xFFu;
                    wiiDst[0x3F] = 2u;
                }
            }
        }

        static void injectFourPads(const u8 pads[4][brep::kPadBytes])
        {
            // Inject into BOTH m_lowPads (0x805BAD00, read by updateGame, Magus input lag
            // fix 0x8002AD8C, and ButtonPresses.asm:308 analog L/R & C-Stick) AND
            // m_systemPads (0x805BAF04, read by ButtonPresses.asm:40 Z-sync/independent
            // button presses) so live viewer controls never bleed into fighter simulation.
            injectFourPadsTo(reinterpret_cast<u8*>(addrs::dol::kPadGcBuffers),
                             reinterpret_cast<u8*>(addrs::dol::kPadWiiBuffers), pads);
            injectFourPadsTo(reinterpret_cast<u8*>(addrs::dol::kPadSysBuffers),
                             reinterpret_cast<u8*>(addrs::dol::kPadSysBuffers + 4u * brep::kPadBytes), pads);
        }

        static void onAfterUpdateLow()
        {
            int irq = OSDisableInterrupts();
            BrepRuntime* bp = s_bp;
            if (bp != NULL && bp->watching)
            {
                // Preserve the pad thread's latest live physical controller sample for
                // viewer controls, then re-assert the active .brep frame's pads into
                // 0x805BAD00..0x805BAEFF so P+'s ButtonPresses.asm:308 (analog L/R and
                // C-Stick) never reads live or neutral hardware bytes mid-step.
                memcpy(bp->savedRawPads, reinterpret_cast<const void*>(addrs::dol::kPadGcBuffers),
                       sizeof(bp->savedRawPads));
                if (bp->padsSwapped)
                {
                    memcpy(reinterpret_cast<void*>(addrs::dol::kPadGcBuffers), bp->injectedRawPads,
                           sizeof(bp->injectedRawPads));
                }
            }
            OSRestoreInterrupts(irq);
        }

        static void restoreSwappedPads(BrepRuntime* bp)
        {
            if (bp == NULL)
            {
                return;
            }
            int irq = OSDisableInterrupts();
            if (bp->padsSwapped)
            {
                memcpy(reinterpret_cast<void*>(addrs::dol::kPadGcBuffers), bp->savedRawPads, sizeof(bp->savedRawPads));
                memcpy(reinterpret_cast<void*>(addrs::dol::kPadSysBuffers), bp->savedSysPads, sizeof(bp->savedSysPads));
                bp->padsSwapped = false;
            }
            OSRestoreInterrupts(irq);
        }

        static void onBeforeUpdateGame()
        {
            BrepRuntime* bp = s_bp;
            if (bp == NULL || bp->handoff == NULL)
            {
                return;
            }
            // Never enter SD I/O, early returns, or nested disable with IRQs/pads still held
            // from an unexecuted post-ipSwitch hook (e.g. fast-forward burst or pause).
            restoreSwappedPads(bp);
            bp->midStep = false;
            disarmKeyRecorder();
            if (!bp->watching)
            {
                setPadSystemUseQueue(true);
                return;
            }
            if (game::frozen() || game::otherStopBits() != 0u)
            {
                if (bp->simStarted)
                {
                    if (!bp->wasFrozen)
                    {
                        bp->savedFc = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
                        bp->savedPc = *reinterpret_cast<const u32*>(addrs::dol::kGameFramePersist);
                        u8* appPtr = *reinterpret_cast<u8* const*>(addrs::dol::kGfAppPtr);
                        bp->savedApp = game::isRam(appPtr) ? *reinterpret_cast<const u32*>(appPtr + 0x100u) : 0u;
                        bp->wasFrozen = true;
                    }
                    *reinterpret_cast<u32*>(addrs::dol::kGameFrameCounter) = bp->savedFc;
                    *reinterpret_cast<u32*>(addrs::dol::kGameFramePersist) = bp->savedPc;
                    u8* appPtr = *reinterpret_cast<u8* const*>(addrs::dol::kGfAppPtr);
                    if (game::isRam(appPtr))
                    {
                        *reinterpret_cast<u32*>(appPtr + 0x100u) = bp->savedApp;
                    }
                }
                return;
            }
            u32 fc = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
            u32 pc = *reinterpret_cast<const u32*>(addrs::dol::kGameFramePersist);
            bool barrierPass = !bp->simStarted;
            if (barrierPass)
            {
                if (fc == 1u && pc > 1u)
                {
                    applySimStartBarrier(bp);
                }
                else
                {
                    return;
                }
            }

            // Restore frame counters once when resuming from Watch Pause / 3-Tab Menu
            // (gfApplication::mainLoop keeps incrementing g_GameFrame while tasks are frozen).
            if (bp->wasFrozen)
            {
                *reinterpret_cast<u32*>(addrs::dol::kGameFrameCounter) = bp->savedFc;
                *reinterpret_cast<u32*>(addrs::dol::kGameFramePersist) = bp->savedPc;
                u8* appPtr = *reinterpret_cast<u8* const*>(addrs::dol::kGfAppPtr);
                if (game::isRam(appPtr))
                {
                    *reinterpret_cast<u32*>(appPtr + 0x100u) = bp->savedApp;
                }
                bp->wasFrozen = false;
            }
            // Re-read fc after possible SETP.sync or freeze restore.
            fc = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
            bp->pendValid = bp->injectedValid;
            bp->pendReplayIdx = bp->injectedReplayIdx;
            bp->pendExpectedCrc = bp->injectedExpectedCrc;
            bp->pendPreStepFc = bp->preStepFc;
            bp->preStepFc = fc;
            u32 nextFc = fc + 1u;
            u8 framePads[4][brep::kPadBytes];
            bp->injectedValid = false;
            if (nextFc < bp->handoff->startFrame)
            {
                memcpy(framePads, bp->countdownPads, sizeof(framePads));
                brep::applyCountdownLive(bp->handoff->ports, bp->handoff->cdFrom, bp->handoff->cdCount,
                                         bp->handoff->cdButtons, barrierPass ? 0u : nextFc, framePads);
                bp->curReplayIdx = 0u;
            }
            else
            {
                u32 replayIdx = nextFc - bp->handoff->startFrame;
                bp->curReplayIdx = replayIdx;
                if (!bp->eofReached && ensureReplayIdxLoaded(bp, replayIdx))
                {
                    u32 local = replayIdx - bp->chunkHdr.firstFrame;
                    for (int p = 0; p < 4; p++)
                    {
                        if (bp->chunkPortBase[p] != 0u)
                        {
                            memcpy(framePads[p], bp->rawBuf + bp->chunkPortBase[p] + local * brep::kPadBytes,
                                   brep::kPadBytes);
                        }
                        else
                        {
                            memset(framePads[p], 0, brep::kPadBytes);
                            framePads[p][0x38] = 0xFFu;
                        }
                    }
                    bp->injectedValid = true;
                    bp->injectedReplayIdx = replayIdx;
                    bp->injectedExpectedCrc = brep::readLe32(bp->rawBuf + bp->chunkCrcOff + local * 4u);
                }
                else
                {
                    bp->eofReached = true;
                    memset(framePads, 0, sizeof(framePads));
                    for (int p = 0; p < 4; p++) framePads[p][0x38] = 0xFFu;
                }
            }

            setPadSystemUseQueue(false);
            // gfPadSystem::updateGame (0x8002A6C0) lets ipSwitch rebuild fighter controls
            // only while +0x36 (steps since the render pass began) is 0. Clear it every step
            // so multi-step passes (pre-roll, seek, fast-forward) do not repeat step 1 inputs.
            {
                u8* padSys = *reinterpret_cast<u8* const*>(addrs::dol::kPadSystemPtr);
                if (game::isRam(padSys))
                {
                    *reinterpret_cast<u16*>(padSys + 0x36u) = 0u;
                }
            }
            // Bounded local IRQ-off critical section: never return into Brawl with MSR[EE]=0.
            // onAfterUpdateLow() re-asserts injectedRawPads under its own local critical section
            // if the async PAD OSThread polls before brepPlayerPostStep() restores live pads.
            int irq = OSDisableInterrupts();
            if (!bp->padsSwapped)
            {
                memcpy(bp->savedRawPads, reinterpret_cast<const void*>(addrs::dol::kPadGcBuffers),
                       sizeof(bp->savedRawPads));
                memcpy(bp->savedSysPads, reinterpret_cast<const void*>(addrs::dol::kPadSysBuffers),
                       sizeof(bp->savedSysPads));
                bp->padsSwapped = true;
            }
            injectFourPads(framePads);
            memcpy(bp->injectedRawPads, reinterpret_cast<const void*>(addrs::dol::kPadGcBuffers),
                   sizeof(bp->injectedRawPads));
            bp->midStep = true;
            OSRestoreInterrupts(irq);
        }

        // Fires at 0x8004AB30 once ipSwitch::update has consumed injected raw pads.
        static void onAfterIpSwitch()
        {
            BrepRuntime* bp = s_bp;
            if (bp != NULL)
            {
                bp->midStep = false;
            }
        }

        static bool computeLiveFrameChecksum(u32& outCrc, u32& outFc, u32 outRng[3], u32& outFcrc)
        {
            outFc = 0u;
            outRng[0] = outRng[1] = outRng[2] = 0u;
            outFcrc = 0u;
            u32 entries = *reinterpret_cast<const u32*>(addrs::dol::kFtEntryEntriesPtr);
            u32 rawCount = *reinterpret_cast<const u32*>(addrs::dol::kFtEntryCountAddr);
            if (!game::isRam(reinterpret_cast<const void*>(entries)) || !game::isRam(g_GameGlobal)
                || !game::isRam(g_GameGlobal->m_modeMelee))
            {
                return false;
            }
            const u8* mm = reinterpret_cast<const u8*>(g_GameGlobal->m_modeMelee);
            u8 ports = 0u;
            u32 portCount = 0u;
            for (int p = 0; p < 4; p++)
            {
                u8 st = mm[0x98u + static_cast<u32>(p) * 0x5Cu + 0x01u];
                if (st == 0u || st == 1u)
                {
                    ports |= static_cast<u8>(1u << p);
                    portCount++;
                }
            }
            u32 count = rawCount;
            if (count > 9u) count = 9u;
            if (count > portCount) count = portCount;

            u32 f[4][6];
            memset(f, 0, sizeof(f));
            for (int p = 0; p < 4; p++) f[p][0] = 0xFFu;
            u8 seen = 0u;
            for (u32 k = 0u; k < count; k++)
            {
                const u8* e = reinterpret_cast<const u8*>(entries + k * 0x244u);
                u32 entryId = *reinterpret_cast<const u32*>(e + 0x04u);
                u32 port = *reinterpret_cast<const u32*>(e + 0x58u);
                if (entryId == 0xFFFFFFFFu || port >= 4u || (ports & (1u << port)) == 0u || (seen & (1u << port)) != 0u)
                {
                    continue;
                }
                seen |= static_cast<u8>(1u << port);
                u32 activeInst = e[0x0Au];
                f[port][0] = activeInst;
                const u8* owner = *reinterpret_cast<const u8* const*>(e + 0x28u);
                if (game::isRam(owner))
                {
                    const u8* data = *reinterpret_cast<const u8* const*>(owner);
                    if (game::isRam(data))
                    {
                        f[port][1] = *reinterpret_cast<const u32*>(data + 0x24u);
                        f[port][2] = *reinterpret_cast<const u32*>(data + 0x34u);
                    }
                }
                if (activeInst < 4u)
                {
                    const u8* ft = *reinterpret_cast<const u8* const*>(e + 0x34u + 8u * activeInst);
                    if (game::isRam(ft))
                    {
                        const u8* acc = *reinterpret_cast<const u8* const*>(ft + 0x60u);
                        if (game::isRam(acc))
                        {
                            const u8* en = *reinterpret_cast<const u8* const*>(acc + 0xD8u);
                            if (game::isRam(en))
                            {
                                const u8* posture = *reinterpret_cast<const u8* const*>(en + 0x0Cu);
                                if (game::isRam(posture))
                                {
                                    f[port][3] = *reinterpret_cast<const u32*>(posture + 0x0Cu);
                                    f[port][4] = *reinterpret_cast<const u32*>(posture + 0x10u);
                                }
                                const u8* status = *reinterpret_cast<const u8* const*>(en + 0x70u);
                                if (game::isRam(status))
                                {
                                    f[port][5] = *reinterpret_cast<const u32*>(status + 0x34u);
                                }
                            }
                        }
                    }
                }
            }
            u32 fc = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
            u32 rng[3];
            rng[0] = *reinterpret_cast<const u32*>(addrs::dol::kRngSeed);
            rng[1] = *reinterpret_cast<const u32*>(addrs::dol::kRngOtherSeed);
            rng[2] = *reinterpret_cast<const u32*>(addrs::dol::kLibcRandSeed);
            outFc = fc;
            outRng[0] = rng[0];
            outRng[1] = rng[1];
            outRng[2] = rng[2];
            outFcrc = brep::crc32LeWords(&f[0][0], 24u);
            outCrc = brep::computeFrameChecksum(fc, rng, f);
            return true;
        }
#pragma dont_inline reset
    }
#endif

    bool brepPlayerAttach(u8* settingsBlock)
    {
#ifdef __MWERKS__
        if (!brepBridgeSdArmed(settingsBlock))
        {
            return false;
        }
        const replay::ExternalReplayBridge* br = replay::bridgeIn(settingsBlock);
        replay::SdBrepHandoff* ho = reinterpret_cast<replay::SdBrepHandoff*>(br->pad0);
        if (!game::isRam(ho) || ho->magic != replay::kSdBrepMagic)
        {
            brepBridgeClearSd(settingsBlock);
            return false;
        }
        BrepRuntime* bp = static_cast<BrepRuntime*>(allocNetZero(static_cast<u32>(sizeof(BrepRuntime))));
        if (bp == NULL)
        {
            TM_LOG("brep: runtime alloc failed\n");
            brepRestoreViewerGlobals(ho);
            free(ho);
            brepBridgeClearSd(settingsBlock);
            return false;
        }
        bp->handoff = ho;
        bp->fh = FAFopen(ho->path, "rb");
        if (bp->fh == NULL)
        {
            TM_LOG("brep: FAFopen failed for %s\n", ho->path);
            void* slot = bp;
            freeNetSlot(&slot);
            brepRestoreViewerGlobals(ho);
            free(ho);
            brepBridgeClearSd(settingsBlock);
            return false;
        }
        bp->watching = true;
        brep::buildCountdownSlots(ho->ports, ho->holds, bp->countdownPads);
        s_bp = bp;

        pinSubstageFromHandoff(ho);
        u32 stCtorAddr =
            game::code_probe::relAddr(addrs::rel::kModSoraMelee, addrs::rel::kSoraMeleeText, addrs::rel::kStMeleeCtorSite);
        bool stageOk = game::brepInstallStageCreateHook(stCtorAddr, ho->matchSeeds);
        bool updOk = game::brepInstallUpdateGameHook(onBeforeUpdateGame, onAfterIpSwitch, onAfterUpdateLow);
        if (!stageOk || !updOk)
        {
            TM_LOG("brep: hook install failed (stage=%d upd=%d)\n", stageOk ? 1 : 0, updOk ? 1 : 0);
            brepPlayerDetach(settingsBlock);
            return false;
        }
        TM_LOG("brep: attached (%s, frames=%u, start=%u)\n", ho->path, ho->lastFrame, ho->startFrame);
        return true;
#else
        (void)settingsBlock;
        return false;
#endif
    }

    void brepPlayerDetach(u8* settingsBlock)
    {
#ifdef __MWERKS__
        game::brepRemoveAllHooks();
        int irq = OSDisableInterrupts();
        BrepRuntime* bp = s_bp;
        s_bp = NULL;
        OSRestoreInterrupts(irq);
        if (bp != NULL)
        {
            restoreSwappedPads(bp);
            setPadSystemUseQueue(true);
            if (bp->fh != NULL)
            {
                FAFclose(bp->fh);
                bp->fh = NULL;
            }
            replay::SdBrepHandoff* ho = bp->handoff;
            bp->handoff = NULL;
            void* slot = bp;
            freeNetSlot(&slot);
            if (ho != NULL)
            {
                brepRestoreViewerGlobals(ho);
                free(ho);
            }
        }
        brepBridgeClearSd(settingsBlock);
#else
        (void)settingsBlock;
#endif
    }

    bool brepPlayerActive()
    {
#ifdef __MWERKS__
        return s_bp != NULL;
#else
        return false;
#endif
    }

    bool brepPlayerWatching()
    {
#ifdef __MWERKS__
        return s_bp != NULL && s_bp->watching && !s_bp->eofReached;
#else
        return false;
#endif
    }

    void brepPlayerSetWatching(bool watching)
    {
#ifdef __MWERKS__
        if (s_bp == NULL) return;
        s_bp->watching = watching;
        if (!watching)
        {
            restoreSwappedPads(s_bp);
            setPadSystemUseQueue(true);
            s_bp->injectedValid = false;
            s_bp->pendValid = false;
            s_bp->midStep = false;
        }
        else
        {
            setPadSystemUseQueue(false);
        }
#else
        (void)watching;
#endif
    }

    void brepPlayerRestorePads()
    {
#ifdef __MWERKS__
        restoreSwappedPads(s_bp);
#endif
    }

    const gfPadStatus* brepPlayerLivePads()
    {
#ifdef __MWERKS__
        if (s_bp != NULL)
        {
            BOOL irq = OSDisableInterrupts();
            bool swapped = s_bp->padsSwapped;
            if (swapped)
            {
                memcpy(s_bp->liveRawPadsSnap, s_bp->savedRawPads, sizeof(s_bp->liveRawPadsSnap));
            }
            OSRestoreInterrupts(irq);
            if (swapped)
            {
                return reinterpret_cast<const gfPadStatus*>(s_bp->liveRawPadsSnap);
            }
        }
#endif
        return NULL;
    }

    void brepPlayerPostStep(game::ReplayTakeoverCore& core)
    {
#ifdef __MWERKS__
        bool mid = s_bp != NULL && s_bp->midStep;
        if (!mid)
        {
            restoreSwappedPads(s_bp);
        }
        if (s_bp == NULL || !s_bp->watching)
        {
            return;
        }
        bool checkValid = false;
        u32 checkPreFc = 0u, checkIdx = 0u, checkCrc = 0u;
        if (mid)
        {
            checkValid = s_bp->pendValid;
            checkPreFc = s_bp->pendPreStepFc;
            checkIdx = s_bp->pendReplayIdx;
            checkCrc = s_bp->pendExpectedCrc;
            s_bp->pendValid = false;
        }
        else
        {
            checkValid = s_bp->injectedValid;
            checkPreFc = s_bp->preStepFc;
            checkIdx = s_bp->injectedReplayIdx;
            checkCrc = s_bp->injectedExpectedCrc;
            s_bp->injectedValid = false;
            s_bp->pendValid = false;
        }
        if (!checkValid)
        {
            return;
        }
        if (s_bp->crcSuppressed || core.phase != game::kReplayWatching || core.modal.desyncIgnored != 0u
            || core.modal.desyncOpen != 0u)
        {
            return;
        }
        // Suppress checksum checks once scMelee signals GAME! (state flag 0x80 at +0xD8):
        // GAME! slow-mo stalls g_GameFrame relative to recorded FRMS indices after the match
        // has already finished cleanly.
        gfScene* sc = game::currentScene();
        if (game::sceneIs(sc, "scMelee") && (reinterpret_cast<const u8*>(sc)[0xD8u] & 0x80u) != 0u)
        {
            return;
        }
        u32 postFc = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
        if (postFc != checkPreFc + 1u)
        {
            return;
        }
        u32 gotCrc = 0u, gotFc = 0u, gotRng[3] = {0u, 0u, 0u}, gotFcrc = 0u;
        if (computeLiveFrameChecksum(gotCrc, gotFc, gotRng, gotFcrc) && gotCrc != checkCrc)
        {
            TM_LOG("brep: desync at replay frame %u (got %08x != want %08x; fc=%u rng=%08x,%08x,%08x fcrc=%08x)\n",
                   checkIdx, gotCrc, checkCrc, gotFc, gotRng[0], gotRng[1], gotRng[2], gotFcrc);
            game::replayDesyncTrigger(core, checkIdx);
            game::playMenuSound(game::kSoundError);
        }
#else
        (void)core;
#endif
    }

    u32 brepPlayerCurFrame()
    {
#ifdef __MWERKS__
        return s_bp != NULL ? s_bp->curReplayIdx : 0u;
#else
        return 0u;
#endif
    }

    u32 brepPlayerTotalFrames()
    {
#ifdef __MWERKS__
        return (s_bp != NULL && s_bp->handoff != NULL) ? s_bp->handoff->lastFrame : 0u;
#else
        return 0u;
#endif
    }

    u8 brepPlayerPorts()
    {
#ifdef __MWERKS__
        return (s_bp != NULL && s_bp->handoff != NULL) ? s_bp->handoff->ports : 0u;
#else
        return 0u;
#endif
    }

    u8 brepPlayerTakeoverAtLaunch()
    {
#ifdef __MWERKS__
        return (s_bp != NULL && s_bp->handoff != NULL) ? s_bp->handoff->takeoverAtLaunch : 1u;
#else
        return 1u;
#endif
    }

    bool brepPlayerSaveCursor(u32& outFileOff, u32& outReplayIdx)
    {
#ifdef __MWERKS__
        if (s_bp == NULL || !s_bp->chunkLoaded) return false;
        outFileOff = s_bp->chunkFileOff;
        outReplayIdx = s_bp->curReplayIdx;
        return true;
#else
        outFileOff = 0u;
        outReplayIdx = 0u;
        return false;
#endif
    }

    bool brepPlayerRestoreCursor(u32 fileOff, u32 replayIdx)
    {
#ifdef __MWERKS__
        if (s_bp == NULL) return false;
        s_bp->eofReached = false;
        s_bp->wasFrozen = false;
        s_bp->injectedValid = false;
        s_bp->pendValid = false;
        s_bp->midStep = false;
        s_bp->crcSuppressed = true;
        s_bp->curReplayIdx = replayIdx;
        s_bp->chunkLoaded = false;
        if (!loadFrmsChunkAt(s_bp, fileOff) || !ensureReplayIdxLoaded(s_bp, replayIdx))
        {
            return false;
        }
        // If we restored mid-pass (after onBeforeUpdateGame already swapped pads for the
        // pre-rewind timeline), re-inject the restored frame's pads immediately so frame 0
        // after savestate restore does not consume stale pre-rewind inputs.
        if (s_bp->padsSwapped)
        {
            u8 framePads[4][brep::kPadBytes];
            u32 local = replayIdx - s_bp->chunkHdr.firstFrame;
            for (int p = 0; p < 4; p++)
            {
                if (s_bp->chunkPortBase[p] != 0u)
                {
                    memcpy(framePads[p], s_bp->rawBuf + s_bp->chunkPortBase[p] + local * brep::kPadBytes,
                           brep::kPadBytes);
                }
                else
                {
                    memset(framePads[p], 0, brep::kPadBytes);
                    framePads[p][0x38] = 0xFFu;
                }
            }
            int irq = OSDisableInterrupts();
            injectFourPads(framePads);
            memcpy(s_bp->injectedRawPads, reinterpret_cast<const void*>(addrs::dol::kPadGcBuffers),
                   sizeof(s_bp->injectedRawPads));
            OSRestoreInterrupts(irq);
        }
        return true;
#else
        (void)fileOff;
        (void)replayIdx;
        return false;
#endif
    }

    static bool decodeBrepPortInput(BrepRuntime* bp, int p, u32 local, bool& prevC, float& prevL, float& prevR,
                                    record::Input& out)
    {
        if (bp == NULL || p < 0 || p >= 4 || bp->chunkPortBase[p] == 0u)
        {
            return false;
        }
        u8 rec[brep::kPadBytes];
        memcpy(rec, bp->rawBuf + bp->chunkPortBase[p] + local * brep::kPadBytes, brep::kPadBytes);
        brep::sanitizeBrepPad(rec, true);
        const u8* gcLayout = (bp->handoff != NULL && bp->handoff->portPad[p] < 4u) ? bp->handoff->padLayouts[p] : NULL;
        brep::BrepRecordInput bi;
        brep::brepPadToRecordInput(rec, prevC, prevL, prevR, bi, gcLayout);
        out.x = bi.x;
        out.y = bi.y;
        out.cx = bi.cx;
        out.cy = bi.cy;
        out.l = bi.l;
        out.r = bi.r;
        out.buttons = bi.buttons;
        out.press = bi.press;
        return true;
    }

    u16 brepPlayerFillOpponentSlice(int oppPlayer, u32 fromReplayIdx, u16 maxFrames)
    {
#ifdef __MWERKS__
        if (s_bp == NULL || oppPlayer < 0 || oppPlayer >= 4 || maxFrames == 0u || !record::storageReady())
        {
            return 0u;
        }
        u32 savedFileOff = s_bp->chunkFileOff;
        u32 savedIdx = s_bp->curReplayIdx;
        bool hadChunk = s_bp->chunkLoaded;
        u16 written = 0u;
        bool prevC = false;
        float prevL = 0.0f;
        float prevR = 0.0f;
        for (u16 i = 0u; i < maxFrames; i++)
        {
            u32 idx = fromReplayIdx + static_cast<u32>(i);
            record::Input in;
            if (!ensureReplayIdxLoaded(s_bp, idx)
                || !decodeBrepPortInput(s_bp, oppPlayer, idx - s_bp->chunkHdr.firstFrame, prevC, prevL, prevR, in))
            {
                break;
            }
            record::runLogWrite(1, static_cast<int>(i), in);
            written++;
        }
        // Restore stream back to current watch chunk cleanly.
        if (hadChunk)
        {
            s_bp->chunkLoaded = false;
            loadFrmsChunkAt(s_bp, savedFileOff);
            s_bp->curReplayIdx = savedIdx;
        }
        return written;
#else
        (void)oppPlayer;
        (void)fromReplayIdx;
        (void)maxFrames;
        return 0u;
#endif
    }

    bool brepPlayerStartMultiSlice(u32 startReplayIdx, u16 maxFrames)
    {
#ifdef __MWERKS__
        if (s_bp == NULL || maxFrames == 0u)
        {
            return false;
        }
        s_bp->multiActive = true;
        s_bp->multiStartIdx = startReplayIdx;
        s_bp->multiMaxFrames = maxFrames;
        s_bp->multiLastOff = 0xFFFFu;
        s_bp->multiValidMask = 0u;
        memset(s_bp->multiPrevC, 0, sizeof(s_bp->multiPrevC));
        memset(s_bp->multiPrevL, 0, sizeof(s_bp->multiPrevL));
        memset(s_bp->multiPrevR, 0, sizeof(s_bp->multiPrevR));
        memset(s_bp->multiInputs, 0, sizeof(s_bp->multiInputs));
        return brepPlayerStepMultiSlice(0u);
#else
        (void)startReplayIdx;
        (void)maxFrames;
        return false;
#endif
    }

    bool brepPlayerStepMultiSlice(u16 frameOff)
    {
#ifdef __MWERKS__
        if (s_bp == NULL || !s_bp->multiActive || frameOff >= s_bp->multiMaxFrames)
        {
            if (s_bp != NULL) s_bp->multiValidMask = 0u;
            return false;
        }
        if (s_bp->multiLastOff == frameOff)
        {
            return s_bp->multiValidMask != 0u;
        }
        u32 idx = s_bp->multiStartIdx + static_cast<u32>(frameOff);
        if (!ensureReplayIdxLoaded(s_bp, idx))
        {
            s_bp->multiActive = false;
            s_bp->multiValidMask = 0u;
            return false;
        }
        u32 local = idx - s_bp->chunkHdr.firstFrame;
        u8 mask = 0u;
        for (int p = 0; p < 4; p++)
        {
            if (decodeBrepPortInput(s_bp, p, local, s_bp->multiPrevC[p], s_bp->multiPrevL[p], s_bp->multiPrevR[p],
                                    s_bp->multiInputs[p]))
            {
                mask |= static_cast<u8>(1u << p);
            }
        }
        s_bp->multiValidMask = mask;
        s_bp->multiLastOff = frameOff;
        return mask != 0u;
#else
        (void)frameOff;
        return false;
#endif
    }

    bool brepPlayerReadSliceInput(int playerNo, record::Input& out)
    {
#ifdef __MWERKS__
        if (s_bp == NULL || !s_bp->multiActive || playerNo < 0 || playerNo >= 4
            || (s_bp->multiValidMask & (1u << playerNo)) == 0u)
        {
            return false;
        }
        out = s_bp->multiInputs[playerNo];
        return true;
#else
        (void)playerNo;
        (void)out;
        return false;
#endif
    }

    void brepPlayerStopMultiSlice()
    {
#ifdef __MWERKS__
        if (s_bp != NULL)
        {
            s_bp->multiActive = false;
            s_bp->multiValidMask = 0u;
            s_bp->multiLastOff = 0xFFFFu;
        }
#endif
    }
}
}
