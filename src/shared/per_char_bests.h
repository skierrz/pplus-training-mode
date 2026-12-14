#pragma once

#include <stddef.h>
#include <string.h>
#include <types.h>

#include "shared/drill_session.h"
#include "shared/version.h"

// Per-character Personal Bests table (32 mode slots x 56 canonical P+ fighter
// slots = 3,584 B payload + 16 B header = 3,600 B), allocated once in
// Heaps::Network on Wii and referenced via drills::Session::perCharPtr.
//
// Indexed directly by canonical gmCharacterKind (0x00..0x35, mapping Nana 0x12
// to Ice Climbers 0x10). Persisted atomically in bests-a.bin / bests-b.bin
// format v2 alongside the all-character global Session::best[32].
namespace tm {
namespace drills {
    enum {
        kPerCharBestMagic = 0x544D5042, // "TMPB"
        kPerCharBestVersion = 1,
        kPerCharBestFighters = 56,
        kPerCharBestPayloadBytes = kBestSlots * kPerCharBestFighters * 2,
        kPerCharBestBytes = 16 + kPerCharBestPayloadBytes
    };

    struct PerCharBests {
        u32 magic;        // kPerCharBestMagic
        u16 version;      // kPerCharBestVersion
        u16 slotCount;    // kBestSlots (32)
        u16 fighterCount; // kPerCharBestFighters (56)
        u16 reserved[3];
        u16 val[kBestSlots][kPerCharBestFighters];
    };
    TM_STATIC_ASSERT(sizeof(PerCharBests) == kPerCharBestBytes, tm_per_char_bests_size);

#ifndef __MWERKS__
    // On 64-bit host tests, pointers cannot fit in Session::perCharPtr (u32).
    // Store an inline test registry keyed by non-zero handle id (1..8).
    struct HostPerCharRegistry {
        static PerCharBests* slotImpl(u32 idx, PerCharBests* setVal, bool doSet)
        {
            static PerCharBests* s_ptrs[8];
            if (doSet)
            {
                s_ptrs[idx] = setVal;
            }
            return s_ptrs[idx];
        }
        static PerCharBests* lookup(u32 id)
        {
            return (id >= 1u && id <= 8u) ? slotImpl(id - 1u, NULL, false) : NULL;
        }
        static u32 bindClean(PerCharBests* p)
        {
            static u32 s_next = 0;
            if (p == NULL)
            {
                return 0u;
            }
            for (u32 i = 0; i < 8u; i++)
            {
                if (slotImpl(i, NULL, false) == p)
                {
                    return i + 1u;
                }
            }
            u32 idx = s_next++ & 7u;
            slotImpl(idx, p, true);
            return idx + 1u;
        }
        static int& hostHumanGmKind()
        {
            static int s_kind = 0; // Mario default on host tests
            return s_kind;
        }
    };
#endif

    // Out-of-line implementations in src/shared/per_char_bests.cpp so callers
    // across menu, main, and extra do not duplicate helper bodies.
    int canonicalBestFighter(int gmKind);
    int cssIconToGmKind(int cssIcon);
    u32 perCharChecksum(const PerCharBests* t);
    void initPerCharBests(PerCharBests& t);
    PerCharBests* perCharBestsOf(const Session* s);
    void setPerCharBests(Session& s, PerCharBests* t);
    int liveHumanGmKind();
#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA)
    int liveTransformGmKind(int ftKind);
#endif
    u16 getOverallBest(const Session* s, int slot);
    u16 recordPerCharBest(Session* s, int slot, int gmKind, u16 candidate);
    void resetAllBests(Session* s);

    // Tiny inline helper so extra module never needs an extra export from main.
    inline u16 getPerCharBest(const Session* s, int slot, int gmKind)
    {
        if (s == NULL || slot < 0 || slot >= kBestSlots)
        {
            return 0u;
        }
        int fi = canonicalBestFighter(gmKind);
        const PerCharBests* t = perCharBestsOf(s);
        return (t != NULL && fi >= 0) ? t->val[slot][fi] : 0u;
    }

    // Maps an extra::ScenarioId (1..10) to its best-streak slot, or -1 (Shield Pressure).
    static inline int scenarioBestSlot(u8 scenarioPreset, u8 role = 0u)
    {
        if (scenarioPreset == 2u && role != 0u)
        {
            return static_cast<int>(kBestSlotTechchaseDefense);
        }
        if (scenarioPreset == 3u && role != 0u)
        {
            return static_cast<int>(kBestSlotRecovery);
        }
        static const s8 kMap[11] = {
            -1,
            kBestSlotMaxCombo,    // 1: Combo Lab
            kBestSlotTechchase,   // 2: Techchase
            kBestSlotEdgeguard,   // 3: Edgeguard (Offense)
            -1,                   // 4: Shield Pressure / OoS (hidden)
            kBestSlotShieldDrop,  // 5: Shield Drop
            kBestSlotLedgetech,   // 6: Ledgetech
            kBestSlotSlideOff,    // 7: Slide-Off
            kBestSlotGrabDefense, // 8: Grab Defense / Throw DI
            kBestSlotMultiHitSdi, // 9: SDI Training
            kDrillCrouchCancel        // 10: CC / ASDI-Down (preserves legacy slot 14 PBs)
        };
        return scenarioPreset < 11u ? static_cast<int>(kMap[scenarioPreset]) : -1;
    }

    struct CssPillMode {
        bool visible;
        const char* label;
        int slot;
    };

    CssPillMode cssPillModeFor(u8 drill, u8 pendingScenario);
}
}
