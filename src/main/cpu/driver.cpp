#include "main/cpu/driver.h"

#ifdef __MWERKS__
#include <ft/ft_entry.h>
#include <ft/ft_entry_manager.h>
#endif
#include <string.h>

#include "main/cpu/nana_throw_core.h"
#include "main/cpu/view.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/match.h"
#include "main/game/replay_takeover.h"
#include "main/savestate/snapshot.h"
#include "main/settings.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/log.h"

namespace tm {
namespace cpu {
    struct Slot {
        Source* source;
        u32 flags;
        Owner who;
        bool silenced;   // we cleared the AI flag and owe it back
        bool suspended;  // KO'd: taken, but not driven until it is back
        u8 savedFlag;    // the AI flag to put back
        bool nanaReady;  // `nana` holds this frame's controls for Nana
        bool nanaStill;  // and its stick is held still (holdStill)
        Frame nana;
        u32 lastButtons;
        u32 frame;       // main-input frames seen since attach
        u32 driven;      // frames driven since taken
    };

    struct DriverNet {
        Slot slots[kMaxSlots];
        Slot saved[savestate::kSlotCount][kMaxSlots];
        bool imported[savestate::kSlotCount];
        Claimer claim[2];
        u32 takes;
        u32 releases;
        u32 restores;
        u32 drivenTotal;
        bool attached;
        int keepAi;      // keepAi: the slot whose frame leaves the AI on
        int holdStill;   // holdStill: the slot whose stick is not a flick
        int passThrough; // passThrough: silence AI without overwriting pad triggers
    };
#ifdef __MWERKS__
    static DriverNet* s_net = NULL;
#else
    static DriverNet s_hostNet;
    static DriverNet* s_net = &s_hostNet;
#endif

    void keepAi(int slot)
    {
        if (s_net != NULL)
        {
            s_net->keepAi = slot;
        }
    }

    void holdStill(int slot)
    {
        if (s_net != NULL)
        {
            s_net->holdStill = slot;
        }
    }

    void passThrough(int slot)
    {
        if (s_net != NULL)
        {
            s_net->passThrough = slot;
        }
    }

    static void clear(Slot& s)
    {
        s.source = NULL;
        s.flags = 0;
        s.who.entryId = -1;
        s.silenced = false;
        s.suspended = false;
        s.savedFlag = 0;
        s.nanaReady = false;
        s.nanaStill = false;
        s.lastButtons = 0;
        s.driven = 0;
    }

    // Puts the AI flag back if we cleared it. Not into a slot whose fighter is gone: aiInput's
    // destructor sets its slot to -1 (aiMgr's remove, 0x808FC784), and a new aiInput keeps a
    // slot's value that is not -1 as its AI type (0x808FDDD8), whatever its player is. The match
    // ending releases after the scene has deleted the fighters, so putting Training's CPU flag
    // back there made the next match's fighter in that slot an AI: a replay played after
    // Training ran the AI for its port 2 player, whose random draws desynced it at replay frame
    // 96 (bug report #895).
    static void unsilence(Slot& s, int slot, const char* why)
    {
        if (!s.silenced)
        {
            return;
        }
        s.silenced = false;
        u8 now = 0;
        if (aiFlag(slot, now) && now == 0xFFu)
        {
            TM_LOG("cpu: slot %d AI flag left at -1 (%s: its fighter is gone)\n", slot, why);
            return;
        }
        if (setAiFlag(slot, s.savedFlag))
        {
            s_net->restores++;
            TM_LOG("cpu: slot %d AI flag back to %u (%s)\n", slot, s.savedFlag, why);
        }
    }

    // Clears the AI flag for this frame. Training's menu sets it again when
    // it closes, so this runs every driven frame; a nonzero value found here
    // is what the game wants once we let go.
    static void silence(Slot& s, int slot)
    {
        u8 flag = 0;
        if (!aiFlag(slot, flag))
        {
            return;
        }
        if (!s.silenced || flag != 0)
        {
            s.savedFlag = flag;
        }
        if (!s.silenced)
        {
            TM_LOG("cpu: slot %d AI off (flag was %u)\n", slot, flag);
        }
        s.silenced = true;
        if (flag != 0)
        {
            setAiFlag(slot, 0);
        }
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool take(const Owner& who, Source* source, u32 flags)
    {
        if (s_net == NULL || who.slot < 0 || who.slot >= kMaxSlots || source == NULL || who.sub)
        {
            return false;
        }
        Slot& s = s_net->slots[who.slot];
        if (s.source != NULL)
        {
            release(who.slot, "taken by another source");
        }
        u32 frame = s.frame;
        clear(s);
        s.frame = frame;
        s.source = source;
        s.flags = flags;
        s.who = who;
        s_net->takes++;
        TM_LOG("cpu: take slot %d (P%d entry %x, %s), flags %x\n", who.slot, who.playerNo + 1, who.entryId,
               who.cpu ? "cpu" : "human", flags);
        return true;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    void release(int slot, const char* why)
    {
        if (s_net == NULL || slot < 0 || slot >= kMaxSlots || s_net->slots[slot].source == NULL)
        {
            return;
        }
        Slot& s = s_net->slots[slot];
        unsilence(s, slot, why);
        Source* source = s.source;
        Owner who = s.who;
        TM_LOG("cpu: release slot %d after %u frames (%s)\n", slot, s.driven, why);
        u32 frame = s.frame;
        clear(s);
        s.frame = frame;
        s_net->releases++;
        source->released(who);
    }

    bool controlled(int slot)
    {
        return s_net != NULL && slot >= 0 && slot < kMaxSlots && s_net->slots[slot].source != NULL;
    }

    Source* sourceOf(int slot)
    {
        return controlled(slot) ? s_net->slots[slot].source : NULL;
    }

    u32 lastButtons(int slot)
    {
        return s_net != NULL && slot >= 0 && slot < kMaxSlots ? s_net->slots[slot].lastButtons : 0;
    }

    u32 frameOf(int slot)
    {
        return s_net != NULL && slot >= 0 && slot < kMaxSlots ? s_net->slots[slot].frame : 0;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // On the exact B-release frame during Ike Quick Draw startup/hold (0x113 / 0x11A),
    // dispatch into extra_lab/fighter_kits.cpp before FitIke.pac enters 0x11B.
    static void checkIkeQdRelease(int entryId, u32 effButtons)
    {
        if (main::settings().fighterKits.ikeQdCharge == main::kIkeQdHoldableFull
            && (effButtons & button::kSpecial) == 0u
            && !game::replaySession() && game::matchState().training)
        {
            main::extraIkeQdRelease(entryId);
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void onMain(void* input, const Owner& who)
    {
        DriverNet& net = *s_net;
        Slot& s = net.slots[who.slot];
        s.frame++;
        s.nanaReady = false;
        if (s.source != NULL && s.who.entryId != who.entryId)
        {
            // The match was rebuilt (P+'s reset) and the slot holds another entry.
            release(who.slot, "entry changed");
        }
        if (s.source != NULL && !s.source->wants(who))
        {
            release(who.slot, "source done");
        }
        // The first claimer is asked every frame and may take a slot over;
        // the second only gets free slots.
        if (net.claim[0] != NULL)
        {
            net.claim[0](who);
        }
        if (s.source == NULL && net.claim[1] != NULL)
        {
            net.claim[1](who);
        }
        if (s.source == NULL)
        {
            s.lastButtons = 0;
            Frame prod;
            readFrame(input, prod);
            if (!who.cpu && main::settings().recording.respawnAutoDrop != 0 && game::matchState().training)
            {
                Fighter* rf = fighterOf(who.entryId, false);
                View rv;
                if (rf != NULL && readView(rf, rv) && rv.status == game::kStatusRebirth)
                {
                    Frame drop;
                    if (applyHumanRespawnDrop(true, rv.status, s.frame, prod, drop))
                    {
                        writeFrame(input, drop);
                        prod = drop;
                    }
                }
            }
            checkIkeQdRelease(who.entryId, prod.buttons);
            return;
        }
        View v;
        Fighter* f = fighterOf(who.entryId, false);
        if (f != NULL && readView(f, v) && game::outOfPlay(v.status, false))
        {
            if (!s.suspended)
            {
                s.suspended = true;
                TM_LOG("cpu: slot %d KO'd (status %x), not driven until back\n", who.slot, v.status);
                unsilence(s, who.slot, "KO");
            }
            s.lastButtons = 0;
            return;
        }
        if (s.suspended)
        {
            s.suspended = false;
            TM_LOG("cpu: slot %d back (status %x), driven again\n", who.slot, v.status);
        }
        Frame produced;
        readFrame(input, produced);
        Frame out = produced;
        net.keepAi = -1;
        net.holdStill = -1;
        net.passThrough = -1;
        bool wrote = s.source->next(who, produced, out);
        bool keep = net.keepAi == who.slot;
        bool still = wrote && net.holdStill == who.slot;
        bool passthru = wrote && net.passThrough == who.slot;
        if (!wrote || keep)
        {
            // The source lets the game have this frame, or changes what
            // the AI made of it: with the AI flag back, the AI runs from
            // the next frame on.
            unsilence(s, who.slot, "source lets the game drive");
            s.lastButtons = produced.buttons;
            if (!wrote)
            {
                checkIkeQdRelease(who.entryId, produced.buttons);
                return;
            }
        }
        else if (s.flags & kSilenceAi)
        {
            silence(s, who.slot);
        }
        if (!passthru)
        {
            writeFrame(input, out);
            if (still)
            {
                holdStickStill(who.entryId, false, out);
            }
        }
        s.lastButtons = passthru ? produced.buttons : out.buttons;
        checkIkeQdRelease(who.entryId, s.lastButtons);
        s.driven++;
        net.drivenTotal++;
        // Nana's AI made her own frame when the AI is left on.
        if ((s.flags & kWithNana) && !keep && !passthru)
        {
            s.nana = out;
            s.nanaReady = true;
            s.nanaStill = still;
        }
    }

    // Nana's controller reads her input after Popo's in the same frame
    // (observed; opponent not recorded: Popo, Nana, then the others).
    static void onSub(void* input, const Owner& who)
    {
        Slot& s = s_net->slots[who.slot];
        const bool liveTrain = !game::replaySession() && game::matchState().training;
        const main::Settings& st = main::settings();
        // Check Hold Spot BEFORE s.nanaReady so CPU Ice Climbers under CPU options /
        // recordings also honor Hold Spot instead of mirroring Popo's driven frame.
        if (liveTrain && st.fighterKits.icNanaAi == main::kIcAiHoldSpot
            && main::extraIcHoldSpot(who.entryId))
        {
            Frame zero;
            zero.buttons = 0;
            zero.x = 0.0f;
            zero.y = 0.0f;
            writeFrame(input, zero);
            holdStickStill(who.entryId, true, zero);
            s.nanaReady = false;
            return;
        }
        const bool mirrorNana = (s.source != NULL && s.nanaReady && s.who.entryId == who.entryId);
        Frame mirrored;
        mirrored.buttons = 0u;
        mirrored.x = 0.0f;
        mirrored.y = 0.0f;
        bool mirroredStill = false;
        if (mirrorNana)
        {
            mirrored = s.nana;
            mirroredStill = s.nanaStill;
            s.nanaReady = false;
        }
        else if (!liveTrain)
        {
            return;
        }

        const u8 mode = liveTrain ? st.fighterMechanics.nanaThrow : static_cast<u8>(main::kNanaThrowDefault);
        if (mode != main::kNanaThrowDefault)
        {
            Fighter* nana = fighterOf(who.entryId, true);
            View v;
            if (nana != NULL && readView(nana, v) && v.status == game::kStatusCatchWait)
            {
                Frame aiProduced;
                readFrame(input, aiProduced);
                Frame out;
                bool outStill = false;
                if (resolveNanaSubFrame(liveTrain, mode, mirrorNana, mirrored, mirroredStill, v.status, v.lr,
                                        aiProduced, out, outStill))
                {
                    writeFrame(input, out);
                    if (outStill)
                    {
                        holdStickStill(who.entryId, true, out);
                    }
                }
                return;
            }
        }
        if (mirrorNana)
        {
            writeFrame(input, mirrored);
            if (mirroredStill)
            {
                holdStickStill(who.entryId, true, mirrored);
            }
        }
    }

    void onFighterInput(const iface::FighterInput* call)
    {
        Owner who;
        if (s_net == NULL || !s_net->attached || !findOwner(call->input, call->entryId, who) || who.slot < 0
            || who.slot >= kMaxSlots)
        {
            return;
        }
        if (who.sub)
        {
            onSub(call->input, who);
        }
        else
        {
            onMain(call->input, who);
        }
    }

    void driverSaved(int which)
    {
        if (s_net != NULL && which >= 0 && which < savestate::kSlotCount)
        {
            memcpy(s_net->saved[which], s_net->slots, sizeof(s_net->slots));
            s_net->imported[which] = false;
        }
    }

    void driverResetSaved(int which)
    {
        if (s_net != NULL && which >= 0 && which < savestate::kSlotCount)
        {
            memset(s_net->saved[which], 0, sizeof(s_net->saved[which]));
            for (int i = 0; i < kMaxSlots; i++)
            {
                s_net->saved[which][i].who.entryId = -1;
            }
            s_net->imported[which] = true;
        }
    }

    void driverLoaded(int which)
    {
        if (s_net != NULL && which >= 0 && which < savestate::kSlotCount)
        {
            memcpy(s_net->slots, s_net->saved[which], sizeof(s_net->slots));
#ifdef __MWERKS__
            if (s_net->imported[which] && game::isRam(g_ftEntryManager))
            {
                game::FighterRef refs[game::kMaxFighters];
                int n = game::listFighters(refs, game::kMaxFighters);
                for (int i = 0; i < n; i++)
                {
                    if (!refs[i].cpu)
                    {
                        continue;
                    }
                    ftEntry* e = g_ftEntryManager->getEntity(refs[i].entryId);
                    if (!game::isRam(e) || e->m_entryId != refs[i].entryId)
                    {
                        continue;
                    }
                    u8 flag = 0;
                    if (aiFlag(e->m_slotIndex, flag) && flag == 0)
                    {
                        setAiFlag(e->m_slotIndex, 1);
                    }
                }
            }
#endif
        }
    }

    void attach(Claimer first, Claimer second)
    {
#ifdef __MWERKS__
        if (s_net == NULL)
        {
            s_net = static_cast<DriverNet*>(game::allocNetworkZero(static_cast<u32>(sizeof(DriverNet))));
        }
#endif
        if (s_net == NULL)
        {
            return;
        }
        DriverNet& net = *s_net;
        memset(&net, 0, sizeof(net));
        for (int i = 0; i < kMaxSlots; i++)
        {
            net.slots[i].who.entryId = -1;
        }
        for (int s = 0; s < savestate::kSlotCount; s++)
        {
            driverSaved(s);
        }
        net.claim[0] = first;
        net.claim[1] = second;
        net.keepAi = -1;
        net.holdStill = -1;
        net.attached = true;
        viewAttach();
    }

    void detach()
    {
        viewDetach();
        if (s_net == NULL)
        {
            return;
        }
        for (int i = 0; i < kMaxSlots; i++)
        {
            release(i, "match ending");
        }
        s_net->attached = false;
        TM_LOG("cpu: %u takes, %u releases, %u AI flags put back, %u frames driven\n", s_net->takes, s_net->releases,
               s_net->restores, s_net->drivenTotal);
#ifdef __MWERKS__
        game::freeNetworkSlot(reinterpret_cast<void**>(&s_net));
#endif
    }
}
}
