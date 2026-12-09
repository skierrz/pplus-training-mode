#pragma once

#include <types.h>
#if defined(__MWERKS__) && !defined(TM_MODULE_EXTRA) && !defined(TM_MODULE_MENU)
#include <OS/OSInterrupt.h>
#include "shared/game/mem.h"
#endif

#include "shared/pplus_addrs.h"

// The game's own menu sounds, asked for the way its menus ask for them:
// sndSystem::playSE(id, -1, 0, 0, -1) on g_sndSystem. Read in the game's
// code (RSBE01 rev 2): Training's pause menu opens with 5 (0x8010567C),
// closes with 6 (0x80105818), moves its cursor and changes its options with
// 0 (0x80105750 and the calls after it) and confirms with 1 (0x80106000);
// the match's pause window plays 2 on B (0x800BB128) and 3 for a choice it
// refuses (0x800BB5F0). The names are those of snd/snd_id.h.
namespace tm {
namespace game {
    enum MenuSound {
        kSoundMove = 0,    // snd_se_system_cursor: the cursor moved, a value changed
        kSoundConfirm = 1, // snd_se_system_fixed: a page opened, a function run
        kSoundBack = 2,    // snd_se_system_cancel: back, or no
        kSoundError = 3,   // snd_se_system_Beep: not available
        kSoundOpen = 5,    // snd_se_system_InfoWindow_Open: the menu opens
        kSoundClose = 6    // snd_se_system_InfoWindow_Close: the menu closes
    };

    // Clear playSE's stage AUX_A reverb send (0x80074D40-54) for menu and
    // drill sounds; 0 leaves it on, matching Brawl's Training pause menu.
    enum { kDryMenuSounds = 1 };

    // g_sndSystem, playSE and BasicSound::SetFxSend in lib/BrawlHeaders/RSBE01.lst
    // (snd/snd_system.h does not compile without warnings here).
    enum {
        kSndSystemPointer = addrs::dol::kSndSystemPtr,
        kPlaySe = addrs::dol::kSndPlaySe,
        kBasicSoundSetAutoStop = addrs::dol::kSndBasicSetAutoStop,
        kBasicSoundSetVolume = addrs::dol::kSndBasicSetVolume,
        kBasicSoundSetPitch = addrs::dol::kSndBasicSetPitch,
        kBasicSoundSetFxSend = addrs::dol::kSndBasicSetFxSend,
        kSeSlotTable = 724,  // g_sndSystem + 0x2D4 (32 slots, 0x20 each)
        kSeSlotStride = 32,  // +0x00 BasicSound*, +0x04 handle (0x80077DB0)
        kSeSlotCount = 32,
        kAuxA = 0
    };

#if defined(__MWERKS__) && (defined(TM_MODULE_EXTRA) || defined(TM_MODULE_MENU))
    // The sound's handle, or -1 if refused; dry clears the stage AUX_A send.
    int playSoundStyled(int id, bool dry, float vol, float pitch, int autoStopFrames = 0);
    inline int playSound(int id, bool dry)
    {
        return playSoundStyled(id, dry, 1.0f, 1.0f, 0);
    }
#else
    inline void applySoundStyle(void* system, int handle, bool dry, float vol, float pitch, int autoStopFrames)
    {
        if (system == NULL || handle < 0)
        {
            return;
        }
        u32 idx = static_cast<u32>(handle) & 0xFFu;
        if (idx >= kSeSlotCount)
        {
            return;
        }
        u32 slotOff = kSeSlotTable + idx * kSeSlotStride;
#ifdef __MWERKS__
        if (!game::isRamSpan(reinterpret_cast<u32>(system) + slotOff, 8u))
        {
            return;
        }
        BOOL irq = OSDisableInterrupts();
#endif
        u8* slot = static_cast<u8*>(system) + slotOff;
        s32 stored = *reinterpret_cast<const s32*>(slot + 4);
        void* sound = *reinterpret_cast<void* const*>(slot);
#ifdef __MWERKS__
        if (stored == handle && game::isRam(sound))
#else
        if (stored == handle && sound != NULL)
#endif
        {
            if (dry)
            {
                typedef void (*SetFxSendFn)(void* sound, int bus, float send);
                reinterpret_cast<SetFxSendFn>(kBasicSoundSetFxSend)(sound, kAuxA, 0.0f);
            }
            if (vol < 0.99f)
            {
                typedef void (*SetVolumeFn)(void* sound, float v, int frames);
                reinterpret_cast<SetVolumeFn>(kBasicSoundSetVolume)(sound, vol, 0);
            }
            if (pitch != 1.0f)
            {
                typedef void (*SetPitchFn)(void* sound, float p);
                reinterpret_cast<SetPitchFn>(kBasicSoundSetPitch)(sound, pitch);
            }
            if (autoStopFrames > 0)
            {
                typedef void (*SetAutoStopFn)(void* sound, int frames);
                reinterpret_cast<SetAutoStopFn>(kBasicSoundSetAutoStop)(sound, autoStopFrames);
            }
        }
#ifdef __MWERKS__
        OSRestoreInterrupts(irq);
#endif
    }

    // The sound's handle, or -1 if refused; dry clears the stage AUX_A send.
    inline int playSoundStyled(int id, bool dry, float vol, float pitch, int autoStopFrames = 0)
    {
        typedef int (*PlaySeFn)(void* system, int id, int, int, int, int);
        void* system = *reinterpret_cast<void**>(kSndSystemPointer);
#ifdef __MWERKS__
        if (!game::isRam(system))
#else
        if (system == NULL)
#endif
        {
            return -1;
        }
        int handle = reinterpret_cast<PlaySeFn>(kPlaySe)(system, id, -1, 0, 0, -1);
        if (dry || vol < 0.99f || pitch != 1.0f || autoStopFrames > 0)
        {
            applySoundStyle(system, handle, dry, vol, pitch, autoStopFrames);
        }
        return handle;
    }

    inline int playSound(int id, bool dry)
    {
        return playSoundStyled(id, dry, 1.0f, 1.0f, 0);
    }
#endif

    // Native Brawl/P+ pitch (1.00) and volume (1.00), dry only (AUX_A cleared).
    inline int playMenuSound(int id)
    {
        return playSound(id, kDryMenuSounds != 0);
    }

    // Quiet muted dry boundary tick for P+TMM Crisp Wall-Tap on clamped min/max.
    inline int playMenuWallTap()
    {
        return playSoundStyled(kSoundMove, kDryMenuSounds != 0, 0.42f, 0.82f, 0);
    }

    // Strictly permanent Heap-0 Brawl SEs (Group 0 & 213, zero cross-heap loads)
    // for graded Curated Drills & Scenarios (silent in freeform General Lab).
    enum DrillSuccessCue {
        kDrillSfxSuccessOff = 0,
        kDrillSfxSuccessCoin,    // 0x1EF7 snd_se_Watch_coin_get (dry, vol 0.80f) [default]
        kDrillSfxSuccessChime,   // 0x1EF1
        kDrillSfxSuccessConfirm, // 0x0013
        kDrillSfxSuccessImpact,  // 0x000D
        kDrillSfxSuccessCount
    };

    enum DrillMissCue {
        kDrillSfxMissOff = 0,
        kDrillSfxMissBeep, // 0x0003 kSoundError (dry, 180ms = 11f auto-stop) [default]
        kDrillSfxMissTick, // 0x204D
        kDrillSfxMissBuzz, // 0x1EF6
        kDrillSfxMissCount
    };

    enum {
        kDrillSfxBeepAutoStopFrames = 11 // 11f @ 60Hz ~= 183ms dry beep cut
    };

    inline bool drillSuccessCueSpec(u8 choice, int& outId, float& outVol)
    {
        outVol = (choice == kDrillSfxSuccessCoin) ? 0.80f : 1.0f;
        switch (choice)
        {
        case kDrillSfxSuccessCoin:
            outId = 0x1EF7;
            return true;
        case kDrillSfxSuccessChime:
            outId = 0x1EF1;
            return true;
        case kDrillSfxSuccessConfirm:
            outId = 0x0013;
            return true;
        case kDrillSfxSuccessImpact:
            outId = 0x000D;
            return true;
        default:
            outId = -1;
            outVol = 1.0f;
            return false;
        }
    }

    inline bool drillMissCueSpec(u8 choice, int& outId, int& outAutoStop)
    {
        outAutoStop = (choice == kDrillSfxMissBeep) ? kDrillSfxBeepAutoStopFrames : 0;
        switch (choice)
        {
        case kDrillSfxMissBeep:
            outId = kSoundError;
            return true;
        case kDrillSfxMissTick:
            outId = 0x204D;
            return true;
        case kDrillSfxMissBuzz:
            outId = 0x1EF6;
            return true;
        default:
            outId = -1;
            outAutoStop = 0;
            return false;
        }
    }

    inline int playDrillSuccessCue(u8 choice)
    {
        int id = -1;
        float vol = 1.0f;
        if (!drillSuccessCueSpec(choice, id, vol))
        {
            return -1;
        }
        return playSoundStyled(id, true, vol, 1.0f, 0);
    }

    inline int playDrillMissCue(u8 choice)
    {
        int id = -1;
        int autoStop = 0;
        if (!drillMissCueSpec(choice, id, autoStop))
        {
            return -1;
        }
        return playSoundStyled(id, true, 1.0f, 1.0f, autoStop);
    }

    inline int playWavedashZoneHitCue()
    {
        return playSoundStyled(kSoundConfirm, true, 1.0f, 1.0f, 0);
    }
}
}
