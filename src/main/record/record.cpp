#include "main/record/record.h"

#include <OS/OSTime.h>
#include <gf/gf_application.h>
#include <gf/gf_pad_status.h>
#include <gf/gf_pad_system.h>
#include <gm/gm_global.h>
#ifdef __MWERKS__
#include <it/it_manager.h>
#endif
#include <so/so_module_accesser.h>
#include <string.h>

#include "main/cpu/driver.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/match.h"
#include "main/game/pad_inmatch.h"
#include "main/game/training_controller.h"
#include "main/lab.h"
#include "main/record/hud.h"
#include "main/record/slots.h"
#include "main/record/start_input.h"
#include "main/record/start_state.h"
#include "main/savestate/savestate.h"
#include "main/savestate/snapshot.h"
#include "main/settings.h"
#include "shared/game/frame.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/game/pad_bits.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/perf.h"
#include "shared/telemetry.h"

#include "main/record/record_internal.h"

namespace tm {
namespace record {
    using main::settings;
    using namespace rec_detail;

    class RecordSource : public cpu::Source {
    public:
        int side;
        virtual bool wants(const cpu::Owner& who);
        virtual bool next(const cpu::Owner& who, const cpu::Frame& produced, cpu::Frame& out);
        virtual void released(const cpu::Owner& who);
    };


    namespace rec_detail {
#if TM_TEST_TELEMETRY
        TestBlock s_test;
        u32 s_rewindStart = 0;
        bool s_testReqPending = false;
#endif
        SideState s_side[kSides];
        StartState* s_start = NULL;
        bool s_active = false;
        int s_storageTries = 0;
        bool s_storageWanted = false;
        bool s_stepRan = false;
        u8 s_sidesRan = 0;
        u32 s_t = 0;
        bool s_restorePending = false;
        bool s_exact = false;
        int s_savePending = kSaveNone;
        bool s_checkpointActive = false;
        bool s_detached = false;
        bool s_holding = false;
        bool s_recArmed = false;
        bool s_mirrored = false;
        bool s_swapPad = false;
        bool s_hmnNeutral = false;
        u32 s_hadInputs[kSides];
        const char* s_message = NULL;
        int s_messageTimer = 0;
        int s_rewind = kRewindNone;
        u32 s_rewindTarget = 0;
        bool s_faAnchor = false;
        bool s_faAnchorPending = false;
        bool s_faAnchorFailed = false;
        u32 s_logged[kSides];
        bool s_looped = false;
        ImportStart s_import;
    }

    static RecordSource s_source[kSides];
    static void (*s_innerInput)(const iface::FighterInput*) = NULL;
    static void (*s_innerPads)(u32, gfPadStatus*) = NULL;
    static bool s_doubleLogged = false;
    static void afterStep();
    static u32 s_gen = 0;
    static u32 s_runId = 0;
    struct QuickMark {
        bool valid;
        u32 gen;
        u32 runId;
        u32 t;
        int restoreTimer;
        int mode[kSides];
        bool cancelled[kSides];
        bool takenOver[kSides];
        bool counter[kSides];
        u32 takeAt[kSides];
        bool mirrored;
        bool looped;
        bool holding;
        bool recArmed;
    };
#ifdef __MWERKS__
    static QuickMark* s_quick = NULL;
#else
    static QuickMark s_quickBuf[savestate::kMaxQuickSlots];
    static QuickMark* s_quick = s_quickBuf;
#endif

    void rec_detail::clearQuickMarks()
    {
        if (s_quick == NULL)
        {
            return;
        }
        for (int i = 0; i < savestate::kMaxQuickSlots; i++)
        {
            s_quick[i].valid = false;
        }
    }
    static u8 s_prevStartOnInput = 0;
    static bool s_cpuTrainingControl = false;
    static u32 s_hmnFlick = cpu::button::kFlickJump;
    static bool s_live = false;
    static bool s_paused = false;
    static int s_restoreTimer = 0;
    static u32 s_rng = 1;
    void rec_detail::clearFaAnchor(bool clearFailed)
    {
        s_faAnchor = false;
        s_faAnchorPending = false;
        if (clearFailed)
        {
            s_faAnchorFailed = false;
        }
    }
    static u32 s_takeAt[kSides];
    static float s_startDamage[kSides];
    static bool s_replayed = false;

    // ---- helpers ----

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static u32 rnd()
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

    void rec_detail::message(const char* text)
    {
        s_message = text;
        s_messageTimer = kMessageFrames;
        TM_LOG("record: %s\n", text);
    }

    static u8* playerData(int player)
    {
        GameGlobal* g = g_GameGlobal;
        if (player < 0 || player >= kPorts || !game::isRam(g) || !game::isRam(g->m_modeMelee))
        {
            return NULL;
        }
        return reinterpret_cast<u8*>(g->m_modeMelee) + kModePlayers + player * kPlayerSize;
    }

    int rec_detail::sideMode(int side)
    {
        const main::RecordingSettings& r = settings().recording;
        if (side == kHmn)
        {
            return r.hmnMode == 0 ? kModeOff : r.hmnMode + 1;
        }
        return r.cpuMode;
    }

    static int slotSetting(int side)
    {
        return side == kHmn ? settings().recording.hmnSlot : settings().recording.cpuSlot;
    }

    bool rec_detail::controlledByActive()
    {
        const cpu::CpuOptions& c = settings().cpu.options;
        return c.control == cpu::kControlLab && c.controlledBy != 0;
    }

    bool rec_detail::recordingMode(int m)
    {
        return m == kModeRecord || m == kModeReRecord;
    }

    bool rec_detail::playingMode(int m)
    {
        return m == kModePlayback || m == kModeReRecord;
    }

    // The mode in effect: Off without positions, storage, or (CPU) Lab control
    // when Human Controls CPU does not own the CPU pad. CPU Control works even
    // before positions are saved. A refusal is logged once per cause.
    int rec_detail::mode(int side)
    {
        int m = sideMode(side);
        int why = 0;
        if (m != kModeOff)
        {
            const bool needsPos = modeRequiresPositions(m);
            if (needsPos && (!s_start->saved() || !storageReady()))
            {
                why = 1;
            }
            else if (needsPos && s_detached)
            {
                why = 3;
            }
            else if (side == kCpu && controlledByActive())
            {
                // Human Controls CPU owns the CPU pad and bypasses recording CPU mode.
                why = 4;
            }
            else if (side == kCpu && !(settings().cpu.options.control == cpu::kControlLab && !s_cpuTrainingControl))
            {
                why = 2;
            }
        }
        if (why != s_side[side].refused)
        {
            s_side[side].refused = why;
            if (why == 4)
            {
                message("CPU Mode is off while Human Controls CPU is on.");
            }
            else if (why != 0)
            {
                TM_LOG("record: %s mode %d refused: %s\n", side == kHmn ? "HMN" : "CPU", m,
                       why == 1 ? "no saved positions"
                                : (why == 2 ? "CPU Options > CPU Control is not Lab"
                                            : "a state saved from other positions was loaded"));
            }
        }
        return why != 0 ? kModeOff : m;
    }

    static Slot* playSlot(int side)
    {
        return slotAt(side, s_side[side].playSlot);
    }

    static u32 slotEnd(Slot* s)
    {
        return s != NULL && !slotEmpty(*s) ? s->end : 0;
    }

    static int takeoverTarget()
    {
        if (mode(kHmn) == kModeReRecord)
        {
            return kTakeHmn;
        }
        if (mode(kCpu) == kModeReRecord)
        {
            return kTakeCpu;
        }
        return settings().recording.takeover;
    }

    static u8 chanceAt(int side, int slot)
    {
        const main::RecordingSettings& r = settings().recording;
        if (slot < 6)
        {
            return side == kHmn ? r.hmnChance[slot] : r.cpuChance[slot];
        }
        return side == kHmn ? r.hmnChanceExt[slot - 6] : r.cpuChanceExt[slot - 6];
    }

    void rec_detail::loadChances(int side, u8 out[kSlotCount])
    {
        const main::RecordingSettings& r = settings().recording;
        const u8* lo = side == kHmn ? r.hmnChance : r.cpuChance;
        const u8* hi = side == kHmn ? r.hmnChanceExt : r.cpuChanceExt;
        for (int i = 0; i < 6; i++)
        {
            out[i] = lo[i];
            out[6 + i] = hi[i];
        }
    }

    void rec_detail::storeChances(int side, const u8 in[kSlotCount])
    {
        main::RecordingSettings& r = settings().recording;
        u8* lo = side == kHmn ? r.hmnChance : r.cpuChance;
        u8* hi = side == kHmn ? r.hmnChanceExt : r.cpuChanceExt;
        for (int i = 0; i < 6; i++)
        {
            lo[i] = in[i];
            hi[i] = in[6 + i];
        }
    }

    u32 rec_detail::slotMask(int side)
    {
        u32 has = 0;
        for (int i = 0; i < kSlotCount; i++)
        {
            Slot* s = slotAt(side, i);
            if (s != NULL && !slotEmpty(*s))
            {
                has |= 1u << i;
            }
        }
        return has;
    }

    static void resolveSideSlot(int side, bool randomOnly)
    {
        int s = slotSetting(side);
        if (!randomOnly || s == 0)
        {
            int pick = s - 1;
            if (s <= 0)
            {
                u32 has = slotMask(side);
                int total = 0;
                int first = -1;
                for (int i = 0; i < kSlotCount; i++)
                {
                    if ((has & (1u << i)) != 0u)
                    {
                        total += chanceAt(side, i);
                        first = first < 0 ? i : first;
                    }
                }
                if (total == 0)
                {
                    pick = first < 0 ? 0 : first;
                }
                else
                {
                    int r = static_cast<int>(rnd() % static_cast<u32>(total));
                    pick = first;
                    for (int i = 0; i < kSlotCount; i++)
                    {
                        if ((has & (1u << i)) == 0u)
                        {
                            continue;
                        }
                        int ch = chanceAt(side, i);
                        if (r < ch)
                        {
                            pick = i;
                            break;
                        }
                        r -= ch;
                    }
                }
            }
            s_side[side].playSlot = pick;
#if TM_TEST_TELEMETRY
            s_test.playSlot[side] = pick;
#endif
        }
    }

    void rec_detail::resolveSlots(bool randomOnly)
    {
        for (int side = 0; side < kSides; side++)
        {
            resolveSideSlot(side, randomOnly);
        }
    }

    static void setRecArmed(bool armed)
    {
        s_recArmed = armed;
        for (int side = 0; side < kSides; side++)
        {
            s_side[side].pendingClear = (mode(side) == kModeRecord);
        }
    }

    static u8 s_sideOopMask = 0u;
    static bool sideView(int side, cpu::View& v);

    // Back to frame 0 of the run (a new run, or a rewind's replay).
    void rec_detail::restartSides()
    {
        for (int side = 0; side < kSides; side++)
        {
            SideState& s = s_side[side];
            s.cancelled = false;
            s.takenOver = false;
            s.counter = false;
            s.fullLogged = false;
            s.pendingClear = false;
        }
        s_t = 0;
        s_restoreTimer = 0;
        s_stepRan = false;
        s_sidesRan = 0;
        s_sideOopMask = 0u;
        s_detached = false;
    }

    void rec_detail::armRecordingIfNeeded()
    {
        setRecArmed(shouldArmRecording(settings().recording.startOnFirstInput != 0, mode(kHmn) == kModeRecord,
                                       mode(kCpu) == kModeRecord));
    }

    void rec_detail::resetRun()
    {
        s_runId++;
        restartSides();
        armRecordingIfNeeded();
        s_doubleLogged = false;
        s_rewind = kRewindNone;
        s_looped = false;
        for (int side = 0; side < kSides; side++)
        {
            s_logged[side] = 0;
            runLogClear(side);
            s_takeAt[side] = kNoTake;
        }
    }

    // The next game step's frame: s_t, or s_t + 1 between two steps of
    // one main-loop pass (afterStep() has not run yet).
    u32 rec_detail::nextFrame()
    {
        return s_t + (s_stepRan ? 1 : 0);
    }

    void rec_detail::requestRestore(const char* why)
    {
        if (!s_start->saved())
        {
            return;
        }
        s_restorePending = true;
        TM_LOG("record: restore requested (%s)\n", why);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // ---- controllers ----

    // Hands the CPU the player's controller (Control, Record, Re-Record, or
    // CPU playback takeover) by assigning the player's controller port to the
    // CPU's player data while holding the human fighter neutral (including P+'s
    // analog variables) so only the CPU acts on that pad.
    static int s_ctrlPlayer = -1; // the CPU player whose number we changed
    static s8 s_ctrlSaved = 0;
    static int s_ctrlOrigPlayer = -1;
    static s8 s_ctrlOrig = 0;

    static void cpuReadsPad(bool on)
    {
        int cpu = s_side[kCpu].player;
        u8* h = playerData(s_side[kHmn].player);
        if (s_ctrlPlayer >= 0 && (!on || s_ctrlPlayer != cpu || h == NULL))
        {
            u8* p = playerData(s_ctrlPlayer);
            if (p != NULL)
            {
                p[kPlayerController] = static_cast<u8>(s_ctrlSaved);
            }
            TM_LOG("record: P%d controller back to %d\n", s_ctrlPlayer + 1, s_ctrlSaved);
            s_ctrlPlayer = -1;
            game::trainingControllerSuppress(game::kControllerOwnerRecord, false);
        }
        u8* c = playerData(cpu);
        if (!on || c == NULL || h == NULL)
        {
            return;
        }
        if (s_ctrlPlayer < 0)
        {
            s_ctrlSaved = cpu == s_ctrlOrigPlayer ? s_ctrlOrig : static_cast<s8>(c[kPlayerController]);
            s_ctrlPlayer = cpu;
            TM_LOG("record: P%d reads controller %d (was %d)\n", cpu + 1, h[kPlayerController], s_ctrlSaved);
        }
        game::trainingControllerSuppress(game::kControllerOwnerRecord, true);
        c[kPlayerController] = h[kPlayerController];
    }

    // why: 0 = savestate loaded, 1 = fighter swap, 2 = recording ending.
    static void releaseSide(int side, int why = 0)
    {
        for (int i = 0; i < cpu::kMaxSlots; i++)
        {
            if (cpu::sourceOf(i) == &s_source[side])
            {
                cpu::release(i, why == 0 ? "savestate loaded" : (why == 1 ? "fighter swap" : "recording ending"));
            }
        }
    }

    void rec_detail::releaseAllSides(int why)
    {
        for (int side = 0; side < kSides; side++)
        {
            s_side[side].want = false;
            releaseSide(side, why);
        }
        cpuReadsPad(false);
        game::trainingControllerSuppress(game::kControllerOwnerRecord, false);
    }

    // Reconcile the CPU's controller byte and recording's pad-swap bookkeeping
    // to the current CPU Mode, both every pass (loaded=false) and immediately
    // after any savestate load (loaded=true). When CPU Options > Controlled By
    // is active it owns the CPU's controller byte, so recording yields its own
    // owner bit and bookkeeping without touching Controlled By's port or patch
    // owner bit.
    void rec_detail::syncController(bool loaded)
    {
        const bool byOther = controlledByActive();
        int cm = byOther ? static_cast<int>(kModeOff) : mode(kCpu);
        s_swapPad = !byOther
                    && (cm == kModeControl || cm == kModeRecord || cm == kModeReRecord
                        || (cm == kModePlayback && (takeoverTarget() == kTakeCpu || s_side[kCpu].takenOver)));
        s_hmnNeutral = s_swapPad;
        if (s_swapPad)
        {
            cpuReadsPad(true);
            return;
        }
        if (loaded)
        {
            if (!byOther)
            {
                int cpu = s_ctrlPlayer >= 0 ? s_ctrlPlayer : s_ctrlOrigPlayer;
                s8 orig = s_ctrlPlayer >= 0 ? s_ctrlSaved : s_ctrlOrig;
                u8* p = playerData(cpu);
                if (p != NULL)
                {
                    p[kPlayerController] = static_cast<u8>(orig);
                }
            }
            s_ctrlPlayer = -1;
            game::trainingControllerSuppress(game::kControllerOwnerRecord, false);
            if (cm == kModeOff)
            {
                releaseSide(kCpu);
            }
            if (mode(kHmn) == kModeOff)
            {
                releaseSide(kHmn);
            }
            return;
        }
        cpuReadsPad(false);
        game::trainingControllerSuppress(game::kControllerOwnerRecord, false);
    }

    static int hmnPort()
    {
        int mp = game::playerPort(s_side[kHmn].player);
        if (mp >= 0 && mp < iface::kPadCount)
        {
            return mp;
        }
        u8* h = playerData(s_side[kHmn].player);
        if (h == NULL)
        {
            return -1;
        }
        int c = static_cast<s8>(h[kPlayerController]) - 1;
        return c >= 0 && c < iface::kPadCount ? c : s_side[kHmn].player;
    }

    // ---- driving ----

    bool RecordSource::wants(const cpu::Owner& who)
    {
        return s_active && s_side[side].want && who.playerNo == s_side[side].player;
    }

    // P+'s analog variables (slots.h): instance work floats 34-37 and int
    // 77, written in the input's update by its ButtonPresses codeset (hook at
    // 0x80913190) before the fighter-input hook; read by its shield and
    // C-stick code after it.
    enum {
        kWorkInstance = 0x20,
        kWorkInts = 0xC,
        kWorkIntCount = 0x10,
        kWorkFloats = 0x14,
        kWorkFloatCount = 0x18,
        kPpCStickX = 34, // then C-stick y, analog L, analog R
        kPpPress = 77
    };

    static bool ppVars(int entryId, float*& floats, s32*& ints)
    {
        const soModuleEnumeration* m = game::fighterModules(cpu::fighterOf(entryId, false));
        if (m == NULL || !game::isRam(m->m_workManageModule))
        {
            return false;
        }
        const void* work = reinterpret_cast<const void*>(game::wordAt(m->m_workManageModule, kWorkInstance));
        if (!game::isRam(work) || game::wordAt(work, kWorkFloatCount) <= kPpCStickX + 3
            || game::wordAt(work, kWorkIntCount) <= kPpPress)
        {
            return false;
        }
        floats = reinterpret_cast<float*>(game::wordAt(work, kWorkFloats));
        ints = reinterpret_cast<s32*>(game::wordAt(work, kWorkInts));
        return game::isRam(floats) && game::isRam(ints);
    }

    static void readInput(const void* input, int entryId, Input& out)
    {
        cpu::Frame f;
        cpu::readFrame(input, f);
        out.buttons = f.buttons;
        out.x = f.x;
        out.y = f.y;
        float* floats;
        s32* ints;
        if (ppVars(entryId, floats, ints))
        {
            out.cx = floats[kPpCStickX];
            out.cy = floats[kPpCStickX + 1];
            out.l = floats[kPpCStickX + 2];
            out.r = floats[kPpCStickX + 3];
            out.press = static_cast<u8>(ints[kPpPress]);
        }
        else
        {
            out.cx = out.cy = out.l = out.r = 0.0f;
            out.press = 0;
        }
    }

    static void writePp(int entryId, const Input& in)
    {
        float* floats;
        s32* ints;
        if (ppVars(entryId, floats, ints))
        {
            floats[kPpCStickX] = in.cx;
            floats[kPpCStickX + 1] = in.cy;
            floats[kPpCStickX + 2] = in.l;
            floats[kPpCStickX + 3] = in.r;
            ints[kPpPress] = in.press;
        }
    }

    bool RecordSource::next(const cpu::Owner& who, const cpu::Frame& produced, cpu::Frame& out)
    {
        const SideState& s = s_side[side];
        if (s.pass)
        {
            if (side == kCpu)
            {
                cpu::setHumanPadFlag(who.input, 1);
            }
            cpu::passThrough(who.slot);
            out = produced;
            return true;
        }
        if (side == kCpu && !controlledByActive())
        {
            cpu::setHumanPadFlag(who.input, 0);
        }
        Input in;
        if (s.neutral)
        {
            memset(&in, 0, sizeof(in));
            in.buttons = side == kHmn ? s_hmnFlick : produced.buttons & cpu::button::kFlickJump;
        }
        else
        {
            in = s.out;
        }
        out.buttons = in.buttons;
        out.x = in.x;
        out.y = in.y;
        writePp(who.entryId, in);
        return true;
    }

    void RecordSource::released(const cpu::Owner& who)
    {
        if (side == kCpu && !controlledByActive())
        {
            cpu::setHumanPadFlag(who.input, 0);
        }
    }

    static void cancel(int side, bool takenOver, const char* why)
    {
        SideState& s = s_side[side];
        if (s.cancelled)
        {
            return;
        }
        s.cancelled = true;
        s.takenOver = takenOver;
        s.counter = side == kCpu && !takenOver && mode(kCpu) == kModePlayback;
        if (takenOver)
        {
#if TM_TEST_TELEMETRY
            s_test.takeover[side] = s_t;
#endif
        }
        else if (mode(side) == kModeReRecord && settings().recording.startOnFirstInput != 0)
        {
            s_recArmed = true;
        }
        TM_LOG("record: %s playback %s at frame %u\n", side == kHmn ? "HMN" : "CPU", why, s_t);
    }

    // Playback of frame t into `s.out` (neutral before the slot's first frame).
    static void play(SideState& s, Slot& slot)
    {
        s.want = true;
        if (!slotRead(slot, static_cast<int>(s_t), s.out))
        {
            s.neutral = true;
        }
        else if (s_mirrored)
        {
            // A centred stick stays +0.0.
            s.out.x = s.out.x != 0.0f ? -s.out.x : 0.0f;
            s.out.cx = s.out.cx != 0.0f ? -s.out.cx : 0.0f;
        }
    }

    // Before the driver runs on the side's input this step; returns mode(side).
    static int decide(int side)
    {
        SideState& s = s_side[side];
        int m = mode(side);
        s.want = false;
        s.pass = false;
        s.neutral = false;
        if (playingMode(m) && !s.cancelled)
        {
            Slot* slot = playSlot(side);
            if (slot != NULL && s_t < slotEnd(slot))
            {
                play(s, *slot);
                return m;
            }
            if (side == kHmn && s_hmnNeutral)
            {
                // While the player drives the CPU, hold the player's own
                // fighter neutral even after its playback ends.
                s.want = true;
                s.neutral = true;
                return m;
            }
            if (side == kCpu && m == kModePlayback
                && (settings().recording.cpuCounter == kCounterOff || takeoverTarget() == kTakeCpu))
            {
                // Counter Off (or CPU kept for takeover): hold CPU neutral
                // after its recording finishes.
                s.want = true;
                s.neutral = true;
                return m;
            }
            cancel(side, false, "ended");
        }
        if (side == kHmn)
        {
            if (s_hmnNeutral)
            {
                s.want = true;
                s.neutral = true;
            }
            return m;
        }
        if (m == kModeControl || m == kModeRecord || ((m == kModeReRecord || m == kModePlayback) && s.takenOver)
            || (m == kModeReRecord && s.cancelled))
        {
            s.want = s_swapPad;
            s.pass = s_swapPad;
        }
        return m;
    }

    static int sideOf(const cpu::Owner& who)
    {
        if (who.sub)
        {
            return -1;
        }
        if (who.playerNo == s_side[kHmn].player)
        {
            return kHmn;
        }
        if (who.playerNo == s_side[kCpu].player)
        {
            return kCpu;
        }
        return -1;
    }

    static void applyRewindTakeover(u32 nf)
    {
        for (int side = 0; side < kSides; side++)
        {
            if (s_takeAt[side] != kNoTake && nf >= s_takeAt[side] && !s_side[side].cancelled)
            {
                cancel(side, true, "taken over");
            }
        }
    }

    static void flushStep()
    {
        s_stepRan = false;
        s_sidesRan = 0;
        afterStep();
        s_sideOopMask = 0u;
        if (s_rewind == kRewindReplay)
        {
            applyRewindTakeover(s_t);
        }
    }

    static void onFighterInput(const iface::FighterInput* call)
    {
        TM_PERF_SCOPE(kInputRecord);
        cpu::Owner who;
        int side = -1;
        if (s_active && cpu::findOwner(call->input, call->entryId, who))
        {
            side = sideOf(who);
        }
        if (side == kCpu)
        {
            s_cpuTrainingControl = who.trainingControl && !controlledByActive();
        }
        if (side >= 0 && s_paused)
        {
            // Training's pause stops the match but not every fighter's
            // controller update: nothing is recorded or advanced then (a
            // source keeps writing the frame it wrote last).
#if TM_TEST_TELEMETRY
            if (side == kHmn)
            {
                s_test.pausedCalls++;
            }
#endif
            side = -1;
        }
        if (side >= 0 && (s_sidesRan & (1 << side)) != 0)
        {
            flushStep();
            if (!s_doubleLogged)
            {
                s_doubleLogged = true;
                TM_LOG("record: two game steps in one pass of the main loop at frame %u\n", s_t);
            }
        }
        int m = kModeOff;
        if (side >= 0)
        {
            if (s_sidesRan == 0)
            {
                s_sideOopMask = 0u;
            }
            s_sidesRan |= static_cast<u8>(1 << side);
            m = decide(side);
            SideState& s = s_side[side];
            if (s.want && cpu::sourceOf(who.slot) != &s_source[side])
            {
                cpu::take(who, &s_source[side], side == kCpu ? cpu::kSilenceAi : 0);
            }
        }
        if (s_innerInput != NULL)
        {
            s_innerInput(call);
        }
        if (side < 0)
        {
            return;
        }
        SideState& s = s_side[side];
        Slot* log = runLogSlot(side);
        if (s_rewind == kRewindReplay && s_t < s_rewindTarget)
        {
            // The input the fighter acted on when this frame first ran,
            // whatever produced it then (playback, the pad, the CPU).
            Input in;
            if (log != NULL && runLogRead(side, static_cast<int>(s_t), in))
            {
                u32* words = reinterpret_cast<u32*>(reinterpret_cast<u32>(call->input) + 0xC);
                words[0] = in.buttons;
                reinterpret_cast<float*>(words)[1] = in.x;
                reinterpret_cast<float*>(words)[2] = in.y;
                writePp(who.entryId, in);
            }
        }
        Input captured;
        bool haveCaptured = false;
        if (log != NULL && s_t <= s_logged[side] && s_t < kMaxFrames && (positionsSaved() || s_faAnchor))
        {
            // During rewind replay frames 0..s_rewindTarget-1 are already packed in
            // the run log; keep them intact until replay finishes, then log the new
            // future normally.
            if (s_rewind != kRewindReplay || s_t >= s_rewindTarget)
            {
                readInput(call->input, who.entryId, captured);
                haveCaptured = true;
                runLogWrite(side, static_cast<int>(s_t), captured);
            }
            s_logged[side] = s_t + 1;
        }
        cpu::View sv;
        bool sideOutOfPlay = sideView(side, sv) && game::outOfPlay(sv.status, false);
        if (sideOutOfPlay)
        {
            s_sideOopMask |= static_cast<u8>(1u << side);
        }
        if ((m == kModeRecord || (m == kModeReRecord && s.cancelled)) && !sideOutOfPlay)
        {
            int sl = slotSetting(side);
            Slot* slot = sl > 0 ? slotAt(side, sl - 1) : NULL;
            if (slot != NULL && s_t < kMaxFrames)
            {
                if (!haveCaptured)
                {
                    readInput(call->input, who.entryId, captured);
                }
                bool clearSlot = false;
                if (consumeArmedInput(s_recArmed, captured, m == kModeRecord, clearSlot))
                {
                    if (clearSlot || s.pendingClear)
                    {
                        slotClear(*slot);
                        s.pendingClear = false;
                    }
                    slotWrite(*slot, static_cast<int>(s_t), captured);
                }
            }
            else if (slot != NULL && !s.fullLogged)
            {
                s.fullLogged = true;
                TM_LOG("record: %s slot %d full at %u frames\n", side == kHmn ? "HMN" : "CPU",
                       slotSetting(side), kMaxFrames);
            }
        }
        if (side == kHmn)
        {
#if TM_TEST_TELEMETRY
            s_test.steps++;
            s_test.stepT = s_t;
#endif
            if (!s.want)
            {
                s_hmnFlick = game::wordAt(call->input, 0xC) & cpu::button::kFlickJump;
            }
        }
        s_stepRan = true;
    }

    // ---- between steps ----

    static bool liveInput(const gfPadStatus& p)
    {
        return game::padHasLiveInput(static_cast<u32>(p.m_controllerType), p.m_buttonsCurrentFrame.bits,
                                     static_cast<s8>(p.m_stickX), static_cast<s8>(p.m_stickY),
                                     static_cast<s8>(p.m_subStickX), static_cast<s8>(p.m_subStickY),
                                     static_cast<u8>(p.m_lTriggerAnalog), static_cast<u8>(p.m_rTriggerAnalog));
    }

    static void findPlayers()
    {
        int hmn = -1;
        int cpu = -1;
        for (int p = 0; p < kPorts; p++)
        {
            u8* d = playerData(p);
            if (d == NULL)
            {
                break;
            }
            if (d[kPlayerState] == kStateHuman && hmn < 0)
            {
                hmn = p;
            }
            else if (d[kPlayerState] == kStateCpu && cpu < 0)
            {
                cpu = p;
            }
        }
        s_side[kHmn].player = hmn;
        s_side[kCpu].player = cpu;
        if (cpu >= 0 && (cpu != s_ctrlOrigPlayer || game::trainingControllerOwners() == 0))
        {
            u8* c = playerData(cpu);
            if (c != NULL)
            {
                s_ctrlOrig = static_cast<s8>(c[kPlayerController]);
                s_ctrlOrigPlayer = cpu;
            }
        }
    }

    static bool sideView(int side, cpu::View& v)
    {
        if (s_side[side].player < 0)
        {
            return false;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            if (refs[i].playerNo == s_side[side].player && cpu::readView(refs[i].fighter, v))
            {
                return true;
            }
        }
        return false;
    }

    static bool victim(int side)
    {
        cpu::View v;
        return sideView(side, v) && v.hitlag > 0 && v.hitstun > 0;
    }

    static int cpuStatus()
    {
        cpu::View v;
        return sideView(kCpu, v) ? v.status : -1;
    }

    // Slot chances: a slot that gets inputs takes an equal share, and one that
    // loses inputs returns its share to the remaining recorded slots.
    void rec_detail::updateChances()
    {
        for (int side = 0; side < kSides; side++)
        {
            u32 has = slotMask(side);
            if (has == s_hadInputs[side])
            {
                continue;
            }
            u8 chance[kSlotCount];
            loadChances(side, chance);
            u32 added = has & ~s_hadInputs[side];
            s_hadInputs[side] = has;
            int keep = -1;
            int count = 0;
            for (int i = 0; i < kSlotCount; i++)
            {
                count += (has >> i) & 1;
                if (added & (1u << i))
                {
                    keep = i;
                }
            }
            if (keep >= 0)
            {
                chance[keep] = static_cast<u8>(100 / count);
            }
            main::rebalanceWeights(chance, kSlotCount, has, keep);
            storeChances(side, chance);
        }
    }

    // After a game step ran: CPU Counter, Loop, Auto Restore.
    static void afterStep()
    {
        const main::RecordingSettings& r = settings().recording;
        const int hm = mode(kHmn);
        const int cm = mode(kCpu);
        bool anyPlaying = hasActivePlayback(playingMode(hm), s_side[kHmn].cancelled, playingMode(cm),
                                            s_side[kCpu].cancelled);
        bool recPausedOop = !anyPlaying
                            && ((hm == kModeRecord && (s_sideOopMask & 1u) != 0u && cm != kModeRecord)
                                || (cm == kModeRecord && (s_sideOopMask & 2u) != 0u && hm != kModeRecord)
                                || (hm == kModeRecord && cm == kModeRecord && (s_sideOopMask & 3u) == 3u));
        if (!shouldHoldRecordingClock(s_recArmed, anyPlaying) && !recPausedOop && s_t < 0x7FFFFFFF)
        {
            s_t++;
        }
        SideState& c = s_side[kCpu];
        int counterRule = r.cpuCounter;
        if (cm == kModePlayback && !c.cancelled && takeoverTarget() != kTakeCpu)
        {
            // On CPU Hit: count each hit (and grab) the CPU takes and end
            // playback on one whose counter is enabled; CPU Options then runs
            // the counter on the first actionable frame (cpu::playbackCounterHit).
            // On Any Hit hands a CPU hit over as a new hit.
            cpu::View v;
            bool counted = counterRule == kCounterCpuHit && sideView(kCpu, v)
                           && cpu::playbackCounterHit(s_side[kCpu].player, v.hitlag, v.hitstun, v.status);
            bool cpuHit = counterRule == kCounterAnyHit && victim(kCpu);
            bool hmnHit = (counterRule == kCounterHmnHit || counterRule == kCounterAnyHit) && victim(kHmn);
            if (cpuHit)
            {
                cpu::playbackHitHanded(s_side[kCpu].player);
            }
            if (counted || cpuHit || hmnHit)
            {
                cancel(kCpu, false, counted || cpuHit ? "countered (CPU hit)" : "countered (HMN hit)");
            }
        }
        u32 end = 0;
        if (hm == kModePlayback)
        {
            end = slotEnd(playSlot(kHmn));
        }
        if (cm == kModePlayback)
        {
            u32 e = slotEnd(playSlot(kCpu));
            end = e > end ? e : end;
        }
        bool allow = !recordingMode(hm) && !recordingMode(cm) && cm != kModeControl;
        bool past = end > 0 && s_t >= end;
        if (r.loop && allow && past)
        {
            s_t = 0;
            s_looped = true;
            for (int side = 0; side < kSides; side++)
            {
                s_side[side].cancelled = false;
                s_side[side].takenOver = false;
                s_side[side].counter = false;
                s_takeAt[side] = kNoTake;
            }
            resolveSlots(true);
#if TM_TEST_TELEMETRY
            s_test.loops++;
#endif
            TM_LOG("record: loop at frame %u\n", end);
        }
        if (allow)
        {
            int rule = r.autoRestore;
            bool restore = false;
            if (rule == kAutoPlaybackEnds)
            {
                restore = past;
            }
            else if (rule == kAutoCounter)
            {
                int st = cpuStatus();
                restore = c.counter || game::outOfPlay(st, false);
            }
            if (restore || s_restoreTimer > 0)
            {
                s_restoreTimer++;
            }
            if (s_restoreTimer >= kAutoRestoreDelay)
            {
                s_restoreTimer = 0;
                requestRestore("auto");
            }
        }
        updateChances();
    }

#if TM_TEST_TELEMETRY
    // The match's frame counter, +1 per game step (g_GameFrame +0x4, in the
    // GameGlobal heap; the address is not a symbol: measured, setup not
    // recorded; the savestate restores it). For the tests only.
    static const volatile u32* const kGameFrame = reinterpret_cast<const volatile u32*>(addrs::dol::kGameFrameCounter);
#endif

    // Each side's damage when the run started (`put` false), or that damage
    // given back (`put` true: a rewind's load rolled its random percent again).
    void rec_detail::startDamages(bool put)
    {
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            for (int side = 0; side < kSides; side++)
            {
                if (refs[i].playerNo != s_side[side].player)
                {
                    continue;
                }
                if (!put)
                {
                    s_startDamage[side] = game::damage(refs[i]);
                }
                else if (game::damage(refs[i]) != s_startDamage[side])
                {
                    game::setDamage(refs[i], s_startDamage[side]);
                }
            }
        }
    }

    // A restore just happened (lite or savestate): the run starts again.
    static void restarted(const char* how)
    {
#if TM_TEST_TELEMETRY
        s_test.startFrame = *kGameFrame;
#endif
        resetRun();
        startDamages(false);
        resolveSlots();
#if TM_TEST_TELEMETRY
        s_test.restores++;
#endif
        bool any = playingMode(mode(kHmn)) || playingMode(mode(kCpu));
        s_holding = settings().recording.startPaused && any;
        TM_LOG("record: restored (%s%s), slots %d/%d%s\n", how, s_mirrored ? ", mirrored" : "",
               s_side[kHmn].playSlot + 1, s_side[kCpu].playSlot + 1, s_holding ? ", held until input" : "");
    }

    static void pickMirror()
    {
        if (recordingMode(mode(kHmn)) || recordingMode(mode(kCpu)) || mode(kCpu) == kModeControl)
        {
            s_mirrored = false;
            return;
        }
        int mirror = settings().recording.mirrored;
        s_mirrored = mirror == kMirrorOn || (mirror == kMirrorRandom && (rnd() & 1) != 0);
    }

    static void applyRestore()
    {
        s_restorePending = false;
        pickMirror();
        int extra[kSides];
        extra[kHmn] = settings().recording.randomPercent[main::kSideHuman];
        extra[kCpu] = settings().recording.randomPercent[main::kSideCpu];
        for (int side = 0; side < kSides; side++)
        {
            extra[side] = extra[side] > 0 ? static_cast<int>(rnd() % static_cast<u32>(extra[side] + 1)) : 0;
        }
        const char* why = NULL;
        if (!s_start->restore(s_mirrored, extra, why))
        {
            message(why);
            return;
        }
        restarted(s_start->name());
    }

    // The savestate brought the recording's start state back (its random
    // percent added). It cannot be mirrored: a mirrored run then places the
    // fighters mirrored with the lite placement, keeping their damage.

    static void afterLoad()
    {
        s_restorePending = false;
        if (s_rewind == kRewindLoad)
        {
            rewound();
            return;
        }
        pickMirror();
        if (s_mirrored)
        {
            const char* why = NULL;
            if (!s_start->restore(true, NULL, why))
            {
                message(why);
            }
        }
        restarted("savestate");
    }


    // Save / Re-Save / Prune Positions, once the savestate took the state
    // (exact) or refused it for good (the lite state then).
    static void finishSave(bool exact, const char* why)
    {
        int kind = s_savePending;
        s_savePending = kSaveNone;
        Players who = s_start->players();
        int frames = static_cast<int>(s_t);
        if (kind == kSaveNew)
        {
            clearSlots();
        }
        else if (kind == kSavePrune)
        {
            for (int side = 0; side < kSides; side++)
            {
                for (int i = 0; i < kSlotCount; i++)
                {
                    Slot* sl = slotAt(side, i);
                    if (sl != NULL)
                    {
                        slotDropFront(*sl, frames);
                    }
                }
            }
            TM_LOG("record: dropped the first %d frames of every slot\n", frames);
        }
        s_gen++;
        s_checkpointActive = false;
        s_exact = exact;
        s_mirrored = false;
#if TM_TEST_TELEMETRY
        s_test.startFrame = *kGameFrame;
#endif
        resetRun();
        startDamages(false);
        resolveSlots();
        TM_LOG("record: positions %s (%s%s%s), P%d and P%d\n",
               kind == kSaveNew ? "saved"
                                : (kind == kSaveAgain ? "saved again" : (kind == kSaveImport ? "imported" : "pruned")),
               exact ? "savestate" : "lite", exact ? "" : ": ", exact ? "" : why, who.hmn + 1, who.cpu + 1);
        if (exact)
        {
            s_restorePending = false;
        }
        else
        {
            // The lite state is not the fighters' exact state: every run,
            // the first recording included, starts from a restore. A
            // savestate of earlier positions is no use any more.
            savestate::dropRecordingState();
            s_restorePending = true;
            message("Positions saved without a savestate.");
        }
    }

    static void onQuickLoaded(int slot)
    {
        clearFaAnchor(false);
        s_rewind = kRewindNone;
        s_restorePending = false;
        if (!positionsSaved() || s_quick == NULL || slot < 0 || slot >= savestate::kMaxQuickSlots)
        {
            return;
        }
        const QuickMark& qm = s_quick[slot];
        s_stepRan = false;
        s_sidesRan = 0;
        if (qm.valid && qm.gen == s_gen)
        {
            // The match is back where the quick state was taken in this run
            // of the positions: so is the recording. Its log holds this
            // frame's past; the next frame logged drops the rest.
            s_t = qm.t;
#if TM_TEST_TELEMETRY
            s_test.startFrame = *kGameFrame - s_t;
#endif
            s_restoreTimer = qm.restoreTimer;
            s_mirrored = qm.mirrored;
            s_looped = qm.looped;
            s_holding = qm.holding;
            int curMode[kSides];
            curMode[kHmn] = mode(kHmn);
            curMode[kCpu] = mode(kCpu);
            if (shouldRestoreQuickArmed(settings().recording.startOnFirstInput != 0,
                                        qm.mode[kHmn], curMode[kHmn], qm.mode[kCpu], curMode[kCpu]))
            {
                setRecArmed(qm.recArmed);
            }
            else
            {
                setRecArmed(false);
                if (s_t == 0)
                {
                    armRecordingIfNeeded();
                }
            }
            s_detached = false;
            s_restorePending = false;
            bool otherRun = qm.runId != s_runId;
            // Re-roll any Random slot on a quick savestate load.
            for (int side = 0; side < kSides; side++)
            {
                int cur = curMode[side];
                bool sameMode = qm.mode[side] == cur;
                s_side[side].cancelled = sameMode ? qm.cancelled[side] : false;
                s_side[side].takenOver = sameMode ? qm.takenOver[side] : false;
                s_side[side].counter = sameMode ? qm.counter[side] : false;
                s_takeAt[side] = sameMode ? qm.takeAt[side] : static_cast<u32>(kNoTake);
                if (side == kCpu && cur == kModePlayback && takeoverTarget() == kTakeCpu
                    && s_side[side].cancelled && !s_side[side].takenOver)
                {
                    s_side[side].cancelled = false;
                    s_side[side].counter = false;
                }
                if (otherRun)
                {
                    s_logged[side] = 0;
                    runLogClear(side);
                }
                resolveSideSlot(side, true);
            }
            TM_LOG("record: quick state loaded: back to frame %u, slots %d/%d\n", s_t, s_side[kHmn].playSlot + 1,
                   s_side[kCpu].playSlot + 1);
            return;
        }
        s_detached = true;
        s_holding = false;
        setRecArmed(false);
        TM_LOG("record: quick state from other positions loaded: recording and playback stop until a restore\n");
        if (sideMode(kHmn) != kModeOff || sideMode(kCpu) != kModeOff)
        {
            message("Recording stopped: the state is from other positions.");
        }
    }

#if TM_TEST_TELEMETRY
#else
    void rec_detail::updateTest() {}
#endif

    static void onSavestate(int slot, int event, bool passing, const char* why)
    {
        if (event == savestate::kEventLoaded)
        {
            if (slot != savestate::kSlotRecording)
            {
                onQuickLoaded(slot);
            }
            else
            {
                afterLoad();
            }
            syncController(true);
            updateTest();
            return;
        }
        if (slot != savestate::kSlotRecording)
        {
            if (event == savestate::kEventSaved && s_quick != NULL && slot >= 0 && slot < savestate::kMaxQuickSlots)
            {
                QuickMark& qm = s_quick[slot];
                qm.valid = true;
                qm.gen = s_gen;
                qm.runId = s_runId;
                qm.t = s_t;
                qm.restoreTimer = s_restoreTimer;
                qm.mirrored = s_mirrored;
                qm.looped = s_looped;
                qm.holding = s_holding;
                qm.recArmed = s_recArmed;
                for (int side = 0; side < kSides; side++)
                {
                    qm.mode[side] = mode(side);
                    qm.cancelled[side] = s_side[side].cancelled;
                    qm.takenOver[side] = s_side[side].takenOver;
                    qm.counter[side] = s_side[side].counter;
                    qm.takeAt[side] = s_takeAt[side];
                }
                if (positionsSaved() && s_savePending == kSaveNone)
                {
                    s_checkpointActive = true;
                }
            }
            return;
        }
        if (event == savestate::kEventSaved)
        {
            if (s_quick != NULL)
            {
                u8 dm = savestate::droppedQuickMask();
                for (int s = 0; s < savestate::kMaxQuickSlots; s++)
                {
                    if ((dm & (1u << s)) != 0u)
                    {
                        s_quick[s].valid = false;
                    }
                }
            }
            if (s_faAnchorPending && !positionsSaved() && s_savePending == kSaveNone)
            {
                s_faAnchorPending = false;
                s_faAnchor = true;
                startDamages(false);
                s_t = 0;
                s_looped = false;
                s_stepRan = false;
                s_sidesRan = 0;
                for (int side = 0; side < kSides; side++)
                {
                    s_logged[side] = 0;
                    runLogClear(side);
                }
                TM_LOG("record: freeplay FA anchor saved\n");
                return;
            }
            finishSave(true, NULL);
        }
        else if (!passing && s_rewind == kRewindLoad)
        {
            // The rewind is given up; the run goes on where it was.
            s_rewind = kRewindNone;
            s_restorePending = false;
#if TM_TEST_TELEMETRY
            s_test.refused++;
#endif
            TM_LOG("record: frame decrement refused (load: %s)\n", why);
        }
        else if (!passing)
        {
            if (s_faAnchorPending && !positionsSaved() && s_savePending == kSaveNone)
            {
                s_faAnchorPending = false;
                s_faAnchorFailed = true;
                TM_LOG("record: freeplay FA anchor refused (%s)\n", why);
            }
            else if (s_savePending != kSaveNone)
            {
                finishSave(false, why);
            }
            else if (s_restorePending)
            {
                // Keep s_exact across transient resource refusals (e.g., an active
                // transformation/assist load); downgrade permanently only on real failure.
                if (why == NULL || !game::sameString(why, savestate::resultText(savestate::kErrResources)))
                {
                    s_exact = false;
                }
                TM_LOG("record: savestate refused (%s): lite restore\n", why);
                message("Restored without the savestate.");
                applyRestore();
            }
        }
    }

#if TM_TEST_TELEMETRY
    static void runRequest();
    static void finishTestRequest();
#else
    static inline void runRequest() {}
#endif


    static void runImport()
    {
        Players who;
        who.hmn = s_side[kHmn].player;
        who.cpu = s_side[kCpu].player;
        if (who.hmn < 0 || who.cpu < 0 || !storageReady())
        {
            return;
        }
        s_import.pending = false;
        const char* why = NULL;
        int damage[kSides] = {0, 0};
        if (!liteSet(who, s_import.place, why) || !s_start->restore(false, damage, why))
        {
            message(why);
            return;
        }
        // Saved here, before a step runs (beforeTop asks in this pass).
        s_savePending = kSaveImport;
        TM_LOG("record: imported positions placed: P%d (%.2f, %.2f) P%d (%.2f, %.2f)\n", who.hmn + 1,
               s_import.place[0].x, s_import.place[0].y, who.cpu + 1, s_import.place[1].x, s_import.place[1].y);
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    void importStart(const LitePlacement place[2])
    {
        s_storageWanted = true;
        if (!storageReady())
        {
            storageAllocate(true);
        }
        s_import.place[0] = place[0];
        s_import.place[1] = place[1];
        s_import.pending = true;
    }

    bool storageGaveUp()
    {
        return s_storageWanted && !storageReady() && s_storageTries >= kStorageTries;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    bool importPending()
    {
        return s_import.pending;
    }

#if TM_TEST_TELEMETRY
    void rec_detail::updateTest()
    {
        TestBlock& b = s_test;
        b.t[0] = s_t;
        b.t[1] = s_t;
        b.flags = (s_start->saved() ? kFlagSaved : 0) | (s_holding ? kFlagHolding : 0)
                  | (s_side[kHmn].cancelled ? kFlagHmnCancelled : 0) | (s_side[kCpu].cancelled ? kFlagCpuCancelled : 0)
                  | (s_ctrlPlayer >= 0 ? kFlagPadSwapped : 0) | (storageReady() ? kFlagStorage : 0)
                  | (s_mirrored ? kFlagMirrored : 0) | (s_hmnNeutral ? kFlagHmnNeutral : 0)
                  | (s_exact ? kFlagExact : 0) | (s_detached ? kFlagDetached : 0)
                  | (s_savePending != kSaveNone ? kFlagSavePending : 0)
                  | (s_message != NULL ? kFlagMessage : 0)
                  | (s_recArmed ? kFlagRecArmed : 0);
        b.storage = reinterpret_cast<u32>(storageAddress());
        b.bytes = storageBytes();
        b.lossy = 0;
        for (int side = 0; side < kSides; side++)
        {
            for (int i = 0; i < kSlotCount; i++)
            {
                Slot* s = slotAt(side, i);
                u16 st = s != NULL ? s->start : static_cast<u16>(kNoFrame);
                u16 en = s != NULL ? s->end : 0;
                if (i < 6)
                {
                    b.start[side][i] = st;
                    b.end[side][i] = en;
                }
                else
                {
                    b.startExt[side][i - 6] = st;
                    b.endExt[side][i - 6] = en;
                }
                b.lossy += s != NULL ? s->lossy : 0;
            }
        }
    }
#endif

    static void onGamePads(gfPadStatus* pads)
    {
        game::MatchState m = game::matchState();
        if (!m.running)
        {
            return;
        }
        bool paused = m.paused || lab::menuOpen();
        s_paused = paused;
        if (paused)
        {
            updateTest();
            return;
        }
        const bool ssBusy = lab::savestateBusy();
        if (s_restorePending && !s_exact && !(s_faAnchor && !positionsSaved()))
        {
            if (!ssBusy)
            {
                applyRestore();
            }
        }
        else if ((s_restorePending || s_savePending != kSaveNone) && !ssBusy)
        {
            // The savestate runs at the next top of the main loop: no step
            // in between (lab menu actions and test requests arrive here).
            game::setFrozen(true);
        }
        // A replay takes no live input: it repeats the run's takeovers.
        bool live = s_live && s_rewind == kRewindNone;
        const u32 nf = nextFrame();
        int taken = -1;
        if (live && !s_restorePending)
        {
            int target = takeoverTarget();
            if ((target == kTakeHmn && !s_hmnNeutral) || target == kTakeCpu)
            {
                if (playingMode(mode(target)))
                {
                    taken = target;
                }
            }
        }
        else if (s_rewind == kRewindReplay)
        {
            applyRewindTakeover(nf);
        }
        if (taken >= 0 && !s_side[taken].cancelled)
        {
            s_takeAt[taken] = nf;
            cancel(taken, true, "taken over");
        }
        syncController(false);
        const main::RecordingSettings& r = settings().recording;
        u8 startOnInput = r.startOnFirstInput;
        if (startOnInput != s_prevStartOnInput)
        {
            s_prevStartOnInput = startOnInput;
            if (startOnInput == 0)
            {
                s_recArmed = false;
            }
            else if (s_t == 0)
            {
                armRecordingIfNeeded();
            }
        }
        bool releaseHold = false;
        if (shouldHoldStartPaused(s_holding, r.startPaused != 0, live, ssBusy, releaseHold))
        {
            game::setFrozen(true);
#if TM_TEST_TELEMETRY
            s_test.held++;
#endif
        }
        else if (releaseHold)
        {
            s_holding = false;
            TM_LOG("record: Start Paused released by %s\n", live ? "input" : "setting");
        }
        updateTest();
    }

    // Before the savestate code at the top of the main loop: the last step's
    // bookkeeping, then what the savestate should do in this pass.
    static void beforeTop()
    {
        game::MatchState m = game::matchState();
        if (!m.running)
        {
            return;
        }
        if (s_storageWanted && !storageReady() && s_storageTries < kStorageTries)
        {
            // Only the first and the last refusal are logged (the heap as
            // the wait began and as it was given up).
            int n = s_storageTries++;
            storageAllocate(n > 0 && n < kStorageTries - 1);
        }
        if (s_stepRan)
        {
            flushStep();
        }
        findPlayers();
        runRequest();
        if (m.paused || lab::menuOpen())
        {
            return;
        }
        if (s_messageTimer > 0 && --s_messageTimer == 0)
        {
            s_message = NULL;
        }
        if (s_import.pending && s_savePending == kSaveNone && !s_restorePending)
        {
            runImport();
        }
        if (!positionsSaved() && settings().general.frameAdvance != 0
            && settings().controls.rewindButton != main::kRewindNone
            && !s_faAnchor && !s_faAnchorPending && !s_faAnchorFailed
            && !s_import.pending && s_savePending == kSaveNone && !s_restorePending)
        {
            s_storageWanted = true;
            if (storageReady() || storageAllocate(true))
            {
                s_faAnchorPending = true;
            }
        }
        if (lab::savestateBusy() || game::otherStopBits() != 0)
        {
            return;
        }
        // Play feedback sounds on saves and manual/auto restores; stay silent
        // during frame-decrement rewind loads and Freeplay FA anchor captures.
        if (s_savePending != kSaveNone)
        {
            savestate::requestRecordingSave(true);
        }
        else if (s_faAnchorPending && !positionsSaved())
        {
            savestate::requestRecordingSave(false, false);
        }
        else if (s_restorePending && (s_exact || (s_faAnchor && !positionsSaved())))
        {
            if (savestate::recordingStateValid())
            {
                savestate::requestRecordingLoad(s_rewind == kRewindNone, s_rewind != kRewindNone);
            }
            else if (s_faAnchor && !positionsSaved())
            {
                clearFaAnchor(false);
                s_rewind = kRewindNone;
                s_restorePending = false;
            }
            else
            {
                s_exact = false;
                TM_LOG("record: the positions' savestate is gone: lite restore\n");
                message("Restored without the savestate.");
            }
        }
    }

    // gfApplication +0xFC: the main loop's step budget; gfPadSystem +0x30:
    // video frames since the last pass. How a budget of 1 - 60 (k - 1) runs
    // k steps, and why the frame count is zeroed: docs/internals.md, "The
    // main loop's step budget and the rewind burst".
    enum { kStepBudget = 0xFC, kBurstSteps = 60, kPadFrames = 0x30 };

    static void onPads(u32 phase, gfPadStatus* pads)
    {
        TM_PERF_SCOPE(kPadsRecord);
        if (s_active && phase == iface::kPadsSystem)
        {
            beforeTop();
        }
        if (s_innerPads != NULL)
        {
            s_innerPads(phase, pads);
        }
        if (s_active && phase == iface::kPadsSystem)
        {
#if TM_TEST_TELEMETRY
            finishTestRequest();
#endif
            // The fighters' controllers read this pass's system pads (a
            // press reached the player's input a step before the game pads
            // showed it; measured, setup not recorded), so live input is
            // taken here, after the lab hid what it uses.
            int port = hmnPort();
            s_live = port >= 0 && port < iface::kPadCount && game::padConnectedInMatch(port, pads[port])
                     && liveInput(pads[port]);
            if (s_rewind == kRewindReplay || s_replayed)
            {
                forgetFrames();
                s_replayed = s_rewind == kRewindReplay;
            }
            if (s_rewind == kRewindReplay)
            {
                burst();
            }
        }
        if (s_active && phase == iface::kPadsGame)
        {
            onGamePads(pads);
        }
    }


#if TM_TEST_TELEMETRY

    static void finishTestRequest()
    {
        if (s_testReqPending)
        {
            s_testReqPending = false;
            s_test.request = kReqNone;
            s_test.result++;
        }
    }

    static void runRequest()
    {
        u32 req = s_test.request;
        if (req == kReqNone || s_testReqPending)
        {
            return;
        }
        s_testReqPending = true;
        switch (req)
        {
        case kReqSaveOrRestore:
            saveOrRestore();
            break;
        case kReqRestore:
            requestRestore("harness");
            break;
        case kReqDelete:
            deletePositions();
            break;
        case kReqResave:
            resavePositions();
            break;
        case kReqPrune:
            prunePositions();
            break;
        case kReqCopySlot:
            copyManagedSlot();
            break;
        case kReqDeleteSlot:
            deleteManagedSlot();
            break;
        case kReqHmnMode:
            hmnModeChanged();
            break;
        case kReqCpuMode:
            cpuModeChanged();
            break;
        case kReqSlot:
            slotChanged();
            break;
        case kReqMirror:
            mirroredChanged();
            break;
        default:
            break;
        }
    }
#endif

    // ---- HUD & FSM ----

    RecordingPhase currentPhase()
    {
        PhaseSnapshot snap;
        snap.active = s_active;
        snap.positionsSaved = positionsSaved();
        snap.detached = s_detached;
        snap.holding = s_holding;
        snap.recArmed = s_recArmed;
        snap.rawHmnMode = sideMode(kHmn);
        snap.rawCpuMode = sideMode(kCpu);
        snap.effHmnMode = s_active ? mode(kHmn) : static_cast<int>(kModeOff);
        snap.effCpuMode = s_active ? mode(kCpu) : static_cast<int>(kModeOff);
        snap.hmnCancelled = s_side[kHmn].cancelled;
        snap.hmnTakenOver = s_side[kHmn].takenOver;
        snap.cpuCancelled = s_side[kCpu].cancelled;
        snap.cpuTakenOver = s_side[kCpu].takenOver;
        return deriveRecordingPhase(snap);
    }

    bool barVisible()
    {
        return phaseShowsSeekbar(currentPhase());
    }

    DpadLoadRoute dpadLoadAction(int quickSlot)
    {
        const bool cpuAllowed = !controlledByActive() && settings().cpu.options.control == cpu::kControlLab
                                && !s_cpuTrainingControl;
        const bool anyMode = sideMode(kHmn) != kModeOff || (sideMode(kCpu) != kModeOff && cpuAllowed);
        const bool hasCheckpoint = s_checkpointActive && s_quick != NULL && quickSlot >= 0
                                   && quickSlot < savestate::kMaxQuickSlots && s_quick[quickSlot].valid
                                   && s_quick[quickSlot].gen == s_gen;
        const bool busy = s_savePending != kSaveNone || s_rewind != kRewindNone;
        const bool exactValid = s_exact && savestate::recordingStateValid();
        return routeDpadLoad(s_active, positionsSaved(), anyMode, hasCheckpoint, busy, exactValid);
    }

    void triggerDpadLiteRestore()
    {
        requestRestore("D-Pad Left");
    }

    bool hudVisible()
    {
        return s_active && (s_message != NULL || barVisible());
    }

    int stopEscapeKind()
    {
        return static_cast<int>(deriveStopEscapeKind(currentPhase()));
    }

    bool playbackActive()
    {
        return stopEscapeKind() != kStopNone;
    }

    void stopPlayback()
    {
        if (settings().recording.hmnMode != 0)
        {
            settings().recording.hmnMode = 0;
            hmnModeChanged();
        }
        if (settings().recording.cpuMode != 0)
        {
            settings().recording.cpuMode = 0;
            cpuModeChanged();
        }
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    u32 occupiedSlotMask(int side)
    {
        if (!positionsSaved() || !storageReady() || side < 0 || side >= kSides)
        {
            return 0u;
        }
        return slotMask(side);
    }

    u32 slotFrameCount(int side, int slot)
    {
        if (!positionsSaved() || !storageReady() || side < 0 || side >= kSides || slot < 0 || slot >= kSlotCount)
        {
            return 0u;
        }
        Slot* s = slotAt(side, slot);
        return s != NULL && !slotEmpty(*s) ? s->end : 0u;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    u32 currentFrame()
    {
        return s_t;
    }

    void drawHud()
    {
        HudInfo info;
        info.mode = kHudHidden;
        info.message = s_message;
        info.random = false;
        info.frame = static_cast<int>(s_t);
        info.end = 0;
        info.sideMask = 0;
        info.slotNum = 0;
        const RecordingPhase phase = currentPhase();
        if (phaseShowsSeekbar(phase))
        {
            const int hm = mode(kHmn);
            const int cm = mode(kCpu);
            switch (phase)
            {
            case kRecPhaseWaitInput:
                info.mode = kHudWaitInput;
                break;
            case kRecPhaseArmed:
                info.mode = kHudArmed;
                break;
            case kRecPhaseRecording:
                info.mode = kHudRecord;
                break;
            case kRecPhaseReRecordPlay:
                info.mode = kHudReRecordPlay;
                break;
            case kRecPhaseLiveCancelled:
                info.mode = kHudLiveCancelled;
                break;
            case kRecPhasePlayback:
                info.mode = kHudPlayback;
                break;
            case kRecPhaseControlOnly:
                info.mode = kHudControl;
                break;
            default:
                info.mode = kHudHidden;
                break;
            }
            if (phase == kRecPhaseArmed || phase == kRecPhaseRecording)
            {
                const bool hRec = hm == kModeRecord || (hm == kModeReRecord && s_side[kHmn].cancelled);
                const bool cRec = cm == kModeRecord || (cm == kModeReRecord && s_side[kCpu].cancelled);
                info.sideMask = static_cast<u8>((hRec ? 1u : 0u) | (cRec ? 2u : 0u));
                if (info.sideMask == 1u)
                {
                    info.slotNum = static_cast<u8>(slotSetting(kHmn));
                }
                else if (info.sideMask == 2u)
                {
                    info.slotNum = static_cast<u8>(slotSetting(kCpu));
                }
            }
            for (int side = 0; side < kSides; side++)
            {
                int m = side == kHmn ? hm : cm;
                if (playingMode(m))
                {
                    u32 e = slotEnd(playSlot(side));
                    info.end = static_cast<int>(e) > info.end ? static_cast<int>(e) : info.end;
                    info.random = info.random || slotSetting(side) == 0;
                }
            }
        }
        main::extraRecordHudDraw(info);
    }

    // Play Slot N (CPU counter action): plays the CPU's slot from its first
    // frame using buttons and main stick.
    static bool counterFrame(int slot, u32 t, cpu::Frame& out)
    {
        Slot* s = slotAt(kCpu, slot);
        Input in;
        if (s == NULL || slotEmpty(*s) || !slotRead(*s, static_cast<int>(s->start + t), in))
        {
            return false;
        }
        out.buttons = in.buttons;
        out.x = in.x;
        out.y = in.y;
        return true;
    }

    // ---- attach ----

    static bool s_savedResetti = false;
    static u32 s_origAssistMask = 0u;
    static bool s_narrowedAssist = false;

    void invalidateQuickMark(int slot)
    {
        if (s_quick != NULL && slot >= 0 && slot < savestate::kMaxQuickSlots)
        {
            s_quick[slot].valid = false;
        }
    }

    void restoreAssistSwitchIfPreloaded()
    {
#ifdef __MWERKS__
        if (!s_narrowedAssist || !s_savedResetti)
        {
            return;
        }
        itManager* mgr = itManager::getInstance();
        if (!game::isRam(mgr) || *reinterpret_cast<const u16*>(reinterpret_cast<u32>(mgr) + 0x10BEu) == 0xFFFFu)
        {
            return;
        }
        GameGlobal* g = g_GameGlobal;
        if (game::isRam(g) && game::isRam(g->m_modeMelee))
        {
            u32* sw = reinterpret_cast<u32*>(&g->m_modeMelee->m_meleeInitData.m_itSwitch.m_assist);
            *sw = s_origAssistMask;
            g->m_modeMelee->m_meleeInitData.m_itSwitch.m_assist.m_mrResetti = false;
        }
        s_narrowedAssist = false;
#endif
    }

    void attach(iface::Interface* iface)
    {
        // Mr. Resetti (itKind 0xA1) is the one preloaded item whose archives
        // go into FighterTechqniq instead of AssistFigureResource (itArchive's
        // constructor special case at 0x809BC9B8-0x809BCA04): 0xAB0E0 bytes on
        // Final Destination, leaving 0x6E980 free against our 0x9EAF0 buffer.
        // Clearing his switch bit here, before scMelee::start() runs
        // itManager::setup(), keeps FighterTechqniq empty while the other
        // assist trophies and Pokemon stay on. Narrowing the initial preload
        // mask to one deterministic enabled non-Resetti Assist Trophy until
        // itManager picks its initial preload (frame ~1) keeps cross-match
        // .tms AssistFigureResource & sound-group hashes deterministic while
        // restoring all 26/27 Assist Trophies immediately afterward.
        s_savedResetti = false;
        s_narrowedAssist = false;
        GameGlobal* g = g_GameGlobal;
        if (game::trainingGameMode() && game::isRam(g) && game::isRam(g->m_modeMelee))
        {
            u32* sw = reinterpret_cast<u32*>(&g->m_modeMelee->m_meleeInitData.m_itSwitch.m_assist);
            s_origAssistMask = *sw;
            s_savedResetti = true;
            g->m_modeMelee->m_meleeInitData.m_itSwitch.m_assist.m_mrResetti = false;
            u32 enabled = (*sw) & 0x07FFFFFFu;
            if (enabled != 0u)
            {
                u32 lowest = enabled & (~enabled + 1u);
                *sw = ((*sw) & ~0x07FFFFFFu) | lowest;
                s_narrowedAssist = true;
            }
        }
#if TM_TEST_TELEMETRY
        memset(&s_test, 0, sizeof(s_test));
        s_test.magic = kTestMagic;
#endif
        for (int side = 0; side < kSides; side++)
        {
            SideState& s = s_side[side];
            memset(&s, 0, sizeof(s));
            s.player = -1;
            s_source[side].side = side;
            s_hadInputs[side] = 0;
        }
        s_start = &liteStartState();
        s_start->clear();
        // Recordings are match-scoped: start with modes off and Slot 1 selected.
        resetRows();
        s_storageTries = 0;
        s_storageWanted = false;
        s_restorePending = false;
        s_holding = false;
        s_prevStartOnInput = settings().recording.startOnFirstInput;
        s_mirrored = false;
        s_swapPad = false;
        s_hmnNeutral = false;
        s_ctrlPlayer = -1;
        s_ctrlOrigPlayer = -1;
        s_ctrlOrig = 0;
        findPlayers();
        s_hmnFlick = cpu::button::kFlickJump;
        s_message = NULL;
        s_messageTimer = 0;
        s_cpuTrainingControl = false;
        s_exact = false;
        s_savePending = kSaveNone;
        s_checkpointActive = false;
        clearFaAnchor(true);
        s_gen = 0;
        s_runId = 0;
#ifdef __MWERKS__
        if (s_quick == NULL)
        {
            s_quick = static_cast<QuickMark*>(
                game::allocNetworkZero(static_cast<u32>(sizeof(QuickMark) * savestate::kMaxQuickSlots)));
        }
#endif
        clearQuickMarks();
        s_import.pending = false;
        resetRun();
        savestate::setListener(onSavestate);
        cpu::setSlotFrame(counterFrame);
        s_rng = game::frameCounter() | 1;
        s_innerInput = iface->callbacks.fighterInput;
        s_innerPads = iface->callbacks.pads;
        iface->callbacks.fighterInput = onFighterInput;
        iface->callbacks.pads = onPads;
        s_active = true;
#if TM_TEST_TELEMETRY
        s_testReqPending = false;
        TM_LOG("record: test block at %08x; start state %s\n", &s_test, s_start->name());
#else
        TM_LOG("record: start state %s\n", s_start->name());
#endif
    }

    void detach()
    {
        if (!s_active)
        {
            return;
        }
        if (s_savedResetti)
        {
            GameGlobal* g = g_GameGlobal;
            if (game::isRam(g) && game::isRam(g->m_modeMelee))
            {
                *reinterpret_cast<u32*>(&g->m_modeMelee->m_meleeInitData.m_itSwitch.m_assist) = s_origAssistMask;
            }
            s_savedResetti = false;
            s_narrowedAssist = false;
        }
        releaseAllSides(2);
        savestate::setListener(NULL);
        cpu::setSlotFrame(NULL);
        clearFaAnchor(true);
        s_start->clear();
        storageFree();
#ifdef __MWERKS__
        game::freeNetworkSlot(reinterpret_cast<void**>(&s_quick));
#endif
        s_active = false;
#if TM_TEST_TELEMETRY
        TM_LOG("record: detached after %u steps, %u restores, %u loops\n", s_test.steps, s_test.restores,
               s_test.loops);
#endif
    }
}
}
