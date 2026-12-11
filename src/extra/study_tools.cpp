#include "extra/study_tools.h"

#include <cstdio>
#include <ft/fighter.h>
#include <gf/gf_pad_status.h>
#include <so/so_module_accesser.h>
#ifdef __MWERKS__
#include <so/motion/so_motion_module_impl.h>
#endif
#include <string.h>

#include "extra/anti_crutch.h"
#include "extra/attack_editor.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/fighter_swap.h"
#include "extra/move_framedata.h"
#include "extra/net_alloc.h"
#include "extra/stage_geom.h"
#include "extra/study_tools_core.h"
#include "extra/tech_encyclopedia_core.h"
#include "extra/wave_b_lab.h"
#include "main/game/fighters.h"
#include "main/game/pad_inmatch.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/storage/file_io.h"
#include "main/storage/notice.h"
#include "main/storage/share_code.h"
#include "main/ui/menu.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_bits.h"
#include "shared/log.h"
#include "shared/math_util.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        using namespace ui::style;

        enum {
            kMaxCombatSubs = 192,
            kStickThresh = 40,
            kParamWeight = 3041u,
            kParamGravity = 3023u,
            kParamMaxFall = 3024u,
            kParamAirBrakeX = 3030u,
            kAtkVisibleRows = 10,
            kSdOpNone = 0,
            kSdOpMkdirAtk = 1,
            kSdOpWriteAtk = 2,
            kSdOpMkdirShare = 3,
            kSdOpWriteShare = 4,
            kSdOpReadShare = 5
        };

#if TM_TEST_TELEMETRY
        enum { kStudyDebugMagic = 0x544D534Du }; // "TMSM"
        struct StudyDebugBlock {
            u32 magic;       // +0x00 "TMSM"
            u32 openModal;   // +0x04 StudyModalKind
            s32 p1FtKind;    // +0x08
            s32 subId;       // +0x0C
            u16 startup;     // +0x10
            u16 faf;         // +0x12
            s16 killNoDi;    // +0x14 (-1 if never)
            s16 killSurvDi;  // +0x16 (-1 if never)
            s16 ccTumble;    // +0x18 (-1 if never)
            u16 dirtyCount;  // +0x1A
            u16 shareLen;    // +0x1C
            u16 drawCalls;   // +0x1E
        };
        TM_STATIC_ASSERT(sizeof(StudyDebugBlock) == 0x20, tm_study_debug_block_size);
#endif

        struct StudyToolsNet {
#if TM_TEST_TELEMETRY
            StudyDebugBlock debug;
#endif
            ModalAnim anim;
            u8 openModal;
            u8 lastModal;
            u8 ctrlType;
            u8 cursor;
            u8 scroll;
            u8 wallDir;
            u8 wallTicks;
            u8 dirHeldX;
            u8 dirHeldY;
            u8 repeatX;
            u8 repeatY;

            // Live fighter context tracked from match frames.
            s32 p1FtKind;
            s32 cpuFtKind;
            u16 lastP1AttackSub;
            u8 hasLiveCpu;
            u8 liveDefValid;
            char p1Name[20];
            char cpuName[20];
            KbDefenderParams liveDef;
            KbBlastZones liveBz;
            float liveFloorLeftX;
            float liveFloorRightX;
            float liveFloorY;
            float liveCpuX;
            float liveCpuY;

            // Move & Kill % Lab state.
            u16 combatSubs[kMaxCombatSubs];
            u16 combatSubCount;
            u16 moveIdx;
            u8 hbIdx;
            u8 posPreset;      // StudyPosPreset
            u8 refVictimIdx;   // 0..4 when solo (or cycles Live CPU + refs)
            u8 staleHits;      // 0..9
            MoveProfile profile;
            bool profileValid;
            KbKillPercentResult killRes;
            KbCutoffResult cutRes;
            bool kbSolved;

            // Attack Stat Editor state.
            u16 atkSubs[kMaxCombatSubs];
            u16 atkSubCount;
            u16 atkMoveIdx;
            u8 atkHbIdx;
            u8 atkConfirmReset;
            u8 atkConfirmResetMove;
            HitboxRef atkRefs[kAtkMaxSubHitboxes];
            int atkRefCount;
            HitboxStats atkStats;
            bool atkHasHitbox;
            KbKillPercentResult atkKillRes;
            KbCutoffResult atkCutRes;
            bool atkKbSolved;
            char atkStatus[56];

            // Lab Share Code state.
            u8 shareScope;
            u8 shareKeypadOpen;
            u8 shareKeyCursor;
            u8 shareConfirmClear;
            u8 shareLineCount;
            u8 shareKeypadColKind; // 0 neutral, 1 good, 2 bad, 3 okay
            u16 shareHiddenChars;
            storage::ShareCodeScratch shareScratch;
            char shareCode[storage::kShareMaxCodeChars];
            char shareInput[kShareInputCap];
            char shareImportTmp[storage::kShareMaxCodeChars];
            char shareLines[8][52];
            char shareStatus[56];
            char shareKeypadMsg[56];
            u8 shareStatusKind; // 0 neutral, 1 ok, 2 err
            main::Settings settingsBackup;

            // DMA-safe async SD I/O job (atk_diff.txt, share_code.txt, share_import.txt).
            storage::Job sdJob;
            u8 sdOp;
            u8* sdBuf;
            u32 sdBytes;
            char diffBuf[kAtkDiffBufBytes];

            // Tech Guide (modalKind = 4) & Warm-Up Playlist (modalKind = 5) state.
            u8 techCat;
            u8 warmupPresetSel;
            u8 pendingCloseLabMenu;
            u8 padWaveB;
        };

        StudyToolsNet* s_net = NULL;

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void copyNameSafe(char* dst, int cap, const char* src, const char* fallback)
        {
            const char* s = (src != NULL && src[0] != '\0') ? src : fallback;
            int i = 0;
            while (s[i] != '\0' && i < cap - 1)
            {
                dst[i] = s[i];
                i++;
            }
            dst[i] = '\0';
        }

        void syncTelemetry(StudyToolsNet& net)
        {
#if TM_TEST_TELEMETRY
            net.debug.magic = kStudyDebugMagic;
            net.debug.openModal = net.openModal;
            net.debug.p1FtKind = net.p1FtKind;
            if (net.openModal == kStudyModalAttackEdit && net.atkSubCount > 0u)
            {
                net.debug.subId = static_cast<s32>(net.atkSubs[net.atkMoveIdx]);
            }
            else if (net.combatSubCount > 0u)
            {
                net.debug.subId = static_cast<s32>(net.combatSubs[net.moveIdx]);
            }
            else
            {
                net.debug.subId = -1;
            }
            net.debug.startup = net.profileValid ? net.profile.startupFrame : 0u;
            net.debug.faf = net.profileValid ? net.profile.faf : 0u;
            const KbKillPercentResult& kr = (net.openModal == kStudyModalAttackEdit) ? net.atkKillRes : net.killRes;
            const KbCutoffResult& cr = (net.openModal == kStudyModalAttackEdit) ? net.atkCutRes : net.cutRes;
            bool solved = (net.openModal == kStudyModalAttackEdit) ? net.atkKbSolved : net.kbSolved;
            net.debug.killNoDi = (solved && kr.killsNoDi) ? static_cast<s16>(f2i(kr.noDiPct + 0.5f)) : static_cast<s16>(-1);
            net.debug.killSurvDi = (solved && kr.killsOptimalSurvival) ? static_cast<s16>(f2i(kr.optimalSurvivalDiPct + 0.5f)) : static_cast<s16>(-1);
            net.debug.ccTumble = (solved && cr.hasCcTumble) ? static_cast<s16>(f2i(cr.ccTumblePct + 0.5f)) : static_cast<s16>(-1);
            net.debug.dirtyCount = attackEditorDirtyCount();
            net.debug.shareLen = static_cast<u16>(strlen(net.shareCode));
#else
            (void)net;
#endif
        }

        const char* confirmBtnLabel(u8 ctrlType)
        {
            return (ctrlType == gfPadType::WIIMOTE) ? "2" : "A";
        }

        const char* backBtnLabel(u8 ctrlType)
        {
            return (ctrlType == gfPadType::WIIMOTE) ? "1" : "B";
        }

        const char* fastRepeatBadgeLabel(u8 ctrlType)
        {
            if (ctrlType == gfPadType::WIIMOTE) return "Hold B";
            if (ctrlType == gfPadType::NUNCHUK) return "Hold 1";
            return "Hold R";
        }

        int readFighterMotionHint(Fighter* fPtr)
        {
#ifdef __MWERKS__
            const soModuleEnumeration* m = fPtr != NULL ? game::fighterModules(fPtr) : NULL;
            if (m != NULL && game::isRam(m->m_motionModule))
            {
                return m->m_motionModule->getNum();
            }
#else
            (void)fPtr;
#endif
            return 0;
        }

        void refreshShareCodeLines(StudyToolsNet& net)
        {
            int hidden = 0;
            net.shareLineCount = static_cast<u8>(studyWrapCodeLines(net.shareCode, 49, net.shareLines, 8, &hidden));
            net.shareHiddenChars = static_cast<u16>(hidden > 0 ? (hidden > 65535 ? 65535 : hidden) : 0);
        }

        void refreshShareKeypadValidation(StudyToolsNet& net)
        {
            if (net.shareInput[0] == '\0')
            {
                snprintf(net.shareKeypadMsg, sizeof(net.shareKeypadMsg), "Type a code or load share_import.txt");
                net.shareKeypadColKind = 0u;
                return;
            }
            storage::ShareCodeInfo info;
            storage::ShareCodeResult ir = storage::inspectShareCode(net.shareInput, info, net.shareScratch);
            if (ir == storage::kShareOk)
            {
                snprintf(net.shareKeypadMsg, sizeof(net.shareKeypadMsg), "Code valid - %u section(s)",
                         static_cast<unsigned>(info.areaCount));
                net.shareKeypadColKind = 1u;
            }
            else if ((ir == storage::kShareErrBadPadding || ir == storage::kShareErrTruncated)
                     && static_cast<int>(strlen(net.shareInput)) < 18)
            {
                int rawN = 0;
                for (int k = 0; net.shareInput[k] != '\0'; k++)
                {
                    if (net.shareInput[k] != '-') rawN++;
                }
                snprintf(net.shareKeypadMsg, sizeof(net.shareKeypadMsg), "Keep typing... (%d entered)", rawN);
                net.shareKeypadColKind = 0u;
            }
            else
            {
                snprintf(net.shareKeypadMsg, sizeof(net.shareKeypadMsg), "%s", studyShareErrText(ir));
                net.shareKeypadColKind = 3u;
            }
        }

        storage::ShareCodeResult applyStudyShareCode(StudyToolsNet& net, const char* code,
                                                     storage::ShareCodeStats& stats)
        {
            // Preserve user-local system toggles across import and pass current settings
            // as areaDefaults so shorter payloads keep existing fields instead of zero-filling.
            const u8 prevOfflineVs = main::settings().general.offlineVersus;
            const u8 prevFrameAdv = main::settings().general.frameAdvance;
            net.settingsBackup = main::settings();
            storage::ShareCodeResult ar = storage::applyShareCode(
                code, main::settings(), kStudyShareAllowedMask, net.shareScratch, &stats, &net.settingsBackup);
            main::settings().general.offlineVersus = prevOfflineVs;
            main::settings().general.frameAdvance = prevFrameAdv;
            if (ar == storage::kShareOk && stats.appliedMask != 0u)
            {
                lab::applyPercent(main::kSideHuman);
                lab::applyPercent(main::kSideCpu);
                lab::osdSettingsChanged();
            }
            return ar;
        }

        void finishSdJob(StudyToolsNet& net, bool waitNow)
        {
            while (net.sdOp != kSdOpNone)
            {
                int res = storage::kOk;
                int st = 0;
                if (waitNow)
                {
                    res = net.sdJob.wait(1500u, st);
                }
                else if (!net.sdJob.poll(res, st))
                {
                    return;
                }
                u8 op = net.sdOp;
                if (op == kSdOpMkdirAtk || op == kSdOpMkdirShare)
                {
                    const bool isAtk = (op == kSdOpMkdirAtk);
                    if (res == storage::kOk && net.sdBuf != NULL && net.sdBytes > 0u)
                    {
                        const char* fname = isAtk ? "atk_diff.txt" : "share_code.txt";
                        if (net.sdJob.write(fname, net.sdBuf, net.sdBytes))
                        {
                            net.sdOp = isAtk ? kSdOpWriteAtk : kSdOpWriteShare;
                            if (waitNow)
                            {
                                continue;
                            }
                            return;
                        }
                        res = storage::kWriteFailed;
                    }
                    // DMA has not touched net.sdBuf during makeFolder(); always safe to free.
                    storage::freeWriteBuffer(net.sdBuf, storage::kOk);
                    net.sdBytes = 0u;
                    net.sdOp = kSdOpNone;
                    if (isAtk)
                    {
                        snprintf(net.atkStatus, sizeof(net.atkStatus), "SD export failed (%s)",
                                 storage::resultText(res));
                    }
                    else
                    {
                        snprintf(net.shareStatus, sizeof(net.shareStatus), "Code ready (SD %s)",
                                 storage::resultText(res));
                        net.shareStatusKind = 2u;
                    }
                    return;
                }
                if (op == kSdOpWriteAtk)
                {
                    storage::freeWriteBuffer(net.sdBuf, res);
                    net.sdBytes = 0u;
                    net.sdOp = kSdOpNone;
                    if (res == storage::kOk)
                    {
                        snprintf(net.atkStatus, sizeof(net.atkStatus), "Exported /Project+/tm/atk_diff.txt");
                        storage::notice(storage::kNoticeOk, "Exported atk_diff.txt");
                    }
                    else
                    {
                        snprintf(net.atkStatus, sizeof(net.atkStatus), "SD write failed (%s)",
                                 storage::resultText(res));
                    }
                    return;
                }
                if (op == kSdOpWriteShare)
                {
                    storage::freeWriteBuffer(net.sdBuf, res);
                    net.sdBytes = 0u;
                    net.sdOp = kSdOpNone;
                    if (res == storage::kOk)
                    {
                        snprintf(net.shareStatus, sizeof(net.shareStatus), "Saved to /Project+/tm/share_code.txt");
                        net.shareStatusKind = 1u;
                        storage::notice(storage::kNoticeOk, "Saved share_code.txt");
                    }
                    else
                    {
                        snprintf(net.shareStatus, sizeof(net.shareStatus), "Code ready (SD %s)",
                                 storage::resultText(res));
                        net.shareStatusKind = 2u;
                    }
                    return;
                }
                if (op == kSdOpReadShare)
                {
                    if (res == storage::kOk && net.sdBuf != NULL && net.sdBytes > 0u)
                    {
                        int n = studyExtractShareCodeText(reinterpret_cast<const char*>(net.sdBuf),
                                                          static_cast<int>(net.sdBytes), net.shareImportTmp,
                                                          sizeof(net.shareImportTmp));
                        storage::freeReadBuffer(net.sdBuf, res, st);
                        net.sdBytes = 0u;
                        net.sdOp = kSdOpNone;
                        if (n <= 0)
                        {
                            snprintf(net.shareStatus, sizeof(net.shareStatus), "share_import.txt is empty");
                            net.shareStatusKind = 2u;
                            return;
                        }
                        storage::ShareCodeStats stats;
                        storage::ShareCodeResult ar = applyStudyShareCode(net, net.shareImportTmp, stats);
                        if (ar == storage::kShareOk && stats.appliedMask != 0u)
                        {
                            memcpy(net.shareCode, net.shareImportTmp, sizeof(net.shareCode));
                            refreshShareCodeLines(net);
                            int areas = 0;
                            for (int b = 0; b < 32; b++)
                            {
                                if ((stats.appliedMask & (1u << b)) != 0u) areas++;
                            }
                            snprintf(net.shareStatus, sizeof(net.shareStatus), "Applied %d sections from SD", areas);
                            net.shareStatusKind = 1u;
                            storage::notice(storage::kNoticeOk, "Applied Lab Share Code");
                            syncTelemetry(net);
                        }
                        else
                        {
                            const char* why = (ar == storage::kShareOk) ? "No importable settings" : studyShareErrText(ar);
                            snprintf(net.shareStatus, sizeof(net.shareStatus), "Import failed: %s", why);
                            net.shareStatusKind = 2u;
                        }
                    }
                    else
                    {
                        if (res != storage::kBusy)
                        {
                            storage::freeReadBuffer(net.sdBuf, res, st);
                        }
                        else
                        {
                            net.sdBuf = NULL;
                        }
                        net.sdBytes = 0u;
                        net.sdOp = kSdOpNone;
                        snprintf(net.shareStatus, sizeof(net.shareStatus), "Read failed (%s)",
                                 storage::resultText(res));
                        net.shareStatusKind = 2u;
                    }
                    return;
                }
                return;
            }
        }

        void reportWriteStartFailure(StudyToolsNet& net, u8 mkdirOp, const char* reason)
        {
            if (mkdirOp == kSdOpMkdirAtk)
            {
                snprintf(net.atkStatus, sizeof(net.atkStatus), "Logged (%s)", reason);
            }
            else
            {
                snprintf(net.shareStatus, sizeof(net.shareStatus), "Code ready (%s)", reason);
                net.shareStatusKind = 2u;
            }
        }

        bool startTextWrite(StudyToolsNet& net, const char* text, u8 mkdirOp)
        {
            if (text == NULL)
            {
                return false;
            }
            if (net.sdOp != kSdOpNone)
            {
                reportWriteStartFailure(net, mkdirOp, "SD busy");
                return false;
            }
            int wChk = storage::writable();
            if (wChk != storage::kOk)
            {
                if (mkdirOp == kSdOpMkdirAtk)
                {
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "Logged (SD %s)", storage::resultText(wChk));
                }
                else
                {
                    snprintf(net.shareStatus, sizeof(net.shareStatus), "Code ready (SD %s)", storage::resultText(wChk));
                    net.shareStatusKind = 2u;
                }
                return false;
            }
            u32 len = static_cast<u32>(strlen(text));
            if (len == 0u)
            {
                reportWriteStartFailure(net, mkdirOp, "empty");
                return false;
            }
            u32 padLen = storage::padded(len);
            u8* buf = storage::allocWriteBuffer(padLen);
            if (buf == NULL)
            {
                reportWriteStartFailure(net, mkdirOp, "SD buffer busy");
                return false;
            }
            memcpy(buf, text, len);
            if (padLen > len)
            {
                // Pad remainder of 32-byte SDIO block with spaces + trailing newline (zero binary NULs).
                memset(buf + len, ' ', padLen - len);
                buf[padLen - 1u] = '\n';
            }
            net.sdBuf = buf;
            net.sdBytes = padLen;
            if (!net.sdJob.makeFolder())
            {
                storage::freeWriteBuffer(net.sdBuf, storage::kOk);
                net.sdBytes = 0u;
                reportWriteStartFailure(net, mkdirOp, "SD folder failed");
                return false;
            }
            net.sdOp = mkdirOp;
            return true;
        }

        void refreshLiveContext(StudyToolsNet& net)
        {
            net.p1FtKind = -1;
            net.cpuFtKind = -1;
            net.hasLiveCpu = 0u;
            net.liveDefValid = 0u;
            net.liveDef = kbDefaultDefender();
            net.liveBz = kbMakeBlastZones(-220.0f, 220.0f, 180.0f, -140.0f);
            net.liveFloorLeftX = -85.0f;
            net.liveFloorRightX = 85.0f;
            net.liveFloorY = 0.0f;
            net.liveCpuX = 0.0f;
            net.liveCpuY = 0.0f;
            copyNameSafe(net.p1Name, sizeof(net.p1Name), NULL, "P1");
            copyNameSafe(net.cpuName, sizeof(net.cpuName), NULL, "CPU");

            StageGeometry geom;
            if (queryStageGeometry(geom, false, false))
            {
                if (geom.blast.valid)
                {
                    net.liveBz = kbMakeBlastZones(geom.blast.left, geom.blast.right, geom.blast.top, geom.blast.bottom);
                }
                if (geom.floor.valid)
                {
                    net.liveFloorLeftX = geom.floor.leftX;
                    net.liveFloorRightX = geom.floor.rightX;
                    net.liveFloorY = geom.floor.centerY;
                }
            }
            else
            {
                BlastZones bz;
                if (readBlastZones(bz) && bz.valid)
                {
                    net.liveBz = kbMakeBlastZones(bz.left, bz.right, bz.top, bz.bottom);
                }
            }

            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            game::FighterRef hmnRef;
            game::FighterRef cpuRef;
            bool haveHmn = false;
            bool haveCpu = false;
            findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu);

            if (haveHmn && game::isRam(hmnRef.fighter))
            {
                net.p1FtKind = game::fighterKind(hmnRef.entryId);
                copyNameSafe(net.p1Name, sizeof(net.p1Name), fighterNameForPlayer(hmnRef.playerNo), "P1");
            }
            if (haveCpu && game::isRam(cpuRef.fighter))
            {
                net.hasLiveCpu = 1u;
                net.cpuFtKind = game::fighterKind(cpuRef.entryId);
                copyNameSafe(net.cpuName, sizeof(net.cpuName), fighterNameForPlayer(cpuRef.playerNo), "CPU");
                game::FighterState fs;
                if (game::readState(cpuRef, fs))
                {
                    net.liveCpuX = fs.x;
                    net.liveCpuY = fs.y;
                }
                if (game::isRam(cpuRef.fighter->m_moduleAccesser))
                {
                    float wt = extraConstFloat(cpuRef.fighter->m_moduleAccesser, kParamWeight);
                    float gr = extraConstFloat(cpuRef.fighter->m_moduleAccesser, kParamGravity);
                    float mf = extraConstFloat(cpuRef.fighter->m_moduleAccesser, kParamMaxFall);
                    float af = extraConstFloat(cpuRef.fighter->m_moduleAccesser, kParamAirBrakeX);
                    if (wt > 10.0f && wt < 500.0f) net.liveDef.weight = wt;
                    if (gr > 0.005f && gr < 2.0f) net.liveDef.gravity = gr;
                    if (mf > 0.2f && mf < 10.0f) net.liveDef.maxFallSpeed = mf;
                    if (af >= 0.0f && af < 1.0f) net.liveDef.airFriction = af;
                    net.liveDefValid = 1u;
                }
            }
        }

        KbDefenderParams buildStudyDefender(const StudyToolsNet& net, const char*& outVictimName)
        {
            KbDefenderParams def = kbDefaultDefender();
            bool useLive = (net.hasLiveCpu != 0u && net.liveDefValid != 0u && net.refVictimIdx == 0u);
            if (useLive)
            {
                def = net.liveDef;
                outVictimName = net.cpuName;
            }
            else
            {
                int rIdx = (net.hasLiveCpu != 0u && net.liveDefValid != 0u) ? (static_cast<int>(net.refVictimIdx) - 1)
                                                                            : static_cast<int>(net.refVictimIdx);
                const StudyRefVictim& rv = studyRefVictim(rIdx);
                def.weight = rv.weight;
                def.gravity = rv.gravity;
                def.maxFallSpeed = rv.maxFall;
                def.airFriction = rv.airFriction;
                outVictimName = rv.name;
            }
            def.facingRight = true;
            if (net.posPreset == kStudyPosCurrent && net.hasLiveCpu != 0u)
            {
                def.startX = net.liveCpuX;
                def.startY = net.liveCpuY;
            }
            else if (net.posPreset == kStudyPosEdge)
            {
                def.startX = net.liveFloorRightX - 6.0f;
                def.startY = net.liveFloorY;
            }
            else
            {
                def.startX = 0.0f;
                def.startY = net.liveFloorY;
            }
            return def;
        }

        void recomputeMoveProfileAndKb(StudyToolsNet& net)
        {
            net.profileValid = false;
            net.kbSolved = false;
            if (net.combatSubCount == 0u || net.p1FtKind < 0)
            {
                syncTelemetry(net);
                return;
            }
            if (net.moveIdx >= net.combatSubCount) net.moveIdx = 0u;
            u16 subId = net.combatSubs[net.moveIdx];

            game::FighterRef hmn;
            Fighter* fPtr = game::findFighter(false, hmn) ? hmn.fighter : NULL;
            if (!moveBuildProfile(fPtr, net.p1FtKind, subId, net.profile))
            {
                syncTelemetry(net);
                return;
            }
            net.profileValid = true;
            if (net.profile.hitboxCount == 0u)
            {
                net.hbIdx = 0u;
                syncTelemetry(net);
                return;
            }
            if (net.hbIdx >= net.profile.hitboxCount) net.hbIdx = 0u;
            moveComputeShieldAdvantage(net.profile, static_cast<int>(net.hbIdx));
            const MoveHitboxInfo& hb = net.profile.hitboxes[net.hbIdx];
            float stale = kbStaleConsecutiveMult(static_cast<int>(net.staleHits));
            KbHitboxParams hp = studyHitboxFromMoveInfo(hb, stale, true);
            const char* vn = NULL;
            KbDefenderParams def = buildStudyDefender(net, vn);
            studySolveMoveKillAndCutoff(hp, def, net.liveBz, net.killRes, net.cutRes);
            net.kbSolved = true;
            syncTelemetry(net);
        }

        void populateMoveLab(StudyToolsNet& net)
        {
            net.combatSubCount = 0u;
            net.moveIdx = 0u;
            net.hbIdx = 0u;
            if (net.p1FtKind < 0)
            {
                recomputeMoveProfileAndKb(net);
                return;
            }
            game::FighterRef hmn;
            Fighter* fPtr = game::findFighter(false, hmn) ? hmn.fighter : NULL;
            u16 total = moveSubactionCount(net.p1FtKind, readFighterMotionHint(fPtr));
            if (total > kMoveMaxSubactions) total = kMoveMaxSubactions;
            for (u16 s = 0u; s < total && net.combatSubCount < kMaxCombatSubs; s++)
            {
                const char* nm = moveSubactionName(net.p1FtKind, s);
                if (nm == NULL || nm[0] == '\0') continue;
                // Keep all attacks, grabs, throws, and specials (skip Walk/Wait/Damage/Fall noise).
                bool keep = (strncmp(nm, "Attack", 6) == 0 || strncmp(nm, "Special", 7) == 0
                             || strncmp(nm, "Catch", 5) == 0 || strncmp(nm, "Throw", 5) == 0
                             || strncmp(nm, "CliffAttack", 11) == 0 || strncmp(nm, "DownAttack", 10) == 0
                             || strncmp(nm, "GlideAttack", 11) == 0);
                if (!keep) continue;
                if (moveBuildProfile(fPtr, net.p1FtKind, s, net.profile)
                    && (net.profile.hitboxCount > 0u || net.profile.activeSpanCount > 0u
                        || net.profile.throwFrame > 0u))
                {
                    if (s == net.lastP1AttackSub)
                    {
                        net.moveIdx = net.combatSubCount;
                    }
                    net.combatSubs[net.combatSubCount++] = s;
                }
            }
            recomputeMoveProfileAndKb(net);
        }

        void refreshAttackEditorSelection(StudyToolsNet& net)
        {
            net.atkRefCount = 0;
            net.atkHasHitbox = false;
            net.atkKbSolved = false;
            if (net.atkSubCount == 0u)
            {
                syncTelemetry(net);
                return;
            }
            if (net.atkMoveIdx >= net.atkSubCount) net.atkMoveIdx = 0u;
            u16 subId = net.atkSubs[net.atkMoveIdx];
            net.atkRefCount = attackEditorScanSubaction(subId, net.atkRefs, kAtkMaxSubHitboxes);
            if (net.atkRefCount <= 0)
            {
                net.atkHbIdx = 0u;
                syncTelemetry(net);
                return;
            }
            if (net.atkHbIdx >= static_cast<u8>(net.atkRefCount)) net.atkHbIdx = 0u;
            if (attackEditorDecodeHitbox(net.atkRefs[net.atkHbIdx], net.atkStats))
            {
                net.atkHasHitbox = true;
                KbHitboxParams hp = studyHitboxFromEditorStats(net.atkStats, 1.0f, true);
                const char* vn = NULL;
                KbDefenderParams def = buildStudyDefender(net, vn);
                studySolveMoveKillAndCutoff(hp, def, net.liveBz, net.atkKillRes, net.atkCutRes);
                net.atkKbSolved = true;
            }
            syncTelemetry(net);
        }

        void populateAttackEditor(StudyToolsNet& net)
        {
            net.atkSubCount = 0u;
            net.atkMoveIdx = 0u;
            net.atkHbIdx = 0u;
            net.atkConfirmReset = 0u;
            net.atkConfirmResetMove = 0u;
            net.atkStatus[0] = '\0';
            game::FighterRef hmn;
            Fighter* fPtr = game::findFighter(false, hmn) ? hmn.fighter : NULL;
            if (net.p1FtKind < 0 || !attackEditorBindFighter(net.p1FtKind, readFighterMotionHint(fPtr)))
            {
                snprintf(net.atkStatus, sizeof(net.atkStatus), "Could not bind P1 Fit*.pac");
                refreshAttackEditorSelection(net);
                return;
            }
            u16 total = attackEditorSubactionCount();
            for (u16 s = 0u; s < total && net.atkSubCount < kMaxCombatSubs; s++)
            {
                HitboxRef probe[1];
                if (attackEditorScanSubaction(s, probe, 1) > 0)
                {
                    if (s == net.lastP1AttackSub)
                    {
                        net.atkMoveIdx = net.atkSubCount;
                    }
                    net.atkSubs[net.atkSubCount++] = s;
                }
            }
            refreshAttackEditorSelection(net);
        }

        void generateShareCode(StudyToolsNet& net, bool saveSd)
        {
            u32 mask = studyShareScopeMask(net.shareScope);
            storage::ShareCodeStats st;
            storage::ShareCodeResult r =
                storage::encodeShareCode(main::settings(), mask, net.shareCode, sizeof(net.shareCode),
                                         net.shareScratch, &st);
            if (r != storage::kShareOk)
            {
                net.shareCode[0] = '\0';
                refreshShareCodeLines(net);
                snprintf(net.shareStatus, sizeof(net.shareStatus), "Encode failed: %s", studyShareErrText(r));
                net.shareStatusKind = 2u;
                syncTelemetry(net);
                return;
            }
            refreshShareCodeLines(net);
            {
                int totalLen = static_cast<int>(strlen(net.shareCode));
                const int kChunk = 120;
                int chunks = (totalLen + kChunk - 1) / kChunk;
                if (chunks < 1) chunks = 1;
                for (int c = 0; c < chunks; c++)
                {
                    int off = c * kChunk;
                    int take = totalLen - off;
                    if (take > kChunk) take = kChunk;
                    TM_LOG("[SHARECODE %d/%d] (%s): %.*s\n", c + 1, chunks,
                           studyShareScopeName(net.shareScope), take, net.shareCode + off);
                }
            }
            snprintf(net.shareStatus, sizeof(net.shareStatus), "Ready to share (%s)",
                     studyShareScopeName(net.shareScope));
            net.shareStatusKind = 1u;
            if (saveSd)
            {
                startTextWrite(net, net.shareCode, kSdOpMkdirShare);
            }
            syncTelemetry(net);
        }

        void triggerWallTap(StudyToolsNet& net, u8 dir)
        {
            net.wallDir = dir;
            net.wallTicks = 5u;
            game::playMenuWallTap();
        }

        int stepRepeat(u8& held, u8& timer, bool active, bool fast)
        {
            if (!active)
            {
                held = 0u;
                timer = 0u;
                return 0;
            }
            if (held == 0u)
            {
                held = 1u;
                timer = 0u;
                return 1;
            }
            if (fast)
            {
                timer++;
                if (timer >= kRepeatFast)
                {
                    timer = 0u;
                    return 1;
                }
                return 0;
            }
            if (timer < kRepeatStart)
            {
                timer++;
                return (timer == kRepeatStart) ? 1 : 0;
            }
            timer++;
            if (timer >= static_cast<u8>(kRepeatStart + kRepeatEvery))
            {
                timer = kRepeatStart;
                return 1;
            }
            return 0;
        }

        void stepMoveKbModal(StudyToolsNet& net, const main::MenuPad& pad, bool fast)
        {
            const game::InMatchPad& m = game::inMatchPad(pad.controllerType);
            if ((pad.pressed & (m.start | game::kPadB)) != 0u)
            {
                ui::menuSound(game::kSoundBack);
                net.openModal = kStudyModalNone;
                modalAnimClose(net.anim);
                syncTelemetry(net);
                return;
            }
            bool up = (pad.held & game::kPadDUp) != 0u || pad.stickY > kStickThresh;
            bool down = (pad.held & game::kPadDDown) != 0u || pad.stickY < -kStickThresh;
            bool left = (pad.held & game::kPadDLeft) != 0u || pad.stickX < -kStickThresh;
            bool right = (pad.held & game::kPadDRight) != 0u || pad.stickX > kStickThresh;

            if (up != down && stepRepeat(net.dirHeldY, net.repeatY, true, false) != 0)
            {
                int next = static_cast<int>(net.cursor) + (down ? 1 : -1);
                if (next < 0) next = 4;
                if (next > 4) next = 0;
                net.cursor = static_cast<u8>(next);
                ui::menuSound(game::kSoundMove);
            }
            else if (up == down)
            {
                net.dirHeldY = 0u;
                net.repeatY = 0u;
            }

            int hDir = 0;
            bool wrap = false;
            if ((pad.pressed & game::kPadA) != 0u)
            {
                hDir = 1;
                wrap = true;
            }
            else if (left != right && stepRepeat(net.dirHeldX, net.repeatX, true, fast) != 0)
            {
                hDir = right ? 1 : -1;
            }
            else if (left == right)
            {
                net.dirHeldX = 0u;
                net.repeatX = 0u;
            }

            if (hDir == 0) return;

            bool changed = false;
            if (net.cursor == 0u && net.combatSubCount > 1u)
            {
                int step = fast ? 10 : 1;
                int next = static_cast<int>(net.moveIdx) + hDir * step;
                if (wrap) next = (next % net.combatSubCount + net.combatSubCount) % net.combatSubCount;
                else if (next < 0) next = 0;
                else if (next >= static_cast<int>(net.combatSubCount)) next = net.combatSubCount - 1;
                if (next != static_cast<int>(net.moveIdx))
                {
                    net.moveIdx = static_cast<u16>(next);
                    net.hbIdx = 0u;
                    changed = true;
                }
            }
            else if (net.cursor == 1u && net.profileValid && net.profile.hitboxCount > 1u)
            {
                int n = static_cast<int>(net.profile.hitboxCount);
                int next = static_cast<int>(net.hbIdx) + hDir;
                if (wrap) next = (next + n) % n;
                if (next >= 0 && next < n && next != static_cast<int>(net.hbIdx))
                {
                    net.hbIdx = static_cast<u8>(next);
                    changed = true;
                }
            }
            else if (net.cursor == 2u)
            {
                int next = static_cast<int>(net.posPreset) + hDir;
                if (wrap) next = (next + kStudyPosCount) % kStudyPosCount;
                if (next >= 0 && next < kStudyPosCount && next != static_cast<int>(net.posPreset))
                {
                    net.posPreset = static_cast<u8>(next);
                    changed = true;
                }
            }
            else if (net.cursor == 3u)
            {
                int totalV = kStudyRefVictimCount + ((net.hasLiveCpu != 0u && net.liveDefValid != 0u) ? 1 : 0);
                int next = static_cast<int>(net.refVictimIdx) + hDir;
                if (wrap) next = (next + totalV) % totalV;
                if (next >= 0 && next < totalV && next != static_cast<int>(net.refVictimIdx))
                {
                    net.refVictimIdx = static_cast<u8>(next);
                    changed = true;
                }
            }
            else if (net.cursor == 4u)
            {
                // Row 4 cycles Stale (0..9) or wraps on A.
                int next = static_cast<int>(net.staleHits) + hDir;
                if (wrap) next = (next + 10) % 10;
                if (next >= 0 && next <= 9 && next != static_cast<int>(net.staleHits))
                {
                    net.staleHits = static_cast<u8>(next);
                    changed = true;
                }
            }

            if (changed)
            {
                ui::menuSound(game::kSoundMove);
                recomputeMoveProfileAndKb(net);
            }
            else
            {
                triggerWallTap(net, hDir < 0 ? 1u : 2u);
            }
        }

        void stepAttackEditorModal(StudyToolsNet& net, const main::MenuPad& pad, bool fast)
        {
            const game::InMatchPad& m = game::inMatchPad(pad.controllerType);
            if ((pad.pressed & (m.start | game::kPadB)) != 0u)
            {
                ui::menuSound(game::kSoundBack);
                net.openModal = kStudyModalNone;
                net.atkConfirmReset = 0u;
                net.atkConfirmResetMove = 0u;
                modalAnimClose(net.anim);
                syncTelemetry(net);
                return;
            }
            bool up = (pad.held & game::kPadDUp) != 0u || pad.stickY > kStickThresh;
            bool down = (pad.held & game::kPadDDown) != 0u || pad.stickY < -kStickThresh;
            bool left = (pad.held & game::kPadDLeft) != 0u || pad.stickX < -kStickThresh;
            bool right = (pad.held & game::kPadDRight) != 0u || pad.stickX > kStickThresh;

            if (up != down && stepRepeat(net.dirHeldY, net.repeatY, true, false) != 0)
            {
                int next = static_cast<int>(net.cursor) + (down ? 1 : -1);
                if (next < 0) next = kAtkRowCount - 1;
                if (next >= kAtkRowCount) next = 0;
                net.cursor = static_cast<u8>(next);
                net.atkConfirmReset = 0u;
                net.atkConfirmResetMove = 0u;
                if (net.cursor < net.scroll) net.scroll = net.cursor;
                else if (net.cursor >= net.scroll + kAtkVisibleRows) net.scroll = static_cast<u8>(net.cursor - kAtkVisibleRows + 1);
                ui::menuSound(game::kSoundMove);
            }
            else if (up == down)
            {
                net.dirHeldY = 0u;
                net.repeatY = 0u;
            }

            bool confirm = (pad.pressed & game::kPadA) != 0u;
            int hDir = 0;
            if (left != right && stepRepeat(net.dirHeldX, net.repeatX, true, fast) != 0)
            {
                hDir = right ? 1 : -1;
            }
            else if (left == right)
            {
                net.dirHeldX = 0u;
                net.repeatX = 0u;
            }

            if (net.cursor == kAtkRowMove && (hDir != 0 || confirm) && net.atkSubCount > 1u)
            {
                int step = fast ? 10 : 1;
                int d = confirm ? 1 : hDir;
                int next = static_cast<int>(net.atkMoveIdx) + d * step;
                if (confirm) next = (next % net.atkSubCount + net.atkSubCount) % net.atkSubCount;
                else next = math::clampi(next, 0, static_cast<int>(net.atkSubCount) - 1);
                if (next != static_cast<int>(net.atkMoveIdx))
                {
                    net.atkMoveIdx = static_cast<u16>(next);
                    net.atkHbIdx = 0u;
                    ui::menuSound(game::kSoundMove);
                    refreshAttackEditorSelection(net);
                }
                else
                {
                    triggerWallTap(net, d < 0 ? 1u : 2u);
                }
                return;
            }
            if (net.cursor == kAtkRowHitbox && (hDir != 0 || confirm) && net.atkRefCount > 1)
            {
                int d = confirm ? 1 : hDir;
                int next = static_cast<int>(net.atkHbIdx) + d;
                if (confirm) next = (next + net.atkRefCount) % net.atkRefCount;
                else next = math::clampi(next, 0, net.atkRefCount - 1);
                if (next != static_cast<int>(net.atkHbIdx))
                {
                    net.atkHbIdx = static_cast<u8>(next);
                    ui::menuSound(game::kSoundMove);
                    refreshAttackEditorSelection(net);
                }
                else
                {
                    triggerWallTap(net, d < 0 ? 1u : 2u);
                }
                return;
            }

            // Numeric stat rows edit strictly via Left/Right (never silently mutated by A);
            // toggle rows (Rebound, Front-Only) accept both Left/Right and A.
            const bool allowEdit = (hDir != 0) || (confirm && studyAtkRowIsToggle(net.cursor));
            if (studyAtkRowIsEditable(net.cursor) && net.atkHasHitbox && allowEdit)
            {
                if (net.cursor == kAtkRowFrontOnly && net.atkStats.isSpecial == 0u)
                {
                    ui::menuSound(game::kSoundError);
                    return;
                }
                int d = (hDir != 0) ? hDir : 1;
                AtkField field = studyAtkRowToField(net.cursor);
                AtkResult ar;
                if (studyAtkRowIsFloat(net.cursor))
                {
                    float nv = studyAtkStepFloat(net.cursor, net.atkStats, d, fast);
                    ar = attackEditorPatchFloat(net.atkRefs[net.atkHbIdx], field, nv, false);
                }
                else
                {
                    s32 nv = studyAtkStepInt(net.cursor, net.atkStats, d, fast);
                    ar = attackEditorPatchInt(net.atkRefs[net.atkHbIdx], field, nv, false);
                }
                if (ar == kAtkOk)
                {
                    ui::menuSound(game::kSoundMove);
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "Patched %s (%u active)",
                             studyAtkRowLabel(net.cursor), static_cast<unsigned>(attackEditorDirtyCount()));
                    refreshAttackEditorSelection(net);
                }
                else if (ar == kAtkErrVarArg)
                {
                    ui::menuSound(game::kSoundError);
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "%s is variable-driven",
                             studyAtkRowLabel(net.cursor));
                }
                else
                {
                    triggerWallTap(net, d < 0 ? 1u : 2u);
                }
                return;
            }

            if (!confirm) return;

            if (net.cursor == kAtkRowUndo)
            {
                if (attackEditorUndo())
                {
                    ui::menuSound(game::kSoundConfirm);
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "Undid edit (%u active)",
                             static_cast<unsigned>(attackEditorDirtyCount()));
                    refreshAttackEditorSelection(net);
                }
                else
                {
                    ui::menuSound(game::kSoundError);
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "Nothing to undo");
                }
            }
            else if (net.cursor == kAtkRowRedo)
            {
                if (attackEditorRedo())
                {
                    ui::menuSound(game::kSoundConfirm);
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "Redid edit (%u active)",
                             static_cast<unsigned>(attackEditorDirtyCount()));
                    refreshAttackEditorSelection(net);
                }
                else
                {
                    ui::menuSound(game::kSoundError);
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "Nothing to redo");
                }
            }
            else if (net.cursor == kAtkRowResetMove && net.atkSubCount > 0u)
            {
                u16 subId = net.atkSubs[net.atkMoveIdx];
                if (attackEditorMoveDirtyCount(subId) == 0u)
                {
                    ui::menuSound(game::kSoundError);
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "Move already stock");
                    return;
                }
                if (net.atkConfirmResetMove == 0u)
                {
                    net.atkConfirmResetMove = 1u;
                    ui::menuSound(game::kSoundMove);
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "Press %s again to reset move",
                             confirmBtnLabel(net.ctrlType));
                    return;
                }
                net.atkConfirmResetMove = 0u;
                int n = attackEditorResetMove(subId);
                ui::menuSound(game::kSoundConfirm);
                snprintf(net.atkStatus, sizeof(net.atkStatus), "Restored %d edit(s) on move", n);
                refreshAttackEditorSelection(net);
            }
            else if (net.cursor == kAtkRowResetAll)
            {
                if (attackEditorDirtyCount() == 0u)
                {
                    ui::menuSound(game::kSoundError);
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "All moves already stock");
                    return;
                }
                if (net.atkConfirmReset == 0u)
                {
                    net.atkConfirmReset = 1u;
                    ui::menuSound(game::kSoundMove);
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "Press %s again to reset all",
                             confirmBtnLabel(net.ctrlType));
                    return;
                }
                net.atkConfirmReset = 0u;
                int n = attackEditorResetAll();
                ui::menuSound(game::kSoundConfirm);
                snprintf(net.atkStatus, sizeof(net.atkStatus), "Restored all %d edit(s)", n);
                refreshAttackEditorSelection(net);
            }
            else if (net.cursor == kAtkRowExportDiff)
            {
                attackEditorLogDiff(net.p1Name);
                int len = attackEditorFormatDiff(net.p1Name, net.diffBuf, sizeof(net.diffBuf));
                if (len > 0)
                {
                    ui::menuSound(game::kSoundConfirm);
                    if (startTextWrite(net, net.diffBuf, kSdOpMkdirAtk))
                    {
                        snprintf(net.atkStatus, sizeof(net.atkStatus), "Writing /Project+/tm/atk_diff.txt...");
                    }
                }
                else
                {
                    ui::menuSound(game::kSoundError);
                    snprintf(net.atkStatus, sizeof(net.atkStatus), "No edits to export");
                }
            }
        }

        void stepShareCodeModal(StudyToolsNet& net, const main::MenuPad& pad)
        {
            const game::InMatchPad& m = game::inMatchPad(pad.controllerType);
            bool up = (pad.held & game::kPadDUp) != 0u || pad.stickY > kStickThresh;
            bool down = (pad.held & game::kPadDDown) != 0u || pad.stickY < -kStickThresh;
            bool left = (pad.held & game::kPadDLeft) != 0u || pad.stickX < -kStickThresh;
            bool right = (pad.held & game::kPadDRight) != 0u || pad.stickX > kStickThresh;

            if (net.shareKeypadOpen != 0u)
            {
                if ((pad.pressed & m.start) != 0u)
                {
                    ui::menuSound(game::kSoundBack);
                    net.shareKeypadOpen = 0u;
                    net.shareConfirmClear = 0u;
                    return;
                }
                if ((pad.pressed & game::kPadB) != 0u)
                {
                    net.shareConfirmClear = 0u;
                    if (studyShareBackspace(net.shareInput))
                    {
                        ui::menuSound(game::kSoundMove);
                        refreshShareKeypadValidation(net);
                    }
                    else
                    {
                        ui::menuSound(game::kSoundBack);
                        net.shareKeypadOpen = 0u;
                    }
                    return;
                }
                int row = (net.shareKeyCursor < 32u) ? (net.shareKeyCursor / 8) : 4;
                int col = (net.shareKeyCursor < 32u) ? (net.shareKeyCursor % 8) : (net.shareKeyCursor - 32);
                if (up != down && stepRepeat(net.dirHeldY, net.repeatY, true, false) != 0)
                {
                    row = (row + (down ? 1 : 4)) % 5;
                    if (row == 4 && col > 2) col = 2;
                    net.shareKeyCursor = static_cast<u8>(row < 4 ? (row * 8 + col) : (32 + col));
                    if (net.shareConfirmClear != 0u)
                    {
                        net.shareConfirmClear = 0u;
                        refreshShareKeypadValidation(net);
                    }
                    ui::menuSound(game::kSoundMove);
                }
                else if (up == down)
                {
                    net.dirHeldY = 0u;
                    net.repeatY = 0u;
                }
                if (left != right && stepRepeat(net.dirHeldX, net.repeatX, true, false) != 0)
                {
                    int cols = (row == 4) ? 3 : 8;
                    col = (col + (right ? 1 : (cols - 1))) % cols;
                    net.shareKeyCursor = static_cast<u8>(row < 4 ? (row * 8 + col) : (32 + col));
                    if (net.shareConfirmClear != 0u)
                    {
                        net.shareConfirmClear = 0u;
                        refreshShareKeypadValidation(net);
                    }
                    ui::menuSound(game::kSoundMove);
                }
                else if (left == right)
                {
                    net.dirHeldX = 0u;
                    net.repeatX = 0u;
                }

                if ((pad.pressed & game::kPadA) != 0u)
                {
                    if (net.shareKeyCursor < kShareKeypadCharCount)
                    {
                        net.shareConfirmClear = 0u;
                        char ch = studyShareKeypadChar(net.shareKeyCursor);
                        if (studyShareAppendChar(net.shareInput, sizeof(net.shareInput), ch))
                        {
                            ui::menuSound(game::kSoundMove);
                            refreshShareKeypadValidation(net);
                        }
                        else
                        {
                            ui::menuSound(game::kSoundError);
                        }
                    }
                    else if (net.shareKeyCursor == kShareKeypadActionBack)
                    {
                        ui::menuSound(game::kSoundBack);
                        net.shareConfirmClear = 0u;
                        net.shareKeypadOpen = 0u;
                    }
                    else if (net.shareKeyCursor == kShareKeypadActionClear)
                    {
                        if (net.shareInput[0] == '\0')
                        {
                            ui::menuSound(game::kSoundError);
                            return;
                        }
                        if (net.shareConfirmClear == 0u)
                        {
                            net.shareConfirmClear = 1u;
                            ui::menuSound(game::kSoundMove);
                            snprintf(net.shareKeypadMsg, sizeof(net.shareKeypadMsg), "Press %s again to clear input",
                                     confirmBtnLabel(net.ctrlType));
                            net.shareKeypadColKind = 3u;
                            return;
                        }
                        net.shareConfirmClear = 0u;
                        net.shareInput[0] = '\0';
                        ui::menuSound(game::kSoundConfirm);
                        refreshShareKeypadValidation(net);
                    }
                    else if (net.shareKeyCursor == kShareKeypadActionApply)
                    {
                        net.shareConfirmClear = 0u;
                        storage::ShareCodeStats stats;
                        storage::ShareCodeResult ar = applyStudyShareCode(net, net.shareInput, stats);
                        if (ar == storage::kShareOk && stats.appliedMask != 0u)
                        {
                            int areas = 0;
                            for (int b = 0; b < 32; b++)
                            {
                                if ((stats.appliedMask & (1u << b)) != 0u) areas++;
                            }
                            snprintf(net.shareStatus, sizeof(net.shareStatus), "Applied %d sections via keypad", areas);
                            net.shareStatusKind = 1u;
                            net.shareKeypadOpen = 0u;
                            ui::menuSound(game::kSoundConfirm);
                            storage::notice(storage::kNoticeOk, "Applied Lab Share Code");
                        }
                        else
                        {
                            const char* why = (ar == storage::kShareOk) ? "No importable settings" : studyShareErrText(ar);
                            snprintf(net.shareStatus, sizeof(net.shareStatus), "Apply failed: %s", why);
                            snprintf(net.shareKeypadMsg, sizeof(net.shareKeypadMsg), "Apply failed: %s", why);
                            net.shareStatusKind = 2u;
                            net.shareKeypadColKind = 2u;
                            ui::menuSound(game::kSoundError);
                        }
                    }
                }
                return;
            }

            if ((pad.pressed & (m.start | game::kPadB)) != 0u)
            {
                ui::menuSound(game::kSoundBack);
                net.openModal = kStudyModalNone;
                modalAnimClose(net.anim);
                syncTelemetry(net);
                return;
            }
            if (up != down && stepRepeat(net.dirHeldY, net.repeatY, true, false) != 0)
            {
                int next = (static_cast<int>(net.cursor) + (down ? 1 : 3)) % 4;
                net.cursor = static_cast<u8>(next);
                ui::menuSound(game::kSoundMove);
            }
            else if (up == down)
            {
                net.dirHeldY = 0u;
                net.repeatY = 0u;
            }

            int hDir = 0;
            if (left != right && stepRepeat(net.dirHeldX, net.repeatX, true, false) != 0)
            {
                hDir = right ? 1 : -1;
            }
            else if (left == right)
            {
                net.dirHeldX = 0u;
                net.repeatX = 0u;
            }

            bool confirm = (pad.pressed & game::kPadA) != 0u;
            if (net.cursor == 0u && (hDir != 0 || confirm))
            {
                int d = confirm ? 1 : hDir;
                int next = static_cast<int>(net.shareScope) + d;
                if (confirm) next = (next + kStudyShareScopeCount) % kStudyShareScopeCount;
                if (next >= 0 && next < kStudyShareScopeCount && next != static_cast<int>(net.shareScope))
                {
                    net.shareScope = static_cast<u8>(next);
                    ui::menuSound(game::kSoundMove);
                    generateShareCode(net, false);
                }
                else
                {
                    triggerWallTap(net, d < 0 ? 1u : 2u);
                }
                return;
            }
            if (!confirm) return;

            if (net.cursor == 1u)
            {
                ui::menuSound(game::kSoundConfirm);
                generateShareCode(net, true);
            }
            else if (net.cursor == 2u)
            {
                if (net.sdOp != kSdOpNone)
                {
                    ui::menuSound(game::kSoundError);
                    return;
                }
                int fsz = storage::fileSize("share_import.txt");
                if (fsz <= 0 || fsz > 2048)
                {
                    ui::menuSound(game::kSoundError);
                    snprintf(net.shareStatus, sizeof(net.shareStatus),
                             fsz <= 0 ? "Missing /Project+/tm/share_import.txt" : "share_import.txt too large");
                    net.shareStatusKind = 2u;
                    return;
                }
                u8* buf = storage::allocReadBuffer(static_cast<u32>(fsz));
                if (buf == NULL || !net.sdJob.read("share_import.txt", buf, static_cast<u32>(fsz)))
                {
                    if (buf != NULL) storage::freeReadBuffer(buf, storage::kMissing, 0);
                    ui::menuSound(game::kSoundError);
                    snprintf(net.shareStatus, sizeof(net.shareStatus), "Could not read share_import.txt");
                    net.shareStatusKind = 2u;
                    return;
                }
                net.sdBuf = buf;
                net.sdBytes = static_cast<u32>(fsz);
                net.sdOp = kSdOpReadShare;
                snprintf(net.shareStatus, sizeof(net.shareStatus), "Reading share_import.txt...");
                net.shareStatusKind = 0u;
                ui::menuSound(game::kSoundConfirm);
            }
            else if (net.cursor == 3u)
            {
                net.shareKeypadOpen = 1u;
                net.shareKeyCursor = 0u;
                net.shareConfirmClear = 0u;
                refreshShareKeypadValidation(net);
                ui::menuSound(game::kSoundConfirm);
            }
        }

        // ---- Grounded Brawl/P+ Takeover Modal Renderers ---------------------
        // Aligned strictly to Lab Menu bounds (36..604, 26..432) so y=432..456 stays clear
        // for storage::notice() and zero outer frame border peeks around the modal.
        static const ModalFrame kStudyFrame = {
            kLabLeft, kLabRight, kLabTop, kLabBottom, kLabHeaderBottom, 0.0f, kLabFooterTop, 336.0f,
            kLabModalBackdropHeavy
        };

        void drawKvRow(float lx43, float rx43, float y, const char* label, const char* val, gfx::Rgba valCol,
                       float pa)
        {
            float scL = scaleForCap(kTypeMeta);
            float scV = scaleForCap(kTypeBody);
            drawFitText(cx(lx43), textYForCap(y + 1.0f, scL), label, scaleAlpha(kLabMutedText, pa), scL, w(96.0f));
            float vw = gfx::textWidth(val, scV);
            float maxVw = w(rx43 - lx43 - 100.0f);
            float drawW = vw > maxVw ? maxVw : vw;
            drawFitText(cx(rx43) - drawW, textYForCap(y, scV), val, scaleAlpha(valCol, pa), scV, maxVw);
        }

        void formatMoveCtrlVal(const StudyToolsNet& net, int row, const char* vicName, char* out, int cap)
        {
            static const char* const kPosNames[3] = {"Current Spot", "Stage Center", "Stage Edge"};
            if (row == 0)
            {
                if (net.combatSubCount > 0u)
                {
                    u16 sid = net.combatSubs[net.moveIdx];
                    const char* nm = studyFriendlyMoveName(moveSubactionName(net.p1FtKind, sid));
                    snprintf(out, cap, "%s (%u/%u)", nm, static_cast<unsigned>(net.moveIdx + 1u),
                             static_cast<unsigned>(net.combatSubCount));
                }
                else
                {
                    snprintf(out, cap, "Unavailable");
                }
            }
            else if (row == 1)
            {
                if (net.profileValid && net.profile.hitboxCount > 0u)
                {
                    const MoveHitboxInfo& hb = net.profile.hitboxes[net.hbIdx];
                    snprintf(out, cap, "ID %u (%d%%, %d deg)", static_cast<unsigned>(hb.id),
                             static_cast<int>(hb.damage), static_cast<int>(hb.angle));
                }
                else
                {
                    snprintf(out, cap, "No Hitbox");
                }
            }
            else if (row == 2)
            {
                snprintf(out, cap, "%s", kPosNames[net.posPreset < 3u ? net.posPreset : 0u]);
            }
            else if (row == 3)
            {
                snprintf(out, cap, "%s%s", vicName != NULL ? vicName : "Fox",
                         (net.hasLiveCpu != 0u && net.liveDefValid != 0u && net.refVictimIdx == 0u) ? " (Live)"
                                                                                                    : " (Ref)");
            }
            else
            {
                if (net.staleHits == 0u)
                {
                    snprintf(out, cap, "Fresh (1.00x)");
                }
                else
                {
                    int pct = f2i(kbStaleConsecutiveMult(static_cast<int>(net.staleHits)) * 100.0f + 0.5f);
                    snprintf(out, cap, "%ux Stale (%d%%)", static_cast<unsigned>(net.staleHits), pct);
                }
            }
        }

        void drawMoveKbModal(StudyToolsNet& net, float dy, float alpha)
        {
            const float pa = alpha >= 0.99f ? 1.0f : (0.25f + 0.75f * alpha);
            drawModalFrame(kStudyFrame, "Move & Kill % Lab", dy, alpha);
            const u8 cb = ui::activeColorblindMode();

            const char* vicName = NULL;
            buildStudyDefender(net, vicName);

            // Top 5 interactive control rows (y 71..189, 22px rows + 2px gaps).
            static const char* const kCtrlLabels[5] = {"Move", "Hitbox", "Position", "Defender", "Staling"};
            const float rowL = 52.0f;
            const float rowR = 588.0f;
            const float pillL = 294.0f;
            const float rowH = 22.0f;
            const float rowPitch = 24.0f;
            const float topY = 71.0f + dy;
            const float dataTop = 197.0f + dy;

            // Pass 1: all row bars, pills, arrows, and section dividers (zero interleaved text).
            setBarAlpha(pa);
            float selY = modalAnimCursor(net.anim, topY + i2f(net.cursor) * rowPitch);
            for (int i = 0; i < 5; i++)
            {
                float ry = topY + i2f(i) * rowPitch;
                drawSlantBar(rowL, rowR, ry, rowH, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
            }
            drawGoldBar(rowL, rowR, selY, rowH, 7.5f, false, 0.0f);
            for (int i = 0; i < 5; i++)
            {
                float ry = topY + i2f(i) * rowPitch;
                bool sel = (i == static_cast<int>(net.cursor));
                drawValuePill(pillL, rowR, ry, rowH, false, true, sel);
                if (sel)
                {
                    float lShift = (net.wallTicks > 0u && net.wallDir == 1u) ? -2.0f : 0.0f;
                    float rShift = (net.wallTicks > 0u && net.wallDir == 2u) ? 2.0f : 0.0f;
                    drawValueArrowsEx(pillL, rowR, ry, rowH, scaleAlpha(kLabGoldInk, pa),
                                      scaleAlpha(kLabGoldInk, pa), lShift, rShift);
                }
            }
            setBarAlpha(1.0f);

            // 2px horizontal section rule + 2px vertical column divider (zero nested boxes).
            gfx::fillRect(cx(52.0f), snapPx(dataTop), w(536.0f), kFibHair, scaleAlpha(kLabDivider, pa));
            gfx::fillRect(snapPx(cx(320.0f) - 1.0f), snapPx(dataTop + 8.0f), 2.0f, 178.0f, scaleAlpha(kLabDivider, pa));

            // Pass 2: header matchup tag + top control labels/values + 2-column frame data & Kill %.
            char valBuf[48];
            snprintf(valBuf, sizeof(valBuf), "%s vs %s", net.p1Name, vicName != NULL ? vicName : "CPU");
            float hdrSc = scaleForCap(kTypeMeta);
            float hdrW = gfx::textWidth(valBuf, hdrSc);
            float hdrMaxW = w(218.0f);
            float drawHdrW = hdrW > hdrMaxW ? hdrMaxW : hdrW;
            drawFitText(cx(588.0f) - drawHdrW, textYForCap(41.5f + dy, hdrSc), valBuf, scaleAlpha(kLabDescText, pa),
                        hdrSc, hdrMaxW);

            float bodySc = scaleForCap(kTypeBody);
            for (int i = 0; i < 5; i++)
            {
                float ry = topY + i2f(i) * rowPitch;
                bool sel = (i == static_cast<int>(net.cursor));
                float ty = textYForCap(ry + (rowH - kTypeBody) * 0.5f, bodySc);
                gfx::Rgba ink = scaleAlpha(sel ? kLabGoldInk : kText, pa);
                drawFitText(cx(rowL + 28.0f), ty, kCtrlLabels[i], ink, bodySc, w(200.0f));
                formatMoveCtrlVal(net, i, vicName, valBuf, sizeof(valBuf));
                drawFitText(cx((pillL + rowR) * 0.5f), ty, valBuf, ink, bodySc, w(rowR - pillL - 36.0f), true);
            }

            // Section headings at 11.5f (1.28x over 9.0f labels) with 27px heading->row0 separation vs 23px row pitch.
            float hSc = scaleForCap(kRailCap);
            drawFitText(cx(54.0f), textYForCap(dataTop + 10.0f, hSc), "MOVE FRAME DATA", scaleAlpha(kLabAccent, pa),
                        hSc, w(246.0f));
            drawFitText(cx(334.0f), textYForCap(dataTop + 10.0f, hSc), "KILL % & CC CUTOFF",
                        scaleAlpha(kLabFocusGold, pa), hSc, w(246.0f));

            const float kvTop = dataTop + 37.0f;
            const float kvStep = 23.0f;
            if (net.profileValid)
            {
                const MoveProfile& p = net.profile;
                if (p.startupFrame > 0u) snprintf(valBuf, sizeof(valBuf), "%uf", static_cast<unsigned>(p.startupFrame));
                else snprintf(valBuf, sizeof(valBuf), "None");
                drawKvRow(54.0f, 306.0f, kvTop + 0.0f * kvStep, "Startup", valBuf, kText, pa);

                studyFormatActiveSpans(p, valBuf, sizeof(valBuf));
                drawKvRow(54.0f, 306.0f, kvTop + 1.0f * kvStep, "Active", valBuf, kText, pa);

                if (p.iasaFrame > 0u)
                {
                    snprintf(valBuf, sizeof(valBuf), "%uf IASA (%uf)", static_cast<unsigned>(p.iasaFrame),
                             static_cast<unsigned>(p.totalFrames));
                }
                else
                {
                    snprintf(valBuf, sizeof(valBuf), "%uf (%uf total)", static_cast<unsigned>(p.faf),
                             static_cast<unsigned>(p.totalFrames));
                }
                drawKvRow(54.0f, 306.0f, kvTop + 2.0f * kvStep, "FAF & Total", valBuf, kText, pa);

                if (p.rawLandingLag > 0u)
                {
                    char ac[20];
                    studyFormatAutoCancel(p, ac, sizeof(ac));
                    snprintf(valBuf, sizeof(valBuf), "%uf (LC %uf) AC %s", static_cast<unsigned>(p.rawLandingLag),
                             static_cast<unsigned>(p.lCancelLandingLag), ac);
                }
                else
                {
                    snprintf(valBuf, sizeof(valBuf), "%uf", static_cast<unsigned>(p.shieldStunFrames));
                }
                drawKvRow(54.0f, 306.0f, kvTop + 3.0f * kvStep, p.rawLandingLag > 0u ? "Land & AC" : "Shieldstun",
                          valBuf, kText, pa);

                int adv = (p.rawLandingLag > 0u) ? static_cast<int>(p.aerialShieldAdv) : static_cast<int>(p.groundedShieldAdv);
                gfx::Rgba advCol = kText;
                if (p.shieldStunFrames > 0u)
                {
                    snprintf(valBuf, sizeof(valBuf), "%+df", adv);
                    advCol = adv >= 0 ? ui::gradeColor(ui::kGradeGood, cb)
                                      : (adv >= -4 ? ui::gradeColor(ui::kGradeOkay, cb) : ui::gradeColor(ui::kGradeBad, cb));
                }
                else
                {
                    snprintf(valBuf, sizeof(valBuf), "--");
                }
                drawKvRow(54.0f, 306.0f, kvTop + 4.0f * kvStep, "On Shield", valBuf, advCol, pa);

                studyFormatBodyArmor(p, valBuf, sizeof(valBuf));
                drawKvRow(54.0f, 306.0f, kvTop + 5.0f * kvStep, "Body & Armor", valBuf, kText, pa);
            }
            else
            {
                drawKvRow(54.0f, 306.0f, kvTop, "Status", "No move data", kLabMutedText, pa);
            }

            if (net.kbSolved)
            {
                studyFormatPct(net.killRes.noDiPct, net.killRes.killsNoDi, net.killRes.noDiZone, valBuf, sizeof(valBuf));
                drawKvRow(334.0f, 588.0f, kvTop + 0.0f * kvStep, "Kill (No DI)", valBuf, kText, pa);

                studyFormatPct(net.killRes.optimalSurvivalDiPct, net.killRes.killsOptimalSurvival,
                               net.killRes.optimalSurvivalZone, valBuf, sizeof(valBuf));
                drawKvRow(334.0f, 588.0f, kvTop + 1.0f * kvStep, "Survival DI", valBuf,
                          ui::gradeColor(ui::kGradeGood, cb), pa);

                studyFormatPct(net.killRes.worstComboDiPct, net.killRes.killsWorstCombo, net.killRes.worstComboZone,
                               valBuf, sizeof(valBuf));
                drawKvRow(334.0f, 588.0f, kvTop + 2.0f * kvStep, "Combo DI", valBuf,
                          ui::gradeColor(ui::kGradeBad, cb), pa);

                studyFormatCutoff(net.cutRes.ccTumblePct, net.cutRes.hasCcTumble, valBuf, sizeof(valBuf));
                drawKvRow(334.0f, 588.0f, kvTop + 3.0f * kvStep, "CC Tumble", valBuf, kLabFocusGold, pa);

                studyFormatCutoff(net.cutRes.floorhugTumblePct, net.cutRes.hasFloorhugTumble, valBuf, sizeof(valBuf));
                drawKvRow(334.0f, 588.0f, kvTop + 4.0f * kvStep, "Floorhug", valBuf, kText, pa);

                studyFormatCutoff(net.cutRes.asdiDownBreakPct, net.cutRes.hasAsdiDownBreak, valBuf, sizeof(valBuf));
                drawKvRow(334.0f, 588.0f, kvTop + 5.0f * kvStep, "ASDI Down", valBuf, kText, pa);
            }
            else
            {
                drawKvRow(334.0f, 588.0f, kvTop, "Kill %", "Select hitbox", kLabMutedText, pa);
            }

            // Context-aware 4-controller glossy footer centered inside y=395..429 (cy=412).
            const char* cBtn = confirmBtnLabel(net.ctrlType);
            const char* bBtn = backBtnLabel(net.ctrlType);
            if (net.cursor == 0u)
            {
                const FooterBadgeItem fItems[4] = {
                    {"D-Pad", "Adjust", kBtnLight, kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {fastRepeatBadgeLabel(net.ctrlType), "+/-10", kBtnLight, kBadgeTightGap | kBadgeWidePad,
                     scaleAlpha(kLabMutedText, pa)},
                    {cBtn, "Cycle", kBtnA, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {bBtn, "Back", kBtnB, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)}
                };
                drawFooterBadges(cx(52.0f), 412.0f + dy, 16.0f, fItems, 4);
            }
            else
            {
                const FooterBadgeItem fItems[3] = {
                    {"D-Pad", "Adjust", kBtnLight, kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {cBtn, "Cycle", kBtnA, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {bBtn, "Back", kBtnB, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)}
                };
                drawFooterBadges(cx(52.0f), 412.0f + dy, 16.0f, fItems, 3);
            }
        }

        void drawAttackEditorModal(StudyToolsNet& net, float dy, float alpha)
        {
            const float pa = alpha >= 0.99f ? 1.0f : (0.25f + 0.75f * alpha);
            drawModalFrame(kStudyFrame, "Attack Stat Editor", dy, alpha);
            const u8 cb = ui::activeColorblindMode();
            const bool wii = (net.ctrlType == gfPadType::WIIMOTE);
            const u16 dirty = attackEditorDirtyCount();

            // Left column: 10 visible scrollable rows (x 52..352, y 76..372, exact 296px height).
            // Center gutter: aligned 296px scrollbar (x 358..366) + matching 296px divider (x 374).
            // Right column: live Kill % & CC Cutoff preview + status line (x 386..588).
            const float rowL = 52.0f;
            const float rowR = 352.0f;
            const float pillL = 194.0f;
            const float rowH = 26.0f;
            const float rowPitch = 30.0f;
            const float topY = 76.0f + dy;
            const float listH = i2f(kAtkVisibleRows) * rowPitch - (rowPitch - rowH); // 296px

            // Pass 1: all row bars, focus bar, pills, arrows, scrollbar, and dividers.
            setBarAlpha(pa);
            float selY = modalAnimCursor(net.anim, topY + i2f(static_cast<int>(net.cursor) - static_cast<int>(net.scroll)) * rowPitch);
            for (int v = 0; v < kAtkVisibleRows; v++)
            {
                int rIdx = static_cast<int>(net.scroll) + v;
                if (rIdx >= kAtkRowCount) break;
                float ry = topY + i2f(v) * rowPitch;
                drawSlantBar(rowL, rowR, ry, rowH, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
            }
            if (net.cursor >= net.scroll && net.cursor < net.scroll + kAtkVisibleRows)
            {
                bool focusHasPill = (net.cursor <= kAtkRowFrontOnly)
                                    || (net.cursor == kAtkRowResetAll)
                                    || (net.cursor == kAtkRowResetMove && net.atkConfirmResetMove != 0u);
                drawGoldBar(rowL, rowR, selY, rowH, 8.0f, false, focusHasPill ? 0.0f : (rowR - 8.0f));
            }
            for (int v = 0; v < kAtkVisibleRows; v++)
            {
                int rIdx = static_cast<int>(net.scroll) + v;
                if (rIdx >= kAtkRowCount) break;
                float ry = topY + i2f(v) * rowPitch;
                bool sel = (rIdx == static_cast<int>(net.cursor));
                bool hasPill = (rIdx <= kAtkRowFrontOnly)
                               || (rIdx == kAtkRowResetAll)
                               || (rIdx == kAtkRowResetMove && net.atkConfirmResetMove != 0u);
                if (hasPill)
                {
                    bool rowOn = true;
                    if (rIdx == kAtkRowFrontOnly && net.atkHasHitbox && net.atkStats.isSpecial == 0u)
                    {
                        rowOn = false;
                    }
                    bool isDirtyReset = (rIdx == kAtkRowResetAll && dirty > 0u)
                                        || (rIdx == kAtkRowResetMove && net.atkConfirmResetMove != 0u);
                    drawValuePill(pillL, rowR, ry, rowH, false, rowOn || isDirtyReset, sel);
                    if (sel && rIdx <= kAtkRowFrontOnly && rowOn)
                    {
                        float lShift = (net.wallTicks > 0u && net.wallDir == 1u) ? -2.0f : 0.0f;
                        float rShift = (net.wallTicks > 0u && net.wallDir == 2u) ? 2.0f : 0.0f;
                        drawValueArrowsEx(pillL, rowR, ry, rowH, scaleAlpha(kLabGoldInk, pa),
                                          scaleAlpha(kLabGoldInk, pa), lShift, rShift);
                    }
                }
            }
            setBarAlpha(1.0f);
            drawScrollBarFloat(358.0f, topY, listH, kAtkRowCount, modalAnimScroll(net.anim, i2f(net.scroll)),
                               kAtkVisibleRows, scaleAlpha(kScrollTrack, pa), scaleAlpha(kLabTealTop, pa),
                               scaleAlpha(kLabTealBot, pa));
            gfx::fillRect(snapPx(cx(374.0f)), snapPx(topY), 2.0f, listH, scaleAlpha(kLabDivider, pa));
            gfx::fillRect(cx(386.0f), snapPx(334.0f + dy), w(202.0f), kFibHair, scaleAlpha(kLabDivider, pa));

            // Pass 2: header right tag + left column row labels/values + right column Kill % + footer.
            char valBuf[48];
            if (dirty > 0u) snprintf(valBuf, sizeof(valBuf), "%s - %u Edited", net.p1Name, static_cast<unsigned>(dirty));
            else snprintf(valBuf, sizeof(valBuf), "%s - Stock", net.p1Name);
            float hdrSc = scaleForCap(kTypeMeta);
            float hdrW = gfx::textWidth(valBuf, hdrSc);
            float hdrMaxW = w(222.0f);
            drawFitText(cx(588.0f) - (hdrW > hdrMaxW ? hdrMaxW : hdrW), textYForCap(41.5f + dy, hdrSc), valBuf,
                        scaleAlpha(dirty > 0u ? kLabFocusGold : kLabDescText, pa), hdrSc, hdrMaxW);

            float bodySc = scaleForCap(kTypeBody);
            for (int v = 0; v < kAtkVisibleRows; v++)
            {
                int rIdx = static_cast<int>(net.scroll) + v;
                if (rIdx >= kAtkRowCount) break;
                float ry = topY + i2f(v) * rowPitch;
                bool sel = (rIdx == static_cast<int>(net.cursor));
                float ty = textYForCap(ry + (rowH - kTypeBody) * 0.5f, bodySc);
                bool hasPill = (rIdx <= kAtkRowFrontOnly)
                               || (rIdx == kAtkRowResetAll)
                               || (rIdx == kAtkRowResetMove && net.atkConfirmResetMove != 0u);
                drawFitText(cx(rowL + 28.0f), ty, studyAtkRowLabel(rIdx), scaleAlpha(sel ? kLabGoldInk : kText, pa),
                            bodySc, w(hasPill ? 108.0f : 236.0f));

                if (rIdx == kAtkRowMove)
                {
                    if (net.atkSubCount > 0u)
                    {
                        const char* nm = studyFriendlyMoveName(attackEditorSubactionName(net.atkSubs[net.atkMoveIdx]));
                        snprintf(valBuf, sizeof(valBuf), "%s", nm);
                    }
                    else snprintf(valBuf, sizeof(valBuf), "None");
                }
                else if (rIdx == kAtkRowHitbox)
                {
                    if (net.atkRefCount > 0)
                    {
                        snprintf(valBuf, sizeof(valBuf), "ID %u (%u/%d)",
                                 static_cast<unsigned>(net.atkRefs[net.atkHbIdx].id),
                                 static_cast<unsigned>(net.atkHbIdx + 1u), net.atkRefCount);
                    }
                    else snprintf(valBuf, sizeof(valBuf), "None");
                }
                else
                {
                    studyAtkFormatValue(rIdx, net.atkStats, net.atkHasHitbox, net.atkConfirmResetMove != 0u,
                                        net.atkConfirmReset != 0u, wii, dirty, valBuf, sizeof(valBuf));
                }
                if (valBuf[0] != '\0')
                {
                    gfx::Rgba vc = sel ? kLabGoldInk : kText;
                    if (!sel && studyAtkRowIsEditable(rIdx) && net.atkHasHitbox
                        && attackEditorFieldDirty(net.atkRefs[net.atkHbIdx], studyAtkRowToField(rIdx)))
                    {
                        vc = kLabFocusGold;
                    }
                    else if ((rIdx == kAtkRowResetAll && net.atkConfirmReset != 0u)
                             || (rIdx == kAtkRowResetMove && net.atkConfirmResetMove != 0u))
                    {
                        vc = sel ? kLabConfirmInkOnGold : kLabErrorText;
                    }
                    drawFitText(cx((pillL + rowR) * 0.5f), ty, valBuf, scaleAlpha(vc, pa), bodySc,
                                w(rowR - pillL - 30.0f), true);
                }
            }

            const char* vicName = NULL;
            buildStudyDefender(net, vicName);
            float hSc = scaleForCap(kRailCap);
            drawFitText(cx(386.0f), textYForCap(76.0f + dy, hSc), "LIVE KILL % PREVIEW",
                        scaleAlpha(kLabFocusGold, pa), hSc, w(202.0f));
            snprintf(valBuf, sizeof(valBuf), "vs %s (Current Stage)", vicName != NULL ? vicName : "Fox");
            float mSc = scaleForCap(kTypeMeta);
            drawFitText(cx(386.0f), textYForCap(95.0f + dy, mSc), valBuf, scaleAlpha(kLabMutedText, pa), mSc, w(202.0f));

            const float rTop = 122.0f + dy;
            const float rStep = 25.0f;
            if (net.atkKbSolved && net.atkHasHitbox)
            {
                studyFormatPct(net.atkKillRes.noDiPct, net.atkKillRes.killsNoDi, net.atkKillRes.noDiZone, valBuf, sizeof(valBuf));
                drawKvRow(386.0f, 588.0f, rTop + 0.0f * rStep, "No DI", valBuf, kText, pa);

                studyFormatPct(net.atkKillRes.optimalSurvivalDiPct, net.atkKillRes.killsOptimalSurvival,
                               net.atkKillRes.optimalSurvivalZone, valBuf, sizeof(valBuf));
                drawKvRow(386.0f, 588.0f, rTop + 1.0f * rStep, "Survival DI", valBuf,
                          ui::gradeColor(ui::kGradeGood, cb), pa);

                studyFormatPct(net.atkKillRes.worstComboDiPct, net.atkKillRes.killsWorstCombo,
                               net.atkKillRes.worstComboZone, valBuf, sizeof(valBuf));
                drawKvRow(386.0f, 588.0f, rTop + 2.0f * rStep, "Combo DI", valBuf,
                          ui::gradeColor(ui::kGradeBad, cb), pa);

                studyFormatCutoff(net.atkCutRes.ccTumblePct, net.atkCutRes.hasCcTumble, valBuf, sizeof(valBuf));
                drawKvRow(386.0f, 588.0f, rTop + 3.0f * rStep, "CC Tumble", valBuf, kLabFocusGold, pa);

                studyFormatCutoff(net.atkCutRes.floorhugTumblePct, net.atkCutRes.hasFloorhugTumble, valBuf, sizeof(valBuf));
                drawKvRow(386.0f, 588.0f, rTop + 4.0f * rStep, "Floorhug", valBuf, kText, pa);

                studyFormatCutoff(net.atkCutRes.asdiDownBreakPct, net.atkCutRes.hasAsdiDownBreak, valBuf, sizeof(valBuf));
                drawKvRow(386.0f, 588.0f, rTop + 5.0f * rStep, "ASDI Down", valBuf, kText, pa);

                snprintf(valBuf, sizeof(valBuf), "%uf", static_cast<unsigned>(moveComputeShieldStun(net.atkStats.damage)));
                drawKvRow(386.0f, 588.0f, rTop + 6.0f * rStep, "Shieldstun", valBuf, kText, pa);

                snprintf(valBuf, sizeof(valBuf), "%s", net.atkStats.isSpecial != 0u ? "Special" : "Standard");
                drawKvRow(386.0f, 588.0f, rTop + 7.0f * rStep, "Hitbox Kind", valBuf, kLabMutedText, pa);
            }
            if (net.atkStatus[0] != '\0')
            {
                drawFitText(cx(386.0f), textYForCap(348.0f + dy, mSc), net.atkStatus, scaleAlpha(kLabAccent, pa),
                            mSc, w(202.0f));
            }
            else
            {
                drawFitText(cx(386.0f), textYForCap(348.0f + dy, mSc), "Auto-restores on swap & exit",
                            scaleAlpha(kLabMutedText, pa), mSc, w(202.0f));
            }

            // Truthful context-aware 4-controller footer (zero lying A Confirm on numeric rows).
            const char* cBtn = confirmBtnLabel(net.ctrlType);
            const char* bBtn = backBtnLabel(net.ctrlType);
            const char* fastLbl = fastRepeatBadgeLabel(net.ctrlType);
            if (net.cursor == kAtkRowMove)
            {
                const FooterBadgeItem fItems[4] = {
                    {"D-Pad", "Adjust", kBtnLight, kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {fastLbl, "+/-10", kBtnLight, kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {cBtn, "Cycle", kBtnA, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {bBtn, "Back", kBtnB, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)}
                };
                drawFooterBadges(cx(52.0f), 412.0f + dy, 16.0f, fItems, 4);
            }
            else if (studyAtkRowIsNumeric(net.cursor))
            {
                const FooterBadgeItem fItems[3] = {
                    {"D-Pad", "Edit", kBtnLight, kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {fastLbl, "Fast Step", kBtnLight, kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {bBtn, "Back", kBtnB, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)}
                };
                drawFooterBadges(cx(52.0f), 412.0f + dy, 16.0f, fItems, 3);
            }
            else if (studyAtkRowIsToggle(net.cursor))
            {
                const FooterBadgeItem fItems[3] = {
                    {"D-Pad", "Edit", kBtnLight, kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {cBtn, "Toggle", kBtnA, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {bBtn, "Back", kBtnB, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)}
                };
                drawFooterBadges(cx(52.0f), 412.0f + dy, 16.0f, fItems, 3);
            }
            else
            {
                const FooterBadgeItem fItems[3] = {
                    {"D-Pad", "Navigate", kBtnLight, kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {cBtn, net.cursor == kAtkRowHitbox ? "Cycle" : "Select", kBtnA,
                     kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {bBtn, "Back", kBtnB, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)}
                };
                drawFooterBadges(cx(52.0f), 412.0f + dy, 16.0f, fItems, 3);
            }
        }

        void drawShareCodeModal(StudyToolsNet& net, float dy, float alpha)
        {
            const float pa = alpha >= 0.99f ? 1.0f : (0.25f + 0.75f * alpha);
            drawModalFrame(kStudyFrame, "Lab Share Code", dy, alpha);
            const u8 cb = ui::activeColorblindMode();
            const char* cBtn = confirmBtnLabel(net.ctrlType);
            const char* bBtn = backBtnLabel(net.ctrlType);

            if (net.shareKeypadOpen != 0u)
            {
                // Real-Wii 4x8 Keypad + non-squeezed tail window + cached validation/error line.
                const float gL = 56.0f;
                const float cellW = 62.5f;
                const float cellGapX = 4.0f;
                const float cellH = 36.0f;
                const float cellGapY = 6.0f;
                const float gTop = 152.0f + dy;
                const float actY = gTop + 4.0f * (cellH + cellGapY) + 6.0f;
                const float actW = 169.0f;

                // Pass 1: input bar + 4x8 character grid + 3 action buttons (zero interleaved text).
                setBarAlpha(pa);
                drawSlantBar(56.0f, 584.0f, 92.0f + dy, 30.0f, false, kLabRowSlateTop, kLabRowSlateBot,
                             kLabRowSlateEdge);
                for (int r = 0; r < 4; r++)
                {
                    for (int c = 0; c < 8; c++)
                    {
                        int idx = r * 8 + c;
                        float x0 = gL + i2f(c) * (cellW + cellGapX);
                        float y0 = gTop + i2f(r) * (cellH + cellGapY);
                        bool sel = (idx == static_cast<int>(net.shareKeyCursor));
                        if (sel) drawSlantBar(x0, x0 + cellW, y0, cellH, false, kLabGoldTop, kLabGoldBot, kLabGoldEdge);
                        else drawSlantBar(x0, x0 + cellW, y0, cellH, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
                    }
                }
                for (int a = 0; a < 3; a++)
                {
                    int idx = 32 + a;
                    float x0 = gL + i2f(a) * (actW + 10.5f);
                    bool sel = (idx == static_cast<int>(net.shareKeyCursor));
                    if (sel) drawGoldBar(x0, x0 + actW, actY, 30.0f, 7.0f, false, 0.0f);
                    else drawSlantBar(x0, x0 + actW, actY, 30.0f, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
                }
                setBarAlpha(1.0f);

                // Pass 2: heading + tail input window + cached status + keypad glyphs + footer.
                float hSc = scaleForCap(kRailCap);
                float bodySc = scaleForCap(kTypeBody);
                float metaSc = scaleForCap(kTypeMeta);
                drawFitText(cx(56.0f), textYForCap(72.0f + dy, hSc), "ENTER SHARE CODE", scaleAlpha(kLabAccent, pa),
                            hSc, w(360.0f));

                char tailBuf[48];
                if (net.shareInput[0] != '\0')
                {
                    studyFormatTailWindow(net.shareInput, 40, tailBuf, sizeof(tailBuf));
                    drawFitText(cx(72.0f), textYForCap(101.0f + dy, bodySc), tailBuf, scaleAlpha(kText, pa), bodySc,
                                w(496.0f));
                }
                else
                {
                    drawFitText(cx(72.0f), textYForCap(101.0f + dy, bodySc), "Select characters below...",
                                scaleAlpha(kLabMutedText, pa), bodySc, w(496.0f));
                }

                gfx::Rgba valCol = kLabDescText;
                if (net.shareKeypadColKind == 1u) valCol = ui::gradeColor(ui::kGradeGood, cb);
                else if (net.shareKeypadColKind == 2u) valCol = ui::gradeColor(ui::kGradeBad, cb);
                else if (net.shareKeypadColKind == 3u) valCol = ui::gradeColor(ui::kGradeOkay, cb);
                drawFitText(cx(56.0f), textYForCap(129.0f + dy, metaSc), net.shareKeypadMsg, scaleAlpha(valCol, pa),
                            metaSc, w(528.0f));

                for (int r = 0; r < 4; r++)
                {
                    for (int c = 0; c < 8; c++)
                    {
                        int idx = r * 8 + c;
                        float x0 = gL + i2f(c) * (cellW + cellGapX);
                        float y0 = gTop + i2f(r) * (cellH + cellGapY);
                        bool sel = (idx == static_cast<int>(net.shareKeyCursor));
                        char ch[2] = {studyShareKeypadChar(idx), '\0'};
                        drawFitText(cx(x0 + cellW * 0.5f), textYForCap(y0 + (cellH - kTypeBody) * 0.5f, bodySc), ch,
                                    scaleAlpha(sel ? kLabGoldInk : kText, pa), bodySc, w(cellW - 8.0f), true);
                    }
                }
                const char* actLbl[3] = {
                    "Back",
                    net.shareConfirmClear != 0u ? "Confirm Clear" : "Clear",
                    "Apply Code"
                };
                for (int a = 0; a < 3; a++)
                {
                    int idx = 32 + a;
                    float x0 = gL + i2f(a) * (actW + 10.5f);
                    bool sel = (idx == static_cast<int>(net.shareKeyCursor));
                    gfx::Rgba lc = sel ? kLabGoldInk : kText;
                    if (a == 1 && net.shareConfirmClear != 0u)
                    {
                        lc = sel ? kLabConfirmInkOnGold : kLabErrorText;
                    }
                    drawFitText(cx(x0 + actW * 0.5f), textYForCap(actY + (30.0f - kTypeBody) * 0.5f, bodySc),
                                actLbl[a], scaleAlpha(lc, pa), bodySc, w(actW - 24.0f), true);
                }

                // Context-aware zero-slash keypad footer.
                const char* aVerb = (net.shareKeyCursor < kShareKeypadCharCount) ? "Type" : "Select";
                const char* bVerb = (net.shareInput[0] != '\0') ? "Delete" : "Back";
                const FooterBadgeItem fItems[3] = {
                    {"D-Pad", "Key", kBtnLight, kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {cBtn, aVerb, kBtnA, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                    {bBtn, bVerb, kBtnB, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)}
                };
                drawFooterBadges(cx(56.0f), 412.0f + dy, 16.0f, fItems, 3);
                return;
            }

            // Main Share Code view: 4 crisp rows + centered wrapped share code display.
            static const char* const kRowLabels[4] = {
                "Code Scope",
                "Generate & Save to SD",
                "Load Code from SD",
                "Enter Code (Keypad)"
            };
            const char* rowVals[4] = {
                studyShareScopeName(net.shareScope),
                "share_code.txt",
                "share_import.txt",
                "Open Keypad"
            };
            const float rowL = 52.0f;
            const float rowR = 588.0f;
            const float pillL = 336.0f;
            const float rowH = 25.0f;
            const float rowPitch = 29.0f;
            const float topY = 73.0f + dy;

            // Pass 1: all rows, focus bar, pills, arrows, and divider.
            setBarAlpha(pa);
            float selY = modalAnimCursor(net.anim, topY + i2f(net.cursor) * rowPitch);
            for (int i = 0; i < 4; i++)
            {
                drawSlantBar(rowL, rowR, topY + i2f(i) * rowPitch, rowH, false, kLabRowSlateTop, kLabRowSlateBot,
                             kLabRowSlateEdge);
            }
            drawGoldBar(rowL, rowR, selY, rowH, 8.0f, false, 0.0f);
            for (int i = 0; i < 4; i++)
            {
                bool sel = (i == static_cast<int>(net.cursor));
                drawValuePill(pillL, rowR, topY + i2f(i) * rowPitch, rowH, false, true, sel);
                if (sel && i == 0)
                {
                    float lShift = (net.wallTicks > 0u && net.wallDir == 1u) ? -2.0f : 0.0f;
                    float rShift = (net.wallTicks > 0u && net.wallDir == 2u) ? 2.0f : 0.0f;
                    drawValueArrowsEx(pillL, rowR, topY, rowH, scaleAlpha(kLabGoldInk, pa),
                                      scaleAlpha(kLabGoldInk, pa), lShift, rShift);
                }
            }
            setBarAlpha(1.0f);

            gfx::fillRect(cx(52.0f), snapPx(194.0f + dy), w(536.0f), kFibHair, scaleAlpha(kLabDivider, pa));

            // Pass 2: rows + centered cached share code lines + overflow/status line + footer.
            float hSc = scaleForCap(kRailCap);
            float bodySc = scaleForCap(kTypeBody);
            float metaSc = scaleForCap(kTypeMeta);
            for (int i = 0; i < 4; i++)
            {
                float ry = topY + i2f(i) * rowPitch;
                bool sel = (i == static_cast<int>(net.cursor));
                float ty = textYForCap(ry + (rowH - kTypeBody) * 0.5f, bodySc);
                gfx::Rgba ink = scaleAlpha(sel ? kLabGoldInk : kText, pa);
                drawFitText(cx(rowL + 28.0f), ty, kRowLabels[i], ink, bodySc, w(244.0f));
                drawFitText(cx((pillL + rowR) * 0.5f), ty, rowVals[i], ink, bodySc, w(rowR - pillL - 36.0f), true);
            }

            drawFitText(cx(320.0f), textYForCap(203.0f + dy, hSc), "ACTIVE SHARE CODE",
                        scaleAlpha(kLabAccent, pa), hSc, w(528.0f), true);

            if (net.shareLineCount > 0u)
            {
                for (u8 i = 0u; i < net.shareLineCount; i++)
                {
                    drawFitText(cx(320.0f), textYForCap(225.0f + dy + i2f(i) * 16.0f, metaSc), net.shareLines[i],
                                scaleAlpha(kText, pa), metaSc, w(532.0f), true);
                }
                if (net.shareHiddenChars > 0u)
                {
                    char moreBuf[48];
                    snprintf(moreBuf, sizeof(moreBuf), "(+%u more chars in share_code.txt)",
                             static_cast<unsigned>(net.shareHiddenChars));
                    drawFitText(cx(320.0f), textYForCap(225.0f + dy + i2f(net.shareLineCount) * 16.0f, metaSc),
                                moreBuf, scaleAlpha(kLabMutedText, pa), metaSc, w(532.0f), true);
                }
            }
            else
            {
                drawFitText(cx(320.0f), textYForCap(234.0f + dy, bodySc),
                            "Select Generate to create a Lab Share Code.", scaleAlpha(kLabMutedText, pa), bodySc,
                            w(528.0f), true);
            }

            if (net.shareStatus[0] != '\0')
            {
                gfx::Rgba sc = (net.shareStatusKind == 1u)
                                   ? ui::gradeColor(ui::kGradeGood, cb)
                                   : (net.shareStatusKind == 2u ? ui::gradeColor(ui::kGradeBad, cb) : kLabDescText);
                drawFitText(cx(320.0f), textYForCap(373.0f + dy, metaSc), net.shareStatus, scaleAlpha(sc, pa), metaSc,
                            w(528.0f), true);
            }

            const FooterBadgeItem fItems[3] = {
                {"D-Pad", "Navigate", kBtnLight, kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                {cBtn, net.cursor == 0u ? "Cycle" : "Select", kBtnA, kBadgeRound | kBadgeTightGap | kBadgeWidePad,
                 scaleAlpha(kLabMutedText, pa)},
                {bBtn, "Back", kBtnB, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)}
            };
            drawFooterBadges(cx(52.0f), 412.0f + dy, 16.0f, fItems, 3);
        }

        // Word-wraps `src` cleanly inside `maxW` pixels (max 4 lines, zero needle squeezing).
        int drawWrappedLines(float x, float topCapY, float lineStep, float capPx, float maxW,
                             const char* src, gfx::Rgba col, int maxLines)
        {
            if (src == NULL || src[0] == '\0' || maxLines <= 0)
            {
                return 0;
            }
            const float sc = scaleForCap(capPx);
            const char* p = src;
            int drawn = 0;
            char line[80];
            while (*p != '\0' && drawn < maxLines)
            {
                while (*p == ' ') p++;
                if (*p == '\0') break;
                int bestLen = 0;
                int curLen = 0;
                const char* scan = p;
                while (*scan != '\0' && curLen < static_cast<int>(sizeof(line)) - 2)
                {
                    line[curLen] = *scan;
                    line[curLen + 1] = '\0';
                    float lw = gfx::textWidth(line, sc);
                    if (lw > maxW && curLen > 0)
                    {
                        break;
                    }
                    curLen++;
                    if (*scan == ' ')
                    {
                        bestLen = curLen - 1;
                    }
                    scan++;
                    if (*scan == '\0')
                    {
                        bestLen = curLen;
                    }
                }
                int take = (bestLen > 0 && drawn + 1 < maxLines) ? bestLen : curLen;
                if (take <= 0) take = 1;
                if (take >= static_cast<int>(sizeof(line))) take = static_cast<int>(sizeof(line)) - 1;
                memcpy(line, p, static_cast<size_t>(take));
                line[take] = '\0';
                while (take > 0 && line[take - 1] == ' ')
                {
                    line[--take] = '\0';
                }
                drawFitText(x, textYForCap(topCapY + i2f(drawn) * lineStep, sc), line, col, sc, maxW);
                drawn++;
                p += take;
                while (*p == ' ') p++;
            }
            return drawn;
        }

        const char* catBtnLabel(u8 ctrlType)
        {
            if (ctrlType == gfPadType::WIIMOTE) return "A";
            if (ctrlType == gfPadType::NUNCHUK) return "C/2";
            return "L/R";
        }

        enum { kTechGuideVisibleRows = 9 };

        void stepTechGuideModal(StudyToolsNet& net, const main::MenuPad& pad)
        {
            const game::InMatchPad& m = game::inMatchPad(pad.controllerType);
            if ((pad.pressed & (m.start | game::kPadB)) != 0u)
            {
                ui::menuSound(game::kSoundBack);
                net.openModal = kStudyModalNone;
                modalAnimClose(net.anim);
                syncTelemetry(net);
                return;
            }
            bool prevC = (pad.pressed & m.prevCat) != 0u;
            bool nextC = (pad.pressed & m.nextCat) != 0u;
            if (prevC != nextC)
            {
                int next = static_cast<int>(net.techCat) + (nextC ? 1 : -1);
                if (next < 0) next = kTechCatCount - 1;
                if (next >= kTechCatCount) next = 0;
                net.techCat = static_cast<u8>(next);
                net.cursor = 0u;
                net.scroll = 0u;
                ui::menuSound(game::kSoundMove);
                syncTelemetry(net);
                return;
            }

            const int cnt = techEncCountByCategory(net.techCat);
            if (cnt <= 0)
            {
                return;
            }
            bool up = (pad.held & game::kPadDUp) != 0u || pad.stickY > kStickThresh;
            bool down = (pad.held & game::kPadDDown) != 0u || pad.stickY < -kStickThresh;
            if (up != down && stepRepeat(net.dirHeldY, net.repeatY, true, false) != 0)
            {
                int next = static_cast<int>(net.cursor) + (down ? 1 : -1);
                if (next < 0) next = cnt - 1;
                if (next >= cnt) next = 0;
                net.cursor = static_cast<u8>(next);
                if (net.cursor < net.scroll)
                {
                    net.scroll = net.cursor;
                }
                else if (net.cursor >= net.scroll + kTechGuideVisibleRows)
                {
                    net.scroll = static_cast<u8>(net.cursor - kTechGuideVisibleRows + 1);
                }
                ui::menuSound(game::kSoundMove);
                syncTelemetry(net);
            }
            else if (up == down)
            {
                net.dirHeldY = 0u;
                net.repeatY = 0u;
            }
        }

        void drawTechGuideModal(StudyToolsNet& net, float dy, float alpha)
        {
            const float pa = alpha >= 0.99f ? 1.0f : (0.25f + 0.75f * alpha);
            drawModalFrame(kStudyFrame, "Tech Guide", dy, alpha);

            const int cnt = techEncCountByCategory(net.techCat);
            if (cnt > 0 && static_cast<int>(net.cursor) >= cnt)
            {
                net.cursor = static_cast<u8>(cnt - 1);
            }
            if (net.cursor < net.scroll) net.scroll = net.cursor;

            // Top category tab strip (x 52..588, y 74..96).
            static const float kTabW[kTechCatCount] = {54.0f, 88.0f, 80.0f, 80.0f, 88.0f, 126.0f};
            const float tabY = 74.0f + dy;
            const float tabH = 22.0f;
            const float tabGap = 4.0f;

            // Left master list (x 52..282, y 106..372, 9 visible rows x 30px pitch = 266px).
            const float rowL = 52.0f;
            const float rowR = 282.0f;
            const float rowH = 26.0f;
            const float rowPitch = 30.0f;
            const float topY = 106.0f + dy;
            const float listH = i2f(kTechGuideVisibleRows) * rowPitch - (rowPitch - rowH); // 266px

            // Pass 1: category pills, list bars, focus bar, scrollbar, vertical divider.
            setBarAlpha(pa);
            {
                float tx = 52.0f;
                for (int c = 0; c < kTechCatCount; c++)
                {
                    bool act = (c == static_cast<int>(net.techCat));
                    drawSlantBar(tx, tx + kTabW[c], tabY, tabH, false,
                                 act ? kLabTealTop : kLabRowSlateTop,
                                 act ? kLabTealBot : kLabRowSlateBot,
                                 act ? kLabTealEdge : kLabRowSlateEdge);
                    tx += kTabW[c] + tabGap;
                }
            }
            float selY = modalAnimCursor(net.anim, topY + i2f(static_cast<int>(net.cursor) - static_cast<int>(net.scroll)) * rowPitch);
            for (int v = 0; v < kTechGuideVisibleRows; v++)
            {
                int idx = static_cast<int>(net.scroll) + v;
                if (idx >= cnt) break;
                float ry = topY + i2f(v) * rowPitch;
                drawSlantBar(rowL, rowR, ry, rowH, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
            }
            if (cnt > 0 && net.cursor >= net.scroll && net.cursor < net.scroll + kTechGuideVisibleRows)
            {
                drawGoldBar(rowL, rowR, selY, rowH, 8.0f, false, rowR - 8.0f);
            }
            setBarAlpha(1.0f);

            if (cnt > kTechGuideVisibleRows)
            {
                drawScrollBarFloat(288.0f, topY, listH, cnt, modalAnimScroll(net.anim, i2f(net.scroll)),
                                   kTechGuideVisibleRows, scaleAlpha(kLabDivider, pa), scaleAlpha(kLabTealTop, pa),
                                   scaleAlpha(kLabTealBot, pa));
            }
            gfx::fillRect(snapPx(cx(304.0f)), snapPx(topY), 2.0f, listH, scaleAlpha(kLabDivider, pa));
            if (cnt > 0)
            {
                gfx::fillRect(cx(318.0f), snapPx(topY + 37.0f), w(268.0f), kFibHair, scaleAlpha(kLabDivider, pa));
            }

            // Pass 2: header counter, category labels, list titles, right detail pane, footer.
            char hdrBuf[28];
            snprintf(hdrBuf, sizeof(hdrBuf), "%d of %d", cnt > 0 ? (static_cast<int>(net.cursor) + 1) : 0, cnt);
            float hdrSc = scaleForCap(kTypeMeta);
            float hdrW = gfx::textWidth(hdrBuf, hdrSc);
            drawFitText(cx(588.0f) - hdrW, textYForCap(41.5f + dy, hdrSc), hdrBuf, scaleAlpha(kLabDescText, pa), hdrSc,
                        w(140.0f));

            float tabSc = scaleForCap(8.5f);
            {
                float tx = 52.0f;
                for (int c = 0; c < kTechCatCount; c++)
                {
                    bool act = (c == static_cast<int>(net.techCat));
                    drawFitText(cx(tx + kTabW[c] * 0.5f), textYForCap(tabY + (tabH - 8.5f) * 0.5f, tabSc),
                                techEncCategoryName(static_cast<u8>(c)),
                                scaleAlpha(act ? kLabActiveTabText : kLabDescText, pa), tabSc, w(kTabW[c] - 10.0f), true);
                    tx += kTabW[c] + tabGap;
                }
            }

            float bodySc = scaleForCap(kTypeBody);
            for (int v = 0; v < kTechGuideVisibleRows; v++)
            {
                int idx = static_cast<int>(net.scroll) + v;
                if (idx >= cnt) break;
                TechEncEntry e;
                if (!techEncAtFiltered(net.techCat, idx, e)) break;
                float ry = topY + i2f(v) * rowPitch;
                bool sel = (idx == static_cast<int>(net.cursor));
                float ty = textYForCap(ry + (rowH - kTypeBody) * 0.5f, bodySc);
                drawFitText(cx(rowL + 22.0f), ty, e.title, scaleAlpha(sel ? kLabGoldInk : kText, pa), bodySc,
                            w(rowR - rowL - 34.0f));
            }

            // Right detail pane (x 318..588).
            TechEncEntry cur;
            if (cnt > 0 && techEncAtFiltered(net.techCat, static_cast<int>(net.cursor), cur))
            {
                const float rx = cx(318.0f);
                const float rw = w(268.0f);
                float titleSc = scaleForCap(13.0f);
                float subSc = scaleForCap(8.5f);
                float lblSc = scaleForCap(8.0f);
                float winSc = scaleForCap(11.5f);

                drawFitText(rx, textYForCap(topY + 2.0f, titleSc), cur.title, scaleAlpha(kText, pa), titleSc, rw);
                const char* scopeTxt = cur.isCharTech != 0u ? "Character Tech" : "Universal P+ Tech";
                char metaLine[44];
                snprintf(metaLine, sizeof(metaLine), "%s - %s", scopeTxt, techEncCategoryName(cur.category));
                drawFitText(rx, textYForCap(topY + 21.0f, subSc), metaLine,
                            scaleAlpha(cur.isCharTech != 0u ? kLabFocusGold : kLabAccent, pa), subSc, rw);

                // Timing window block
                drawFitText(rx, textYForCap(topY + 46.0f, lblSc), "TIMING WINDOW", scaleAlpha(kLabAccent, pa), lblSc, rw);
                drawFitText(rx, textYForCap(topY + 59.0f, winSc), cur.window, scaleAlpha(kLabFocusGold, pa), winSc, rw);

                // Input block
                drawFitText(rx, textYForCap(topY + 86.0f, lblSc), "INPUT", scaleAlpha(kLabAccent, pa), lblSc, rw);
                int inLines = drawWrappedLines(rx, topY + 99.0f, 15.0f, 9.5f, rw, cur.input, scaleAlpha(kText, pa), 3);

                // Notes block
                float noteTop = topY + 114.0f + i2f(inLines > 0 ? inLines : 1) * 15.0f;
                drawFitText(rx, textYForCap(noteTop, lblSc), "NOTES", scaleAlpha(kLabAccent, pa), lblSc, rw);
                drawWrappedLines(rx, noteTop + 13.0f, 15.0f, 9.5f, rw, cur.note, scaleAlpha(kLabDescText, pa), 4);
            }

            const char* bBtn = backBtnLabel(net.ctrlType);
            const char* catBtn = catBtnLabel(net.ctrlType);
            const FooterBadgeItem fItems[2] = {
                {catBtn, "Category", kBtnLight, kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)},
                {bBtn, "Back", kBtnB, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)}
            };
            drawFooterBadges(cx(52.0f), 412.0f + dy, 16.0f, fItems, 2);
        }

        enum { kWarmupModalRowCount = 4 };

        void stepWarmupModal(StudyToolsNet& net, const main::MenuPad& pad)
        {
            const game::InMatchPad& m = game::inMatchPad(pad.controllerType);
            if ((pad.pressed & (m.start | game::kPadB)) != 0u)
            {
                ui::menuSound(game::kSoundBack);
                net.openModal = kStudyModalNone;
                modalAnimClose(net.anim);
                syncTelemetry(net);
                return;
            }
            bool up = (pad.held & game::kPadDUp) != 0u || pad.stickY > kStickThresh;
            bool down = (pad.held & game::kPadDDown) != 0u || pad.stickY < -kStickThresh;
            bool left = (pad.held & game::kPadDLeft) != 0u || pad.stickX < -kStickThresh;
            bool right = (pad.held & game::kPadDRight) != 0u || pad.stickX > kStickThresh;

            if (up != down && stepRepeat(net.dirHeldY, net.repeatY, true, false) != 0)
            {
                int next = static_cast<int>(net.cursor) + (down ? 1 : -1);
                if (next < 0) next = kWarmupModalRowCount - 1;
                if (next >= kWarmupModalRowCount) next = 0;
                net.cursor = static_cast<u8>(next);
                ui::menuSound(game::kSoundMove);
            }
            else if (up == down)
            {
                net.dirHeldY = 0u;
                net.repeatY = 0u;
            }

            bool confirm = (pad.pressed & game::kPadA) != 0u;
            int hDir = 0;
            if (left != right && stepRepeat(net.dirHeldX, net.repeatX, true, false) != 0)
            {
                hDir = right ? 1 : -1;
            }
            else if (left == right)
            {
                net.dirHeldX = 0u;
                net.repeatX = 0u;
            }

            if (net.cursor == 0u && (hDir != 0 || confirm))
            {
                int next = static_cast<int>(net.warmupPresetSel) + (confirm ? 1 : hDir);
                if (confirm) next = (next + kWarmupPresetCount) % kWarmupPresetCount;
                if (next >= 0 && next < kWarmupPresetCount && next != static_cast<int>(net.warmupPresetSel))
                {
                    net.warmupPresetSel = static_cast<u8>(next);
                    ui::menuSound(game::kSoundMove);
                }
                else
                {
                    triggerWallTap(net, hDir < 0 ? 1u : 2u);
                }
                return;
            }

            if (!confirm)
            {
                return;
            }

            const WarmupPlaylistState& wst = waveBLabWarmupState();
            if (net.cursor == 1u)
            {
                waveBLabWarmupStartPreset(net.warmupPresetSel);
                ui::menuSound(game::kSoundConfirm);
                net.openModal = kStudyModalNone;
                net.pendingCloseLabMenu = 1u;
                modalAnimClose(net.anim);
                syncTelemetry(net);
            }
            else if (net.cursor == 2u)
            {
                if (wst.phase == kWarmupRunning || wst.phase == kWarmupAdvancing)
                {
                    waveBLabWarmupSkipStage();
                    if (waveBLabWarmupState().phase == kWarmupComplete)
                    {
                        net.cursor = 1u;
                    }
                    ui::menuSound(game::kSoundConfirm);
                }
                else
                {
                    ui::menuSound(game::kSoundError);
                }
            }
            else if (net.cursor == 3u)
            {
                if (wst.phase != kWarmupIdle)
                {
                    waveBLabWarmupStop();
                    net.cursor = 1u;
                    ui::menuSound(game::kSoundConfirm);
                }
                else
                {
                    ui::menuSound(game::kSoundError);
                }
            }
        }

        void drawWarmupModal(StudyToolsNet& net, float dy, float alpha)
        {
            const float pa = alpha >= 0.99f ? 1.0f : (0.25f + 0.75f * alpha);
            drawModalFrame(kStudyFrame, "Warm-Up Playlist", dy, alpha);

            const WarmupPlaylistState& wst = waveBLabWarmupState();
            const WarmupPlaylistDef& def = warmupPresetDef(net.warmupPresetSel);
            const u8 cb = ui::activeColorblindMode();
            const gfx::Rgba cGood = ui::gradeColor(ui::kGradeGood, cb);
            const gfx::Rgba cGold = ui::gradeColor(ui::kGradeOkay, cb);
            const bool active = (wst.phase == kWarmupRunning || wst.phase == kWarmupAdvancing);
            const bool runningThis = active && (wst.presetId == net.warmupPresetSel);

            const float rowL = 52.0f;
            const float rowR = 344.0f;
            const float pillL = 136.0f;
            const float rowH = 28.0f;
            const float rowPitch = 34.0f;
            const float topY = 82.0f + dy;

            // Pass 1: action bars, focus bar, playlist pill, vertical divider.
            setBarAlpha(pa);
            float selY = modalAnimCursor(net.anim, topY + i2f(net.cursor) * rowPitch);
            for (int r = 0; r < kWarmupModalRowCount; r++)
            {
                float ry = topY + i2f(r) * rowPitch;
                drawSlantBar(rowL, rowR, ry, rowH, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
            }
            drawGoldBar(rowL, rowR, selY, rowH, 8.0f, false, net.cursor == 0u ? (pillL + 4.5f) : (rowR - 8.0f));
            drawValuePill(pillL, rowR, topY, rowH, false, true, net.cursor == 0u);
            if (net.cursor == 0u)
            {
                float lShift = (net.wallTicks > 0u && net.wallDir == 1u) ? -2.0f : 0.0f;
                float rShift = (net.wallTicks > 0u && net.wallDir == 2u) ? 2.0f : 0.0f;
                const gfx::Rgba kDimArrow = 0x18202868u;
                gfx::Rgba lCol = (net.warmupPresetSel == 0u) ? kDimArrow : kLabGoldInk;
                gfx::Rgba rCol = (net.warmupPresetSel + 1u >= kWarmupPresetCount) ? kDimArrow : kLabGoldInk;
                drawValueArrowsEx(pillL, rowR, topY, rowH, scaleAlpha(lCol, pa), scaleAlpha(rCol, pa), lShift, rShift);
            }
            setBarAlpha(1.0f);
            const float statTop = topY + i2f(kWarmupModalRowCount) * rowPitch + 18.0f;
            const float rx = cx(368.0f);
            const float rw = w(220.0f);
            const float listTop = topY + 22.0f;
            const float cellH = 66.0f;
            gfx::fillRect(snapPx(cx(356.0f)), snapPx(topY), 2.0f, 286.0f, scaleAlpha(kLabDivider, pa));
            gfx::fillRect(cx(rowL), snapPx(statTop - 8.0f), w(rowR - rowL), kFibHair, scaleAlpha(kLabDivider, pa));
            gfx::fillRect(rx, snapPx(listTop - 4.0f), rw, kFibHair, scaleAlpha(kLabDivider, pa));
            for (u8 i = 0u; i + 1u < def.stageCount && i + 1u < kWarmupMaxStages; i++)
            {
                float seamY = listTop + i2f(i + 1u) * cellH;
                gfx::fillRect(rx, snapPx(seamY), rw, kFibHair, scaleAlpha(kLabDivider, pa));
            }

            // Pass 2: header status, left controls & summary, right 4-stage routine list, footer.
            const char* hdrTxt = active ? "Running" : (wst.phase == kWarmupComplete ? "Complete" : "Idle");
            gfx::Rgba hdrCol = active ? cGood : (wst.phase == kWarmupComplete ? cGold : kLabDescText);
            float hdrSc = scaleForCap(kTypeMeta);
            float hdrW = gfx::textWidth(hdrTxt, hdrSc);
            drawFitText(cx(588.0f) - hdrW, textYForCap(41.5f + dy, hdrSc), hdrTxt, scaleAlpha(hdrCol, pa), hdrSc,
                        w(140.0f));

            float bodySc = scaleForCap(kTypeBody);
            float metaSc = scaleForCap(kTypeMeta);
            float lblSc = scaleForCap(8.0f);

            const char* rowNames[kWarmupModalRowCount] = {
                "Playlist",
                (runningThis || wst.phase == kWarmupComplete) ? "Restart Routine" : "Start Routine",
                "Skip Stage",
                wst.phase == kWarmupComplete ? "Clear Results" : "Stop Routine"
            };
            bool rowEn[kWarmupModalRowCount] = {
                true,
                true,
                active,
                wst.phase != kWarmupIdle
            };
            for (int r = 0; r < kWarmupModalRowCount; r++)
            {
                float ry = topY + i2f(r) * rowPitch;
                bool sel = (r == static_cast<int>(net.cursor));
                float ty = textYForCap(ry + (rowH - kTypeBody) * 0.5f, bodySc);
                gfx::Rgba tc = sel ? kLabGoldInk : (rowEn[r] ? kText : kLabMutedText);
                drawFitText(cx(rowL + 22.0f), ty, rowNames[r], scaleAlpha(tc, pa), bodySc,
                            w(r == 0 ? 58.0f : 254.0f));
            }
            float pillSc = scaleForCap(9.5f);
            drawFitText(cx((pillL + rowR) * 0.5f), textYForCap(topY + (rowH - 9.5f) * 0.5f, pillSc),
                        def.name, scaleAlpha(net.cursor == 0u ? kLabGoldInk : kText, pa), pillSc,
                        w(rowR - pillL - 44.0f), true);

            // Session status readout beneath left action buttons.
            drawFitText(cx(rowL + 4.0f), textYForCap(statTop, lblSc), "SESSION STATUS", scaleAlpha(kLabAccent, pa),
                        lblSc, w(276.0f));
            char statLine1[56];
            if (wst.phase != kWarmupIdle)
            {
                u32 sec = wst.totalElapsedFrames / 60u;
                const char* repWord = wst.totalRepsDone == 1u ? "Rep" : "Reps";
                snprintf(statLine1, sizeof(statLine1), "Total: %u %s (%u%% Pass) - %u:%02u",
                         static_cast<unsigned>(wst.totalRepsDone), repWord,
                         static_cast<unsigned>(warmupTotalPassRatePct(wst)),
                         static_cast<unsigned>(sec / 60u), static_cast<unsigned>(sec % 60u));
            }
            else
            {
                snprintf(statLine1, sizeof(statLine1), "Ready - choose a playlist and start.");
            }
            drawFitText(cx(rowL + 4.0f), textYForCap(statTop + 16.0f, metaSc), statLine1,
                        scaleAlpha(kLabDescText, pa), metaSc, w(276.0f));

            // Right column: 4-Stage Routine preview & live stage progress (equal 66px cells).
            drawFitText(rx, textYForCap(topY + 2.0f, lblSc), "4-STAGE ROUTINE", scaleAlpha(kLabAccent, pa), lblSc, rw);

            for (u8 i = 0u; i < def.stageCount && i < kWarmupMaxStages; i++)
            {
                const WarmupStageDef& sd = def.stages[i];
                float cellTop = listTop + i2f(i) * cellH;
                char titleBuf[44];
                snprintf(titleBuf, sizeof(titleBuf), "%u. %s", static_cast<unsigned>(i + 1u), sd.title);
                bool isCur = runningThis && (i == wst.stageIndex);
                bool isDone = (wst.phase != kWarmupIdle && wst.presetId == net.warmupPresetSel
                               && (wst.phase == kWarmupComplete || i < wst.stageIndex));
                bool isCleared = isDone && wst.history[i].completed != 0u;
                gfx::Rgba titleCol = isCur ? cGold : (isCleared ? cGood : (isDone ? kLabDescText : kText));
                drawFitText(rx, textYForCap(cellTop + 13.0f, bodySc), titleBuf, scaleAlpha(titleCol, pa), bodySc, rw);

                char detBuf[44];
                gfx::Rgba detCol = kLabMutedText;
                if (isCur)
                {
                    snprintf(detBuf, sizeof(detBuf), "Active - %u/%u Reps",
                             static_cast<unsigned>(wst.stageRepsDone), static_cast<unsigned>(sd.targetReps));
                    detCol = cGold;
                }
                else if (isDone)
                {
                    const WarmupStageSummary& h = wst.history[i];
                    u8 pct = h.repsCompleted > 0u
                                 ? static_cast<u8>((static_cast<u32>(h.repsPassed) * 100u) / h.repsCompleted)
                                 : 0u;
                    snprintf(detBuf, sizeof(detBuf), "%s - %u/%u (%u%%)",
                             h.completed != 0u ? "Cleared" : "Skipped",
                             static_cast<unsigned>(h.repsCompleted), static_cast<unsigned>(sd.targetReps),
                             static_cast<unsigned>(pct));
                    detCol = h.completed != 0u ? cGood : kLabDescText;
                }
                else
                {
                    u32 tSec = sd.targetFrames / 60u;
                    snprintf(detBuf, sizeof(detBuf), "Goal: %u Reps - %u:%02u",
                             static_cast<unsigned>(sd.targetReps),
                             static_cast<unsigned>(tSec / 60u), static_cast<unsigned>(tSec % 60u));
                }
                drawFitText(rx + w(12.0f), textYForCap(cellTop + 34.0f, metaSc), detBuf, scaleAlpha(detCol, pa), metaSc,
                            rw - w(12.0f));
            }

            const char* cBtn = confirmBtnLabel(net.ctrlType);
            const char* bBtn = backBtnLabel(net.ctrlType);
            const FooterBadgeItem fItems[2] = {
                {cBtn, net.cursor == 0u ? "Cycle" : "Select", kBtnA, kBadgeRound | kBadgeTightGap | kBadgeWidePad,
                 scaleAlpha(kLabMutedText, pa)},
                {bBtn, "Back", kBtnB, kBadgeRound | kBadgeTightGap | kBadgeWidePad, scaleAlpha(kLabMutedText, pa)}
            };
            drawFooterBadges(cx(52.0f), 412.0f + dy, 16.0f, fItems, 2);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
    }

    void studyToolsAttach()
    {
        attackEditorAttach();
        freeNetSlot(reinterpret_cast<void**>(&s_net));
        s_net = static_cast<StudyToolsNet*>(allocNetZero(static_cast<u32>(sizeof(StudyToolsNet))));
        if (s_net != NULL)
        {
            modalAnimReset(s_net->anim);
            s_net->p1FtKind = -1;
            s_net->cpuFtKind = -1;
            s_net->lastP1AttackSub = kMoveSubactionInvalid;
            s_net->posPreset = kStudyPosCurrent;
            syncTelemetry(*s_net);
#if TM_TEST_TELEMETRY
            TM_LOG("study_tools: debug block at %08x\n", &s_net->debug);
#endif
        }
    }

    void studyToolsDetach()
    {
        if (s_net != NULL)
        {
            finishSdJob(*s_net, true);
        }
        attackEditorDetach();
        freeNetSlot(reinterpret_cast<void**>(&s_net));
    }

    void studyToolsPrepareSwap()
    {
        attackEditorPrepareSwap();
        if (s_net != NULL)
        {
            s_net->openModal = kStudyModalNone;
            s_net->pendingCloseLabMenu = 0u;
            s_net->lastP1AttackSub = kMoveSubactionInvalid;
            s_net->combatSubCount = 0u;
            s_net->atkSubCount = 0u;
            s_net->profileValid = false;
            s_net->kbSolved = false;
            s_net->atkHasHitbox = false;
            s_net->atkKbSolved = false;
            modalAnimReset(s_net->anim);
            syncTelemetry(*s_net);
        }
    }

    void studyToolsFrame()
    {
        if (s_net == NULL) return;
        finishSdJob(*s_net, false);
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (snap == NULL) return;
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || ss.tracked == NULL || ss.tracked->cpu || ss.tracked->partner || !ss.hasBody)
            {
                continue;
            }
            s16 st = ss.tracked->cur.status;
            bool isAttack = (st >= game::kStatusAttack && st <= game::kStatusAttackAir)
                            || (st >= game::kStatusSpecialN && st <= game::kStatusSpecialLw)
                            || st == game::kStatusCatch || st == game::kStatusCatchDash
                            || st == game::kStatusThrow;
            if (isAttack && ss.body.motionKind >= 0 && ss.body.motionKind < static_cast<s32>(kMoveMaxSubactions))
            {
                s_net->lastP1AttackSub = static_cast<u16>(ss.body.motionKind);
            }
            break;
        }
    }

    bool studyToolsVisible()
    {
        return s_net != NULL && (s_net->openModal != kStudyModalNone || s_net->anim.exit != 0u);
    }

    void studyToolsDraw()
    {
        StudyToolsNet* const net = s_net;
        if (net == NULL || !studyToolsVisible() || gfx::lineHeight(scaleForCap(kTypeBody)) <= 0.0f)
        {
            return;
        }
        finishSdJob(*net, false);
        if (net->wallTicks > 0u) net->wallTicks--;

        float alpha = 1.0f;
        float dy = modalAnimStep(net->anim, alpha);
        if (alpha <= 0.01f)
        {
            return;
        }
        u8 kind = (net->openModal != kStudyModalNone) ? net->openModal : net->lastModal;
        if (kind == kStudyModalMoveKb)
        {
            drawMoveKbModal(*net, dy, alpha);
        }
        else if (kind == kStudyModalAttackEdit)
        {
            drawAttackEditorModal(*net, dy, alpha);
        }
        else if (kind == kStudyModalShareCode)
        {
            drawShareCodeModal(*net, dy, alpha);
        }
        else if (kind == kStudyModalTechGuide)
        {
            drawTechGuideModal(*net, dy, alpha);
        }
        else if (kind == kStudyModalWarmup)
        {
            drawWarmupModal(*net, dy, alpha);
        }
#if TM_TEST_TELEMETRY
        net->debug.drawCalls++;
#endif
    }

    u32 studyToolsModalHook(u32 cmd, u8 modalKind, u8 ctrlType, const main::MenuPad* pad)
    {
        StudyToolsNet* const net = s_net;
        if (cmd == main::kCreditsAvailable)
        {
            return net != NULL ? 1u : 0u;
        }
        if (net == NULL)
        {
            return 0u;
        }
        if (cmd == main::kCreditsForceClose)
        {
            net->openModal = kStudyModalNone;
            net->pendingCloseLabMenu = 0u;
            net->shareKeypadOpen = 0u;
            modalAnimReset(net->anim);
            syncTelemetry(*net);
            return 0u;
        }
        if (cmd == main::kCreditsOpen)
        {
            net->ctrlType = ctrlType;
            net->pendingCloseLabMenu = 0u;
            net->cursor = 0u;
            net->scroll = 0u;
            net->dirHeldX = 0u;
            net->dirHeldY = 0u;
            net->wallTicks = 0u;
            net->shareKeypadOpen = 0u;
            net->shareConfirmClear = 0u;
            net->atkConfirmReset = 0u;
            net->atkConfirmResetMove = 0u;
            refreshLiveContext(*net);
            if (modalKind == kStudyModalMoveKb)
            {
                net->openModal = kStudyModalMoveKb;
                net->lastModal = kStudyModalMoveKb;
                populateMoveLab(*net);
            }
            else if (modalKind == kStudyModalAttackEdit)
            {
                net->openModal = kStudyModalAttackEdit;
                net->lastModal = kStudyModalAttackEdit;
                populateAttackEditor(*net);
            }
            else if (modalKind == kStudyModalShareCode)
            {
                net->openModal = kStudyModalShareCode;
                net->lastModal = kStudyModalShareCode;
                net->shareStatus[0] = '\0';
                generateShareCode(*net, false);
            }
            else if (modalKind == kStudyModalTechGuide)
            {
                net->openModal = kStudyModalTechGuide;
                net->lastModal = kStudyModalTechGuide;
                net->techCat = kTechCatAll;
            }
            else if (modalKind == kStudyModalWarmup)
            {
                net->openModal = kStudyModalWarmup;
                net->lastModal = kStudyModalWarmup;
                const WarmupPlaylistState& wst = waveBLabWarmupState();
                if (wst.phase != kWarmupIdle && wst.presetId < kWarmupPresetCount)
                {
                    net->warmupPresetSel = wst.presetId;
                }
            }
            else
            {
                return 0u;
            }
            modalAnimOpen(net->anim);
            syncTelemetry(*net);
            TM_LOG("study_tools: opened modal %u\n", static_cast<unsigned>(modalKind));
            return 1u;
        }
        if (cmd == main::kCreditsStep)
        {
            if (net->openModal == kStudyModalNone)
            {
                return 0u;
            }
            finishSdJob(*net, false);
            if (pad == NULL)
            {
                net->openModal = kStudyModalNone;
                modalAnimReset(net->anim);
                syncTelemetry(*net);
                return 1u;
            }
            net->ctrlType = pad->controllerType;
            const game::InMatchPad& map = game::inMatchPad(pad->controllerType);
            bool fast = (pad->held & map.fastRepeat) != 0u
                        || game::analogTriggerHeld(pad->controllerType, pad->rAnalog);
            if (net->openModal == kStudyModalMoveKb)
            {
                stepMoveKbModal(*net, *pad, fast);
            }
            else if (net->openModal == kStudyModalAttackEdit)
            {
                stepAttackEditorModal(*net, *pad, fast);
            }
            else if (net->openModal == kStudyModalShareCode)
            {
                stepShareCodeModal(*net, *pad);
            }
            else if (net->openModal == kStudyModalTechGuide)
            {
                stepTechGuideModal(*net, *pad);
            }
            else if (net->openModal == kStudyModalWarmup)
            {
                stepWarmupModal(*net, *pad);
            }
            u32 res = 1u;
            if (net->pendingCloseLabMenu != 0u)
            {
                net->pendingCloseLabMenu = 0u;
                res |= 2u;
            }
            return res;
        }
        return 0u;
    }
}
}
