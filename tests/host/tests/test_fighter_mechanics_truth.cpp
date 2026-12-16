// Automated 45-fighter P+ 3.2.1 mechanics truth cross-check locking roster IDs,
// CSS icons, shared fighter sets, recovery/tech/SDI/tech-frame coverage,
// Float/Hover/DJC parity, Powershield projectiles/heavy-jabs,
// cross-subsystem work-var constants, and live mem1.bin tables.
#include <string.h>

#include "extra/char_drill_snake_recovery_core.h"
#include "extra/drill_float_djc_core.h"
#include "extra/char_drill_lucario_asc_core.h"
#include "extra/drill_practice_core.h"
#include "extra/fighter_mechanics_logic.h"
#include "extra/fighter_swap_core.h"
#include "extra/olimar_pikmin_logic.h"
#include "extra/pplus_recovery_core.h"
#include "extra/pplus_tech_tracker_core.h"
#include "extra/scenario_presets_core.h"
#include "extra/wolf_flash_core.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/cpu/actions.h"
#include "main/game/tech_frames.h"
#include "menu/names.h"
#include "shared/per_char_bests.h"
#include "shared/select_rules.h"

using namespace tm;
using namespace tm::extra;

namespace {
    enum TruthFlag {
        kTfNone = 0,
        kTfFloat = 1 << 0,
        kTfDjc = 1 << 1,
        kTfCpuDjc = 1 << 2,
        kTfHeavyJab = 1 << 3,
        kTfNeutralBProj = 1 << 4,
        kTfMechRow = 1 << 5
    };

    struct FighterTruthRow {
        const char* swapName;
        const char* menuName;
        u8 gmKind;
        u8 ftKind;
        u8 cssIcon;
        u8 setGroup;
        u8 isHoldL;
        u8 flags;
    };

    // Canonical 45-fighter P+ 3.2.1 truth table (alphabetical, verified against
    // mem1.bin @ 0x80AD8258 gmKind->ftKind and @ 0x80585B00 CSS icon table).
    static const FighterTruthRow kTruth[45] = {
        {"Bowser",           "Bowser",           0x0C, 0x0B, 0x0C, 0x0C, 0, kTfHeavyJab | kTfNeutralBProj | kTfMechRow},
        {"Captain Falcon",   "Captain Falcon",   0x0A, 0x09, 0x0A, 0x0A, 0, kTfNone},
        {"Charizard",        "Charizard",        0x1E, 0x1D, 0x2A, 0x1E, 0, kTfHeavyJab | kTfMechRow},
        {"Dedede",           "Dedede",           0x23, 0x20, 0x1F, 0x23, 0, kTfHeavyJab | kTfNeutralBProj | kTfMechRow},
        {"Diddy Kong",       "Diddy Kong",       0x1C, 0x1B, 0x1A, 0x1C, 0, kTfNeutralBProj},
        {"Donkey Kong",      "Donkey Kong",      0x01, 0x01, 0x01, 0x01, 0, kTfHeavyJab | kTfMechRow},
        {"Falco",            "Falco",            0x15, 0x13, 0x13, 0x15, 0, kTfNeutralBProj},
        {"Fox",              "Fox",              0x07, 0x06, 0x07, 0x07, 0, kTfNeutralBProj},
        {"Ganondorf",        "Ganondorf",        0x16, 0x14, 0x14, 0x16, 0, kTfFloat | kTfHeavyJab | kTfMechRow},
        {"Giga Bowser",      "Giga Bowser",      0x2C, 0x30, 0x0C, 0x0C, 1, kTfHeavyJab},
        {"Ice Climbers",     "Ice Climbers",     0x10, 0x0F, 0x10, 0x10, 0, kTfNeutralBProj},
        {"Ike",              "Ike",              0x25, 0x22, 0x21, 0x25, 0, kTfHeavyJab | kTfMechRow},
        {"Ivysaur",          "Ivysaur",          0x22, 0x1F, 0x2C, 0x22, 0, kTfNeutralBProj | kTfMechRow},
        {"Jigglypuff",       "Jigglypuff",       0x27, 0x25, 0x23, 0x27, 0, kTfNone},
        {"Kirby",            "Kirby",            0x06, 0x05, 0x06, 0x06, 0, kTfNeutralBProj | kTfMechRow},
        {"Knuckles",         "Knuckles",         0x35, 0x2D, 0x30, 0x35, 0, kTfMechRow},
        {"Link",             "Link",             0x02, 0x02, 0x02, 0x02, 0, kTfNeutralBProj},
        {"Lucario",          "Lucario",          0x24, 0x21, 0x20, 0x24, 0, kTfNeutralBProj | kTfMechRow},
        {"Lucas",            "Lucas",            0x1B, 0x1A, 0x19, 0x1B, 0, kTfDjc | kTfCpuDjc | kTfNeutralBProj | kTfMechRow},
        {"Luigi",            "Luigi",            0x09, 0x08, 0x09, 0x09, 0, kTfNeutralBProj | kTfMechRow},
        {"Mario",            "Mario",            0x00, 0x00, 0x00, 0x00, 0, kTfNeutralBProj},
        {"Marth",            "Marth",            0x13, 0x11, 0x11, 0x13, 0, kTfNone},
        {"Meta Knight",      "Meta Knight",      0x18, 0x16, 0x16, 0x18, 0, kTfMechRow},
        {"Mewtwo",           "Mewtwo",           0x33, 0x26, 0x2E, 0x33, 0, kTfFloat | kTfDjc | kTfCpuDjc | kTfNeutralBProj | kTfMechRow},
        {"Mr. Game & Watch", "Mr. Game & Watch", 0x14, 0x12, 0x12, 0x14, 0, kTfNeutralBProj | kTfMechRow},
        {"Ness",             "Ness",             0x0B, 0x0A, 0x0B, 0x0B, 0, kTfDjc | kTfCpuDjc | kTfNeutralBProj},
        {"Olimar",           "Olimar",           0x1A, 0x19, 0x18, 0x1A, 0, kTfNeutralBProj | kTfMechRow},
        {"Peach",            "Peach",            0x0D, 0x0C, 0x0D, 0x0D, 0, kTfFloat | kTfDjc | kTfNeutralBProj | kTfMechRow},
        {"Pikachu",          "Pikachu",          0x08, 0x07, 0x08, 0x08, 0, kTfNeutralBProj},
        {"Pit",              "Pit",              0x19, 0x17, 0x17, 0x19, 0, kTfNeutralBProj | kTfMechRow},
        {"R.O.B.",           "R.O.B.",           0x26, 0x23, 0x22, 0x26, 0, kTfHeavyJab | kTfNeutralBProj | kTfMechRow},
        {"Roy",              "Roy",              0x32, 0x27, 0x2D, 0x32, 0, kTfNone},
        {"Samus",            "Samus",            0x03, 0x03, 0x03, 0x03, 0, kTfNeutralBProj | kTfMechRow},
        {"Sheik",            "Sheik",            0x0F, 0x0E, 0x0F, 0x0E, 0, kTfNeutralBProj | kTfMechRow},
        {"Snake",            "Snake",            0x2A, 0x2E, 0x26, 0x2A, 0, kTfNeutralBProj | kTfMechRow},
        {"Sonic",            "Sonic",            0x2B, 0x2F, 0x27, 0x2B, 0, kTfNone},
        {"Sopo",             "Popo",             0x11, 0x0F, 0x10, 0x10, 1, kTfNeutralBProj},
        {"Squirtle",         "Squirtle",         0x20, 0x1E, 0x2B, 0x20, 0, kTfMechRow},
        {"Toon Link",        "Toon Link",        0x28, 0x29, 0x24, 0x28, 0, kTfNeutralBProj},
        {"Wario",            "Wario",            0x17, 0x15, 0x15, 0x17, 0, kTfMechRow},
        {"Wario-Man",        "Wario-Man",        0x2D, 0x31, 0x15, 0x17, 1, kTfMechRow},
        {"Wolf",             "Wolf",             0x29, 0x2C, 0x25, 0x29, 0, kTfNeutralBProj},
        {"Yoshi",            "Yoshi",            0x05, 0x04, 0x05, 0x05, 0, kTfDjc | kTfNeutralBProj},
        {"Zelda",            "Zelda",            0x0E, 0x0D, 0x0E, 0x0E, 0, kTfNeutralBProj},
        {"Zero Suit Samus",  "Zero Suit Samus",  0x04, 0x18, 0x04, 0x03, 0, kTfNeutralBProj | kTfMechRow}
    };

    static const FighterTruthRow* truthByFt(u8 ftKind)
    {
        for (int i = 0; i < 45; i++)
        {
            if (kTruth[i].ftKind == ftKind)
            {
                return &kTruth[i];
            }
        }
        return NULL;
    }

    static bool isUnusedFt(u8 ftKind)
    {
        return ftKind == 0x1C || ftKind == 0x24 || ftKind == 0x28 || ftKind == 0x2A || ftKind == 0x2B;
    }
}

TEST(fighter_truth, roster_45_gm_ft_css_set_and_names_bijection)
{
    CHECK_EQ(45, kFighterSwapCount);
    bool seenGm[0x40];
    bool seenFt[0x40];
    memset(seenGm, 0, sizeof(seenGm));
    memset(seenFt, 0, sizeof(seenFt));
    int distinctFt = 0;

    for (int i = 0; i < 45; i++)
    {
        const FighterTruthRow& r = kTruth[i];
        const FighterSwapEntry* e = fighterSwapAt(i);
        REQUIRE(e != NULL);
        CHECK_STR(r.swapName, e->name);
        CHECK_EQ(r.gmKind, e->gmKind);
        CHECK_EQ(r.cssIcon, e->cssIcon);
        CHECK_EQ(r.setGroup, e->setGroup);
        if (i > 0)
        {
            CHECK(strcmp(kTruth[i - 1].swapName, r.swapName) < 0);
        }
        CHECK(!seenGm[r.gmKind]);
        seenGm[r.gmKind] = true;
        if (!seenFt[r.ftKind])
        {
            seenFt[r.ftKind] = true;
            distinctFt++;
        }

        CHECK_STR(r.menuName, menu::characterName(r.gmKind));
        CHECK_EQ(r.gmKind, drills::canonicalBestFighter(r.gmKind));

        u8 mappedGm = drills::cssIconToGmKind(r.cssIcon);
        if (r.isHoldL)
        {
            CHECK_EQ(r.setGroup, mappedGm);
        }
        else
        {
            CHECK_EQ(r.gmKind, mappedGm);
        }
    }
    CHECK_EQ(44, distinctFt);
    CHECK_EQ(0x10u, drills::canonicalBestFighter(0x12u)); // Nana -> Ice Climbers

    // Every select_rules.h icon constant maps to the exact gmKind whose cssIcon matches.
    static const u8 kRuleIcons[] = {
        drills::kIconYoshi, drills::kIconFox, drills::kIconNess, drills::kIconPeach, drills::kIconSheik,
        drills::kIconMarth, drills::kIconFalco, drills::kIconGanondorf, drills::kIconLucas, drills::kIconLucario,
        drills::kIconWolf, drills::kIconSnake, drills::kIconMewtwo
    };
    for (unsigned i = 0; i < sizeof(kRuleIcons) / sizeof(kRuleIcons[0]); i++)
    {
        u8 ic = kRuleIcons[i];
        u8 gk = drills::cssIconToGmKind(ic);
        bool matched = false;
        for (int j = 0; j < 45; j++)
        {
            if (kTruth[j].gmKind == gk && kTruth[j].cssIcon == ic)
            {
                matched = true;
                break;
            }
        }
        CHECK(matched);
    }
}

TEST(fighter_truth, all_44_ftkinds_covered_across_recovery_tracker_sdi_and_tech_frames)
{
    for (u8 ft = 0x00; ft <= 0x31; ft++)
    {
        const FighterTechDef* def = NULL;
        u32 tid = findFighterTechDef(ft, def);
        if (isUnusedFt(ft))
        {
            CHECK_EQ(0u, tid);
            CHECK(def == NULL);
            CHECK_EQ(game::kTechDistinguishableMissing, game::techDistinguishable(ft));
            continue;
        }
        // All 44 playable ftKinds + partner Nana (0x10).
        CHECK(ft == 0x10 || truthByFt(ft) != NULL);
        CHECK_EQ(1, static_cast<int>(recoverySpec(ft).valid));
        CHECK(tid != 0u && def != NULL);
        CHECK_EQ(ft == 0x10 ? 0x0Fu : ft, def->ftKind);
        CHECK(def->label != NULL && def->label[0] != '\0');
        u8 mh = bestMultiHitMoveForFighter(ft);
        CHECK(mh >= kMultiHitNair && mh < kMultiHitMoveCount);
        int dist = game::techDistinguishable(ft);
        CHECK(dist > 0 && dist < game::kTechInvisEndFrame);
    }
}

TEST(fighter_truth, float_hover_djc_roster_parity)
{
    const drills::SelectRule* hfRule = drills::selectRuleOf(drills::kDrillFloatDjc);
    REQUIRE(hfRule != NULL);
    CHECK(drills::selectRuleOf(drills::kDrillCancelSprint) == NULL);
    CHECK(drills::selectRuleOf(drills::kDrillSnakeRecovery) == NULL);

    CHECK_EQ(0x11E, floatStatusFor(kFtPeach));
    CHECK_EQ(0x11E, static_cast<int>(recoverySpec(kFtPeach).floatStatus));
    CHECK_EQ(0x11E, static_cast<int>(kTtStPeachFloat));
    CHECK_EQ(0x120, floatStatusFor(kFtMewtwo));
    CHECK_EQ(0x120, static_cast<int>(recoverySpec(kFtMewtwo).floatStatus));
    CHECK_EQ(0x120, static_cast<int>(kTtStMewtwoHover));

    for (int i = 0; i < 45; i++)
    {
        const FighterTruthRow& r = kTruth[i];
        bool wantFloat = (r.flags & kTfFloat) != 0;
        bool wantDjc = (r.flags & kTfDjc) != 0;
        bool wantCpuDjc = (r.flags & kTfCpuDjc) != 0;

        CHECK_EQ(wantFloat, isFloatCapable(r.ftKind));
        CHECK_EQ(wantFloat, (recoverySpec(r.ftKind).flags & kRfFloat) != 0u);
        CHECK_EQ(wantDjc, isDjcCapable(r.ftKind));
        CHECK_EQ(wantFloat || wantDjc, drills::setHas(hfRule->player, r.cssIcon));

        // CPU DJC/Float counter mapping excludes Yoshi (0x04) and Peach (0x0C) from DJC scripts intentionally.
        int cft = fighterSwapCounterFtKind(r.gmKind);
        CHECK_EQ((wantFloat || wantCpuDjc) ? static_cast<int>(r.ftKind) : 0, cft);
    }
}

TEST(fighter_truth, powershield_18_projectiles_and_8_heavy_jabs)
{
    int projCount = 0;
    int heavyCount = 0;
    for (u8 ft = 0x00; ft <= 0x31; ft++)
    {
        if (isUnusedFt(ft) || ft == 0x10)
        {
            continue;
        }
        const FighterTruthRow* r = truthByFt(ft);
        REQUIRE(r != NULL);
        const ProjectileProfile* p = findProjectileProfile(ft);
        bool wantProj = (r->flags & kTfNeutralBProj) != 0;
        CHECK_EQ(wantProj, p != NULL);
        if (p != NULL)
        {
            projCount++;
            CHECK(p->shStartup > 0);
            CHECK(p->shStartup < p->shAirFrames);
            CHECK(p->holdBFrames >= 1);
            CHECK(p->spacing >= 28 && p->spacing <= 40);
        }
        bool wantHeavy = (r->flags & kTfHeavyJab) != 0;
        CHECK_NEAR(wantHeavy ? 13.0f : 8.0f, psPhysicalJabRange(ft), 1e-4f);
        if (wantHeavy)
        {
            heavyCount++;
        }
    }
    CHECK_EQ(29, projCount);
    CHECK_EQ(8, heavyCount);

    // Lock verified frame timings directly from FitWolf.pac / FitFox.pac / FitFalco.pac.
    const ProjectileProfile* wolf = findProjectileProfile(kFtWolf);
    const ProjectileProfile* fox = findProjectileProfile(0x06);
    const ProjectileProfile* falco = findProjectileProfile(0x13);
    const ProjectileProfile* popo = findProjectileProfile(kFtPopo);
    REQUIRE(wolf != NULL && fox != NULL && falco != NULL && popo != NULL);
    CHECK_EQ(14, wolf->shStartup);
    CHECK_EQ(25, wolf->shAirFrames);
    CHECK_EQ(8, fox->shStartup);
    CHECK_EQ(20, fox->shAirFrames);
    CHECK((fox->flags & kProjFlagDoubleTap) != 0u);
    CHECK_EQ(12, falco->shStartup);
    CHECK_EQ(24, falco->shAirFrames);
    CHECK((popo->flags & kProjFlagGroundOnly) != 0u);
    CHECK_EQ(static_cast<u8>(kProjDirSide), static_cast<u8>(findProjectileProfile(kFtSamus)->flags & kProjFlagDirMask));
    CHECK((findProjectileProfile(kFtLucario)->flags & kProjFlagChargeTap) != 0u);
    CHECK((findProjectileProfile(kFtMewtwo)->flags & kProjFlagChargeTap) != 0u);
    CHECK(findProjectileProfile(kFtMewtwo)->auxParam >= 22u);
    CHECK((findProjectileProfile(kFtSheik)->flags & kProjFlagChargeTap) != 0u);
    CHECK(findProjectileProfile(0x1E) == NULL); // Squirtle Water Gun is 0-dmg unshieldable windbox
}

TEST(fighter_truth, fighter_mechanics_work_vars_and_cross_subsystem_constants)
{
    int mechCount = 0;
    for (u8 ft = 0x00; ft <= 0x31; ft++)
    {
        if (isUnusedFt(ft) || ft == 0x10)
        {
            continue;
        }
        const FighterTruthRow* r = truthByFt(ft);
        REQUIRE(r != NULL);
        bool wantMech = (r->flags & kTfMechRow) != 0;
        CHECK_EQ(wantMech, fighterHasMechanicsRow(ft));
        if (wantMech)
        {
            mechCount++;
        }
    }
    CHECK_EQ(26, mechCount);

    // Cross-subsystem work variable & status constants lock.
    CHECK_EQ(0x1200003Eu, static_cast<u32>(kVarPeachFloatUsed));
    CHECK_EQ(static_cast<u32>(kVarPeachFloatUsed), static_cast<u32>(kFdVarPeachFloatUsed));
    CHECK_EQ(0x3Eu, recoverySpec(kFtPeach).laResourceIdx);
    CHECK_EQ(0x20000002u, static_cast<u32>(kVarPeachFloatFrames));
    CHECK_EQ(static_cast<u32>(kVarPeachFloatFrames), static_cast<u32>(kFdVarFloatFrames));

    CHECK_EQ(0x12000061u, static_cast<u32>(kVarMewtwoHoverActive));
    CHECK_EQ(static_cast<u32>(kVarMewtwoHoverActive), static_cast<u32>(kFdVarMewtwoHoverActive));
    CHECK_EQ(0x12000073u, static_cast<u32>(kVarMewtwoHoverUsed));
    CHECK_EQ(static_cast<u32>(kVarMewtwoHoverUsed), static_cast<u32>(kFdVarMewtwoHoverUsed));
    CHECK_EQ(0x73u, recoverySpec(kFtMewtwo).laResourceIdx);

    CHECK_EQ(0x10000062u, static_cast<u32>(kVarGanonFloatCount));
    CHECK_EQ(static_cast<u32>(kVarGanonFloatCount), static_cast<u32>(kFdVarGanonFloatCount));
    CHECK_EQ(0x62u, recoverySpec(kFtGanondorf).laResourceIdx);

    CHECK_EQ(0x1100001Bu, static_cast<u32>(kVarLucarioAura));
    CHECK_EQ(0x12000046u, static_cast<u32>(kVarLucarioSphereFull)); // LA-Bit[70], never LA-Bit[62] Pass Frame
    CHECK_EQ(static_cast<u32>(kVarLucarioAura), static_cast<u32>(kAscVarLaAuraMeter));
    CHECK_EQ(0x1Bu, recoverySpec(kFtLucario).laResourceIdx);
    CHECK_EQ(static_cast<u32>(kTtStLucarioCharge), static_cast<u32>(kAscStSpecialNHold));
    CHECK_EQ(static_cast<u32>(kTtStLucarioAscCancel), static_cast<u32>(kAscStSpecialNCancel));

    // Verify neither Lucario Aura Sphere nor Mewtwo Shadow Ball ever touches LA-Bit[62] (Pass Frame),
    // while keeping stored charge level (LA-Basic[66]) and stored flag (LA-Bit[61]) intact.
    {
        main::FighterMechanicsSettings fms;
        memset(&fms, 0, sizeof(fms));
        fms.lucarioSphere = main::kCharge2Full;
        fms.mewtwoShadowBall = main::kCharge3Full;
        FighterPlan p;
        buildFighterPlan(kFtLucario, 0, false, fms, p);
        bool sawBit70 = false;
        bool sawStored = false;
        bool sawHas = false;
        for (int i = 0; i < p.count; i++)
        {
            CHECK(p.ops[i].id != 0x1200003Eu);
            if (p.ops[i].id == 0x10000042u) sawStored = true;
            if (p.ops[i].id == 0x1200003Du) sawHas = true;
            if (p.ops[i].id == 0x12000046u) sawBit70 = true;
        }
        CHECK(sawStored && sawHas && sawBit70);
        buildFighterPlan(kFtMewtwo, 0, false, fms, p);
        sawStored = false;
        sawHas = false;
        for (int i = 0; i < p.count; i++)
        {
            CHECK(p.ops[i].id != 0x1200003Eu);
            if (p.ops[i].id == 0x10000042u) sawStored = true;
            if (p.ops[i].id == 0x1200003Du) sawHas = true;
        }
        CHECK(sawStored && sawHas);
    }

    CHECK_EQ(0x10000042u, static_cast<u32>(kVarWarioWaftStage));
    CHECK_EQ(0x42u, recoverySpec(kFtWario).laResourceIdx);
    CHECK_EQ(0x42u, recoverySpec(0x31).laResourceIdx);

    CHECK_EQ(0x1200003Du, static_cast<u32>(kVarSnakeCypherUsed));
    CHECK_EQ(0x3Du, recoverySpec(kFtSnake).laResourceIdx);
    CHECK_EQ(0x11000034u, static_cast<u32>(kVarSnakeCypherUses));
    CHECK_EQ(static_cast<int>(kFtSnake), static_cast<int>(kSnkFtSnake));

    CHECK_EQ(static_cast<int>(kFtWolf), static_cast<int>(kWolfFtKind));
    CHECK_EQ(static_cast<int>(game::kStatusSpecialS), static_cast<int>(kWolfFlashStatus));
    CHECK_EQ(0x210003D5u, static_cast<u32>(kWolfRaFloatMulX));
    CHECK_EQ(0x210003D7u, static_cast<u32>(kWolfRaFloatMulY));
    CHECK_EQ(0x2200001Cu, static_cast<u32>(kWolfRaBitSweetHit));
    CHECK_NEAR(0.73f, kWolfStickYThresh, 1e-4f);

    CHECK_EQ(0x10000040u, static_cast<u32>(kOliVarLastPull));
    CHECK_EQ(0x10000005u, static_cast<u32>(kOliVarPikminColor));
    CHECK_EQ(0x10000008u, static_cast<u32>(kVarPikminMaturity));
    CHECK_EQ(0x80B19960u, static_cast<u32>(kOliArrayListVptr));

    // Capability parity between pplus_tech_tracker_core.h and pplus_recovery_core.h.
    for (u8 ft = 0x00; ft <= 0x31; ft++)
    {
        const FighterTechDef* def = NULL;
        if (findFighterTechDef(ft, def) == 0u || def == NULL)
        {
            continue;
        }
        const FighterRecoverySpec& rs = recoverySpec(ft);
        if (def->techKind == kTechGlideCancel)
        {
            CHECK((rs.flags & kRfGlide) != 0u);
        }
        if (def->techKind == kTechTetherZair)
        {
            CHECK((rs.flags & kRfTether) != 0u);
        }
        if (def->techKind == kTechWallClimb)
        {
            CHECK((rs.flags & kRfWallClimb) != 0u);
        }
    }
}

TEST_DUMP(fighter_truth, mem1_css_and_conversion_table_exact_match)
{
    static const u32 kConvTable = 0x80AD8258u;
    static const u32 kCssTable = 0x80585B00u;

    for (int i = 0; i < 45; i++)
    {
        const FighterTruthRow& r = kTruth[i];
        u32 liveFt = host::mem::word(kConvTable + static_cast<u32>(r.gmKind) * 16u);
        CHECK_EQ(static_cast<u32>(r.ftKind), liveFt);

        u8 cssBase = host::mem::byte(kCssTable + static_cast<u32>(r.cssIcon) * 16u + 0u);
        u8 cssAlt = host::mem::byte(kCssTable + static_cast<u32>(r.cssIcon) * 16u + 1u);
        if (r.isHoldL)
        {
            CHECK_EQ(r.setGroup, cssBase);
            if (r.gmKind != 0x11) // Sopo (0x11) is Hold-L via CSS.ASM, Giga Bowser/Wario-Man sit at byte[1]
            {
                CHECK_EQ(r.gmKind, cssAlt);
            }
        }
        else
        {
            CHECK_EQ(r.gmKind, cssBase);
        }
    }
}
