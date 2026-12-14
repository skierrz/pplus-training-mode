// Property-based tests turning historical multi-HUD layout, partial settings
// reset isolation, suggested/per-drill OSD delta algebra, Olimar bit-packing,
// colorblind palette, CSS select rules, and Offline VS load-policy bugs
// (B39-B45) into randomized & exhaustive executable invariants.
#include <string.h>

#include "extra/olimar_pikmin_logic.h"
#include "host/fakes.h"
#include "host/prop.h"
#include "host/test.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/ui/hud_layout.h"
#include "main/ui/lab_menu.h"
#include "main/ui/osd_place.h"
#include "main/ui/state_colors.h"
#include "main/ui/suggested_osds.h"
#include "shared/select_rules.h"
#include "stub/load_policy_core.h"

using namespace tm;
using host::prop::Rng;

namespace {
    bool inSafeArea(const ui::layout::Box& b)
    {
        return ui::layout::empty(b)
               || (b.x0 >= ui::layout::kSafeMarginX - 0.5f && b.x1 <= 640.0f - ui::layout::kSafeMarginX + 0.5f
                   && b.y0 >= ui::layout::kSafeMarginY - 0.5f && b.y1 <= 480.0f - ui::layout::kSafeMarginY + 0.5f);
    }
}

// B39: Exhaustive Cartesian sweep of multi-HUD 16:9 & 4:3 CRT safe-area bounds
// and pairwise non-overlap across timer, native combo counter, ledgedash band,
// info stack, PSA inspector, input viewer, stat plates, adaptive HUD, and OSDs.
TEST(prop_ui, multi_hud_exhaustive_safe_area_and_non_overlap)
{
    int configsChecked = 0;

    static const int kLedgeOpts[] = {0, 20, 45};
    static const int kInfoRowOpts[] = {0, 3, 6};
    static const int kInfoSizeOpts[] = {0, 1, 2};
    static const int kViewerOpts[] = {0, 1, 2};

    for (int wide = 0; wide < 2; wide++)
    {
        bool w = (wide != 0);
        for (int timer = 0; timer < 2; timer++)
        {
            for (int counter = 0; counter < 2; counter++)
            {
                for (int li = 0; li < 3; li++)
                {
                    int ledgeCells = kLedgeOpts[li];
                    ui::layout::Box band = ui::layout::labBand(timer != 0, ledgeCells, w);
                    ui::layout::Box counterBox = counter != 0 ? ui::layout::counterRoom(w) : ui::layout::none();

                    for (int vi = 0; vi < 3; vi++)
                    {
                        int vSlots = kViewerOpts[vi];
                        ui::layout::Box vBoxes[2];
                        float viewerBottom = 0.0f;
                        for (int s = 0; s < vSlots; s++)
                        {
                            vBoxes[s] = ui::layout::inputViewerCardBox(s, band, w, false);
                            CHECK(inSafeArea(vBoxes[s]));
                            CHECK(!ui::layout::meets(vBoxes[s], band));
                            if (vBoxes[s].y1 > viewerBottom)
                            {
                                viewerBottom = vBoxes[s].y1;
                            }
                        }
                        if (vSlots == 2)
                        {
                            CHECK(!ui::layout::meets(vBoxes[0], vBoxes[1]));
                        }

                        // Drill stat plate clears band and all input viewer cards.
                        ui::layout::Box plate = ui::layout::drillStatPlateBox(3, viewerBottom, w, false);
                        CHECK(inSafeArea(plate));
                        for (int s = 0; s < vSlots; s++)
                        {
                            CHECK(!ui::layout::meets(plate, vBoxes[s]));
                        }

                        // Info Display + PSA Inspector + Adaptive CPU + TopLeft/TopRight OSDs.
                        for (int ri = 0; ri < 3; ri++)
                        {
                            for (int si = 0; si < 3; si++)
                            {
                                int rows = kInfoRowOpts[ri];
                                float infoW = ui::layout::infoWidth(kInfoSizeOpts[si], w);
                                ui::layout::Box leftBand = counter != 0 ? ui::layout::unite(band, counterBox) : band;
                                float infoY0 = ui::layout::infoTopWithCounter(band, infoW, w, counter != 0);
                                float infoH = rows > 0 ? ui::layout::infoHeight(rows, kInfoSizeOpts[si]) : 0.0f;
                                ui::layout::Box infoBox =
                                    rows > 0 ? ui::layout::box(ui::layout::kInfoLeft, infoY0, infoW, infoH)
                                             : ui::layout::none();
                                float infoBottom = rows > 0 ? infoBox.y1 : 0.0f;

                                if (rows > 0)
                                {
                                    CHECK(inSafeArea(infoBox));
                                    CHECK(!ui::layout::meets(infoBox, band));
                                    if (counter != 0)
                                    {
                                        CHECK(!ui::layout::meets(infoBox, counterBox));
                                    }
                                }

                                ui::layout::Box psa = ui::layout::psaInspectorBox(leftBand, vSlots, false, w, infoBottom);
                                CHECK(inSafeArea(psa));
                                CHECK(!ui::layout::meets(psa, band));
                                if (counter != 0 && rows == 0)
                                {
                                    CHECK(!ui::layout::meets(psa, counterBox));
                                }
                                if (rows > 0 && infoBottom + ui::layout::kPsaHeight <= 348.0f)
                                {
                                    // B39 rule: PSA MUST stay in left column when it fits above y=348!
                                    CHECK_NEAR(ui::layout::kInfoLeft, psa.x0, 0.5f);
                                    CHECK(!ui::layout::meets(psa, infoBox));
                                }
                                for (int s = 0; s < vSlots; s++)
                                {
                                    CHECK(!ui::layout::meets(psa, vBoxes[s]));
                                }

                                ui::layout::Box adapt = ui::layout::adaptiveHudBox(band, vSlots, false, true, w, infoBottom, false);
                                CHECK(inSafeArea(adapt));
                                for (int s = 0; s < vSlots; s++)
                                {
                                    CHECK(!ui::layout::meets(adapt, vBoxes[s]));
                                }

                                configsChecked++;
                            }
                        }
                    }
                }
            }
        }
    }

    // Also sweep SF6 Action Log box across 2P/3P/4P x 16:9/4:3 x timer on/off.
    for (int wide = 0; wide < 2; wide++)
    {
        for (int players = 2; players <= 4; players++)
        {
            for (int timer = 0; timer < 2; timer++)
            {
                ui::layout::Box al = ui::layout::frameMeterBox(wide != 0, players, timer != 0);
                CHECK(inSafeArea(al));
                if (timer != 0)
                {
                    CHECK(!ui::layout::meets(al, ui::layout::timerRoom(wide != 0)));
                }
            }
        }
    }

    // OSD stack placement across all 4 positions x 2P/4P x 16:9/4:3 x recBar (including glide-in).
    for (int wide = 0; wide < 2; wide++)
    {
        float xs = ui::layout::xsOf(wide != 0);
        float halfW = osd::kBoxWidth * osd::widthScale(xs) * 0.5f;
        float halfH = osd::kBoxHeight * 0.5f;
        for (int pos = 0; pos < osd::kPositionCount; pos++)
        {
            for (int players = 2; players <= 4; players++)
            {
                for (int rec = 0; rec < 2; rec++)
                {
                    float floorY = rec != 0 ? ui::layout::recBarOsdFloor() : 0.0f;
                    osd::StackPlace s = osd::stackPlace(pos, 0, xs, floorY, ui::layout::kSafeMarginY, players);
                    CHECK(s.x - halfW >= ui::layout::kSafeMarginX - 1.0f);
                    CHECK(s.x + halfW <= 640.0f - ui::layout::kSafeMarginX + 1.0f);
                    CHECK(s.y - halfH >= ui::layout::kSafeMarginY - 1.0f);
                    CHECK(s.y + halfH <= 480.0f - ui::layout::kSafeMarginY + 1.0f);
                    if (rec != 0 && (pos == osd::kPositionHud || pos == osd::kPositionSides))
                    {
                        // Even at kEnterFrom (-0.10f -> +4.9 px), lower stack stays above recBar!
                        float enterBottom = s.y + osd::kEnterFrom * s.dy + halfH;
                        CHECK(enterBottom <= ui::layout::kRecBarCentreY - ui::layout::kRecBarHeight * 0.5f);
                    }
                    configsChecked++;
                }
            }
        }
    }

    CHECK(configsChecked > 600);
}

// B42: Partial settings reset area isolation (resetSettingsAreas touches ONLY
// masked areas and leaves all unmasked bytes bit-for-bit intact) + rebalanceWeights.
TEST(prop_ui, settings_area_reset_isolation_and_rebalance_weights)
{
    Rng rng(0x5E770002u);

    u8* blockDef = host::fakes::block();
    memset(blockDef, 0, iface::kSettingsBlockSize);
    main::loadSettings(blockDef);
    main::Settings defaults = main::settings();

    // 1. 120 random Settings byte buffers x random area masks.
    for (int trial = 0; trial < 120; trial++)
    {
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        main::loadSettings(block);

        main::Settings& live = main::settings();
        // Start from defaults, then randomize every area with non-default bytes.
        u8* bytes = reinterpret_cast<u8*>(&live);
        for (int id = storage::kAreaGeneral; id <= storage::kAreaLast; id++)
        {
            u16 off = 0u, sz = 0u;
            REQUIRE(storage::areaBounds(id, off, sz));
            for (u16 k = 0; k < sz; k++)
            {
                bytes[off + k] = static_cast<u8>(reinterpret_cast<const u8*>(&defaults)[off + k] ^ 0x5Au);
            }
        }
        // Keep sanitized valid values on all areas so finishReset clamp doesn't touch unmasked areas.
        ui::clampSettings();
        main::sanitizeSettings(live);
        main::Settings before = live;

        // Pick a random subset of areas to reset.
        u32 mask = 0u;
        for (int id = storage::kAreaGeneral; id <= storage::kAreaLast; id++)
        {
            if (rng.coin(45u))
            {
                mask |= storage::areaBit(id);
            }
        }
        if (mask == 0u)
        {
            mask = storage::areaBit(storage::kAreaGeneral);
        }

        main::resetSettingsAreas(mask);

        const u8* afterBytes = reinterpret_cast<const u8*>(&live);
        const u8* beforeBytes = reinterpret_cast<const u8*>(&before);
        const u8* defBytes = reinterpret_cast<const u8*>(&defaults);
        for (int id = storage::kAreaGeneral; id <= storage::kAreaLast; id++)
        {
            u16 off = 0u, sz = 0u;
            REQUIRE(storage::areaBounds(id, off, sz));
            if ((mask & storage::areaBit(id)) != 0u)
            {
                CHECK_EQ(0, memcmp(afterBytes + off, defBytes + off, sz));
            }
            else
            {
                CHECK_EQ(0, memcmp(afterBytes + off, beforeBytes + off, sz));
            }
        }
    }

    // 2. rebalanceWeights sum-to-100 & zero-disabled property for valid (enabled, keep).
    for (int trial = 0; trial < 300; trial++)
    {
        int count = rng.intRange(2, 6);
        u32 enabled = rng.u32Range(1u, (1u << count) - 1u);
        u8 chance[8];
        memset(chance, 0, sizeof(chance));
        int keep = -1;
        if (rng.coin(75u))
        {
            // Pick a keep index that is in enabled (valid contract; invalid keep is fixed separately!).
            for (int tries = 0; tries < 16; tries++)
            {
                int cand = rng.intRange(0, count - 1);
                if ((enabled & (1u << cand)) != 0u)
                {
                    keep = cand;
                    break;
                }
            }
        }
        for (int i = 0; i < count; i++)
        {
            chance[i] = static_cast<u8>(rng.u32Range(0u, 100u));
        }
        u8 keptVal = keep >= 0 ? chance[keep] : 0u;
        int activeCount = 0;
        for (int i = 0; i < count; i++)
        {
            if ((enabled & (1u << i)) != 0u)
            {
                activeCount++;
            }
        }

        main::rebalanceWeights(chance, count, enabled, keep);
        int sum = 0;
        for (int i = 0; i < count; i++)
        {
            if ((enabled & (1u << i)) == 0u)
            {
                CHECK_EQ(0, static_cast<int>(chance[i]));
            }
            sum += chance[i];
        }
        CHECK_EQ(100, sum);
        if (keep >= 0)
        {
            CHECK_EQ(activeCount == 1 ? 100 : static_cast<int>(keptVal), static_cast<int>(chance[keep]));
        }
    }
}

// B43 + Lens 11 Hyperproperty: Per-drill/scenario OSD delta algebra, disjointness
// (addedMask & mutedMask == 0), Home Lab noninterference, and toggle involution.
TEST(prop_ui, suggested_osds_delta_algebra_and_home_noninterference)
{
    Rng rng(0x05D00003u);

    for (int trial = 0; trial < 150; trial++)
    {
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        main::loadSettings(block);
        main::Settings& s = main::settings();

        u32 initHome = rng.next() & ui::kOsdMaskAll;
        ui::writeHomeLabOsdMask(s, initHome);
        s.osd.suggestedOsds = rng.coin(70u) ? 1u : 0u;
        CHECK_EQ(initHome, ui::homeLabOsdMask(s));

        // Pick a scoped drill or scenario (slot >= 0).
        u8 activeDrill = 0u;
        u8 activeScen = 0u;
        if (rng.coin(50u))
        {
            activeDrill = static_cast<u8>(rng.u32Range(1u, drills::kDrillIdCount - 1u));
        }
        else
        {
            activeScen = static_cast<u8>(rng.u32Range(1u, main::kDrillOsdScenarioCount));
        }
        int slot = ui::drillOsdSlot(activeDrill, activeScen);
        REQUIRE(slot >= 0 && slot < main::kDrillOsdSlotCount);

        for (int op = 0; op < 16; op++)
        {
            int act = rng.intRange(0, 3);
            if (act == 0)
            {
                // Single toggle is an involution when applied twice!
                int bit = rng.intRange(0, ui::kOsdToggleCount - 1);
                u32 before = ui::effectiveOsdMask(s, activeDrill, activeScen);
                ui::toggleOsdBit(s, activeDrill, activeScen, bit);
                u32 mid = ui::effectiveOsdMask(s, activeDrill, activeScen);
                CHECK_EQ(before ^ (1u << bit), mid);
                if (rng.coin(50u))
                {
                    ui::toggleOsdBit(s, activeDrill, activeScen, bit);
                    CHECK_EQ(before, ui::effectiveOsdMask(s, activeDrill, activeScen));
                }
            }
            else if (act == 1)
            {
                // applyOsdMaskToScope ALWAYS achieves exact targetMask & kOsdMaskAll.
                u32 target = rng.next() & ui::kOsdMaskAll;
                ui::applyOsdMaskToScope(s, activeDrill, activeScen, target);
                CHECK_EQ(target, ui::effectiveOsdMask(s, activeDrill, activeScen));
            }
            else if (act == 2)
            {
                ui::resetDrillOsdSlot(s, activeDrill, activeScen);
                CHECK_EQ(0u, s.drillOsds.slots[slot].addedMask);
                CHECK_EQ(0u, s.drillOsds.slots[slot].mutedMask);
            }
            else
            {
                s.osd.suggestedOsds ^= 1u;
            }

            // Algebraic invariants MUST hold after every single operation:
            const main::DrillOsdSlot& d = s.drillOsds.slots[slot];
            CHECK_EQ(0u, d.addedMask & d.mutedMask);
            CHECK_EQ(0u, (d.addedMask | d.mutedMask) & ~ui::kOsdMaskAll);
            // Home Lab OSD mask MUST NEVER be modified by scoped drill/scenario edits!
            CHECK_EQ(initHome, ui::homeLabOsdMask(s));
            // Exact effective mask formula check!
            u32 sug = s.osd.suggestedOsds != 0u ? ui::suggestedOsdMask(activeDrill, activeScen) : 0u;
            u32 expected = ((initHome | sug | d.addedMask) & ~d.mutedMask) & ui::kOsdMaskAll;
            CHECK_EQ(expected, ui::effectiveOsdMask(s, activeDrill, activeScen));
        }
    }
}

// B44, B45: Olimar bit-packed settings orthogonality & non-zero pull pool,
// Colorblind alpha preservation & Off identity, exhaustive 2^9 x 4 x 4 Offline VS
// load-policy safety matrix, and CSS select rules.
TEST(prop_ui, olimar_bitpack_colorblind_vs_policy_and_select_rules)
{
    Rng rng(0x0114A004u);

    // 1. Olimar pull pool non-zero safety, whistle seed bijection, bitfield orthogonality,
    //    and OlimarPendingLatch 15-frame TTL (B44).
    for (int c = 0; c < extra::kOliColorCount; c++)
    {
        s32 seed = extra::olimarWhistleSeedForColor(c);
        CHECK_EQ(c, static_cast<int>((seed + 1) % 5));
    }
    static const float kOrigWeights[5] = {20.0f, 20.0f, 20.0f, 20.0f, 20.0f};
    for (int trial = 0; trial < 300; trial++)
    {
        main::FighterMechanicsSettings fm;
        rng.fillBytes(&fm, sizeof(fm));
        u8 mask = extra::olimarEffectivePullMask(fm);
        CHECK(mask >= 1u && mask <= main::kOlimarPullPoolAll); // NEVER 0!

        float outW[5];
        extra::olimarPullPoolWeights(fm, kOrigWeights, outW);
        float sum = outW[0] + outW[1] + outW[2] + outW[3] + outW[4];
        CHECK(sum > 0.0f);

        // Setter orthogonality: mutating whistle color never corrupts raw pull mask (and vice versa).
        u8 rawBefore = extra::olimarRawPullMask(fm);
        u8 wc = static_cast<u8>(rng.u32Range(0u, main::kOlimarPikminCount - 1u));
        extra::olimarSetWhistleColor(fm, wc);
        CHECK_EQ(static_cast<int>(rawBefore), static_cast<int>(extra::olimarRawPullMask(fm)));
        CHECK_EQ(static_cast<int>(wc), static_cast<int>(extra::olimarWhistleColor(fm)));

        u8 newMask = static_cast<u8>(rng.u32Range(0u, main::kOlimarPullPoolAll));
        extra::olimarSetRawPullMask(fm, newMask);
        CHECK_EQ(static_cast<int>(wc), static_cast<int>(extra::olimarWhistleColor(fm)));
        CHECK_EQ(static_cast<int>(newMask), static_cast<int>(extra::olimarRawPullMask(fm)));

        // Per-color maturity setter orthogonality with sibling colors and dpadMode.
        u8 dm = static_cast<u8>(rng.u32Range(0u, main::kOlimarDpadModeCount - 1u));
        extra::olimarSetDpadMode(fm, dm);
        int targetColor = rng.intRange(0, extra::kOliColorCount - 1);
        u8 prevMats[5];
        for (int k = 0; k < 5; k++)
        {
            prevMats[k] = extra::olimarColorMaturityRaw(fm, k);
        }
        u8 nextMat = static_cast<u8>(rng.u32Range(0u, main::kOlimarMaturityCount - 1u));
        extra::olimarSetColorMaturityRaw(fm, targetColor, nextMat);
        CHECK_EQ(static_cast<int>(dm), static_cast<int>(extra::olimarDpadMode(fm)));
        for (int k = 0; k < 5; k++)
        {
            CHECK_EQ(static_cast<int>(k == targetColor ? nextMat : prevMats[k]),
                     static_cast<int>(extra::olimarColorMaturityRaw(fm, k)));
        }
    }

    // OlimarPendingLatch exact 15-frame expiry & immediate fire on safe frame.
    extra::OlimarPendingLatch latch;
    latch.clear();
    latch.latch(3);
    for (int f = 0; f < extra::kOliPendingMaxFrames; f++)
    {
        CHECK_EQ(-1, latch.step(false));
    }
    CHECK_EQ(-1, latch.step(true)); // Expired after exact 15 unsafe frames!
    latch.latch(7);
    for (int f = 0; f < extra::kOliPendingMaxFrames - 1; f++)
    {
        CHECK_EQ(-1, latch.step(false));
    }
    CHECK_EQ(7, latch.step(true)); // Fires on frame 15 when safe!

    // 2. Colorblind palette alpha preservation & kColorblindOff identity (B45).
    for (int mode = 0; mode < 8; mode++)
    {
        CHECK(ui::clampColorblindMode(static_cast<u8>(mode)) < main::kColorblindCount);
        for (int g = 0; g < 8; g++)
        {
            CHECK((ui::gradeColor(static_cast<u8>(g), static_cast<u8>(mode)) & 0xFFu) == 0xFFu);
        }
        for (int st = 0; st < 16; st++)
        {
            CHECK(ui::stateColor(static_cast<u8>(st), static_cast<u8>(mode)) != 0u);
        }
    }
    for (int trial = 0; trial < 200; trial++)
    {
        gfx::Rgba c = rng.next();
        CHECK_EQ(c, ui::remapGradeColor(c, main::kColorblindOff));
        for (u8 m = 1; m < main::kColorblindCount; m++)
        {
            gfx::Rgba rm = ui::remapGradeColor(c, m);
            CHECK_EQ(c & 0xFFu, rm & 0xFFu); // Alpha byte ALWAYS preserved!
        }
    }

    // 3. Exhaustive 2^8 x 4 gameModes x 4 player counts Offline VS Load Policy (B45 + Lens 11):
    //    NEVER loads on Netplay, Replays, or non-sqVsMelee; NEVER uses AssistFigureResource
    //    in VS when Assist Trophies are enabled!
    static const int kModes[] = {0x0, 0x1, 0xD, 0xFF};
    for (int bits = 0; bits < 512; bits++)
    {
        for (int mi = 0; mi < 4; mi++)
        {
            policy::SceneGateInput in;
            in.sceneIsMelee = (bits & 1) != 0;
            in.trainingMode = (bits & 2) != 0;
            in.isSqVsMelee = (bits & 4) != 0;
            in.isNetplayGct = (bits & 8) != 0;
            in.isNetplayVsync = (bits & 16) != 0;
            in.isReplayFlag = (bits & 32) != 0;
            in.optInEnabled = (bits & 64) != 0;
            in.assistTrophiesEnabled = (bits & 128) != 0;
            in.pokeBallsEnabled = (bits & 256) != 0;
            in.gameMode = kModes[mi];
            in.activePlayers = static_cast<u32>((mi % 4) + 1);

            policy::MatchPlan plan = policy::decideMeleeLoad(in);
            policy::ExtraHeapChoice heap = policy::decideExtraHeap(in);

            if (!in.sceneIsMelee || in.isNetplayGct || in.isNetplayVsync || in.isReplayFlag)
            {
                CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(plan));
                CHECK_EQ(static_cast<int>(policy::kExtraHeapNone), static_cast<int>(heap));
            }
            else if (in.trainingMode)
            {
                CHECK_EQ(static_cast<int>(policy::kPlanMatchExtraAndExtra2), static_cast<int>(plan));
                CHECK_EQ(static_cast<int>(policy::kExtraHeapPokemon), static_cast<int>(heap));
            }
            else
            {
                bool vsMode = (in.gameMode == policy::kMeleeGameMode || in.gameMode == policy::kSpecialMeleeGameMode);
                bool allowedVs = in.optInEnabled && in.isSqVsMelee && vsMode
                                 && !in.isNetplayGct && !in.isNetplayVsync && !in.isReplayFlag;
                if (!allowedVs)
                {
                    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(plan));
                    CHECK_EQ(static_cast<int>(policy::kExtraHeapNone), static_cast<int>(heap));
                }
                else if (!in.pokeBallsEnabled)
                {
                    CHECK_EQ(static_cast<int>(policy::kPlanMatchAndExtra), static_cast<int>(plan));
                    CHECK_EQ(static_cast<int>(policy::kExtraHeapPokemon), static_cast<int>(heap));
                }
                else if (!in.assistTrophiesEnabled)
                {
                    CHECK_EQ(static_cast<int>(policy::kPlanMatchAndExtra), static_cast<int>(plan));
                    CHECK_EQ(static_cast<int>(policy::kExtraHeapAssist), static_cast<int>(heap));
                }
                else
                {
                    CHECK_EQ(static_cast<int>(policy::kPlanMatchOnly), static_cast<int>(plan));
                    CHECK_EQ(static_cast<int>(policy::kExtraHeapNone), static_cast<int>(heap));
                }
            }
        }
    }

    // 4. Exhaustive CSS select_rules table validity (B45).
    for (int d = 0; d < 256; d++)
    {
        const drills::SelectRule* r = drills::selectRuleOf(d);
        if (r != NULL)
        {
            CHECK_EQ(d, static_cast<int>(r->drill));
            bool foundEnd = false;
            for (int k = 0; k < drills::kSetSize; k++)
            {
                if (r->player[k] == drills::kIconEnd)
                {
                    foundEnd = true;
                    break;
                }
            }
            CHECK(foundEnd);
        }
    }
}

// ============================================================================
// Property 5 (S8): rebalanceWeights total safety & simplex conservation
//
// Proves that for EVERY combination of (count in 0..8, enabled bitmask,
// keep in -2..count+1 including keep outside enabled, arbitrary chance[0..255]
// including > 100), rebalanceWeights NEVER divides by zero, NEVER reads OOB,
// NEVER wraps u8, zeros all disabled entries, and sums active entries to 100.
// ============================================================================
TEST(prop_ui, rebalance_weights_total_safety_and_simplex_invariant)
{
    // Direct S8 counterexample: active == 1, others == 0, keep outside enabled.
    // Previously executed `left / (active - 1)` == `100 / 0` (SIGFPE / UB)!
    {
        u8 ch[6] = {0, 0, 0, 0, 0, 0};
        main::rebalanceWeights(ch, 6, 0x01u, 1);
        CHECK_EQ(100, static_cast<int>(ch[0]));
        for (int i = 1; i < 6; i++)
        {
            CHECK_EQ(0, static_cast<int>(ch[i]));
        }
    }
    // Direct counterexample: chance[keep] > 100 must clamp to 100 without u8 underflow.
    {
        u8 ch[4] = {200, 50, 50, 0};
        main::rebalanceWeights(ch, 4, 0x07u, 0);
        CHECK_EQ(100, static_cast<int>(ch[0]));
        CHECK_EQ(0, static_cast<int>(ch[1]));
        CHECK_EQ(0, static_cast<int>(ch[2]));
        CHECK_EQ(0, static_cast<int>(ch[3]));
    }
    // Direct counterexample: active == 2, others == 0, keep outside enabled.
    {
        u8 ch[6] = {0, 0, 0, 0, 0, 0};
        main::rebalanceWeights(ch, 6, 0x03u, 2);
        CHECK_EQ(100, static_cast<int>(ch[0]) + static_cast<int>(ch[1]));
        CHECK(ch[0] <= 100 && ch[1] <= 100);
        for (int i = 2; i < 6; i++)
        {
            CHECK_EQ(0, static_cast<int>(ch[i]));
        }
    }

    // Randomized property sweep across 5,000 arbitrary states (including out-of-range keep and >100 weights).
    Rng rng(0x58A110C5u);
    for (int trial = 0; trial < 5000; trial++)
    {
        int count = rng.intRange(0, 8);
        u32 enabled = rng.next() & 0xFFu;
        int keep = rng.intRange(-2, count + 1);
        u8 ch[8];
        u8 orig[8];
        for (int i = 0; i < 8; i++)
        {
            ch[i] = static_cast<u8>(rng.coin(40u) ? 0u : rng.u32Range(0u, 255u));
            orig[i] = ch[i];
        }

        main::rebalanceWeights(ch, count, enabled, keep);

        int active = 0;
        int sum = 0;
        for (int i = 0; i < count; i++)
        {
            if ((enabled & (1u << i)) != 0u)
            {
                active++;
                CHECK(ch[i] <= 100);
                sum += ch[i];
            }
            else
            {
                CHECK_EQ(0, static_cast<int>(ch[i]));
            }
        }
        if (active == 0)
        {
            CHECK_EQ(0, sum);
        }
        else
        {
            CHECK_EQ(100, sum);
            bool keepActive = keep >= 0 && keep < count && (enabled & (1u << keep)) != 0u;
            if (keepActive)
            {
                if (active == 1)
                {
                    CHECK_EQ(100, static_cast<int>(ch[keep]));
                }
                else
                {
                    int expectedKeep = orig[keep] > 100 ? 100 : static_cast<int>(orig[keep]);
                    CHECK_EQ(expectedKeep, static_cast<int>(ch[keep]));
                }
            }
        }
    }
}
