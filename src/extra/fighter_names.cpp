#include "extra/fighter_swap.h"

#include <ft/ft_entry.h>
#include <gm/gm_global.h>

#include "extra/fighter_swap_core.h"
#include "extra/menu_descriptions.h"
#include "main/game/fighters.h"
#include "shared/game/mem.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kPlayerSize = 0x5C,
            kPlayerKind = 0x00
        };

        static const u8 kGmKinds[kFighterSwapCount] = {
            0x0C, 0x0A, 0x1E, 0x23, 0x1C, 0x01, 0x15, 0x07, 0x16, 0x2C, 0x10, 0x25, 0x22, 0x27, 0x06,
            0x35, 0x02, 0x24, 0x1B, 0x09, 0x00, 0x13, 0x18, 0x33, 0x14, 0x0B, 0x1A, 0x0D, 0x08, 0x19,
            0x26, 0x32, 0x03, 0x0F, 0x2A, 0x2B, 0x11, 0x20, 0x28, 0x17, 0x2D, 0x29, 0x05, 0x0E, 0x04
        };

        u8* modePlayers()
        {
            if (!game::isRam(g_GameGlobal) || !game::isRam(g_GameGlobal->m_modeMelee))
            {
                return NULL;
            }
            return reinterpret_cast<u8*>(g_GameGlobal->m_modeMelee->m_playersInitData);
        }
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    const char* fighterNameForKind(u8 gmKind)
    {
        for (int i = 0; i < kFighterSwapCount; i++)
        {
            if (kGmKinds[i] == gmKind)
            {
#ifdef TM_MODULE_EXTRA
                return extraString(kExtraStrRosterNames, static_cast<u8>(i));
#else
                const FighterSwapEntry* r = fighterSwapAt(i);
                return (r != NULL && r->name != NULL) ? r->name : "Fighter";
#endif
            }
        }
        return "Fighter";
    }

    const char* fighterNameForPlayer(int playerNo)
    {
        if (playerNo < 0 || playerNo >= game::kMaxFighters)
        {
            return "Fighter";
        }
        game::FighterRef ref;
        if (game::findFighterByPlayer(playerNo, ref))
        {
            int fk = game::fighterKind(ref.entryId, false);
            switch (fk)
            {
                case Fighter_Samus: return fighterNameForKind(0x03);
                case Fighter_SZeroSuit: return fighterNameForKind(0x04);
                case Fighter_Zelda: return fighterNameForKind(0x0E);
                case Fighter_Sheik: return fighterNameForKind(0x0F);
                case Fighter_GigaBowser: return fighterNameForKind(0x2C);
                case Fighter_WarioMan: return fighterNameForKind(0x2D);
                default: break;
            }
        }
        u8* players = modePlayers();
        return players != NULL ? fighterNameForKind(players[playerNo * kPlayerSize + kPlayerKind]) : "Fighter";
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif
}
}
