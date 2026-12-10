#include "shared/game/menu_sound.h"

#ifdef __MWERKS__
#include <OS/OSInterrupt.h>
#endif

#include "shared/game/mem.h"

namespace tm {
namespace game {
    static void applySoundStyleSafe(void* system, int handle, bool dry, float vol, float pitch, int autoStopFrames)
    {
        if (handle < 0)
        {
            return;
        }
        u32 idx = static_cast<u32>(handle) & 0xFFu;
        u32 slotOff = kSeSlotTable + idx * kSeSlotStride;
        if (idx >= kSeSlotCount || !isRamSpan(reinterpret_cast<u32>(system) + slotOff, 8u))
        {
            return;
        }
#ifdef __MWERKS__
        // Guard the slot read and BasicSound setters against Brawl's 5 ms
        // nw4r::snd::SoundThread reclaiming the SE slot mid-call (DSP LLE).
        BOOL irq = OSDisableInterrupts();
#endif
        u8* slot = static_cast<u8*>(system) + slotOff;
        s32 stored = *reinterpret_cast<const s32*>(slot + 4);
        void* sound = *reinterpret_cast<void* const*>(slot);
        if (stored == handle && isRam(sound))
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

#if defined(__MWERKS__) && defined(TM_MODULE_MAIN)
#pragma force_active on
#endif
    int playSoundStyled(int id, bool dry, float vol, float pitch, int autoStopFrames)
    {
        typedef int (*PlaySeFn)(void* system, int id, int, int, int, int);
        void* system = *reinterpret_cast<void**>(kSndSystemPointer);
        if (!isRam(system))
        {
            return -1;
        }
        int handle = reinterpret_cast<PlaySeFn>(kPlaySe)(system, id, -1, 0, 0, -1);
        if (dry || vol < 0.99f || pitch != 1.0f || autoStopFrames > 0)
        {
            applySoundStyleSafe(system, handle, dry, vol, pitch, autoStopFrames);
        }
        return handle;
    }
#if defined(__MWERKS__) && defined(TM_MODULE_MAIN)
#pragma force_active reset
#endif
}
}
