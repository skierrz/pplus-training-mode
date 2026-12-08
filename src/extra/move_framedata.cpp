#include "extra/move_framedata.h"

#include <ft/fighter.h>
#include <ft/ft_common_data_accesser.h>
#include <so/so_module_accesser.h>
#include <so/so_value_accesser.h>
#include <string.h>
#ifdef __MWERKS__
#include <so/motion/so_motion_module_impl.h>
#endif

#include "extra/net_alloc.h"
#include "main/game/fighters.h"
#include "shared/game/mem.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kFtSubFlagsOff = 0x00u,
            kFtSubMainOff = 0x30u,
            kFtSubGfxOff = 0x34u,
            kMainAnimResOff = 0x3Cu
        };

        struct FtSubTable {
            const u32* subMain;
            const u32* subFlags;
            u16 count;
        };

        static bool wiiReadU32(const void*, u32 addr, u32& out)
        {
            const void* p = reinterpret_cast<const void*>(addr);
            if ((addr & 3u) != 0u || !game::isRam(p) || !game::isRam(reinterpret_cast<const void*>(addr + 3u)))
            {
                return false;
            }
            out = *reinterpret_cast<const u32*>(p);
            return true;
        }

        static bool readFtSubTable(int kind, int motionNumHint, FtSubTable& out)
        {
            out.subMain = NULL;
            out.subFlags = NULL;
            out.count = 0u;
            if (kind < 0 || kind >= 128)
            {
                return false;
            }
            const void* ftData = extraFtCommonData(kind);
            if (!game::isRam(ftData))
            {
                return false;
            }
            u32 subMainAddr = game::wordAt(ftData, kFtSubMainOff);
            u32 subGfxAddr = game::wordAt(ftData, kFtSubGfxOff);
            u32 subFlagsAddr = game::wordAt(ftData, kFtSubFlagsOff);
            if (!game::isRam(reinterpret_cast<const void*>(subMainAddr)) || (subMainAddr & 3u) != 0u)
            {
                return false;
            }
            u32 count = 0u;
            if (subGfxAddr > subMainAddr && (subGfxAddr - subMainAddr) <= kMoveMaxSubactions * 4u)
            {
                count = (subGfxAddr - subMainAddr) / 4u;
            }
            if (motionNumHint > 0)
            {
                u32 mh = static_cast<u32>(motionNumHint);
                if (count == 0u || mh < count)
                {
                    count = mh;
                }
            }
            if (count == 0u)
            {
                return false;
            }
            if (count > kMoveMaxSubactions)
            {
                count = kMoveMaxSubactions;
            }
            out.subMain = reinterpret_cast<const u32*>(subMainAddr);
            out.subFlags = (game::isRam(reinterpret_cast<const void*>(subFlagsAddr)) && (subFlagsAddr & 3u) == 0u)
                               ? reinterpret_cast<const u32*>(subFlagsAddr)
                               : NULL;
            out.count = static_cast<u16>(count);
            return true;
        }

        static const char* nameAt(const FtSubTable& tbl, u16 subId)
        {
            if (tbl.subFlags == NULL || subId >= tbl.count)
            {
                return NULL;
            }
            const u32* entry = tbl.subFlags + static_cast<u32>(subId) * 2u;
            if (!game::isRam(entry) || !game::isRam(entry + 1))
            {
                return NULL;
            }
            const char* name = reinterpret_cast<const char*>(entry[1]);
            return game::isRam(name) ? name : NULL;
        }

        static u16 readSubAnimLength(const soModuleEnumeration* m, u16 subId)
        {
#ifdef __MWERKS__
            if (m == NULL || !game::isRam(m->m_motionModule))
            {
                return 0u;
            }
            soMotionModule* mot = m->m_motionModule;
            const soMotionModuleImpl* impl = static_cast<const soMotionModuleImpl*>(mot);
            if (impl->m_kind == static_cast<int>(subId))
            {
                const nw4r::g3d::AnmObjChrRes* res =
                    reinterpret_cast<const nw4r::g3d::AnmObjChrRes*>(game::wordAt(impl, kMainAnimResOff));
                if (game::isRam(res))
                {
                    const nw4r::g3d::ResAnmChrData* data = res->m_anmChrFile.ptr();
                    if (game::isRam(data) && data->m_animLength > 0u)
                    {
                        return data->m_animLength > 1u ? static_cast<u16>(data->m_animLength - 1u) : 1u;
                    }
                }
            }
            if (mot->isAnimResFile(static_cast<int>(subId)))
            {
                float endF = mot->getEndFrame(static_cast<int>(subId));
                if (endF > 0.0f && endF < 1000.0f)
                {
                    s32 len = f2i(endF + 0.5f);
                    return len > 0 ? static_cast<u16>(len) : 0u;
                }
            }
#else
            (void)m;
            (void)subId;
#endif
            return 0u;
        }

        static int aerialIndex(const FtSubTable& tbl, u16 subId, u16& outLandingSub)
        {
            outLandingSub = kMoveSubactionInvalid;
            if (subId >= kMoveSubAttackAirN && subId <= kMoveSubAttackAirLw)
            {
                u16 paired = static_cast<u16>(subId + kMoveSubLandingAirOffset);
                if (paired < tbl.count)
                {
                    outLandingSub = paired;
                }
                return static_cast<int>(subId - kMoveSubAttackAirN);
            }
            const char* nm = nameAt(tbl, subId);
            if (nm == NULL || strncmp(nm, "AttackAir", 9) != 0)
            {
                return -1;
            }
            const char* suffix = nm + 9;
            for (u16 i = 0u; i < tbl.count; i++)
            {
                const char* cand = nameAt(tbl, i);
                if (cand != NULL && strncmp(cand, "LandingAir", 10) == 0 && game::sameString(cand + 10, suffix))
                {
                    outLandingSub = i;
                    break;
                }
            }
            static const char kAirSuf[] = "N\0F\0B\0Hi\0Lw";
            const char* sp = kAirSuf;
            for (int k = 0; k < 5; k++)
            {
                if (game::sameString(suffix, sp))
                {
                    return k;
                }
                while (*sp++ != '\0') {}
            }
            return -1;
        }
    }

    u16 moveSubactionCount(int kind, int motionNumHint)
    {
        FtSubTable tbl;
        return readFtSubTable(kind, motionNumHint, tbl) ? tbl.count : 0u;
    }

    const char* moveSubactionName(int kind, u16 subId)
    {
        FtSubTable tbl;
        return readFtSubTable(kind, 0, tbl) ? nameAt(tbl, subId) : NULL;
    }

    u16 movePairedLandingSubaction(int kind, u16 subId)
    {
        FtSubTable tbl;
        if (!readFtSubTable(kind, 0, tbl) || subId >= tbl.count)
        {
            return kMoveSubactionInvalid;
        }
        u16 landingSub = kMoveSubactionInvalid;
        aerialIndex(tbl, subId, landingSub);
        return landingSub;
    }

    bool moveBuildProfile(Fighter* fighter, int kind, u16 subId, MoveProfile& out)
    {
        memset(&out, 0, sizeof(out));
        const soModuleEnumeration* m = fighter != NULL ? game::fighterModules(fighter) : NULL;
        int motionHint = 0;
#ifdef __MWERKS__
        if (m != NULL && game::isRam(m->m_motionModule))
        {
            motionHint = m->m_motionModule->getNum();
        }
#endif
        FtSubTable tbl;
        if (!readFtSubTable(kind, motionHint, tbl) || subId >= tbl.count)
        {
            return false;
        }
        u32 mainScript = 0u;
        if (!wiiReadU32(NULL, reinterpret_cast<u32>(tbl.subMain + subId), mainScript)
            || !moveDecodeSubaction(wiiReadU32, NULL, mainScript, readSubAnimLength(m, subId), out, subId))
        {
            return false;
        }

        u16 landingSub = kMoveSubactionInvalid;
        int airIdx = aerialIndex(tbl, subId, landingSub);
        if (airIdx >= 0 || landingSub != kMoveSubactionInvalid)
        {
            u16 paramLag = 0u;
            if (airIdx >= 0 && airIdx < 5 && fighter != NULL && game::isRam(fighter)
                && game::isRam(fighter->m_moduleAccesser))
            {
                float pf = extraConstFloat(fighter->m_moduleAccesser, kMoveParamLandingAirN + static_cast<u32>(airIdx));
                if (pf > 0.0f && pf < 200.0f)
                {
                    paramLag = static_cast<u16>(f2i(pf + 0.5f));
                }
            }
            u32 landScript = 0u;
            if (landingSub < tbl.count)
            {
                wiiReadU32(NULL, reinterpret_cast<u32>(tbl.subMain + landingSub), landScript);
            }
            u16 landAnimLen = (landingSub < tbl.count) ? readSubAnimLength(m, landingSub) : 0u;
            if (landAnimLen > 0u || paramLag > 0u)
            {
                moveComputeLandingLag(out, wiiReadU32, NULL, landScript, landAnimLen, paramLag);
            }
        }
        return true;
    }

    bool moveBuildProfileForPlayer(int playerNo, u16 subId, MoveProfile& out)
    {
        memset(&out, 0, sizeof(out));
        game::FighterRef ref;
        if (!game::findFighterByPlayer(playerNo, ref) || !game::isRam(ref.fighter))
        {
            return false;
        }
        int kind = game::fighterKind(ref.entryId, false);
        if (kind < 0)
        {
            return false;
        }
        if (subId == kMoveSubactionInvalid)
        {
#ifdef __MWERKS__
            const soModuleEnumeration* m = game::fighterModules(ref.fighter);
            if (m != NULL && game::isRam(m->m_motionModule))
            {
                int k = static_cast<const soMotionModuleImpl*>(m->m_motionModule)->m_kind;
                if (k >= 0 && k < static_cast<int>(kMoveMaxSubactions))
                {
                    subId = static_cast<u16>(k);
                }
            }
#endif
            if (subId == kMoveSubactionInvalid)
            {
                return false;
            }
        }
        return moveBuildProfile(ref.fighter, kind, subId, out);
    }
}
}
