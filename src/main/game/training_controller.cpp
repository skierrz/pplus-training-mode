#include "main/game/training_controller.h"

#include <OS/OSCache.h>

#include "shared/game/scene.h"
#include "shared/game/code_patch.h"
#include "shared/game/code_probe.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace game {
    enum {
        kReassignSite = addrs::hooks::kTrainingReassign,
        kReassignOrig = 0x8B1BFFFF, // lbz r24, -1(r27)
        kReassignSkip = 0x48000170  // b 0x80962e7c
    };

    static u32 s_owners = 0;
    static bool s_refused = false;

    static void apply()
    {
        u32 site = code_probe::relAddr(addrs::rel::kModSoraMelee, addrs::rel::kSoraMeleeText, kReassignSite);
        if (!code_probe::inMem1Code(site, 4u))
        {
            s_refused = true;
            TM_LOG("training controller: site %08x outside MEM1 code: left alone\n", site);
            return;
        }
        u32 word = *reinterpret_cast<const u32*>(site);
        if (s_owners != 0 && trainingGameMode())
        {
            if (s_refused)
            {
                return;
            }
            if (word != kReassignOrig && word != kReassignSkip)
            {
                s_refused = true;
                TM_LOG("training controller: site %08x holds %08x, not the game's instruction: left alone\n",
                       site, word);
                return;
            }
            if (word != kReassignSkip)
            {
                writeCode(site, kReassignSkip);
            }
            return;
        }
        // Restore without the Training gate, and only if our skip branch is there.
        if (word == kReassignSkip)
        {
            writeCode(site, kReassignOrig);
        }
    }

    void trainingControllerSuppress(u32 owner, bool on)
    {
        s_owners = on ? (s_owners | owner) : (s_owners & ~owner);
        apply();
    }

    u32 trainingControllerOwners()
    {
        return s_owners;
    }

    void trainingControllerRestore()
    {
        s_owners = 0;
        apply();
        s_refused = false;
    }
}
}
