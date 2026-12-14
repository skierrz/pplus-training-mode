#include "main/game/techniques.h"

#include <math.h>
#include <string.h>

#include "main/game/fighters.h"
#include "main/game/status_ids.h"
#include "main/game/tracker.h"
#include "shared/game/heap.h"
#include "shared/log.h"

// Technique timings worked out from the trackers' frames and passed to the
// sink; changes no game state. What each technique is and how it is timed:
// docs/internals.md, "Technique timings". Wavedash, L-Cancel, Ledgedash,
// Powershield, and DACUS are unified in extra's drill engines and feed the
// same sink via emitTechnique().
namespace tm {
namespace game {
    enum {
        // P+ Constants.asm:121-122: tech window (23052) 20 frames.
        kTechWindow = 20,
        // Observed on the Fox CPU; not found in P+'s source.
        kTechLockout = 41,
        kGiveUp = 60,        // frames an Act Oo* timing waits for the action
        kActOoLagShown = 15, // 0.25 s cap for reporting post-lag actions
        kFallShown = 10,     // Act OoAirborne: frames into a fall
        kPeakShown = 5       // and frames past a jump's peak
    };

    struct Watch {
        bool valid;
        Body body;
        Body prevBody;
        float damage;
        float prevDamage;
        // Jump cancel.
        s32 jcSquat;
        // Act out of shield / lag / hitstun.
        bool oosArmed;
        s32 oosStart;
        bool lagArmed;
        bool lagAutocancel;
        s16 lagSource; // status the count is out of
        s32 lagFirst;  // first actionable frame after it
        s32 lagArmedAt;
        bool hsArmed;
        s32 hsStart;
        s32 hsArmedAt;
        // Fastfall.
        s32 fallStart;
        bool ffDone;
        // Act out of airborne: what the fighter is in (kAir*), since when,
        // and the first frame it stopped rising.
        u8 airKind;
        s32 airSince;
        s32 airPeak;
        // Dashback: in a slow turn from standing, which way, since when.
        bool dbTurn;
        bool dbLeft;
        s32 dbSince;
        s16 dbHits, dbTries;
        // Tech lockout: the last shield press, whether the lockout refused
        // it and how many lockout frames were left then.
        s32 press;
        bool pressRefused;
        s16 pressLeft;
        // Boost grab / glide toss: dash attack and dodge start frames.
        s32 dashAttack;
        s32 dodge;
        // Grab breakout: grabbed since the frame before; the timer then.
        bool grabbed;
        u16 grabFrames;
        float grabStart;
        // Combo (as the defender).
        u8 comboHits;
        u8 comboGapFrames;
        u8 comboMaxGap;
        s8 comboAttacker;
        s8 comboMoveSlot;
        s32 comboEntryId;
        bool comboBroken;
        bool comboInGrab;
        s16 comboMoveStatus;
        s32 comboMoveStart;
        s32 comboMoveMotion;
        float comboStart;
        float comboGrabStart;
        // SDI (as the defender).
        bool sdiOn;
        u8 sdiInputs, sdiShifts;
        s8 sdiRegion;
        SdiSample sdiPrev;
    };

    struct TechniqueNet {
        Watch watch[kMaxTracked];
        TechniqueState state[kMaxTracked];
        u16 comboDisplay[4];
    };

    static TechniqueNet* s_net = NULL;
    static TechniqueSink s_sink = NULL;
    static bool s_comboStringMode = false;

    static void clearWatch(Watch& w)
    {
        memset(&w, 0, sizeof(w));
        w.jcSquat = kNoFrame;
        w.oosStart = w.lagFirst = w.hsStart = kNoFrame;
        w.fallStart = kNoFrame;
        w.airSince = w.airPeak = kNoFrame;
        w.dbSince = w.press = w.dashAttack = w.dodge = kNoFrame;
        w.comboAttacker = -1;
        w.comboMoveSlot = -1;
        w.comboEntryId = -1;
        w.comboBroken = true;
        w.comboMoveStatus = -1;
        w.comboMoveStart = kNoFrame;
        w.comboMoveMotion = -1;
        w.sdiRegion = -1;
    }

    void techniquesAttach()
    {
        if (s_net == NULL)
        {
            s_net = static_cast<TechniqueNet*>(allocNetworkZero(static_cast<u32>(sizeof(TechniqueNet))));
            if (s_net == NULL)
            {
                TM_LOG("techniques: alloc failed (%u bytes in Network)\n", static_cast<unsigned>(sizeof(TechniqueNet)));
            }
        }
    }

    void techniquesDetach()
    {
        freeNetworkSlot(reinterpret_cast<void**>(&s_net));
        s_sink = NULL;
    }

    void techniquesReset(TechniqueSink sink)
    {
        s_sink = sink;
        if (s_net != NULL)
        {
            for (int i = 0; i < kMaxTracked; i++)
            {
                clearWatch(s_net->watch[i]);
                s_net->state[i].valid = false;
                s_net->state[i].missedLCancel = false;
            }
            memset(s_net->comboDisplay, 0, sizeof(s_net->comboDisplay));
        }
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    const TechniqueState* techniqueState(int i)
    {
        return s_net != NULL && i >= 0 && i < kMaxTracked && s_net->state[i].valid ? &s_net->state[i] : NULL;
    }

    void emitTechnique(const Technique& t)
    {
        if (s_sink != NULL)
        {
            s_sink(t);
        }
    }

    void setMissedLCancel(int i, bool missed)
    {
        if (s_net != NULL && i >= 0 && i < kMaxTracked)
        {
            s_net->state[i].missedLCancel = missed;
        }
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    int comboDisplayCount(int player)
    {
        return (s_net != NULL && player >= 0 && player < 4) ? static_cast<int>(s_net->comboDisplay[player]) : 0;
    }

    void resetComboDisplay()
    {
        if (s_net == NULL)
        {
            return;
        }
        memset(s_net->comboDisplay, 0, sizeof(s_net->comboDisplay));
        for (int i = 0; i < kMaxTracked; i++)
        {
            Watch& w = s_net->watch[i];
            w.comboHits = 0;
            w.comboGapFrames = 0;
            w.comboMaxGap = 0;
            w.comboAttacker = -1;
            w.comboMoveSlot = -1;
            w.comboEntryId = -1;
            w.comboBroken = true;
            w.comboMoveStatus = -1;
            w.comboMoveStart = kNoFrame;
            w.comboMoveMotion = -1;
            w.comboInGrab = false;
            w.comboStart = 0.0f;
            w.comboGrabStart = 0.0f;
        }
    }

    void setComboStringMode(bool allowStrings)
    {
        s_comboStringMode = allowStrings;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void emit(int kind, const Tracked& t, int tracked, int frame, int flag, int a, int b, float angle)
    {
        if (s_sink == NULL)
        {
            return;
        }
        Technique m;
        m.kind = static_cast<u8>(kind);
        m.player = t.playerNo;
        m.tracked = static_cast<s8>(tracked);
        m.flag = static_cast<u8>(flag);
        m.frame = static_cast<s16>(frame);
        m.a = static_cast<s16>(a);
        m.b = static_cast<s16>(b);
        m.angle = angle;
        s_sink(m);
    }

    static bool landingStatus(int s)
    {
        return s >= kStatusLanding && s <= kStatusLandingFallSpecial;
    }

    static bool guardStatus(int s)
    {
        return s == kStatusGuardOn || s == kStatusGuard || s == kStatusGuardDamage;
    }

    // Statuses only a choice enters: moving, jumping, shielding, dodging,
    // attacking, grabbing, specials.
    static bool actionStatus(int s)
    {
        return s == kStatusWalk || s == kStatusDash || s == kStatusTurnDash || s == kStatusJumpSquat
               || s == kStatusJumpAerial || s == kStatusFly || s == kStatusSquat || s == kStatusGuardOn
               || s == kStatusGuardOff || s == kStatusPass || (s >= kStatusEscape && s <= kStatusEscapeAir)
               || (s >= kStatusAttack && s <= kStatusCatchDash) || (s >= kStatusSpecialN && s < kStatusFinal);
    }

    // Post-lag action sources in P+ statuses: aerial landing, autocancelled
    // aerial (Landing straight out of AttackAir), special/airdodge landing,
    // throw, getup, and ground tech (in place or roll). Plain landings are
    // excluded so normal movement does not spam the OSD.
    static bool lagSource(int s, int prev)
    {
        return s == kStatusLandingAttackAir || (s == kStatusLanding && prev == kStatusAttackAirFirst)
               || s == kStatusLandingFallSpecial || s == kStatusThrow
               || (s >= kStatusDownStand && s <= kStatusDownStandAttack)
               || s == kStatusPassive || s == kStatusPassiveFb;
    }

    // Transitional idle/movement states counted through on the way to the
    // chosen action.
    static bool lagLookThrough(int s)
    {
        return s == kStatusWait || s == kStatusWalk || s == kStatusWalkBrake || s == kStatusTurn
               || s == kStatusSquat || s == kStatusSquatWait || s == kStatusSquatRv;
    }

    // Shielding after lag is excluded to avoid noise during defensive play.
    static bool lagAction(int s)
    {
        return s != kStatusGuardOn && actionStatus(s);
    }

    // One of 8 directions, or -1 inside the dead zone.
    static int stickRegion(float x, float y)
    {
        float r2 = x * x + y * y;
        if (!(r2 >= 0.49f && r2 <= 4.0f))
        {
            return -1;
        }
        float a = static_cast<float>(atan2(y, x) * 57.29577951308232) + 360.0f + 22.5f;
        if (!(a >= 0.0f && a <= 1080.0f))
        {
            return -1;
        }
        return game::f2i(a * (1.0f / 45.0f)) & 7;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void actOutOf(Watch& w, const Tracked& t, int i, s32 f)
    {
        // Defender hit/stun only: attacker hitlag from connecting Getup Attack,
        // Throw, or Frame-1 Shine must not suppress Act OoLag or Act OoS.
        bool hit = t.cur.hitstun > 0 || t.cur.hitReceived != 0 || t.cur.shieldReceived != 0
                   || t.cur.status == kStatusGuardDamage;
        // Out of shield.
        for (int k = 0; k < t.eventCount; k++)
        {
            const StatusEvent& e = t.events[k];
            if (e.status == kStatusGuardDamage)
            {
                w.oosArmed = true;
                w.oosStart = kNoFrame;
                continue;
            }
            if (!w.oosArmed)
            {
                continue;
            }
            // Entering GuardOn starts a new shield (Guard_Off -> Wait -> Guard_On
            // in one frame, or powershield Guard_Off -> Guard_On per P+
            // PowerShield.asm:120-121); disarm without emitting Act OoS.
            if (e.status == kStatusGuardOn)
            {
                w.oosArmed = false;
                continue;
            }
            if (e.prev == kStatusGuardDamage && w.oosStart == kNoFrame)
            {
                w.oosStart = f;
            }
            // Shield drop is not the action: keep counting through GuardOff so
            // the action taken out of shield is reported. P+'s GuardOff ends
            // into Wait and an attack can take over Wait in the same frame
            // (observed on Mario: Guard_Off -> Wait -> forward smash in one
            // frame), so that transient Wait is passed over.
            bool passing = e.status == kStatusWait && e.prev == kStatusGuardOff && k + 1 < t.eventCount;
            if (!guardStatus(e.status) && e.status != kStatusGuardOff && !passing)
            {
                if (actionStatus(e.status) && !hit && w.oosStart != kNoFrame)
                {
                    emit(kTechActOos, t, i, f - w.oosStart + 1, 0, 0, 0, 0.0f);
                }
                w.oosArmed = false;
            }
        }
        if (w.oosArmed && w.oosStart != kNoFrame && f - w.oosStart > kGiveUp)
        {
            w.oosArmed = false;
        }
        // Out of landing lag.
        if (hit)
        {
            w.lagArmed = false;
        }
        for (int k = 0; k < t.eventCount && !hit; k++)
        {
            const StatusEvent& e = t.events[k];
            if (lagSource(e.status, e.prev))
            {
                w.lagArmed = true;
                w.lagAutocancel = e.status == kStatusLanding;
                w.lagSource = e.status;
                w.lagFirst = kNoFrame;
                w.lagArmedAt = f;
                continue;
            }
            if (!w.lagArmed)
            {
                continue;
            }
            // Wait counts only straight out of a lag source (never after an
            // autocancelled Landing).
            bool waitOk = e.status != kStatusWait || (!w.lagAutocancel && e.prev == w.lagSource);
            bool through = lagLookThrough(e.status) && waitOk;
            bool action = !lagLookThrough(e.status) && lagAction(e.status);
            if ((through || action) && w.lagFirst == kNoFrame)
            {
                w.lagFirst = f;
            }
            if (action && f - w.lagFirst + 1 <= kActOoLagShown)
            {
                emit(kTechActOoLag, t, i, f - w.lagFirst + 1, w.lagAutocancel, 0, 0, 0.0f);
            }
            if (!through)
            {
                w.lagArmed = false;
            }
        }
        // Frame 1 is the first frame the fighter can act after the source,
        // either inside it (Landing opens interrupts before it ends; aerial
        // landing opens them when its lag count finishes:
        // ftStatusUniqProcessLanding, 0x808746B8) or in Wait. On the frame the
        // source starts, only its own interrupts count.
        if (w.lagArmed && w.lagFirst == kNoFrame && !hit
            && (w.lagArmedAt != f ? t.cur.actionable != 0
                                  : (t.cur.groups & kGroundActionGroups) != 0 || t.cur.cancel != 0))
        {
            w.lagFirst = f;
        }
        if (w.lagArmed
            && (w.lagFirst != kNoFrame ? f - w.lagFirst + 1 > kActOoLagShown : f - w.lagArmedAt > kGiveUp + 40))
        {
            w.lagArmed = false;
        }
        // Out of hitstun.
        if (t.cur.hitstun > 0)
        {
            w.hsArmed = true;
            w.hsStart = kNoFrame;
            w.hsArmedAt = f;
            return;
        }
        if (!w.hsArmed)
        {
            return;
        }
        if (w.hsStart == kNoFrame && t.cur.actionable && t.cur.hitlag == 0)
        {
            w.hsStart = f;
        }
        for (int k = 0; k < t.eventCount && w.hsArmed; k++)
        {
            int s = t.events[k].status;
            if (actionStatus(s))
            {
                emit(kTechActOoHitstun, t, i, f - (w.hsStart != kNoFrame ? w.hsStart : f) + 1, 0, 0, 0, 0.0f);
                w.hsArmed = false;
            }
            else if ((s >= kStatusPassive && s <= kStatusStopCeil) || s == kStatusDown
                     || s == kStatusCliffCatchMove || s == kStatusCliffCatch)
            {
                // A tech, wall/ceil bonk, missed-tech knockdown, or ledge grab ends it.
                w.hsArmed = false;
            }
        }
        if (w.hsArmed && ((w.hsStart != kNoFrame && f - w.hsStart > kGiveUp) || f - w.hsArmedAt > kGiveUp + 60))
        {
            w.hsArmed = false;
        }
    }

    static void jumpCancel(Watch& w, const Tracked& t, int i, s32 f)
    {
        for (int k = 0; k < t.eventCount; k++)
        {
            const StatusEvent& e = t.events[k];
            int s = e.status;
            if (s == kStatusJumpSquat)
            {
                w.jcSquat = f;
            }
            else if (e.prev == kStatusJumpSquat && w.jcSquat != kNoFrame
                     && (s == kStatusCatch || s == kStatusAttackHi4Start || (s >= kStatusSpecialN && s < kStatusFinal)))
            {
                int frame = f - w.jcSquat;
                emit(kTechJumpCancel, t, i, frame < 1 ? 1 : frame, 0, 0, 0, 0.0f);
                w.jcSquat = kNoFrame;
            }
            else
            {
                w.jcSquat = kNoFrame;
            }
        }
    }

    static void fastfall(Watch& w, const Tracked& t, int i, s32 f)
    {
        int s = t.cur.status;
        TechniqueState& st = s_net->state[i];
        if (!t.cur.airborne || t.cur.hitstun > 0)
        {
            w.fallStart = kNoFrame;
            w.ffDone = false;
            st.canFastfall = false;
            return;
        }
        // The window first: a fastfall on its first frame is frame 1.
        // Rising again (double jump, multi-jump Fly, wall jump, Up-B) opens a
        // fresh fastfall window on the next descent.
        if (w.body.vy > 0.0f)
        {
            w.fallStart = kNoFrame;
            w.ffDone = false;
        }
        else if (w.fallStart == kNoFrame && t.cur.hitlag == 0)
        {
            w.fallStart = f;
        }
        bool falling = s == kStatusJump || s == kStatusJumpAerial || s == kStatusFly || s == kStatusFall
                       || s == kStatusFallAerial || s == kStatusFallSpecial || s == kStatusAttackAirFirst;
        if (falling && w.body.fastfall && !w.prevBody.fastfall && !w.ffDone)
        {
            if (w.fallStart != kNoFrame)
            {
                emit(kTechFastfall, t, i, f - w.fallStart + 1, 0, 0, 0, 0.0f);
            }
            w.ffDone = true;
        }
        st.canFastfall = falling && w.body.vy <= 0.0f && !w.body.fastfall && !w.ffDone && t.cur.hitlag == 0;
    }

    // Exclude falls entered from jumps, aerials, platform drops, airdodges,
    // specials, or hitstun.
    static bool fallCounts(int prev)
    {
        return prev != kStatusJump && prev != kStatusJumpAerial && prev != kStatusFly
               && prev != kStatusFallSpecial && prev != kStatusPass && prev != kStatusWallJump
               && prev != kStatusTreadJump && prev != kStatusCliffJump2
               && prev != kStatusAttackAirFirst && prev != kStatusEscapeAir
               && prev < kStatusSpecialN && (prev < kStatusDamage || prev > kStatusBind);
    }

    static void airborne(Watch& w, const Tracked& t, int i, s32 f)
    {
        if (w.airKind != kAirNone && w.airPeak == kNoFrame && w.body.vy <= 0.0f)
        {
            w.airPeak = f;
        }
        for (int k = 0; k < t.eventCount; k++)
        {
            const StatusEvent& e = t.events[k];
            int s = e.status;
            // Platform/shield drop (Pass -> Fall) keeps the active kAirDrop window
            // counting from the drop frame rather than resetting or overwriting it.
            if ((s == kStatusFall || s == kStatusFallAerial) && e.prev == kStatusPass && w.airKind == kAirDrop)
            {
                continue;
            }
            u8 kind = kAirNone;
            if (s == kStatusJump && e.prev == kStatusJumpSquat)
            {
                kind = kAirJump;
            }
            else if (s == kStatusJumpAerial || s == kStatusFly)
            {
                if (w.airKind == kAirJump)
                {
                    emit(kTechActOoAirborne, t, i, f - w.airSince + 1, kAirJump | kAirToJump, 0, 0, 0.0f);
                }
                kind = kAirDoubleJump;
            }
            else if ((s == kStatusFall || s == kStatusFallAerial) && fallCounts(e.prev))
            {
                kind = kAirFall;
            }
            else if (s == kStatusPass)
            {
                kind = kAirDrop;
            }
            else if (w.airKind != kAirNone && (s == kStatusAttackAirFirst || (s >= kStatusSpecialN && s < kStatusFinal)))
            {
                s32 af = f - w.airSince + 1;
                if (af < 1)
                {
                    af = 1;
                }
                emit(kTechActOoAirborne, t, i, af, w.airKind | (s == kStatusAttackAirFirst ? 0 : kAirSpecial),
                     0, 0, 0.0f);
            }
            w.airKind = kind;
            // Frame 1 is this frame for a jump out of its squat (and a walk
            // off an edge, unchecked); the next for a double jump, a
            // platform drop or a ledge drop, which are the frame's action.
            w.airSince = kind == kAirDoubleJump || kind == kAirDrop || e.prev == kStatusCliffWait ? f + 1 : f;
            w.airPeak = kNoFrame;
        }
        // Display window cut-offs, applied to the next frame.
        if ((w.airKind == kAirFall && f - w.airSince + 2 > kFallShown)
            || ((w.airKind == kAirJump || w.airKind == kAirDoubleJump) && w.airPeak != kNoFrame
                && f - w.airPeak >= kPeakShown))
        {
            w.airKind = kAirNone;
        }
    }

    // P+ dash sensitivity (Constants.asm:5-6, IC-Basic[3122] = 0.73; checked
    // in ftStatusUniqProcessTurn::execStatus 0x808714F4 and SlowTurn.asm).
    static const float kDashStick = 0.73f;

    static void dashback(Watch& w, const Tracked& t, int i, int how)
    {
        w.dbTurn = false;
        w.dbTries++;
        w.dbHits = static_cast<s16>(w.dbHits + (how != kDashbackFailed ? 1 : 0));
        emit(kTechDashback, t, i, kNoValue, how, w.dbHits, w.dbTries, 0.0f);
    }

    // Techniques that follow statuses and the shield button: dashback,
    // tech lockout, item throws out of a roll or airdodge, boost grab,
    // grab breakout. (Powershield and DACUS live in extra's unified engines.)
    static void ground(Watch& w, const Tracked& t, int i, s32 f)
    {
        const Body& b = w.body;
        if ((b.triggerButtons & kButtonGuard) != 0
            || ((b.buttons & kButtonGuard) != 0 && (w.prevBody.buttons & kButtonGuard) == 0))
        {
            s32 since = f - w.press;
            w.pressRefused = w.press != kNoFrame && since < kTechLockout;
            w.pressLeft = static_cast<s16>(kTechLockout - since);
            w.press = f;
        }
        for (int k = 0; k < t.eventCount; k++)
        {
            const StatusEvent& e = t.events[k];
            int s = e.status;
            int prev = e.prev;
            bool standing = prev <= kStatusWalkBrake || landingStatus(prev);
            if (s == kStatusTurnDash && standing)
            {
                dashback(w, t, i, kDashbackDirect);
            }
            else if (s == kStatusTurn && standing)
            {
                w.dbTurn = true;
                w.dbSince = f;
                w.dbLeft = b.stickX < 0.0f;
            }
            else if (w.dbTurn && prev == kStatusTurn)
            {
                // P+ SlowTurn.asm (0x805401C8): AsyncTimer(0.5) zeroes RA_Float[5]
                // on Turn's 2nd frame (f - w.dbSince == 1), so Turn -> Dash fires
                // by f - w.dbSince <= 2 (verified in P+ 3.2.1).
                if ((s == kStatusDash || s == kStatusTurnDash) && f - w.dbSince <= 2)
                {
                    dashback(w, t, i, kDashbackSlowTurn);
                }
                w.dbTurn = false;
            }
            if (s >= kStatusEscapeF && s <= kStatusEscapeAir)
            {
                w.dodge = f;
            }
            else if (s == kStatusItemThrow && prev >= kStatusEscapeF && prev <= kStatusEscapeAir && w.dodge != kNoFrame)
            {
                emit(kTechItemThrow, t, i, f - w.dodge + 1, prev == kStatusEscapeAir, 0, 0, 0.0f);
            }
            if (s == kStatusAttackDash)
            {
                w.dashAttack = f;
            }
            else if (s == kStatusCatchDash && prev == kStatusAttackDash && w.dashAttack != kNoFrame)
            {
                emit(kTechBoostGrab, t, i, f - w.dashAttack + 1, kBoostGrabDone, 0, 0, 0.0f);
                w.dashAttack = kNoFrame;
            }
            // Missed tech due to lockout: Down (floor), Damage_Fly_Reflect_Lr (wall),
            // or Damage_Fly_Reflect_U (ceiling). Excludes Stop_Wall (0x65) and
            // Stop_Ceil (0x66), which are Run/Jump movement bonks.
            if ((s == kStatusDown || s == kStatusDamageFlyReflectLr || s == kStatusDamageFlyReflectU)
                && w.pressRefused && f - w.press < kTechWindow)
            {
                emit(kTechTechLockout, t, i, w.pressLeft, 0, 0, 0, 0.0f);
            }
        }
        if (t.cur.status != kStatusAttackDash)
        {
            w.dashAttack = kNoFrame;
        }
        // A slow turn missed the dashback if the stick reaches the dash
        // sensitivity after the turn's second frame, while it still turns.
        if (w.dbTurn && t.cur.status == kStatusTurn && f - w.dbSince >= 2
            && (w.dbLeft ? -b.stickX : b.stickX) >= kDashStick)
        {
            dashback(w, t, i, kDashbackFailed);
        }
        // Standard grabs (0x3D..0x3F) and Yoshi tongue grabs (0x107..0x109).
        bool inGrabHold = (t.cur.status >= kStatusCapturePulled && t.cur.status <= kStatusCaptureDamage)
                          || (t.cur.status >= 0x107 && t.cur.status <= 0x109);
        if (!inGrabHold)
        {
            if (w.grabbed)
            {
                bool escaped = t.cur.status == 0x40 || t.cur.status == 0x41 || t.cur.status == 0x10A;
                if (escaped && w.grabFrames > 0 && w.grabStart > 0.0f)
                {
                    int optimal = game::f2i((w.grabStart + 16.999f) * (1.0f / 17.0f));
                    if (optimal < 1)
                    {
                        optimal = 1;
                    }
                    emit(kTechGrabBreakout, t, i, static_cast<int>(w.grabFrames), 1, optimal, 0,
                         w.grabStart / game::i2f(static_cast<int>(w.grabFrames)));
                }
            }
            w.grabbed = false;
            return;
        }
        if (!w.grabbed)
        {
            w.grabbed = true;
            w.grabFrames = 0;
            w.grabStart = b.clatter;
        }
        if (w.grabFrames < 0xFFFFu)
        {
            w.grabFrames++;
        }
        emit(kTechGrabBreakout, t, i, kNoValue, 0, game::f2i(b.clatter + 0.5f), 0,
             (w.grabStart - b.clatter) / game::i2f(static_cast<int>(w.grabFrames)));
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool comboVulnerableStatus(int s)
    {
        if (s >= 0x107 && s <= 0x109)
        {
            return true;
        }
        if (s < 0x3D || s > 0xF1)
        {
            return false;
        }
        // Pairs of [lo, hi] Fighter::Status::Kind values in which a defender
        // remains in an active combo sequence even when hitstun/hitlag is 0:
        // grab hold (0x3D..0x3F), thrown/damage/down/getup/stun/tech (0x42..0x64),
        // footstool/missfoot/slip (0x6E..0x71, 0x7E, 0x89..0x91),
        // bury/ice/command grabs/special throws (0xC7..0xD4, 0xD6..0xDB, 0xE6..0xEC, 0xEE, 0xF1).
        static const u8 kRanges[] = {
            0x3D, 0x3F, 0x42, 0x64, 0x6E, 0x71, 0x7E, 0x7E, 0x89, 0x91,
            0xC7, 0xD4, 0xD6, 0xDB, 0xE6, 0xEC, 0xEE, 0xEE, 0xF1, 0xF1
        };
        for (u32 k = 0; k < sizeof(kRanges); k += 2)
        {
            if (s >= kRanges[k] && s <= kRanges[k + 1])
            {
                return true;
            }
        }
        return false;
    }

    static bool comboGrabHoldStatus(int s)
    {
        return (s >= 0x3D && s <= 0x3F) || (s >= 0x107 && s <= 0x109);
    }

    static bool comboDedupMoveStatus(int s)
    {
        return (s >= kStatusAttack && s <= kStatusAttackAirFirst) || (s >= kStatusSpecialN && s < kStatusFinal);
    }

    static void clearComboMove(Watch& w)
    {
        w.comboMoveSlot = -1;
        w.comboMoveStatus = -1;
        w.comboMoveStart = kNoFrame;
        w.comboMoveMotion = -1;
    }

    static int resolveComboSlot(int slot, s32 entryId)
    {
        if (tracked(slot) != NULL)
        {
            return slot;
        }
        if (entryId >= 0)
        {
            int fallback = -1;
            for (int k = 0; k < kMaxTracked; k++)
            {
                const Tracked* c = tracked(k);
                if (c != NULL && c->entryId == entryId)
                {
                    if (!c->partner)
                    {
                        return k;
                    }
                    fallback = k;
                }
            }
            return fallback;
        }
        return -1;
    }

    static bool sameComboPlayer(int attacker, const Watch& w)
    {
        if (attacker == w.comboAttacker)
        {
            return true;
        }
        const Tracked* a = tracked(attacker);
        return a != NULL && w.comboEntryId >= 0 && a->entryId == w.comboEntryId;
    }

    // Slide-off from grounded Damage (0x43) to DamageAir (0x44) emits a damage
    // status change without a new hit; ignore if damage, hitlag, and hitstun
    // did not increase.
    static bool isPlatformSlideOff(const Watch& w, const Tracked& t)
    {
        if (t.eventCount <= 0 || w.damage > w.prevDamage || t.cur.hitlag > t.prev.hitlag
            || t.cur.hitstun > t.prev.hitstun)
        {
            return false;
        }
        for (int k = 0; k < t.eventCount; k++)
        {
            if (t.events[k].status != kStatusDamage + 1 || t.events[k].prev != kStatusDamage)
            {
                return false;
            }
        }
        return true;
    }

    static void emitCombo(int attacker, u8 hits, float startDmg, float endDmg, int flag, s16 maxGap)
    {
        if (hits < 2)
        {
            return;
        }
        const Tracked* a = tracked(attacker);
        if (a == NULL)
        {
            return;
        }
        int dealt = game::f2i(endDmg) - game::f2i(startDmg);
        if (dealt < 0)
        {
            dealt = 0;
        }
        emit(kTechCombo, *a, attacker, maxGap > 0 ? maxGap : kNoValue, flag, hits, dealt, 0.0f);
    }

    static void combo(Watch& w, const Tracked& t)
    {
        bool dead = outOfPlay(t.cur.status, true);
        bool vuln = !dead && (t.cur.hitstun > 0 || t.cur.hitlag > 0 || comboVulnerableStatus(t.cur.status));
        if (!w.comboBroken)
        {
            bool allowString = s_comboStringMode;
            bool shielded = t.cur.shieldReceived != 0;
            bool counterHit = !vuln && t.lastDealt.frame == t.cur.frame && t.lastDealt.other >= 0;
            bool broke = false;
            if (dead || shielded || counterHit)
            {
                broke = true;
            }
            else if (!vuln)
            {
                if (!allowString)
                {
                    if (t.cur.actionable != 0 || w.comboGapFrames > 0)
                    {
                        broke = true;
                    }
                }
                else if (t.cur.actionable != 0 || w.comboGapFrames > 0)
                {
                    if (w.comboGapFrames < 255)
                    {
                        w.comboGapFrames++;
                    }
                    if (w.comboGapFrames > kComboStringWindow)
                    {
                        broke = true;
                    }
                }
            }
            if (broke)
            {
                int endFlag = kComboFlagEnded | (w.comboMaxGap > 0 ? kComboFlagString : 0);
                emitCombo(resolveComboSlot(w.comboAttacker, w.comboEntryId), w.comboHits, w.comboStart, w.damage,
                          endFlag, static_cast<s16>(w.comboMaxGap));
                w.comboBroken = true;
                w.comboHits = 0;
                w.comboGapFrames = 0;
                w.comboMaxGap = 0;
                w.comboAttacker = -1;
                w.comboEntryId = -1;
                clearComboMove(w);
            }
        }
        bool inGrab = comboGrabHoldStatus(t.cur.status);
        if (inGrab && !w.comboInGrab)
        {
            if (!w.comboBroken && w.comboGapFrames > 0)
            {
                if (w.comboGapFrames > w.comboMaxGap)
                {
                    w.comboMaxGap = w.comboGapFrames;
                }
                w.comboGapFrames = 0;
            }
            w.comboInGrab = true;
            w.comboGrabStart = w.prevDamage;
        }
        if (!t.cur.hitReceived || t.cur.shieldReceived)
        {
            if (!inGrab && t.cur.status != 0x42)
            {
                w.comboInGrab = false;
            }
            return;
        }
        if (isPlatformSlideOff(w, t))
        {
            if (!inGrab && t.cur.status != 0x42)
            {
                w.comboInGrab = false;
            }
            return;
        }
        int attacker = t.lastReceived.other;
        const Tracked* a = tracked(attacker);
        // Pummels (CaptureDamage / Catch_Attack) and mid-grab hitboxes accumulate
        // damage without incrementing the combo hit count.
        if (inGrab || (a != NULL && a->cur.status == 0x3A))
        {
            if (!w.comboBroken && sameComboPlayer(attacker, w) && w.damage > w.prevDamage)
            {
                int liveFlag = w.comboMaxGap > 0 ? kComboFlagString : kComboFlagLive;
                emitCombo(attacker, w.comboHits, w.comboStart, w.damage, liveFlag, static_cast<s16>(w.comboMaxGap));
            }
            return;
        }
        if (w.comboBroken || !sameComboPlayer(attacker, w))
        {
            if (!w.comboBroken)
            {
                int endFlag = kComboFlagEnded | (w.comboMaxGap > 0 ? kComboFlagString : 0);
                emitCombo(resolveComboSlot(w.comboAttacker, w.comboEntryId), w.comboHits, w.comboStart, w.prevDamage,
                          endFlag, static_cast<s16>(w.comboMaxGap));
            }
            w.comboHits = 0;
            w.comboGapFrames = 0;
            w.comboMaxGap = 0;
            w.comboStart = w.comboInGrab ? w.comboGrabStart : w.prevDamage;
            w.comboAttacker = static_cast<s8>(attacker);
            w.comboEntryId = a != NULL ? a->entryId : -1;
            clearComboMove(w);
        }
        else
        {
            if (w.comboGapFrames > 0)
            {
                if (w.comboGapFrames > w.comboMaxGap)
                {
                    w.comboMaxGap = w.comboGapFrames;
                }
                w.comboGapFrames = 0;
            }
            if (a != NULL)
            {
                const Tracked* cur = tracked(w.comboAttacker);
                if (cur == NULL || (cur->partner && !a->partner))
                {
                    w.comboAttacker = static_cast<s8>(attacker);
                }
            }
        }
        w.comboInGrab = false;
        w.comboBroken = false;
        bool dedupEligible = a != NULL && t.lastReceived.how == kByInflict && comboDedupMoveStatus(a->cur.status);
        s32 aMotion = (dedupEligible && attacker >= 0 && attacker < kMaxTracked && s_net->watch[attacker].valid)
                          ? s_net->watch[attacker].body.motionKind
                          : -1;
        bool sameMove = dedupEligible && attacker == w.comboMoveSlot && a->cur.status == w.comboMoveStatus
                        && a->statusStart == w.comboMoveStart && aMotion == w.comboMoveMotion;
        // Brawl applies at most one hit per frame (soDamageModuleImpl::check
        // 0x80767CE0); count +1 per distinct move instance so multi-hit moves
        // and same-frame damage status chains never over-count.
        if (!sameMove)
        {
            if (w.comboHits < 255)
            {
                w.comboHits++;
            }
            if (dedupEligible)
            {
                w.comboMoveSlot = static_cast<s8>(attacker);
                w.comboMoveStatus = a->cur.status;
                w.comboMoveStart = a->statusStart;
                w.comboMoveMotion = aMotion;
            }
            else
            {
                clearComboMove(w);
            }
            if (a != NULL && a->playerNo >= 0 && a->playerNo < 4)
            {
                u8 best = w.comboHits;
                for (int k = 0; k < kMaxTracked; k++)
                {
                    if (!s_net->watch[k].comboBroken && sameComboPlayer(attacker, s_net->watch[k])
                        && s_net->watch[k].comboHits > best)
                    {
                        best = s_net->watch[k].comboHits;
                    }
                }
                s_net->comboDisplay[a->playerNo] = best;
            }
        }
        if (!sameMove || w.damage > w.prevDamage)
        {
            int liveFlag = w.comboMaxGap > 0 ? kComboFlagString : kComboFlagLive;
            emitCombo(attacker, w.comboHits, w.comboStart, w.damage, liveFlag, static_cast<s16>(w.comboMaxGap));
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static inline float absf(float v)
    {
        return v < 0.0f ? -v : v;
    }

    // Brawl's ftStatusUniqProcessDamage::execStop (0x80876A58) and electric
    // extra hitlag (0x80876800) only apply damage SDI when
    // getFlickX() < 4 || getFlickY() < 4 (param 23041) and |stick| >= 0.7,
    // after which they unconditionally call resetFlickX() and resetFlickY()
    // (setting m_flickX/Y = 254 while leaving m_flickNoResetX/Y untouched).
    // Meanwhile StageObject::updatePosture (0x8070F1FC) and processMapCorrection
    // (soGroundModuleImpl::apply 0x8073111C) still apply moving-platform motion
    // (soKineticEnergyGroundMovement + floor snap) during hitlag, while wind
    // (soKineticEnergyWindNormal, attr 4) is frozen.
    static bool sdiShifted(float dx, float dy, bool grounded, const SdiSample& prev, const SdiSample& cur)
    {
        static const u8 kFlickReset = 254;
        static const u8 kSdiFlickWindow = 4;
        float envDx = cur.groundDx;
        float envDy = cur.groundDy;
        if (cur.valid)
        {
            if (prev.valid)
            {
                bool flickedX = cur.flickNoResetX == 0
                                || (prev.flickX < kSdiFlickWindow - 1 && cur.flickNoResetX < kSdiFlickWindow);
                bool flickedY = cur.flickNoResetY == 0
                                || (prev.flickY < kSdiFlickWindow - 1 && cur.flickNoResetY < kSdiFlickWindow);
                if (cur.flickX != kFlickReset || cur.flickY != kFlickReset || (!flickedX && !flickedY))
                {
                    return false;
                }
            }
            if (cur.touchDown)
            {
                if (grounded)
                {
                    envDx = cur.floorDx;
                    envDy = cur.floorDy;
                }
                else if (absf(cur.floorDy) > absf(cur.groundDy))
                {
                    envDy = cur.floorDy;
                }
            }
        }
        float sdx = dx - envDx;
        float sdy = dy - envDy;
        return sdx > 0.01f || sdx < -0.01f || sdy > 0.01f || sdy < -0.01f;
    }

    static void sdi(Watch& w, const Tracked& t, int i)
    {
        if (t.cur.hitReceived && !t.cur.shieldReceived && !isPlatformSlideOff(w, t))
        {
            w.sdiOn = true;
            w.sdiInputs = w.sdiShifts = 0;
            w.sdiRegion = static_cast<s8>(stickRegion(w.body.stickX, w.body.stickY));
            readSdiSample(t.fighter, w.sdiPrev);
            return;
        }
        if (!w.sdiOn)
        {
            return;
        }
        if (t.cur.hitlag > 0)
        {
            int region = stickRegion(w.body.stickX, w.body.stickY);
            if (region >= 0 && region != w.sdiRegion && w.sdiInputs < 255)
            {
                w.sdiInputs++;
            }
            w.sdiRegion = static_cast<s8>(region);
            SdiSample curSdi;
            readSdiSample(t.fighter, curSdi);
            float dx = w.body.x - w.prevBody.x;
            float dy = w.body.y - w.prevBody.y;
            if (sdiShifted(dx, dy, !t.cur.airborne, w.sdiPrev, curSdi) && w.sdiShifts < 255)
            {
                w.sdiShifts++;
            }
            w.sdiPrev = curSdi;
            return;
        }
        w.sdiOn = false;
        if (w.sdiInputs > 0 || w.sdiShifts > 0)
        {
            emit(kTechSdi, t, i, kNoValue, 0, w.sdiShifts, w.sdiInputs, 0.0f);
        }
    }

    static float entryDamage(int entryId, const FighterRef* refs, int n)
    {
        for (int k = 0; k < n; k++)
        {
            if (refs[k].entryId == entryId)
            {
                return damage(refs[k]);
            }
        }
        return 0.0f;
    }

    void techniquesFrame()
    {
        if (s_net == NULL)
        {
            return;
        }
        s32 f = trackerFrame();
        FighterRef refs[kMaxFighters];
        int n = listFighters(refs, kMaxFighters);
        const Tracked* trackedSlots[kMaxTracked];
        // Pass 1: validate slots and read Body + damage for every tracked
        // fighter so cross-slot lookups (e.g. attacker motionKind in combo())
        // always see current-frame values regardless of slot order.
        for (int i = 0; i < kMaxTracked; i++)
        {
            trackedSlots[i] = NULL;
            const Tracked* t = tracked(i);
            Watch& w = s_net->watch[i];
            TechniqueState& st = s_net->state[i];
            if (t == NULL || t->cur.frame != f)
            {
                if (w.valid)
                {
                    clearWatch(w);
                }
                st.valid = false;
                st.missedLCancel = false;
                continue;
            }
            Body body;
            if (!readBody(t->fighter, body))
            {
                st.valid = false;
                continue;
            }
            bool first = !w.valid;
            // Measured from the last frame read here.
            body.vy = first ? 0.0f : body.y - w.body.y;
            memcpy(&w.prevBody, first ? &body : &w.body, sizeof(Body));
            memcpy(&w.body, &body, sizeof(Body));
            float dmg = entryDamage(t->entryId, refs, n);
            w.prevDamage = first ? dmg : w.damage;
            w.damage = dmg;
            w.valid = true;
            st.valid = true;
            memcpy(&st.body, &body, sizeof(Body));
            trackedSlots[i] = t;
        }
        // Pass 2: run per-fighter technique detectors and update state.
        for (int i = 0; i < kMaxTracked; i++)
        {
            const Tracked* t = trackedSlots[i];
            if (t == NULL)
            {
                continue;
            }
            Watch& w = s_net->watch[i];
            // Technique OSDs skip the Ice Climbers' partner so Nana does not
            // double-post onto Popo's stack or overwrite his counters.
            if (!t->partner)
            {
                jumpCancel(w, *t, i, f);
                actOutOf(w, *t, i, f);
                fastfall(w, *t, i, f);
                airborne(w, *t, i, f);
                ground(w, *t, i, f);
                combo(w, *t);
                sdi(w, *t, i);
            }
        }
    }
}
}
