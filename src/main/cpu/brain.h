#pragma once

#include <types.h>

#include "main/cpu/cpu_settings.h"
#include "main/cpu/cue.h"
#include "main/cpu/tech_logic.h"
#include "main/game/status_ids.h"
#include "shared/pplus_addrs.h"
#include "shared/telemetry.h"

namespace tm {
namespace cpu {
    // Weighted CPU recording slot chance across slots 0..5 (cpuChance) and
    // slots 6..11 (cpuChanceExt). Avoids reading past cpuChance[6].
    static inline u8 cpuRecordSlotWeight(const u8 cpuChance[6], const u8 cpuChanceExt[6], int slot)
    {
        if (slot < 0 || slot >= 12)
        {
            return 0u;
        }
        return slot < 6 ? cpuChance[slot] : cpuChanceExt[slot - 6];
    }

    // Pure CPU state-machine helpers shared with host unit tests.
    static inline bool shieldHitRefreshed(int status, int hitlag, int prevHitlag, int shieldStun, int prevShieldStun,
                                          int prevStatus, bool guardReentry = false)
    {
        return status == game::kStatusGuardDamage
               && (guardReentry || hitlag > prevHitlag || shieldStun > prevShieldStun
                   || prevStatus != game::kStatusGuardDamage);
    }

    // True when a frame represents a genuine hit/block interruption (victim damage
    // hitlag, refreshed Guard_Damage shield hit, hitstun increase, or a handed
    // recording hit). Attacker hitlag (damageHitlag == false) and ordinary
    // shielding (Guard_On / Guard) return false so active counter playback stays intact.
    static inline bool cpuNewHitTriggered(bool handed, bool havePrev, bool damageHitlag, int hitlag, int prevHitlag,
                                          bool prevDamageHitlag, bool noReaction, int status, int shieldStun,
                                          int prevShieldStun, int prevStatus, int hitstun, int prevHitstun,
                                          bool isGrabbed, bool guardReentry = false)
    {
        bool damageLag = damageHitlag && (hitlag > prevHitlag || !prevDamageHitlag) && !noReaction;
        bool shieldLag = shieldHitRefreshed(status, hitlag, prevHitlag, shieldStun, prevShieldStun, prevStatus,
                                            guardReentry);
        return handed || (havePrev && (damageLag || shieldLag || hitstun > prevHitstun) && !isGrabbed);
    }

    static inline bool canSpoofWallTech(bool onCliff, bool hasFloor, const CpuOptions& c, s32 now, s32 techFrom)
    {
        if (onCliff || hasFloor || c.tech == kTechNone || c.techTrap != kTrapOff)
        {
            return false;
        }
        if (c.tech == kTechRandom && (c.techChance[0] | c.techChance[1] | c.techChance[2]) == 0
            && c.techChance[3] > 0)
        {
            return false;
        }
        return now >= techFrom;
    }

    // Frame number that the next game step's Brain::next() will observe from
    // game::trackerFrame(), accounting for owed render hand-over and pending
    // savestate hand-over frames (docs/internals.md, "Frame hand-over").
    static inline s32 nextTrackerStep(s32 frame, bool owed, bool pending)
    {
        return frame + (owed ? 1 : 0) + (pending ? 1 : 0);
    }

    // Rebases a non-negative tracker frame timestamp across a savestate load;
    // negative sentinels (-1000, kCueAsap/-1) are preserved untouched.
    static inline void rebaseFrame(s32& frame, s32 delta)
    {
        if (frame >= 0)
        {
            frame += delta;
        }
    }

    static inline void rebaseCueFrames(u8 state, s32& frame, s32& start, s32 delta)
    {
        if (state != kCueNone)
        {
            rebaseFrame(frame, delta);
            if (state >= kCueRunning)
            {
                rebaseFrame(start, delta);
            }
        }
    }

    static inline void resetActionState(int& state, bool& shieldKind, int& powershield, int nextState)
    {
        state = nextState;
        shieldKind = false;
        powershield = 0;
    }

    static inline void resetActionState(int& state, bool& shieldKind, int& powershield, int& playSlot, int nextState)
    {
        resetActionState(state, shieldKind, powershield, nextState);
        playSlot = -1;
    }

    // True on fresh entry into a footstool victim animation (0x6E..0x71)
    // without a damage hit (footstool sets neither damageHitlag nor hitstun > 0).
    static inline bool cpuFootstoolEntered(int status, int prevStatus, bool newHit)
    {
        return isFootstoolVictimStatus(status) && !isFootstoolVictimStatus(prevStatus) && !newHit;
    }

    // True when an early exit out of Brain::counter()/start()/startPlay() must
    // still emit holdShield(out) so a shielding CPU never drops guard for 1f
    // (triggering 15f Guard_Off). waitingToAct covers !takeable retries across
    // all behaviors; terminal exits (disabled/empty/none) keep shield held only
    // when Behavior is Shield.
    static inline bool cpuCounterBailHoldShield(bool shieldKind, u8 behavior, bool waitingToAct)
    {
        return shieldKind && (waitingToAct || behavior == kBehaviorShield);
    }

    // True when Combo Lab's Combo Escape owns post-hitstun responses instead of
    // CPU Options > Counters. Covers all non-Counter escape modes (including
    // None) even when Auto-Reset (fixPosition) is Off.
    static inline bool cpuComboEscapeActive(bool shieldKind, u8 comboEnabled, u8 recoveryTrainer, bool useCpuCounters)
    {
        return !shieldKind && comboEnabled != 0 && recoveryTrainer == 0 && !useCpuCounters;
    }

    // True while a CPU in kCounter must NOT be aborted into offstage/airborne
    // recovery routing: grounded, still in hitlag/hitstun (e.g. On CPU Hit
    // handover during airborne Damage_Air), in a footstool victim animation, or
    // executing/pending a counter script or playback slot.
    static inline bool cpuCounterActiveWork(bool inCounterState, bool air, int hitlag, int hitstun, bool hasScript,
                                            bool hasPending, int playSlot, bool footstool = false)
    {
        return inCounterState
               && (!air || hitlag > 0 || hitstun > 0 || footstool || hasScript || hasPending || playSlot >= 0);
    }

    // Per-frame CPU shield upkeep decision matching HMN stepPlayerShield:
    // once a shield hit lands (Guard_Damage), Until Hit stops refilling until
    // the fighter actually drops guard (!inGuard), never refilling mid-hold
    // when kAfter returns to kIdle while Guard stays held.
    static inline bool stepCpuShield(u8 mode, int status, bool& shieldHit, bool guardHit = false)
    {
        bool inGuard = status == game::kStatusGuardOn || status == game::kStatusGuard
                       || status == game::kStatusGuardDamage;
        if (!inGuard)
        {
            shieldHit = false;
        }
        else if (status == game::kStatusGuardDamage || guardHit)
        {
            shieldHit = true;
        }
        return mode == kShieldsOn || (mode == kShieldsUntilHit && !shieldHit);
    }

    // True when a curated mode (drillBits & 1) or General Lab proximity aid
    // (drillBits & 128) may drive the CPU this frame. Curated modes always
    // preempt; General Lab proximity triggers yield while Brain has active
    // hit/shield/grab/tech/counter/delay/script/recording/cue/recovery work.
    static inline bool cpuCanPreemptForExtra(u32 drillBits, bool isIdle, bool hasScript, bool hasPending,
                                             int playSlot, u8 cueState, bool cueHold, bool recovering)
    {
        if ((drillBits & 1u) != 0u)
        {
            return true;
        }
        if ((drillBits & 128u) == 0u)
        {
            return false;
        }
        return isIdle && !hasScript && !hasPending && playSlot < 0 && cueState == kCueNone && !cueHold && !recovering;
    }

    // Matches Brain::counterChoice: Advanced Counter hit logic only disables a
    // playback handover hit when Multi-Reversal is Off.
    static inline bool cpuPlaybackHitCounterDisabled(u8 multiReversal, int hits, u8 hitLogic)
    {
        return multiReversal == 0 && hits >= 1 && hits <= kAdvancedHits && hitLogic == kLogicDisable;
    }

    // Spread modes for Combo Lab's Escape Delay / Random Delay session knobs.
    enum {
        kComboEscRandOff = 0,
        kComboEscRand1f = 1, // +-1f
        kComboEscRand2f = 2, // +-2f
        kComboEscRand3f = 3, // +-3f
        kComboEscRand5f = 4, // +-5f
        kComboEscRandCount = 5,
        kComboEscDelayMax = 15
    };

    static inline int comboEscapeRandomSpread(u8 spreadMode)
    {
        static const u8 kSpread[kComboEscRandCount] = {0u, 1u, 2u, 3u, 5u};
        return spreadMode < kComboEscRandCount ? static_cast<int>(kSpread[spreadMode]) : 0;
    }

    // Resolves one per-attempt Combo Lab escape delay uniformly in
    // [max(0, baseDelay - spread), min(99, baseDelay + spread)].
    static inline int resolveComboEscapeDelay(int baseDelay, u8 spreadMode, u32 rnd)
    {
        int base = baseDelay < 0 ? 0 : (baseDelay > 99 ? 99 : baseDelay);
        int spread = comboEscapeRandomSpread(spreadMode);
        if (spread <= 0)
        {
            return base;
        }
        int lo = base - spread;
        if (lo < 0)
        {
            lo = 0;
        }
        int hi = base + spread;
        if (hi > 99)
        {
            hi = 99;
        }
        int span = hi - lo + 1;
        return lo + static_cast<int>(rnd % static_cast<u32>(span));
    }

    // Resolves the total Combo Lab post-hitstun escape delay (base Counter Delay
    // + Combo Lab Escape Delay +- Random Delay). Always 0 when Combo Escape is None.
    static inline int cpuComboEscapeDelay(int baseDelay, int comboEscBase, u8 comboEscRand, bool isEscapeNone, u32 rnd)
    {
        if (isEscapeNone)
        {
            return 0;
        }
        if (comboEscBase > 0 || comboEscRand > 0u)
        {
            return resolveComboEscapeDelay(baseDelay + comboEscBase, comboEscRand, rnd);
        }
        return baseDelay < 0 ? 0 : (baseDelay > 99 ? 99 : baseDelay);
    }

    struct OpponentCandidate {
        int entryId;
        int playerNo;
        bool human;
        bool outOfPlay;
        bool sameTeam;
        float x;
    };

    // 4P-aware opponent X selector:
    // (1) recent in-play attacker, (2) nearest in-play non-teammate human,
    // (3) nearest in-play non-teammate fighter, (4) nearest any other fighter.
    static inline float selectOpponentX(const OpponentCandidate* cands, int n, int selfEntryId,
                                        int recentAttackerEntryId, float selfX, float fallback)
    {
        if (cands == NULL || n <= 0)
        {
            return fallback;
        }
        if (recentAttackerEntryId >= 0)
        {
            for (int i = 0; i < n; i++)
            {
                if (cands[i].entryId == recentAttackerEntryId && cands[i].entryId != selfEntryId && !cands[i].outOfPlay
                    && !cands[i].sameTeam)
                {
                    return cands[i].x;
                }
            }
        }
        for (int pass = 0; pass < 3; pass++)
        {
            int best = -1;
            float bestDist = 0.0f;
            for (int i = 0; i < n; i++)
            {
                const OpponentCandidate& c = cands[i];
                if (c.entryId == selfEntryId)
                {
                    continue;
                }
                if (pass == 0 && (c.outOfPlay || c.sameTeam || !c.human))
                {
                    continue;
                }
                if (pass == 1 && (c.outOfPlay || c.sameTeam))
                {
                    continue;
                }
                float dx = c.x - selfX;
                float dist = dx < 0.0f ? -dx : dx;
                if (best < 0 || dist < bestDist)
                {
                    best = i;
                    bestDist = dist;
                }
            }
            if (best >= 0)
            {
                return cands[best].x;
            }
        }
        return fallback;
    }
}
}

#ifndef TM_CPU_BRAIN_PURE_ONLY
#ifndef TM_OPTIONS_CPP_INTERNAL
#error "Include from main/cpu/options.cpp only"
#endif

// Internal header factored out of main/cpu/options.cpp so domain sections
// (options_di_sdi.hpp, options_tech.hpp, options_counters.hpp) share Brain
// without breaking single-TU -ipa file optimization or Brain's exact layout.
#include <ft/ft_entry.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/work/so_work_manage_module_impl.h>

#include "main/cpu/actions.h"
#include "main/cpu/clatter_logic.h"
#include "main/cpu/cpu_settings.h"
#include "main/cpu/cue.h"
#include "main/cpu/di_logic.h"
#include "main/cpu/driver.h"
#include "main/cpu/lab_data.h"
#include "main/cpu/ledge_logic.h"
#include "main/cpu/options.h"
#include "main/cpu/shffl_core.h"
#include "main/cpu/tech_logic.h"
#include "main/cpu/view.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/match.h"
#include "main/game/tracker.h"
#include "main/settings.h"
#include "shared/game/frame.h"
#include "shared/game/heap.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/game/status_ids.h"
#include "shared/game/stick.h"
#include "shared/math_util.h"

namespace tm {
namespace cpu {
    using namespace button;

    enum State {
        kIdle,       // the Behavior option
        kHit,        // hitlag (smash DI, then trajectory DI), then hitstun
        kShieldStun, // hit on shield: guard held until the stun ends
        kDown,       // missed tech: the Get Up option
        kCounter,    // counting actionable frames, then the counter action
        kAfter,      // the counter's script, then back to idle once grounded
        kTechFall,   // no air counter: falling in tumble, tech on landing
        kGrabbed,    // held: Grab Escape, then a counter after the release
        kClatter     // non-grab clatter (Bury/Ice/FuraFura/Sleep): Clatter Escape
    };

    enum {
        // Tech window, leads and gap (params 23052/23053, not checked here):
        // docs/internals.md, "CPU tech timing".
        kTechLead = 5,
        kTechLeadEarly = 15,
        kTechGap = 41,
        // Tech trap window inside P+'s 40-frame tech lockout.
        kTrapEarly = 24,
        // Frames after hitlag the trajectory DI stick is still held.
        kDiHold = 3,
        kMaxWait = 30,
        // Shield tilt ramp: a stick pushed in one frame, or over 6, rolls or
        // spotdodges; over 8 it tilts (observed; character not recorded).
        kTiltRamp = 12,
        // Missed tech ground wait before re-rolling (0.3 s).
        kMissTechWait = 18,
        // Grab-escape mash frequency tiers, percent of frames.
        kMashChanceMedium = 40,
        kMashChanceHigh = 65,
        // Perfect Shield: guard hold frames when no reflect/hit arrives.
        kPowershieldHold = 6,
        kRayDown = 400,
        kRecordSlots = 12,
        kMaxFlight = 150, // frames of flight Survival looks at
        kTechSoundId = 0  // snd_se_system_cursor
    };

    static const float kMoveSpeed = 1.6f;    // Move CPU speed per frame
    static const float kFastfallJump = 0.3f; // fall speed gained in one frame by a fastfall

    enum {
        // Common float parameter p at kParams + 4p: id 3233 is 0x80B88440, P+'s
        // Max Shield Strength (Source/Injects/Fighter/Constants.asm:36-37).
        kParams = addrs::rel::kFtCommonParamBase,
        kParamDiAngle = 3290,
        kParamDecay = 3294,
        kParamRollStick = 3198,
        kParamWiggleStick = 3299
    };

    static float param(int id, float fallback)
    {
        u32 base = game::code_probe::relSectionAddr(addrs::rel::kModSoraMelee, 6u, addrs::rel::kSoraMeleeBss, kParams);
        u32 addr = base + static_cast<u32>(4 * id);
        if (base == 0u || !game::isRamWord(reinterpret_cast<const void*>(addr)))
        {
            return fallback;
        }
        float v = *reinterpret_cast<const float*>(addr);
        return v > 0.0f && v < 2.0f ? v : fallback;
    }

    static inline float length(float x, float y)
    {
        return game::stickRoot(x * x + y * y);
    }

    static const CpuOptions& opts()
    {
        return main::settings().cpu.options;
    }

    // Driven while CPU Control is Lab and Training's own CPU option is not
    // Control (a controller drives the CPU then).
    static bool s_portChanged[kMaxSlots];

    static bool labControl(const Owner& who)
    {
        // Controlled By sets the type Training's Control option sets (it is
        // ours then, not Training's).
        bool ours = who.playerNo >= 0 && who.playerNo < kMaxSlots && s_portChanged[who.playerNo];
        return opts().control == kControlLab && (!who.trainingControl || ours);
    }

    struct Handed {
        s32 frame;
        bool counter;
        int hits;
    };
    enum { kHandFrames = 2 };
    struct PlaybackSeen {
        s32 frame;
        int hitlag, hitstun, status;
        int hits;
    };

    struct Cue {
        u8 state; // CueState
        s8 list;
        u8 index;
        bool hold;
        bool repeat;
        u8 holdRef;
        u16 holdButtons;
        s32 frame; // kCueAsap or the frame to start on
        s32 start; // the frame its first input was written in
        float holdX, holdY;
        const Action* custom; // cueAction's own action (NULL: the list's)
    };

#if TM_TEST_TELEMETRY
    struct CueTestBlock {
        u32 magic;      // 0x00 kCueTestMagic
        u32 generation; // 0x04
        s32 playerNo;   // 0x08
        u32 op;         // 0x0C CueTestOp
        s32 list;       // 0x10
        s32 index;      // 0x14
        s32 delay;      // 0x18 0: as soon as it can; n: the nth frame from the one the op runs in
        u32 buttons;    // 0x1C hold
        float x, y;     // 0x20 hold
        u32 ref;        // 0x28 hold
        // Written by the module:
        u32 seen;    // 0x2C the generation that ran
        s32 opFrame; // 0x30 the frame it ran in
        s32 state;   // 0x34 cueState
        s32 start;   // 0x38 cueStart
    };
    enum { kCueTestMagic = 0x544D4355 }; // "TMCU"
    enum CueTestOp { kOpCue = 1, kOpCancel, kOpHold, kOpHoldRepeat, kOpRelease };
#endif

    struct OptionsAux {
        Handed handed[kMaxSlots];
        PlaybackSeen playbackSeen[kMaxSlots];
        Cue cues[kMaxSlots];
#if TM_TEST_TELEMETRY
        CueTestBlock cueTest;
#endif
    };

    static OptionsAux* s_aux = NULL;
    static SlotFrame s_slotFrame = NULL;

    static u32 cpuRnd();
    static int cpuRndBelow(int n);
    static int cpuWeighted(const u8* w);
    static void restorePort(int playerNo, bool updatePatch = true);

    static Cue* cueOf(int playerNo)
    {
        return s_aux != NULL && playerNo >= 0 && playerNo < kMaxSlots ? &s_aux->cues[playerNo] : NULL;
    }

    static bool downStatus(int s) { return isDownStatus(s); }
    static bool slipTechStatus(int s) { return isSlipTechStatus(s); }
    static bool passiveStatus(int s) { return s == game::kStatusPassive || s == game::kStatusPassiveFb; }
    static bool tumbleStatus(int s) { return isTumbleOrFootstoolFall(s); }

    static bool cliffStatus(int s) { return s >= game::kStatusCliffCatchMove && s <= game::kStatusCliffJump3; }

    static bool guardStatus(int s)
    {
        return s == game::kStatusGuardOn || s == game::kStatusGuard || s == game::kStatusGuardDamage;
    }

    // LA-Basic[90] (0x1000005A): P+'s 7-frame L-Cancel window (Source/Project+/L-Cancel.asm:49,98,146,188).
    static int readLCancelTimer(Fighter* fighter)
    {
        enum { kLCancelTimer = 0x1000005A };
        const soModuleEnumeration* m = game::fighterModules(fighter);
        if (m == NULL || !game::isRam(m->m_workManageModule))
        {
            return 0;
        }
        return m->m_workManageModule->getInt(kLCancelTimer);
    }

    // ---- the state machine ------------------------------------------------------

    class Brain : public Source {
    public:
        static void* operator new(size_t, void* p) { return p; }
        static void operator delete(void*, void*) {}

        int slot;
        int player;      // the player driven last
        bool noReaction; // set on the CPU: undone when the option goes off (not by reset)
        int state;
        bool shieldKind;    // the counter follows a hit on shield
        bool shieldHit;     // main fighter's shield was hit since guard was last dropped
        bool nanaShieldHit; // partner's shield was hit since guard was last dropped
        int hits;           // hits taken since the CPU was last idle
        bool havePrev;
        int prevHitlag, prevHitstun, prevShieldStun, prevStatus;
        bool prevDamageHitlag;
        float prevVy;
        float airVy;
        bool prevAir;
        // trajectory, smash and automatic smash DI for the current hit
        float tdiX, tdiY, sdiX, sdiY, asdiX, asdiY;
        bool haveAsdi;
        int diKind; // the Tdi the hit's trajectory DI follows (Random resolved)
        u32 diRoll; // per-hit RNG seed for Slight Random DI
        int sdiDone, hitlagFrame, afterHitlag;
        // teching
        int tech;
        bool techChosen, techPressed;
        // Hitstun ended in tumble just before the landing (kHit -> kTechFall):
        // the counter still runs if the fall is not a tumble after all.
        bool counterIfNoTumble;
        u32 preTechRoll;
        float groundY, gravity;
        bool groundKnown;
        s32 lastPress;  // the frame of the CPU's last guard press (any)
        s32 techFrom;   // no tech press before this frame (Simulate Tech Trap)
        bool trapPress; // Simulate Tech Trap Latest: press guard now
        // getting up
        int getup;
        int downFrames;
        int missWait;
        // countering
        int actionable;
        bool counterAir;
        // the script being played
        const Step* script;
        int playSlot; // Play Slot N: the recording slot played (-1: none)
        u32 playFrame;
        const Action* pending; // the counter action until it has started
        int tries;
        int stepFrames;
        bool scriptHeld; // a release frame was put in front of it
        bool scriptAirStarted;
        Step shfflBuf[kMaxShfflSteps];
        float randomSide;
        // shield
        int tiltFrames;
        int powershield; // frames guard has been held for a perfect shield
        // grabs
        bool mashFlip;
        // Freeze CPU
        bool frozen;
        int frozenStatus;
        u32 freezeGen;
        // Move CPU
        bool placed;
        s8 comboEscDelayPicked; // latched per escape attempt (-1 = not rolled yet)
        float moveX, moveY;
        bool techSounded;
        bool recovering;
        LedgeState ledgeState;

        void reset();

        virtual bool wants(const Owner& who);
        virtual void released(const Owner& who);
        virtual bool next(const Owner& who, const Frame& produced, Frame& out);

    private:
        friend void optionsAttach();
        friend void optionsPrepareSwap(bool, int);
        friend void optionsResetSlot(int);
        friend void optionsResetAll();
        friend void syncMoveTarget(const Fighter*, float, float);
        friend void cueReset(int);
        friend s32 techReady(int);
        friend void cueCancel(int);
        friend bool optionsDi(int, float&, float&);
        friend void optionsSaved(int);
        friend void optionsLoaded(int);
        friend void optionsClaim(const Owner&);

        void noReactionOn(const Owner& who, bool on);

        float toward; // +1 if the opponent is to the right
        float oppDist;
        View v;
        Fighter* f;

        void stick(Frame& out, float x, float y, int ref);
        void enterIdle(Frame& out, const Owner& who);
        void enterDown(Frame& out, const Owner& who);
        void enterCounter(Frame& out, const Owner& who);
        void holdShield(Frame& out);
        void clearAction(int nextState);
        void startScript(const Step* steps, bool again = false);
        bool reached(int until) const;
        bool runPlay(Frame& out);
        int randomSlot();
        bool runScript(Frame& out);

        struct Flight {
            const float* zones;
            float accel, maxFall;
            float sin, cos, decay;
        };

        float survivalTurn(float kx, float ky, float len) const;
        float flight(const Flight& fl, float kx, float ky, float len, float turn) const;
        void relativeDi();
        static bool dirStick(int code, float away, float& x, float& y);
        static void stepKb(float& kx, float& ky, float& kl, float decay, float& gy, float accel, float maxFall);
        static void setBodiesMotion(int entryId, Fighter* main, float rate);
        void chooseDi(const CpuOptions& c);
        void hitlag(Frame& out, const CpuOptions& c);
        void chooseTech(const Owner& who);
        int framesToSurface(int lead, float lift, int mode);
        int framesToLand(int lead = kTechLead, float lift = 0.0f, bool fallbackGround = true)
        {
            return framesToSurface(lead, lift, fallbackGround ? 1 : 0);
        }
        int framesToWall(int lead, float lift) { return framesToSurface(lead, lift, 2); }
        float ecbLift() const;
        void techInput(Frame& out, const Owner& who, bool allowStick = true);
        void getupInput(Frame& out, const Owner& who);
        bool held(Frame& out, const Owner& who);
        void idle(Frame& out, const Owner& who);
        bool counterChoice(const CpuOptions& c, int list, int& index, int& delay) const;
        int resolve(int list, int index, int ftKind);
        bool justOut() const;
        void counter(Frame& out, const Owner& who);
        bool takeable(const Action* a, bool airNow, bool fresh) const;
        bool cueNow(Frame& out, const Owner& who, Cue& q);
        void applyAutoLCancel(Frame& out, const CpuOptions& c, u32 prevBtns);
        void start(Frame& out, const Action* a);
        void startPlay(Frame& out, int recording);

        bool started() const { return counterActionStarted(v.status, shieldKind); }

        void grabbed(Frame& out, const CpuOptions& c, u32 prevBtns);
        void clatter(Frame& out, const CpuOptions& c, u32 prevBtns);
        void unfreeze(const Owner& who);
        bool tools(const Owner& who, const Frame& produced, Frame& out);
        bool stepLedge(Frame& out, const Owner& who, const CpuOptions& c, bool busy);
        inline void remember();
    };
}
}
#endif // !TM_CPU_BRAIN_PURE_ONLY
