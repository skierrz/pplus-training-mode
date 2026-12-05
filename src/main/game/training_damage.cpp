#include "main/game/training_damage.h"

#include <OS/OSCache.h>
#include <if/if_mngr.h>
#include <types.h>

#include "shared/game/mem.h"
#include "shared/game/code_patch.h"
#include "shared/game/code_probe.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"

// Keeps the CPU's percent across Training's pause menu. While CPU Damage is
// unchanged since the pause opened, the pause's three calls (kCalls:
// setDamage, setStartDamage, the HUD's setter) are patched out of game code.
// Details: docs/internals.md, "The CPU's damage after Training's pause".
namespace tm {
namespace game {
    enum {
        kIfTraining = 0x78,
        kCpuDamage = 0x28,
        kBctrl = 0x4E800421,
        kNop = 0x60000000,
        kSites = 3
    };
    static const u32 kHudSite = addrs::hooks::kTrainingDamageHud;
    static const u32 kHudSetter = addrs::dol::kIfHudSetDamage;
    // setDamage, setStartDamage, the HUD's damage
    static const u32 kCalls[kSites] = {addrs::hooks::kTrainingDamageSite0, addrs::hooks::kTrainingDamageSite1, kHudSite};

    static bool s_out = false;       // the calls are taken out
    static bool s_refused = false;   // a site held something else: left alone
    static bool s_haveValue = false; // s_value is CPU Damage before the pause
    static s32 s_value = 0;

    // Puts the calls in or takes them out. The words at the sites are read
    // every time, not trusted from the last write: an emulator savestate
    // restores code too. Whether the lab's own savestates can change them is
    // unchecked (main/savestate/snapshot.cpp lists the heaps it copies).
    static void setOut(bool out)
    {
        if (s_refused)
        {
            return;
        }
        u32 delta = code_probe::moduleTextBase(addrs::rel::kModSoraMelee, addrs::rel::kSoraMeleeText)
                    - addrs::rel::kSoraMeleeText;
        u32 sites[kSites] = {kCalls[0] + delta, kCalls[1] + delta, kCalls[2] + delta};
        s32 hudOff = static_cast<s32>(kHudSetter - sites[2]);
        if (hudOff < -0x2000000 || hudOff >= 0x2000000 || (hudOff & 3) != 0)
        {
            s_refused = true;
            TM_LOG("training damage: HUD call site %08x out of branch reach: left alone\n", sites[2]);
            return;
        }
        u32 blHud = 0x48000001u | (static_cast<u32>(hudOff) & 0x03FFFFFCu);
        u32 gameWords[kSites] = {kBctrl, kBctrl, blHud};
        for (int i = 0; i < kSites; i++)
        {
            if (!code_probe::inMem1Code(sites[i], 4u))
            {
                s_refused = true;
                TM_LOG("training damage: call site %08x outside MEM1 code: left alone\n", sites[i]);
                return;
            }
            u32 word = *reinterpret_cast<const u32*>(sites[i]);
            if (word != gameWords[i] && word != kNop)
            {
                s_refused = true;
                TM_LOG("training damage: call site %08x holds %08x, not the game's call: left alone\n", sites[i],
                       word);
                return;
            }
        }
        for (int i = 0; i < kSites; i++)
        {
            u32 want = out ? kNop : gameWords[i];
            if (*reinterpret_cast<const u32*>(sites[i]) != want)
            {
                writeCode(sites[i], want);
            }
        }
        if (out != s_out)
        {
            s_out = out;
            TM_LOG("training damage: the pause's CPU Damage write %s\n", out ? "taken out" : "put back");
        }
    }

    static bool cpuDamageValue(s32& out)
    {
        IfMngr* manager = g_IfMngr;
        if (!isRam(manager))
        {
            return false;
        }
        const void* menu = reinterpret_cast<const void*>(wordAt(manager, kIfTraining));
        if (!isRam(menu))
        {
            return false;
        }
        out = static_cast<s32>(wordAt(menu, kCpuDamage));
        return true;
    }

    void trainingDamageStep(const MatchState& m)
    {
        s32 value = 0;
        if (!m.training || !cpuDamageValue(value))
        {
            s_haveValue = false;
            setOut(false);
            return;
        }
        if (!m.paused || !s_haveValue)
        {
            s_value = value;
            s_haveValue = true;
        }
        bool changed = m.paused && value != s_value;
        setOut(!changed);
    }

    void trainingDamageRestore()
    {
        s_haveValue = false;
        setOut(false);
        // Looked at again in the next match.
        s_refused = false;
    }
}
}
