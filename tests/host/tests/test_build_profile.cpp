#include "shared/game/build_profile.h"
#include "shared/game/code_probe.h"
#include "shared/pplus_addrs.h"

#include "host/mem.h"
#include "host/test.h"

#include <cstring>

using namespace tm;

namespace {
    u32 makeBranch(u32 from, u32 to)
    {
        return 0x48000000u | ((to - from) & 0x03FFFFFCu);
    }

    void installC2(u32 site, u32 body, const u32* words, u32 count)
    {
        host::mem::setWord(site, makeBranch(site, body));
        for (u32 i = 0u; i < count; i++)
        {
            host::mem::setWord(body + i * 4u, words[i]);
        }
    }

    // Registers an OSModuleInfo node in the 0x800030C8 linked list with section 1 (.text) at `textAddr`.
    void pushModuleNode(u32 nodeAddr, u32 secTableAddr, u32 modId, u32 textAddr, u32 nextNode)
    {
        host::mem::setWord(nodeAddr + 0x00u, modId);
        host::mem::setWord(nodeAddr + 0x04u, nextNode);
        host::mem::setWord(nodeAddr + 0x0Cu, 4u); // numSections
        host::mem::setWord(nodeAddr + 0x10u, secTableAddr);
        // Section 0 (empty), Section 1 (.text at +0x08).
        host::mem::setWord(secTableAddr + 0x00u, 0u);
        host::mem::setWord(secTableAddr + 0x04u, 0u);
        host::mem::setWord(secTableAddr + 0x08u, textAddr | 1u); // bit 0 = exec flag
        host::mem::setWord(secTableAddr + 0x0Cu, 0x10000u);
    }

    void installFullPPlus(u32 sceneDelta, u32 selCharDelta, u32 meleeDelta)
    {
        host::mem::clear();
        if (sceneDelta != 0u || selCharDelta != 0u || meleeDelta != 0u)
        {
            u32 n1 = 0x80601000u;
            u32 n2 = 0x80601040u;
            u32 n3 = 0x80601080u;
            pushModuleNode(n1, 0x80601100u, addrs::rel::kModSoraScene,
                           addrs::rel::kSoraSceneText + sceneDelta, n2);
            pushModuleNode(n2, 0x80601140u, addrs::rel::kModSoraMenuSelChar,
                           addrs::rel::kSoraMenuSelCharText + selCharDelta, n3);
            pushModuleNode(n3, 0x80601180u, addrs::rel::kModSoraMelee,
                           addrs::rel::kSoraMeleeText + meleeDelta, 0u);
            host::mem::setWord(addrs::os::kModuleHead, n1);
        }

        static const u32 kMultiGct[4] = {0x9421FF10u, 0x90610008u, 0x9081000Cu, 0x90A10010u};
        static const u32 kCodeMenu[4] = {0x9421FF00u, 0x9001007Cu, 0x7C0902A6u, 0x90010080u};
        static const u32 kFpc[4] = {0x2C030001u, 0x408200E8u, 0x9421FF00u, 0x7C0802A6u};
        static const u32 kRsbe[4] = {0x38C00200u, 0x9421FF80u, 0xBC610008u, 0x3C60805Au};
        static const u32 kAisAlloc[5] = {0x2C1A2329u, 0x40A200A8u, 0x7D9E6378u, 0x3D80935Fu, 0x618C0000u};
        static const u32 kAisAcc[4] = {0x819E0060u, 0x818C0070u, 0x818C0020u, 0x818C000Cu};
        static const u32 kTriss[4] = {0x900104F8u, 0x3F608078u, 0x909B24D4u, 0x7CBB2B78u};
        static const u32 kHoldStart[4] = {0x3D608058u, 0x616B4080u, 0x818B0004u, 0x2C0C0002u};
        static const u32 kStock50cc[3] = {0x3C608054u, 0x8063EEC0u, 0x8063000Cu};
        static const u32 kAsl[5] = {0x907E0008u, 0x909E0014u, 0x901E0020u, 0x3D80800Bu, 0x618C9EA4u};
        static const u32 kMusic[4] = {0x3CA08000u, 0x60A52810u, 0x81450000u, 0x2C0A0005u};
        static const u32 kStageHook[4] = {0x807F0040u, 0xA063001Au, 0x2C03003Du, 0x41820014u};
        static const u32 kStageRg[4] = {0x3D808054u, 0x618CF000u, 0xA06C0014u, 0x70630004u};
        static const u32 kAttackHead[4] = {0x9421FFB0u, 0x7C0802A6u, 0x90010054u, 0x93E1004Cu};
        static const u32 kDummyBody[4] = {0x9421FFB0u, 0x7C0802A6u, 0x90010054u, 0x4E800020u};
        static const u32 kAltMarker[4] = {0x4800001Cu, 0x416C7452u, 0x00416C74u, 0x5A000000u};

        installC2(addrs::pplus::kMultiGctHook, 0x80570000u, kMultiGct, 4u);
        installC2(addrs::pplus::kCodeMenuHook, 0x80570040u, kCodeMenu, 4u);
        installC2(addrs::pplus::kFpcHook, 0x80570080u, kFpc, 4u);
        installC2(addrs::pplus::kRsbeHook, 0x805700C0u, kRsbe, 4u);
        installC2(addrs::pplus::kAisAllocHook, 0x80570100u, kAisAlloc, 5u);
        installC2(addrs::pplus::kAisAccessorHook + meleeDelta, 0x80570140u, kAisAcc, 4u);
        installC2(addrs::pplus::kTrissHook + meleeDelta, 0x80570180u, kTriss, 4u);
        host::mem::setWord(addrs::pplus::kTrissSkipBranch + meleeDelta, 0x48000008u);
        installC2(addrs::pplus::kHoldStartHook, 0x805701C0u, kHoldStart, 4u);
        installC2(addrs::pplus::kStock50ccHook, 0x80570200u, kStock50cc, 3u);
        installC2(addrs::pplus::kAslHelperHook, 0x80570240u, kAsl, 5u);
        installC2(addrs::pplus::kMusicSelectHook + sceneDelta, 0x80570280u, kMusic, 4u);
        installC2(addrs::pplus::kStageFilesHook + meleeDelta, 0x805702C0u, kStageHook, 4u);
        for (u32 i = 0u; i < 4u; i++)
        {
            host::mem::setWord(addrs::pplus::kStageFilesReadyGoPatch + meleeDelta + i * 4u, kStageRg[i]);
        }
        installC2(addrs::pplus::kAttackRenderDebug + meleeDelta, 0x80570300u, kAttackHead, 4u);
        installC2(addrs::pplus::kHitRenderDebug + meleeDelta, 0x80570340u, kDummyBody, 4u);
        installC2(addrs::pplus::kShieldColorHook + meleeDelta, 0x80570380u, kDummyBody, 4u);
        host::mem::setWord(addrs::pplus::kEcbPatch1, 0x480000ECu);
        host::mem::setWord(addrs::pplus::kEcbPatch2, 0x38A00000u);
        for (u32 i = 0u; i < 4u; i++)
        {
            host::mem::setWord(addrs::pplus::kFighterCostumeLoader + meleeDelta + i * 4u, kAltMarker[i]);
        }
    }
}

TEST(build_profile, vanilla_brawl_memory_reports_brawl_and_zero_pplus_caps)
{
    host::mem::clear();
    game::build_profile::BuildProfile bp;
    game::build_profile::probe(bp);
    CHECK_EQ(static_cast<u8>(game::build_profile::kBuildBrawl), bp.kind);
    CHECK_EQ(0u, bp.caps);
    CHECK_EQ(addrs::rel::kSoraSceneText, bp.soraSceneText);
    CHECK_EQ(addrs::rel::kSoraMenuSelCharText, bp.soraMenuSelCharText);
    CHECK_EQ(addrs::rel::kSoraMeleeText, bp.soraMeleeText);
    CHECK(std::strcmp("Brawl", game::build_profile::buildKindName(bp.kind)) == 0);
}

TEST(build_profile, standard_pplus_and_shifted_rels_resolve_all_capabilities)
{
    installFullPPlus(0u, 0u, 0u);
    game::build_profile::BuildProfile bp;
    game::build_profile::probe(bp);
    CHECK_EQ(static_cast<u8>(game::build_profile::kBuildPPlus3x), bp.kind);
    const u32 kAllExpected = game::build_profile::kCapFpcRsbe | game::build_profile::kCapAis
                             | game::build_profile::kCapTriss | game::build_profile::kCapHoldStart
                             | game::build_profile::kCapCodeMenu | game::build_profile::kCapMultiGct
                             | game::build_profile::kCapDebugDraw | game::build_profile::kCapEcbPatch
                             | game::build_profile::kCapAltCostumes | game::build_profile::kCap50cc
                             | game::build_profile::kCapAsl | game::build_profile::kCapMusicSelect
                             | game::build_profile::kCapStageFiles;
    CHECK_EQ(kAllExpected, bp.caps);
    CHECK_EQ(0x935F0000u, bp.laRegionAddr);
    CHECK_EQ(0x807824D4u, bp.trissAddr);
    CHECK_EQ(0x80584080u, bp.holdStartAddr);
    CHECK_EQ(0x8053EEC0u, bp.stock50ccAddr);
    CHECK_EQ(0x800B9EA2u, bp.aslButtonsAddr);
    CHECK_EQ(0x80002810u, bp.musicSelectAddr);

    // Shift all 3 REL modules simultaneously (custom build relocation).
    installFullPPlus(0x400u, 0x800u, 0x1000u);
    game::build_profile::BuildProfile shifted;
    game::build_profile::probe(shifted);
    CHECK_EQ(static_cast<u8>(game::build_profile::kBuildPPlus3x), shifted.kind);
    CHECK_EQ(kAllExpected, shifted.caps);
    CHECK_EQ(addrs::rel::kSoraSceneText + 0x400u, shifted.soraSceneText);
    CHECK_EQ(addrs::rel::kSoraMenuSelCharText + 0x800u, shifted.soraMenuSelCharText);
    CHECK_EQ(addrs::rel::kSoraMeleeText + 0x1000u, shifted.soraMeleeText);
}

TEST(build_profile, custom_pplus_and_pm_like_builds_degrade_per_capability)
{
    // Custom P+: strip Code Menu and 50CC while keeping FPC/RSBE + AIS.
    installFullPPlus(0u, 0u, 0u);
    host::mem::setWord(addrs::pplus::kCodeMenuHook, 0x60000000u);
    host::mem::setWord(addrs::pplus::kStock50ccHook, 0x60000000u);
    const game::build_profile::BuildProfile& custom = game::build_profile::refreshCurrent();
    CHECK_EQ(static_cast<u8>(game::build_profile::kBuildPPlusCustom), custom.kind);
    CHECK(game::build_profile::hasCap(game::build_profile::kCapSavestateCore));
    CHECK(!game::build_profile::hasCap(game::build_profile::kCapCodeMenu));
    CHECK(!game::build_profile::hasCap(game::build_profile::kCap50cc));

    // PM-like: keep FPC/RSBE + DebugDraw + AltCostumes, strip AIS.
    host::mem::setWord(addrs::pplus::kAisAllocHook, 0x60000000u);
    const game::build_profile::BuildProfile& pm = game::build_profile::refreshCurrent();
    CHECK_EQ(static_cast<u8>(game::build_profile::kBuildPM), pm.kind);
    CHECK(game::build_profile::hasCap(game::build_profile::kCapFpcRsbe));
    CHECK(game::build_profile::hasCap(game::build_profile::kCapDebugDraw));
    CHECK(!game::build_profile::hasCap(game::build_profile::kCapAis));
    CHECK(!game::build_profile::hasCap(game::build_profile::kCapSavestateCore));
    host::mem::clear();
}

TEST(build_profile, code_probe_edge_overflow_bounds_stay_ub_free)
{
    host::mem::clear();
    // Backward branch from 0x80000000 wraps below MEM1 -> rejected without signed overflow UB.
    host::mem::setWord(0x80000000u, 0x4BFFFFFCu); // b -4
    CHECK_EQ(0u, game::code_probe::followC2(0x80000000u));

    // lis r3, 0x8000; addi r3, r3, -1 -> wraps modulo 2^32 to 0x7FFFFFFF without signed overflow UB.
    u32 out = 0u;
    CHECK(game::code_probe::decodeLisLow16(0x3C608000u, 0x3863FFFFu, out));
    CHECK_EQ(0x7FFFFFFFu, out);
}
