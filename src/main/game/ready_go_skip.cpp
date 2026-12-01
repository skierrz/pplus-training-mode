#include "main/game/ready_go_skip.h"

#include <OS/OSCache.h>

#include "shared/drill_session.h"
#include "shared/game/scene.h"
#include "shared/log.h"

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
        0x8095117Cu,
        0x80951238u,
        0x8095136Cu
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

    static void writeCode(u32 at, u32 word)
    {
        *reinterpret_cast<u32*>(at) = word;
        DCFlushRange(reinterpret_cast<void*>(at), 4);
        ICInvalidateRange(reinterpret_cast<void*>(at), 4);
    }

    bool readyGoSkipAllowed(bool trainingMode, u8 settingSkipReadyGo, u8 activeDrillId)
    {
        if (!trainingMode || settingSkipReadyGo == 0)
        {
            return false;
        }
        // Keep countdown intact for timed Challenges and Break the Targets!
        if (activeDrillId >= drills::kDrillCancelSprint)
        {
            return false;
        }
        return true;
    }

    void readyGoSkipApply(bool enable)
    {
        if (enable && trainingGameMode())
        {
            if (s_refused)
            {
                return;
            }
            for (int i = 0; i < kReadyGoSites; i++)
            {
                u32 w = *reinterpret_cast<const u32*>(kSites[i]);
                if (w != kOrigWords[i] && w != kSkipWords[i])
                {
                    s_refused = true;
                    TM_LOG("ready_go_skip: site %08x holds %08x, expected %08x: left alone\n",
                           kSites[i], w, kOrigWords[i]);
                    return;
                }
            }
            bool wrote = false;
            for (int i = 0; i < kReadyGoSites; i++)
            {
                if (*reinterpret_cast<const u32*>(kSites[i]) != kSkipWords[i])
                {
                    writeCode(kSites[i], kSkipWords[i]);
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
            if (*reinterpret_cast<const u32*>(kSites[i]) == kSkipWords[i])
            {
                writeCode(kSites[i], kOrigWords[i]);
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
        for (int i = 0; i < kReadyGoSites; i++)
        {
            if (*reinterpret_cast<const u32*>(kSites[i]) != kSkipWords[i])
            {
                return false;
            }
        }
        return s_patched;
    }
}
}
