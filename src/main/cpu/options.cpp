// The CPU Options' state machine (options.h), with Move CPU, Freeze CPU,
// Controlled By and the cues and holds of cue.h. Changes a driven CPU's
// inputs, controller port and CPU type (Controlled By), motion rate
// (Freeze), position (Move), shield health and intangibility.
// Domain methods are factored cleanly into options_di_sdi.hpp,
// options_tech.hpp, and options_counters.hpp via internal brain.h and included
// here so MWCC's -ipa file keeps single-TU codegen across Brain::next().
#define TM_OPTIONS_CPP_INTERNAL
#include "main/cpu/brain.h"

#include <ft/ft_entry_manager.h>
#include <ft/ft_manager.h>
#include <gm/gm_global.h>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#ifdef __MWERKS__
#include <OS/OSTime.h>
#endif
#include <string.h>

#include "main/cpu/sdi_logic.h"
#include "main/cpu/shield_timing_logic.h"
#include "main/display/display.h"
#include "main/extra.h"
#include "main/game/olimar_warp.h"
#include "main/game/replay_takeover.h"
#include "main/game/tech_frames.h"
#include "main/game/tracker.h"
#include "main/game/training_controller.h"
#include "main/record/record.h"
#include "main/savestate/snapshot.h"
#include "main/ui/pages/scenarios.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/log.h"

namespace tm {
namespace cpu {
    static u32 s_rng = 1;
    static Brain* s_brains = NULL;

    // xorshift32 stirred with the frame counter, so a replayed savestate does
    // not repeat its choices; the game's own generators are never touched.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static u32 cpuRnd()
    {
        u32 x = s_rng ^ (game::frameCounter() * 0x9E3779B9u);
        if (x == 0)
        {
            x = 1;
        }
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        s_rng = x;
        return x;
    }

    static int cpuRndBelow(int n)
    {
        return n > 0 ? static_cast<int>(cpuRnd() % static_cast<u32>(n)) : 0;
    }

    // Index 0..3 picked with the given weights (all 0: uniform).
    static int cpuWeighted(const u8* w)
    {
        return cpuWeightedPick(w, cpuRnd());
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // ---- Move CPU, Freeze CPU ---------------------------------------------------

    char g_moveCpuLabel[12] = "";
    char g_freezeCpuLabel[12] = "";
    static bool s_moving = false;
    static float s_moveX = 0.0f, s_moveY = 0.0f; // the player's stick this frame

    // Moving the CPU: the player's fighter stands, its stick moves the CPU.
    class Mover : public Source {
    public:
        int playerNo;

        virtual bool wants(const Owner& who)
        {
            return s_moving && who.playerNo == playerNo && opts().control == kControlLab;
        }

        virtual bool next(const Owner&, const Frame& produced, Frame& out)
        {
            // Inputs keep arriving while Training's pause (and the lab menu
            // in it) is open: those are the menus'.
            bool paused = game::matchState().paused;
            s_moveX = paused ? 0.0f : produced.x;
            s_moveY = paused ? 0.0f : produced.y;
            out.buttons = 0;
            out.x = out.y = 0.0f;
            return true;
        }

        virtual void released(const Owner&)
        {
            s_moveX = s_moveY = 0.0f;
        }
    };

    static Mover s_mover;
    static bool s_freezeRequest = false;
    static u32 s_freezeGen = 0;

    bool moveCpuActive()
    {
        return s_moving;
    }

    bool freezeCpuActive()
    {
        return s_freezeRequest;
    }

    void moveCpuToggle()
    {
        s_moving = !s_moving;
        s_mover.playerNo = -1;
        s_moveX = s_moveY = 0.0f;
        strcpy(g_moveCpuLabel, s_moving ? "Finish" : "");
        TM_LOG("cpu: move CPU %s\n", s_moving ? "on" : "off");
    }

    void freezeCpuToggle()
    {
        s_freezeRequest = !s_freezeRequest;
        if (s_freezeRequest)
        {
            s_freezeGen++;
        }
        strcpy(g_freezeCpuLabel, s_freezeRequest ? "Frozen" : "");
        TM_LOG("cpu: freeze CPU %s\n", s_freezeRequest ? "on" : "off");
    }

    // ---- Controlled By ----------------------------------------------------------

    // Training's Control for the chosen port: the setup's controller port and
    // CPU type 25. What we changed, to put back.
    static s8 s_savedPort[kMaxSlots];
    static s8 s_origPort[kMaxSlots];
    static u8 s_savedType[kMaxSlots];
    static u8 s_savedHumanFlag[kMaxSlots];

    // Resolves a CPU player's live main aiInput on demand (never cached across
    // fighter re-creation or savestate loads): ftManager::getEntryId ->
    // ftEntryManager::getEntity -> ftEntry::m_input + 0xC.
    static void* liveCpuInput(int playerNo)
    {
        enum { kFtInputMain = 0x0C };
        ftManager* manager = g_ftManager;
        ftEntryManager* entries = g_ftEntryManager;
        if (playerNo < 0 || playerNo >= kMaxSlots || !game::isRam(manager) || !game::isRam(entries))
        {
            return NULL;
        }
        int entryId = manager->getEntryId(playerNo);
        if (!manager->isValidEntryId(entryId))
        {
            return NULL;
        }
        ftEntry* entry = entries->getEntity(entryId);
        if (!game::isRam(entry) || entry->m_entryId != entryId || entry->m_playerNo != playerNo
            || !game::isRam(entry->m_input)
            || !game::cpuPlayer(playerNo, manager->getFighterOperationType(entryId) != 0))
        {
            return NULL;
        }
        void* input = reinterpret_cast<void*>(game::wordAt(entry->m_input, kFtInputMain));
        return game::isRam(input) ? input : NULL;
    }

    static bool anyPortChanged()
    {
        for (int i = 0; i < kMaxSlots; i++)
        {
            if (s_portChanged[i])
            {
                return true;
            }
        }
        return false;
    }

    static void driveControlledPort(int i, int ctrlPort, void* input)
    {
        setControllerOf(i, ctrlPort);
        setCpuType(input, kCpuTypeControl);
        // Enable P+ ButtonPresses.asm (0x80575C04) analog C-Stick & L/R
        // capture into LA-Float[34..37] and pass hardware pad through untouched.
        setHumanPadFlag(input, 1);
    }

    static void applyControlledPort(int i, s8 savedPort, u8 savedType, u8 savedHuman, int ctrlPort, void* input)
    {
        s_savedPort[i] = savedPort;
        s_savedType[i] = savedType;
        s_savedHumanFlag[i] = savedHuman;
        s_portChanged[i] = true;
        driveControlledPort(i, ctrlPort, input);
    }

    static void restorePort(int playerNo, bool updatePatch)
    {
        if (playerNo >= 0 && playerNo < kMaxSlots && s_portChanged[playerNo])
        {
            setControllerOf(playerNo, s_savedPort[playerNo]);
            void* input = liveCpuInput(playerNo);
            if (input != NULL)
            {
                setCpuType(input, s_savedType[playerNo]);
                setHumanPadFlag(input, s_savedHumanFlag[playerNo]);
            }
            s_portChanged[playerNo] = false;
            TM_LOG("cpu: P%d controller port back to %d, CPU type %d\n", playerNo + 1, s_savedPort[playerNo],
                   s_savedType[playerNo]);
            if (updatePatch && !anyPortChanged())
            {
                game::trainingControllerSuppress(game::kControllerOwnerControlledBy, false);
            }
        }
    }

    static void restoreAllPorts(bool suppressOff)
    {
        for (int i = 0; i < kMaxSlots; i++)
        {
            restorePort(i, false);
        }
        if (suppressOff)
        {
            game::trainingControllerSuppress(game::kControllerOwnerControlledBy, false);
        }
    }

    void clearTools(bool clearLabels)
    {
        s_moving = false;
        s_mover.playerNo = -1;
        s_moveX = s_moveY = 0.0f;
        s_freezeRequest = false;
        if (clearLabels)
        {
            g_moveCpuLabel[0] = g_freezeCpuLabel[0] = '\0';
        }
    }

    void syncMoveTarget(const Fighter* fighter, float x, float y)
    {
        if (!s_moving || s_brains == NULL || fighter == NULL)
        {
            return;
        }
        for (int i = 0; i < kMaxSlots; i++)
        {
            if (s_brains[i].placed && s_brains[i].f == fighter)
            {
                s_brains[i].moveX = x;
                s_brains[i].moveY = y;
            }
        }
    }

    static bool anyBrainControlled()
    {
        if (s_brains == NULL)
        {
            return false;
        }
        for (int i = 0; i < kMaxSlots; i++)
        {
            if (sourceOf(i) == &s_brains[i])
            {
                return true;
            }
        }
        return false;
    }

    static void clearAuxSlot(int i)
    {
        s_aux->handed[i].frame = game::kNoFrame;
        s_aux->playbackSeen[i].frame = game::kNoFrame;
    }

    void controlledByChanged()
    {
        if (opts().controlledBy == 0)
        {
            restoreAllPorts(false);
            // Let recording claim the port and patch owner bit before dropping
            // ours, so 0x80962d0c never unpatches when CPU Mode stays active.
            record::reconcileController();
            game::trainingControllerSuppress(game::kControllerOwnerControlledBy, false);
        }
    }

    // ---- cues and holds (cue.h) ---------------------------------------------------

#if TM_TEST_TELEMETRY
    static void cueTest(int playerNo, s32 now)
    {
        if (s_aux == NULL)
        {
            return;
        }
        CueTestBlock& b = s_aux->cueTest;
        if (b.playerNo != playerNo)
        {
            return;
        }
        if (b.generation != b.seen)
        {
            b.seen = b.generation;
            b.opFrame = now;
            switch (b.op)
            {
            case kOpCue:
                cue(playerNo, b.list, b.index, b.delay > 0 ? now + b.delay - 1 : kCueAsap);
                break;
            case kOpCancel:
                cueCancel(playerNo);
                break;
            case kOpHold:
            case kOpHoldRepeat:
                hold(playerNo, b.buttons, b.x, b.y, b.ref, b.op == kOpHoldRepeat);
                break;
            default:
                holdRelease(playerNo);
                break;
            }
        }
        b.state = cueState(playerNo);
        b.start = cueStart(playerNo);
    }
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void Brain::reset()
    {
        memset(&state, 0, reinterpret_cast<u8*>(&ledgeState) - reinterpret_cast<u8*>(&state));
        prevStatus = -1;
        gravity = 0.1f;
        lastPress = techFrom = -1000;
        playSlot = -1;
        randomSide = 1.0f;
        frozenStatus = -1;
        comboEscDelayPicked = -1;
        ledgeStateReset(ledgeState);
        if (player >= 0)
        {
            main::extraPPlusRecoveryReset(player);
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void Brain::released(const Owner& who)
    {
        noReactionOn(who, false);
        restorePort(who.playerNo);
        unfreeze(who);
        reset();
        player = -1;
        if (opts().control != kControlLab || !anyBrainControlled())
        {
            clearTools(true);
        }
    }

    void Brain::noReactionOn(const Owner& who, bool on)
    {
        if (on || noReaction)
        {
            noReaction = on;
            setNoReaction(fighterOf(who.entryId, false), on);
            setNoReaction(fighterOf(who.entryId, true), on);
        }
    }

    void Brain::setBodiesMotion(int entryId, Fighter* main, float rate)
    {
        if (main != NULL)
        {
            setMotionRate(main, rate);
        }
        Fighter* nana = fighterOf(entryId, true);
        if (nana != NULL && nana != main)
        {
            setMotionRate(nana, rate);
        }
    }

    void Brain::enterIdle(Frame& out, const Owner& who)
    {
        state = kIdle;
        hits = 0;
        shieldKind = false;
        idle(out, who);
    }

    void Brain::enterDown(Frame& out, const Owner& who)
    {
        state = kDown;
        downFrames = 0;
        missWait = 0;
        getupInput(out, who);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void Brain::enterCounter(Frame& out, const Owner& who)
    {
        actionable = 0;
        comboEscDelayPicked = -1;
        state = kCounter;
        counter(out, who);
    }

    void Brain::holdShield(Frame& out)
    {
        out.buttons = kGuard;
        int angle = opts().shieldAngle;
        if (angle == kAngleNeutral)
        {
            return;
        }
        bool up = v.status == game::kStatusGuard || v.status == game::kStatusGuardDamage;
        if (!up)
        {
            tiltFrames = 0;
            return;
        }
        if (tiltFrames < kTiltRamp)
        {
            tiltFrames++;
        }
        float k = game::i2fScale(tiltFrames, 1.0f / kTiltRamp);
        switch (angle)
        {
        case kAngleUp:
            out.y = k;
            break;
        case kAngleDown:
            out.y = -k;
            break;
        case kAngleTowards:
            out.x = k * toward;
            break;
        default:
            out.x = -k * toward;
            break;
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void Brain::clearAction(int nextState)
    {
        resetActionState(state, shieldKind, powershield, playSlot, nextState);
        script = NULL;
        pending = NULL;
        comboEscDelayPicked = -1;
        actionable = 0;
    }

    bool Brain::held(Frame& out, const Owner& who)
    {
        if (who.playerNo < 0 || who.playerNo >= kMaxSlots)
        {
            return false;
        }
        const Cue& q = s_aux->cues[who.playerNo];
        if (q.hold)
        {
            out.buttons = q.repeat && (lastButtons(slot) & q.holdButtons) != 0 ? 0 : q.holdButtons;
            stick(out, q.holdX, q.holdY, q.holdRef);
        }
        return q.hold;
    }

    inline void Brain::remember()
    {
        havePrev = true;
        prevHitlag = v.hitlag;
        prevDamageHitlag = v.damageHitlag;
        prevHitstun = v.hitstun;
        prevShieldStun = v.shieldStun;
        prevStatus = v.status;
        prevVy = v.vy;
        if (!v.air)
        {
            airVy = 0.0f;
        }
        else if (v.hitlag == 0 && prevHitlag == 0)
        {
            airVy = v.vy;
        }
        prevAir = v.air;
    }

    void Brain::unfreeze(const Owner& who)
    {
        if (!frozen)
        {
            return;
        }
        frozen = false;
        setBodiesMotion(who.entryId, fighterOf(who.entryId, false), 1.0f);
        TM_LOG("cpu: P%d unfrozen\n", who.playerNo + 1);
    }

    inline bool Brain::tools(const Owner& who, const Frame& produced, Frame& out)
    {
        const CpuOptions& c = opts();
        if (c.controlledBy != 0 && who.playerNo >= 0 && who.playerNo < kMaxSlots)
        {
            if (!s_portChanged[who.playerNo])
            {
                if (game::trainingControllerOwners() == 0)
                {
                    s_origPort[who.playerNo] = static_cast<s8>(controllerOf(who.playerNo));
                }
                s_savedPort[who.playerNo] = s_origPort[who.playerNo];
                s_savedType[who.playerNo] = static_cast<u8>(cpuType(who.input));
                s_savedHumanFlag[who.playerNo] = humanPadFlag(who.input);
                s_portChanged[who.playerNo] = true;
                TM_LOG("cpu: P%d controlled by port %d\n", who.playerNo + 1, c.controlledBy);
            }
            game::trainingControllerSuppress(game::kControllerOwnerControlledBy, true);
            driveControlledPort(who.playerNo, c.controlledBy, who.input);
            passThrough(who.slot);
            out = produced;
            reset();
            return true;
        }
        restorePort(who.playerNo);
        if (who.playerNo >= 0 && who.playerNo < kMaxSlots && game::trainingControllerOwners() == 0)
        {
            s_origPort[who.playerNo] = static_cast<s8>(controllerOf(who.playerNo));
        }
        if (s_freezeRequest && !frozen && freezeGen != s_freezeGen)
        {
            freezeGen = s_freezeGen;
            frozen = true;
            frozenStatus = v.status;
            TM_LOG("cpu: P%d frozen in status %x\n", who.playerNo + 1, v.status);
        }
        if (frozen && (!s_freezeRequest || v.status != frozenStatus))
        {
            // A hit or anything else that changes the status lets it go,
            // as the game resets the animation speed then.
            unfreeze(who);
            if (s_freezeRequest)
            {
                bool anyFrozen = false;
                if (s_brains != NULL)
                {
                    for (int i = 0; i < kMaxSlots; i++)
                    {
                        if (s_brains[i].frozen)
                        {
                            anyFrozen = true;
                            break;
                        }
                    }
                }
                if (!anyFrozen)
                {
                    s_freezeRequest = false;
                    g_freezeCpuLabel[0] = '\0';
                }
            }
        }
        if (!s_freezeRequest)
        {
            frozenStatus = -1;
        }
        if (frozen)
        {
            setBodiesMotion(who.entryId, f, 0.0f);
            return true;
        }
        if (s_moving)
        {
            if (!placed)
            {
                placed = true;
                moveX = v.x;
                moveY = v.y;
            }
            if (!v.air)
            {
                requestStatus(f, game::kStatusFall);
            }
            moveX += s_moveX * kMoveSpeed;
            moveY += s_moveY * kMoveSpeed;
            placeAt(f, moveX, moveY);
            if (!who.sub && game::fighterKind(who.entryId, false) == game::kOlimarFtKind)
            {
                main::extraWarpOlimarPikmin(f, game::kOlimarFlagAirborne | game::kOlimarFlagMoveDrag);
            }
            return true;
        }
        if (placed)
        {
            placed = false;
            reset();
        }
        return false;
    }

    bool cue(int playerNo, int list, int index, s32 frame)
    {
        Cue* q = cueOf(playerNo);
        if (q == NULL || actionKind(list, index) == kActionNone)
        {
            return false;
        }
        q->list = static_cast<s8>(list);
        q->index = static_cast<u8>(index);
        q->frame = frame;
        q->start = -1;
        q->state = kCueWaiting;
        q->custom = NULL;
        return true;
    }

    bool cueAction(int playerNo, const Action* a, int list, s32 frame)
    {
        // Any index with a script passes cue's check; the action replaces it.
        if (a == NULL || a->steps == NULL || !cue(playerNo, list, 1, frame))
        {
            return false;
        }
        cueOf(playerNo)->custom = a;
        return true;
    }

    void cueReset(int playerNo)
    {
        cueCancel(playerNo);
        holdRelease(playerNo);
        if (s_brains == NULL)
        {
            return;
        }
        for (int i = 0; i < kMaxSlots; i++)
        {
            Brain& b = s_brains[i];
            if (b.player == playerNo && !b.frozen)
            {
                // The game still counts from the CPU's last guard press.
                s32 press = b.lastPress;
                b.reset();
                b.lastPress = press;
            }
        }
    }

    s32 techReady(int playerNo)
    {
        if (s_brains == NULL)
        {
            return 0;
        }
        for (int i = 0; i < kMaxSlots; i++)
        {
            if (s_brains[i].player == playerNo)
            {
                return s_brains[i].lastPress + kTechGap;
            }
        }
        return 0;
    }

    int cueState(int playerNo)
    {
        Cue* q = cueOf(playerNo);
        return q != NULL ? q->state : static_cast<int>(kCueNone);
    }

    s32 cueStart(int playerNo)
    {
        Cue* q = cueOf(playerNo);
        return q != NULL && q->state >= kCueRunning ? q->start : -1;
    }

    void cueCancel(int playerNo)
    {
        Cue* q = cueOf(playerNo);
        if (q == NULL)
        {
            return;
        }
        for (int i = 0; s_brains != NULL && i < kMaxSlots && q->state == kCueRunning; i++)
        {
            Brain& b = s_brains[i];
            if (b.player == playerNo && b.state == kAfter)
            {
                b.script = NULL;
                b.pending = NULL;
                b.playSlot = -1;
            }
        }
        q->state = kCueNone;
    }

    void hold(int playerNo, u32 buttons, float x, float y, int ref, bool repeat)
    {
        Cue* q = cueOf(playerNo);
        if (q != NULL)
        {
            q->hold = true;
            q->repeat = repeat;
            q->holdButtons = static_cast<u16>(buttons);
            q->holdX = x;
            q->holdY = y;
            q->holdRef = static_cast<u8>(ref);
        }
    }

    void holdRelease(int playerNo)
    {
        Cue* q = cueOf(playerNo);
        if (q != NULL)
        {
            q->hold = false;
        }
    }

    // The opponent the CPU orients to: recent attacker first, else nearest human, else nearest other.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void setIntangibleBoth(const Owner& who, Fighter* f, int frames)
    {
        setIntangible(f, frames);
        Fighter* nana = fighterOf(who.entryId, true);
        if (nana != NULL && nana != f)
        {
            setIntangible(nana, frames);
        }
    }

    static void updateCpuShield(const CpuOptions& c, Fighter* fighter, int status, bool& hit, bool reentry)
    {
        if (stepCpuShield(c.infiniteShields, status, hit, reentry))
        {
            setShieldHealth(fighter, c.shieldHealth);
        }
    }

#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static bool hasGuardDamageReentry(int entryId, s32 now)
    {
        const game::Tracked* selfTrk = game::trackedEntry(entryId);
        if (selfTrk != NULL && selfTrk->cur.frame == now)
        {
            for (int k = 0; k < selfTrk->eventCount; k++)
            {
                if (selfTrk->events[k].status == game::kStatusGuardDamage)
                {
                    return true;
                }
            }
        }
        return false;
    }

    static float opponentX(const Owner& who, float selfX, float fallback)
    {
        int recentAttackerEntryId = -1;
        const game::Tracked* self = game::trackedEntry(who.entryId);
        if (self != NULL && self->lastReceived.other >= 0 && self->lastReceived.frame != game::kNoFrame
            && (game::trackerFrame() - self->lastReceived.frame) <= 90)
        {
            const game::Tracked* atk = game::tracked(self->lastReceived.other);
            if (atk != NULL && atk->used)
            {
                recentAttackerEntryId = atk->entryId;
            }
        }
        const gmGlobalModeMelee* mm =
            (game::isRam(g_GameGlobal) && game::isRam(g_GameGlobal->m_modeMelee)) ? g_GameGlobal->m_modeMelee : NULL;
        bool isTeams = mm != NULL && mm->m_meleeInitData.m_isTeams;
        s8 selfTeam = (isTeams && who.playerNo >= 0 && who.playerNo < MAX_PLAYERS)
                          ? mm->m_playersInitData[who.playerNo].m_teamNo
                          : -1;
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        OpponentCandidate cands[game::kMaxFighters];
        int count = 0;
        for (int i = 0; i < n; i++)
        {
            game::FighterState st;
            if (!game::readState(refs[i], st))
            {
                continue;
            }
            cands[count].entryId = refs[i].entryId;
            cands[count].playerNo = refs[i].playerNo;
            cands[count].human = humanPlayer(refs[i].playerNo);
            cands[count].outOfPlay = game::outOfPlay(st.status, true);
            cands[count].sameTeam = isTeams && selfTeam >= 0 && refs[i].playerNo >= 0
                                    && refs[i].playerNo < MAX_PLAYERS
                                    && mm->m_playersInitData[refs[i].playerNo].m_teamNo == selfTeam;
            cands[count].x = st.x;
            count++;
        }
        return selectOpponentX(cands, count, who.entryId, recentAttackerEntryId, selfX, fallback);
    }

}
}
#include "main/cpu/options_di_sdi.hpp"
#include "main/cpu/options_tech.hpp"
#include "main/cpu/options_counters.hpp"
#undef TM_OPTIONS_CPP_INTERNAL

namespace tm {
namespace cpu {
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool grabbedStatus(int s)
    {
        const u32 u = static_cast<u32>(s);
        return (u - game::kStatusCapturePulled
                <= static_cast<u32>(game::kStatusCaptureDamage - game::kStatusCapturePulled))
               || (u - 0xCCu <= 0x0Fu && u != 0xD5u && u != 0xD8u) || (u - 0xE6u <= 0x05u) || u == 0xEEu || u == 0xFAu
               || (u - 0x102u <= 0x08u);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    bool Brain::next(const Owner& who, const Frame& produced, Frame& out)
    {
        player = who.playerNo;
        f = fighterOf(who.entryId, false);
        if (f == NULL || !readView(f, v))
        {
            return false;
        }
        const main::Settings& st = main::settings();
        const CpuOptions& c = st.cpu.options;
        out.buttons = 0;
        out.x = 0.0f;
        out.y = 0.0f;
        float ox = opponentX(who, v.x, v.x + v.lr);
        float dx = ox - v.x;
        oppDist = math::absf(dx);
        toward = ox == v.x ? v.lr : math::signf(dx);

        const bool isPassive = passiveStatus(v.status);
        const bool isAnyPassive = isPassiveTechStatus(v.status);
        // Tech Sound: fires on the tech's distinguishable frame without Tech
        // Invisibility Delay.
        if (c.techSound && isPassive)
        {
            int dist = game::techDistinguishable(game::fighterKind(who.entryId, who.sub));
            // v.motionFrame is the 0-indexed frame the previous step ended on;
            // the coming step plays motionFrame + 1 (0-indexed), i.e.
            // motionFrame + 2 in 1-indexed animation frames.
            int stateFrame = game::f2i(v.motionFrame) + 2;
            if (!techSounded && game::techSoundFrame(stateFrame, dist))
            {
                techSounded = true;
                int handle = playSound(f, kTechSoundId);
                TM_LOG("cpu: P%d tech sound at tech frame %d (handle %d)\n", who.playerNo + 1, stateFrame, handle);
            }
        }
        else
        {
            techSounded = false;
        }

        if (tools(who, produced, out))
        {
            return true;
        }
        // KO'd: reset state while the CPU is out of play or respawning so the
        // respawned fighter does not finish a stale counter action.
        if ((v.status == game::kStatusDead || v.status == game::kStatusStandby || v.status == game::kStatusRebirth)
            && (state != kIdle || hits != 0 || script != NULL || pending != NULL || playSlot >= 0 || recovering))
        {
            TM_LOG("cpu: P%d KO'd (status %x): options state reset, frame %u\n", who.playerNo + 1, v.status,
                   frameOf(slot));
            reset();
        }
        bool ret = true;
        do
        {
            // Cleanly drop off the respawn halo (Rebirth = 0xBE) instead of waiting
            // out the full platform timer. Alternate neutral/down so both hold-down
            // and flick-down checks drop immediately once the halo settles.
            if (v.status == game::kStatusRebirth && !held(out, who))
            {
                out.y = (frameOf(slot) & 1u) != 0u ? -1.0f : 0.0f;
                break;
            }
            const bool isGrabbed = grabbedStatus(v.status);
            const bool isDown = downStatus(v.status);
            const bool isTumble = tumbleStatus(v.status);
            const bool isAirTumble = v.air && isTumble;
            const bool isSlip = slipTechStatus(v.status);
            const bool isClatter = isClatterStatus(v.status);
            const bool isFootstool = isFootstoolVictimStatus(v.status);
            const u32 prevBtns = lastButtons(slot);

            // A hit the recording handed over: the options have the CPU again.
            const s32 now = game::trackerFrame();
            const bool validPno = who.playerNo >= 0 && who.playerNo < kMaxSlots;
            bool handed = false;
            bool handedCounter = false;
            if (validPno)
            {
                Handed& hand = s_aux->handed[who.playerNo];
                if (hand.frame != game::kNoFrame)
                {
                    s32 age = now - hand.frame;
                    if (age >= 0 && age <= kHandFrames && !isGrabbed)
                    {
                        handed = true;
                        handedCounter = hand.counter;
                        if (hand.counter && hand.hits > 0)
                        {
                            hits = hand.hits - 1; // counted again below
                        }
                    }
                    hand.frame = game::kNoFrame;
                }
            }
            // Only victim hitlag counts as a hit: attacker hitlag has isDamage()
            // false (0x8083FFC0), damage hitlag true (0x8076D32C). Shield hitlag
            // also has isDamage() false (0x80840690) and keys on Guard_Damage.
            // Pummels while held and hits under Intangibility are not counted.
            bool guardReentry = (v.status == game::kStatusGuardDamage) && hasGuardDamageReentry(who.entryId, now);
            bool newHit = cpuNewHitTriggered(handed, havePrev, v.damageHitlag, v.hitlag, prevHitlag, prevDamageHitlag,
                                             noReaction, v.status, v.shieldStun, prevShieldStun, prevStatus, v.hitstun,
                                             prevHitstun, isGrabbed, guardReentry);
            Cue dummyCue;
            memset(&dummyCue, 0, sizeof(dummyCue));
            Cue& q = validPno ? s_aux->cues[who.playerNo] : dummyCue;
#if TM_TEST_TELEMETRY
            cueTest(who.playerNo, now);
#endif

            if (!v.air && v.hitstun == 0 && v.hitlag == 0)
            {
                groundY = v.y;
                groundKnown = true;
            }
            if (v.air && prevAir)
            {
                float g = prevVy - v.vy;
                if (g > 0.02f && g < 0.5f)
                {
                    gravity = g;
                }
            }

            if (newHit)
            {
                actionable = 0;
                comboEscDelayPicked = -1;
                script = NULL;
                pending = NULL;
                playSlot = -1;
                powershield = 0;
                hits++;
                if (v.status == game::kStatusGuardDamage)
                {
                    state = kShieldStun;
                    shieldKind = true;
                    if (c.shieldTiming == kShieldTimingFullMove)
                    {
                        main::extraShieldHoldFullMove(who.playerNo, who.entryId, v, true);
                    }
                }
                else if (handedCounter)
                {
                    // On CPU Hit: count the hit and move straight to the counter state.
                    state = kCounter;
                    shieldKind = false;
                    TM_LOG("cpu: P%d hit %d handed over by the playback: counter, hitlag %d hitstun %d, frame %u\n",
                           who.playerNo + 1, hits, v.hitlag, v.hitstun, frameOf(slot));
                }
                else
                {
                    // Simulate Tech Trap: docs/internals.md, "CPU tech timing".
                    if (tumbleStatus(prevStatus) && c.techTrap != kTrapOff)
                    {
                        trapPress = c.techTrap == kTrapLatest;
                        techFrom = now + kTechGap - kTrapEarly;
                    }
                    state = kHit;
                    shieldKind = false;
                    chooseDi(c);
                    sdiDone = hitlagFrame = afterHitlag = 0;
                    techChosen = false;
                    counterIfNoTumble = false;
                    TM_LOG("cpu: P%d hit %d: hitlag %d hitstun %d, di %d,%d sdi %d,%d asdi %d,%d, frame %u\n",
                           who.playerNo + 1, hits, v.hitlag, v.hitstun, game::f2i(tdiX * 100.0f),
                           game::f2i(tdiY * 100.0f), game::f2i(sdiX * 100.0f), game::f2i(sdiY * 100.0f),
                           haveAsdi ? game::f2i(asdiX * 100.0f) : 0, haveAsdi ? game::f2i(asdiY * 100.0f) : 0,
                           frameOf(slot));
                    TM_LOG("cpu: P%d hit %d: di kind %d, status %x after %x\n", who.playerNo + 1, hits, diKind,
                           v.status, prevStatus);
                }
            }
            if (isGrabbed && state != kGrabbed)
            {
                clearAction(kGrabbed);
            }
            if (c.clatterEscape != kMashNone && isClatter && state != kClatter)
            {
                clearAction(kClatter);
            }
            // Entering a techable slip (Slip 0x89 / Slip_Down 0x8A) or footstool
            // victim animation (0x6E..0x71) without a damage hit: slip goes to
            // kTechFall so Tech and Slip_Wait Get Up both run; footstool goes to
            // kCounter so Combo Escape / Ground & Air Counters fire on the first
            // actionable frame while Tread_Fall (0x71) still runs techInput on
            // landing via isAirTumble.
            bool slipEnter = isSlip && !slipTechStatus(prevStatus) && !newHit && state != kHit;
            bool footstoolEnter = cpuFootstoolEntered(v.status, prevStatus, newHit);
            if (slipEnter || footstoolEnter)
            {
                clearAction(footstoolEnter ? kCounter : kTechFall);
                if (footstoolEnter)
                {
                    hits++;
                }
                techChosen = false;
                techPressed = false;
                counterIfNoTumble = false;
            }
            // Put in tumble or down without a hit: tech and get up.
            if (state == kIdle && v.hitlag == 0)
            {
                if (isAirTumble)
                {
                    state = kTechFall;
                    techChosen = false;
                    counterIfNoTumble = false;
                }
                else if (isDown)
                {
                    state = kDown;
                    downFrames = 0;
                    missWait = 0;
                }
            }

            updateCpuShield(c, f, v.status, shieldHit, guardReentry);
            Fighter* nana = (c.infiniteShields != kShieldsOff) ? fighterOf(who.entryId, true) : NULL;
            if (nana != NULL && nana != f)
            {
                View nv;
                int nanaStatus = readView(nana, nv) ? nv.status : v.status;
                updateCpuShield(c, nana, nanaStatus, nanaShieldHit, false);
            }
            else if (c.infiniteShields == kShieldsOff)
            {
                nanaShieldHit = false;
            }
            if (c.intangible == kIntangiblePassThrough)
            {
                setIntangibleBoth(who, f, 2);
            }
            noReactionOn(who, c.intangible == kIntangibleNoReaction);

            // Active Tech Practice drivers and Scenario Presets preempt Lab
            // recovery, ledge, knockdown, and counter behaviors while they
            // claim the CPU; General Lab proximity triggers yield while Brain
            // has active hit/shield/counter/delay/script/recording/cue work.
            bool playingRec = false;
            if (cpuCanPreemptForExtra(main::extraDrill(0, NULL), state == kIdle, script != NULL, pending != NULL,
                                      playSlot, q.state, q.hold, recovering)
                && main::extraScenarioCpuStep(who, v, f, out, prevBtns))
            {
                clearAction(kIdle);
                if (recovering)
                {
                    recovering = false;
                    if (player >= 0)
                    {
                        main::extraPPlusRecoveryReset(player);
                    }
                }
            }
            else
            {

            // On-ledge reversal / getup option (ledge_logic.h): preempts Game AI /
            // PPlusAI recovery only while hanging on the ledge or completing an
            // on-stage getup. Once airborne after Drop or Jump, normal recovery /
            // lab state resumes cleanly.
            bool busyForLedge = (state == kHit && (v.hitstun > 0 || v.hitlag > 0)) || state == kGrabbed
                                || state == kClatter || v.hitlag > 0 || q.state != kCueNone || q.hold;
            if (stepLedge(out, who, c, busyForLedge))
            {
                break;
            }

            // Offstage / ledge recovery routing (Game AI, PPlusAI, or Off).
            // Runs only after hitlag/hitstun, grabs, cues, and active counter
            // scripts finish so DI/SDI and counter actions are never interrupted.
            int recMode = c.recovery;
            if (st.comboTrainer.enabled && st.comboTrainer.recoveryTrainer)
            {
                recMode = kRecoveryPPlusAi;
            }
            int wallLead = techLeadForLockout(c.techLockout, kTechLead, kTechLeadEarly);
            bool wallTechSoon = state == kTechFall && c.tech != kTechNone && isAirTumble
                                && framesToWall(wallLead, ecbLift()) >= 0;
            bool activeCounterWork = cpuCounterActiveWork(state == kCounter, v.air, v.hitlag, v.hitstun,
                                                          script != NULL, pending != NULL, playSlot, isFootstool);
            bool busyWithLab = state == kHit || state == kGrabbed || state == kClatter || state == kShieldStun
                               || state == kDown || v.hitlag > 0 || v.hitstun > 0 || activeCounterWork || wallTechSoon
                               || v.status == game::kStatusCaptureThrown || isDown
                               || (state == kTechFall && (isSlip || !v.air)) || q.state != kCueNone || q.hold
                               || (state == kAfter && (script != NULL || pending != NULL || playSlot >= 0));
            if (recMode != kRecoveryOff && !busyWithLab)
            {
                bool onCliff = cliffStatus(v.status);
                float floorY = 0.0f;
                bool hasFloor = !v.air || groundBetween(f, v.x, v.y + 4.0f, 0.0f, -kRayDown, floorY);
                if (onCliff || (v.air && (!hasFloor || recovering)))
                {
                    if (state == kTechFall || state == kAfter || state == kCounter)
                    {
                        clearAction(kIdle);
                    }
                    if (canSpoofWallTech(onCliff, hasFloor, c, now, techFrom))
                    {
                        spoofWallTechTrigger(f);
                    }
                    if (recMode == kRecoveryPPlusAi && main::extraLoaded())
                    {
                        if (main::extraPPlusRecovery(who, v, f, out, prevBtns))
                        {
                            recovering = true;
                            break;
                        }
                        recovering = false;
                    }
                    else
                    {
                        // Game AI (default, or PPlusAI fallback when extra is absent):
                        // returning false unsilences the slot so Brawl/P+'s native AI
                        // recovers and exits CliffWait cleanly.
                        recovering = true;
                        ret = false;
                        break;
                    }
                }
            }
            if (recovering)
            {
                recovering = false;
                if (player >= 0)
                {
                    main::extraPPlusRecoveryReset(player);
                }
                if (state == kIdle && !v.air)
                {
                    hits = 0;
                }
            }

            // A cue that starts has this frame, whatever the state.
            if (!cueNow(out, who, q))
            {
                const bool actable = canAct(v);
                switch (state)
                {
                case kIdle:
                    idle(out, who);
                    break;
                case kShieldStun:
                    if (v.air || !guardStatus(v.status))
                    {
                        enterIdle(out, who);
                        break;
                    }
                    holdShield(out);
                    if (actable)
                    {
                        if (c.shieldTiming == kShieldTimingFullMove
                            && main::extraShieldHoldFullMove(who.playerNo, who.entryId, v, false))
                        {
                            break;
                        }
                        enterCounter(out, who);
                    }
                    break;
                case kGrabbed:
                    if (isGrabbed)
                    {
                        grabbed(out, c, prevBtns);
                    }
                    else if (v.status == game::kStatusCaptureCut || v.status == game::kStatusCaptureJump)
                    {
                        // released: the counter follows once actionable (release counts as a hit)
                    }
                    else if (prevStatus == game::kStatusCaptureCut || prevStatus == game::kStatusCaptureJump)
                    {
                        hits++;
                        shieldKind = false;
                        TM_LOG("cpu: P%d released from a grab (%x), hit %d, frame %u\n", who.playerNo + 1, prevStatus,
                               hits, frameOf(slot));
                        enterCounter(out, who);
                    }
                    else if (!newHit)
                    {
                        state = kAfter;
                    }
                    break;
                case kClatter:
                    if (c.clatterEscape != kMashNone && isClatter)
                    {
                        clatter(out, c, prevBtns);
                    }
                    else
                    {
                        enterIdle(out, who);
                    }
                    break;
                case kHit:
                    if (v.hitlag > 0)
                    {
                        out.buttons = trapPress ? kGuard : 0;
                        trapPress = false;
                        hitlag(out, c);
                        if (isAirTumble || isSlip)
                        {
                            // P+ allows tech presses during hitlag (MoveDef/Misc.asm:714-806).
                            techInput(out, who, false);
                        }
                        break;
                    }
                    afterHitlag++;
                    if (afterHitlag <= kDiHold)
                    {
                        out.x = tdiX;
                        out.y = tdiY;
                    }
                    if (isDown)
                    {
                        enterDown(out, who);
                    }
                    else if (isAnyPassive)
                    {
                        state = kCounter;
                    }
                    else if (isSlip)
                    {
                        techInput(out, who, afterHitlag > kDiHold);
                    }
                    else if ((actable || justOut()) && isAirTumble
                             && tumbleLandingKeepsTech(true, st.comboTrainer.enabled != 0,
                                                       framesToLand(kTechPressWindow - 1, ecbLift())))
                    {
                        // Out of hitstun in tumble just before landing: the
                        // Tech / Get Up options decide, the counter runs after
                        // the tech (kTechFall -> kCounter on Passive).
                        TM_LOG("cpu: P%d out of hitstun in tumble before landing: tech %d decides, frame %u\n",
                               who.playerNo + 1, techChosen ? tech : -1, frameOf(slot));
                        state = kTechFall;
                        counterIfNoTumble = true;
                        techInput(out, who, afterHitlag > kDiHold);
                    }
                    else if (actable || justOut())
                    {
                        state = kCounter;
                        out.x = out.y = 0.0f;
                        counter(out, who);
                    }
                    else if (isAirTumble)
                    {
                        techInput(out, who, afterHitlag > kDiHold);
                    }
                    break;
                case kTechFall:
                    if (isSlip)
                    {
                        techInput(out, who);
                    }
                    else if (!v.air)
                    {
                        if (isDown)
                        {
                            enterDown(out, who);
                        }
                        else
                        {
                            state = isPassive ? kCounter : kAfter;
                            downFrames = 0;
                            missWait = 0;
                        }
                    }
                    else if (isAnyPassive)
                    {
                        state = kCounter;
                    }
                    else if (!isTumble)
                    {
                        // Weak knockback ends in Fall, not tumble: no tech,
                        // so the counter the landing was kept for runs.
                        if (counterIfNoTumble && actable)
                        {
                            counterIfNoTumble = false;
                            state = kCounter;
                            counter(out, who);
                        }
                        else
                        {
                            state = kAfter;
                        }
                    }
                    else
                    {
                        techInput(out, who);
                    }
                    break;
                case kDown:
                    if (!isDown)
                    {
                        enterCounter(out, who);
                    }
                    else if (!held(out, who))
                    {
                        getupInput(out, who);
                    }
                    break;
                case kCounter:
                    if (!v.air && isDown)
                    {
                        // Missed tech while waiting out Counter Delay: run Get Up.
                        actionable = 0;
                        comboEscDelayPicked = -1;
                        enterDown(out, who);
                    }
                    else
                    {
                        counter(out, who);
                        if (state == kCounter && isAirTumble)
                        {
                            techInput(out, who);
                        }
                    }
                    break;
                case kAfter:
                    if (runPlay(out))
                    {
                        playingRec = true;
                        break;
                    }
                    if (runScript(out))
                    {
                        break;
                    }
                    // A press the game did not take is made again once the CPU can
                    // act, for up to kMaxWait; meanwhile the CPU is not free, so no
                    // recovery starts. Actions no status change shows (kEndsWithSteps)
                    // are done when their steps are.
                    if (pending != NULL)
                    {
                        bool shown = (pending->flags & kEndsWithSteps) || started();
                        if (shown || ++tries > kMaxWait)
                        {
                            pending = NULL;
                            if (q.state == kCueRunning)
                            {
                                q.state = shown ? kCueDone : kCueMissed;
                            }
                        }
                        else
                        {
                            if (actable)
                            {
                                TM_LOG("cpu: P%d counter not taken (status %x), again, frame %u\n", who.playerNo + 1,
                                       v.status, frameOf(slot));
                                startScript(pending->steps, true);
                                runScript(out);
                            }
                            else if (shieldKind && guardStatus(v.status))
                            {
                                holdShield(out);
                            }
                            break;
                        }
                    }
                    if (q.state == kCueRunning)
                    {
                        q.state = kCueDone;
                    }
                    if (actable && !v.air)
                    {
                        enterIdle(out, who);
                    }
                    else if (isAirTumble)
                    {
                        techInput(out, who);
                    }
                    else if (!v.air && isDown)
                    {
                        // Missed tech after the counter action: run Get Up.
                        enterDown(out, who);
                    }
                    else if (isAnyPassive)
                    {
                        // Successful ground, wall, or ceiling tech after an air counter runs the counter.
                        state = kCounter;
                        actionable = 0;
                        comboEscDelayPicked = -1;
                    }
                    break;
                default:
                    state = kIdle;
                    break;
                }
            }
            }
            if (!playingRec && playSlot < 0 && !q.hold)
            {
                applyAutoLCancel(out, c, prevBtns);
            }
            if ((out.buttons & kGuard) != 0 && (prevBtns & kGuard) == 0)
            {
                lastPress = now;
            }
            // A hit or a grab took the CPU out of the cue's action.
            if (q.state == kCueRunning && state != kAfter)
            {
                q.state = kCueMissed;
            }
        } while (false);

        remember();
        return ret;
    }

    // What a savestate keeps besides the brains: the random generator, the
    // tools that act across frames, and Controlled By's saved port/CPU type so
    // a load can restore or re-apply them to match the current setting.
    struct Saved {
        Brain brains[kMaxSlots];
        u32 rng;
        s32 savedFrame;
        bool moving;
        int moverPlayer;
        bool freezeRequest;
        u32 freezeGen;
        char moveLabel[12];
        char freezeLabel[12];
        Cue cues[kMaxSlots];
        bool portChanged[kMaxSlots];
        s8 savedPort[kMaxSlots];
        u8 savedType[kMaxSlots];
        u8 savedHumanFlag[kMaxSlots];
    };
    struct OptionsHeap {
        Brain brains[kMaxSlots];
        Saved saved[savestate::kSlotCount];
        OptionsAux aux;
    };
    static OptionsHeap* s_heap = NULL;
    static Saved* s_saved = NULL;

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void copyBrainState(Brain& dst, const Brain& src)
    {
        const u8* s = reinterpret_cast<const u8*>(&src.slot);
        u32 bytes = sizeof(Brain) - static_cast<u32>(s - reinterpret_cast<const u8*>(&src));
        memcpy(&dst.slot, s, bytes);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static s32 nextStepFrame()
    {
        return nextTrackerStep(game::trackerFrame(), game::trackerFrameOwed(), game::trackerFramePending());
    }

    static Saved* savedSlot(int which)
    {
        return (s_brains != NULL && s_saved != NULL && which >= 0 && which < savestate::kSlotCount) ? &s_saved[which]
                                                                                                    : NULL;
    }

    static void initBrainSlot(Brain& b, int i)
    {
        b.slot = i;
        b.player = -1;
        b.noReaction = false;
        b.reset();
    }

    void optionsSaved(int which)
    {
        Saved* cp = savedSlot(which);
        if (cp == NULL)
        {
            return;
        }
        Saved& c = *cp;
        for (int i = 0; i < kMaxSlots; i++)
        {
            copyBrainState(c.brains[i], s_brains[i]);
            c.portChanged[i] = s_portChanged[i];
            c.savedPort[i] = s_savedPort[i];
            c.savedType[i] = s_savedType[i];
            c.savedHumanFlag[i] = s_savedHumanFlag[i];
        }
        c.rng = s_rng;
        c.savedFrame = nextStepFrame();
        c.moving = s_moving;
        c.moverPlayer = s_mover.playerNo;
        c.freezeRequest = s_freezeRequest;
        c.freezeGen = s_freezeGen;
        memcpy(c.moveLabel, g_moveCpuLabel, sizeof(c.moveLabel));
        memcpy(c.freezeLabel, g_freezeCpuLabel, sizeof(c.freezeLabel));
        memcpy(c.cues, s_aux->cues, sizeof(s_aux->cues));
    }

    void optionsResetSaved(int which)
    {
        Saved* cp = savedSlot(which);
        if (cp == NULL)
        {
            return;
        }
        Saved& c = *cp;
        for (int i = 0; i < kMaxSlots; i++)
        {
            initBrainSlot(c.brains[i], i);
            c.portChanged[i] = false;
            c.savedPort[i] = s_origPort[i];
            c.savedType[i] = 0;
            c.savedHumanFlag[i] = 0;
        }
        c.rng = s_rng;
        c.savedFrame = nextStepFrame();
        c.moving = false;
        c.moverPlayer = -1;
        c.freezeRequest = false;
        c.freezeGen = 0;
        c.moveLabel[0] = '\0';
        c.freezeLabel[0] = '\0';
        memset(c.cues, 0, sizeof(c.cues));
    }

    void optionsLoaded(int which)
    {
        const Saved* cp = savedSlot(which);
        if (cp == NULL)
        {
            return;
        }
        const Saved& c = *cp;
        const s32 delta = nextStepFrame() - c.savedFrame;
        // Keep Lab CPU mixup RNG varied across savestate reloads while Brawl's
        // 4 native RNG states in snapshot.cpp stay deterministic.
#ifdef __MWERKS__
        s_rng ^= static_cast<u32>(OSGetTick()) ^ 0x9E3779B9u;
#else
        s_rng ^= 0x9E3779B9u;
#endif
        s_rng = s_rng * 1664525u + 1013904223u;
        if (s_rng == 0u)
        {
            s_rng = 0x6D2B79F5u;
        }
        s_moving = c.moving;
        s_mover.playerNo = c.moverPlayer;
        s_freezeRequest = c.freezeRequest;
        s_freezeGen = c.freezeGen;
        memcpy(g_moveCpuLabel, c.moveLabel, sizeof(c.moveLabel));
        memcpy(g_freezeCpuLabel, c.freezeLabel, sizeof(c.freezeLabel));
        memcpy(s_aux->cues, c.cues, sizeof(s_aux->cues));
        int ctrlPort = opts().control == kControlLab ? opts().controlledBy : 0;
        for (int i = 0; i < kMaxSlots; i++)
        {
            copyBrainState(s_brains[i], c.brains[i]);
            rebaseFrame(s_brains[i].lastPress, delta);
            rebaseFrame(s_brains[i].techFrom, delta);
            clearAuxSlot(i);
            Cue& q = s_aux->cues[i];
            rebaseCueFrames(q.state, q.frame, q.start, delta);
            s_portChanged[i] = false;
            void* input = liveCpuInput(i);
            if (ctrlPort != 0 && input != NULL)
            {
                s8 sp = c.savedPort[i];
                u8 st = c.savedType[i];
                u8 sh = c.savedHumanFlag[i];
                bool apply = c.portChanged[i];
                if (!apply)
                {
                    int curType = cpuType(input);
                    if (curType >= 0 && curType != kCpuTypeControl)
                    {
                        sp = s_origPort[i];
                        st = static_cast<u8>(curType);
                        sh = humanPadFlag(input);
                        apply = true;
                    }
                }
                if (apply)
                {
                    applyControlledPort(i, sp, st, sh, ctrlPort, input);
                }
            }
            else if (c.portChanged[i])
            {
                s_savedPort[i] = c.savedPort[i];
                s_savedType[i] = c.savedType[i];
                s_savedHumanFlag[i] = c.savedHumanFlag[i];
                s_portChanged[i] = true;
                restorePort(i, false);
            }
        }
        game::trainingControllerSuppress(game::kControllerOwnerControlledBy, anyPortChanged());
    }

    void setSlotFrame(SlotFrame source)
    {
        s_slotFrame = source;
    }

    // Only the extra module calls it: kept from the linker's stripping.
#pragma force_active on
    bool optionsDi(int slot, float& x, float& y)
    {
        if (s_brains == NULL || slot < 0 || slot >= kMaxSlots || sourceOf(slot) != &s_brains[slot]
            || s_brains[slot].state != kHit)
        {
            return false;
        }
        x = s_brains[slot].tdiX;
        y = s_brains[slot].tdiY;
        return true;
    }

    static void handHit(int playerNo, bool counter, int hits)
    {
        if (s_aux == NULL || playerNo < 0 || playerNo >= kMaxSlots)
        {
            return;
        }
        Handed& h = s_aux->handed[playerNo];
        h.frame = game::trackerFrame();
        h.counter = counter;
        h.hits = hits;
    }

    bool playbackCounterHit(int playerNo, int hitlag, int hitstun, int status)
    {
        if (s_aux == NULL || playerNo < 0 || playerNo >= kMaxSlots)
        {
            return false;
        }
        PlaybackSeen& p = s_aux->playbackSeen[playerNo];
        s32 now = game::trackerFrame();
        // A new playback (no call on the step before) counts from 0.
        bool havePrev = p.frame != game::kNoFrame && now - p.frame == 1;
        if (!havePrev)
        {
            p.hits = 0;
        }
        bool grabbed = grabbedStatus(status);
        bool newHit = havePrev && !grabbed && hitstun > 0 && (hitlag > p.hitlag || hitstun > p.hitstun);
        bool newGrab = grabbed && (!havePrev || !grabbedStatus(p.status));
        p.frame = now;
        p.hitlag = hitlag;
        p.hitstun = hitstun;
        p.status = status;
        if (!newHit && !newGrab)
        {
            return false;
        }
        p.hits++;
        // Continue playback through a hit whose counter is disabled.
        u8 hitLogic = (p.hits >= 1 && p.hits <= kAdvancedHits) ? advancedHit(p.hits).logic : static_cast<u8>(0);
        if (cpuPlaybackHitCounterDisabled(opts().multiReversal, p.hits, hitLogic))
        {
            TM_LOG("cpu: P%d playback hit %d: counter disabled, playback goes on\n", playerNo + 1, p.hits);
            return false;
        }
        if (newHit)
        {
            handHit(playerNo, true, p.hits);
        }
        return true;
    }

    void playbackHitHanded(int playerNo)
    {
        if (playerNo >= 0 && playerNo < kMaxSlots)
        {
            handHit(playerNo, false, 0);
        }
    }
#pragma force_active reset

    void optionsAttach()
    {
        if (s_heap == NULL)
        {
            void* p = game::allocNetworkZero(static_cast<u32>(sizeof(OptionsHeap)));
            if (p != NULL)
            {
                s_heap = static_cast<OptionsHeap*>(p);
                // Placement-construct each Brain over zeroed memory so MWCC
                // writes only the Source/Brain vtable pointer without
                // copying uninitialized stack bytes over fields reset() skips.
                for (int i = 0; i < kMaxSlots; i++)
                {
                    new (&s_heap->brains[i]) Brain;
                    for (int s = 0; s < savestate::kSlotCount; s++)
                    {
                        new (&s_heap->saved[s].brains[i]) Brain;
                    }
                }
                s_brains = s_heap->brains;
                s_saved = s_heap->saved;
                s_aux = &s_heap->aux;
            }
        }
        clearTools(true);
        for (int i = 0; i < kMaxSlots; i++)
        {
            s_portChanged[i] = false;
            s_origPort[i] = static_cast<s8>(controllerOf(i));
        }
        if (s_brains == NULL)
        {
            TM_LOG("cpu: options heap alloc failed (%u bytes in Network)\n",
                   static_cast<unsigned>(sizeof(OptionsHeap)));
            return;
        }
        for (int i = 0; i < kMaxSlots; i++)
        {
            initBrainSlot(s_brains[i], i);
            clearAuxSlot(i);
        }
        memset(s_aux->cues, 0, sizeof(s_aux->cues));
#if TM_TEST_TELEMETRY
        memset(&s_aux->cueTest, 0, sizeof(s_aux->cueTest));
        s_aux->cueTest.magic = kCueTestMagic;
        s_aux->cueTest.playerNo = -1;
        TM_LOG("cpu: cue test block at %08x\n", &s_aux->cueTest);
#endif
        s_rng = game::frameCounter() | 1;
        advancedAttach();
        for (int s = 0; s < savestate::kSlotCount; s++)
        {
            optionsSaved(s);
        }
    }

    void optionsDetach()
    {
        restoreAllPorts(true);
        clearTools(false);
        if (s_heap != NULL)
        {
            game::freeNetworkSlot(reinterpret_cast<void**>(&s_heap));
            s_brains = NULL;
            s_saved = NULL;
            s_aux = NULL;
        }
    }

    static void clampIncompatibleCounter(u8& index, int list, int ftKind)
    {
        const Action* a = action(list, index);
        if (a != NULL && (a->flags & (kForDjc | kForFloat)) != 0 && !fitsKind(a, ftKind))
        {
            index = 0;
        }
    }

    // Called from extra/fighter_swap.cpp before triggering a mid-match swap.
#pragma force_active on
    void optionsPrepareSwap(bool cpuSwapped, int newCpuFtKind)
    {
        for (int i = 0; i < kMaxSlots; i++)
        {
            if (controlled(i))
            {
                release(i, "fighter swap");
            }
            if (s_brains != NULL)
            {
                initBrainSlot(s_brains[i], i);
            }
            if (s_aux != NULL)
            {
                clearAuxSlot(i);
            }
        }
        restoreAllPorts(true);
        clearTools(true);
        s_mover.playerNo = -1;
        s_moveX = s_moveY = 0.0f;
        if (s_aux != NULL)
        {
            memset(s_aux->cues, 0, sizeof(s_aux->cues));
        }
        if (cpuSwapped)
        {
            CpuOptions& mutableOpts = main::settings().cpu.options;
            clampIncompatibleCounter(mutableOpts.counterGround, kListGround, newCpuFtKind);
            clampIncompatibleCounter(mutableOpts.counterShield, kListShield, newCpuFtKind);
            clampIncompatibleCounter(mutableOpts.revSlot2Action[kRevOnHit], kListGround, newCpuFtKind);
            clampIncompatibleCounter(mutableOpts.revSlot2Action[kRevOnShield], kListShield, newCpuFtKind);
            CpuTables& tables = main::settings().cpuTables;
            for (int h = 0; h < kAdvancedHits; h++)
            {
                clampIncompatibleCounter(tables.hits[h].action[kListGround], kListGround, newCpuFtKind);
                clampIncompatibleCounter(tables.hits[h].action[kListShield], kListShield, newCpuFtKind);
            }
            advancedHitChanged();
        }
    }

    void optionsResetSlot(int playerNo)
    {
        if (playerNo < 0 || playerNo >= kMaxSlots)
        {
            return;
        }
        if (s_brains != NULL)
        {
            for (int i = 0; i < kMaxSlots; i++)
            {
                if (s_brains[i].player == playerNo)
                {
                    s_brains[i].reset();
                }
            }
        }
        main::extraPPlusRecoveryReset(playerNo);
        if (s_aux != NULL)
        {
            clearAuxSlot(playerNo);
            memset(&s_aux->cues[playerNo], 0, sizeof(s_aux->cues[playerNo]));
        }
    }

    void optionsResetAll()
    {
        for (int i = 0; i < kMaxSlots; i++)
        {
            optionsResetSlot(i);
        }
    }
#pragma force_active reset

    bool Brain::wants(const Owner& who)
    {
        return game::replaySession() ? game::replayIsLabCpu(who.playerNo) : labControl(who);
    }

    void optionsClaim(const Owner& who)
    {
        bool inReplay = game::replaySession();
        bool replayLab = inReplay && game::replayIsLabCpu(who.playerNo);
        if (who.slot < 0 || who.slot >= kMaxSlots || (inReplay ? !replayLab : opts().control != kControlLab))
        {
            return;
        }
        if (!replayLab && humanPlayer(who.playerNo))
        {
            if (s_moving && !controlled(who.slot))
            {
                if (s_mover.playerNo < 0)
                {
                    s_mover.playerNo = who.playerNo;
                }
                if (s_mover.playerNo == who.playerNo)
                {
                    take(who, &s_mover, 0);
                }
            }
            return;
        }
        if (s_brains == NULL || (!replayLab && (!labControl(who) || !who.cpu)))
        {
            return;
        }
        Brain& b = s_brains[who.slot];
        b.player = who.playerNo;
        b.reset();
        take(who, &b, kSilenceAi | kWithNana);
    }
}
}

