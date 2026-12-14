#include "shared/per_char_bests.h"

#if !defined(TM_MODULE_STUB)

#ifdef __MWERKS__
#include <gm/gm_global.h>
#include "shared/game/mem.h"
#if defined(TM_MODULE_EXTRA)
#include <ft/ft_entry.h>
#include "main/game/fighters.h"
#endif
#endif

namespace tm {
namespace drills {
    int canonicalBestFighter(int gmKind)
    {
        if (gmKind == 0x12) // Nana -> Ice Climbers
        {
            return 0x10;
        }
        if (gmKind < 0 || gmKind >= kPerCharBestFighters)
        {
            return -1;
        }
        return gmKind;
    }

    // Verified against src/extra/fighter_swap_core.h and src/menu/names.cpp.
#if defined(TM_MODULE_MENU) || !defined(__MWERKS__)
    int cssIconToGmKind(int cssIcon)
    {
        if (cssIcon >= 0x00 && cssIcon <= 0x10)
        {
            return cssIcon; // Mario..Ice Climbers
        }
        if (cssIcon >= 0x11 && cssIcon <= 0x1A)
        {
            return cssIcon + 2; // Marth (0x11->0x13)..Diddy Kong (0x1A->0x1C)
        }
        if (cssIcon >= 0x1F && cssIcon <= 0x27)
        {
            return cssIcon + 4; // Dedede (0x1F->0x23)..Sonic (0x27->0x2B)
        }
        static const s8 kTail[7] = {
            0x1E, // 0x2A Charizard
            0x20, // 0x2B Squirtle
            0x22, // 0x2C Ivysaur
            0x32, // 0x2D Roy
            0x33, // 0x2E Mewtwo
            -1,   // 0x2F unused
            0x35  // 0x30 Knuckles
        };
        if (cssIcon >= 0x2A && cssIcon <= 0x30)
        {
            return static_cast<int>(kTail[cssIcon - 0x2A]);
        }
        return -1; // Empty (0x28), Random (0x29), or unknown
    }

    u32 perCharChecksum(const PerCharBests* t)
    {
        u32 h = 2166136261u;
        const u8* p = t != NULL ? reinterpret_cast<const u8*>(t->val) : NULL;
        for (u32 i = 0; i < kPerCharBestPayloadBytes; i++)
        {
            h ^= (p != NULL ? static_cast<u32>(p[i]) : 0u);
            h *= 16777619u;
        }
        return h;
    }

    void initPerCharBests(PerCharBests& t)
    {
        memset(&t, 0, sizeof(t));
        t.magic = kPerCharBestMagic;
        t.version = kPerCharBestVersion;
        t.slotCount = kBestSlots;
        t.fighterCount = kPerCharBestFighters;
    }

    void setPerCharBests(Session& s, PerCharBests* t)
    {
#ifdef __MWERKS__
        s.perCharPtr = reinterpret_cast<u32>(t);
#else
        s.perCharPtr = HostPerCharRegistry::bindClean(t);
#endif
    }

    u16 getOverallBest(const Session* s, int slot)
    {
        if (s == NULL || slot < 0 || slot >= kBestSlots)
        {
            return 0u;
        }
        u16 best = s->best[slot];
        const PerCharBests* t = perCharBestsOf(s);
        if (t != NULL)
        {
            for (int f = 0; f < kPerCharBestFighters; f++)
            {
                if (t->val[slot][f] > best)
                {
                    best = t->val[slot][f];
                }
            }
        }
        return best;
    }

    CssPillMode cssPillModeFor(u8 drill, u8 pendingScenario)
    {
        CssPillMode out = {false, "", -1};
        if (drill != kDrillNone && drill < kDrillIdCount)
        {
            out.visible = true;
            out.slot = drillBestSlot(drill);
            out.label = (drill == kDrillBreakTargets) ? "Personal Best" : "Best Streak";
            return out;
        }
        if (pendingScenario != 0u)
        {
            int slot = scenarioBestSlot(pendingScenario);
            if (slot < 0)
            {
                return out; // Shield Pressure / OoS: hide silver pill cleanly
            }
            out.visible = true;
            out.slot = slot;
            out.label = (slot == kBestSlotMaxCombo) ? "Max Combos" : "Best Streak";
            return out;
        }
        out.visible = true;
        out.label = "Max Combos";
        out.slot = kBestSlotMaxCombo;
        return out;
    }
#endif // TM_MODULE_MENU || !__MWERKS__

    PerCharBests* perCharBestsOf(const Session* s)
    {
        if (s == NULL || s->perCharPtr == 0u)
        {
            return NULL;
        }
#ifdef __MWERKS__
        PerCharBests* t = reinterpret_cast<PerCharBests*>(s->perCharPtr);
        if (!game::isRam(t) || t->magic != kPerCharBestMagic || t->version != kPerCharBestVersion)
        {
            return NULL;
        }
        return t;
#else
        PerCharBests* t = HostPerCharRegistry::lookup(s->perCharPtr);
        if (t == NULL || t->magic != kPerCharBestMagic || t->version != kPerCharBestVersion)
        {
            return NULL;
        }
        return t;
#endif
    }

#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA)
    int liveTransformGmKind(int fk)
    {
        switch (fk)
        {
            case Fighter_Samus: return 0x03;
            case Fighter_SZeroSuit: return 0x04;
            case Fighter_Zelda: return 0x0E;
            case Fighter_Sheik: return 0x0F;
            case Fighter_GigaBowser: return 0x2C;
            case Fighter_WarioMan: return 0x2D;
            default: return -1;
        }
    }
#endif

#if defined(TM_MODULE_EXTRA) || !defined(__MWERKS__)
    int liveHumanGmKind()
    {
#ifdef __MWERKS__
        game::FighterRef hmn;
        if (game::findFighter(false, hmn))
        {
            int gm = liveTransformGmKind(game::fighterKind(hmn.entryId, false));
            if (gm >= 0)
            {
                return gm;
            }
        }
        GameGlobal* g = g_GameGlobal;
        if (!game::isRam(g) || !game::isRam(g->m_modeMelee))
        {
            return -1;
        }
        const u8* players = reinterpret_cast<const u8*>(g->m_modeMelee) + 0x98;
        for (int p = 0; p < 4; p++)
        {
            const u8* slot = players + p * 0x5C;
            if (slot[1] == 0u) // human player
            {
                return canonicalBestFighter(static_cast<int>(slot[0]));
            }
        }
        return canonicalBestFighter(static_cast<int>(players[0]));
#else
        return canonicalBestFighter(HostPerCharRegistry::hostHumanGmKind());
#endif
    }

    u16 recordPerCharBest(Session* s, int slot, int gmKind, u16 candidate)
    {
        if (s == NULL || slot < 0 || slot >= kBestSlots)
        {
            return candidate;
        }
        if (candidate > 0u)
        {
            s->best[slot] = betterBest(slot, s->best[slot], candidate);
        }
        int fi = canonicalBestFighter(gmKind);
        PerCharBests* t = perCharBestsOf(s);
        if (t != NULL && fi >= 0)
        {
            if (candidate > 0u)
            {
                t->val[slot][fi] = betterBest(slot, t->val[slot][fi], candidate);
            }
            return t->val[slot][fi];
        }
        return s->best[slot];
    }
#endif // TM_MODULE_EXTRA || !__MWERKS__

    void resetAllBests(Session* s)
    {
        if (s == NULL)
        {
            return;
        }
        memset(s->best, 0, sizeof(s->best));
        PerCharBests* t = perCharBestsOf(s);
        if (t != NULL)
        {
            memset(t->val, 0, sizeof(t->val));
        }
        s->resetBestsPending = 1u;
    }
}
}

#endif // !TM_MODULE_STUB
