#include "main/game/ready_go_skip.h"

#include <OS/OSCache.h>

#include "shared/drill_session.h"
#include "shared/game/code_patch.h"
#include "shared/game/code_probe.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace game {
    enum {
        kReadyGoSites = 3
    };

    // Verified against RSBE01 rev 2 / P+ 3.2.1 sora_melee.rel (zero overlap with
    // MyMusic.asm @ 0x80951198, StageFiles.asm @ 0x80951408, Wild.asm @ 0x80951454):
    //   0x8095117C: keep m_operatorBgm->isReady(), jump to m_operatorBgm->startPlay()
    //   0x80951238: skip 62f lockout + "READY... GO!" VO, jump to setOperation(1) + setVision(7)
    //   0x8095136C: skip GO chime SE, finalize m_state = 4 and +0x54 |= 0x80
    static const u32 kSites[kReadyGoSites] = {
        addrs::hooks::kReadyGoSite0,
        addrs::hooks::kReadyGoSite1,
        addrs::hooks::kReadyGoSite2
    };
    static const u32 kOrigWords[kReadyGoSites] = {
        0x3C60805Au, // lis r3, -32678
        0xC01F0000u, // lfs f0, 0(r31)
        0x807E0044u  // lwz r3, 68(r30)
    };
    static const u32 kSkipWords[kReadyGoSites] = {
        0x480000B4u, // b 0x80951230
        0x480000D8u, // b 0x80951310
        0x48000068u  // b 0x809513D4
    };

    static bool s_patched = false;
    static bool s_refused = false;

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool readyGoSkipAllowed(bool trainingMode, u8 settingSkipReadyGo, u8 activeDrillId)
    {
        if (!trainingMode || settingSkipReadyGo == 0)
        {
            return false;
        }
        // Keep countdown intact for timed Break the Targets!
        if (activeDrillId == drills::kDrillComboBreakRush)
        {
            return false;
        }
        return true;
    }

    static u32 meleeDelta()
    {
        return code_probe::moduleTextBase(addrs::rel::kModSoraMelee, addrs::rel::kSoraMeleeText)
               - addrs::rel::kSoraMeleeText;
    }

    void readyGoSkipApply(bool enable)
    {
        u32 delta = meleeDelta();
        if (enable && trainingGameMode())
        {
            if (s_refused)
            {
                return;
            }
            for (int i = 0; i < kReadyGoSites; i++)
            {
                u32 site = kSites[i] + delta;
                if (!code_probe::inMem1Code(site, 4u))
                {
                    s_refused = true;
                    TM_LOG("ready_go_skip: site %08x outside MEM1 code: left alone\n", site);
                    return;
                }
                u32 w = *reinterpret_cast<const u32*>(site);
                if (w != kOrigWords[i] && w != kSkipWords[i])
                {
                    s_refused = true;
                    TM_LOG("ready_go_skip: site %08x holds %08x, expected %08x: left alone\n",
                           site, w, kOrigWords[i]);
                    return;
                }
            }
            bool wrote = false;
            for (int i = 0; i < kReadyGoSites; i++)
            {
                u32 site = kSites[i] + delta;
                if (*reinterpret_cast<const u32*>(site) != kSkipWords[i])
                {
                    writeCode(site, kSkipWords[i]);
                    wrote = true;
                }
            }
            s_patched = true;
            if (wrote)
            {
                TM_LOG("ready_go_skip: stOperatorReadyGo 62f lockout skipped\n");
            }
            return;
        }
        // Unconditionally restore any site holding our skip branch (no Training gate).
        bool restored = false;
        for (int i = 0; i < kReadyGoSites; i++)
        {
            u32 site = kSites[i] + delta;
            if (code_probe::inMem1Code(site, 4u) && *reinterpret_cast<const u32*>(site) == kSkipWords[i])
            {
                writeCode(site, kOrigWords[i]);
                restored = true;
            }
        }
        s_patched = false;
        if (restored)
        {
            TM_LOG("ready_go_skip: stOperatorReadyGo restored\n");
        }
    }

    void readyGoSkipRestore()
    {
        readyGoSkipApply(false);
        s_refused = false;
    }

    bool readyGoSkipPatched()
    {
        u32 delta = meleeDelta();
        for (int i = 0; i < kReadyGoSites; i++)
        {
            u32 site = kSites[i] + delta;
            if (!code_probe::inMem1Code(site, 4u) || *reinterpret_cast<const u32*>(site) != kSkipWords[i])
            {
                return false;
            }
        }
        return s_patched;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif
}
}
