// Visual overlay core tests (Input Viewer, Hitbox Colors, DI Picker, Grab Viz, Hitbox Heatmap, Timing Meter).
#include "extra/di_picker_core.h"
#include "extra/drill_lcancel_core.h"
#include "extra/grab_visualizer_core.h"
#include "extra/hitbox_colors_core.h"
#include "extra/hitbox_heatmap_core.h"
#include "extra/curated_isolation_core.h"
#include "extra/input_history_core.h"
#include "extra/input_viewer_core.h"
#include "extra/menu_descriptions.h"
#include "extra/input_timing_bar_core.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/fixtures.h"
#include "host/test.h"
#include "main/extra.h"
#include "main/game/status_ids.h"
#include "main/game/techniques.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "main/ui/hud_layout.h"
#include "main/ui/lab_menu.h"
#include "main/ui/osd_place.h"
#include "main/ui/pages/pages.h"
#include "main/ui/state_colors.h"
#include "main/ui/watermark.h"
#include <math.h>
#include <string.h>

using namespace host::fix;

// ---- display visualizers ----
namespace w3_viz_unit {
using namespace tm;
using namespace tm::extra;
using tm::ui::layout::Box;

namespace {
    const float kTol = 0.001f;



    bool layoutHasIcon(const ViewerLayout& layout, u8 iconId)
    {
        const ViewerButtonSpec* btns = viewerLayoutButtons(layout);
        for (u8 i = 0; i < layout.buttonCount; i++)
        {
            if (btns[i].iconId == iconId)
            {
                return true;
            }
        }
        return false;
    }

    const ViewerButtonSpec* findButton(const ViewerLayout& layout, u8 iconId)
    {
        const ViewerButtonSpec* btns = viewerLayoutButtons(layout);
        for (u8 i = 0; i < layout.buttonCount; i++)
        {
            if (btns[i].iconId == iconId)
            {
                return &btns[i];
            }
        }
        return NULL;
    }
}

// ---- Tool 1: Multi-controller Input Viewer --------------------------------

TEST(display_viz, input_viewer_all_four_controller_layouts)
{
    // 1. GameCube: 2 octagonal sticks, 2 analog triggers, A/B/X/Y/L/R/Z/Start/Dpad.
    const ViewerLayout& gcc = viewerLayoutForType(kViewerGcc);
    CHECK_EQ(kViewerGcc, gcc.kind);
    CHECK_EQ(1, gcc.sticks[0].present);
    CHECK_EQ(1, gcc.sticks[0].octagonal);
    CHECK_EQ(1, gcc.sticks[1].present);
    CHECK_EQ(1, gcc.sticks[1].isCStick);
    CHECK_EQ(1, gcc.triggers[0].present);
    CHECK_EQ(1, gcc.triggers[1].present);
    CHECK(layoutHasIcon(gcc, ui::kIconGcA));
    CHECK(layoutHasIcon(gcc, ui::kIconGcB));
    CHECK(layoutHasIcon(gcc, ui::kIconGcX));
    CHECK(layoutHasIcon(gcc, ui::kIconGcY));
    CHECK(layoutHasIcon(gcc, ui::kIconGcL));
    CHECK(layoutHasIcon(gcc, ui::kIconGcR));
    CHECK(layoutHasIcon(gcc, ui::kIconGcZ));
    CHECK(layoutHasIcon(gcc, ui::kIconGcStart));
    CHECK(layoutHasIcon(gcc, ui::kIconGcDpad));

    // 2. Classic Controller: 2 circular sticks, L/R/ZL/ZR, A/B/X/Y, Dpad, +/-.
    const ViewerLayout& cc = viewerLayoutForType(kViewerClassic);
    CHECK_EQ(kViewerClassic, cc.kind);
    CHECK_EQ(1, cc.sticks[0].present);
    CHECK_EQ(0, cc.sticks[0].octagonal);
    CHECK_EQ(1, cc.sticks[1].present);
    CHECK_EQ(0, cc.sticks[1].octagonal);
    CHECK_EQ(1, cc.triggers[0].present);
    CHECK_EQ(1, cc.triggers[1].present);
    CHECK(layoutHasIcon(cc, ui::kIconClA));
    CHECK(layoutHasIcon(cc, ui::kIconClB));
    CHECK(layoutHasIcon(cc, ui::kIconClX));
    CHECK(layoutHasIcon(cc, ui::kIconClY));
    CHECK(layoutHasIcon(cc, ui::kIconClL));
    CHECK(layoutHasIcon(cc, ui::kIconClR));
    CHECK(layoutHasIcon(cc, ui::kIconClZL));
    CHECK(layoutHasIcon(cc, ui::kIconClZR));
    CHECK(layoutHasIcon(cc, ui::kIconWiiDpad));
    CHECK(layoutHasIcon(cc, ui::kIconWiiPlus));
    CHECK(layoutHasIcon(cc, ui::kIconWiiMinus));

    // 3. Nunchuk: 1 octagonal stick, C/Z, Wii A/B/1/2/+/-/Dpad.
    const ViewerLayout& nun = viewerLayoutForType(kViewerNunchuk);
    CHECK_EQ(kViewerNunchuk, nun.kind);
    CHECK_EQ(1, nun.sticks[0].present);
    CHECK_EQ(1, nun.sticks[0].octagonal);
    CHECK_EQ(0, nun.sticks[1].present);
    CHECK_EQ(0, nun.triggers[0].present);
    CHECK(layoutHasIcon(nun, ui::kIconNunC));
    CHECK(layoutHasIcon(nun, ui::kIconNunZ));
    CHECK(layoutHasIcon(nun, ui::kIconWiiA));
    CHECK(layoutHasIcon(nun, ui::kIconWiiB));
    CHECK(layoutHasIcon(nun, ui::kIconWii1));
    CHECK(layoutHasIcon(nun, ui::kIconWii2));
    CHECK(layoutHasIcon(nun, ui::kIconWiiPlus));
    CHECK(layoutHasIcon(nun, ui::kIconWiiMinus));
    CHECK(layoutHasIcon(nun, ui::kIconWiiDpad));

    // 4. Sideways Wii Remote: 0 sticks, 0 triggers, Wii Dpad/1/2/A/B/+/-.
    const ViewerLayout& wii = viewerLayoutForType(kViewerWiimote);
    CHECK_EQ(kViewerWiimote, wii.kind);
    CHECK_EQ(0, wii.sticks[0].present);
    CHECK_EQ(0, wii.sticks[1].present);
    CHECK_EQ(0, wii.triggers[0].present);
    CHECK(layoutHasIcon(wii, ui::kIconWiiDpad));
    CHECK(layoutHasIcon(wii, ui::kIconWii1));
    CHECK(layoutHasIcon(wii, ui::kIconWii2));
    CHECK(layoutHasIcon(wii, ui::kIconWiiA));
    CHECK(layoutHasIcon(wii, ui::kIconWiiB));
    CHECK(layoutHasIcon(wii, ui::kIconWiiPlus));
    CHECK(layoutHasIcon(wii, ui::kIconWiiMinus));
}

TEST(display_viz, input_viewer_pressed_idle_sticks_triggers_and_ai_pad)
{
    const ViewerLayout& gcc = viewerLayoutForType(kViewerGcc);
    const ViewerButtonSpec* btnA = findButton(gcc, ui::kIconGcA);
    const ViewerButtonSpec* btnZ = findButton(gcc, ui::kIconGcZ);
    REQUIRE(btnA != NULL && btnZ != NULL);

    CHECK(!viewerButtonPressed(0, *btnA));
    CHECK(viewerButtonPressed(game::kPadA, *btnA));
    CHECK(!viewerButtonPressed(game::kPadA, *btnZ));
    CHECK(viewerButtonPressed(game::kPadZ, *btnZ));
    CHECK_EQ(static_cast<u32>(kViewerColorIdle), viewerIconTint(false));
    CHECK_EQ(static_cast<u32>(kViewerColorPressed), viewerIconTint(true));

    // Classic ZL vs ZR distinction.
    const ViewerLayout& cc = viewerLayoutForType(kViewerClassic);
    const ViewerButtonSpec* zl = findButton(cc, ui::kIconClZL);
    const ViewerButtonSpec* zr = findButton(cc, ui::kIconClZR);
    REQUIRE(zl != NULL && zr != NULL);
    CHECK(viewerButtonPressed(game::kPadClassicZL, *zl));
    CHECK(!viewerButtonPressed(game::kPadClassicZL, *zr));
    CHECK(viewerButtonPressed(game::kPadClassicZR, *zr));

    // Trigger fill: analog 0..150 and digital override.
    CHECK_NEAR(0.0f, viewerTriggerFill(0, false), kTol);
    CHECK_NEAR(0.5f, viewerTriggerFill(75, false), kTol);
    CHECK_NEAR(1.0f, viewerTriggerFill(150, false), kTol);
    CHECK_NEAR(1.0f, viewerTriggerFill(200, false), kTol);
    CHECK_NEAR(1.0f, viewerTriggerFill(0, true), kTol);

    // Stick normalization clamps corners inside unit circle.
    float sx = 0.0f, sy = 0.0f;
    viewerStickNorm(80, 80, sx, sy);
    CHECK_NEAR(1.0f, sx * sx + sy * sy, 0.01f);
    CHECK_NEAR(0.7071f, sx, 0.01f);
    CHECK_NEAR(0.7071f, sy, 0.01f);
    viewerStickNorm(-40, 0, sx, sy);
    CHECK_NEAR(-0.5f, sx, 0.01f);
    CHECK_NEAR(0.0f, sy, 0.01f);

    // D-pad direction extraction.
    int dx = 0, dy = 0;
    viewerDpadDir(game::kPadDUp | game::kPadDLeft, dx, dy);
    CHECK_EQ(-1, dx);
    CHECK_EQ(1, dy);

    // CPU aiInput -> ViewerPad synthesis (grab = Attack|Guard -> Z; jump -> X).
    display::ViewerPad pad;
    viewerAiInputToPad(0x1u | 0x8u, 0.5f, -1.0f, 0.0f, 0.0f, pad);
    CHECK((pad.buttons & game::kPadZ) != 0);
    CHECK((pad.buttons & game::kPadA) == 0);
    CHECK_EQ(40, pad.sx);
    CHECK_EQ(-80, pad.sy);

    viewerAiInputToPad(0x2u | 0x4u | 0x8u, -1.0f, 0.0f, 0.5f, 0.0f, pad);
    CHECK((pad.buttons & game::kPadB) != 0);
    CHECK((pad.buttons & game::kPadX) != 0);
    CHECK((pad.buttons & game::kPadL) != 0);
    CHECK_EQ(75, pad.lTrig);

    // J9: CPU C-stick bit (0x100) maps stick vector to C-stick and zeroes main stick.
    viewerAiInputToPad(0x100u, 1.0f, -0.5f, 0.0f, 0.0f, pad);
    CHECK_EQ(80, pad.cx);
    CHECK_EQ(-40, pad.cy);
    CHECK_EQ(0, pad.sx);
    CHECK_EQ(0, pad.sy);

    char tag[8];
    viewerTagText(0, false, tag);
    CHECK_EQ(0, strcmp(tag, "P1"));
    viewerTagText(1, true, tag);
    CHECK_EQ(0, strcmp(tag, "CPU"));
}

TEST(display_viz, input_viewer_actions_mode_normalizes_remapped_controls)
{
    display::ViewerPad raw, out;

    // 1. L remapped to Jump: MASK_JUMP set, lr == 0 -> lights Y bean, zero L trigger fill.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.buttons = game::kPadL;
    raw.lTrig = 150;
    raw.sx = 50;
    raw.sy = -20;
    viewerActionInputToPad(0x0004u, 0.0f, 0.6f, -0.25f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(kViewerGcc, static_cast<int>(out.controllerType));
    CHECK_EQ(game::kPadY, out.buttons);
    CHECK_EQ(0u, static_cast<u32>(out.lTrig));
    CHECK_EQ(50, static_cast<int>(out.sx));
    CHECK_EQ(-20, static_cast<int>(out.sy));

    // 2. X remapped to Grab: MASK_ATTACK | MASK_GUARD set -> lights purple Z pill, X idle.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.buttons = game::kPadX;
    viewerActionInputToPad(0x0001u | 0x0008u, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(game::kPadZ, out.buttons);

    // 3. Y remapped to Footstool (Down Taunt = 0x1000): lights D-Down, Y idle.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.buttons = game::kPadY;
    viewerActionInputToPad(0x1000u, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(game::kPadDDown, out.buttons);

    // 4. Z remapped to Attack (0x0001 only): lights green A, Z idle.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.buttons = game::kPadZ;
    viewerActionInputToPad(0x0001u, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(game::kPadA, out.buttons);

    // 5. Vanilla Shield-Grab (R + A): keeps R + A distinct (not collapsed into Z).
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.buttons = game::kPadR | game::kPadA;
    raw.rTrig = 150;
    viewerActionInputToPad(0x0001u | 0x0008u, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(game::kPadR | game::kPadA, out.buttons);
    CHECK_EQ(150u, static_cast<u32>(out.rTrig));
    CHECK_EQ(0u, static_cast<u32>(out.lTrig));

    // 6. Tap Jump (MASK_FLICK_JUMP = 0x8000 alone) does NOT falsely light X or Y.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.sy = 80;
    viewerActionInputToPad(0x8000u, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(0u, out.buttons);
    CHECK_EQ(80, static_cast<int>(out.sy));

    // 7. Pure C-Stick flick (MASK_CSTICK + MASK_ATTACK, zero physical buttons) keeps A idle.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.cx = 80;
    viewerActionInputToPad(0x0100u | 0x0020u | 0x0001u, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, &raw, out);
    CHECK_EQ(0u, out.buttons);
    CHECK_EQ(80, static_cast<int>(out.cx));

    // 8. Vanilla X jump preserves X tiebreak; Sideways Wiimote uses engine stick floats on GCC layout.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.buttons = game::kPadX;
    viewerActionInputToPad(0x0004u, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(game::kPadX, out.buttons);

    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerWiimote;
    raw.buttons = game::kPadWii2;
    viewerActionInputToPad(0x0001u, 0.0f, -1.0f, 0.5f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(kViewerGcc, static_cast<int>(out.controllerType));
    CHECK_EQ(game::kPadA, out.buttons);
    CHECK_EQ(-80, static_cast<int>(out.sx));
    CHECK_EQ(40, static_cast<int>(out.sy));

    // 9. Soft analog light-shield (L=95, no digital click): fills L analog bar without digital click!
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.lTrig = 95;
    viewerActionInputToPad(0x0008u, 0.65f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(0u, out.buttons);
    CHECK_EQ(95u, static_cast<u32>(out.lTrig));
    CHECK_EQ(0u, static_cast<u32>(out.rTrig));
}

// ---- Tool 2: P+-Native Hitbox Color Modes ---------------------------------

TEST(display_viz, hitbox_color_property_classifier_and_pplus_meteor_window)
{
    // Flags word (+0x38): m_soundLevel = (w >> 30) & 3; m_setOffKind = (w >> 23) & 3; m_isShieldable = (w >> 21) & 1.
    const u32 kClangShieldable = (3u << 23) | (1u << 21);
    const u32 kTranscendentShieldable = (0u << 23) | (1u << 21);
    const u32 kUnblockable = (3u << 23) | (0u << 21);
    const u32 kSmallSoundClank = 0x03A00000u; // live P+ 3.2.1 Mario Jab 1: soundLevel=0, setOffKind=3, shieldable=1
    const u32 kMedSoundTransc = 0x50200000u;  // live P+ 3.2.1 Fox Up-B: soundLevel=1, setOffKind=0, shieldable=1

    // 1. Unblockable takes highest priority.
    HitboxPartProps unblock = decodeAttackPartFlags(12, 270, kUnblockable);
    CHECK_EQ(0, unblock.shieldable);
    CHECK_EQ(kHitPropUnblockable, classifyHitboxProperty(unblock, 8, 12));
    CHECK_EQ(static_cast<u32>(kHitboxColorUnblockable), hitboxPropertyColor(kHitPropUnblockable));

    // 2. P+ 3.2.1 Meteor window: inclusive 260..280; spikes 259 & 281 are NOT meteors!
    CHECK(isPPlusMeteorAngle(260));
    CHECK(isPPlusMeteorAngle(270));
    CHECK(isPPlusMeteorAngle(280));
    CHECK(!isPPlusMeteorAngle(259));
    CHECK(!isPPlusMeteorAngle(281));
    CHECK(!isPPlusMeteorAngle(361));

    HitboxPartProps meteor260 = decodeAttackPartFlags(14, 260, kClangShieldable);
    HitboxPartProps meteor280 = decodeAttackPartFlags(14, 280, kClangShieldable);
    HitboxPartProps spike259 = decodeAttackPartFlags(14, 259, kClangShieldable);
    HitboxPartProps spike281 = decodeAttackPartFlags(14, 281, kClangShieldable);
    CHECK_EQ(kHitPropMeteor, classifyHitboxProperty(meteor260, 14, 14));
    CHECK_EQ(kHitPropMeteor, classifyHitboxProperty(meteor280, 14, 14));
    CHECK_EQ(kHitPropNormal, classifyHitboxProperty(spike259, 14, 14));
    CHECK_EQ(kHitPropNormal, classifyHitboxProperty(spike281, 14, 14));
    CHECK_EQ(static_cast<u32>(kHitboxColorMeteor), hitboxPropertyColor(kHitPropMeteor));

    // 3. Transcendent (setOffKind == 0), independent of m_soundLevel (bits 31..30).
    HitboxPartProps transc = decodeAttackPartFlags(10, 45, kTranscendentShieldable);
    CHECK_EQ(0, transc.setOffKind);
    CHECK_EQ(kHitPropTranscendent, classifyHitboxProperty(transc, 10, 10));
    CHECK_EQ(static_cast<u32>(kHitboxColorTranscendent), hitboxPropertyColor(kHitPropTranscendent));

    HitboxPartProps foxUpB = decodeAttackPartFlags(2, 70, kMedSoundTransc);
    CHECK_EQ(0, foxUpB.setOffKind);
    CHECK_EQ(1, foxUpB.shieldable);
    CHECK_EQ(kHitPropTranscendent, classifyHitboxProperty(foxUpB, 2, 2));

    HitboxPartProps jabSmallSound = decodeAttackPartFlags(3, 83, kSmallSoundClank);
    CHECK_EQ(3, jabSmallSound.setOffKind);
    CHECK_EQ(kHitPropNormal, classifyHitboxProperty(jabSmallSound, 3, 3));

    // 4. Sweetspot vs Sourspot on multi-part attacks (minPower < maxPower).
    HitboxPartProps sweet = decodeAttackPartFlags(18, 32, kClangShieldable);
    HitboxPartProps sour = decodeAttackPartFlags(6, 361, kClangShieldable);
    CHECK_EQ(kHitPropSweetspot, classifyHitboxProperty(sweet, 6, 18));
    CHECK_EQ(kHitPropSourspot, classifyHitboxProperty(sour, 6, 18));
    CHECK_EQ(static_cast<u32>(kHitboxColorSweetspot), hitboxPropertyColor(kHitPropSweetspot));
    CHECK_EQ(static_cast<u32>(kHitboxColorSourspot), hitboxPropertyColor(kHitPropSourspot));

    // 5. Normal (single-power standard attack).
    HitboxPartProps normal = decodeAttackPartFlags(10, 45, kClangShieldable);
    CHECK_EQ(kHitPropNormal, classifyHitboxProperty(normal, 10, 10));
    CHECK_EQ(static_cast<u32>(kHitboxColorNormal), hitboxPropertyColor(kHitPropNormal));

    // 6. Grab emerald green color.
    CHECK_EQ(static_cast<u32>(kHitboxColorGrab), hitboxPropertyColor(kHitPropGrab));
}

TEST(display_viz, hitbox_color_priority_palette_distinct_ids)
{
    u32 cols[8];
    for (int id = 0; id < 8; id++)
    {
        cols[id] = hitboxPriorityColor(id);
        for (int prev = 0; prev < id; prev++)
        {
            CHECK(cols[id] != cols[prev]);
        }
    }
    // Wraps cleanly for id >= 8.
    CHECK_EQ(cols[0], hitboxPriorityColor(8));
    CHECK_EQ(cols[1], hitboxPriorityColor(9));

    HitboxPartProps dummy = decodeAttackPartFlags(10, 270, (3u << 23) | (1u << 21));
    CHECK_EQ(cols[0], hitboxColorForMode(main::kHitboxColorPriority, 0, dummy, 10, 10));
    CHECK_EQ(cols[2], hitboxColorForMode(main::kHitboxColorPriority, 2, dummy, 10, 10));
    CHECK_EQ(static_cast<u32>(kHitboxColorMeteor), hitboxColorForMode(main::kHitboxColorProperty, 2, dummy, 10, 10));
}

// ---- Tool 3: DI Guides, Quantization & Physics-Window Lifetime ------------

TEST(display_viz, di_guide_math_quantization_and_lifetime)
{
    // 1. Survival DI is perpendicular to launch and rotates upward/inward.
    DiVectorResult survR = resolveSurvivalDi(3.0f, 1.0f, 0.0f, 0.0f, 1.0f);
    CHECK(survR.overridden);
    CHECK_NEAR(0.0f, 3.0f * survR.dx + 1.0f * survR.dy, 0.005f);
    CHECK(survR.dx < 0.0f && survR.dy > 0.0f);
    CHECK_NEAR(1.0f, survR.dx * survR.dx + survR.dy * survR.dy, 0.005f);

    DiVectorResult survL = resolveSurvivalDi(-3.0f, 1.0f, 0.0f, 0.0f, -1.0f);
    CHECK_NEAR(0.0f, -3.0f * survL.dx + 1.0f * survL.dy, 0.005f);
    CHECK(survL.dx > 0.0f && survL.dy > 0.0f);

    // Pure vertical launch from right side of stage: horizontal inward.
    DiVectorResult survUp = resolveSurvivalDi(0.0f, 4.0f, 30.0f, 0.0f, 1.0f);
    CHECK_NEAR(-1.0f, survUp.dx, kTol);
    CHECK_NEAR(0.0f, survUp.dy, kTol);

    // Max Combo DI is the exact opposite perpendicular to Survival DI.
    DiVectorResult comboR = resolveMaxComboDi(3.0f, 1.0f, 0.0f, 0.0f, 1.0f);
    CHECK(comboR.overridden);
    CHECK_NEAR(-survR.dx, comboR.dx, kTol);
    CHECK_NEAR(-survR.dy, comboR.dy, kTol);

    // 2. Opt-in guide mode bit queries (Live DI default = Off; Survival; Surv+Combo; All+NoDI).
    CHECK(!diGuideWantsSurvival(main::kDiGuideOff));
    CHECK(!diGuideWantsCombo(main::kDiGuideOff));
    CHECK(!diGuideWantsNoDi(main::kDiGuideOff));

    CHECK(diGuideWantsSurvival(main::kDiGuideSurvival));
    CHECK(!diGuideWantsCombo(main::kDiGuideSurvival));
    CHECK(!diGuideWantsNoDi(main::kDiGuideSurvival));

    CHECK(diGuideWantsSurvival(main::kDiGuideSurvivalCombo));
    CHECK(diGuideWantsCombo(main::kDiGuideSurvivalCombo));
    CHECK(!diGuideWantsNoDi(main::kDiGuideSurvivalCombo));

    CHECK(diGuideWantsSurvival(main::kDiGuideAll));
    CHECK(diGuideWantsCombo(main::kDiGuideAll));
    CHECK(diGuideWantsNoDi(main::kDiGuideAll));

    CHECK(!diGuideWantsSurvival(main::kDiGuideModeCount));

    // 3. s16 1/32-unit polyline quantization round-trips within <= 0.02 world units and clamps extremes.
    const float kSamples[] = {-185.75f, -42.125f, -0.03125f, 0.0f, 12.64f, 240.91f};
    for (u32 i = 0; i < sizeof(kSamples) / sizeof(kSamples[0]); i++)
    {
        s16 q = diQuantizeCoord(kSamples[i]);
        CHECK_NEAR(kSamples[i], diDequantizeCoord(q), 0.02f);
    }
    CHECK_EQ(32760, static_cast<int>(diQuantizeCoord(99999.0f)));
    CHECK_EQ(-32760, static_cast<int>(diQuantizeCoord(-99999.0f)));

    // 4. Action-terminated guide lifetime + smooth opacity decay.
    CHECK(!diGuideShouldTerminate(20, 21, false, false, 0x45));
    CHECK(diGuideShouldTerminate(0, 1, false, false, 0x45));     // hitstun ended
    CHECK(diGuideShouldTerminate(25, 18, false, false, 0x45));   // new hit raised hitstun
    CHECK(diGuideShouldTerminate(15, 16, true, false, 0x45));    // landed after aerial launch
    CHECK(!diGuideShouldTerminate(15, 16, true, true, 0x45));    // still sliding from grounded launch
    CHECK(diGuideShouldTerminate(12, 13, false, false, 0x73));   // Cliff_Catch_Move
    CHECK(diGuideShouldTerminate(12, 13, false, false, 0x74));   // Cliff_Catch
    CHECK(diGuideShouldTerminate(12, 13, false, false, 0x4A));   // Down
    CHECK(diGuideShouldTerminate(12, 13, false, false, 0x51));   // DownStand
    CHECK(diGuideShouldTerminate(12, 13, false, false, 0x60));   // Passive tech
    CHECK(diGuideShouldTerminate(12, 13, false, false, 0x62));   // PassiveWall tech
    CHECK(diGuideShouldTerminate(12, 13, false, false, 0x64));   // PassiveCeil tech

    CHECK_NEAR(1.0f, diGuideAlphaScale(30, 30, true, 0), 0.005f);
    CHECK_NEAR(0.75f, diGuideAlphaScale(15, 30, true, 0), 0.005f);
    CHECK_NEAR(0.50f, diGuideAlphaScale(0, 30, true, 0), 0.005f);
    CHECK_NEAR(0.50f, diGuideAlphaScale(0, 30, false, kDiGuideFadeFrames), 0.005f);
    CHECK_NEAR(0.25f, diGuideAlphaScale(0, 30, false, kDiGuideFadeFrames / 2), 0.005f);
    CHECK_NEAR(0.0f, diGuideAlphaScale(0, 30, false, 0), 0.005f);
}

// ---- Layout: 0-Overlap & 5% CRT Safe Area in 16:9 AND 4:3 -----------------

TEST(display_viz, hud_layout_zero_overlap_and_safe_area_16_9_and_4_3)
{
    using namespace ui::layout;
    for (int a = 0; a < 2; a++)
    {
        bool wide = (a == 1);
        Box safe = safeArea(wide);
        Box timer = timerRoom(wide);
        Box watermark = {rightX(kWatermarkRight, wide) - 85.0f * xsOf(wide), kWatermarkCapTop,
                         rightX(kWatermarkRight, wide), kWatermarkCapTop + 11.0f};
        Box recBar = {180.0f, kRecBarCentreY - kRecBarHeight * 0.5f, 460.0f, kRecBarCentreY + kRecBarHeight * 0.5f};
        Box recMsg = {120.0f, kRecMessageY, 520.0f, kRecMessageY + 18.0f};

        for (int ledge = 0; ledge <= 1; ledge++)
        {
            Box band = labBand(true, ledge ? 64 : 0, wide);
            float infoW = infoWidth(2, wide);
            float infoY = infoTop(band, infoW, wide);
            Box infoHmn = box(infoLeft(wide), infoY, infoW, infoHeight(8, 2));
            Box infoCpu = box(infoLeft(wide), infoCpuTop(infoY, infoHmn.y1), infoW, infoHeight(8, 2));

            // Check Input Viewer P1 + CPU cards and DI Compass together.
            Box v0 = inputViewerCardBox(0, band, wide);
            Box v1 = inputViewerCardBox(1, band, wide);
            Box comp0 = diCompassBox(band, 0, wide);
            Box comp2 = diCompassBox(band, 2, wide);

            // Strictly inside 5% CRT safe area (and x <= 608, y >= 24).
            CHECK(insideBox(v0, safe));
            CHECK(insideBox(v1, safe));
            CHECK(insideBox(comp0, safe));
            CHECK(insideBox(comp2, safe));
            CHECK(v0.x1 <= 608.0f + 0.01f && v0.y0 >= 24.0f - 0.01f);
            CHECK(comp2.x1 <= 608.0f + 0.01f && comp2.y0 >= 24.0f - 0.01f);

            // Non-overlap between viewer cards and compass.
            CHECK(!overlapsBox(v0, v1));
            CHECK(!overlapsBox(v0, comp2));
            CHECK(!overlapsBox(v1, comp2));

            // Non-overlap against Timer, Ledgedash band, Info Display, Recording HUD, Watermark.
            Box viz[3] = {v0, v1, comp2};
            for (int i = 0; i < 3; i++)
            {
                CHECK(!overlapsBox(viz[i], timer));
                if (ledge)
                {
                    CHECK(!overlapsBox(viz[i], band));
                }
                CHECK(!overlapsBox(viz[i], infoHmn));
                CHECK(!overlapsBox(viz[i], infoCpu));
                CHECK(!overlapsBox(viz[i], recBar));
                CHECK(!overlapsBox(viz[i], recMsg));
                CHECK(!overlapsBox(viz[i], watermark));

                // Non-overlap against typical 2P OSD stacks (HUD, Sides, TopLeft).
                for (int p = 0; p < 2; p++)
                {
                    CHECK(!overlapsBox(viz[i], osdStackBox(osd::kPositionHud, p, 3, wide)));
                    // When Ledgedash HUD pushes Viewer + Compass down to y=285.7, the right-edge
                    // vertical band cleanly fits 2 stacked CPU Sides cards (y=288..383); otherwise all 3 fit.
                    int sidesCount = (ledge && p == 1 && i == 2) ? 2 : 3;
                    CHECK(!overlapsBox(viz[i], osdStackBox(osd::kPositionSides, p, sidesCount, wide)));
                    CHECK(!overlapsBox(viz[i], osdStackBox(osd::kPositionTopLeft, p, 3, wide)));
                }
            }
        }
    }
}

// ---- SD Backward-Compatible Migration & Persistence -----------------------

TEST(display_viz, sd_storage_migration_from_legacy_display_area_and_round_trip)
{
    host::card::reset();
    bootStorage();

    // Save non-default display overlay values and verify round-trip persistence across reboot.
    main::Settings& s = main::settings();
    s.display.hitboxes = 3;
    s.display.grabVisualizer = 1;
    s.display.inputViewer = 3;
    s.display.hitboxColorMode = main::kHitboxColorProperty;
    s.display.diVectorMode = main::kDiGuideSurvival;
    storage::settingsMenuClosed();
    pumpStorage();

    bootStorage();
    CHECK_EQ(0, main::settings().display.hitboxes);       // session-only
    CHECK_EQ(0, main::settings().display.grabVisualizer); // session-only
    CHECK_EQ(3, main::settings().display.inputViewer);
    CHECK_EQ(static_cast<int>(main::kHitboxColorProperty), main::settings().display.hitboxColorMode);
    CHECK_EQ(static_cast<int>(main::kDiGuideSurvival), main::settings().display.diVectorMode);

    // Simulate a legacy v2 SD file where kAreaDisplay had used == 12 (before the 3 new bytes).
    const char* name = host::card::has("settings-b.bin") ? "settings-b.bin" : "settings-a.bin";
    REQUIRE(host::card::has(name));
    u8* file = host::card::data(name);
    storage::SettingsHead* head = reinterpret_cast<storage::SettingsHead*>(file + sizeof(storage::FileHeader));
    storage::AreaEntry* table =
        reinterpret_cast<storage::AreaEntry*>(file + sizeof(storage::FileHeader) + sizeof(storage::SettingsHead));
    storage::AreaEntry* dispEntry = NULL;
    for (int i = 0; i < head->areaCount; i++)
    {
        if (table[i].id == storage::kAreaDisplay)
        {
            dispEntry = &table[i];
            break;
        }
    }
    REQUIRE(dispEntry != NULL);
    CHECK_EQ(16, dispEntry->used);
    dispEntry->used = 12;
    resealFile(name);

    // Rebooting with the legacy kAreaDisplay (used == 12) defaults the 3 new fields to (0, 0, 0)
    // while keeping session-only hitboxes/grabVisualizer at 0.
    bootStorage();
    CHECK_EQ(0, main::settings().display.hitboxes);
    CHECK_EQ(0, main::settings().display.grabVisualizer);
    CHECK_EQ(0, main::settings().display.inputViewer);
    CHECK_EQ(0, main::settings().display.hitboxColorMode);
    CHECK_EQ(0, main::settings().display.diVectorMode);

    storage::detach();
}
} // namespace w3_viz_unit

// ---- test_grab_visualizer.cpp ----
namespace grab_viz_unit {
using namespace tm;

TEST(grab_visualizer, who_filtering_and_clamping)
{
    CHECK(!extra::grabVizWhoMatches(extra::kGrabVizWhoNone, false));
    CHECK(!extra::grabVizWhoMatches(extra::kGrabVizWhoNone, true));
    CHECK(extra::grabVizWhoMatches(extra::kGrabVizWhoHuman, false));
    CHECK(!extra::grabVizWhoMatches(extra::kGrabVizWhoHuman, true));
    CHECK(!extra::grabVizWhoMatches(extra::kGrabVizWhoCpu, false));
    CHECK(extra::grabVizWhoMatches(extra::kGrabVizWhoCpu, true));
    CHECK(extra::grabVizWhoMatches(extra::kGrabVizWhoBoth, false));
    CHECK(extra::grabVizWhoMatches(extra::kGrabVizWhoBoth, true));

    CHECK_EQ(0u, static_cast<unsigned>(extra::grabVizClampWho(0)));
    CHECK_EQ(3u, static_cast<unsigned>(extra::grabVizClampWho(3)));
    CHECK_EQ(3u, static_cast<unsigned>(extra::grabVizClampWho(4)));
    CHECK_EQ(3u, static_cast<unsigned>(extra::grabVizClampWho(255)));
}

TEST(grab_visualizer, distinct_colors_and_geometry_validation)
{
    u32 cGrab = extra::grabVizColor(extra::kGrabVizGrab);
    u32 cSearch = extra::grabVizColor(extra::kGrabVizSearch);
    u32 cItem = extra::grabVizColor(extra::kGrabVizItem);
    CHECK(cGrab != cSearch);
    CHECK(cGrab != cItem);
    CHECK(cSearch != cItem);
    CHECK_EQ(extra::kGrabVizGrabColor, extra::grabVizColor(99));

    // Half-intensity shading preserves alpha while halving RGB channels.
    CHECK_EQ(0x6C2377B8u, extra::grabVizShadeColor(0xD946EFB8u));
    CHECK_EQ(0x035B6AB8u, extra::grabVizShadeColor(0x06B6D4B8u));
    CHECK_EQ(0x1C5E7CB8u, extra::grabVizShadeColor(extra::kGrabVizItemBubbleColor));

    // Radius validation rejects non-positive and absurd radii.
    CHECK(!extra::grabVizValidRadius(0.0f));
    CHECK(!extra::grabVizValidRadius(-1.0f));
    CHECK(!extra::grabVizValidRadius(500.0f));
    CHECK(extra::grabVizValidRadius(0.25f));
    CHECK(extra::grabVizValidRadius(12.5f));

    // Quad validation accepts real world boxes and rejects degenerate or huge ones.
    const float goodX[4] = {-4.0f, 8.0f, 8.0f, -4.0f};
    const float goodY[4] = {0.0f, 0.0f, 14.0f, 14.0f};
    CHECK(extra::grabVizValidRect(goodX, goodY));

    const float zeroX[4] = {2.0f, 2.0f, 2.0f, 2.0f};
    const float zeroY[4] = {3.0f, 3.0f, 3.0f, 3.0f};
    CHECK(!extra::grabVizValidRect(zeroX, zeroY));

    const float hugeX[4] = {-1000.0f, 1000.0f, 1000.0f, -1000.0f};
    const float hugeY[4] = {0.0f, 0.0f, 10.0f, 10.0f};
    CHECK(!extra::grabVizValidRect(hugeX, hugeY));

    float mtx[3][4];
    extra::grabVizIdentityMatrix34(mtx);
    CHECK_NEAR(1.0, mtx[0][0], 0.0001);
    CHECK_NEAR(1.0, mtx[1][1], 0.0001);
    CHECK_NEAR(1.0, mtx[2][2], 0.0001);
    CHECK_NEAR(0.0, mtx[0][3], 0.0001);
}

TEST(grab_visualizer, display_settings_defaults_and_sanitization)
{
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);

    CHECK_EQ(0u, static_cast<unsigned>(main::settings().display.grabVisualizer));
    CHECK_EQ(16u, sizeof(main::DisplaySettings));
    CHECK_EQ(744u, sizeof(main::Settings));

    main::settings().display.grabVisualizer = 99;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(3u, static_cast<unsigned>(main::settings().display.grabVisualizer));
}

TEST(grab_visualizer, multijump_fly_status_maps_to_ledgedash_jump_cell)
{
    CHECK_EQ(0x0D, static_cast<int>(game::kStatusFly));
    CHECK_EQ(static_cast<unsigned>(game::kCellJump),
             static_cast<unsigned>(game::ledgeCellOf(game::kStatusFly)));
    CHECK_EQ(static_cast<unsigned>(game::kCellJump),
             static_cast<unsigned>(game::ledgeCellOf(game::kStatusJumpAerial)));
    CHECK_EQ(static_cast<unsigned>(game::kCellJump),
             static_cast<unsigned>(game::ledgeCellOf(game::kStatusJump)));
    CHECK_EQ(static_cast<unsigned>(game::kCellJump),
             static_cast<unsigned>(game::ledgeCellOf(0x79)));
    CHECK_EQ(static_cast<unsigned>(game::kCellJump),
             static_cast<unsigned>(game::ledgeCellOf(0x7A)));
    CHECK_EQ(static_cast<unsigned>(game::kCellLedge),
             static_cast<unsigned>(game::ledgeCellOf(0x75)));
    CHECK_EQ(static_cast<unsigned>(game::kCellFall),
             static_cast<unsigned>(game::ledgeCellOf(game::kStatusFall)));
    CHECK_EQ(static_cast<unsigned>(game::kCellAirdodge),
             static_cast<unsigned>(game::ledgeCellOf(game::kStatusEscapeAir)));
    CHECK_EQ(static_cast<unsigned>(game::kCellLanding),
             static_cast<unsigned>(game::ledgeCellOf(game::kStatusLandingFallSpecial)));
    CHECK_EQ(static_cast<unsigned>(game::kCellAttack),
             static_cast<unsigned>(game::ledgeCellOf(game::kStatusCatch)));
    CHECK_EQ(static_cast<unsigned>(game::kCellOther),
             static_cast<unsigned>(game::ledgeCellOf(game::kStatusWait)));
}
} // namespace grab_viz_unit

// ---- test_hitbox_heatmap.cpp ----
namespace heatmap_unit {
using namespace tm;

TEST(hitbox_heatmap, ring_buffer_wrap_around_and_expiry)
{
    static extra::HeatmapRing ring;
    ring.clear();
    CHECK_EQ(0u, static_cast<unsigned>(ring.count));
    CHECK_EQ(0u, static_cast<unsigned>(ring.head));

    extra::HeatmapEntry e;
    memset(&e, 0, sizeof(e));
    extra::identityMatrix34(e.scaleMatrix);
    e.radius = 4.5f;
    e.life = 3;

    // Push past capacity (kHeatmapRing + 25) and verify count stays capped at kHeatmapRing.
    const int total = extra::kHeatmapRing + 25;
    for (int i = 0; i < total; i++)
    {
        e.frameOffset = static_cast<u8>(i & 0xFF);
        e.pos1[0] = static_cast<float>(i);
        ring.push(e);
    }
    CHECK_EQ(static_cast<unsigned>(extra::kHeatmapRing), static_cast<unsigned>(ring.count));
    CHECK_EQ(static_cast<unsigned>(total % extra::kHeatmapRing), static_cast<unsigned>(ring.head));
    CHECK_EQ(static_cast<unsigned>(total), ring.totalPushed);

    // Slot 0 was overwritten by entry index kHeatmapRing (192).
    CHECK_NEAR(static_cast<double>(extra::kHeatmapRing), ring.entries[0].pos1[0], 0.001);

    // Tick life 3 -> 2 -> 1 -> 0: all entries expire cleanly.
    ring.tickAge();
    CHECK_EQ(static_cast<unsigned>(extra::kHeatmapRing), static_cast<unsigned>(ring.count));
    ring.tickAge();
    CHECK_EQ(static_cast<unsigned>(extra::kHeatmapRing), static_cast<unsigned>(ring.count));
    ring.tickAge();
    CHECK_EQ(0u, static_cast<unsigned>(ring.count));
}

TEST(hitbox_heatmap, color_bands_guard_zero_step_and_scale_opacity)
{
    // colorChangeFrame == 0 must clamp to 1 without dividing by zero.
    CHECK_EQ(1u, static_cast<unsigned>(extra::clampColorFrames(0)));
    CHECK_EQ(5u, static_cast<unsigned>(extra::clampColorFrames(5)));

    u32 c0 = extra::heatmapColor(0, 0, 200);
    CHECK_EQ(0xFF0000C8u, c0);
    u32 c1 = extra::heatmapColor(1, 0, 200);
    CHECK_EQ(0xFFFF00C8u, c1);
    u32 c4 = extra::heatmapColor(4, 0, 200);
    CHECK_EQ(0x0000FFC8u, c4);

    // With step = 5: frame 0 red, frame 5 yellow, frame 10 green, frame 15 cyan, frame 20+ blue.
    CHECK_EQ(0xFF0000FFu, extra::heatmapColor(0, 5, 255));
    CHECK_EQ(0xFFFF00FFu, extra::heatmapColor(5, 5, 255));
    CHECK_EQ(0x00FF00FFu, extra::heatmapColor(10, 5, 255));
    CHECK_EQ(0x00FFFFFFu, extra::heatmapColor(15, 5, 255));
    CHECK_EQ(0x0000FFFFu, extra::heatmapColor(20, 5, 255));
    CHECK_EQ(0x0000FFFFu, extra::heatmapColor(255, 5, 255));

    // Opacity percent to translucent per-capsule byte scaling (0..100 -> 0..kHeatmapMaxAlpha=120).
    CHECK_EQ(0u, static_cast<unsigned>(extra::opacityPercentToAlpha(0)));
    CHECK_EQ(24u, static_cast<unsigned>(extra::opacityPercentToAlpha(20)));
    CHECK_EQ(72u, static_cast<unsigned>(extra::opacityPercentToAlpha(60)));
    CHECK_EQ(120u, static_cast<unsigned>(extra::opacityPercentToAlpha(100)));
    CHECK_EQ(120u, static_cast<unsigned>(extra::opacityPercentToAlpha(200)));

    // Shade color halves RGB channels while keeping alpha intact.
    CHECK_EQ(0x7F3F1FC8u, extra::heatmapShadeColor(0xFF7F3FC8u));
}

TEST(hitbox_heatmap, z_plane_capsule_aabb_bounds)
{
    extra::HitboxBounds b;
    extra::boundsReset(b);
    CHECK_EQ(0u, static_cast<unsigned>(b.valid));

    // Capsule completely outside the Z=0 plane (|z| >= r on both ends, same side): ignored.
    const float far1[3] = {10.0f, 5.0f, 8.0f};
    const float far2[3] = {12.0f, 6.0f, 5.0f};
    CHECK(!extra::boundsAccumulateCapsule(b, 0.0f, 0.0f, far1, far2, 4.0f));
    CHECK_EQ(0u, static_cast<unsigned>(b.valid));

    // Zero/negative radius ignored.
    const float z0[3] = {5.0f, 5.0f, 0.0f};
    CHECK(!extra::boundsAccumulateCapsule(b, 0.0f, 0.0f, z0, z0, 0.0f));
    CHECK_EQ(0u, static_cast<unsigned>(b.valid));

    // Capsule intersecting Z=0 at both endpoints relative to fighter origin (10, 2).
    const float a1[3] = {15.0f, 6.0f, 0.0f};
    const float a2[3] = {20.0f, 10.0f, 1.0f};
    CHECK(extra::boundsAccumulateCapsule(b, 10.0f, 2.0f, a1, a2, 3.0f));
    CHECK_EQ(1u, static_cast<unsigned>(b.valid));
    // World X: [15-3, 20+3] = [12, 23]; relative to originX=10 -> [2, 13], width=11.
    // World Y: [6-3, 10+3] = [3, 13]; relative to originY=2 -> [1, 11], height=10.
    CHECK_NEAR(12.0, b.worldXMin, 0.001);
    CHECK_NEAR(23.0, b.worldXMax, 0.001);
    CHECK_NEAR(3.0, b.worldYMin, 0.001);
    CHECK_NEAR(13.0, b.worldYMax, 0.001);
    CHECK_NEAR(2.0, b.xmin, 0.001);
    CHECK_NEAR(13.0, b.xmax, 0.001);
    CHECK_NEAR(1.0, b.ymin, 0.001);
    CHECK_NEAR(11.0, b.ymax, 0.001);
    CHECK_NEAR(11.0, b.width, 0.001);
    CHECK_NEAR(10.0, b.height, 0.001);

    // Segment crossing Z=0 from z=-10 to z=+10 with r=2: intersection at midpoint (30, 8, 0).
    const float c1[3] = {28.0f, 8.0f, -10.0f};
    const float c2[3] = {32.0f, 8.0f, 10.0f};
    CHECK(extra::boundsAccumulateCapsule(b, 10.0f, 2.0f, c1, c2, 2.0f));
    CHECK_NEAR(32.0, b.worldXMax, 0.001);
    CHECK_NEAR(20.0, b.width, 0.001);
}

TEST(hitbox_heatmap, actionable_ground_frame_tracking_and_settings_sanitization)
{
    u8 frames = 0;
    frames = extra::stepActionableGroundFrames(frames, 0x24, 1.0f); // Attack
    CHECK_EQ(1u, static_cast<unsigned>(frames));
    frames = extra::stepActionableGroundFrames(frames, 0x16, 4.0f); // Early landing <= 4f keeps counting
    CHECK_EQ(2u, static_cast<unsigned>(frames));
    frames = extra::stepActionableGroundFrames(frames, 0x16, 5.0f); // Late landing > 4f resets
    CHECK_EQ(0u, static_cast<unsigned>(frames));

    frames = 10;
    CHECK_EQ(0u, static_cast<unsigned>(extra::stepActionableGroundFrames(frames, 0x0, 0.0f)));  // Wait
    CHECK_EQ(0u, static_cast<unsigned>(extra::stepActionableGroundFrames(frames, 0x1, 0.0f)));  // Walk
    CHECK_EQ(0u, static_cast<unsigned>(extra::stepActionableGroundFrames(frames, 0x12, 0.0f))); // SquatWait
    CHECK_EQ(0u, static_cast<unsigned>(extra::stepActionableGroundFrames(frames, 0x1B, 0.0f))); // Guard
    CHECK_EQ(0u, static_cast<unsigned>(extra::stepActionableGroundFrames(frames, 0x49, 0.0f))); // Tumble
    CHECK_EQ(255u, static_cast<unsigned>(extra::stepActionableGroundFrames(255, 0x24, 1.0f)));  // Saturates at 255

    // DisplaySettings defaults and clamping.
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);
    const main::DisplaySettings& def = main::settings().display;
    CHECK_EQ(0u, static_cast<unsigned>(def.heatmap));
    CHECK_EQ(0u, static_cast<unsigned>(def.heatmapBounds));
    CHECK_EQ(60u, static_cast<unsigned>(def.heatmapOpacity));
    CHECK_EQ(5u, static_cast<unsigned>(def.heatmapColorFrames));

    main::DisplaySettings& d = main::settings().display;
    d.heatmap = 99;
    d.heatmapBounds = 9;
    d.heatmapOpacity = 0;
    d.heatmapColorFrames = 0;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(3u, static_cast<unsigned>(d.heatmap));
    CHECK_EQ(1u, static_cast<unsigned>(d.heatmapBounds));
    CHECK_EQ(20u, static_cast<unsigned>(d.heatmapOpacity));
    CHECK_EQ(1u, static_cast<unsigned>(d.heatmapColorFrames));

    d.heatmapOpacity = 250;
    d.heatmapColorFrames = 250;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(100u, static_cast<unsigned>(d.heatmapOpacity));
    CHECK_EQ(30u, static_cast<unsigned>(d.heatmapColorFrames));
}
} // namespace heatmap_unit

// ---- test_input_timing_bar.cpp ----
namespace tmeter_unit {
using namespace tm;
using namespace tm::extra;

namespace {
    TimingStepInput makeInput(s32 frame, s16 status, s16 prev, u8 mode)
    {
        TimingStepInput in;
        memset(&in, 0, sizeof(in));
        in.frame = frame;
        in.status = status;
        in.prevStatus = prev;
        in.actIn = -1;
        in.mode = mode;
        return in;
    }

    void addEv(TimingStepInput& in, s16 status, s16 prev, s16 lCancel = 0)
    {
        if (in.eventCount < kTbMaxEvents)
        {
            TimingStatusEv& e = in.events[in.eventCount++];
            e.status = status;
            e.prev = prev;
            e.lCancel = lCancel;
        }
    }
}

TEST(input_timing_bar, lcancel_hit_early_miss_and_autocancel)
{
    TimingSlotState st;
    tbResetSlot(st);

    // 1. Clean L-cancel hit on frame 3/7 (LA-Basic[90] = 5 on 0x33 -> 0x18).
    TimingStepInput f1 = makeInput(10, game::kStatusAttackAir, game::kStatusJump, kTbModeLCancel);
    addEv(f1, game::kStatusAttackAir, game::kStatusJump, 0);
    tbStepSlot(st, f1);
    CHECK_EQ(static_cast<int>(kTbPhaseHidden), static_cast<int>(st.view.phase));
    CHECK_EQ(1, static_cast<int>(st.lcInAerial));

    // Press L -> LA-Basic[90] = 7 (still hidden mid-air until landing completes).
    TimingStepInput f2 = makeInput(11, game::kStatusAttackAir, game::kStatusAttackAir, kTbModeLCancel);
    f2.lCancelCounter = 7;
    tbStepSlot(st, f2);
    CHECK_EQ(static_cast<int>(kTbPhaseHidden), static_cast<int>(st.view.phase));
    CHECK_EQ(1, static_cast<int>(st.lcPressed));

    // Land on frame 3 of the 7f window (LA-Basic[90] = 5 -> pressFrame = 8 - 5 = 3).
    TimingStepInput f3 = makeInput(13, game::kStatusLandingAttackAir, game::kStatusAttackAir, kTbModeLCancel);
    addEv(f3, game::kStatusLandingAttackAir, game::kStatusAttackAir, 5);
    tbStepSlot(st, f3);
    CHECK_EQ(static_cast<int>(kTbPhaseHold), static_cast<int>(st.view.phase));
    CHECK_EQ(static_cast<int>(kTbKindLCancel), static_cast<int>(st.view.kind));
    CHECK_EQ(static_cast<int>(kTbOutcomeHit), static_cast<int>(st.lastOutcome));
    CHECK_EQ(3, static_cast<int>(st.lastDelta));
    CHECK_EQ(kTbHoldFrames, static_cast<int>(st.holdFrames));
    CHECK_EQ(kTbColGreen, st.view.fillColor);
    CHECK_EQ(1u, st.lCancelHits);

    // Jumping and throwing the next aerial must NEVER hide/preempt the held result!
    TimingStepInput f4 = makeInput(15, game::kStatusAttackAir, game::kStatusJump, kTbModeLCancel);
    addEv(f4, game::kStatusAttackAir, game::kStatusJump, 0);
    tbStepSlot(st, f4);
    CHECK_EQ(static_cast<int>(kTbPhaseHold), static_cast<int>(st.view.phase));
    CHECK_EQ(static_cast<int>(kTbKindLCancel), static_cast<int>(st.view.kind));
    CHECK_EQ(3, static_cast<int>(st.lastDelta));

    // 2. Early press that expires before landing -> Amber (kTbOutcomeEarly).
    tbResetSlot(st);
    TimingStepInput e1 = makeInput(20, game::kStatusAttackAir, game::kStatusFall, kTbModeLCancel);
    addEv(e1, game::kStatusAttackAir, game::kStatusFall, 0);
    e1.lCancelCounter = 7;
    tbStepSlot(st, e1);

    TimingStepInput e2 = makeInput(28, game::kStatusAttackAir, game::kStatusAttackAir, kTbModeLCancel);
    e2.lCancelCounter = -1;
    tbStepSlot(st, e2);
    CHECK_EQ(1, static_cast<int>(st.lcEarlyExpired));

    TimingStepInput e3 = makeInput(29, game::kStatusLandingAttackAir, game::kStatusAttackAir, kTbModeLCancel);
    addEv(e3, game::kStatusLandingAttackAir, game::kStatusAttackAir, -2);
    tbStepSlot(st, e3);
    CHECK_EQ(static_cast<int>(kTbOutcomeEarly), static_cast<int>(st.lastOutcome));
    CHECK_EQ(-3, static_cast<int>(st.lastDelta));
    CHECK_EQ(kTbColAmber, st.view.fillColor);

    // 3. Missed L-cancel with no press -> Red (kTbOutcomeMiss).
    tbResetSlot(st);
    TimingStepInput m1 = makeInput(40, game::kStatusAttackAir, game::kStatusFall, kTbModeLCancel);
    addEv(m1, game::kStatusAttackAir, game::kStatusFall, 0);
    tbStepSlot(st, m1);

    TimingStepInput m2 = makeInput(45, game::kStatusLandingAttackAir, game::kStatusAttackAir, kTbModeLCancel);
    addEv(m2, game::kStatusLandingAttackAir, game::kStatusAttackAir, 0);
    tbStepSlot(st, m2);
    CHECK_EQ(static_cast<int>(kTbOutcomeMiss), static_cast<int>(st.lastOutcome));
    CHECK_EQ(0, static_cast<int>(st.lastDelta));
    CHECK_EQ(kTbColRed, st.view.fillColor);

    // 4. Autocanceled aerial (0x33 -> 0x16) must NOT trigger a miss.
    tbResetSlot(st);
    TimingStepInput ac1 = makeInput(60, game::kStatusAttackAir, game::kStatusFall, kTbModeLCancel);
    addEv(ac1, game::kStatusAttackAir, game::kStatusFall, 0);
    tbStepSlot(st, ac1);

    TimingStepInput ac2 = makeInput(65, game::kStatusLanding, game::kStatusAttackAir, kTbModeLCancel);
    addEv(ac2, game::kStatusLanding, game::kStatusAttackAir, 0);
    tbStepSlot(st, ac2);
    CHECK_EQ(static_cast<int>(kTbPhaseHidden), static_cast<int>(st.view.phase));
    CHECK_EQ(0u, st.eventCount);
}

TEST(input_timing_bar, wavedash_perfect_mid_late_and_whiff)
{
    TimingSlotState st;
    tbResetSlot(st);

    // 1. P+ 1-frame earlier physics: 0x0A -> 0x0B -> 0x21 -> 0x19 all on one frame!
    TimingStepInput f1 = makeInput(100, game::kStatusJumpSquat, 0, kTbModeWavedash);
    f1.jumpSquatLen = 4;
    addEv(f1, game::kStatusJumpSquat, 0);
    tbStepSlot(st, f1);
    CHECK_EQ(static_cast<int>(kTbPhaseHidden), static_cast<int>(st.view.phase));
    CHECK_EQ(1, static_cast<int>(st.wdPhase));

    TimingStepInput f2 = makeInput(104, game::kStatusLandingFallSpecial, game::kStatusJumpSquat, kTbModeWavedash);
    addEv(f2, game::kStatusJump, game::kStatusJumpSquat);
    addEv(f2, game::kStatusEscapeAir, game::kStatusJump);
    addEv(f2, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    tbStepSlot(st, f2);
    CHECK_EQ(static_cast<int>(kTbPhaseHold), static_cast<int>(st.view.phase));
    CHECK_EQ(static_cast<int>(kTbOutcomeHit), static_cast<int>(st.lastOutcome));
    CHECK_EQ(1, static_cast<int>(st.lastDelta));
    CHECK_EQ(kTbColGreen, st.view.fillColor);
    CHECK_EQ(1u, st.wavedashHits);

    // Subsequent jumpsquat/airborne frames must keep the held Wavedash bar rock-steady!
    TimingStepInput f3 = makeInput(106, game::kStatusJumpSquat, 0, kTbModeWavedash);
    addEv(f3, game::kStatusJumpSquat, 0);
    tbStepSlot(st, f3);
    CHECK_EQ(static_cast<int>(kTbPhaseHold), static_cast<int>(st.view.phase));
    CHECK_EQ(static_cast<int>(kTbKindWavedash), static_cast<int>(st.view.kind));

    // 2. 3-frame wavedash -> Cyan (kTbOutcomeLate).
    tbResetSlot(st);
    TimingStepInput m1 = makeInput(120, game::kStatusJumpSquat, 0, kTbModeWavedash);
    addEv(m1, game::kStatusJumpSquat, 0);
    tbStepSlot(st, m1);

    TimingStepInput m2 = makeInput(124, game::kStatusJump, game::kStatusJumpSquat, kTbModeWavedash);
    addEv(m2, game::kStatusJump, game::kStatusJumpSquat);
    tbStepSlot(st, m2);
    CHECK_EQ(static_cast<int>(kTbPhaseHidden), static_cast<int>(st.view.phase));
    CHECK_EQ(2, static_cast<int>(st.wdPhase));

    TimingStepInput m3 = makeInput(126, game::kStatusLandingFallSpecial, game::kStatusJump, kTbModeWavedash);
    addEv(m3, game::kStatusEscapeAir, game::kStatusJump);
    addEv(m3, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    tbStepSlot(st, m3);
    CHECK_EQ(static_cast<int>(kTbOutcomeLate), static_cast<int>(st.lastOutcome));
    CHECK_EQ(3, static_cast<int>(st.lastDelta));
    CHECK_EQ(kTbColCyan, st.view.fillColor);

    // 3. 6-frame late wavedash -> Red (kTbOutcomeMiss).
    tbResetSlot(st);
    TimingStepInput l1 = makeInput(150, game::kStatusJumpSquat, 0, kTbModeWavedash);
    addEv(l1, game::kStatusJumpSquat, 0);
    tbStepSlot(st, l1);
    TimingStepInput l2 = makeInput(154, game::kStatusJump, game::kStatusJumpSquat, kTbModeWavedash);
    addEv(l2, game::kStatusJump, game::kStatusJumpSquat);
    tbStepSlot(st, l2);
    TimingStepInput l3 = makeInput(159, game::kStatusLandingFallSpecial, game::kStatusJump, kTbModeWavedash);
    addEv(l3, game::kStatusEscapeAir, game::kStatusJump);
    addEv(l3, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    tbStepSlot(st, l3);
    CHECK_EQ(static_cast<int>(kTbOutcomeMiss), static_cast<int>(st.lastOutcome));
    CHECK_EQ(6, static_cast<int>(st.lastDelta));
    CHECK_EQ(kTbColRed, st.view.fillColor);

    // 4. Upward airdodge whiff (0x21 -> 0x0E Fall) -> Red miss.
    tbResetSlot(st);
    TimingStepInput w1 = makeInput(180, game::kStatusJumpSquat, 0, kTbModeWavedash);
    addEv(w1, game::kStatusJumpSquat, 0);
    tbStepSlot(st, w1);
    TimingStepInput w2 = makeInput(184, game::kStatusEscapeAir, game::kStatusJumpSquat, kTbModeWavedash);
    addEv(w2, game::kStatusJump, game::kStatusJumpSquat);
    addEv(w2, game::kStatusEscapeAir, game::kStatusJump);
    tbStepSlot(st, w2);
    TimingStepInput w3 = makeInput(212, game::kStatusFall, game::kStatusEscapeAir, kTbModeWavedash);
    addEv(w3, game::kStatusFall, game::kStatusEscapeAir);
    tbStepSlot(st, w3);
    CHECK_EQ(static_cast<int>(kTbOutcomeMiss), static_cast<int>(st.lastOutcome));
    CHECK_EQ(kTbColRed, st.view.fillColor);

    // 5. Short-Hop 1f Grace alignment: 2f short-hop grades Hit when Grace On, Late when Off;
    //    full-hop 2f stays Late even when Grace On, and lastDelta stays honest (2 = +1f).
    for (int mode = 0; mode < 3; mode++)
    {
        tbResetSlot(st);
        const bool isShortHop = (mode != 2);
        const u8 noGrace = (mode == 1) ? 1u : 0u;
        TimingStepInput g1 = makeInput(300, game::kStatusJumpSquat, 0, kTbModeWavedash);
        g1.wdNoShortHopGrace = noGrace;
        addEv(g1, game::kStatusJumpSquat, 0);
        tbStepSlot(st, g1);

        TimingStepInput g2 = makeInput(304, game::kStatusJump, game::kStatusJumpSquat, kTbModeWavedash);
        g2.wdNoShortHopGrace = noGrace;
        addEv(g2, game::kStatusJump, game::kStatusJumpSquat);
        if (isShortHop)
        {
            g2.events[0].flags = (1u << 6);
        }
        tbStepSlot(st, g2);

        TimingStepInput g3 = makeInput(305, game::kStatusLandingFallSpecial, game::kStatusJump, kTbModeWavedash);
        g3.wdNoShortHopGrace = noGrace;
        addEv(g3, game::kStatusEscapeAir, game::kStatusJump);
        addEv(g3, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
        tbStepSlot(st, g3);

        CHECK_EQ(2, static_cast<int>(st.lastDelta)); // Always truthful 2f (+1f Late) delta!
        if (mode == 0)
        {
            CHECK_EQ(static_cast<int>(kTbOutcomeHit), static_cast<int>(st.lastOutcome));
            CHECK_EQ(kTbColGreen, st.view.fillColor);
            CHECK_EQ(1u, st.wavedashHits);
        }
        else
        {
            CHECK_EQ(static_cast<int>(kTbOutcomeLate), static_cast<int>(st.lastOutcome));
            CHECK_EQ(kTbColCyan, st.view.fillColor);
            CHECK_EQ(0u, st.wavedashHits);
        }
    }
}

TEST(input_timing_bar, retired_modes_and_mode_switch_hide_stale_holds)
{
    TimingSlotState st;
    tbResetSlot(st);

    // Retired modes (3 = ActOut, 4 = Both) and Off (0) stay completely hidden.
    for (u8 retired = 3u; retired <= 4u; retired++)
    {
        TimingStepInput a = makeInput(200, game::kStatusAttackAir, game::kStatusJump, retired);
        addEv(a, game::kStatusAttackAir, game::kStatusJump, 0);
        tbStepSlot(st, a);
        CHECK_EQ(static_cast<int>(kTbPhaseHidden), static_cast<int>(st.view.phase));
        CHECK_EQ(0, static_cast<int>(st.holdFrames));
    }

    // Complete an L-Cancel hit -> hold active; switching to Wavedash mode hides the stale L-Cancel hold.
    TimingStepInput lc1 = makeInput(210, game::kStatusAttackAir, game::kStatusJump, kTbModeLCancel);
    addEv(lc1, game::kStatusAttackAir, game::kStatusJump, 0);
    tbStepSlot(st, lc1);
    TimingStepInput lc2 = makeInput(213, game::kStatusLandingAttackAir, game::kStatusAttackAir, kTbModeLCancel);
    addEv(lc2, game::kStatusLandingAttackAir, game::kStatusAttackAir, 5);
    tbStepSlot(st, lc2);
    CHECK_EQ(static_cast<int>(kTbPhaseHold), static_cast<int>(st.view.phase));

    TimingStepInput sw = makeInput(214, game::kStatusWait, game::kStatusLandingAttackAir, kTbModeWavedash);
    tbStepSlot(st, sw);
    CHECK_EQ(static_cast<int>(kTbPhaseHidden), static_cast<int>(st.view.phase));

    // Off mode clears hold cleanly.
    TimingStepInput off = makeInput(250, game::kStatusAttackAir, game::kStatusJump, kTbModeOff);
    addEv(off, game::kStatusAttackAir, game::kStatusJump);
    tbStepSlot(st, off);
    CHECK_EQ(static_cast<int>(kTbPhaseHidden), static_cast<int>(st.view.phase));
    CHECK_EQ(0, static_cast<int>(st.holdFrames));
}

TEST(input_timing_bar, platform_waveland_elevation_does_not_fire_red_wavedash_miss)
{
    TimingSlotState st;
    tbResetSlot(st);

    // 1. Jump from main floor (y=0) and waveland onto a platform (y=27.2) 8f after
    // takeoff: must NOT fire RED kTbOutcomeMiss Wavedash bar!
    TimingStepInput p1 = makeInput(10, game::kStatusJumpSquat, game::kStatusWait, kTbModeWavedash);
    p1.posY = 0.0f;
    addEv(p1, game::kStatusJumpSquat, game::kStatusWait);
    tbStepSlot(st, p1);

    TimingStepInput p2 = makeInput(14, game::kStatusJump, game::kStatusJumpSquat, kTbModeWavedash);
    p2.posY = 2.0f;
    addEv(p2, game::kStatusJump, game::kStatusJumpSquat);
    tbStepSlot(st, p2);

    TimingStepInput p3 = makeInput(21, game::kStatusLandingFallSpecial, game::kStatusJump, kTbModeWavedash);
    p3.posY = 27.2f;
    addEv(p3, game::kStatusEscapeAir, game::kStatusJump);
    addEv(p3, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    tbStepSlot(st, p3);
    CHECK_EQ(0, static_cast<int>(st.wdPhase));
    CHECK_EQ(static_cast<int>(kTbPhaseHidden), static_cast<int>(st.view.phase));
    CHECK_EQ(0u, st.eventCount);

    // 2. Jump from platform (y=27.2) and waveland down onto main floor (y=0.0):
    // also ignored as an elevated waveland (no false RED miss).
    tbResetSlot(st);
    TimingStepInput d1 = makeInput(40, game::kStatusJumpSquat, game::kStatusWait, kTbModeWavedash);
    d1.posY = 27.2f;
    addEv(d1, game::kStatusJumpSquat, game::kStatusWait);
    tbStepSlot(st, d1);

    TimingStepInput d2 = makeInput(44, game::kStatusJump, game::kStatusJumpSquat, kTbModeWavedash);
    d2.posY = 29.0f;
    addEv(d2, game::kStatusJump, game::kStatusJumpSquat);
    tbStepSlot(st, d2);

    TimingStepInput d3 = makeInput(51, game::kStatusLandingFallSpecial, game::kStatusJump, kTbModeWavedash);
    d3.posY = 0.0f;
    addEv(d3, game::kStatusEscapeAir, game::kStatusJump);
    addEv(d3, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    tbStepSlot(st, d3);
    CHECK_EQ(0, static_cast<int>(st.wdPhase));
    CHECK_EQ(static_cast<int>(kTbPhaseHidden), static_cast<int>(st.view.phase));
    CHECK_EQ(0u, st.eventCount);

    // 3. Flat-ground late wavedash (|dy| = 0.5 < 3.0f, e.g. slight slope or FoD drift)
    // still reports RED kTbOutcomeMiss normally.
    tbResetSlot(st);
    TimingStepInput f1 = makeInput(80, game::kStatusJumpSquat, game::kStatusWait, kTbModeWavedash);
    f1.posY = 10.0f;
    addEv(f1, game::kStatusJumpSquat, game::kStatusWait);
    tbStepSlot(st, f1);

    TimingStepInput f2 = makeInput(84, game::kStatusJump, game::kStatusJumpSquat, kTbModeWavedash);
    f2.posY = 11.5f;
    addEv(f2, game::kStatusJump, game::kStatusJumpSquat);
    tbStepSlot(st, f2);

    TimingStepInput f3 = makeInput(89, game::kStatusLandingFallSpecial, game::kStatusJump, kTbModeWavedash);
    f3.posY = 10.5f;
    addEv(f3, game::kStatusEscapeAir, game::kStatusJump);
    addEv(f3, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    tbStepSlot(st, f3);
    CHECK_EQ(static_cast<int>(kTbOutcomeMiss), static_cast<int>(st.lastOutcome));
    CHECK_EQ(6, static_cast<int>(st.lastDelta));
    CHECK_EQ(kTbColRed, st.view.fillColor);
}

TEST(input_timing_bar, jumpsquat_frame1_auto_lcancel_and_agt_not_miss)
{
    TimingSlotState st;
    tbResetSlot(st);

    // 1. JumpSquat frame tracking counts 1..4 cleanly without emitting an active unrendered view.
    TimingStepInput js1 = makeInput(10, game::kStatusJumpSquat, game::kStatusWait, kTbModeWavedash);
    js1.jumpSquatLen = 4;
    addEv(js1, game::kStatusJumpSquat, game::kStatusWait);
    tbStepSlot(st, js1);
    CHECK_EQ(1, static_cast<int>(st.wdSquatFrames));

    TimingStepInput js2 = makeInput(11, game::kStatusJumpSquat, game::kStatusJumpSquat, kTbModeWavedash);
    js2.jumpSquatLen = 4;
    tbStepSlot(st, js2);
    CHECK_EQ(2, static_cast<int>(st.wdSquatFrames));

    TimingStepInput js3 = makeInput(12, game::kStatusJumpSquat, game::kStatusJumpSquat, kTbModeWavedash);
    js3.jumpSquatLen = 4;
    tbStepSlot(st, js3);
    CHECK_EQ(3, static_cast<int>(st.wdSquatFrames));

    TimingStepInput js4 = makeInput(13, game::kStatusJumpSquat, game::kStatusJumpSquat, kTbModeWavedash);
    js4.jumpSquatLen = 4;
    tbStepSlot(st, js4);
    CHECK_EQ(4, static_cast<int>(st.wdSquatFrames));

    // 2. Auto L-Cancel rule still flashes RED MISS on the L-Cancel Timing Bar when landing unpressed.
    tbResetSlot(st);
    TimingStepInput alc1 = makeInput(40, game::kStatusAttackAir, game::kStatusFall, kTbModeLCancel);
    alc1.autoLCancel = 1;
    addEv(alc1, game::kStatusAttackAir, game::kStatusFall, 0);
    tbStepSlot(st, alc1);

    TimingStepInput alc2 = makeInput(45, game::kStatusLandingAttackAir, game::kStatusAttackAir, kTbModeLCancel);
    alc2.autoLCancel = 1;
    addEv(alc2, game::kStatusLandingAttackAir, game::kStatusAttackAir, 0);
    tbStepSlot(st, alc2);
    CHECK_EQ(static_cast<int>(kTbPhaseHold), static_cast<int>(st.view.phase));
    CHECK_EQ(static_cast<int>(kTbOutcomeMiss), static_cast<int>(st.lastOutcome));
    CHECK_EQ(1u, st.eventCount);

    // Still shows Early amber if player actively pressed too early with ALC on.
    tbResetSlot(st);
    TimingStepInput alce1 = makeInput(60, game::kStatusAttackAir, game::kStatusFall, kTbModeLCancel);
    alce1.autoLCancel = 1;
    alce1.lCancelCounter = 7;
    addEv(alce1, game::kStatusAttackAir, game::kStatusFall, 0);
    tbStepSlot(st, alce1);

    TimingStepInput alce2 = makeInput(69, game::kStatusLandingAttackAir, game::kStatusAttackAir, kTbModeLCancel);
    alce2.autoLCancel = 1;
    addEv(alce2, game::kStatusLandingAttackAir, game::kStatusAttackAir, -2);
    tbStepSlot(st, alce2);
    CHECK_EQ(static_cast<int>(kTbOutcomeEarly), static_cast<int>(st.lastOutcome));
    CHECK_EQ(kTbColAmber, st.view.fillColor);

    // 3. Aerial Glide Toss (EscapeAir -> ItemThrow) clears wdPhase without RED MISS.
    tbResetSlot(st);
    TimingStepInput agt1 = makeInput(100, game::kStatusJumpSquat, 0, kTbModeWavedash);
    addEv(agt1, game::kStatusJumpSquat, 0);
    tbStepSlot(st, agt1);

    TimingStepInput agt2 = makeInput(104, game::kStatusEscapeAir, game::kStatusJumpSquat, kTbModeWavedash);
    addEv(agt2, game::kStatusJump, game::kStatusJumpSquat);
    addEv(agt2, game::kStatusEscapeAir, game::kStatusJump);
    tbStepSlot(st, agt2);
    CHECK_EQ(3, static_cast<int>(st.wdPhase));

    TimingStepInput agt3 = makeInput(106, game::kStatusItemThrow, game::kStatusEscapeAir, kTbModeWavedash);
    addEv(agt3, game::kStatusItemThrow, game::kStatusEscapeAir);
    tbStepSlot(st, agt3);
    CHECK_EQ(0, static_cast<int>(st.wdPhase));
    CHECK_EQ(static_cast<int>(kTbPhaseHidden), static_cast<int>(st.view.phase));
    CHECK_EQ(0u, st.eventCount);
}

TEST(input_timing_bar, osd_menu_row_and_description)
{
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);
    const ui::MenuDef& menu = ui::labMenu();
    const ui::Page& ovlPage = *menu.pages[ui::pages::P_HUD_OVERLAYS];
    const int meterRow = 2;
    CHECK_STR("Input Timing Bar", ovlPage.options[meterRow].name);
    CHECK_EQ(static_cast<int>(ui::kKindChoice), static_cast<int>(ovlPage.options[meterRow].kind));
    CHECK_EQ(static_cast<int>(main::kTimingBarCount - 1), static_cast<int>(ovlPage.options[meterRow].max));
    CHECK_EQ(static_cast<int>(main::kTimingBarOff), static_cast<int>(ovlPage.options[meterRow].def));
    CHECK(ovlPage.options[meterRow].enabled != NULL);
    const char* desc = extra::optionDesc(ui::pages::P_HUD_OVERLAYS, static_cast<u8>(meterRow));
    REQUIRE(desc != NULL && desc[0] != '\0');
}

TEST(display_viz, di_guides_deduped_arrows_study_gate_and_state_colors)
{
    // 1. Survival vs Max Combo DI perpendicular opposite invariant.
    extra::DiVectorResult surv = extra::resolveSurvivalDi(2.0f, 1.5f, 10.0f, 0.0f, 1.0f);
    extra::DiVectorResult combo = extra::resolveMaxComboDi(2.0f, 1.5f, 10.0f, 0.0f, 1.0f);
    CHECK(combo.overridden);
    CHECK(std::fabs(combo.dx + surv.dx) < 0.001f);
    CHECK(std::fabs(combo.dy + surv.dy) < 0.001f);

    // 2. Hitbox Color Mode is cleanly decoupled from Launch Arrows (3 choices: Default / Property / Priority).
    CHECK(!extra::hitboxColorIsPriority(main::kHitboxColorDefault));
    CHECK(!extra::hitboxColorIsPriority(main::kHitboxColorProperty));
    CHECK(extra::hitboxColorIsPriority(main::kHitboxColorPriority));

    // 3. Hitbox Launch-Angle Arrows: Sakurai (361), Meteor (270), Autolink (>= 362), 360 -> 0 deg.
    extra::HitboxArrowSpec sak = extra::computeHitboxLaunchArrow(361, 1.0f, 0.0f, 0.0f, 4.0f);
    CHECK_EQ(static_cast<int>(extra::kHitboxArrowSakurai), static_cast<int>(sak.kind));
    CHECK_EQ(0xFACC15FFu, sak.color);
    CHECK(sak.tipX > 0.0f && sak.tipY > 0.0f);

    extra::HitboxArrowSpec sakLeft = extra::computeHitboxLaunchArrow(361, -1.0f, 0.0f, 0.0f, 4.0f);
    CHECK(sakLeft.tipX < 0.0f && sakLeft.tipY > 0.0f);

    extra::HitboxArrowSpec met = extra::computeHitboxLaunchArrow(270, 1.0f, 1.0f, 2.0f, 4.0f);
    CHECK_EQ(static_cast<int>(extra::kHitboxArrowFixed), static_cast<int>(met.kind));
    CHECK_EQ(0xE879F9FFu, met.color);
    CHECK(met.tipY < 2.0f);

    extra::HitboxArrowSpec autoL = extra::computeHitboxLaunchArrow(365, 1.0f, 3.0f, 4.0f, 4.0f);
    CHECK_EQ(static_cast<int>(extra::kHitboxArrowAutolink), static_cast<int>(autoL.kind));
    CHECK_EQ(0x38E8FFFFu, autoL.color);

    // Angle 360 wraps to fixed 0 deg (not Autolink).
    extra::HitboxArrowSpec a360 = extra::computeHitboxLaunchArrow(360, 1.0f, 0.0f, 0.0f, 4.0f);
    CHECK_EQ(static_cast<int>(extra::kHitboxArrowFixed), static_cast<int>(a360.kind));
    CHECK(a360.tipX > 3.0f && std::fabs(a360.tipY) < 0.05f);

    // 4. Launch Arrow deduping: 1 arrow per distinct angle group, picking sweetspot (highest power, lowest id tie-break).
    const extra::HitboxArrowCandidate cands[5] = {
        {0, 12, 361, 1.0f, 2.0f, 3.5f},  // Sakurai sourspot
        {1, 16, 361, 5.0f, 2.0f, 4.0f},  // Sakurai sweetspot (must win group 361)
        {2, 16, 361, 9.0f, 2.0f, 4.0f},  // Sakurai tie power, higher id (loses to id 1)
        {3, 14, 270, 3.0f, -1.0f, 3.0f}, // Meteor (distinct group 270)
        {4, 8, 365, 2.0f, 6.0f, 3.0f}    // Autolink (distinct group 362)
    };
    extra::HitboxArrowSpec dedup[8];
    int nOut = extra::selectDedupedHitboxArrows(cands, 5, 1.0f, dedup, 8);
    CHECK_EQ(3, nOut);
    CHECK_EQ(static_cast<int>(extra::kHitboxArrowSakurai), static_cast<int>(dedup[0].kind));
    CHECK_NEAR(5.0f, dedup[0].cx, 0.001f); // id 1 sweetspot won over id 0 and id 2
    CHECK_EQ(static_cast<int>(extra::kHitboxArrowFixed), static_cast<int>(dedup[1].kind));
    CHECK_NEAR(3.0f, dedup[1].cx, 0.001f);
    CHECK_EQ(static_cast<int>(extra::kHitboxArrowAutolink), static_cast<int>(dedup[2].kind));
    CHECK_NEAR(2.0f, dedup[2].cx, 0.001f);

    // Bounded O(1) hitboxSinCosDeg handles huge angles and NaN cleanly without hanging.
    float s = -1.0f, c = -1.0f;
    float nanVal = 0.0f;
    nanVal = nanVal / nanVal;
    extra::hitboxSinCosDeg(nanVal, s, c);
    CHECK_EQ(0.0f, s);
    CHECK_EQ(1.0f, c);
    extra::hitboxSinCosDeg(1e12f, s, c);
    CHECK_EQ(0.0f, s);
    CHECK_EQ(1.0f, c);

    // 5. StudyDisplayMode gating: Off / Frame Adv / Always.
    CHECK(!main::studyDisplayActive(main::kStudyOff, false));
    CHECK(!main::studyDisplayActive(main::kStudyOff, true));
    CHECK(!main::studyDisplayActive(main::kStudyFrameAdv, false));
    CHECK(main::studyDisplayActive(main::kStudyFrameAdv, true));
    CHECK(main::studyDisplayActive(main::kStudyAlways, false));
    CHECK(main::studyDisplayActive(main::kStudyAlways, true));

    // 6. Extended state_colors.h Layer 3: Option B Solar Gold DI palette, Timing Bar terrain, Action Overlay tints (all 4 CB modes).
    CHECK_EQ(0xFFD400FFu, ui::diLineColor(ui::kDiLineLive, main::kColorblindOff));
    CHECK_EQ(0xF8FAFCFFu, ui::diLineColor(ui::kDiLineLive, main::kColorblindDeuteran));
    CHECK_EQ(0xF8FAFCFFu, ui::diLineColor(ui::kDiLineLive, main::kColorblindProtan));
    CHECK_EQ(0xF8FAFCFFu, ui::diLineColor(ui::kDiLineLive, main::kColorblindTritan));
    for (u8 m = 0; m < main::kColorblindCount; m++)
    {
        gfx::Rgba liveCol = ui::diLineColor(ui::kDiLineLive, m);
        gfx::Rgba survCol = ui::diLineColor(ui::kDiLineSurvival, m);
        gfx::Rgba combCol = ui::diLineColor(ui::kDiLineCombo, m);
        CHECK((liveCol & 0xFFFFFF00u) != (survCol & 0xFFFFFF00u));
        CHECK((survCol & 0xFFFFFF00u) != (combCol & 0xFFFFFF00u));
        CHECK_EQ(0xCCu, static_cast<u32>(survCol & 0xFFu));
        CHECK_EQ(0xD2u, static_cast<u32>(combCol & 0xFFu));

        // Timing Bar terrain + hitlag underline always legible & distinct.
        CHECK_EQ(0xF4FAFFFFu, ui::timingTerrainColor(ui::kTimingHitlag, m));
        CHECK(ui::timingTerrainColor(ui::kTimingWindow, m) != ui::timingTerrainColor(ui::kTimingEarlyLate, m));
        CHECK(ui::timingWavedashColor(0, m) != ui::timingWavedashColor(7, m));

        // Overlay tint Red (2) != Green (3) in every CB mode; choice 0 (None) and 1 (Play Sound) return 0.
        CHECK_EQ(0u, ui::overlayTintRgba(0, m));
        CHECK_EQ(0u, ui::overlayTintRgba(1, m));
        CHECK(ui::overlayTintRgba(2, m) != ui::overlayTintRgba(3, m));
    }
    // Standard overlay Red (index 2 after Play Sound promoted to 1) preserves exact locked RGBA 0xE63746AF.
    CHECK_EQ(0xE63746AFu, ui::overlayTintRgba(2, main::kColorblindOff));
}

TEST(input_timing_bar, same_frame_aerial_edge_cancel_exempt_from_missed_lcancel)
{
    // 1. Timing Bar: 0x33 -> 0x18 -> 0x0E Fall on the same frame with no trigger does not fire Miss.
    TimingSlotState tmSlot;
    tbResetSlot(tmSlot);
    TimingStepInput ti = makeInput(100, game::kStatusAttackAir, game::kStatusJumpAerial, kTbModeLCancel);
    addEv(ti, game::kStatusAttackAir, game::kStatusJumpAerial, 0);
    tbStepSlot(tmSlot, ti);

    TimingStepInput ti2 = makeInput(101, game::kStatusFall, game::kStatusAttackAir, kTbModeLCancel);
    addEv(ti2, game::kStatusLandingAttackAir, game::kStatusAttackAir, 0);
    addEv(ti2, game::kStatusFall, game::kStatusLandingAttackAir, 0);
    tbStepSlot(tmSlot, ti2);
    CHECK_EQ(static_cast<int>(kTbKindNone), static_cast<int>(tmSlot.holdKind));

    // 2. Primary L-Cancel core engine: same-frame edge-cancel increments neither total nor misses.
    extra::LcCoreState lc;
    extra::lcCoreResetAll(lc);
    extra::LcFrameInput li;
    memset(&li, 0, sizeof(li));
    li.frame = 100;
    li.status = game::kStatusAttackAir;
    li.prevStatus = game::kStatusJumpAerial;
    li.eventCount = 1;
    li.events[0].status = game::kStatusAttackAir;
    li.events[0].prev = game::kStatusJumpAerial;
    extra::lcCoreStep(lc, li, NULL);

    memset(&li, 0, sizeof(li));
    li.frame = 101;
    li.status = game::kStatusFall;
    li.prevStatus = game::kStatusAttackAir;
    li.eventCount = 2;
    li.events[0].status = game::kStatusLandingAttackAir;
    li.events[0].prev = game::kStatusAttackAir;
    li.events[0].lCancel = 0;
    li.events[1].status = game::kStatusFall;
    li.events[1].prev = game::kStatusLandingAttackAir;
    CHECK(!extra::lcCoreStep(lc, li, NULL));
    CHECK_EQ(0u, lc.stats.total);
    CHECK_EQ(0u, lc.seq);

    // 3. Auto L-Cancel ON + early L press: same-frame edge-cancel still exempt (neither Auto hit nor amber Early).
    tbResetSlot(tmSlot);
    ti = makeInput(200, game::kStatusAttackAir, game::kStatusJumpAerial, kTbModeLCancel);
    ti.autoLCancel = 1;
    ti.guardEdge = 1;
    addEv(ti, game::kStatusAttackAir, game::kStatusJumpAerial, 0);
    tbStepSlot(tmSlot, ti);
    ti2 = makeInput(201, game::kStatusFall, game::kStatusAttackAir, kTbModeLCancel);
    ti2.autoLCancel = 1;
    addEv(ti2, game::kStatusLandingAttackAir, game::kStatusAttackAir, 0);
    addEv(ti2, game::kStatusFall, game::kStatusLandingAttackAir, 0);
    tbStepSlot(tmSlot, ti2);
    CHECK_EQ(static_cast<int>(kTbKindNone), static_cast<int>(tmSlot.holdKind));

    extra::lcCoreResetAll(lc);
    memset(&li, 0, sizeof(li));
    li.frame = 200;
    li.autoLCancelActive = 1;
    li.status = game::kStatusAttackAir;
    li.prevStatus = game::kStatusJumpAerial;
    li.eventCount = 1;
    li.events[0].status = game::kStatusAttackAir;
    li.events[0].prev = game::kStatusJumpAerial;
    extra::lcCoreStep(lc, li, NULL);
    memset(&li, 0, sizeof(li));
    li.frame = 201;
    li.autoLCancelActive = 1;
    li.status = game::kStatusFall;
    li.prevStatus = game::kStatusAttackAir;
    li.eventCount = 2;
    li.events[0].status = game::kStatusLandingAttackAir;
    li.events[0].prev = game::kStatusAttackAir;
    li.events[0].lCancel = 0;
    li.events[1].status = game::kStatusFall;
    li.events[1].prev = game::kStatusLandingAttackAir;
    CHECK(!extra::lcCoreStep(lc, li, NULL));
    CHECK_EQ(0u, lc.stats.total);
    CHECK_EQ(0u, lc.stats.autoSuccesses);
}

// Programmatic Deuteran/Protan/Tritan perceptual color-distance audit across state_colors.h (0 B on Wii).
static double srgbToLin(u8 c)
{
    double v = static_cast<double>(c) / 255.0;
    return v <= 0.04045 ? (v / 12.92) : pow((v + 0.055) / 1.055, 2.4);
}

static void simCvdLinear(u8 cbMode, double r, double g, double b, double& outR, double& outG, double& outB)
{
    // Vienot / Machado linear-RGB dichromacy simulation matrices (Off = identity).
    if (cbMode == main::kColorblindDeuteran)
    {
        outR = 0.29031 * r + 0.70969 * g + 0.00000 * b;
        outG = 0.29031 * r + 0.70969 * g + 0.00000 * b;
        outB = -0.02197 * r + 0.02197 * g + 1.00000 * b;
    }
    else if (cbMode == main::kColorblindProtan)
    {
        outR = 0.10889 * r + 0.89111 * g + 0.00000 * b;
        outG = 0.10889 * r + 0.89111 * g + 0.00000 * b;
        outB = 0.00447 * r - 0.00447 * g + 1.00000 * b;
    }
    else if (cbMode == main::kColorblindTritan)
    {
        outR = 1.00000 * r + 0.15236 * g - 0.15236 * b;
        outG = 0.00000 * r + 0.86717 * g + 0.13283 * b;
        outB = 0.00000 * r + 0.86717 * g + 0.13283 * b;
    }
    else
    {
        outR = r; outG = g; outB = b;
    }
    if (outR < 0.0) outR = 0.0; else if (outR > 1.0) outR = 1.0;
    if (outG < 0.0) outG = 0.0; else if (outG > 1.0) outG = 1.0;
    if (outB < 0.0) outB = 0.0; else if (outB > 1.0) outB = 1.0;
}

static double labF(double t)
{
    return t > 0.008856 ? cbrt(t) : (7.787 * t + 16.0 / 116.0);
}

static void rgbaToSimulatedLab(gfx::Rgba c, u8 cbMode, double& L, double& A, double& B)
{
    double r = srgbToLin(static_cast<u8>((c >> 24) & 0xFFu));
    double g = srgbToLin(static_cast<u8>((c >> 16) & 0xFFu));
    double b = srgbToLin(static_cast<u8>((c >> 8) & 0xFFu));
    double sr, sg, sb;
    simCvdLinear(cbMode, r, g, b, sr, sg, sb);
    double x = (0.4124564 * sr + 0.3575761 * sg + 0.1804375 * sb) / 0.95047;
    double y = (0.2126729 * sr + 0.7151522 * sg + 0.0721750 * sb) / 1.00000;
    double z = (0.0193339 * sr + 0.1191920 * sg + 0.9503041 * sb) / 1.08883;
    double fx = labF(x), fy = labF(y), fz = labF(z);
    L = 116.0 * fy - 16.0;
    A = 500.0 * (fx - fy);
    B = 200.0 * (fy - fz);
}

static double cvdDeltaE(gfx::Rgba c1, gfx::Rgba c2, u8 cbMode)
{
    double l1, a1, b1, l2, a2, b2;
    rgbaToSimulatedLab(c1, cbMode, l1, a1, b1);
    rgbaToSimulatedLab(c2, cbMode, l2, a2, b2);
    double dl = l1 - l2, da = a1 - a2, db = b1 - b2;
    return sqrt(dl * dl + da * da + db * db);
}

TEST(display_viz, state_colors_colorblind_perceptual_distance_audit)
{
    for (u8 m = 0; m < main::kColorblindCount; m++)
    {
        // Layer 1: Good / Okay / Bad grading hues must stay unmistakably separable under target vision.
        gfx::Rgba good = ui::gradeColor(ui::kGradeGood, m);
        gfx::Rgba okay = ui::gradeColor(ui::kGradeOkay, m);
        gfx::Rgba bad  = ui::gradeColor(ui::kGradeBad, m);
        CHECK(cvdDeltaE(good, bad, m)  >= 28.0);
        CHECK(cvdDeltaE(good, okay, m) >= 22.0);
        CHECK(cvdDeltaE(okay, bad, m)  >= 22.0);

        // Layer 2: All co-occurring Action-State pairs across Frame Meter, Fighter Bars, and Ledgedash HUD.
        static const u8 kStatePairs[][2] = {
            {ui::kStateColorActionable, ui::kStateColorStrike},
            {ui::kStateColorActionable, ui::kStateColorLag},
            {ui::kStateColorActionable, ui::kStateColorStun},
            {ui::kStateColorActionable, ui::kStateColorGrab},
            {ui::kStateColorActionable, ui::kStateColorDodge},
            {ui::kStateColorActionable, ui::kStateColorStartup},
            {ui::kStateColorStartup,    ui::kStateColorStrike},
            {ui::kStateColorStartup,    ui::kStateColorGrab},
            {ui::kStateColorStartup,    ui::kStateColorLag},
            {ui::kStateColorStartup,    ui::kStateColorStun},
            {ui::kStateColorStartup,    ui::kStateColorDodge},
            {ui::kStateColorStrike,     ui::kStateColorGrab},
            {ui::kStateColorStrike,     ui::kStateColorLag},
            {ui::kStateColorStrike,     ui::kStateColorStun},
            {ui::kStateColorGrab,       ui::kStateColorLag},
            {ui::kStateColorGrab,       ui::kStateColorStun},
            {ui::kStateColorGrab,       ui::kStateColorDodge},
            {ui::kStateColorLag,        ui::kStateColorStun},
            {ui::kStateColorLag,        ui::kStateColorLedge},
            {ui::kStateColorGalint,     ui::kStateColorLag},
            {ui::kStateColorGalint,     ui::kStateColorDrop}
        };
        for (unsigned p = 0; p < sizeof(kStatePairs) / sizeof(kStatePairs[0]); p++)
        {
            CHECK(cvdDeltaE(ui::stateColor(kStatePairs[p][0], m),
                            ui::stateColor(kStatePairs[p][1], m), m) >= 20.0);
        }

        // Layer 3: DI trajectory guides (incl. SDI-A/B and Blast), Timing Bar terrain, and 8-step Wavedash ramps.
        gfx::Rgba liveDi = ui::diLineColor(ui::kDiLineLive, m);
        gfx::Rgba survDi = ui::diLineColor(ui::kDiLineSurvival, m);
        gfx::Rgba combDi = ui::diLineColor(ui::kDiLineCombo, m);
        gfx::Rgba blastDi = ui::diLineColor(ui::kDiLineBlast, m);
        gfx::Rgba sdiA = ui::diLineColor(ui::kDiLineSdiA, m);
        gfx::Rgba sdiB = ui::diLineColor(ui::kDiLineSdiB, m);
        CHECK(cvdDeltaE(liveDi, survDi, m) >= 20.0);
        CHECK(cvdDeltaE(liveDi, combDi, m) >= 24.0);
        CHECK(cvdDeltaE(survDi, combDi, m) >= 28.0);
        CHECK(cvdDeltaE(survDi, sdiA, m) >= 20.0);
        CHECK(cvdDeltaE(survDi, sdiB, m) >= 20.0);
        CHECK(cvdDeltaE(combDi, sdiA, m) >= 20.0);
        CHECK(cvdDeltaE(combDi, sdiB, m) >= 20.0);
        CHECK(cvdDeltaE(sdiA, sdiB, m) >= 20.0);
        if (m != main::kColorblindOff)
        {
            CHECK(cvdDeltaE(combDi, blastDi, m) >= 20.0);
        }

        gfx::Rgba tmWin  = ui::timingTerrainColor(ui::kTimingWindow, m);
        gfx::Rgba tmMiss = ui::timingTerrainColor(ui::kTimingEarlyLate, m);
        CHECK(cvdDeltaE(tmWin, tmMiss, m) >= 28.0);

        // 8-step Wavedash CVD ramp: every non-worst step (0..5) stays cleanly distinct from Early Fail,
        // every adjacent step clears >= 10.0 CVD dE, and every cell keeps bold arcade HSV saturation >= 0.55.
        for (int step = 0; step <= 5; step++)
        {
            CHECK(cvdDeltaE(ui::timingWavedashColor(step, m), tmMiss, m) >= 35.0);
        }
        for (int step = 0; step < 8; step++)
        {
            gfx::Rgba c = ui::timingWavedashColor(step, m);
            double r = static_cast<double>((c >> 24) & 0xFFu);
            double g = static_cast<double>((c >> 16) & 0xFFu);
            double b = static_cast<double>((c >> 8) & 0xFFu);
            double mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
            double mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
            double sat = mx > 0.0 ? (mx - mn) / mx : 0.0;
            CHECK(sat >= 0.55);
            if (step < 7)
            {
                CHECK(cvdDeltaE(c, ui::timingWavedashColor(step + 1, m), m) >= 10.0);
            }
        }

        // Ledgedash 31f HUD: EVERY pair of all 9 non-empty tokens clears >= 20.0 CVD dE,
        // and GALINT stays unmistakable vs neutral white text (#F4F4F4) and Ledge silver (#C6CBD2).
        for (u8 a = ui::kLedgeTokLedge; a < ui::kLedgeTokCount; a++)
        {
            for (u8 b = static_cast<u8>(a + 1u); b < ui::kLedgeTokCount; b++)
            {
                CHECK(cvdDeltaE(ui::ledgedashCellColor(a, m), ui::ledgedashCellColor(b, m), m) >= 20.0);
            }
        }
        CHECK(cvdDeltaE(ui::ledgedashCellColor(ui::kLedgeTokGalint, m), 0xF4F4F4FFu, m) >= 30.0);
        CHECK(cvdDeltaE(ui::ledgedashCellColor(ui::kLedgeTokGalint, m),
                        ui::ledgedashCellColor(ui::kLedgeTokLedge, m), m) >= 25.0);

        // Action Overlays: Actionable (2,3,8,9), Movement (3,4,5,9), plus White(6) vs Cyan(8) & Yellow(5) vs Black(7).
        static const u8 kActTints[4] = {2u, 3u, 8u, 9u};
        for (int i = 0; i < 4; i++)
        {
            for (int j = i + 1; j < 4; j++)
            {
                CHECK(cvdDeltaE(ui::overlayTintRgba(kActTints[i], m),
                                ui::overlayTintRgba(kActTints[j], m), m) >= 20.0);
            }
        }
        static const u8 kMoveTints[4] = {3u, 4u, 5u, 9u};
        for (int i = 0; i < 4; i++)
        {
            for (int j = i + 1; j < 4; j++)
            {
                CHECK(cvdDeltaE(ui::overlayTintRgba(kMoveTints[i], m),
                                ui::overlayTintRgba(kMoveTints[j], m), m) >= 20.0);
            }
        }
        CHECK(cvdDeltaE(ui::overlayTintRgba(6u, m), ui::overlayTintRgba(8u, m), m) >= 20.0);
        CHECK(cvdDeltaE(ui::overlayTintRgba(5u, m), ui::overlayTintRgba(7u, m), m) >= 20.0);
    }
}
TEST(input_timing_bar, wavedash_hold_snapshot_survives_next_jump_and_cleans_phases)
{
    TimingSlotState st;
    tbResetSlot(st);
    // Complete a f1 wavedash starting at frame 100 (js=4 -> jump at 104, airdodge at 104, land at 105).
    TimingStepInput in = makeInput(100, game::kStatusJumpSquat, game::kStatusWait, kTbModeWavedash);
    in.jumpSquatLen = 4;
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    tbStepSlot(st, in);

    in = makeInput(104, game::kStatusEscapeAir, game::kStatusJump, kTbModeWavedash);
    in.guardEdge = 1u;
    addEv(in, game::kStatusJump, game::kStatusJumpSquat);
    addEv(in, game::kStatusEscapeAir, game::kStatusJump);
    tbStepSlot(st, in);

    in = makeInput(105, game::kStatusLandingFallSpecial, game::kStatusEscapeAir, kTbModeWavedash);
    addEv(in, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    tbStepSlot(st, in);
    CHECK_EQ(static_cast<int>(kTbPhaseHold), static_cast<int>(st.view.phase));
    CHECK_EQ(100, static_cast<int>(st.wdHoldSquatStartFrame));
    CHECK_EQ(4, static_cast<int>(st.wdHoldSquatLen));
    CHECK_EQ(104, static_cast<int>(st.wdHoldAirStartFrame));
    CHECK_EQ(1, static_cast<int>(st.wdHoldPressCount));
    CHECK_EQ(7, tbWavedashPointerCell(st, 0));

    // Fox 3f JumpSquat reports motionFrameCount = 2 (mi.length - 1), yet actual jump starts at +3f.
    // Anchoring to wdHoldAirStartFrame guarantees Wavedash f1 -> cell 7 and Wavedash +1f -> cell 8 (never +1 off).
    TimingSlotState fox;
    tbResetSlot(fox);
    in = makeInput(200, game::kStatusJumpSquat, game::kStatusWait, kTbModeWavedash);
    in.jumpSquatLen = 2; // motionFrameCount(3f) == 2
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    tbStepSlot(fox, in);
    // Airborne starts at frame 203; press guard on frame 204 (+1f late -> wdDelay == 2 -> cell 8).
    in = makeInput(203, game::kStatusJump, game::kStatusJumpSquat, kTbModeWavedash);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat);
    tbStepSlot(fox, in);
    in = makeInput(204, game::kStatusEscapeAir, game::kStatusJump, kTbModeWavedash);
    in.guardEdge = 1u;
    addEv(in, game::kStatusEscapeAir, game::kStatusJump);
    tbStepSlot(fox, in);
    in = makeInput(205, game::kStatusLandingFallSpecial, game::kStatusEscapeAir, kTbModeWavedash);
    addEv(in, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    tbStepSlot(fox, in);
    CHECK_EQ(2, static_cast<int>(fox.holdDelta));
    CHECK_EQ(203, static_cast<int>(fox.wdHoldAirStartFrame));
    CHECK_EQ(8, tbWavedashPointerCell(fox, 0));

    // A brand-new JumpSquat at frame 150 with js=6 MUST NOT clobber the held snapshot.
    in = makeInput(150, game::kStatusJumpSquat, game::kStatusWait, kTbModeWavedash);
    in.jumpSquatLen = 6;
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    tbStepSlot(st, in);
    CHECK_EQ(150, static_cast<int>(st.wdSquatStartFrame));
    CHECK_EQ(6, static_cast<int>(st.wdSquatLen));
    CHECK_EQ(100, static_cast<int>(st.wdHoldSquatStartFrame));
    CHECK_EQ(4, static_cast<int>(st.wdHoldSquatLen));

    // wdPhase == 3 without matching EscapeAir exit event must drop back to idle when status changes.
    in = makeInput(156, game::kStatusEscapeAir, game::kStatusJump, kTbModeWavedash);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat);
    addEv(in, game::kStatusEscapeAir, game::kStatusJump);
    tbStepSlot(st, in);
    CHECK_EQ(3, static_cast<int>(st.wdPhase));
    in = makeInput(157, game::kStatusWait, game::kStatusWait, kTbModeWavedash);
    tbStepSlot(st, in);
    CHECK_EQ(0, static_cast<int>(st.wdPhase));

    // lcLandingListen must clear on abortState and on mode switch away from L-Cancel.
    st.lcLandingListen = 1u;
    in = makeInput(158, game::kStatusWait, game::kStatusWait, kTbModeWavedash);
    tbStepSlot(st, in);
    CHECK_EQ(0u, static_cast<unsigned>(st.lcLandingListen));

    st.lcLandingListen = 1u;
    in = makeInput(159, game::kStatusDamage, game::kStatusWait, kTbModeLCancel);
    in.hitstun = 10;
    tbStepSlot(st, in);
    CHECK_EQ(0u, static_cast<unsigned>(st.lcLandingListen));
}

TEST(display_viz, collision_3d_huds_route_through_colorblind_mode)
{
    // Standard Off mode preserves exact locked colors.
    CHECK_EQ(static_cast<u32>(kHitboxColorNormal), hitboxPropertyColor(kHitPropNormal, main::kColorblindOff));
    CHECK_EQ(static_cast<u32>(kHitboxColorGrab), hitboxPropertyColor(kHitPropGrab, main::kColorblindOff));
    CHECK_EQ(static_cast<u32>(kGrabVizGrabColor), grabVizColor(kGrabVizGrab, main::kColorblindOff));
    CHECK_EQ(static_cast<u32>(kGrabVizSearchColor), grabVizColor(kGrabVizSearch, main::kColorblindOff));
    CHECK_EQ(static_cast<u32>(kGrabVizItemBubbleColor), grabVizColor(kGrabVizItem, main::kColorblindOff));
    CHECK_EQ(static_cast<u32>(kGrabVizItemLineColor), grabVizItemLineColor(main::kColorblindOff));
    CHECK_EQ(0xFACC15E0u, heatmapBoundsColor(main::kColorblindOff));

    // All three CVD modes remap Hitbox Colors, Launch Arrows, Heatmap, and Grab Visualizer.
    for (u8 m = main::kColorblindDeuteran; m < main::kColorblindCount; m++)
    {
        // Hitbox properties remain mutually distinct across key combat signals.
        u32 cNorm = hitboxPropertyColor(kHitPropNormal, m);
        u32 cSweet = hitboxPropertyColor(kHitPropSweetspot, m);
        u32 cSour = hitboxPropertyColor(kHitPropSourspot, m);
        u32 cGrab = hitboxPropertyColor(kHitPropGrab, m);
        CHECK(cNorm != static_cast<u32>(kHitboxColorNormal));
        CHECK(cGrab != static_cast<u32>(kHitboxColorGrab));
        CHECK(cNorm != cSweet && cNorm != cSour && cNorm != cGrab && cSweet != cGrab);

        // Priority IDs 0..3 stay distinct and remap away from standard red/lime.
        u32 p0 = hitboxPriorityColor(0, m);
        u32 p1 = hitboxPriorityColor(1, m);
        u32 p2 = hitboxPriorityColor(2, m);
        u32 p3 = hitboxPriorityColor(3, m);
        CHECK(p0 != p1 && p1 != p2 && p2 != p3 && p0 != p2);

        // Launch-Angle Arrows remap Sakurai/Meteor/Autolink cleanly.
        HitboxArrowSpec aSak = computeHitboxLaunchArrow(361, 1.0f, 0.0f, 0.0f, 4.0f, m);
        HitboxArrowSpec aMet = computeHitboxLaunchArrow(270, 1.0f, 0.0f, 0.0f, 4.0f, m);
        HitboxArrowSpec aAuto = computeHitboxLaunchArrow(365, 1.0f, 0.0f, 0.0f, 4.0f, m);
        CHECK(aSak.color != aMet.color && aSak.color != aAuto.color && aMet.color != aAuto.color);

        // Hitbox Heatmap transitions smoothly across CVD-safe hot->cool ramp and remaps bounds.
        u32 hmNew = heatmapColor(0, 5, 0x99u, m);
        u32 hmMid = heatmapColor(10, 5, 0x99u, m);
        u32 hmOld = heatmapColor(20, 5, 0x99u, m);
        CHECK(hmNew != heatmapColor(0, 5, 0x99u, main::kColorblindOff));
        CHECK(hmNew != hmMid && hmMid != hmOld && hmNew != hmOld);
        CHECK_EQ(0x99u, hmNew & 0xFFu);
        CHECK(heatmapBoundsColor(m) != heatmapBoundsColor(main::kColorblindOff));

        // Grab Visualizer keeps Grab, Search, and Item bubbles + rect lines distinct.
        u32 gGrab = grabVizColor(kGrabVizGrab, m);
        u32 gSearch = grabVizColor(kGrabVizSearch, m);
        u32 gItem = grabVizColor(kGrabVizItem, m);
        CHECK(gGrab != gSearch && gGrab != gItem && gSearch != gItem);
        CHECK_EQ(gItem & 0xFFFFFF00u, grabVizItemLineColor(m) & 0xFFFFFF00u);
    }
}

TEST(input_history, quantize_deadzone_octants_and_triggers)
{
    using namespace tm::extra;
    // Deadzone (r < 27 -> Neutral; 18^2 + 18^2 = 648 < 729).
    CHECK_EQ(static_cast<u32>(kHistDirNeutral), static_cast<u32>(inputHistoryQuantizeDir(0, 0, kInputHistMainDeadzone)));
    CHECK_EQ(static_cast<u32>(kHistDirNeutral), static_cast<u32>(inputHistoryQuantizeDir(26, 0, kInputHistMainDeadzone)));
    CHECK_EQ(static_cast<u32>(kHistDirNeutral), static_cast<u32>(inputHistoryQuantizeDir(0, -26, kInputHistMainDeadzone)));
    CHECK_EQ(static_cast<u32>(kHistDirNeutral), static_cast<u32>(inputHistoryQuantizeDir(18, 18, kInputHistMainDeadzone)));

    // All 8 octants + exact 22.5-degree boundary transitions (414 / 1000).
    CHECK_EQ(static_cast<u32>(kHistDirE), static_cast<u32>(inputHistoryQuantizeDir(100, 0, kInputHistMainDeadzone)));
    CHECK_EQ(static_cast<u32>(kHistDirE), static_cast<u32>(inputHistoryQuantizeDir(100, 41, kInputHistMainDeadzone)));
    CHECK_EQ(static_cast<u32>(kHistDirNE), static_cast<u32>(inputHistoryQuantizeDir(100, 42, kInputHistMainDeadzone)));
    CHECK_EQ(static_cast<u32>(kHistDirN), static_cast<u32>(inputHistoryQuantizeDir(0, 100, kInputHistMainDeadzone)));
    CHECK_EQ(static_cast<u32>(kHistDirNW), static_cast<u32>(inputHistoryQuantizeDir(-70, 70, kInputHistMainDeadzone)));
    CHECK_EQ(static_cast<u32>(kHistDirW), static_cast<u32>(inputHistoryQuantizeDir(-100, 0, kInputHistMainDeadzone)));
    CHECK_EQ(static_cast<u32>(kHistDirSW), static_cast<u32>(inputHistoryQuantizeDir(-70, -70, kInputHistMainDeadzone)));
    CHECK_EQ(static_cast<u32>(kHistDirS), static_cast<u32>(inputHistoryQuantizeDir(0, -100, kInputHistMainDeadzone)));
    CHECK_EQ(static_cast<u32>(kHistDirSE), static_cast<u32>(inputHistoryQuantizeDir(70, -70, kInputHistMainDeadzone)));

    // Sideways Wiimote D-Pad to 8-way direction (incl. opposing cancel).
    CHECK_EQ(static_cast<u32>(kHistDirNeutral), static_cast<u32>(inputHistoryDpadToDir(0u)));
    CHECK_EQ(static_cast<u32>(kHistDirNE), static_cast<u32>(inputHistoryDpadToDir(game::kPadDRight | game::kPadDUp)));
    CHECK_EQ(static_cast<u32>(kHistDirSW), static_cast<u32>(inputHistoryDpadToDir(game::kPadDLeft | game::kPadDDown)));
    CHECK_EQ(static_cast<u32>(kHistDirNeutral), static_cast<u32>(inputHistoryDpadToDir(game::kPadDLeft | game::kPadDRight)));

    // Trigger bucketing: 0.30f Light Shield threshold (45 GCC / 57 Classic) vs Hard Shield digital click.
    CHECK_EQ(0u, static_cast<u32>(inputHistoryTrigState(44u, 44u, 0u, kViewerGcc)));
    CHECK_EQ(static_cast<u32>(kHistTrigLLight), static_cast<u32>(inputHistoryTrigState(45u, 0u, 0u, kViewerGcc)));
    CHECK_EQ(static_cast<u32>(kHistTrigLHard | kHistTrigRLight),
             static_cast<u32>(inputHistoryTrigState(150u, 80u, game::kPadL, kViewerGcc)));
    CHECK_EQ(0u, static_cast<u32>(inputHistoryTrigState(56u, 56u, 0u, kViewerClassic)));
    CHECK_EQ(static_cast<u32>(kHistTrigRLight), static_cast<u32>(inputHistoryTrigState(0u, 57u, 0u, kViewerClassic)));
    CHECK_EQ(static_cast<u32>(kHistTrigRHard), static_cast<u32>(inputHistoryTrigState(0u, 0u, game::kPadR, kViewerClassic)));
}

TEST(input_history, ring_dedupe_frame_advance_wrap_and_controllers)
{
    using namespace tm::extra;
    InputHistoryRing ring;
    inputHistoryClear(ring);
    CHECK_EQ(0u, static_cast<u32>(ring.count));
    CHECK(inputHistoryAt(ring, 0) == NULL);

    display::ViewerPad pad;
    memset(&pad, 0, sizeof(pad));
    pad.controllerType = kViewerGcc;
    pad.sx = 80;
    pad.sy = 0;
    pad.buttons = game::kPadA | game::kPadStart | game::kPadDUp;

    InputHistorySample s;
    inputHistorySampleFromPad(pad, s);
    CHECK_EQ(static_cast<u32>(kHistDirE), static_cast<u32>(s.mainDir));
    CHECK_EQ(game::kPadA, s.buttons); // Start and D-Pad masked out

    // Push frame 10 -> count=1, frames=1; duplicate frame 10 (Frame Advance pause) ignored.
    CHECK(inputHistoryPush(ring, s, 10));
    CHECK(!inputHistoryPush(ring, s, 10));
    REQUIRE(inputHistoryAt(ring, 0) != NULL);
    CHECK_EQ(1u, static_cast<u32>(inputHistoryAt(ring, 0)->frames));

    // 110 consecutive identical frames saturate cleanly at kInputHistMaxFrames (99).
    for (s32 f = 11; f < 121; f++)
    {
        CHECK(!inputHistoryPush(ring, s, f));
    }
    CHECK_EQ(1u, static_cast<u32>(ring.count));
    CHECK_EQ(static_cast<u32>(kInputHistMaxFrames), static_cast<u32>(inputHistoryAt(ring, 0)->frames));

    // Push 20 distinct states -> wraps 16-entry ring newest-first.
    for (int i = 0; i < 20; i++)
    {
        InputHistorySample d;
        memset(&d, 0, sizeof(d));
        d.controllerType = kViewerGcc;
        d.mainDir = static_cast<u8>((i % 8) + 1);
        d.buttons = (i & 1) ? game::kPadB : game::kPadX;
        CHECK(inputHistoryPush(ring, d, 200 + i));
    }
    CHECK_EQ(static_cast<u32>(kInputHistCap), static_cast<u32>(ring.count));
    CHECK(inputHistoryAt(ring, kInputHistCap) == NULL);
    CHECK_EQ(static_cast<u32>((19 % 8) + 1), static_cast<u32>(inputHistoryAt(ring, 0)->mainDir));
    CHECK_EQ(static_cast<u32>((4 % 8) + 1), static_cast<u32>(inputHistoryAt(ring, 15)->mainDir));

    // Classic, Nunchuk, and Sideways Wiimote sampling + non-zero row width calculation.
    // Brawl sets kPadZ whenever Classic ZL/ZR is pressed; Classic sampling strips kPadZ so [Z] never double-draws.
    display::ViewerPad classic;
    memset(&classic, 0, sizeof(classic));
    classic.controllerType = kViewerClassic;
    classic.cx = 0;
    classic.cy = -60;
    classic.buttons = game::kPadClassicZL | game::kPadClassicZR | game::kPadZ;
    inputHistorySampleFromPad(classic, s);
    CHECK_EQ(static_cast<u32>(kHistDirS), static_cast<u32>(s.cDir));
    CHECK_EQ(game::kPadClassicZL | game::kPadClassicZR, s.buttons);
    InputHistoryEntry ce;
    memset(&ce, 0, sizeof(ce));
    ce.controllerType = kViewerClassic;
    ce.buttons = game::kPadClassicZL | game::kPadZ;
    InputHistoryEntry ceClean = ce;
    ceClean.buttons = game::kPadClassicZL;
    CHECK_NEAR(inputHistoryRowContentW43(ceClean, true), inputHistoryRowContentW43(ce, true), 0.001);

    display::ViewerPad nun;
    memset(&nun, 0, sizeof(nun));
    nun.controllerType = kViewerNunchuk;
    nun.sx = -50;
    nun.sy = 50;
    nun.cx = 80;
    nun.lTrig = 150;
    nun.buttons = game::kPadNunchukC | game::kPadZ;
    inputHistorySampleFromPad(nun, s);
    CHECK_EQ(static_cast<u32>(kHistDirNW), static_cast<u32>(s.mainDir));
    CHECK_EQ(static_cast<u32>(kHistDirNeutral), static_cast<u32>(s.cDir));
    CHECK_EQ(0u, static_cast<u32>(s.trigState));

    display::ViewerPad wii;
    memset(&wii, 0, sizeof(wii));
    wii.controllerType = kViewerWiimote;
    wii.buttons = game::kPadDRight | game::kPadWii2 | game::kPadWii1;
    inputHistorySampleFromPad(wii, s);
    CHECK_EQ(static_cast<u32>(kHistDirE), static_cast<u32>(s.mainDir));
    CHECK_EQ(game::kPadWii2 | game::kPadWii1, s.buttons);

    InputHistoryEntry e;
    memset(&e, 0, sizeof(e));
    e.controllerType = kViewerGcc;
    e.mainDir = kHistDirNE;
    CHECK_NEAR(49.0f, inputHistoryRowContentW43(e, true), 0.001);
    CHECK_NEAR(49.0f, inputHistoryRowContentW43(e, false), 0.001);
    e.cDir = kHistDirW;
    e.buttons = game::kPadA | game::kPadY;
    e.trigState = kHistTrigLLight;
    CHECK(inputHistoryRowContentW43(e, true) > inputHistoryRowContentW43(e, false));
    CHECK_NEAR(49.0f + 34.0f + 19.5f + 20.5f + 25.0f + 3.0f, inputHistoryRowContentW43(e, true), 0.001);
}

TEST(input_history, bounds_defaults_shared_menu_gating_and_curated_isolation)
{
    using namespace tm::extra;
    // Bounds stay inside 5% CRT safe area in both 16:9 and 4:3, clear Input Viewer, and dodge Help sidebar.
    for (int w = 0; w < 2; w++)
    {
        bool wide = (w != 0);
        ui::layout::Box bL = inputHistoryBounds(false, wide, 0.0f, 0.0f, 120.0f, kInputHistVisible);
        CHECK(bL.x0 >= 32.0f && bL.x1 <= 608.0f && bL.y0 >= 24.0f && bL.y1 <= 456.0f);
        ui::layout::Box bR = inputHistoryBounds(true, wide, 154.0f, 0.0f, 120.0f, kInputHistVisible);
        CHECK(bR.x0 >= 32.0f && bR.x1 <= 608.0f && bR.y0 >= 154.0f && bR.y1 <= 456.0f);
        float sbLeft = wide ? 445.0f : 472.0f;
        ui::layout::Box timerBand = ui::layout::labBand(true, 0, wide, true);
        ui::layout::Box bSb = inputHistoryBounds(true, wide, 0.0f, sbLeft, 120.0f, kInputHistVisible, 390.0f, &timerBand);
        CHECK(bSb.x1 <= sbLeft);
        CHECK(bSb.y0 >= timerBand.y1 + 5.9f);
        CHECK(bSb.x0 >= 32.0f && bSb.y0 >= 24.0f && bSb.y1 <= 390.0f);
        ui::layout::Box bLow = inputHistoryBounds(false, wide, 260.0f, 0.0f, 120.0f, kInputHistVisible, 390.0f);
        CHECK(bLow.y0 >= 24.0f && bLow.y1 <= 390.0f);
    }

    // Defaults: Button Labels On (1), Show Action (0), Input History Off (0), Background On (1).
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);
    main::ExtraHooks loaded;
    memset(&loaded, 0, sizeof(loaded));
    loaded.abiMagic = main::kExtraHooksMagic;
    loaded.abiVersion = main::kExtraHooksVersion;
    loaded.abiSize = static_cast<u16>(sizeof(main::ExtraHooks));
    REQUIRE(main::setExtraHooks(&loaded));

    CHECK_EQ(static_cast<u32>(main::kViewerModeActions), static_cast<u32>(main::settings().inputViewerOpts.mode));
    CHECK_EQ(1u, static_cast<u32>(main::settings().inputViewerOpts.labels));
    CHECK_EQ(static_cast<u32>(main::kInputHistOff), static_cast<u32>(main::settings().inputHistory.mode));
    CHECK_EQ(1u, static_cast<u32>(main::settings().inputHistory.bg));

    // Shared conditional rows on Display: Background (7) gates on Input History;
    // Remapped Buttons (8) and Button Labels (9) gate on Input Viewer OR Input History.
    const ui::Page& disp = ui::pages::kDisplayOptions;
    CHECK(!disp.options[7].enabled());
    CHECK(!disp.options[8].enabled());
    CHECK(!disp.options[9].enabled());

    main::settings().inputHistory.mode = main::kInputHistLeft;
    CHECK(disp.options[7].enabled());
    CHECK(disp.options[8].enabled());
    CHECK(disp.options[9].enabled());

    main::settings().inputHistory.mode = main::kInputHistOff;
    main::settings().display.inputViewer = display::kWhoHuman;
    CHECK(!disp.options[7].enabled());
    CHECK(disp.options[8].enabled());
    CHECK(disp.options[9].enabled());

    // Sanitization clamps out-of-range Input History fields cleanly.
    main::settings().inputHistory.mode = 99;
    main::settings().inputHistory.bg = 99;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(static_cast<u32>(main::kInputHistCount - 1), static_cast<u32>(main::settings().inputHistory.mode));
    CHECK_EQ(1u, static_cast<u32>(main::settings().inputHistory.bg));

    // Curated Isolation preserves Input History as a Layer-1 Personal Rig pref.
    CuratedIsolationState iso;
    curatedIsolationReset(iso);
    main::settings().inputHistory.mode = main::kInputHistRight;
    main::settings().inputHistory.bg = 0;
    curatedIsolationEnter(iso, main::settings(), kCuratedResetLayer2);
    CHECK_EQ(static_cast<u32>(main::kInputHistRight), static_cast<u32>(main::settings().inputHistory.mode));
    CHECK_EQ(0u, static_cast<u32>(main::settings().inputHistory.bg));
    main::settings().inputHistory.mode = main::kInputHistLeft;
    main::settings().inputHistory.bg = 1;
    curatedIsolationExit(iso, main::settings());
    CHECK_EQ(static_cast<u32>(main::kInputHistLeft), static_cast<u32>(main::settings().inputHistory.mode));
    CHECK_EQ(1u, static_cast<u32>(main::settings().inputHistory.bg));
    main::setExtraHooks(NULL);
}
} // namespace tmeter_unit
