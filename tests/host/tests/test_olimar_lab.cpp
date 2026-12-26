// Olimar Lab Kit unit tests (src/extra/olimar_pikmin_logic.h,
// src/extra/olimar_lab.cpp, src/main/ui/pages/olimar.cpp,
// kAreaFighterMechanics ABI & old-save migration).
#include <ft/ft_common_data_accesser.h>
#include <string.h>

#include "extra/curated_menu.h"
#include "extra/fighter_mechanics.h"
#include "extra/fighter_mechanics_logic.h"
#include "extra/olimar_lab.h"
#include "extra/olimar_pikmin_logic.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/extra.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/format.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "main/ui/lab_menu.h"
#include "main/ui/menu.h"
#include "main/ui/pages/frame_editor.h"
#include "main/ui/pages/fighter_swap.h"
#include "main/ui/pages/olimar.h"
#include "main/ui/pages/pages.h"
#include "main/ui/pages/scenarios.h"

namespace {
    using namespace tm;

    static bool s_fakeOlimarInMatch = false;
    static int s_fakeActionCalls = 0;
    static u32 s_fakeLastAction = 0;
    static int s_fakeRngApplyCalls = 0;

    static bool fakeCharacterLab(int call)
    {
        if (call == main::kCharLabApply)
        {
            s_fakeRngApplyCalls++;
            return true;
        }
        if (call == main::kCharLabOlimar || call == main::kCharLabOlimarP1)
        {
            return s_fakeOlimarInMatch;
        }
        return false;
    }

    static void fakeOlimarAction(u32 action, u32, u32)
    {
        s_fakeActionCalls++;
        s_fakeLastAction = action;
    }

    static main::ExtraHooks makeOlimarTestHooks()
    {
        main::ExtraHooks h;
        main::initExtraHooks(h);
        h.characterLab = fakeCharacterLab;
        h.olimarAction = fakeOlimarAction;
        return h;
    }

    static const main::ExtraHooks kOlimarTestHooks = makeOlimarTestHooks();

    void bootClean()
    {
        storage::detach();
        host::card::reset();
        memset(ui::menuScratch(), 0, ui::kScratchBytes);
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        main::loadSettings(block);
    }

    struct OlimarPacData {
        u8 header[0x90];
        s32 gid;
        float speed;
        float weights[5];
    };

    OlimarPacData* makeOlimarPac()
    {
        OlimarPacData* pac = host::mem::make<OlimarPacData>();
        memset(pac, 0, sizeof(*pac));
        pac->gid = 0;
        pac->speed = 1.0f;
        for (int i = 0; i < 5; i++)
        {
            pac->weights[i] = 1.0f;
        }
        u32 tableAddr = reinterpret_cast<u32>(&pac->gid);
        u32 count = 30;
        memcpy(pac->header + 0x7C, &tableAddr, 4);
        memcpy(pac->header + 0x80, &count, 4);
        return pac;
    }
}

TEST(olimar_lab, settings_abi_and_bitpack_roundtrip)
{
    CHECK_EQ(744u, static_cast<u32>(sizeof(main::Settings)));
    CHECK_EQ(32u, static_cast<u32>(sizeof(main::FighterMechanicsSettings)));
    CHECK_EQ(455u, offsetof(main::Settings, fighterMechanics.olimarPikmin));
    CHECK_EQ(456u, offsetof(main::Settings, fighterMechanics.olimarMaturity));
    CHECK_EQ(457u, offsetof(main::Settings, fighterMechanics.olimarPullAndWhistle));
    CHECK_EQ(458u, offsetof(main::Settings, fighterMechanics.olimarColorMatAndMode));
    CHECK_EQ(460u, offsetof(main::Settings, fighterMechanics.olimarStartLineup));
    CHECK_EQ(462u, offsetof(main::Settings, fighterMechanics.olimarDpadPresets));

    main::FighterMechanicsSettings fm;
    memset(&fm, 0, sizeof(fm));

    // Pull Pool bits 0..4 + Whistle bits 5..7 do not interfere.
    extra::olimarSetRawPullMask(fm, 0x1Au); // Y + W + P
    extra::olimarSetWhistleColor(fm, main::kPikminPurple);
    CHECK_EQ(0x1Au, static_cast<u32>(extra::olimarRawPullMask(fm)));
    CHECK_EQ(static_cast<u32>(main::kPikminPurple), static_cast<u32>(extra::olimarWhistleColor(fm)));
    extra::olimarSetRawPullMask(fm, 0x05u); // R + B
    CHECK_EQ(static_cast<u32>(main::kPikminPurple), static_cast<u32>(extra::olimarWhistleColor(fm)));
    CHECK_EQ(0x05u, static_cast<u32>(extra::olimarRawPullMask(fm)));

    // Per-color maturities (5x 2-bit) + D-Pad Mode (2-bit) round-trip cleanly.
    const u8 wantMat[5] = {main::kPikminFlower, main::kPikminLeaf, main::kPikminMaturityDefault,
                           main::kPikminBud, main::kPikminFlower};
    for (int c = 0; c < 5; c++)
    {
        extra::olimarSetColorMaturityRaw(fm, c, wantMat[c]);
    }
    extra::olimarSetDpadMode(fm, main::kOlimarDpadPresets);
    for (int c = 0; c < 5; c++)
    {
        CHECK_EQ(static_cast<int>(wantMat[c]), static_cast<int>(extra::olimarColorMaturityRaw(fm, c)));
    }
    CHECK_EQ(static_cast<int>(main::kOlimarDpadPresets), static_cast<int>(extra::olimarDpadMode(fm)));

    // Starting Lineup 4x 3-bit slots (0..6) round-trip cleanly.
    const u8 wantStart[4] = {main::kStartSlotPurple, main::kStartSlotYellow, main::kStartSlotEmpty, main::kStartSlotRed};
    for (int i = 0; i < 4; i++)
    {
        extra::olimarSetStartSlot(fm, i, wantStart[i]);
    }
    CHECK(extra::olimarStartLineupEnabled(fm));
    for (int i = 0; i < 4; i++)
    {
        CHECK_EQ(static_cast<int>(wantStart[i]), static_cast<int>(extra::olimarStartSlot(fm, i)));
    }

    // D-Pad Presets 4x 4-bit IDs (0..15) round-trip cleanly.
    const u8 wantPresets[4] = {6, 13, 0, 15};
    for (int d = 0; d < 4; d++)
    {
        extra::olimarSetDpadPreset(fm, d, wantPresets[d]);
    }
    for (int d = 0; d < 4; d++)
    {
        CHECK_EQ(static_cast<int>(wantPresets[d]), static_cast<int>(extra::olimarDpadPreset(fm, d)));
    }

    // Corrupt / out-of-range bits sanitize cleanly while preserving valid 2-bit
    // per-slot flower stages (0..3) packed in bits 12..15 of both u16 fields.
    fm.olimarPikmin = 99;
    fm.olimarMaturity = 7;
    fm.olimarPullAndWhistle = static_cast<u8>((7u << 5) | 0x15u);
    fm.olimarColorMatAndMode = 0xFFFFu;
    fm.olimarStartLineup = 0xFFFFu;
    extra::olimarSanitizeSettings(fm);
    CHECK_EQ(0, static_cast<int>(fm.olimarPikmin));
    CHECK_EQ(0, static_cast<int>(fm.olimarMaturity));
    CHECK_EQ(0x15u, static_cast<u32>(extra::olimarRawPullMask(fm)));
    CHECK_EQ(0, static_cast<int>(extra::olimarWhistleColor(fm)));
    CHECK_EQ(0, static_cast<int>(extra::olimarDpadMode(fm)));
    CHECK_EQ(0xF000u, static_cast<u32>(fm.olimarColorMatAndMode & 0xF000u));
    CHECK_EQ(0xF000u, static_cast<u32>(fm.olimarStartLineup));

    // Per-slot flower stage round-trip and Empty-slot compaction.
    memset(&fm, 0, sizeof(fm));
    CHECK(!extra::olimarHasAnySlotMaturity(fm));
    CHECK(!extra::olimarStartLineupHasConfig(fm));
    const u8 wantSlotMat[4] = {main::kPikminFlower, main::kPikminLeaf, main::kPikminBud, main::kPikminDefault};
    for (int i = 0; i < 4; i++)
    {
        extra::olimarSetSlotMaturityRaw(fm, i, wantSlotMat[i]);
        CHECK_EQ(static_cast<int>(wantSlotMat[i]), static_cast<int>(extra::olimarSlotMaturityRaw(fm, i)));
    }
    CHECK(extra::olimarHasAnySlotMaturity(fm));
    CHECK(extra::olimarStartLineupHasConfig(fm));
    extra::olimarSetStartSlot(fm, 0, main::kStartSlotPurple);
    extra::olimarSetStartSlot(fm, 1, main::kStartSlotEmpty);
    extra::olimarSetStartSlot(fm, 2, main::kStartSlotPurple);
    extra::olimarSetStartSlot(fm, 3, main::kStartSlotYellow);
    s8 compacted[4];
    extra::olimarResolveStartLineupMaturity(fm, compacted);
    CHECK_EQ(2, static_cast<int>(compacted[0]));  // Slot 0 Flower
    CHECK_EQ(1, static_cast<int>(compacted[1]));  // Slot 2 Bud (Slot 1 Empty skipped)
    CHECK_EQ(-1, static_cast<int>(compacted[2])); // Slot 3 Default
    CHECK_EQ(-1, static_cast<int>(compacted[3]));

    // A stage left on an Empty (hidden) slot does not count as an active per-slot override.
    main::FighterMechanicsSettings emptyOnly;
    memset(&emptyOnly, 0, sizeof(emptyOnly));
    extra::olimarSetStartSlot(emptyOnly, 0, main::kStartSlotEmpty);
    extra::olimarSetSlotMaturityRaw(emptyOnly, 0, main::kPikminFlower);
    CHECK(!extra::olimarHasAnySlotMaturity(emptyOnly));
    CHECK(extra::olimarStartLineupHasConfig(emptyOnly));

    // Per-slot pointer resolution overrides global/per-color and prunes missing articles.
    fm.olimarMaturity = main::kPikminLeaf;
    int tok0 = 0, tok1 = 0, tokOther = 0;
    const void* slotArt[4] = {&tok0, &tok1, NULL, NULL};
    s8 slotMat[4] = {2, 1, -1, -1};
    u8 seen = 0u;
    CHECK_EQ(2, extra::olimarResolveArticleMaturity(&tok0, extra::kOliColorPurple, fm, slotArt, slotMat, seen));
    CHECK_EQ(0, extra::olimarResolveArticleMaturity(&tokOther, extra::kOliColorPurple, fm, slotArt, slotMat, seen));
    CHECK(extra::olimarPruneSlotMaturities(seen, slotArt, slotMat));
    CHECK(slotArt[0] == &tok0);
    CHECK(slotArt[1] == NULL);
    CHECK_EQ(-1, static_cast<int>(slotMat[1]));
    seen = 0u;
    CHECK(!extra::olimarPruneSlotMaturities(seen, slotArt, slotMat));
}

TEST(olimar_lab, pull_pool_all_zero_clamp_and_legacy_migration)
{
    const float orig[5] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    float out[5];
    main::FighterMechanicsSettings fm;
    memset(&fm, 0, sizeof(fm));

    // All-0 pull mask (no legacy olimarPikmin) MUST clamp to 0x1F (original weights)
    // so 0x80a6b864 never returns -1 and aborts plucking!
    CHECK_EQ(0x1Fu, static_cast<u32>(extra::olimarEffectivePullMask(fm)));
    extra::olimarPullPoolWeights(fm, orig, out);
    for (int i = 0; i < 5; i++)
    {
        CHECK_NEAR(1.0f, out[i], 0.001f);
    }

    // Legacy migration: old save with olimarPikmin=Purple and pullMask=0 or 0x1F -> Purple only.
    fm.olimarPikmin = main::kPikminPurple;
    CHECK_EQ(0x10u, static_cast<u32>(extra::olimarEffectivePullMask(fm)));
    extra::olimarPullPoolWeights(fm, orig, out);
    CHECK_NEAR(0.0f, out[0], 0.001f);
    CHECK_NEAR(0.0f, out[1], 0.001f);
    CHECK_NEAR(0.0f, out[2], 0.001f);
    CHECK_NEAR(0.0f, out[3], 0.001f);
    CHECK_NEAR(1.0f, out[4], 0.001f);

    extra::olimarSetRawPullMask(fm, 0x1Fu);
    CHECK_EQ(0x10u, static_cast<u32>(extra::olimarEffectivePullMask(fm)));

    // Explicit Pull Pool subset (White + Purple = 0x18) overrides legacy and emits {0,0,0,1,1}.
    extra::olimarSetRawPullMask(fm, 0x18u);
    CHECK_EQ(0x18u, static_cast<u32>(extra::olimarEffectivePullMask(fm)));
    extra::olimarPullPoolWeights(fm, orig, out);
    CHECK_NEAR(0.0f, out[0], 0.001f);
    CHECK_NEAR(0.0f, out[1], 0.001f);
    CHECK_NEAR(0.0f, out[2], 0.001f);
    CHECK_NEAR(1.0f, out[3], 0.001f);
    CHECK_NEAR(1.0f, out[4], 0.001f);

    // Runtime Olimar PAC apply + no-Olimar-frame restoration.
    g_ftCommonDataAccesser.reset();
    bootClean();
    extra::olimarLabAttach();
    OlimarPacData* pac = makeOlimarPac();
    g_ftCommonDataAccesser.setData(extra::kFtOlimar, pac->header);
    host::fakes::FakeFighter& oli = host::fakes::addFighter();

    extra::olimarSetRawPullMask(main::settings().fighterMechanics, 0x18u);
    extra::olimarLabApplyFighter(oli.fighter, oli.modules, 0, 0, false);
    CHECK_NEAR(0.0f, pac->weights[0], 0.001f);
    CHECK_NEAR(0.0f, pac->weights[1], 0.001f);
    CHECK_NEAR(0.0f, pac->weights[2], 0.001f);
    CHECK_NEAR(1.0f, pac->weights[3], 0.001f);
    CHECK_NEAR(1.0f, pac->weights[4], 0.001f);

    // Olimar leaves match -> weights restored to orig immediately.
    extra::olimarLabNoOlimarFrame();
    for (int i = 0; i < 5; i++)
    {
        CHECK_NEAR(1.0f, pac->weights[i], 0.001f);
    }
    extra::olimarLabDetach();
}

TEST(olimar_lab, per_color_maturity_resolution_and_whistle_seed)
{
    main::FighterMechanicsSettings fm;
    memset(&fm, 0, sizeof(fm));

    // All Default -> -1 everywhere, hasAnyMaturityLock false.
    CHECK(!extra::olimarHasAnyMaturityLock(fm));
    for (int c = 0; c < 5; c++)
    {
        CHECK_EQ(-1, extra::olimarResolvedMaturityTarget(fm, c));
    }

    // Legacy global olimarMaturity=Flower applies to all 5 colors when per-color bits are 0.
    fm.olimarMaturity = main::kPikminFlower;
    CHECK(extra::olimarHasAnyMaturityLock(fm));
    for (int c = 0; c < 5; c++)
    {
        CHECK_EQ(2, extra::olimarResolvedMaturityTarget(fm, c));
    }

    // Per-color override wins over global fallback; clearing global leaves unlocked colors aging (-1).
    fm.olimarMaturity = main::kPikminMaturityDefault;
    extra::olimarSetColorMaturityRaw(fm, extra::kOliColorRed, main::kPikminFlower);
    extra::olimarSetColorMaturityRaw(fm, extra::kOliColorBlue, main::kPikminLeaf);
    extra::olimarSetColorMaturityRaw(fm, extra::kOliColorPurple, main::kPikminBud);
    CHECK(extra::olimarHasAnyMaturityLock(fm));
    CHECK_EQ(2, extra::olimarResolvedMaturityTarget(fm, extra::kOliColorRed));
    CHECK_EQ(-1, extra::olimarResolvedMaturityTarget(fm, extra::kOliColorYellow));
    CHECK_EQ(0, extra::olimarResolvedMaturityTarget(fm, extra::kOliColorBlue));
    CHECK_EQ(-1, extra::olimarResolvedMaturityTarget(fm, extra::kOliColorWhite));
    CHECK_EQ(1, extra::olimarResolvedMaturityTarget(fm, extra::kOliColorPurple));
    CHECK_EQ(-1, extra::olimarResolvedMaturityTarget(fm, -1));
    CHECK_EQ(-1, extra::olimarResolvedMaturityTarget(fm, 5));

    // Down-B whistle seed math: (seed + 1) % 5 == targetColor for every color 0..4.
    for (int c = 0; c < 5; c++)
    {
        s32 seed = extra::olimarWhistleSeedForColor(c);
        CHECK_EQ(c, static_cast<int>((seed + 1) % 5));
    }
}

TEST(olimar_lab, all_16_presets_and_start_lineup_resolution)
{
    main::FighterMechanicsSettings fm;
    memset(&fm, 0, sizeof(fm));
    extra::OlimarLineupSpec spec;

    // Preset 0 mirrors Starting Lineup (default = 4 Pull-Pool slots).
    extra::olimarResolvePreset(0, fm, spec);
    CHECK_EQ(4, static_cast<int>(spec.count));
    for (int i = 0; i < 4; i++)
    {
        CHECK_EQ(-1, static_cast<int>(spec.colors[i]));
    }

    // Custom Starting Lineup with an Empty slot -> 3 concrete slots in exact order.
    extra::olimarSetStartSlot(fm, 0, main::kStartSlotPurple);
    extra::olimarSetStartSlot(fm, 1, main::kStartSlotYellow);
    extra::olimarSetStartSlot(fm, 2, main::kStartSlotEmpty);
    extra::olimarSetStartSlot(fm, 3, main::kStartSlotRed);
    extra::olimarResolvePreset(0, fm, spec);
    CHECK_EQ(3, static_cast<int>(spec.count));
    CHECK_EQ(extra::kOliColorPurple, static_cast<int>(spec.colors[0]));
    CHECK_EQ(extra::kOliColorYellow, static_cast<int>(spec.colors[1]));
    CHECK_EQ(extra::kOliColorRed, static_cast<int>(spec.colors[2]));

    // Presets 1..5: 4x monocolor R, Y, B, W, P.
    for (u8 id = 1; id <= 5; id++)
    {
        extra::olimarResolvePreset(id, fm, spec);
        CHECK_EQ(4, static_cast<int>(spec.count));
        for (int i = 0; i < 4; i++)
        {
            CHECK_EQ(static_cast<int>(id - 1), static_cast<int>(spec.colors[i]));
        }
    }

    // Presets 6..11: competitive 4-Pikmin pairs/stacks.
    extra::olimarResolvePreset(6, fm, spec); // 2Y + 2P
    CHECK_EQ(4, static_cast<int>(spec.count));
    CHECK_EQ(extra::kOliColorYellow, static_cast<int>(spec.colors[0]));
    CHECK_EQ(extra::kOliColorYellow, static_cast<int>(spec.colors[1]));
    CHECK_EQ(extra::kOliColorPurple, static_cast<int>(spec.colors[2]));
    CHECK_EQ(extra::kOliColorPurple, static_cast<int>(spec.colors[3]));

    extra::olimarResolvePreset(7, fm, spec); // 2P + 2W
    CHECK_EQ(4, static_cast<int>(spec.count));
    CHECK_EQ(extra::kOliColorPurple, static_cast<int>(spec.colors[0]));
    CHECK_EQ(extra::kOliColorWhite, static_cast<int>(spec.colors[3]));

    extra::olimarResolvePreset(10, fm, spec); // P+Y+W+R
    CHECK_EQ(4, static_cast<int>(spec.count));
    CHECK_EQ(extra::kOliColorPurple, static_cast<int>(spec.colors[0]));
    CHECK_EQ(extra::kOliColorYellow, static_cast<int>(spec.colors[1]));
    CHECK_EQ(extra::kOliColorWhite, static_cast<int>(spec.colors[2]));
    CHECK_EQ(extra::kOliColorRed, static_cast<int>(spec.colors[3]));

    extra::olimarResolvePreset(11, fm, spec); // Y+P+B+R
    CHECK_EQ(4, static_cast<int>(spec.count));
    CHECK_EQ(extra::kOliColorYellow, static_cast<int>(spec.colors[0]));
    CHECK_EQ(extra::kOliColorPurple, static_cast<int>(spec.colors[1]));
    CHECK_EQ(extra::kOliColorBlue, static_cast<int>(spec.colors[2]));
    CHECK_EQ(extra::kOliColorRed, static_cast<int>(spec.colors[3]));

    // Presets 12..15: 2-Pikmin and 1-Pikmin drills.
    extra::olimarResolvePreset(12, fm, spec); // Y + P
    CHECK_EQ(2, static_cast<int>(spec.count));
    CHECK_EQ(extra::kOliColorYellow, static_cast<int>(spec.colors[0]));
    CHECK_EQ(extra::kOliColorPurple, static_cast<int>(spec.colors[1]));

    extra::olimarResolvePreset(13, fm, spec); // P + W
    CHECK_EQ(2, static_cast<int>(spec.count));
    CHECK_EQ(extra::kOliColorPurple, static_cast<int>(spec.colors[0]));
    CHECK_EQ(extra::kOliColorWhite, static_cast<int>(spec.colors[1]));

    extra::olimarResolvePreset(14, fm, spec); // 1 Purple
    CHECK_EQ(1, static_cast<int>(spec.count));
    CHECK_EQ(extra::kOliColorPurple, static_cast<int>(spec.colors[0]));

    extra::olimarResolvePreset(15, fm, spec); // 1 Yellow
    CHECK_EQ(1, static_cast<int>(spec.count));
    CHECK_EQ(extra::kOliColorYellow, static_cast<int>(spec.colors[0]));
}

TEST(olimar_lab, dpad_pluck_mapping_suppression_and_comboL_coexistence)
{
    main::FighterMechanicsSettings fm;
    memset(&fm, 0, sizeof(fm));
    extra::olimarSetRawPullMask(fm, main::kOlimarPullPoolAll);

    // Full Pull Pool: bare B -> Red (0); D-Up/Left/Right/Down -> Y/B/W/P.
    CHECK_EQ(extra::kOliColorRed, extra::olimarPluckColorForDpad(fm, 0u));
    CHECK_EQ(extra::kOliColorYellow, extra::olimarPluckColorForDpad(fm, extra::kOliPadUp));
    CHECK_EQ(extra::kOliColorBlue, extra::olimarPluckColorForDpad(fm, extra::kOliPadLeft));
    CHECK_EQ(extra::kOliColorWhite, extra::olimarPluckColorForDpad(fm, extra::kOliPadRight));
    CHECK_EQ(extra::kOliColorPurple, extra::olimarPluckColorForDpad(fm, extra::kOliPadDown));

    // Narrowed Pull Pool: bare B -> -1 (use Pull Pool), D-pad still selects exact color.
    extra::olimarSetRawPullMask(fm, 0x18u);
    CHECK_EQ(-1, extra::olimarPluckColorForDpad(fm, 0u));
    CHECK_EQ(extra::kOliColorYellow, extra::olimarPluckColorForDpad(fm, extra::kOliPadUp));
    CHECK_EQ(extra::kOliColorPurple, extra::olimarPluckColorForDpad(fm, extra::kOliPadDown));

    // D-pad suppression gating + L+D-Pad (comboL) coexistence.
    CHECK(!extra::olimarShouldSuppressDpad(true, true, false, false, main::kOlimarDpadOff, true));
    CHECK(!extra::olimarShouldSuppressDpad(true, true, false, false, main::kOlimarDpadPluck, false));
    CHECK(!extra::olimarShouldSuppressDpad(true, true, true, false, main::kOlimarDpadPluck, true));
    CHECK(!extra::olimarShouldSuppressDpad(true, false, false, false, main::kOlimarDpadPresets, true));
    // L+D-Pad CPU % adjustment MUST take precedence when comboL is true.
    CHECK(!extra::olimarShouldSuppressDpad(true, true, false, true, main::kOlimarDpadPluck, true));
    CHECK(!extra::olimarShouldSuppressDpad(true, true, false, true, main::kOlimarDpadPresets, true));
    // Active in live Training match with P1 Olimar when comboL is false.
    CHECK(extra::olimarShouldSuppressDpad(true, true, false, false, main::kOlimarDpadPluck, true));
    CHECK(extra::olimarShouldSuppressDpad(true, true, false, false, main::kOlimarDpadPresets, true));
}

TEST(olimar_lab, safe_state_gates_and_pending_latch)
{
    // Safe idle state passes all gates.
    CHECK(extra::olimarCanSwapLineup(0x00, false, false, false, 0, false)); // Wait
    CHECK(extra::olimarCanSwapLineup(0x04, false, false, false, 0, false)); // Run
    CHECK(extra::olimarCanSwapLineup(0x0E, false, false, false, 0, false)); // Fall

    // Critical blocked statuses (SpecialHi Jetpack 0x114, Air_Lasso 0x7F..0x83,
    // SpecialN/S/Lw, Catch/Throw, Hitstun, Entry, Dead/Rebirth, Final Smash).
    CHECK(!extra::olimarCanSwapLineup(0x114, false, false, false, 0, false)); // SpecialHi
    CHECK(!extra::olimarCanSwapLineup(0x7F, false, false, false, 0, false));  // Air_Lasso
    CHECK(!extra::olimarCanSwapLineup(0x83, false, false, false, 0, false));  // Air_Lasso end
    CHECK(!extra::olimarCanSwapLineup(0x112, false, false, false, 0, false)); // SpecialN
    CHECK(!extra::olimarCanSwapLineup(0x113, false, false, false, 0, false)); // SpecialS
    CHECK(!extra::olimarCanSwapLineup(0x115, false, false, false, 0, false)); // SpecialLw
    CHECK(!extra::olimarCanSwapLineup(0x34, false, false, false, 0, false));  // Catch
    CHECK(!extra::olimarCanSwapLineup(0x40, false, false, false, 0, false));  // Throw
    CHECK(!extra::olimarCanSwapLineup(0x43, false, false, false, 0, false));  // Damage/Hitstun
    CHECK(!extra::olimarCanSwapLineup(0x10E, false, false, false, 0, false)); // Entry
    CHECK(!extra::olimarCanSwapLineup(0xBE, false, false, false, 0, false));  // Rebirth
    CHECK(!extra::olimarCanSwapLineup(0x117, false, false, false, 0, false)); // Final Smash

    // Non-status gates: hitlag, existArt1, existArt2 (wnPikminChain), List1 > 0, swapBusy.
    CHECK(!extra::olimarCanSwapLineup(0x00, true, false, false, 0, false));
    CHECK(!extra::olimarCanSwapLineup(0x00, false, true, false, 0, false));
    CHECK(!extra::olimarCanSwapLineup(0x00, false, false, true, 0, false));
    CHECK(!extra::olimarCanSwapLineup(0x00, false, false, false, 1, false));
    CHECK(!extra::olimarCanSwapLineup(0x00, false, false, false, 0, true));

    // 15-frame pending latch: holds while blocked, fires on first safe frame, expires after 15 blocked frames.
    extra::OlimarPendingLatch latch;
    latch.clear();
    CHECK_EQ(-1, latch.step(true));
    latch.latch(6); // 2Y + 2P
    for (int f = 0; f < 5; f++)
    {
        CHECK_EQ(-1, latch.step(false));
    }
    CHECK_EQ(6, latch.step(true));
    CHECK_EQ(-1, latch.step(true)); // cleared after execution

    // Expiry after 15 blocked frames.
    latch.latch(13);
    for (int f = 0; f < 15; f++)
    {
        CHECK_EQ(-1, latch.step(false));
    }
    CHECK_EQ(-1, latch.step(true)); // expired
}

TEST(olimar_lab, menu_submenu_visibility_scratch_sync_and_storage_roundtrip)
{
    bootClean();
    u8* block = host::fakes::block();
    storage::attach(block);
    s_fakeOlimarInMatch = false;
    s_fakeActionCalls = 0;
    s_fakeLastAction = 0;
    main::setExtraHooks(&kOlimarTestHooks);

    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    // Without Olimar in match, jumping into P_OLIMAR fails (row 33 hidden/disabled).
    const u8 oliPath[2] = {ui::pages::P_STAGE_CAST, ui::pages::P_OLIMAR};
    CHECK(!ui::menuJump(menu, st, oliPath, 2));

    // With Olimar in match, P_OLIMAR opens cleanly and syncs scratch defaults (21 rows).
    s_fakeOlimarInMatch = true;
    REQUIRE(ui::menuJump(menu, st, oliPath, 2));
    CHECK_EQ(static_cast<int>(ui::pages::P_OLIMAR), ui::currentPage(st));
    CHECK_EQ(21, static_cast<int>(menu.pages[ui::pages::P_OLIMAR]->count));

    const ui::Page& oli = *menu.pages[ui::pages::P_OLIMAR];
    CHECK_STR("Pikmin Maturity", oli.options[0].name);
    CHECK_STR("Start Slot 1", oli.options[1].name);
    CHECK_STR("Slot 1 Stage", oli.options[2].name);
    CHECK_STR("Shuffle on Reset", oli.options[9].name);
    CHECK_STR("Whistle Lead", oli.options[10].name);
    CHECK_STR("D-Pad Mode", oli.options[16].name);
    const char* const* presetLabels = static_cast<const char* const*>(oli.options[17].data);
    for (int p = 0; p < main::kOlimarPresetCount; p++)
    {
        const char* lbl = ui::pages::packedLabelAt(presetLabels, p);
        REQUIRE(lbl != NULL && lbl[0] != '\0');
        CHECK(lbl[0] != TM_UNAVAILABLE_LABEL[0]);
    }
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};

    st.cursor[ui::pages::P_OLIMAR] = 0; // Pikmin Maturity -> Flower (3)
    for (int k = 0; k < 3; k++) ui::menuStep(menu, st, inRight);
    for (int c = 0; c < 5; c++)
    {
        CHECK_EQ(2, extra::olimarResolvedMaturityTarget(main::settings().fighterMechanics, c));
    }

    s_fakeActionCalls = 0;
    s_fakeLastAction = 0;
    st.cursor[ui::pages::P_OLIMAR] = 1; // Start Slot 1 -> Purple (5)
    for (int k = 0; k < 5; k++) ui::menuStep(menu, st, inRight);
    CHECK_EQ(static_cast<int>(main::kStartSlotPurple),
             static_cast<int>(extra::olimarStartSlot(main::settings().fighterMechanics, 0)));
    CHECK_EQ(5, s_fakeActionCalls);
    CHECK_EQ(static_cast<u32>(main::kOlimarApplyStartLineup), s_fakeLastAction);
    CHECK(oli.options[2].enabled != NULL && oli.options[2].enabled());

    st.cursor[ui::pages::P_OLIMAR] = 2; // Slot 1 Stage -> Bud (2)
    for (int k = 0; k < 2; k++) ui::menuStep(menu, st, inRight);
    CHECK_EQ(static_cast<int>(main::kPikminBud),
             static_cast<int>(extra::olimarSlotMaturityRaw(main::settings().fighterMechanics, 0)));
    CHECK_EQ(7, s_fakeActionCalls);

    // Setting Start Slot 2 -> Empty (6) hides Slot 2 Stage (row 4).
    CHECK(oli.options[4].enabled != NULL && oli.options[4].enabled());
    st.cursor[ui::pages::P_OLIMAR] = 3;
    for (int k = 0; k < 6; k++) ui::menuStep(menu, st, inRight);
    CHECK(!oli.options[4].enabled());
    st.cursor[ui::pages::P_OLIMAR] = 3;
    for (int k = 0; k < 6; k++) ui::menuStep(menu, st, inLeft);
    CHECK(oli.options[4].enabled());

    // Editing Whistle Lead / Pull / D-Pad Mode does NOT trigger kOlimarApplyStartLineup respawn.
    int beforeNonLineup = s_fakeActionCalls;
    st.cursor[ui::pages::P_OLIMAR] = 10; // Whistle Lead -> Purple (5)
    for (int k = 0; k < 5; k++) ui::menuStep(menu, st, inRight);
    CHECK_EQ(static_cast<int>(main::kPikminPurple),
             static_cast<int>(extra::olimarWhistleColor(main::settings().fighterMechanics)));
    CHECK_EQ(beforeNonLineup, s_fakeActionCalls);

    st.cursor[ui::pages::P_OLIMAR] = 11; // Pull: Red -> Off (bit 0 cleared -> 0x1E)
    ui::menuStep(menu, st, inA);
    CHECK_EQ(0x1Eu, static_cast<u32>(extra::olimarEffectivePullMask(main::settings().fighterMechanics)));

    st.cursor[ui::pages::P_OLIMAR] = 16; // D-Pad Mode -> B+D-Pad Pluck (1)
    ui::menuStep(menu, st, inRight);
    CHECK_EQ(static_cast<int>(main::kOlimarDpadPluck),
             static_cast<int>(extra::olimarDpadMode(main::settings().fighterMechanics)));

    // Preset D-Up..Right (rows 17..20) stay hidden while D-Pad Mode != Lineup Presets (2).
    CHECK((oli.options[17].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK(oli.options[17].enabled != NULL && !oli.options[17].enabled());
    st.cursor[ui::pages::P_OLIMAR] = 16; // Switch D-Pad Mode 1 -> 2 (Lineup Presets)
    ui::menuStep(menu, st, inRight);
    CHECK_EQ(static_cast<int>(main::kOlimarDpadPresets),
             static_cast<int>(extra::olimarDpadMode(main::settings().fighterMechanics)));
    CHECK(oli.options[17].enabled());
    st.cursor[ui::pages::P_OLIMAR] = 17; // Preset D-Up -> all 16 presets reachable
    for (int k = 0; k < 7; k++) ui::menuStep(menu, st, inRight);
    CHECK_EQ(7, static_cast<int>(extra::olimarDpadPreset(main::settings().fighterMechanics, extra::kOliDirUp)));
    for (int k = 7; k < 15; k++) ui::menuStep(menu, st, inRight);
    CHECK_EQ(15, static_cast<int>(extra::olimarDpadPreset(main::settings().fighterMechanics, extra::kOliDirUp)));
    for (int k = 15; k > 6; k--) ui::menuStep(menu, st, inLeft);
    CHECK_EQ(6, static_cast<int>(extra::olimarDpadPreset(main::settings().fighterMechanics, extra::kOliDirUp)));
    st.cursor[ui::pages::P_OLIMAR] = 16; // Switch back to B+D-Pad Pluck (1); preset values persist
    ui::menuStep(menu, st, inLeft);
    CHECK(!oli.options[17].enabled());

    // Re-entering P_OLIMAR within the same session re-syncs scratch mirrors from live bit-packed Settings.
    memset(ui::menuScratch(), 0, ui::kScratchBytes);
    REQUIRE(ui::menuJump(menu, st, oliPath, 2));
    const ui::pages::OlimarMenuState* oms = ui::pages::olimarMenuState();
    CHECK_EQ(static_cast<int>(main::kOlimarDpadPluck), static_cast<int>(oms->dpadMode));
    CHECK_EQ(static_cast<int>(main::kPikminPurple), static_cast<int>(oms->whistleColor));
    CHECK_EQ(static_cast<int>(main::kPikminFlower), static_cast<int>(oms->allMaturity));
    CHECK_EQ(static_cast<int>(main::kStartSlotPurple), static_cast<int>(oms->startSlot[0]));
    CHECK_EQ(static_cast<int>(main::kPikminBud), static_cast<int>(oms->slotMat[0]));
    CHECK_EQ(6, static_cast<int>(oms->dpadPreset[0]));

    // Close menu and reboot: FighterMechanics is session-only so Olimar overrides reset cleanly to defaults.
    storage::settingsMenuClosed();
    for (int i = 0; i < 4; i++)
    {
        storage::onRender(host::fakes::match());
    }
    storage::detach();

    memset(block, 0, iface::kSettingsBlockSize);
    memset(ui::menuScratch(), 0, ui::kScratchBytes);
    main::loadSettings(block);
    storage::attach(block);
    const main::FighterMechanicsSettings& loaded = main::settings().fighterMechanics;
    CHECK_EQ(static_cast<int>(main::kOlimarDpadOff), static_cast<int>(extra::olimarDpadMode(loaded)));
    CHECK_EQ(static_cast<u32>(main::kOlimarPullPoolAll), static_cast<u32>(extra::olimarEffectivePullMask(loaded)));
    CHECK_EQ(static_cast<int>(main::kPikminDefault), static_cast<int>(extra::olimarWhistleColor(loaded)));
    CHECK_EQ(-1, extra::olimarResolvedMaturityTarget(loaded, extra::kOliColorRed));
    CHECK_EQ(static_cast<int>(main::kStartSlotDefault), static_cast<int>(extra::olimarStartSlot(loaded, 0)));
    CHECK_EQ(0, static_cast<int>(extra::olimarDpadPreset(loaded, extra::kOliDirUp)));
    CHECK_EQ(static_cast<int>(oli.count), 21);

    storage::detach();
    main::setExtraHooks(NULL);
}

TEST(olimar_lab, legacy_olimar_pikmin_migration_and_page_reset)
{
    bootClean();
    s_fakeOlimarInMatch = true;
    s_fakeRngApplyCalls = 0;
    main::setExtraHooks(&kOlimarTestHooks);

    // 3A: Pre-B4-A 25-byte save has olimarPikmin = Blue (3) and default pull pool 0x1F.
    // sanitizeSettings() (called on load) migrates it into olimarPullAndWhistle
    // bit 2 (Blue only = 0x04) and retires olimarPikmin = 0, while entering P_OLIMAR
    // (olimarSyncFromSettings) stays strictly read-only on Settings (J9).
    main::FighterMechanicsSettings& fm = main::settings().fighterMechanics;
    fm.olimarPikmin = main::kPikminBlue;
    fm.olimarPullAndWhistle = main::kOlimarPullPoolAll;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(static_cast<u32>(1u << extra::kOliColorBlue), static_cast<u32>(extra::olimarRawPullMask(fm)));
    CHECK_EQ(static_cast<int>(main::kPikminDefault), static_cast<int>(fm.olimarPikmin));

    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    main::Settings snapBeforeOpen = main::settings();
    const u8 oliPath[2] = {ui::pages::P_STAGE_CAST, ui::pages::P_OLIMAR};
    REQUIRE(ui::menuJump(menu, st, oliPath, 2));
    CHECK_EQ(0, memcmp(&snapBeforeOpen, &main::settings(), sizeof(main::Settings)));

    // Also verify zero-initialized raw pull mask migrates identically on sanitize.
    fm.olimarPikmin = main::kPikminPurple;
    fm.olimarPullAndWhistle = 0u;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(static_cast<u32>(1u << extra::kOliColorPurple), static_cast<u32>(extra::olimarRawPullMask(fm)));
    CHECK_EQ(static_cast<int>(main::kPikminDefault), static_cast<int>(fm.olimarPikmin));

    // 3B: Mutate all 22 Olimar settings and verify explicit Reset All Lab Settings (main::resetSettings)
    // resets all of them cleanly and re-syncs scratch mirrors.
    fm.olimarPikmin = main::kPikminRed;
    fm.olimarMaturity = main::kPikminFlower;
    extra::olimarSetRawPullMask(fm, 0x05u);
    extra::olimarSetWhistleColor(fm, main::kPikminYellow);
    extra::olimarSetDpadMode(fm, main::kOlimarDpadPresets);
    for (int c = 0; c < extra::kOliColorCount; c++)
    {
        extra::olimarSetColorMaturityRaw(fm, c, main::kPikminBud);
    }
    for (int i = 0; i < 4; i++)
    {
        extra::olimarSetStartSlot(fm, i, static_cast<u8>(i + 1));
        extra::olimarSetSlotMaturityRaw(fm, i, main::kPikminFlower);
        extra::olimarSetDpadPreset(fm, i, static_cast<u8>(i + 2));
    }
    ui::pages::olimarSyncFromSettings();

    main::resetSettings();
    ui::pages::olimarSyncFromSettings();
    CHECK_EQ(0, static_cast<int>(fm.olimarPikmin));
    CHECK_EQ(0, static_cast<int>(fm.olimarMaturity));
    CHECK_EQ(static_cast<u32>(main::kOlimarPullPoolAll), static_cast<u32>(fm.olimarPullAndWhistle));
    CHECK_EQ(0u, static_cast<u32>(fm.olimarColorMatAndMode));
    CHECK_EQ(0u, static_cast<u32>(fm.olimarStartLineup));
    CHECK_EQ(0u, static_cast<u32>(fm.olimarDpadPresets));

    const ui::pages::OlimarMenuState* oms = ui::pages::olimarMenuState();
    CHECK_EQ(0, static_cast<int>(oms->dpadMode));
    CHECK_EQ(0, static_cast<int>(oms->whistleColor));
    CHECK_EQ(0, static_cast<int>(oms->allMaturity));
    for (int i = 0; i < 4; i++)
    {
        CHECK_EQ(0, static_cast<int>(oms->slotMat[i]));
        CHECK_EQ(0, static_cast<int>(oms->startSlot[i]));
        CHECK_EQ(0, static_cast<int>(oms->dpadPreset[i]));
    }

    main::setExtraHooks(NULL);
}

TEST(olimar_lab, menu_scratch_regions_are_disjoint_and_olimar_preserves_btt_and_scenario_ext)
{
    struct Region {
        const char* name;
        u32 start;
        u32 size;
    };
    const Region regions[] = {
        {"FrameEditCopy", 0u, static_cast<u32>(sizeof(ui::pages::FrameEditCopy))},
        {"FighterSwap", ui::pages::kFighterSwapScratchOffset, static_cast<u32>(sizeof(ui::pages::FighterSwapMenuState))},
        {"ShieldSize", ui::kShieldSizeScratchOffset, 1u},
        {"CtrlBy", ui::kCtrlByScratchOffset, 1u},
        {"Scenario", ui::pages::kScenarioScratchOffset, static_cast<u32>(sizeof(ui::pages::ScenarioMenuState))},
        {"Practice", ui::pages::kPracticeScratchOffset, static_cast<u32>(sizeof(ui::pages::PracticeMenuState))},
        {"LedgeDismiss", ui::kLedgeDismissScratchOffset, 1u},
        {"DiPickActive", ui::kDiPickActiveScratchOffset, 1u},
        {"CounterMode", ui::kCounterModeScratchOffset, 1u},
        {"ComboReset", ui::kComboResetScratchOffset, 1u},
        {"BttMode", ui::kBttModeScratchOffset, 1u},
        {"BttCamera", ui::kBttCameraScratchOffset, 1u},
        {"RecAfterPlay", ui::kRecAfterPlayScratchOffset, 1u},
        {"PsMove", ui::kPsMoveScratchOffset, 1u},
        {"ScenarioExt", ui::pages::kScenarioExtScratchOffset, static_cast<u32>(sizeof(ui::pages::ScenarioExtMenuState))},
        {"Olimar", ui::kOlimarScratchOffset, static_cast<u32>(sizeof(ui::pages::OlimarMenuState))},
        {"OsdPos", ui::kOsdPosScratchOffset, 1u},
        {"CpuRecovery", ui::kCpuRecoveryScratchOffset, 1u},
        {"CpuControl", ui::kCpuControlScratchOffset, 1u},
        {"CpuShieldTiming", ui::kCpuShieldTimingScratchOffset, 1u},
        {"ScenarioAux", ui::kScenarioAuxScratchOffset, 8u},
    };
    const u32 n = static_cast<u32>(sizeof(regions) / sizeof(regions[0]));
    for (u32 i = 0; i < n; i++)
    {
        CHECK(regions[i].start + regions[i].size <= ui::kScratchBytes);
        for (u32 j = i + 1; j < n; j++)
        {
            bool disjoint = (regions[i].start + regions[i].size <= regions[j].start)
                            || (regions[j].start + regions[j].size <= regions[i].start);
            CHECK(disjoint);
        }
    }

    // Mutating OlimarMenuState via olimarSyncFromSettings must not touch BTT or ScenarioExt bytes.
    bootClean();
    u8* scratch = ui::menuScratch();
    memset(scratch, 0, ui::kScratchBytes);
    scratch[ui::kBttModeScratchOffset] = 2u;
    scratch[ui::kBttCameraScratchOffset] = 1u;
    scratch[ui::kRecAfterPlayScratchOffset] = 3u;
    scratch[ui::kPsMoveScratchOffset] = 1u;
    ui::pages::ScenarioExtMenuState* ext = ui::pages::scenarioExtMenuState();
    ext->leniency = 2u;
    ext->sdiPreset = 4u;
    ext->grabMixup = 2u;

    main::FighterMechanicsSettings& fm = main::settings().fighterMechanics;
    extra::olimarSetDpadMode(fm, main::kOlimarDpadPresets);
    extra::olimarSetWhistleColor(fm, main::kPikminPurple);
    for (int i = 0; i < 4; i++)
    {
        extra::olimarSetStartSlot(fm, i, static_cast<u8>(i + 1));
        extra::olimarSetDpadPreset(fm, i, static_cast<u8>(i + 5));
    }
    ui::pages::olimarSyncFromSettings();

    CHECK_EQ(2u, static_cast<u32>(scratch[ui::kBttModeScratchOffset]));
    CHECK_EQ(1u, static_cast<u32>(scratch[ui::kBttCameraScratchOffset]));
    CHECK_EQ(3u, static_cast<u32>(scratch[ui::kRecAfterPlayScratchOffset]));
    CHECK_EQ(1u, static_cast<u32>(scratch[ui::kPsMoveScratchOffset]));
    CHECK_EQ(2u, static_cast<u32>(ext->leniency));
    CHECK_EQ(4u, static_cast<u32>(ext->sdiPreset));
    CHECK_EQ(2u, static_cast<u32>(ext->grabMixup));
}

TEST(olimar_lab, shuffle_maturity_color_matching_and_clear_policy)
{
    // Non-uniform per-color maturity stamps by Pikmin color rather than List 0 index,
    // even when List 0 order differs from shuffleSpec order or has partial Default (-1) slots.
    const s8 specColors[4] = {extra::kOliColorRed, extra::kOliColorYellow, extra::kOliColorBlue, extra::kOliColorPurple};
    const s8 specMat[4] = {2, -1, 0, 1}; // Red=Flower, Yellow=Default, Blue=Leaf, Purple=Bud
    const s8 liveReordered[4] = {extra::kOliColorPurple, extra::kOliColorBlue, extra::kOliColorRed, extra::kOliColorYellow};
    s8 out[4];
    CHECK(extra::olimarMatchShuffleMaturities(specColors, specMat, liveReordered, 4, out));
    CHECK_EQ(1, static_cast<int>(out[0]));  // Purple -> Bud
    CHECK_EQ(0, static_cast<int>(out[1]));  // Blue   -> Leaf
    CHECK_EQ(2, static_cast<int>(out[2]));  // Red    -> Flower
    CHECK_EQ(-1, static_cast<int>(out[3])); // Yellow -> Default

    // Duplicate colors with distinct random maturities match each slot uniquely.
    const s8 dupColors[4] = {extra::kOliColorRed, extra::kOliColorRed, extra::kOliColorWhite, extra::kOliColorPurple};
    const s8 dupMat[4] = {0, 2, 1, 2};
    const s8 liveDup[4] = {extra::kOliColorPurple, extra::kOliColorRed, extra::kOliColorWhite, extra::kOliColorRed};
    CHECK(extra::olimarMatchShuffleMaturities(dupColors, dupMat, liveDup, 4, out));
    CHECK_EQ(2, static_cast<int>(out[0])); // Purple -> 2
    CHECK_EQ(0, static_cast<int>(out[1])); // 1st Red -> 0
    CHECK_EQ(1, static_cast<int>(out[2])); // White -> 1
    CHECK_EQ(2, static_cast<int>(out[3])); // 2nd Red -> 2

    // Fewer than 4 live Pikmin does not claim full stamp completion.
    CHECK(!extra::olimarMatchShuffleMaturities(specColors, specMat, liveReordered, 3, out));

    // Uniform helper & clear policy:
    // - General Lab (keepUniformLock = false): clears when Shuffle is disabled OR once stamped
    //   after swap (including uniform maturities so later menu/default edits take effect).
    // - Character Training (keepUniformLock = true): keeps uniform drill maturity locked, clears mixed.
    const s8 uniMat[4] = {2, 2, 2, 2};
    CHECK(extra::olimarShuffleMaturityIsUniform(uniMat));
    CHECK(!extra::olimarShuffleMaturityIsUniform(specMat));

    CHECK(extra::olimarShouldClearShuffleMaturity(true, false, true, false, false));  // Lab: Shuffle disabled -> clear
    CHECK(!extra::olimarShouldClearShuffleMaturity(true, false, true, true, false));  // Lab: swap still pending -> wait
    CHECK(extra::olimarShouldClearShuffleMaturity(false, true, true, true, false));   // Lab: uniform stamped -> clear
    CHECK(extra::olimarShouldClearShuffleMaturity(false, true, false, true, false));  // Lab: mixed stamped -> clear
    CHECK(!extra::olimarShouldClearShuffleMaturity(false, true, true, false, true));  // Char drill: uniform stays locked
    CHECK(extra::olimarShouldClearShuffleMaturity(false, true, false, false, true));  // Char drill: mixed clears

    // kOlimarSavestateLoaded clears pending shuffle and shuffle maturity cleanly.
    g_ftCommonDataAccesser.reset();
    bootClean();
    extra::olimarLabAttach();
    const u8 reqLineup[4] = {0, 1, 2, 4};
    const s8 reqMat[4] = {2, 2, 2, 2};
    extra::olimarLabRequestShuffledLineup(0, reqLineup, reqMat);
    extra::olimarLabAction(main::kOlimarSavestateLoaded, 0u, 0u);
    extra::olimarLabAction(main::kOlimarApplyStartLineup, 0u, 0u);
    extra::olimarLabDetach();

    // Combo Lab exposes Olimar > directly on Tab 0, hidden unless Olimar is in the match.
    s_fakeOlimarInMatch = false;
    main::setExtraHooks(&kOlimarTestHooks);
    REQUIRE(extra::curatedMenuInstall(extra::kCurModeComboLab, NULL));
    const ui::MenuDef& cmenu = ui::labMenu();
    const ui::Page* cmain = cmenu.pages[extra::kCurPageMain];
    REQUIRE(cmain != NULL);
    int oliRow = -1;
    for (int i = 0; i < cmain->count; i++)
    {
        if (cmain->options[i].kind == ui::kKindMenu && cmain->options[i].max == ui::pages::P_OLIMAR)
        {
            oliRow = i;
            break;
        }
    }
    REQUIRE(oliRow >= 0);
    CHECK_STR("Olimar", cmain->options[oliRow].name);
    CHECK((cmain->options[oliRow].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK(cmain->options[oliRow].enabled != NULL && !cmain->options[oliRow].enabled());
    s_fakeOlimarInMatch = true;
    CHECK(cmain->options[oliRow].enabled());
    extra::curatedMenuUninstall();
    main::setExtraHooks(NULL);
}

TEST(olimar_lab, random_maturity_sanitize_resolution_and_menu_shuffle)
{
    // 1. kPikminRandom (4) survives olimarSanitizeSettings, while >= 5 clamps to 0.
    //    olimarResolvedMaturityTarget returns -1 (never invalid stage 3) and
    //    olimarEffectiveColorMaturityChoice returns kPikminRandom (4) for menu sync.
    main::FighterMechanicsSettings fm;
    memset(&fm, 0, sizeof(fm));
    fm.olimarPullAndWhistle = main::kOlimarPullPoolAll;
    fm.olimarMaturity = main::kPikminRandom;
    extra::olimarSanitizeSettings(fm);
    CHECK_EQ(static_cast<int>(main::kPikminRandom), static_cast<int>(fm.olimarMaturity));
    CHECK(extra::olimarHasRandomMaturity(fm));
    CHECK(!extra::olimarHasAnyMaturityLock(fm));
    for (int c = 0; c < extra::kOliColorCount; c++)
    {
        CHECK_EQ(-1, extra::olimarResolvedMaturityTarget(fm, c));
        CHECK_EQ(static_cast<int>(main::kPikminRandom),
                 static_cast<int>(extra::olimarEffectiveColorMaturityChoice(fm, c)));
    }
    fm.olimarMaturity = main::kOlimarGlobalMaturityCount;
    extra::olimarSanitizeSettings(fm);
    CHECK_EQ(0, static_cast<int>(fm.olimarMaturity));

    // 2. olimarResolveLineupMaturities respects explicit Slot 1..4 Stage, skips Empty slots,
    //    and independently rolls Leaf/Bud/Flower (0..2) for Default slots under kPikminRandom.
    memset(&fm, 0, sizeof(fm));
    fm.olimarPullAndWhistle = main::kOlimarPullPoolAll;
    fm.olimarMaturity = main::kPikminRandom;
    extra::olimarSetStartSlot(fm, 0, main::kStartSlotPurple);
    extra::olimarSetSlotMaturityRaw(fm, 0, main::kPikminFlower); // Explicit Flower on Slot 1
    extra::olimarSetStartSlot(fm, 1, main::kStartSlotEmpty);     // Empty skipped
    extra::olimarSetStartSlot(fm, 2, main::kStartSlotPurple);    // Default stage -> random
    extra::olimarSetStartSlot(fm, 3, main::kStartSlotYellow);    // Default stage -> random
    extra::OlimarLineupSpec spec;
    extra::olimarResolveStartLineup(fm, spec);
    CHECK_EQ(3u, static_cast<unsigned>(spec.count));
    u8 seenStages = 0u;
    bool sawDistinct = false;
    for (u32 s = 1u; s <= 40u; s++)
    {
        s8 mats[4], mats2[4];
        extra::olimarResolveLineupMaturities(fm, spec.count, s * 2654435761u, mats);
        extra::olimarResolveLineupMaturities(fm, spec.count, s * 2654435761u, mats2);
        CHECK_EQ(2, static_cast<int>(mats[0]));  // Slot 1 locked Flower
        CHECK_EQ(-1, static_cast<int>(mats[3])); // Unused 4th slot stays -1
        for (int i = 0; i < 4; i++) CHECK_EQ(mats[i], mats2[i]);
        CHECK(mats[1] >= 0 && mats[1] <= 2);
        CHECK(mats[2] >= 0 && mats[2] <= 2);
        seenStages |= static_cast<u8>((1u << mats[1]) | (1u << mats[2]));
        if (mats[1] != mats[2]) sawDistinct = true;
    }
    CHECK_EQ(0x07u, seenStages);
    CHECK(sawDistinct);

    // 3. P_OLIMAR menu: Row 0 steps 0..4 (Default..Random), entering & leaving Random fires
    //    kOlimarApplyStartLineup, Slot 1..4 Stage stays capped at 0..3, Shuffle on Reset is
    //    unconditionally enabled, and toggling Shuffle on Reset fires kOlimarApplyStartLineup.
    bootClean();
    u8* block = host::fakes::block();
    storage::attach(block);
    s_fakeOlimarInMatch = true;
    s_fakeActionCalls = 0;
    s_fakeLastAction = 0;
    main::setExtraHooks(&kOlimarTestHooks);

    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    const u8 oliPath[] = {ui::pages::P_STAGE_CAST, ui::pages::P_OLIMAR};
    REQUIRE(ui::menuJump(menu, st, oliPath, 2));
    const ui::Page& oli = *menu.pages[ui::pages::P_OLIMAR];
    CHECK_EQ(4, static_cast<int>(oli.options[0].max));  // Default/Leaf/Bud/Flower/Random (0..4)
    CHECK_EQ(3, static_cast<int>(oli.options[2].max));  // Slot 1 Stage stays 2-bit (0..3)
    CHECK_EQ(0, static_cast<int>(oli.options[9].flags & ui::kFlagHideWhenDisabled));
    CHECK(oli.options[9].enabled == NULL);              // Shuffle on Reset visible everywhere

    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};

    st.cursor[ui::pages::P_OLIMAR] = 0;
    for (int k = 0; k < 3; k++) ui::menuStep(menu, st, inRight); // Default -> Flower (3)
    CHECK_EQ(0, s_fakeActionCalls); // Fixed Leaf/Bud/Flower does not respawn Pikmin
    ui::menuStep(menu, st, inRight); // Flower -> Random (4)
    CHECK_EQ(static_cast<int>(main::kPikminRandom),
             static_cast<int>(main::settings().fighterMechanics.olimarMaturity));
    CHECK_EQ(1, s_fakeActionCalls);
    CHECK_EQ(static_cast<u32>(main::kOlimarApplyStartLineup), s_fakeLastAction);

    // Re-entering P_OLIMAR syncs Random (4) back into scratch allMaturity.
    memset(ui::menuScratch(), 0, ui::kScratchBytes);
    REQUIRE(ui::menuJump(menu, st, oliPath, 2));
    CHECK_EQ(static_cast<int>(main::kPikminRandom), static_cast<int>(ui::pages::olimarMenuState()->allMaturity));

    // Leaving Random -> Flower also triggers kOlimarApplyStartLineup to drop per-rep random locks.
    st.cursor[ui::pages::P_OLIMAR] = 0;
    ui::menuStep(menu, st, inLeft);
    CHECK_EQ(static_cast<int>(main::kPikminFlower),
             static_cast<int>(main::settings().fighterMechanics.olimarMaturity));
    CHECK_EQ(2, s_fakeActionCalls);

    // Toggling Shuffle on Reset -> On fires kOlimarApplyStartLineup.
    st.cursor[ui::pages::P_OLIMAR] = 9;
    ui::menuStep(menu, st, inA);
    CHECK_EQ(1, static_cast<int>(main::settings().fighterKits.olimarShuffleOnReset));
    CHECK_EQ(3, s_fakeActionCalls);
    CHECK_EQ(static_cast<u32>(main::kOlimarApplyStartLineup), s_fakeLastAction);

    // Runtime olimarLabAction(kOlimarApplyStartLineup) handles local shuffle when Shuffle on Reset is On.
    g_ftCommonDataAccesser.reset();
    extra::olimarLabAttach();
    main::settings().fighterMechanics.olimarMaturity = main::kPikminRandom;
    extra::olimarLabAction(main::kOlimarApplyStartLineup, 0u, 0u);
    main::settings().fighterKits.olimarShuffleOnReset = 0u;
    extra::olimarLabAction(main::kOlimarApplyStartLineup, 0u, 0u);
    extra::olimarLabDetach();

    storage::detach();
    main::setExtraHooks(NULL);
}
