// Drill swap guard. Refuses mid-match Code Menu character changes while a
// Skill Drill is active (restoring character +0 and m_colorFileNo +5 before
// stLoaderPlayer::processBegin state 3 removes the fighter entity, while
// leaving m_colorNo +6 and dark/fake overrides untouched).
//
// Extra lives permanently in MEM2 (PokemonResource or AssistFigureResource),
// so all four OverlayFighter1..4 fighter heap sets stay free for 4-player
// Training and Code Menu swaps outside active drills.
#include "stub/set_guard.h"

#include <sr/sr_common.h>
#include <types.h>

#include "shared/drill_session.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "stub/dispatch.h"
#include "stub/hook_entry.h"
#include "stub/loader.h"
#include "stub/module_hook.h"

namespace tm {
namespace stub {
    // Entry of state 3 of stLoaderPlayer::processBegin (sora_melee
    // 0x80946348): runs before any read of playerInitData[0] (0x80946358,
    // 0x809463C4) or colorNo (0x809463EC), because sy_core's inline stub
    // executes the replaced word before calling the hook. r30 is the loader,
    // r31 the player entry.
    static const u32 kDrillSiteWords[] = {
        0x889F0001, // lbz r4,1(r31)
        0x28040003, // cmplwi r4,3
        0x4182006C  // beq- +0x6c (0x809463bc)
    };
    // sora_melee is module 27; its .text started at 0x8070AA14 in every boot
    // logged so far (the site is given relative to it).
    static const hook::ModuleSite kDrillSite = {
        "drill swap guard", 27, addrs::hooks::kDrillSwapGuard - addrs::rel::kSoraMeleeText, kDrillSiteWords, 3};

    enum {
        kGameGlobal = addrs::dol::kGameGlobalPtr, // +8 modeMelee
        kPlayers = 0x98,          // modeMelee + 0x98: four playerInitData entries
        kPlayerSize = 0x5C,
        kPlayerColorFile = 5,
        kPlayerFlags = 29,
        kAbsent = 3,
        kLoaderCharacter = 0x5A, // the character the loader last created
        kLoaderCostume = 0x5B    // the costume byte the loader last created
    };

    static u8* playerEntries()
    {
        const u8* global = *reinterpret_cast<const u8* const*>(kGameGlobal);
        if (!game::isRam(global))
        {
            return NULL;
        }
        u8* mode = reinterpret_cast<u8*>(game::wordAt(global, 8));
        return game::isRam(mode) ? mode + kPlayers : NULL;
    }

    static s32 playerIndex(const u8* player, u8* entries)
    {
        if (entries == NULL || player < entries)
        {
            return -1;
        }
        u32 offset = static_cast<u32>(player - entries);
        return offset < 4 * kPlayerSize && offset % kPlayerSize == 0 ? static_cast<s32>(offset / kPlayerSize) : -1;
    }

    extern "C" void tmDrillGuardBody(const u8* loader, u8* player)
    {
#ifndef __MWERKS__
        if (!game::trainingGameMode())
        {
            return;
        }
#endif
        if (loader::extraHeap() < 0 || !game::isRam(loader) || !game::isRam(player) || player[1] == kAbsent)
        {
            return;
        }
        const drills::Session* s = drills::sessionIn(dispatch::table().services.settings());
        if (s == NULL || s->drill == drills::kDrillNone || s->drillRan == 0)
        {
            return;
        }
        u8 current = loader[kLoaderCharacter];
        u8 wanted = player[0];
        if (wanted == current)
        {
            return;
        }
        u8* entries = playerEntries();
#ifdef __MWERKS__
        // modeMelee+0x8 top 6 bits == 0xD (Training); avoids pulling trainingGameMode() into stub.
        if (entries == NULL || ((entries - kPlayers)[8] >> 2) != 0xD)
        {
            return;
        }
#endif
        s32 self = playerIndex(player, entries);
        if (self >= 0 && self < 4 && (s->swapAllowMask & static_cast<u8>(1u << self)) != 0u)
        {
            return;
        }
        player[0] = current;
        // P+'s Code Menu also zeroes m_colorFileNo (+5) and m_colorNo (+6) on
        // a character change. State 3 (0x809463E8..0x80946428) only compares
        // m_colorFileNo (+5) against loader+0x5B (unless the dark/fake bits
        // player[29] & 0x18 override it at 0x809463E8..0x80946408), so put
        // back only +5 and leave m_colorNo (+6) untouched (m_colorFileNo and
        // m_colorNo differ on non-default costumes).
        if ((player[kPlayerFlags] & 0x18) == 0)
        {
            player[kPlayerColorFile] = loader[kLoaderCostume] & 0x7F;
        }
        TM_STUB_LOG("fighter sets: player %d's change to character %u refused: drill %u active; keeps character %u\n",
                    self + 1, wanted, s->drill, current);
    }

#ifndef TM_HOST_TEST
    // Entered from sy_core's stub, which saved r3-r31 with stmw r3,0xC(r1)
    // (inline_stub checks that word): the site's r30 and r31 are at
    // 0xC + 27 * 4 and 0xC + 28 * 4.
    static asm void drillGuardEntry()
    {
        nofralloc
        lwz r3, 0x78(r1)
        lwz r4, 0x7C(r1)
        lis r12, tmDrillGuardBody@h
        ori r12, r12, tmDrillGuardBody@l
        b tmPreservingCall
    }

    bool installSetGuard(CoreApi* api)
    {
        return hook::installInlineOnModuleLoad(api, kDrillSite, drillGuardEntry);
    }
#endif
}
}
