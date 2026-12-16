#include "extra/stage_options_logic.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/lab.h"
#include "main/ui/pages/fighter_swap.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

// Combined Stage & Cast category page. Only active stage and fighter rows
// appear during live play.
namespace tm {
namespace ui {
namespace pages {
    static bool luigiMisfirePowerRow()
    {
        return main::extraLuigiRows() && main::settings().characterRng.luigiMisfire != main::kMisfireNever;
    }

    static bool gnwBucketPowerRow()
    {
        return main::extraGameWatchRows() && main::settings().fighterMechanics.gnwBucket != main::kBucketEmpty;
    }

    static bool icNanaActiveRows()
    {
        return main::extraIceClimbersRows() && main::settings().fighterKits.icNanaState != main::kIcNanaSoloPopo;
    }

    static bool labItemFuseRow()
    {
        u8 ic = main::settings().stageOptions.labItemChoice;
        if (ic == main::kLabItemAuto)
        {
            game::FighterRef hRef;
            int fk = game::findFighter(false, hRef) ? game::fighterKind(hRef.entryId, false) : -1;
            return fk == 0x02 || fk == 0x29 || fk == 0x2E;
        }
        TM_STATIC_ASSERT(main::kLabItemLinkBomb == 3 && main::kLabItemSnakeGrenade == 4 && main::kLabItemBobOmb == 5,
                         tm_lab_item_fuse_contiguous);
        return ic >= main::kLabItemLinkBomb && ic <= main::kLabItemBobOmb;
    }

#ifndef __MWERKS__
#define NA TM_UNAVAILABLE_LABEL
    // Stage Options choice tables.
    TM_LABELS_BEGIN(kHazards) TM_L("Default") TM_L("On") TM_L("Off") TM_LABELS_END
    TM_LABELS_BEGIN(kFodHeight)
        TM_L("Default") TM_L("Hidden") TM_L("Low") TM_L(NA "Left Def") TM_L("Mid") TM_L(NA "Right Def") TM_L("High")
    TM_LABELS_END
    TM_LABELS_BEGIN(kPlatDefault) TM_L("Cycle") TM_L("Freeze") TM_L("Preset 1") TM_L("Preset 2") TM_L("Preset 3") TM_LABELS_END
    TM_LABELS_BEGIN(kPlatGeneric) TM_L("Cycle") TM_L("Freeze") TM_LABELS_END
    TM_LABELS_BEGIN(kPlatLuigisMansion) TM_L("Cycle") TM_L("Freeze") TM_L("Split") TM_L("Combined") TM_LABELS_END
    TM_LABELS_BEGIN(kPlatDelfino) TM_L("Cycle") TM_L("Freeze") TM_L("Tri-Plat") TM_L("Two-Plat") TM_LABELS_END
    TM_LABELS_BEGIN(kPlatHorizontal) TM_L("Cycle") TM_L("Freeze") TM_L("Center") TM_L("Left") TM_L("Right") TM_LABELS_END
    TM_LABELS_BEGIN(kPlatDeadLine) TM_L("Cycle") TM_L("Freeze") TM_L("Close") TM_L("Far") TM_L("Mid") TM_LABELS_END
    TM_LABELS_BEGIN(kPlatRandall) TM_L("Cycle") TM_L("Freeze") TM_L("Left Out") TM_L("Right Out") TM_L("Hidden") TM_LABELS_END
    TM_LABELS_BEGIN(kPlatWhispy) TM_L("Normal") TM_L("Off") TM_L("Blow Left") TM_L("Blow Right") TM_LABELS_END

    TM_LABELS_ASSERT(kHazards, main::kStageHazardCount, tm_stage_hazards_labels_match);
    TM_LABELS_ASSERT(kFodHeight, main::kFodHeightCount, tm_fod_height_labels_match);
    TM_LABELS_ASSERT(kPlatDefault, main::kStagePlatMaxChoices, tm_stage_plat_default_labels_match);

    // Fighter RNG and Mechanics choice tables.
    TM_LABELS_BEGIN(kTurnip)
        TM_L("Default") TM_L("Normal") TM_L(NA "T-Eyes") TM_L(NA "Line Eyes") TM_L(NA "Circle Eyes")
        TM_L(NA "Arch Eyes") TM_L("Winky") TM_L("Dot Eyes") TM_L("Stitch") TM_L("Mr. Saturn")
    TM_LABELS_END
#undef NA
    TM_LABELS_BEGIN(kPeachSmash) TM_L("Default") TM_L("Golf Club") TM_L("Frying Pan") TM_L("Tennis Racket") TM_LABELS_END
    TM_LABELS_BEGIN(kMisfire) TM_L("Default") TM_L("Always") TM_L("Never") TM_L("Stored Ready") TM_L("Random 1-4") TM_LABELS_END
    TM_LABELS_BEGIN(kMisfirePower) TM_L("Default") TM_L("27%") TM_L("24%") TM_L("21%") TM_L("18%") TM_L("15%") TM_LABELS_END
    TM_LABELS_BEGIN(kCharged) TM_L("Default") TM_L("Charged") TM_LABELS_END
    TM_LABELS_BEGIN(kHammer)
        TM_L("Default") TM_L("1") TM_L("2") TM_L("3") TM_L("4") TM_L("5") TM_L("6") TM_L("7") TM_L("8") TM_L("9")
        TM_L("Random Odd") TM_L("Random Even") TM_L("No Repeat")
    TM_LABELS_END
    TM_LABELS_BEGIN(kUnlimited) TM_L("Default") TM_L("Unlimited") TM_LABELS_END
    TM_LABELS_BEGIN(kCharge2) TM_L("Default") TM_L("Empty") TM_L("Full") TM_LABELS_END
    TM_LABELS_BEGIN(kCharge3) TM_L("Default") TM_L("Empty") TM_L("Half") TM_L("Full") TM_LABELS_END
    TM_LABELS_BEGIN(kWarioWaft) TM_L("Default") TM_L("Empty") TM_L("Small") TM_L("Half") TM_L("Full") TM_LABELS_END
    TM_LABELS_BEGIN(kGnwBucket) TM_L("Default") TM_L("Empty") TM_L("1") TM_L("2") TM_L("Full") TM_LABELS_END
    TM_LABELS_BEGIN(kGnwBucketPower)
        TM_L("Default") TM_L("Low (12%)") TM_L("Mid (24%)") TM_L("Heavy (36%)") TM_L("Max (60%)")
    TM_LABELS_END
    TM_LABELS_BEGIN(kSamusBeam) TM_L("Default") TM_L("Plasma") TM_L("Ice") TM_LABELS_END
    TM_LABELS_BEGIN(kLucarioAura) TM_L("Default") TM_L("0") TM_L("1") TM_L("2") TM_LABELS_END
    TM_LABELS_BEGIN(kRobBeam) TM_L("Default") TM_L("Uncharged") TM_L("Normal") TM_L("Super") TM_LABELS_END
    TM_LABELS_BEGIN(kLucasOffense) TM_L("Default") TM_L("Off") TM_L("Charged") TM_LABELS_END
    TM_LABELS_BEGIN(kSheikNeedles) TM_L("Default") TM_L("0") TM_L("6") TM_LABELS_END
    TM_LABELS_BEGIN(kDededeWaddle) TM_L("Default") TM_L("Waddle Dee") TM_L("Waddle Doo") TM_L("Gordo") TM_LABELS_END
    TM_LABELS_BEGIN(kSnakeCypher)
        TM_L("Default") TM_L("Unlimited") TM_L("Decay 1") TM_L("Decay 2")
        TM_L("Decay 3") TM_L("Decay 4") TM_L("Decay 5") TM_L("Decay 6")
    TM_LABELS_END
    TM_LABELS_BEGIN(kNanaThrow) TM_L("Default") TM_L("F-Throw") TM_L("B-Throw") TM_L("U-Throw") TM_L("D-Throw") TM_LABELS_END
    TM_LABELS_BEGIN(kIcNanaState) TM_L("Default") TM_L("Auto-Revive") TM_L("Solo Popo") TM_LABELS_END
    TM_LABELS_BEGIN(kIcNanaOffset) TM_L("Default") TM_L("Close") TM_L("Mid") TM_L("Stage Edge") TM_LABELS_END
    TM_LABELS_BEGIN(kIcNanaAi) TM_L("Match AI") TM_L("Hold Spot") TM_LABELS_END
    TM_LABELS_BEGIN(kBowserFire) TM_L("Default") TM_L("Empty") TM_L("Always Ready") TM_LABELS_END
    TM_LABELS_BEGIN(kIkeQd) TM_L("Default") TM_L("Holdable Full") TM_L("Instant Full") TM_LABELS_END
    TM_LABELS_BEGIN(kKirbyCopyHat) TM_L("Default") TM_L("Opponent") TM_LABELS_END
    TM_LABELS_BEGIN(kLabItemsChoice)
        TM_L("Auto") TM_L("Banana Peel") TM_L("Peach Turnip") TM_L("Link Bomb") TM_L("Snake Grenade")
        TM_L("Bob-omb") TM_L("Mr. Saturn") TM_L("Capsule") TM_L("Home-Run Bat")
    TM_LABELS_END
    TM_LABELS_BEGIN(kLabItemFuse) TM_L("Normal") TM_L("Infinite") TM_LABELS_END

    TM_LABELS_ASSERT(kTurnip, main::kPeachTurnipCount, tm_turnip_labels_match_the_setting);
    TM_LABELS_ASSERT(kPeachSmash, main::kPeachSmashCount, tm_smash_labels_match_the_setting);
    TM_LABELS_ASSERT(kHammer, main::kGnwHammerCount, tm_hammer_labels_match_the_setting);
    TM_LABELS_ASSERT(kMisfire, main::kLuigiMisfireCount, tm_misfire_labels_match_the_setting);
    TM_LABELS_ASSERT(kMisfirePower, main::kLuigiPowerCount, tm_misfire_power_labels_match_the_setting);
    TM_LABELS_ASSERT(kCharged, main::kMechToggleCount, tm_charged_labels_match_the_setting);
    TM_LABELS_ASSERT(kUnlimited, main::kMechToggleCount, tm_unlimited_labels_match_the_setting);
    TM_LABELS_ASSERT(kCharge2, main::kCharge2Count, tm_charge2_labels_match_the_setting);
    TM_LABELS_ASSERT(kCharge3, main::kCharge3Count, tm_charge3_labels_match_the_setting);
    TM_LABELS_ASSERT(kWarioWaft, main::kWarioWaftCount, tm_wario_waft_labels_match_the_setting);
    TM_LABELS_ASSERT(kGnwBucket, main::kGnwBucketCount, tm_bucket_labels_match_the_setting);
    TM_LABELS_ASSERT(kGnwBucketPower, main::kGnwPowerCount, tm_bucket_power_labels_match_the_setting);
    TM_LABELS_ASSERT(kSamusBeam, main::kSamusBeamCount, tm_samus_beam_labels_match_the_setting);
    TM_LABELS_ASSERT(kLucarioAura, main::kLucarioAuraCount, tm_lucario_aura_labels_match_the_setting);
    TM_LABELS_ASSERT(kRobBeam, main::kRobBeamCount, tm_rob_beam_labels_match_the_setting);
    TM_LABELS_ASSERT(kLucasOffense, main::kLucasOffenseCount, tm_lucas_offense_labels_match_the_setting);
    TM_LABELS_ASSERT(kSheikNeedles, main::kSheikNeedlesCount, tm_sheik_needles_labels_match_the_setting);
    TM_LABELS_ASSERT(kDededeWaddle, main::kDededeWaddleCount, tm_dedede_waddle_labels_match_the_setting);
    TM_LABELS_ASSERT(kSnakeCypher, main::kSnakeCypherCount, tm_snake_cypher_labels_match_the_setting);
    TM_LABELS_ASSERT(kNanaThrow, main::kNanaThrowCount, tm_nana_throw_labels_match_the_setting);
    TM_LABELS_ASSERT(kIcNanaState, main::kIcNanaStateCount, tm_ic_nana_state_labels_match_the_setting);
    TM_LABELS_ASSERT(kIcNanaOffset, main::kIcOffsetCount, tm_ic_nana_offset_labels_match_the_setting);
    TM_LABELS_ASSERT(kIcNanaAi, main::kIcAiCount, tm_ic_nana_ai_labels_match_the_setting);
    TM_LABELS_ASSERT(kBowserFire, main::kBowserFireCount, tm_bowser_fire_labels_match_the_setting);
    TM_LABELS_ASSERT(kIkeQd, main::kIkeQdCount, tm_ike_qd_labels_match_the_setting);
    TM_LABELS_ASSERT(kKirbyCopyHat, main::kKirbyCopyCount, tm_kirby_copy_hat_labels_match_the_setting);
    TM_LABELS_ASSERT(kLabItemsChoice, main::kLabItemChoiceCount, tm_lab_items_choice_labels_match);
    TM_LABELS_ASSERT(kLabItemFuse, main::kLabItemFuseCount, tm_lab_item_fuse_labels_match);

#define TM_SROW_P(field, labels, count, name, gate)                                                            \
    TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(field), count, 0,                                \
                    name, labels, main::extraStageOptionsChanged, gate)
#define TM_FROW(field, labels, count, name, gate)                                                              \
    TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(field), count, 0,                                \
                    name, labels, main::extraCharacterLab, gate)

    // Non-const so extra/stage_options.cpp can swap row 2 (Platforms) labels
    // and max index to match the active stage.
    static Option kRows[] = {
        TM_MENU_IF("Fighter Swap", P_FIGHTER_SWAP, main::extraFighterSwapRow),
        TM_SROW_P(stageOptions.hazards, kHazards, main::kStageHazardCount, "Hazards", main::extraStageHazardsRow),
        TM_SROW_P(stageOptions.platformMode, kPlatDefault, main::kStagePlatMaxChoices, "Platforms", main::extraStagePlatformsRow),
        TM_SROW_P(stageOptions.fodLeft, kFodHeight, main::kFodHeightCount, "Left Platform", main::extraStageFodRow),
        TM_SROW_P(stageOptions.fodRight, kFodHeight, main::kFodHeightCount, "Right Platform", main::extraStageFodRow),
        TM_MENU("Items", P_LAB_ITEMS),
        TM_FROW(characterRng.peachTurnip, kTurnip, main::kPeachTurnipCount, "Peach Turnip", main::extraPeachRows),
        TM_FROW(characterRng.peachSmash, kPeachSmash, main::kPeachSmashCount, "Peach F-Smash", main::extraPeachRows),
        TM_FROW(fighterMechanics.peachFloat, kUnlimited, main::kMechToggleCount, "Peach Float", main::extraPeachRows),
        TM_FROW(characterRng.luigiMisfire, kMisfire, main::kLuigiMisfireCount, "Luigi Misfire", main::extraLuigiRows),
        TM_FROW(fighterKits.luigiMisfirePower, kMisfirePower, main::kLuigiPowerCount, "Luigi Misfire Power", luigiMisfirePowerRow),
        TM_FROW(fighterKits.luigiCyclone, kCharged, main::kMechToggleCount, "Luigi Cyclone", main::extraLuigiRows),
        TM_FROW(characterRng.gnwHammer, kHammer, main::kGnwHammerCount, "G&W Judge", main::extraGameWatchRows),
        TM_FROW(fighterMechanics.gnwBucket, kGnwBucket, main::kGnwBucketCount, "G&W Oil Panic", main::extraGameWatchRows),
        TM_FROW(fighterKits.gnwBucketPower, kGnwBucketPower, main::kGnwPowerCount, "G&W Bucket Power", gnwBucketPowerRow),
        TM_FROW(fighterMechanics.samusCharge, kCharge3, main::kCharge3Count, "Samus Charge", main::extraSamusRows),
        TM_FROW(fighterMechanics.samusBeam, kSamusBeam, main::kSamusBeamCount, "Samus Beam", main::extraSamusRows),
        TM_FROW(fighterMechanics.samusAirBombs, kUnlimited, main::kMechToggleCount, "Samus Air Bombs", main::extraSamusRows),
        TM_FROW(fighterMechanics.mewtwoShadowBall, kCharge3, main::kCharge3Count, "Mewtwo Shadow Ball", main::extraMewtwoRows),
        TM_FROW(fighterMechanics.mewtwoHover, kUnlimited, main::kMechToggleCount, "Mewtwo Hover", main::extraMewtwoRows),
        TM_FROW(fighterMechanics.lucarioAura, kLucarioAura, main::kLucarioAuraCount, "Lucario Aura", main::extraLucarioRows),
        TM_FROW(fighterMechanics.lucarioSphere, kCharge2, main::kCharge2Count, "Lucario Sphere", main::extraLucarioRows),
        TM_FROW(fighterMechanics.warioWaft, kWarioWaft, main::kWarioWaftCount, "Wario Waft", main::extraWarioRows),
        TM_FROW(fighterKits.warioManWaft, kCharge3, main::kWarioManWaftCount, "Wario-Man Waft", main::extraWarioManRows),
        TM_FROW(fighterMechanics.dkPunch, kCharge2, main::kCharge2Count, "DK Giant Punch", main::extraDonkeyKongRows),
        TM_FROW(fighterMechanics.ivysaurSolarbeam, kCharge3, main::kCharge3Count, "Ivysaur Solarbeam", main::extraIvysaurRows),
        TM_FROW(fighterMechanics.robAirBoosts, kUnlimited, main::kMechToggleCount, "R.O.B. Air Boosts", main::extraRobRows),
        TM_FROW(fighterMechanics.robGyro, kCharge2, main::kCharge2Count, "R.O.B. Gyro Charge", main::extraRobRows),
        TM_FROW(fighterMechanics.robBeam, kRobBeam, main::kRobBeamCount, "R.O.B. Beam", main::extraRobRows),
        TM_FROW(fighterMechanics.lucasOffenseUp, kLucasOffense, main::kLucasOffenseCount, "Lucas Offense Up", main::extraLucasRows),
        TM_FROW(fighterMechanics.squirtleWaterGun, kCharge2, main::kCharge2Count, "Squirtle Water Gun", main::extraSquirtleRows),
        TM_FROW(fighterMechanics.sheikNeedles, kSheikNeedles, main::kSheikNeedlesCount, "Sheik Needles", main::extraSheikRows),
        TM_FROW(fighterMechanics.dededeWaddle, kDededeWaddle, main::kDededeWaddleCount, "Dedede Waddle", main::extraDededeRows),
        TM_FROW(fighterMechanics.snakeTranq, kUnlimited, main::kMechToggleCount, "Snake Tranq Ammo", main::extraSnakeRows),
        TM_FROW(fighterMechanics.snakeCypher, kSnakeCypher, main::kSnakeCypherCount, "Snake Cypher", main::extraSnakeRows),
        TM_FROW(fighterMechanics.ganonFloat, kUnlimited, main::kMechToggleCount, "Ganon Float", main::extraGanondorfRows),
        TM_FROW(fighterMechanics.nanaThrow, kNanaThrow, main::kNanaThrowCount, "Nana Throw", icNanaActiveRows),
        TM_FROW(fighterKits.icNanaState, kIcNanaState, main::kIcNanaStateCount, "Nana State", main::extraIceClimbersRows),
        TM_FROW(fighterKits.icNanaOffset, kIcNanaOffset, main::kIcOffsetCount, "Nana Start Offset", icNanaActiveRows),
        TM_FROW(fighterKits.icNanaAi, kIcNanaAi, main::kIcAiCount, "Nana AI", icNanaActiveRows),
        TM_FROW(fighterKits.bowserFireball, kBowserFire, main::kBowserFireCount, "Bowser Fire Breath", main::extraBowserRows),
        TM_FROW(fighterKits.zssFlipJump, kUnlimited, main::kMechToggleCount, "ZSS Flip Jump", main::extraZssRows),
        TM_FROW(fighterKits.ikeQdCharge, kIkeQd, main::kIkeQdCount, "Ike Quick Draw", main::extraIkeRows),
        TM_FROW(fighterKits.knucklesGlide, kUnlimited, main::kMechToggleCount, "Knuckles Glide", main::extraKnucklesRows),
        TM_FROW(fighterKits.mkGlide, kUnlimited, main::kMechToggleCount, "Meta Knight Glide", main::extraMetaKnightRows),
        TM_FROW(fighterKits.pitGlide, kUnlimited, main::kMechToggleCount, "Pit Glide", main::extraPitRows),
        TM_FROW(fighterKits.charizardGlide, kUnlimited, main::kMechToggleCount, "Charizard Glide", main::extraCharizardRows),
        TM_FROW(stageOptions.kirbyCopyHat, kKirbyCopyHat, main::kKirbyCopyCount, "Kirby Copy Hat", main::extraKirbyRows),
        TM_ROW(::tm::ui::kKindMenu, ::tm::ui::kFlagHideWhenDisabled, 0, 0, P_OLIMAR, 0,
               "Olimar", NULL, NULL, main::extraOlimarRows)
    };
#undef TM_SROW_P
#undef TM_FROW

    static const Option kLabItemRows[] = {
        TM_CHOICE_P("Item", stageOptions.labItemChoice, kLabItemsChoice, main::kLabItemChoiceCount,
                    main::kLabItemAuto, NULL),
        TM_FUNC("Give Item", lab::labGiveItemPressed),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(stageOptions.labItemFuse),
                        main::kLabItemFuseCount, main::kLabItemFuseNormal, "Item Fuse", kLabItemFuse, NULL,
                        labItemFuseRow),
        TM_TOGGLE("Start Holding Item", fighterKits.startHoldingItem, 0, main::extraCharacterLab),
        TM_FUNC("Clear Items", lab::labClearItemsPressed)
    };
    TM_STATIC_ASSERT(TM_COUNT(kRows) + TM_COUNT(kLabItemRows) == kStageCastRowCount, stage_cast_row_count);

    extern const Page kStageCast = TM_PAGE("Stage & Cast", kRows);
    extern const Page kLabItems = TM_PAGE("Items", kLabItemRows);
#else
    static Option* s_stageCastRows = NULL;

#define TM_PAGE_GEN_STAGE_CAST
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_STAGE_CAST

    void detachStageCastPage()
    {
        s_stageCastRows = NULL;
    }
#endif
}
}

namespace main {
    // Called from extra/stage_options.cpp; keep from linker dead-stripping.
#pragma force_active on
    void setStagePlatformRowPreset(int preset)
    {
        using namespace ui::pages;
#ifdef __MWERKS__
        if (s_stageCastRows == NULL || !pageStringsReady())
        {
            return;
        }
        ui::Option& row = s_stageCastRows[2];
#else
        ui::Option& row = kRows[2];
#endif
#ifdef __MWERKS__
        static const u16 kOffs[8] = {
            kPs_cast_kPlatDefault, kPs_cast_kPlatGeneric, kPs_cast_kPlatLuigisMansion,
            kPs_cast_kPlatDelfino, kPs_cast_kPlatHorizontal, kPs_cast_kPlatDeadLine,
            kPs_cast_kPlatRandall, kPs_cast_kPlatWhispy
        };
#else
        static const char* const* const kTbls[8] = {
            kPlatDefault, kPlatGeneric, kPlatLuigisMansion, kPlatDelfino, kPlatHorizontal,
            kPlatDeadLine, kPlatRandall, kPlatWhispy
        };
#endif
        static const u8 kMaxs[8] = {4, 1, 3, 3, 4, 4, 4, 3};
        static const u8 kPresetIdx[extra::kPresetCount] = {
            0, 0, 7, 4, 4, 5, 2, 3, 6, 1, 6
        };
        TM_STATIC_ASSERT(extra::kPresetNone == 0 && extra::kPresetFod == 1 && extra::kPresetDreamLand == 2
                         && extra::kPresetSmashville == 3 && extra::kPresetGreenHill == 4
                         && extra::kPresetDeadLine == 5 && extra::kPresetLuigisMansion == 6
                         && extra::kPresetDelfinoSecret == 7 && extra::kPresetYoshisStory == 8
                         && extra::kPresetGenericMoving == 9 && extra::kPresetYoshisIsland == 10
                         && extra::kPresetCount == 11,
                         tm_stage_preset_idx_table_matches_enum);
        int idx = (static_cast<u32>(preset) < static_cast<u32>(extra::kPresetCount)) ? static_cast<int>(kPresetIdx[preset]) : 0;
#ifdef __MWERKS__
        row.data = pageStr(kOffs[idx]);
#else
        row.data = kTbls[idx];
#endif
        row.name = (preset == extra::kPresetDreamLand) ? "Whispy Wind" : "Platforms";
        row.max = kMaxs[idx];
    }
#pragma force_active reset
}
}
