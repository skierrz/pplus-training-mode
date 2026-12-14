// Direct host-compiled tests for main/ui/debug_overlay.cpp,
// main/ui/ledgedash_hud.cpp, and main/ui/info_display.cpp.
// Replaces the restated layout GUARDS previously maintained in text_rules.py.
#include <string.h>

#include <gf/gf_pad_system.h>
#include <so/controller/so_controller_impl.h>
#include <so/controller/so_controller_module_impl.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/kinetic/so_kinetic_module_impl.h>
#include <so/so_module_accesser.h>

#include "extra/hud_draw.h"
#include "host/canvas.h"
#include "host/fakes.h"
#include "host/test.h"
#include "main/extra.h"
#include "main/game/motion.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/ui/debug_overlay.h"
#include "main/ui/hud_layout.h"
#include "main/ui/info_display.h"
#include "main/ui/ledgedash_hud.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/style.h"
#include "shared/drill_session.h"

using namespace tm;
namespace canvas = host::canvas;

namespace {
    bool hasRunContaining(const char* sub)
    {
        for (int i = 0; i < canvas::runs(); i++)
        {
            if (strstr(canvas::run(i).text, sub) != NULL)
            {
                return true;
            }
        }
        return false;
    }

    bool allRunsInsideX(float xMin, float xMax)
    {
        for (int i = 0; i < canvas::runs(); i++)
        {
            const canvas::Run& r = canvas::run(i);
            if (r.x < xMin - 2.0f || r.right > xMax + 2.0f)
            {
                return false;
            }
        }
        return true;
    }
}

TEST(hud_compiled, debug_overlay_lines_box_width_and_fit)
{
    game::MatchState m;
    m.running = true;
    m.training = true;
    m.paused = true;
    host::fakes::setFrameCounter(4294967295u);
    host::fakes::setSceneNames("scSelctCharacter", "sqTraining");

    // 3 lines when no Advantage has been recorded yet.
    gfx::setWidescreen(false);
    gfx::forgetWidths();
    canvas::clear();
    ui::drawDebugOverlay(1, m);
    CHECK_EQ(3, canvas::runs());
    CHECK(hasRunContaining("frame 4294967295"));
    CHECK(hasRunContaining("scSelctCharacter / sqTraining - Training match, paused"));

    // 4 lines once Advantage exists, and box width tracks widest line on the next draw.
    game::Advantage adv;
    memset(&adv, 0, sizeof(adv));
    adv.attackerPlayer = 3;
    adv.defenderPlayer = 1;
    adv.shield = 1;
    adv.hits = 12;
    adv.value = -19;
    adv.hitFrame = 99999;
    adv.attackerFrame = 99999;
    adv.attackerStatus = 0x1FF;
    adv.attackerPrev = 0x1EE;
    adv.defenderFrame = 99999;
    adv.defenderStatus = 0x1DD;
    adv.defenderPrev = 0x1CC;
    host::fakes::setAdvantage(&adv);

    for (int a = 0; a < 2; a++)
    {
        gfx::setWidescreen(a == 1);
        gfx::forgetWidths();
        canvas::clear();
        ui::drawDebugOverlay(2, m);
        CHECK_EQ(4, canvas::runs());
        CHECK(hasRunContaining("adv P4>P2 shield -19:"));
        CHECK(allRunsInsideX(28.0f, 616.0f));
    }

    // Second frame box width reflects the widest line from the first frame.
    canvas::clear();
    ui::drawDebugOverlay(3, m);
    REQUIRE(canvas::rects() >= 1);
    CHECK(canvas::rect(0).width > 120.0f);

    // Non-training match text branch.
    m.training = false;
    host::fakes::setAdvantage(NULL);
    canvas::clear();
    ui::drawDebugOverlay(4, m);
    CHECK_EQ(3, canvas::runs());
    CHECK(hasRunContaining(" - match"));
}

TEST(hud_compiled, ledgedash_hud_worst_case_values_and_clamping)
{
    main::loadSettings(host::fakes::block());
    main::GeneralSettings& g = main::settings().general;
    g.ledgeHud = 1;
    g.ledgeGalint = 1;
    g.ledgePanel = 1;

    // ledgedashCells() is locked at P+'s exact 31f invincibility budget (IC-Basic[23051] = 31).
    g.ledgeMaxFrames = 5;
    CHECK_EQ(31, ui::ledgedashCells());
    g.ledgeMaxFrames = 120;
    CHECK_EQ(31, ui::ledgedashCells());

    struct Case {
        s8 galint;
        u8 noXlu;
        u8 grabCount;
        u8 hasAngle;
        float angle;
        const char* expectGalint;
        const char* expectSummary;
        const char* expectAngle;
    };
    const Case kCases[] = {
        {17, 0, 1, 1, 16.8f, "+17f", "+17f GALINT", "16.8 deg"},
        {-3, 0, 2, 0, 0.0f, "-3f", "-3f Vuln", "--"},
        {0, 1, 6, 1, 17.5f, "None (6/5)", "No XLU 6/5", "17.5 deg"},
        {0, 1, 3, 1, 45.0f, "None", "No XLU", "45.0 deg"},
    };

    for (unsigned c = 0; c < sizeof(kCases) / sizeof(kCases[0]); c++)
    {
        game::Ledgedash& ld = host::fakes::ledgedash();
        memset(&ld, 0, sizeof(ld));
        ld.done = 200;
        ld.count = 14;
        ld.galint = kCases[c].galint;
        ld.ledgeFrames = 2;
        ld.noXlu = kCases[c].noXlu;
        ld.grabCount = kCases[c].grabCount;
        ld.hasAngle = kCases[c].hasAngle;
        ld.angle = kCases[c].angle;
        ld.cells[0] = game::kCellLedge;
        ld.cells[1] = game::kCellLedge;
        ld.cells[2] = game::kCellFall;
        ld.cells[3] = game::kCellJump;
        for (int i = 4; i < 14; i++)
        {
            ld.cells[i] = game::kCellLanding;
        }
        host::fakes::setTrackerFrame(210);

        for (int a = 0; a < 2; a++)
        {
            gfx::setWidescreen(a == 1);
            gfx::forgetWidths();
            canvas::clear();
            ui::drawLedgedashHud();
            CHECK(hasRunContaining(kCases[c].expectGalint));
            CHECK(hasRunContaining(kCases[c].expectSummary));
            CHECK(hasRunContaining("Drop"));
            CHECK(hasRunContaining("Air"));
            CHECK(hasRunContaining("Land"));
            CHECK(hasRunContaining(kCases[c].expectAngle));
            CHECK(allRunsInsideX(16.0f, 624.0f));
        }
    }

    // Extreme-stall late rep: leadLedge > 22 trims oldest ledge cells so all 10
    // landing cells sit past index 31 (srcIdx >= 31 -> kLedgeTokVuln with noXlu=0).
    // Regression: Land run (slot 2) MUST still anchor directly under the Vuln cells.
    {
        u8 raw[44];
        for (int i = 0; i < 24; i++) raw[i] = game::kCellLedge;
        for (int i = 24; i < 34; i++) raw[i] = game::kCellJump;
        for (int i = 34; i < 44; i++) raw[i] = game::kCellLanding;
        ui::LedgeHudInput in;
        memset(&in, 0, sizeof(in));
        in.rawCells = raw;
        in.rawCount = 44;
        in.galint = -13;
        in.ledgeFrames = 24;
        ui::LedgeHudView v;
        ui::buildLedgeHudView(in, v);
        CHECK_EQ(1, static_cast<int>(v.hasData));
        CHECK_EQ(static_cast<int>(ui::kLedgeGradeBad), static_cast<int>(v.resultGrade));
        CHECK_EQ(21, static_cast<int>(v.runMin[2]));
        CHECK_EQ(30, static_cast<int>(v.runMax[2]));
        CHECK_EQ(static_cast<int>(ui::kLedgeTokVuln), static_cast<int>(v.cells[21]));
        CHECK_EQ(static_cast<int>(ui::kLedgeTokVuln), static_cast<int>(v.cells[30]));
        CHECK_EQ(10, static_cast<int>(v.landFrames));
    }

    // Grade thresholds + Frame Advance live step rendering.
    {
        u8 raw[16];
        raw[0] = game::kCellLedge;
        raw[1] = game::kCellLedge;
        raw[2] = game::kCellFall;
        raw[3] = game::kCellJump;
        raw[4] = game::kCellAirdodge;
        for (int i = 5; i < 15; i++) raw[i] = game::kCellLanding;
        ui::LedgeHudInput in;
        memset(&in, 0, sizeof(in));
        in.rawCells = raw;
        in.rawCount = 15;
        in.ledgeFrames = 2;
        in.galint = 12;
        ui::LedgeHudView vGood;
        ui::buildLedgeHudView(in, vGood);
        CHECK_EQ(static_cast<int>(ui::kLedgeGradeGood), static_cast<int>(vGood.resultGrade));
        CHECK_EQ(15, static_cast<int>(vGood.runMin[3]));
        CHECK_EQ(26, static_cast<int>(vGood.runMax[3]));

        in.galint = 3;
        ui::LedgeHudView vLowPos;
        ui::buildLedgeHudView(in, vLowPos);
        CHECK_EQ(static_cast<int>(ui::kLedgeGradeGood), static_cast<int>(vLowPos.resultGrade));

        in.rawCount = 5;
        in.galint = 0;
        in.liveStep = 5;
        ui::LedgeHudView vLive;
        ui::buildLedgeHudView(in, vLive);
        CHECK_EQ(static_cast<int>(ui::kLedgeGradeNeutral), static_cast<int>(vLive.resultGrade));
        CHECK_EQ(1, static_cast<int>(vLive.dropFrame));
        canvas::clear();
        gfx::setWidescreen(true);
        ui::drawLedgedashBar31(vLive, true, 1.0f, 0);
        CHECK(hasRunContaining("Step 05 / 31"));

        // Still hanging on ledge during Frame Advance (zero air/land cells yet) must not report Drop fN prematurely.
        u8 hangOnly[4] = {game::kCellLedge, game::kCellLedge, game::kCellLedge, game::kCellLedge};
        ui::LedgeHudInput hangIn;
        memset(&hangIn, 0, sizeof(hangIn));
        hangIn.rawCells = hangOnly;
        hangIn.rawCount = 4;
        hangIn.ledgeFrames = 4;
        hangIn.liveStep = 4;
        ui::LedgeHudView vHang;
        ui::buildLedgeHudView(hangIn, vHang);
        CHECK_EQ(0, static_cast<int>(vHang.dropFrame));

        // General Lab Panel B formats "%df (FF)" when a rep had a fastfall cell (matching Drill Panel B).
        game::Ledgedash& ld = host::fakes::ledgedash();
        memset(&ld, 0, sizeof(ld));
        ld.done = 200;
        ld.count = 6;
        ld.galint = 3;
        ld.ledgeFrames = 3;
        ld.cells[0] = game::kCellLedge;
        ld.cells[1] = game::kCellLedge;
        ld.cells[2] = game::kCellLedge;
        ld.cells[3] = game::kCellFastfall;
        ld.cells[4] = game::kCellJump;
        ld.cells[5] = game::kCellLanding;
        host::fakes::setTrackerFrame(210);
        canvas::clear();
        ui::drawLedgedashHud();
        CHECK(hasRunContaining("3f (FF)"));
    }
}

TEST(hud_compiled, info_display_all_values_presets_and_clock)
{
    main::loadSettings(host::fakes::block());
    host::fakes::setInfoFindFighters(true);
    host::fakes::setDeadRange(-246.25f, 246.25f, 188.0f, -140.0f);

    host::fakes::FakeFighter& p1 = host::fakes::addFighter();
    p1.isCpu = false;
    p1.kind = 0;
    p1.status = 0x0E;
    p1.state.x = -123.45f;
    p1.state.y = 67.89f;
    p1.state.vx = 3.25f;
    p1.state.vy = -2.50f;
    p1.state.status = 0x0E;
    p1.state.damage = 142.5f;
    p1.state.hitstun = 24;
    p1.state.shieldStun = 12;
    p1.motionKind = 0x45;
    p1.motion->m_frame = 11.0f;
    p1.motionLength = 35;
    p1.motionName = "AttackAirNLongSubactionName";
    p1.body.stickX = -0.875f;
    p1.body.stickY = 0.625f;
    p1.body.xluFrames = 14;
    p1.shieldHealth = 48.75f;
    p1.kinetic->m_selfSpeed.m_x = 1.5f;
    p1.kinetic->m_selfSpeed.m_y = -0.5f;
    p1.kinetic->m_kbSpeed.m_x = -4.2f;
    p1.kinetic->m_kbSpeed.m_y = 3.8f;
    p1.controller->m_lr = 0.75f;
    p1.ground->m_downPos.m_y = 70.0f;
    p1.ground->m_touchMask = grCollStatus::TOUCH_MASK_DOWN | grCollStatus::TOUCH_MASK_RIGHT;
    p1.ground->m_downLineId = 12;
    p1.ground->m_rightLineId = 34;
    p1.accesser->setConstant(23003, 2.0f);
    p1.accesser->setConstant(23189, 1.0f);
    p1.accesser->setConstant(23190, 1.0f);
    p1.work->set(0x10000001u, 1); // jumps
    p1.work->set(0x10000002u, 9); // ledgegrab timer
    p1.work->set(0x10000003u, 1); // walljumps
    p1.tracked->cur.frame = 500;
    p1.tracked->cur.actionable = 1;
    p1.tracked->cur.hitlag = 4;
    p1.tracked->cur.airborne = 1;
    p1.tracked->cur.cancel = 1;
    p1.tracked->cur.groups = 0xFFu; // all 8 ground groups open
    p1.tracked->actionableSince = 480;
    p1.tracked->busySince = 490;
    p1.tracked->statusStart = 470;
    p1.tracked->lastReceived.other = 1;
    p1.tracked->lastReceived.frame = 460;
    p1.tracked->lastReceived.shield = 1;

    host::fakes::FakeFighter& cpu = host::fakes::addFighter();
    cpu.isCpu = true;
    cpu.state.status = 0x00;
    cpu.state.damage = 55.0f;
    cpu.tracked->cur.frame = 500;
    cpu.tracked->cur.actionable = 0;
    cpu.tracked->busySince = 488;

    // Status clock & shieldstun total tracking.
    ui::infoReset();
    ui::infoStep(false);
    CHECK_EQ(1, ui::statusFrames(main::kSideHuman));
    ui::infoStep(true);
    CHECK_EQ(2, ui::statusFrames(main::kSideHuman));
    p1.state.shieldStun = 8;
    ui::infoStep(true);
    CHECK_EQ(3, ui::statusFrames(main::kSideHuman));

    // Apply preset populates rows and marks infoWanted() true.
    main::settings().info[main::kSideHuman].preset = ui::kInfoPresetDebug;
    ui::applyInfoPreset(main::kSideHuman);
    CHECK(ui::infoWanted());

    // Render every single kInfo* value in batches of 8 across all 3 sizes and both aspects.
    for (int a = 0; a < 2; a++)
    {
        bool wide = (a == 1);
        gfx::setWidescreen(wide);
        gfx::forgetWidths();
        for (int sz = 0; sz < main::kInfoSizeCount; sz++)
        {
            main::InfoSettings& is = main::settings().info[main::kSideHuman];
            is.size = static_cast<u8>(sz);
            main::settings().info[main::kSideCpu].size = static_cast<u8>(sz);
            main::settings().info[main::kSideCpu].rows[0] = ui::kInfoActionable;
            for (int k = 1; k < main::kInfoRows; k++)
            {
                main::settings().info[main::kSideCpu].rows[k] = ui::kInfoNone;
            }
            float left = ui::layout::infoLeft(wide);
            float right = left + ui::layout::infoWidth(main::kInfoMedium, wide);
            for (int base = 1; base < ui::kInfoValueCount; base += main::kInfoRows)
            {
                for (int r = 0; r < main::kInfoRows; r++)
                {
                    int v = base + r;
                    is.rows[r] = static_cast<u8>(v < ui::kInfoValueCount ? v : ui::kInfoNone);
                }
                canvas::clear();
                ui::drawInfo();
                REQUIRE(canvas::runs() > 0);
                CHECK(allRunsInsideX(left, right));
            }
        }
    }

    // Verify exact current string formatting (including real "Cancel: Yes" and "Actionable: Yes/No").
    main::InfoSettings& is = main::settings().info[main::kSideHuman];
    is.size = main::kInfoMedium;
    is.rows[0] = ui::kInfoActionable;
    is.rows[1] = ui::kInfoCancelFlags;
    is.rows[2] = ui::kInfoShieldStun;
    is.rows[3] = ui::kInfoLineInfo;
    is.rows[4] = ui::kInfoLastHit;
    is.rows[5] = ui::kInfoSubaction;
    is.rows[6] = ui::kInfoNone;
    is.rows[7] = ui::kInfoNone;
    gfx::setWidescreen(false);
    gfx::forgetWidths();
    canvas::clear();
    ui::drawInfo();
    CHECK(hasRunContaining("Actionable: Yes (21f)"));
    CHECK(hasRunContaining("Actionable: No (13f)"));
    CHECK(hasRunContaining("Cancel: Yes"));
    CHECK(hasRunContaining("Shieldstun: 8/12"));
    CHECK(hasRunContaining("Coll: G:12 C:-1 L:-1 R:34"));
    CHECK(hasRunContaining("Hit: P2 shld 40f ago"));
    CHECK(hasRunContaining("Sub: AttackAirNLongSubac 12/34"));

    // 1-indexed community frame count: NW4R m_animLength stores actual_frames + 1.
    // A 7-frame loop (m_animLength == 8, raw frames 0..6) must show 1/7..7/7 (never /8),
    // a non-looping clip holding at terminal raw frame 7 must clamp to 7/7, and a
    // 1-frame clip (m_animLength == 1, raw frame 0) must show 1/1.
    is.rows[0] = ui::kInfoSubaction;
    is.rows[1] = ui::kInfoStateFrame;
    is.rows[2] = ui::kInfoNone;
    is.rows[3] = ui::kInfoNone;
    is.rows[4] = ui::kInfoNone;
    is.rows[5] = ui::kInfoNone;
    p1.motionName = "SpecialNLoop";
    p1.motionLength = 8;
    p1.motion->m_frame = 0.0f;
    canvas::clear();
    ui::drawInfo();
    CHECK(hasRunContaining("Sub: SpecialNLoop 1/7"));
    CHECK(hasRunContaining("Frame: 1/7"));

    p1.motion->m_frame = 6.0f;
    canvas::clear();
    ui::drawInfo();
    CHECK(hasRunContaining("Sub: SpecialNLoop 7/7"));
    CHECK(hasRunContaining("Frame: 7/7"));

    // Non-looping terminal hold (raw frame == actual_frames == 7) clamps to 7/7.
    p1.motion->m_frame = 7.0f;
    canvas::clear();
    ui::drawInfo();
    CHECK(hasRunContaining("Sub: SpecialNLoop 7/7"));
    CHECK(hasRunContaining("Frame: 7/7"));

    // Single-frame animation (m_animLength == 1, raw frame 0) shows 1/1.
    p1.motionLength = 1;
    p1.motion->m_frame = 0.0f;
    canvas::clear();
    ui::drawInfo();
    CHECK(hasRunContaining("Sub: SpecialNLoop 1/1"));
    CHECK(hasRunContaining("Frame: 1/1"));

    // Jumpsquat length conversion used by input_timing_bar.cpp (Fox 3f -> m_animLength 4, Bowser 8f -> 9).
    game::MotionInfo js = {0, 0, 0.0f, 4, NULL};
    CHECK_EQ(3, game::motionFrameCount(js));
    js.length = 9;
    CHECK_EQ(8, game::motionFrameCount(js));
    js.length = 0;
    CHECK_EQ(0, game::motionFrameCount(js));

    // Restore standard row layout for solo standby test below.
    is.rows[0] = ui::kInfoActionable;
    is.rows[1] = ui::kInfoNone;

    // Solo standby hides CPU Info Display cleanly while keeping P1 Info Display live.
    struct StandbyHook {
        static u32 drill(u32, gfPadStatus*) { return 32u; }
    };
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.drillHook = StandbyHook::drill;
    CHECK(main::setExtraHooks(&hooks));

    canvas::clear();
    ui::drawInfo();
    CHECK(hasRunContaining("Actionable: Yes (21f)"));
    CHECK(!hasRunContaining("Actionable: No (13f)"));

    for (int r = 0; r < main::kInfoRows; r++)
    {
        is.rows[r] = ui::kInfoNone;
    }
    CHECK(!ui::infoWanted());
    main::setExtraHooks(NULL);
    CHECK(ui::infoWanted());
}

TEST(hud_compiled, shortcut_hints_no_rodin_pipes_and_controller_truthful)
{
    // No hint string may use ASCII '|' (which renders as broken split tick in Brawl Rodin).
    const u8 drillsToCheck[] = {
        drills::kDrillLedgedash, drills::kDrillWavedash, drills::kDrillLCancel, drills::kDrillFloatDjc,
        drills::kDrillPowershield, drills::kDrillFootstool, drills::kDrillItemTraining, drills::kDrillCharTraining
    };
    for (u32 i = 0; i < sizeof(drillsToCheck); i++)
    {
        for (int fa = 0; fa < 2; fa++)
        {
            const char* s = extra::shortcutHintLabel(drillsToCheck[i], 0u, 0u, fa != 0, 0u);
            REQUIRE(s != NULL);
            CHECK(strchr(s, '|') == NULL);
        }
    }
    for (u8 sc = 1u; sc <= ui::pages::kPresetCrouchCancel; sc++)
    {
        for (u8 role = 0u; role < 2u; role++)
        {
            const char* s = extra::shortcutHintLabel(0u, sc, role, false, 0u);
            REQUIRE(s != NULL);
            CHECK(strchr(s, '|') == NULL);
        }
    }

    // GCC/Classic keep L+D-Up / D-Right; Nunchuk maps L+ -> C+; Sideways Wiimote prefixes D- with -+.
    const char* itemGcc = extra::shortcutHintLabel(drills::kDrillItemTraining, 0u, 0u, false, 0u);
    CHECK(strstr(itemGcc, "L+D-Up: Focus") != NULL);
    CHECK(strstr(itemGcc, "D-Right: Give Item") != NULL);

    const char* itemNun = extra::shortcutHintLabel(drills::kDrillItemTraining, 0u, 0u, false, 3u);
    CHECK(strstr(itemNun, "C+D-Up: Focus") != NULL);
    CHECK(strstr(itemNun, "D-Right: Give Item") != NULL);
    CHECK(strstr(itemNun, "L+D-") == NULL);

    const char* itemWii = extra::shortcutHintLabel(drills::kDrillItemTraining, 0u, 0u, false, 2u);
    CHECK(strstr(itemWii, "-+D-Up: Focus") != NULL);
    CHECK(strstr(itemWii, "-+D-Right: Give Item") != NULL);
    CHECK(strstr(itemWii, "L+D-") == NULL);
}
