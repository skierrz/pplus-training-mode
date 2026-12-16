#include "extra/scenario_presets.h"

#include <cstdio>
#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <ft/fighter.h>
#include <so/camera/so_camera_module_impl.h>
#include <so/collision/so_collision_attack_module_impl.h>
#include <so/collision/so_collision_hit_module_impl.h>
#include <so/color/so_color_blend_module_impl.h>
#include <so/controller/so_controller_module_impl.h>
#include <so/damage/so_damage.h>
#include <so/damage/so_damage_module_impl.h>
#include <so/effect/so_effect_module_impl.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/ground/so_ground_shape_impl.h>
#include <so/kinetic/so_kinetic_module_impl.h>
#include <so/motion/so_motion_module_impl.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/situation/so_situation_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/status/so_status_module_impl.h>
#include <so/stop/so_stop_module_impl.h>
#include <so/visibility/so_visibility_module_impl.h>
#include <so/work/so_work_manage_module_impl.h>
#include <string.h>

#include "extra/curated_menu.h"
#include "extra/break_targets.h"
#include "extra/combo_lab.h"
#include "extra/curated_isolation.h"
#include "extra/curated_isolation_core.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_float_ps_engines.h"
#include "extra/drill_hud.h"
#include "extra/drill_pplus_tech_engines.h"
#include "extra/drill_practice_driver.h"
#include "extra/fighter_mechanics.h"
#include "extra/fighter_swap.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/pplus_recovery.h"
#include "extra/scenario_presets_core.h"
#include "extra/stage_geom.h"
#include "main/cpu/driver.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/extra.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/tech_frames.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/lab.h"
#include "main/savestate/savestate.h"
#include "main/services.h"
#include "main/settings.h"
#include "main/storage/notice.h"
#include "main/ui/hud_layout.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/suggested_osds.h"
#include "shared/drill_session.h"
#include "shared/game/frame.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/telemetry.h"
#include "shared/version.h"

#include "extra/scenario_presets_internal.h"

namespace tm {
namespace extra {
    using namespace scen_detail;

    void scenarioPresetsOnRender(const game::MatchState& match)
    {
        if (s_net == NULL || !match.running || game::trainingEnding())
        {
            s_wasPaused = false;
            s_resumeFromPause = false;
            return;
        }
        if (s_wasPaused && !match.paused && s_net->state.activePreset != kScenarioOff)
        {
            s_resumeFromPause = true;
        }
        s_wasPaused = match.paused;
    }

    bool scenarioPresetsWantsTopBand(const game::MatchState& match)
    {
        if (s_net == NULL || !match.running || match.paused)
        {
            return false;
        }
        if (s_net->state.activePreset == kScenarioTechchase
            && s_net->state.lastCfg.techchaseRole == kTcRoleDefense)
        {
            return false;
        }
        return scenarioHasTopBand(s_net->state.activePreset);
    }

    bool scenarioPresetsWantsDraw(const game::MatchState& match)
    {
        if (s_net == NULL || !match.running || match.paused)
        {
            return false;
        }
        u8 preset = s_net->state.activePreset;
        if (preset == kScenarioOff)
        {
            return false;
        }
        return scenarioHasStatPlate(preset) || s_net->shortcutHintTimer > 0 || preset != s_net->prevHintPreset;
    }

    static void drawSlideOffTimingCue(const ScenarioState& st, const ScenarioConfig& cfg, bool wide)
    {
        if (st.activePreset != kScenarioSlideOff || cfg.slideTimingCue == 0u || lab::menuOpen()
            || st.slideCuePhase == kSlideCueHidden)
        {
            return;
        }
        const float maxW = 360.0f * ui::layout::xsOf(wide);
        const bool frozen = game::frozen();
        if (st.slideCuePhase == kSlideCueReady)
        {
            const float alpha = frozen ? 1.0f : 0.94f;
            drawOutlinedCapCenter(320.0f, 78.0f, "Ready...", 0xF2F2F2FFu, 11.5f, maxW, alpha);
            const char* dirCue = st.slideOutDir >= 0.0f ? "Hold C-Down + DI ->" : "Hold C-Down + <- DI";
            drawOutlinedCapCenter(320.0f, 97.0f, dirCue, 0xDCDCDCFFu, 9.0f, maxW, alpha * 0.94f);
        }
        else if (st.slideCuePhase == kSlideCueNow)
        {
            float alpha = frozen ? 1.0f : (st.slideCueTimer >= 6u ? 1.0f : (i2f(st.slideCueTimer) / 6.0f));
            if (alpha <= 0.01f)
            {
                return;
            }
            const u8 cbMode = ui::activeColorblindMode();
            const gfx::Rgba nowCol = ui::gradeColor(ui::kGradeGood, cbMode);
            drawOutlinedCapCenter(320.0f, 80.0f, "NOW!", nowCol, 16.0f, maxW, alpha);
        }
    }

    bool scenarioPresetsWants3dDraw()
    {
        return s_net != NULL && s_net->state.activePreset == kScenarioSlideOff && s_net->state.hasPlatform;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void scenarioPresetsDraw3d(const game::MatchState& match)
    {
        if (!match.running || !match.training || match.paused || lab::menuOpen() || !scenarioPresetsWants3dDraw())
        {
            return;
        }
        const ScenarioState& st = s_net->state;
        gfCameraManager* cam = beginWorld3dPass();
        if (cam == NULL)
        {
            return;
        }
        u32 ph = game::frameCounter() & 63u;
        u32 tri = ph < 32u ? ph : (63u - ph);
        u32 aFill = 155u + (tri * 75u) / 31u;
        u32 aLine = 215u + (tri * 40u) / 31u;
        gfx::Rgba fillCol = 0x48E8FF00u | (aFill & 0xFFu);
        gfx::Rgba outCol = 0xC4F8FF00u | (aLine & 0xFFu);

        float dir = st.slideOutDir >= 0.0f ? 1.0f : -1.0f;
        float edgeX = st.slideTargetEdgeX;
        float y = st.slideTargetPlatY + 2.6f;
        float xTail = edgeX - dir * 2.2f;
        float xNeck = edgeX + dir * 2.8f;
        float xTip = edgeX + dir * 5.8f;
        float qx0 = xTail < xNeck ? xTail : xNeck;
        float qx1 = xTail < xNeck ? xNeck : xTail;

        GXBegin(GX_QUADS, GX_VTXFMT1, 4);
        emitQuad3d(qx0, qx1, y + 0.65f, y - 0.65f, fillCol, fillCol);
        GXEnd();

        GXBegin(GX_TRIANGLES, GX_VTXFMT1, 3);
        gfx::vertex(xNeck, y + 2.0f, fillCol);
        gfx::vertex(xTip, y, fillCol);
        gfx::vertex(xNeck, y - 2.0f, fillCol);
        GXEnd();

        const float pts[8][2] = {
            {xTail, y + 0.65f}, {xNeck, y + 0.65f}, {xNeck, y + 2.0f}, {xTip, y},
            {xNeck, y - 2.0f},  {xNeck, y - 0.65f}, {xTail, y - 0.65f}, {xTail, y + 0.65f}
        };
        gfx::lineBegin(GX_LINESTRIP, 8, 14);
        for (int i = 0; i < 8; i++) gfx::vertex(pts[i][0], pts[i][1], outCol);
        GXEnd();

        gfx::lineBegin(GX_LINES, 2, 12);
        emitLine3d(edgeX, st.slideTargetPlatY - 0.4f, edgeX, st.slideTargetPlatY + 1.4f, 0xFFFFFFFFu);
        GXEnd();

        endWorld3dPass(cam, false);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    int scenarioPresetsPlateRows(const game::MatchState& match)
    {
        return (s_net != NULL && match.running && !match.paused && scenarioHasStatPlate(s_net->state.activePreset))
                   ? 3
                   : 0;
    }

    static void tickAndDrawScenarioHint(ScenarioNet* net, const ScenarioState& st, u8 shieldRole, bool wide)
    {
        if (st.activePreset != net->prevHintPreset
            || ((st.activePreset == kScenarioShieldPressure || st.activePreset == kScenarioEdgeguard
                 || st.activePreset == kScenarioTechchase)
                && shieldRole != net->prevHintRole))
        {
            net->prevHintPreset = st.activePreset;
            net->prevHintRole = shieldRole;
            net->shortcutHintTimer = st.activePreset != kScenarioOff ? kShortcutHintFrames : 0u;
            net->hintArmResetCount = st.resetCount;
            net->hintArmCompletions = st.completionCount;
        }
        if (net->shortcutHintTimer == 0)
        {
            return;
        }
        if (st.completionCount > net->hintArmCompletions || st.resetCount > net->hintArmResetCount + 1u
            || lab::menuOpen())
        {
            net->shortcutHintTimer = 0;
            return;
        }
        bool dpadDownIsFa = main::settings().controls.dpadDown == main::kDownFrameAdvance;
        drawShortcutHint(shortcutHintLabel(0, st.activePreset, shieldRole, dpadDownIsFa), net->shortcutHintTimer, wide);
        if (!game::frozen())
        {
            net->shortcutHintTimer--;
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    const char* scen_detail::spStr(int idx)
    {
        static const char kSpStr[] =
            "Ready\0"     // 0
            "Covered\0"   // 1
            "Techchase\0" // 2
            "Early\0"     // 3
            "Late\0"      // 4
            "Ground\0"    // 5
            "Timing\0"    // 6
            "Zone\0"      // 7
            "Streak\0"    // 8
            "Left\0"      // 9
            "Right\0"     // 10
            "Top";        // 11
        const char* p = kSpStr;
        while (idx > 0)
        {
            while (*p++ != '\0') {}
            idx--;
        }
        return p;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void scenarioPresetsDraw(const game::MatchState& match)
    {
        if (!scenarioPresetsWantsDraw(match))
        {
            return;
        }
        ScenarioNet* const net = s_net;
        const ScenarioState& st = net->state;
        bool wide = gfx::widescreen();
        const ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
        if (net->tcPlaceMode != 0u && !lab::menuOpen())
        {
            const char* pTxt = net->tcPlaceMode == 1u ? "MOVE CPU: A / D-Right Pin   B Cancel"
                                                      : "MOVE PLAYER: A / D-Right Pin   B Cancel";
            drawShortcutHint(pTxt, kShortcutHintFrames - 6, wide);
            return;
        }
        ScenarioConfig drawCfg;
        readMenuConfigInto(drawCfg);
        bool slideCueActive = (st.activePreset == kScenarioSlideOff && drawCfg.slideTimingCue != 0u
                               && !lab::menuOpen() && st.slideCuePhase != kSlideCueHidden);
        u8 hintRole = st.activePreset == kScenarioEdgeguard
                          ? ui::pages::scenarioExtMenuState()->edgeguardRole
                          : (st.activePreset == kScenarioTechchase ? ui::pages::techchaseDefMenuState()->role
                                                                   : m->shieldRole);
        if (!slideCueActive)
        {
            tickAndDrawScenarioHint(net, st, hintRole, wide);
            bool hideSdiHighTip = (st.activePreset == kScenarioMultiHitSdi
                                   && st.prevHmnY > st.hmnSpawnY + 20.0f);
            if (!hideSdiHighTip && net->shortcutHintTimer == 0 && !lab::menuOpen()
                && st.tipTimer > 0u && st.activeTipReason != kFailNone)
            {
                const char* tip = scenarioRepeatTipText(st.activeTipReason);
                if (tip != NULL)
                {
                    drawShortcutHint(tip, st.tipTimer, wide);
                }
            }
        }
        drawSlideOffTimingCue(st, drawCfg, wide);
        if (!scenarioHasStatPlate(st.activePreset))
        {
            return;
        }
        if (st.activePreset != kScenarioTechchase)
        {
            ScenarioHudPlate plate;
            if (!formatScenarioStatPlate(st, drawCfg, plate))
            {
                return;
            }
            StatPlateRow rows[3];
            u8 plateCb = ui::activeColorblindMode();
            for (int i = 0; i < plate.count; i++)
            {
                rows[i].label = plate.rows[i].label;
                rows[i].value = plate.rows[i].value;
                rows[i].valueColor = ui::remapGradeColor(plate.rows[i].valueColor, plateCb);
            }
            drawStatPlate(rows, plate.count, hudViewerColumnBottom(wide), wide);
            return;
        }

        // Zone 1: Unified 3-zone symmetric timing bar routed through state_colors.h (CVD-safe).
        u8 cbMode = ui::activeColorblindMode();
        gfx::Rgba cBad = ui::gradeColor(ui::kGradeBad, cbMode);
        gfx::Rgba cMid = ui::gradeColor(ui::kGradeOkay, cbMode);
        gfx::Rgba cGood = ui::gradeColor(ui::kGradeGood, cbMode);
        if (st.lastCfg.techchaseRole == kTcRoleDefense)
        {
            const TechchaseDefPanelSnapshot& snap = net->tcdState.panel;
            const char* resLbl = "Ready";
            gfx::Rgba resCol = 0xCCCCCCFFu;
            if (snap.valid != 0u)
            {
                if (snap.grade == kTcdGradeEscapedClean)
                {
                    resLbl = "Clean Escape";
                    resCol = cGood;
                }
                else if (snap.grade == kTcdGradeEscapedTight)
                {
                    resLbl = "Tight Escape";
                    resCol = cMid;
                }
                else if (snap.grade == kTcdGradeReGrabbed)
                {
                    resLbl = "Re-Grabbed";
                    resCol = cBad;
                }
                else if (snap.grade == kTcdGradePunished)
                {
                    resLbl = "Punished";
                    resCol = cBad;
                }
            }
            const char* escVal = snap.rows[1].value;
            if (snap.valid != 0u && (snap.grade == kTcdGradeReGrabbed || snap.grade == kTcdGradePunished))
            {
                if (snap.p1Option == kTcdOptMissedNeutral) escVal = "Neutral Getup";
                else if (snap.p1Option == kTcdOptMissedRoll) escVal = "Missed Roll";
                else if (snap.p1Option == kTcdOptGetupAttack) escVal = "Getup Atk";
            }
            StatPlateRow rows[3];
            rows[0].label = snap.rows[0].label != NULL ? snap.rows[0].label : "Result";
            rows[0].value = resLbl;
            rows[0].valueColor = resCol;
            rows[1].label = snap.rows[1].label != NULL ? snap.rows[1].label : "Escape";
            rows[1].value = escVal;
            rows[1].valueColor = (snap.valid != 0u && (snap.grade == kTcdGradeEscapedClean || snap.grade == kTcdGradeEscapedTight))
                                     ? resCol
                                     : 0xECECECFFu;
            rows[2].label = snap.rows[2].label != NULL ? snap.rows[2].label : "Streak";
            rows[2].value = snap.rows[2].value;
            rows[2].valueColor = cMid;
            drawStatPlate(rows, 3, hudViewerColumnBottom(wide), wide);
            return;
        }
        gfx::Rgba tcCells[11];
        for (int i = 0; i < 11; i++)
        {
            tcCells[i] = (i >= 4 && i <= 6) ? cGood : ((i == 3 || i == 7) ? cMid : cBad);
        }
        int ptrCell = -1;

        char resBuf[24];
        const char* resStr = spStr(0);
        gfx::Rgba resCol = 0xCCCCCCFFu;
        if (st.techResult == kTechResCover)
        {
            ptrCell = 5;
            resCol = cGood;
            if (m->techShowReaction != 0 && st.techReactionFrames >= 0)
            {
                snprintf(resBuf, sizeof(resBuf), "%df React", static_cast<int>(st.techReactionFrames));
                resStr = resBuf;
            }
            else
            {
                resStr = spStr(1);
            }
        }
        else if (st.techResult != kTechResNone)
        {
            bool early = st.techResult == kTechResEarly;
            int d = static_cast<int>(st.techDeltaFrames);
            if (d < 1) d = 1;
            ptrCell = early ? (4 - d) : (6 + d);
            if (ptrCell < 0) ptrCell = 0;
            if (ptrCell > 10) ptrCell = 10;
            resCol = early ? cMid : cBad;
            snprintf(resBuf, sizeof(resBuf), early ? "%df Early" : "%df Late", d);
            resStr = resBuf;
        }
        drawTimingBar(tcCells, 11, ptrCell, NULL, 0, spStr(2), wide, spStr(3), spStr(4));

        // Zone 2: Panel B Right-Margin Quiet Smoked Stat Plate (2 live dynamic rows: Result + Streak).
        char streakBuf[20];
        if (st.techBest > 0)
        {
            snprintf(streakBuf, sizeof(streakBuf), "%u (Best %u)", static_cast<unsigned>(st.techStreak),
                     static_cast<unsigned>(st.techBest));
        }
        else
        {
            snprintf(streakBuf, sizeof(streakBuf), "%u", static_cast<unsigned>(st.techStreak));
        }
        StatPlateRow rows[2];
        rows[0].label = spStr(6); rows[0].value = resStr;    rows[0].valueColor = resCol;
        rows[1].label = spStr(8); rows[1].value = streakBuf; rows[1].valueColor = ui::gradeColor(ui::kGradeOkay, cbMode);
        drawStatPlate(rows, 2, hudViewerColumnBottom(wide), wide);
    }

}
}
