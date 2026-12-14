#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/reaction_techchase_core.h"
#include "extra/drill_common_core.h"
#include "shared/game/status_ids.h"
#include "shared/math_util.h"
#include "shared/version.h"

// Pure host-testable Project+ 3.2.1b Techchase Defense backend core.
// Zero Brawl headers, zero GX rendering, zero heap allocation; compiles
// cleanly on both MWCC 4.2 PowerPC C++03 and 32-bit PC host tests.
//
// Compatible with `reaction_techchase_core.h` status classifiers
// (`tcClassifyEscapeTool`, `tcIsVulnerableStatus`, `tcIsReCatchStatus`).
namespace tm {
namespace extra {
    enum TechchaseDefPhase {
        kTcdIdle = 0,
        kTcdStage = 1,
        kTcdLaunch = 2,
        kTcdChase = 3,
        kTcdResult = 4,
        kTcdReset = 5
    };

    enum TechchaseChaserStyle {
        kTcdStyleReactionGrab = 0,
        kTcdStyleDelayedRegrab = 1,
        kTcdStylePunishAttack = 2,
        kTcdStyleMixup = 3,
        kTcdStyleCount = 4
    };

    enum TechchaseDefOption {
        kTcdOptNone = 0,
        kTcdOptInPlace = 1,
        kTcdOptRollLeft = 2,
        kTcdOptRollRight = 3,
        kTcdOptMissedNeutral = 4,
        kTcdOptGetupAttack = 5,
        kTcdOptMissedRoll = 6,
        kTcdOptCount = 7
    };

    enum TechchaseChaserIntent {
        kTcdIntentIdle = 0,
        kTcdIntentChaseRun = 1,
        kTcdIntentGrab = 2,
        kTcdIntentAttack = 3,
        kTcdIntentWaitPunish = 4
    };

    enum TechchaseDefGrade {
        kTcdGradeNone = 0,
        kTcdGradeEscapedClean = 1,
        kTcdGradeEscapedTight = 2,
        kTcdGradeReGrabbed = 3,
        kTcdGradePunished = 4
    };

    enum TechchaseDefBtnMask {
        kTcdBtnAttack = 0x01u,
        kTcdBtnSpecial = 0x02u,
        kTcdBtnJump = 0x04u,
        kTcdBtnGuard = 0x08u,
        kTcdBtnGrab = 0x10u
    };

    enum TechchaseDefSuppressBit {
        kTcdSuppressNone = 0u,
        kTcdSuppressActionButtons = 1u << 0,
        kTcdSuppressCStick = 1u << 1,
        kTcdSuppressTaunt = 1u << 2,
        kTcdSuppressSavestate = 1u << 3,
        kTcdSuppressAllReset = kTcdSuppressActionButtons | kTcdSuppressCStick
    };

    enum TechchaseDefConst {
        kTcdReactionMin = 14,
        kTcdReactionMax = 22,
        kTcdReactionDefault = 16,
        kTcdPanelHoldFrames = 240,
        kTcdStageSettleFrames = 6,
        kTcdLaunchTimeoutFrames = 90,
        kTcdChaseTimeoutFrames = 150,
        kTcdResultHoldFrames = 24,
        kTcdResetPulseFrames = 2,
        kTcdEscapeCleanMaxGap = 2,
        kTcdDelayedRegrabExtra = 4,
        kTcdGetupAttackWaitExtra = 8,
        kTcdPanelValBuf = 28
    };

    struct TechchaseDefConfig {
        u8 chaserStyle;   // TechchaseChaserStyle
        u8 reactionDelay; // 14..22 frames (default 16)
        u8 autoReset;     // 0 = manual reset after result, 1 = auto rep loop
        u8 pad;
    };

    struct TechchaseDefPanelRow {
        const char* label;
        char value[kTcdPanelValBuf];
    };

    struct TechchaseDefPanelSnapshot {
        TechchaseDefPanelRow rows[3];
        u8 grade;      // TechchaseDefGrade
        u8 escapeTool; // TechchaseEscapeTool
        u8 p1Option;   // TechchaseDefOption
        u8 valid;
        u16 escapeGapFrames;
        u16 holdFrames; // 240f countdown, frozen across fails and resets
    };

    struct TechchaseDefInput {
        s32 frame;
        s16 hmnStatus;
        s16 hmnPrevStatus;
        s16 hmnMotionKind;
        s16 hmnHitstun;
        u8 hmnActionable;
        u8 hmnAirborne;
        u8 hmnOutOfPlay;
        u8 cpuCanAct;
        u8 cpuAirborne;
        u8 cpuOutOfPlay;
        u8 manualResetEdge;
        u8 stageReady;
        float hmnX;
        float hmnY;
        float hmnVx;
        float hmnLr;
        float cpuX;
        float cpuY;
        float cpuLr;
        float floorLeft;
        float floorRight;
        u8 hmnEventCount;
        u8 pad[3];
        TechEvent hmnEvents[kTechMaxEvents];
    };

    struct TechchaseDefChaserCmd {
        u8 active;
        u8 intent;        // TechchaseChaserIntent
        u8 resolvedStyle; // Concrete style (0..2) when Mixup resolves
        u8 reactionElapsed;
        u8 reactionTarget;
        u8 pad[3];
        u32 buttons;
        float stickX;
        float stickY;
    };

    struct TechchaseDefOutput {
        u8 phase;              // TechchaseDefPhase
        u8 completedThisFrame; // 1 on exact grading frame
        u8 requestReset;       // 1 when caller should warp fighters for rep start
        u8 requestLaunch;      // 1 while launch setup should apply initial knockdown/throw
        u32 suppressMask;      // TechchaseDefSuppressBit bitmask
        TechchaseDefChaserCmd chaser;
    };

    struct TechchaseDefState {
        u8 phase;
        u8 activeOption;
        u8 resolvedStyle;
        u8 phaseTimer;
        u8 reactionTimer;
        u8 reactionDelay;
        u8 waitPunishTimer;
        u8 sawPostLaunchTechOrAct;
        u8 p1ActionableSeen;
        u8 lastGrade;
        u8 lastTool;
        u8 awaitingManualReset;
        s32 firstActionableFrame;
        s32 optionSeenFrame;
        float targetX;
        u16 lastEscapeGap;
        u16 streak;
        u16 bestStreak;
        u32 repsTotal;
        u32 cleanEscapes;
        u32 tightEscapes;
        u32 reGrabbedCount;
        u32 punishedCount;
        u32 rng;
        TechchaseDefPanelSnapshot panel;
    };

    static inline u32 tcdNextRng(u32& state)
    {
        u32 x = state != 0u ? state : 0x5EED1234u;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }

    static inline void techchaseDefDefaultConfig(TechchaseDefConfig& cfg)
    {
        cfg.chaserStyle = kTcdStyleReactionGrab;
        cfg.reactionDelay = kTcdReactionDefault;
        cfg.autoReset = 1u;
        cfg.pad = 0u;
    }

    static inline u8 tcdClampReactionDelay(u8 delay)
    {
        if (delay < kTcdReactionMin)
        {
            return static_cast<u8>(kTcdReactionMin);
        }
        if (delay > kTcdReactionMax)
        {
            return static_cast<u8>(kTcdReactionMax);
        }
        return delay;
    }

    static inline void techchaseDefSanitizeConfig(TechchaseDefConfig& cfg)
    {
        if (cfg.chaserStyle >= kTcdStyleCount)
        {
            cfg.chaserStyle = kTcdStyleReactionGrab;
        }
        cfg.reactionDelay = tcdClampReactionDelay(cfg.reactionDelay);
        cfg.autoReset = cfg.autoReset != 0u ? 1u : 0u;
        cfg.pad = 0u;
    }

    static inline const char* techchaseDefStyleName(u8 style)
    {
        static const char* const kNames[kTcdStyleCount] = {
            "Reaction Grab",
            "Delayed Regrab",
            "Punish Attack",
            "Mixup"
        };
        return style < kTcdStyleCount ? kNames[style] : kNames[0];
    }

    static inline const char* techchaseDefOptionName(u8 opt)
    {
        static const char* const kNames[kTcdOptCount] = {
            "None",
            "In-Place",
            "Roll Left",
            "Roll Right",
            "Neutral Getup",
            "Getup Attack",
            "Getup Roll"
        };
        return opt < kTcdOptCount ? kNames[opt] : kNames[0];
    }

    static inline const char* techchaseDefGradeName(u8 grade)
    {
        static const char* const kNames[5] = {
            "Ready",
            "Escaped (Clean)",
            "Escaped (Tight)",
            "Re-Grabbed",
            "Punished"
        };
        return grade < 5u ? kNames[grade] : kNames[0];
    }

    static inline const char* techchaseDefToolName(u8 tool)
    {
        static const char* const kNames[8] = {
            "None",
            "Spotdodge",
            "Roll",
            "Jump",
            "Dash",
            "Shield",
            "Attack",
            "Airdodge"
        };
        return tool < 8u ? kNames[tool] : kNames[0];
    }

    static inline u8 tcdClassifyP1Option(s16 status, s16 motionKind, float lr, float vx)
    {
        if (status == game::kStatusPassive)
        {
            return kTcdOptInPlace;
        }
        if (status == game::kStatusPassiveFb)
        {
            float dir = (motionKind == kRtMotPassiveStandF)
                            ? lr
                            : ((motionKind == kRtMotPassiveStandB) ? -lr : vx);
            return dir >= 0.0f ? static_cast<u8>(kTcdOptRollRight) : static_cast<u8>(kTcdOptRollLeft);
        }
        if (status == game::kStatusDownStandAttack)
        {
            return kTcdOptGetupAttack;
        }
        if (status == game::kStatusDownStandFb)
        {
            return kTcdOptMissedRoll;
        }
        if (status == game::kStatusDownStand)
        {
            return kTcdOptMissedNeutral;
        }
        return kTcdOptNone;
    }

    static inline bool tcdIsReGrabStatus(s16 s)
    {
        return techInRange(s, game::kStatusCapturePulled, game::kStatusCaptureThrown);
    }

    static inline void tcdClearRepTransient(TechchaseDefState& st)
    {
        st.activeOption = kTcdOptNone;
        st.phaseTimer = 0u;
        st.reactionTimer = 0u;
        st.waitPunishTimer = 0u;
        st.sawPostLaunchTechOrAct = 0u;
        st.p1ActionableSeen = 0u;
        st.firstActionableFrame = kTechNoFrame;
        st.optionSeenFrame = kTechNoFrame;
        st.targetX = 0.0f;
    }

    static inline void tcdFormatStreak(char* dst, u32 cap, u16 streak, u16 best)
    {
        if (best > 0u)
        {
            snprintf(dst, cap, "%u (Best %u)", static_cast<unsigned>(streak), static_cast<unsigned>(best));
        }
        else
        {
            snprintf(dst, cap, "%u", static_cast<unsigned>(streak));
        }
    }

    static inline void tcdRefreshPanelDefault(TechchaseDefState& st)
    {
        memset(&st.panel, 0, sizeof(st.panel));
        st.panel.rows[0].label = "Result";
        snprintf(st.panel.rows[0].value, sizeof(st.panel.rows[0].value), "Ready");
        st.panel.rows[1].label = "Escape";
        snprintf(st.panel.rows[1].value, sizeof(st.panel.rows[1].value), "--");
        st.panel.rows[2].label = "Streak";
        tcdFormatStreak(st.panel.rows[2].value, sizeof(st.panel.rows[2].value), st.streak, st.bestStreak);
    }

    static inline void techchaseDefReset(TechchaseDefState& st, u32 seed = 0x5EED1234u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kTcdIdle;
        st.reactionDelay = kTcdReactionDefault;
        st.firstActionableFrame = kTechNoFrame;
        st.optionSeenFrame = kTechNoFrame;
        st.rng = seed != 0u ? seed : 0x5EED1234u;
        tcdRefreshPanelDefault(st);
    }

    static inline void techchaseDefStartRep(TechchaseDefState& st)
    {
        tcdClearRepTransient(st);
        st.awaitingManualReset = 0u;
        st.phase = kTcdStage;
    }

    static inline bool techchaseDefPanelFrozen(const TechchaseDefState& st)
    {
        return st.panel.valid != 0u && st.panel.holdFrames > 0u;
    }

    static inline void tcdFreezePanelSnapshot(TechchaseDefState& st, u8 grade, u8 tool, u16 gapFrames)
    {
        st.panel.grade = grade;
        st.panel.escapeTool = tool;
        st.panel.p1Option = st.activeOption;
        st.panel.escapeGapFrames = gapFrames;
        st.panel.holdFrames = kTcdPanelHoldFrames;
        st.panel.valid = 1u;

        st.panel.rows[0].label = "Result";
        snprintf(st.panel.rows[0].value, sizeof(st.panel.rows[0].value), "%s", techchaseDefGradeName(grade));

        if (grade == kTcdGradeEscapedClean || grade == kTcdGradeEscapedTight)
        {
            st.panel.rows[1].label = "Escape";
            snprintf(st.panel.rows[1].value, sizeof(st.panel.rows[1].value), "%s +%uf",
                     techchaseDefToolName(tool), static_cast<unsigned>(gapFrames));
        }
        else
        {
            st.panel.rows[1].label = "Option";
            if (st.activeOption != kTcdOptNone)
            {
                snprintf(st.panel.rows[1].value, sizeof(st.panel.rows[1].value), "%s",
                         techchaseDefOptionName(st.activeOption));
            }
            else
            {
                snprintf(st.panel.rows[1].value, sizeof(st.panel.rows[1].value), "Missed Tech");
            }
        }

        st.panel.rows[2].label = "Streak";
        tcdFormatStreak(st.panel.rows[2].value, sizeof(st.panel.rows[2].value), st.streak, st.bestStreak);
    }

    static inline void tcdCommitResult(TechchaseDefState& st, u8 grade, u8 tool, u16 gapFrames,
                                       TechchaseDefOutput& out)
    {
        st.repsTotal++;
        st.lastGrade = grade;
        st.lastTool = tool;
        st.lastEscapeGap = gapFrames;

        if (grade == kTcdGradeEscapedClean)
        {
            st.cleanEscapes++;
            drillBumpStreak(st.streak, st.bestStreak);
        }
        else if (grade == kTcdGradeEscapedTight)
        {
            st.tightEscapes++;
            drillBumpStreak(st.streak, st.bestStreak);
        }
        else if (grade == kTcdGradeReGrabbed)
        {
            st.reGrabbedCount++;
            st.streak = 0u;
        }
        else
        {
            st.punishedCount++;
            st.streak = 0u;
        }

        tcdFreezePanelSnapshot(st, grade, tool, gapFrames);
        st.phase = kTcdResult;
        st.phaseTimer = 0u;
        out.completedThisFrame = 1u;
    }

    static inline u8 tcdResolveChaserStyle(TechchaseDefState& st, u8 requestedStyle)
    {
        if (requestedStyle == kTcdStyleMixup)
        {
            return static_cast<u8>(tcdNextRng(st.rng) % 3u);
        }
        return requestedStyle < kTcdStyleMixup ? requestedStyle : static_cast<u8>(kTcdStyleReactionGrab);
    }

    static inline void tcdEvaluateChaserAi(TechchaseDefState& st, const TechchaseDefInput& in,
                                           TechchaseDefChaserCmd& cmd)
    {
        static const float kGrabRange = 9.5f;
        static const float kAttackRange = 12.5f;

        cmd.active = 1u;
        cmd.intent = kTcdIntentIdle;
        cmd.resolvedStyle = st.resolvedStyle;
        cmd.reactionTarget = st.reactionDelay;
        cmd.reactionElapsed = st.reactionTimer;
        cmd.buttons = 0u;
        cmd.stickX = 0.0f;
        cmd.stickY = 0.0f;

        bool lyingDown = (in.hmnStatus == game::kStatusDownWait || in.hmnStatus == game::kStatusDownWaitContinue);
        if (in.cpuOutOfPlay != 0u || (st.activeOption == kTcdOptNone && !lyingDown))
        {
            return;
        }

        // Enforce human-realistic reaction delay (14f..22f, default 16f)
        // before committing any directional chase or punish input.
        if (st.reactionTimer < st.reactionDelay)
        {
            st.reactionTimer++;
            cmd.reactionElapsed = st.reactionTimer;
            return;
        }

        float chaseX = in.hmnX;
        if ((st.activeOption == kTcdOptRollLeft || st.activeOption == kTcdOptRollRight)
            && in.hmnStatus == game::kStatusPassiveFb
            && math::absf(in.hmnX - in.cpuX) > kGrabRange)
        {
            chaseX = st.targetX;
        }
        float dx = chaseX - in.cpuX;
        float absDx = math::absf(in.hmnX - in.cpuX);
        float toward = dx >= 0.0f ? 1.0f : -1.0f;
        bool facingTarget = (in.cpuLr * toward) >= 0.0f;

        // If P1 missed tech and stays lying flat, run in and attack (lying fighters cannot be grabbed).
        if (st.activeOption == kTcdOptNone && lyingDown)
        {
            if (absDx > kAttackRange)
            {
                cmd.intent = kTcdIntentChaseRun;
                cmd.stickX = toward;
            }
            else if (!facingTarget)
            {
                cmd.intent = kTcdIntentChaseRun;
                cmd.stickX = toward * 0.45f;
            }
            else if (in.cpuCanAct != 0u)
            {
                cmd.intent = kTcdIntentAttack;
                cmd.buttons = kTcdBtnAttack;
                cmd.stickX = 0.0f;
                cmd.stickY = -0.65f; // down-tilt / jab reset reliably connects on grounded prone hurtbox
            }
            else
            {
                cmd.intent = kTcdIntentWaitPunish;
            }
            return;
        }

        // Respect getup attack invulnerability/active hitbox before punishing.
        if (st.activeOption == kTcdOptGetupAttack && in.hmnStatus == game::kStatusDownStandAttack
            && st.waitPunishTimer < kTcdGetupAttackWaitExtra)
        {
            st.waitPunishTimer++;
            cmd.intent = kTcdIntentWaitPunish;
            if (absDx <= kAttackRange && in.cpuAirborne == 0u)
            {
                cmd.buttons = kTcdBtnGuard;
            }
            return;
        }

        if (st.resolvedStyle == kTcdStylePunishAttack)
        {
            if (absDx > kAttackRange)
            {
                cmd.intent = kTcdIntentChaseRun;
                cmd.stickX = toward;
            }
            else if (!facingTarget)
            {
                cmd.intent = kTcdIntentChaseRun;
                cmd.stickX = toward * 0.45f;
            }
            else if (in.cpuCanAct != 0u)
            {
                cmd.intent = kTcdIntentAttack;
                cmd.buttons = kTcdBtnAttack;
                cmd.stickX = toward * 0.65f;
            }
            else
            {
                cmd.intent = kTcdIntentWaitPunish;
            }
            return;
        }

        if (st.resolvedStyle == kTcdStyleDelayedRegrab)
        {
            if (absDx > kGrabRange)
            {
                cmd.intent = kTcdIntentChaseRun;
                cmd.stickX = toward;
            }
            else if (st.waitPunishTimer < kTcdDelayedRegrabExtra)
            {
                st.waitPunishTimer++;
                cmd.intent = kTcdIntentWaitPunish;
            }
            else if (!facingTarget)
            {
                cmd.intent = kTcdIntentChaseRun;
                cmd.stickX = toward * 0.45f;
            }
            else if (in.cpuCanAct != 0u)
            {
                cmd.intent = kTcdIntentGrab;
                cmd.buttons = kTcdBtnGrab;
            }
            else
            {
                cmd.intent = kTcdIntentWaitPunish;
            }
            return;
        }

        // Default: Reaction Grab.
        if (absDx > kGrabRange)
        {
            cmd.intent = kTcdIntentChaseRun;
            cmd.stickX = toward;
        }
        else if (!facingTarget)
        {
            cmd.intent = kTcdIntentChaseRun;
            cmd.stickX = toward * 0.45f;
        }
        else if (in.cpuCanAct != 0u)
        {
            cmd.intent = kTcdIntentGrab;
            cmd.buttons = kTcdBtnGrab;
        }
        else
        {
            cmd.intent = kTcdIntentWaitPunish;
        }
    }

    static inline bool tcdIsLaunchOrVulnerable(s16 s)
    {
        return tcIsVulnerableStatus(s)
               || techInRange(s, game::kStatusDamageFly, game::kStatusDamageFlyRoll);
    }

    static inline void techchaseDefStep(TechchaseDefState& st, const TechchaseDefConfig& rawCfg,
                                        const TechchaseDefInput& in, TechchaseDefOutput& out)
    {
        memset(&out, 0, sizeof(out));
        TechchaseDefConfig cfg = rawCfg;
        techchaseDefSanitizeConfig(cfg);
        st.reactionDelay = cfg.reactionDelay;

        // Tick frozen Panel B hold countdown cleanly without clearing across fails/resets.
        if (st.panel.valid != 0u && st.panel.holdFrames > 0u)
        {
            st.panel.holdFrames--;
        }

        if (in.manualResetEdge != 0u)
        {
            tcdClearRepTransient(st);
            st.awaitingManualReset = 0u;
            st.phase = kTcdReset;
            st.phaseTimer = 1u;
            out.phase = st.phase;
            out.requestReset = 1u;
            out.suppressMask = kTcdSuppressAllReset;
            return;
        }

        switch (st.phase)
        {
        case kTcdIdle:
            if (in.stageReady != 0u && st.awaitingManualReset == 0u)
            {
                techchaseDefStartRep(st);
                out.suppressMask = kTcdSuppressAllReset;
            }
            break;

        case kTcdStage:
            out.suppressMask = kTcdSuppressAllReset;
            if (in.hmnOutOfPlay != 0u || in.cpuOutOfPlay != 0u)
            {
                break;
            }
            if (st.phaseTimer < 255u)
            {
                st.phaseTimer++;
            }
            if (in.stageReady != 0u || st.phaseTimer >= 30u)
            {
                st.phase = kTcdLaunch;
                st.phaseTimer = 0u;
                st.resolvedStyle = tcdResolveChaserStyle(st, cfg.chaserStyle);
                out.requestLaunch = 1u;
            }
            break;

        case kTcdLaunch:
        {
            if (in.hmnOutOfPlay != 0u || in.cpuOutOfPlay != 0u)
            {
                st.phase = kTcdReset;
                st.phaseTimer = 1u;
                out.requestReset = 1u;
                out.suppressMask = kTcdSuppressAllReset;
                break;
            }
            bool enteredVuln = tcdIsLaunchOrVulnerable(in.hmnStatus);
            const int evN = in.hmnEventCount < kTechMaxEvents
                                ? static_cast<int>(in.hmnEventCount)
                                : kTechMaxEvents;
            for (int i = 0; i < evN && !enteredVuln; i++)
            {
                if (tcdIsLaunchOrVulnerable(in.hmnEvents[i].status))
                {
                    enteredVuln = true;
                }
            }
            if (enteredVuln)
            {
                st.phase = kTcdChase;
                st.phaseTimer = 0u;
                st.reactionTimer = 0u;
                st.waitPunishTimer = 0u;
                st.sawPostLaunchTechOrAct = tcIsKnockdownOrTech(in.hmnStatus) ? 1u : 0u;
            }
            else
            {
                out.requestLaunch = 1u;
                if (++st.phaseTimer >= kTcdLaunchTimeoutFrames)
                {
                    st.phase = kTcdReset;
                    st.phaseTimer = 1u;
                    out.requestReset = 1u;
                    out.suppressMask = kTcdSuppressAllReset;
                }
            }
            break;
        }

        case kTcdChase:
        {
            if (in.hmnOutOfPlay != 0u || in.cpuOutOfPlay != 0u)
            {
                st.phase = kTcdReset;
                st.phaseTimer = 1u;
                out.requestReset = 1u;
                out.suppressMask = kTcdSuppressAllReset;
                break;
            }

            if (st.phaseTimer < 255u)
            {
                st.phaseTimer++;
            }

            const int evN = in.hmnEventCount < kTechMaxEvents
                                ? static_cast<int>(in.hmnEventCount)
                                : kTechMaxEvents;

            // 1. Observe P1's actual tech/getup option and intra-frame events.
            // Ignore launch DamageFly statuses until P1 has actually entered
            // knockdown/tech so authentic hitstun knockdown launches never
            // false-grade Punished on the transition frame.
            bool seenPost = (st.sawPostLaunchTechOrAct != 0u);
            bool sawReGrab = false;
            bool sawReCatch = false;
            bool sawKdTech = tcIsKnockdownOrTech(in.hmnStatus);
            u8 escTool = kTcToolNone;

            for (int i = 0; i < evN; i++)
            {
                s16 es = in.hmnEvents[i].status;
                s16 mk = (es == in.hmnStatus && in.hmnMotionKind != -1)
                             ? in.hmnMotionKind
                             : in.hmnEvents[i].motionKind;
                if (st.activeOption == kTcdOptNone)
                {
                    u8 opt = tcdClassifyP1Option(es, mk, in.hmnLr, in.hmnVx);
                    if (opt != kTcdOptNone)
                    {
                        st.activeOption = opt;
                        st.optionSeenFrame = in.frame;
                        st.reactionTimer = 0u;
                        st.sawPostLaunchTechOrAct = 1u;
                        seenPost = true;
                        float rollShift = (opt == kTcdOptRollRight) ? 24.0f
                                          : ((opt == kTcdOptRollLeft) ? -24.0f : 0.0f);
                        float estX = in.hmnX + rollShift;
                        if (in.floorRight > in.floorLeft + 8.0f)
                        {
                            estX = math::clampf(estX, in.floorLeft + 4.0f, in.floorRight - 4.0f);
                        }
                        st.targetX = estX;
                    }
                }
                if (tcIsKnockdownOrTech(es))
                {
                    sawKdTech = true;
                    seenPost = true;
                }
                if (seenPost && tcdIsReGrabStatus(es))
                {
                    sawReGrab = true;
                }
                if (seenPost && tcIsReCatchStatus(es))
                {
                    sawReCatch = true;
                }
                if (escTool == kTcToolNone)
                {
                    escTool = tcClassifyEscapeTool(es);
                }
            }

            if (st.activeOption == kTcdOptNone)
            {
                u8 opt = tcdClassifyP1Option(in.hmnStatus, in.hmnMotionKind, in.hmnLr, in.hmnVx);
                if (opt != kTcdOptNone)
                {
                    st.activeOption = opt;
                    st.optionSeenFrame = in.frame;
                    st.reactionTimer = 0u;
                    st.sawPostLaunchTechOrAct = 1u;
                    seenPost = true;
                    float rollShift = (opt == kTcdOptRollRight) ? 24.0f
                                      : ((opt == kTcdOptRollLeft) ? -24.0f : 0.0f);
                    float estX = in.hmnX + rollShift;
                    if (in.floorRight > in.floorLeft + 8.0f)
                    {
                        estX = math::clampf(estX, in.floorLeft + 4.0f, in.floorRight - 4.0f);
                    }
                    st.targetX = estX;
                }
            }
            if (sawKdTech)
            {
                st.sawPostLaunchTechOrAct = 1u;
                seenPost = true;
            }
            if (seenPost && tcdIsReGrabStatus(in.hmnStatus))
            {
                sawReGrab = true;
            }
            if (seenPost && tcIsReCatchStatus(in.hmnStatus))
            {
                sawReCatch = true;
            }

            // If P1 jumped/wiggled out of airborne tumble before entering
            // knockdown/tech, cleanly reset the rep without penalizing streak.
            if (st.sawPostLaunchTechOrAct == 0u && !tcdIsLaunchOrVulnerable(in.hmnStatus))
            {
                tcdClearRepTransient(st);
                st.phase = kTcdReset;
                st.phaseTimer = 1u;
                out.requestReset = 1u;
                out.suppressMask = kTcdSuppressAllReset;
                break;
            }

            // 2. Detect P1's first actionable frame AFTER entering and exiting knockdown/tech.
            // Never latch while still in airborne tumble/knockback or lying down (DownWait),
            // even though Brawl reports canAct() == true in those vulnerable states.
            if (st.p1ActionableSeen == 0u && st.sawPostLaunchTechOrAct != 0u && in.hmnHitstun <= 0
                && !tcdIsLaunchOrVulnerable(in.hmnStatus))
            {
                st.p1ActionableSeen = 1u;
                st.firstActionableFrame = in.frame;
            }

            // 3. Grade escape vs re-grab vs punish once past initial launch tumble.
            if (st.sawPostLaunchTechOrAct != 0u)
            {
                if (sawReGrab)
                {
                    tcdCommitResult(st, kTcdGradeReGrabbed, kTcToolNone, 0u, out);
                    break;
                }
                if (sawReCatch || (in.hmnHitstun > 0 && !tcIsKnockdownOrTech(in.hmnStatus)))
                {
                    tcdCommitResult(st, kTcdGradePunished, kTcToolNone, 0u, out);
                    break;
                }
            }

            if (st.p1ActionableSeen != 0u)
            {
                if (escTool == kTcToolNone)
                {
                    escTool = tcClassifyEscapeTool(in.hmnStatus);
                }
                // Holding Shield does not escape Grab or Delayed Regrab; Delayed Regrab
                // also holds off grading frame-1 Spotdodge until its delayed grab resolves.
                if (escTool == kTcToolShield && st.resolvedStyle != kTcdStylePunishAttack)
                {
                    escTool = kTcToolNone;
                }
                else if (escTool == kTcToolSpotdodge && st.resolvedStyle == kTcdStyleDelayedRegrab
                         && st.waitPunishTimer < kTcdDelayedRegrabExtra)
                {
                    escTool = kTcToolNone;
                }
                if (escTool != kTcToolNone)
                {
                    u32 diff = in.frame >= st.firstActionableFrame
                                   ? (static_cast<u32>(in.frame) - static_cast<u32>(st.firstActionableFrame))
                                   : 0u;
                    u16 gap = diff > 65535u ? static_cast<u16>(65535u) : static_cast<u16>(diff);
                    u8 grade = (gap <= kTcdEscapeCleanMaxGap)
                                   ? static_cast<u8>(kTcdGradeEscapedClean)
                                   : static_cast<u8>(kTcdGradeEscapedTight);
                    tcdCommitResult(st, grade, escTool, gap, out);
                    break;
                }
                u32 waitDiff = in.frame >= st.firstActionableFrame
                                   ? (static_cast<u32>(in.frame) - static_cast<u32>(st.firstActionableFrame))
                                   : static_cast<u32>(kTcEscapeTimeoutFrames);
                if (waitDiff >= static_cast<u32>(kTcEscapeTimeoutFrames))
                {
                    if (math::absf(in.hmnX - in.cpuX) > 16.5f)
                    {
                        tcdCommitResult(st, kTcdGradeEscapedTight, kTcToolDash,
                                        static_cast<u16>(kTcEscapeTimeoutFrames), out);
                    }
                    else
                    {
                        tcdCommitResult(st, kTcdGradePunished, kTcToolNone,
                                        static_cast<u16>(kTcEscapeTimeoutFrames), out);
                    }
                    break;
                }
            }
            else if (st.phaseTimer >= kTcdChaseTimeoutFrames)
            {
                tcdCommitResult(st, kTcdGradePunished, kTcToolNone, 0u, out);
                break;
            }

            // 4. Step human-realistic CPU Chaser AI controller.
            tcdEvaluateChaserAi(st, in, out.chaser);
            break;
        }

        case kTcdResult:
            if (++st.phaseTimer >= kTcdResultHoldFrames)
            {
                if (cfg.autoReset != 0u)
                {
                    tcdClearRepTransient(st);
                    st.phase = kTcdReset;
                    st.phaseTimer = 1u;
                    out.requestReset = 1u;
                    out.suppressMask = kTcdSuppressAllReset;
                }
                else
                {
                    tcdClearRepTransient(st);
                    st.awaitingManualReset = 1u;
                    st.phase = kTcdIdle;
                }
            }
            break;

        case kTcdReset:
            if (st.phaseTimer == 0u)
            {
                out.requestReset = 1u;
            }
            out.suppressMask = kTcdSuppressAllReset;
            if (++st.phaseTimer >= kTcdResetPulseFrames || in.stageReady != 0u)
            {
                techchaseDefStartRep(st);
            }
            break;

        default:
            st.phase = kTcdIdle;
            break;
        }

        out.phase = st.phase;
    }
}
}
