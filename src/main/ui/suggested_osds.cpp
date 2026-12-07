#include "main/ui/suggested_osds.h"

#include <stddef.h>

#include "main/ui/menu.h"

namespace tm {
namespace ui {
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    u32 suggestedOsdMaskForDrill(u8 activeDrill)
    {
        TM_STATIC_ASSERT(drills::kDrillReactionLab == 11, tm_sug_drill_reaction_11);
        TM_STATIC_ASSERT(drills::kDrillTechchaseEscape == 12, tm_sug_drill_techchase_12);
        TM_STATIC_ASSERT(drills::kDrillRecoverySweetspot == 13, tm_sug_drill_recovery_13);
        TM_STATIC_ASSERT(drills::kDrillFloorhug == 14, tm_sug_drill_floorhug_14);
        TM_STATIC_ASSERT(drills::kDrillIdCount == 19, tm_sug_drill_count_19);
        static const u32 kDrillMasks[drills::kDrillIdCount] = {
            0u,                                 // kDrillNone (0)
            kSugLedgedashInfo,                  // kDrillLedgedash (1)
            kSugWavedash,                       // kDrillWavedash (2)
            kSugLCancel,                        // kDrillLCancel (3)
            kSugActOoLag | kSugActOoAirborne,   // kDrillHoverFloat (4)
            kSugPowershield,                    // kDrillPowershield (5)
            0u,                                 // reserved (6)
            0u,                                 // reserved (7)
            0u,                                 // reserved (8)
            0u,                                 // reserved (9)
            0u,                                 // reserved (10)
            0u,                                 // reserved (11)
            0u,                                 // reserved (12)
            0u,                                 // reserved (13)
            0u,                                 // reserved (14 - promoted to Scenario 10)
            0u,                                 // reserved (15)
            0u,                                 // reserved (16)
            0u,                                 // kDrillComboBreakRush (17)
            kSugLockoutTimers                   // kDrillFootstoolAgt (18)
        };
        return activeDrill < drills::kDrillIdCount ? kDrillMasks[activeDrill] : 0u;
    }

    u32 suggestedOsdMaskForScenario(u8 activeScenario)
    {
        static const u32 kScenMasks[] = {
            0u,                                 // kPresetOff (0)
            0u,                                 // kPresetComboLab (1): native top-left counter
            kSugLockoutTimers,                  // kPresetTechchase (2)
            0u,                                 // kPresetEdgeguard (3)
            kSugFrameAdvantage | kSugActOos,    // kPresetShieldPressure (4)
            kSugActOos,                         // kPresetShieldDrop (5)
            kSugSdi | kSugLockoutTimers,        // kPresetLedgetech (6)
            kSugSdi | kSugActOoHitstun,         // kPresetSlideOff (7)
            kSugGrabBreakout,                   // kPresetGrabEscape (8)
            kSugSdi | kSugActOoHitstun,         // kPresetMultiHitSdi (9)
            kSugSdi | kSugActOoHitstun          // kPresetFloorhug (10)
        };
        TM_STATIC_ASSERT(sizeof(kScenMasks) / sizeof(kScenMasks[0]) == main::kDrillOsdScenarioCount + 1,
                         tm_sug_scen_masks_count);
        return activeScenario < (sizeof(kScenMasks) / sizeof(kScenMasks[0])) ? kScenMasks[activeScenario] : 0u;
    }

    u32 suggestedOsdMask(u8 activeDrill, u8 activeScenario)
    {
        if (activeDrill != drills::kDrillNone)
        {
            return suggestedOsdMaskForDrill(activeDrill);
        }
        return suggestedOsdMaskForScenario(activeScenario);
    }

    int drillOsdSlot(u8 activeDrill, u8 activeScenario)
    {
        if (activeDrill >= 1 && activeDrill <= main::kDrillOsdDrillCount)
        {
            return static_cast<int>(activeDrill - 1);
        }
        if (activeDrill == drills::kDrillFootstoolAgt)
        {
            return static_cast<int>(main::kDrillOsdDrillCount + main::kDrillOsdScenarioCount);
        }
        if (activeScenario >= 1 && activeScenario <= main::kDrillOsdScenarioCount)
        {
            return static_cast<int>(main::kDrillOsdDrillCount + activeScenario - 1);
        }
        return -1;
    }

    const u16* osdToggleOffsets()
    {
        static const u16 kOffsets[kOsdToggleCount] = {
            static_cast<u16>(offsetof(main::Settings, osd.wavedash)),
            static_cast<u16>(offsetof(main::Settings, osd.lCancel)),
            static_cast<u16>(offsetof(main::Settings, osd.ledgedashInfo)),
            static_cast<u16>(offsetof(main::Settings, osd.actOos)),
            static_cast<u16>(offsetof(main::Settings, osd.frameAdvantage)),
            static_cast<u16>(offsetof(main::Settings, osd.frameAdvantageOnHit)),
            static_cast<u16>(offsetof(main::Settings, osd.dashback)),
            static_cast<u16>(offsetof(main::Settings, osd.powershield)),
            static_cast<u16>(offsetof(main::Settings, osd.actOoLag)),
            static_cast<u16>(offsetof(main::Settings, osd.actOoAirborne)),
            static_cast<u16>(offsetof(main::Settings, osd.actOoHitstun)),
            static_cast<u16>(offsetof(main::Settings, osd.jumpCancel)),
            static_cast<u16>(offsetof(main::Settings, osd.fastfall)),
            static_cast<u16>(offsetof(main::Settings, osd.boostGrab)),
            static_cast<u16>(offsetof(main::Settings, osd.sdi)),
            static_cast<u16>(offsetof(main::Settings, osd.lockoutTimers)),
            static_cast<u16>(offsetof(main::Settings, osd.comboCounter)),
            static_cast<u16>(offsetof(main::Settings, osd.grabBreakout)),
            static_cast<u16>(offsetof(main::Settings, osd.itemThrow)),
            static_cast<u16>(offsetof(main::Settings, cpu.options.techTrackerOsd)),
            static_cast<u16>(offsetof(main::Settings, osdPresets.rarOsd)),
            static_cast<u16>(offsetof(main::Settings, osdPresets.bReverseOsd))
        };
        return kOffsets;
    }

    int osdBitForOffset(u16 offset)
    {
        const u16* offsets = osdToggleOffsets();
        for (int i = 0; i < kOsdToggleCount; i++)
        {
            if (offsets[i] == offset)
            {
                return i;
            }
        }
        return -1;
    }

    u32 homeLabOsdMask(const main::Settings& s)
    {
        const u8* raw = reinterpret_cast<const u8*>(&s);
        const u16* offsets = osdToggleOffsets();
        u32 mask = 0u;
        for (int i = 0; i < kOsdToggleCount; i++)
        {
            if (raw[offsets[i]] != 0)
            {
                mask |= (1u << i);
            }
        }
        return mask;
    }

    void writeHomeLabOsdMask(main::Settings& s, u32 mask)
    {
        u8* raw = reinterpret_cast<u8*>(&s);
        const u16* offsets = osdToggleOffsets();
        for (int i = 0; i < kOsdToggleCount; i++)
        {
            raw[offsets[i]] = static_cast<u8>((mask >> i) & 1u);
        }
    }

    u32 osdPresetMask(u8 preset, const main::OsdPresetsSettings& presets, bool* validCustom)
    {
        if (validCustom != NULL)
        {
            *validCustom = false;
        }
        switch (preset)
        {
        case main::kOsdPresetEssentials:
            if (validCustom != NULL) *validCustom = true;
            return 0x0003Fu;
        case main::kOsdPresetMovement:
            if (validCustom != NULL) *validCustom = true;
            return 0x83B47u;
        case main::kOsdPresetDefense:
            if (validCustom != NULL) *validCustom = true;
            return 0x2C498u;
        case main::kOsdPresetAllOff:
            if (validCustom != NULL) *validCustom = true;
            return 0x00000u;
        case main::kOsdPresetCustom1:
        case main::kOsdPresetCustom2:
        case main::kOsdPresetCustom3:
        {
            u32 saved = presets.customMask[preset - main::kOsdPresetCustom1];
            if ((saved & main::kOsdCustomSavedBit) != 0u)
            {
                if (validCustom != NULL) *validCustom = true;
                return saved & kOsdMaskAll;
            }
            return 0u;
        }
        default:
            return 0u;
        }
    }

    u8 matchOsdPresetForMask(u32 mask, const main::OsdPresetsSettings& presets)
    {
        mask &= kOsdMaskAll;
        if (mask == 0x00000u) return main::kOsdPresetAllOff;
        if (mask == 0x0003Fu) return main::kOsdPresetEssentials;
        if (mask == 0x83B47u) return main::kOsdPresetMovement;
        if (mask == 0x2C498u) return main::kOsdPresetDefense;
        for (int i = 0; i < main::kOsdCustomSlotCount; i++)
        {
            u32 saved = presets.customMask[i];
            if ((saved & main::kOsdCustomSavedBit) != 0u && (saved & kOsdMaskAll) == mask)
            {
                return static_cast<u8>(main::kOsdPresetCustom1 + i);
            }
        }
        return main::kOsdPresetCustom;
    }

    u32 effectiveOsdMask(const main::Settings& s, u8 activeDrill, u8 activeScenario)
    {
        u32 home = homeLabOsdMask(s);
        int slot = drillOsdSlot(activeDrill, activeScenario);
        if (slot < 0)
        {
            return home;
        }
        u32 sug = s.osd.suggestedOsds != 0 ? suggestedOsdMask(activeDrill, activeScenario) : 0u;
        const main::DrillOsdSlot& d = s.drillOsds.slots[slot];
        return ((home | sug | d.addedMask) & ~d.mutedMask) & kOsdMaskAll;
    }

    OsdDisplayState osdDisplayState(const main::Settings& s, u8 activeDrill, u8 activeScenario, int bit)
    {
        if (bit < 0 || bit >= kOsdToggleCount)
        {
            return kOsdDispOff;
        }
        u32 b = 1u << bit;
        int slot = drillOsdSlot(activeDrill, activeScenario);
        if (slot < 0)
        {
            return (homeLabOsdMask(s) & b) != 0u ? kOsdDispOn : kOsdDispOff;
        }
        u32 eff = effectiveOsdMask(s, activeDrill, activeScenario);
        if ((eff & b) == 0u)
        {
            return kOsdDispOff;
        }
        u32 explicitOn = homeLabOsdMask(s) | s.drillOsds.slots[slot].addedMask;
        return (explicitOn & b) != 0u ? kOsdDispOn : kOsdDispAuto;
    }

    void clearMutedBitAcrossDrills(main::Settings& s, u32 bits)
    {
        u32 clear = bits & kOsdMaskAll;
        for (int i = 0; i < main::kDrillOsdSlotCount; i++)
        {
            s.drillOsds.slots[i].mutedMask &= ~clear;
        }
    }

    void toggleOsdBit(main::Settings& s, u8 activeDrill, u8 activeScenario, int bit)
    {
        if (bit < 0 || bit >= kOsdToggleCount)
        {
            return;
        }
        u32 b = 1u << bit;
        int slot = drillOsdSlot(activeDrill, activeScenario);
        if (slot < 0)
        {
            u32 next = homeLabOsdMask(s) ^ b;
            writeHomeLabOsdMask(s, next);
            s.osd.preset = main::kOsdPresetCustom;
            if ((next & b) != 0u)
            {
                clearMutedBitAcrossDrills(s, b);
            }
            else
            {
                for (int i = 0; i < main::kDrillOsdSlotCount; i++)
                {
                    u32 sug = i < main::kDrillOsdDrillCount
                                  ? suggestedOsdMaskForDrill(static_cast<u8>(i + 1))
                                  : (i < main::kDrillOsdDrillCount + main::kDrillOsdScenarioCount
                                         ? suggestedOsdMaskForScenario(static_cast<u8>(i - main::kDrillOsdDrillCount + 1))
                                         : (i == main::kDrillOsdDrillCount + main::kDrillOsdScenarioCount
                                                ? suggestedOsdMaskForDrill(drills::kDrillFootstoolAgt)
                                                : 0u));
                    if ((sug & b) == 0u)
                    {
                        s.drillOsds.slots[i].mutedMask &= ~b;
                    }
                }
            }
            return;
        }
        u32 eff = effectiveOsdMask(s, activeDrill, activeScenario);
        u32 base = homeLabOsdMask(s) | (s.osd.suggestedOsds != 0 ? suggestedOsdMask(activeDrill, activeScenario) : 0u);
        main::DrillOsdSlot& d = s.drillOsds.slots[slot];
        if ((eff & b) != 0u)
        {
            d.addedMask &= ~b;
            if ((base & b) != 0u)
            {
                d.mutedMask |= b;
            }
            else
            {
                d.mutedMask &= ~b;
            }
        }
        else
        {
            d.mutedMask &= ~b;
            if ((base & b) == 0u)
            {
                d.addedMask |= b;
            }
            else
            {
                d.addedMask &= ~b;
            }
        }
    }

    void applyOsdMaskToScope(main::Settings& s, u8 activeDrill, u8 activeScenario, u32 targetMask)
    {
        targetMask &= kOsdMaskAll;
        int slot = drillOsdSlot(activeDrill, activeScenario);
        if (slot < 0)
        {
            writeHomeLabOsdMask(s, targetMask);
            clearMutedBitAcrossDrills(s, targetMask);
            return;
        }
        u32 base = homeLabOsdMask(s) | (s.osd.suggestedOsds != 0 ? suggestedOsdMask(activeDrill, activeScenario) : 0u);
        s.drillOsds.slots[slot].addedMask = targetMask & ~base;
        s.drillOsds.slots[slot].mutedMask = base & ~targetMask;
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    void resetDrillOsdSlot(main::Settings& s, u8 activeDrill, u8 activeScenario)
    {
        int slot = drillOsdSlot(activeDrill, activeScenario);
        if (slot >= 0)
        {
            s.drillOsds.slots[slot].addedMask = 0u;
            s.drillOsds.slots[slot].mutedMask = 0u;
        }
    }

    u32 activeEffectiveOsdMask(const main::Settings& s, bool extraReady)
    {
        const MenuScope* sc = menuScope();
        u32 mask = (!extraReady || (sc != NULL && sc->directGlobalOsds))
                       ? homeLabOsdMask(s)
                       : effectiveOsdMask(s, pages::practiceMenuState()->activeDrill,
                                          pages::scenarioMenuState()->preset);
        if (sc != NULL && sc->allowedOsdMask != 0u)
        {
            mask &= sc->allowedOsdMask;
        }
        return mask;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    void resetAllDrillOsds(main::Settings& s)
    {
        for (int i = 0; i < main::kDrillOsdSlotCount; i++)
        {
            s.drillOsds.slots[i].addedMask = 0u;
            s.drillOsds.slots[i].mutedMask = 0u;
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
