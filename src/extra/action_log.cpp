#include "extra/action_log.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <cstdio>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include <so/collision/so_collision_attack_module_impl.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/action_log_core.h"
#include "extra/drill_practice_driver.h"
#include "extra/hud_draw.h"
#include "extra/pplus_collision.h"
#include "main/display/display.h"
#include "main/game/body.h"
#include "main/game/motion.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        // Razor-sharp 90-degree SF6-style precision frame rail (zero rounded web-pill corners):
        // 1px dark outer knockout + 1px cool-steel hairline frame + deep matte obsidian bed.
        void drawSharpFrameRail(float x, float y, float w, float h, float xs)
        {
            gfx::fillRect(x - xs, y - 1.0f, w + 2.0f * xs, h + 2.0f, 0x04070CE8u);
            gfx::fillRect(x, y, w, h, 0xDCE8F446u);
            gfx::fillRect(x + xs, y + 1.0f, w - 2.0f * xs, h - 2.0f, 0x060A10F0u);
        }

        struct ActionLogNet {
            ActionLogState st;
            Sf6StripState sf6;
#if TM_TEST_TELEMETRY
            ActionLogDebugBlock debug;
#endif
            u8 topIsCpu;
            u8 botIsCpu;
        };

        static ActionLogNet* s_net = NULL;

        bool trackedHasActiveHitbox(const game::Tracked* t)
        {
            if (t == NULL)
            {
                return false;
            }
            if (t->cur.attackActive != 0)
            {
                return true;
            }
            if (t->fighter == NULL)
            {
                return false;
            }
            const soModuleEnumeration* m = game::fighterModules(t->fighter);
            if (m == NULL || !game::isRam(m->m_collisionAttackModule))
            {
                return false;
            }
            u32 parts = m->m_collisionAttackModule->getPartSize();
            if (parts > 16)
            {
                parts = 16;
            }
            for (u32 i = 0; i < parts; i++)
            {
                if (m->m_collisionAttackModule->isAttack(i, false))
                {
                    return true;
                }
            }
            return false;
        }

        bool collModHasActivePart(const void* mod, int kind)
        {
            CollPartCursor cur;
            int id = 0;
            return collOpenModule(mod, kind, cur, false) && collNextActivePart(cur, id) != NULL;
        }

        // Checks m_collisionCatchModule (standard grabs) and m_collisionSearchModule
        // during tether/grab statuses (0x34..0x3B, AirLasso 0x7F) so grabs split cleanly
        // into Startup -> Active Grab (Magenta-Purple) -> Vulnerable Dead Ash Lag.
        bool trackedHasActiveGrab(const game::Tracked* t)
        {
            if (t == NULL || t->fighter == NULL)
            {
                return false;
            }
            const soModuleEnumeration* m = game::fighterModules(t->fighter);
            if (m == NULL)
            {
                return false;
            }
            if (collModHasActivePart(m->m_collisionCatchModule, kCollModCatch))
            {
                return true;
            }
            int st = static_cast<int>(t->cur.status);
            if ((st >= 0x34 && st <= 0x3B) || st == 0x7F)
            {
                return collModHasActivePart(m->m_collisionSearchModule, kCollModSearch);
            }
            return false;
        }

        bool trackedHasXlu(const game::Tracked* t)
        {
            if (t == NULL || t->fighter == NULL)
            {
                return false;
            }
            game::Body body;
            if (!game::readBody(t->fighter, body))
            {
                return false;
            }
            return body.intangible != 0 || body.xluFrames > 0 || body.invFrames > 0;
        }

        bool trackedSawLedgeEvent(const game::Tracked* t)
        {
            if (t == NULL)
            {
                return false;
            }
            for (int k = 0; k < t->eventCount; k++)
            {
                if (sf6IsLedgeStatus(t->events[k].status))
                {
                    return true;
                }
            }
            return false;
        }

        int activePlayerCount()
        {
            int maxP = 2;
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const game::Tracked* t = game::tracked(i);
                if (t != NULL && t->used && !t->partner && t->playerNo + 1 > maxP)
                {
                    maxP = t->playerNo + 1;
                }
            }
            return maxP;
        }

#if TM_TEST_TELEMETRY
#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void syncDebug(u8 mode, u8 slot)
        {
            ActionLogDebugBlock& d = s_net->debug;
            const ActionLogState& st = s_net->st;
            const Sf6StripState& sf = s_net->sf6;
            d.magic = kActionLogDebugMagic;
            d.version = kActionLogDebugVersion;
            d.targetMode = mode;
            d.trackedSlot = slot;
            d.count = st.count;
            d.totalTransitions = st.totalTransitions;
            d.lastFrame = st.lastFrame;
            for (int i = 0; i < kActionLogCap; i++)
            {
                const ActionLogEntry* e = actionLogAt(st, i);
                if (e != NULL)
                {
                    d.entries[i] = *e;
                }
                else
                {
                    d.entries[i].frames = 0;
                    d.entries[i].label[0] = '\0';
                }
            }
            d.sf6Advantage = sf.advantage;
            d.sf6HasAdvantage = sf.hasAdvantage;
            d.sf6Filled = sf.filled;
            for (int r = 0; r < 2; r++)
            {
                for (int k = 0; k < kSf6MaxCells; k++)
                {
                    d.sf6Cells[r][k] = k < static_cast<int>(sf.filled) ? sf6CellAt(sf, r, k) : 0u;
                }
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#else
        inline void syncDebug(u8, u8) {}
#endif
    }

    void actionLogAttach()
    {
        if (s_net == NULL)
        {
            s_net = static_cast<ActionLogNet*>(game::allocNetworkZero(static_cast<u32>(sizeof(ActionLogNet))));
        }
        if (s_net == NULL)
        {
            return;
        }
        actionLogResetState(s_net->st);
        sf6ResetState(s_net->sf6);
        syncDebug(main::settings().general.actionLog, 0xFF);
#if TM_TEST_TELEMETRY
        TM_LOG("action_log: debug block at %08x\n", reinterpret_cast<u32>(&s_net->debug));
#endif
    }

    void actionLogDetach()
    {
        game::freeNetworkSlot(reinterpret_cast<void**>(&s_net));
    }

    void actionLogReset()
    {
        if (s_net != NULL)
        {
            actionLogResetState(s_net->st);
            sf6ResetState(s_net->sf6);
            syncDebug(main::settings().general.actionLog, 0xFF);
        }
    }

    void actionLogFrame()
    {
        if (s_net == NULL)
        {
            return;
        }
        u8 mode = main::settings().general.actionLog;
        bool changed = (mode != s_net->st.activeTarget);
        if (changed)
        {
            actionLogResetState(s_net->st);
            sf6ResetState(s_net->sf6);
            s_net->st.activeTarget = mode;
        }
        if (mode == main::kActionLogOff)
        {
            if (changed)
            {
                syncDebug(mode, 0xFF);
            }
            return;
        }
        const game::Tracked* p1 = NULL;
        const game::Tracked* p2 = NULL;
        u8 slot = 0xFF;
        bool wantCpu = (mode == main::kActionLogCpu);
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const game::Tracked* t = game::tracked(i);
            if (t == NULL || !t->used || t->partner)
            {
                continue;
            }
            if (p1 == NULL && !t->cpu)
            {
                p1 = t;
            }
            else if (p2 == NULL && (t->cpu || t != p1))
            {
                p2 = t;
            }
            if (slot == 0xFF && t->cpu == wantCpu)
            {
                slot = static_cast<u8>(i);
                int status = static_cast<int>(t->cur.status);
                game::MotionInfo mi;
                bool gotM = (t->fighter != NULL && game::readMotion(t->fighter, mi));
                actionLogPushFrame(s_net->st, game::trackerFrame(), status, gotM ? mi.kind : -1,
                                   t->cur.airborne != 0, NULL, gotM ? mi.name : NULL);
            }
        }
        if (p1 == NULL && p2 != NULL)
        {
            p1 = p2;
            p2 = NULL;
        }
        bool standby = drillPracticeCpuInStandby();
        const game::Tracked* topRow = (!standby && wantCpu && p2 != NULL) ? p2 : p1;
        const game::Tracked* botRow = standby ? NULL : ((wantCpu && p2 != NULL) ? p1 : p2);
        s_net->topIsCpu = (topRow != NULL && topRow->cpu) ? 1u : 0u;
        s_net->botIsCpu = (botRow != NULL && botRow->cpu) ? 1u : 0u;
        const game::Tracked* topS = (standby && s_net->topIsCpu != 0u) ? NULL : topRow;
        const game::Tracked* botS = (standby && s_net->botIsCpu != 0u) ? NULL : botRow;
        int st0 = topS != NULL ? static_cast<int>(topS->cur.status) : 0;
        bool act0 = topS == NULL || topS->cur.actionable != 0;
        bool cellAct0 = topS == NULL
                        || sf6CellActionable(st0, topS->cur.airborne != 0, topS->cur.groups, topS->cur.cancel,
                                             topS->cur.hitlag, topS->cur.hitstun, act0);
        bool hit0 = trackedHasActiveHitbox(topS);
        bool grab0 = trackedHasActiveGrab(topS);
        bool xlu0 = trackedHasXlu(topS);
        bool ledge0 = trackedSawLedgeEvent(topS);
        bool stun0 = topS != NULL
                     && sf6IsDefenderStun(st0, topS->cur.hitstun, topS->cur.shieldStun, topS->cur.hitReceived,
                                          topS->cur.shieldReceived);
        int st1 = botS != NULL ? static_cast<int>(botS->cur.status) : 0;
        bool act1 = botS == NULL || botS->cur.actionable != 0;
        bool cellAct1 = botS == NULL
                        || sf6CellActionable(st1, botS->cur.airborne != 0, botS->cur.groups, botS->cur.cancel,
                                             botS->cur.hitlag, botS->cur.hitstun, act1);
        bool hit1 = trackedHasActiveHitbox(botS);
        bool grab1 = trackedHasActiveGrab(botS);
        bool xlu1 = trackedHasXlu(botS);
        bool ledge1 = trackedSawLedgeEvent(botS);
        bool stun1 = botS != NULL
                     && sf6IsDefenderStun(st1, botS->cur.hitstun, botS->cur.shieldStun, botS->cur.hitReceived,
                                          botS->cur.shieldReceived);
        sf6PushDualFrame(s_net->sf6, game::trackerFrame(), st0, act0, hit0, stun0, st1, act1, hit1, stun1,
                         grab0, xlu0, ledge0, grab1, xlu1, ledge1, cellAct0 ? 1 : 0, cellAct1 ? 1 : 0);
        syncDebug(mode, slot);
    }

    void actionLogDraw(const game::MatchState& match)
    {
        u8 mode = main::settings().general.actionLog;
        if (s_net == NULL || mode == main::kActionLogOff || !match.running || match.paused
            || gfx::lineHeight(0.5f) <= 0.0f)
        {
            return;
        }

        const bool wide = gfx::widescreen();
        const float xs = ui::layout::xsOf(wide);
        const int players = activePlayerCount();
        const bool timerOn = match.training && display::hudShown();
        const ui::layout::Box b = ui::layout::actionLogBox(wide, players, timerOn);
        const float ox = b.x0, oy = b.y0, bw = b.x1 - b.x0, bh = b.y1 - b.y0;
        const int visibleCells = wide ? kSf6Cells16 : kSf6Cells43;
        const float cellPitch = wide ? 6.0f : 8.0f;
        const float cellFillW = wide ? 4.8f : 6.4f;

        // Frameless SF6-style Frame Strip strictly inside actionLogBox:
        // zero outer slab box and zero top sheen bar. In 2P modes, one unified recessed
        // dark trough holds both rows cleanly; in solo standby modes (BTT, Ledgedash, etc.),
        // collapses to a compact right-anchored 1-row P1 strip with no dead CPU row or "--".
        const bool solo = drillPracticeCpuInStandby();
        const int rowCount = solo ? 1 : 2;
        const float rowH = 10.0f;
        const float rowGap = 2.0f;
        const float rowY[2] = {solo ? (oy + 10.0f) : (oy + 4.0f), oy + 4.0f + rowH + rowGap};
        const bool swapCpu = (!solo && mode == main::kActionLogCpu);
        const char* topTag = (!solo && s_net->topIsCpu) ? "CPU" : (swapCpu ? "P2" : "P1");
        const char* botTag = s_net->botIsCpu ? "CPU" : (swapCpu ? "P1" : "P2");
        const char* const rowTags[2] = {topTag, botTag};
        const gfx::Rgba tagCols[2] = {(!solo && s_net->topIsCpu) ? 0x9CE8FFFFu : 0xFFB8B8FFu,
                                      s_net->botIsCpu ? 0x9CE8FFFFu : 0xFFB8B8FFu};

        const Sf6StripState& sf = s_net->sf6;
        int filled = static_cast<int>(sf.filled);
        int startIdx = filled > visibleCells ? (filled - visibleCells) : 0;
        const float tagCap = 9.0f;
        const float trackW = static_cast<float>(visibleCells) * cellPitch - (cellPitch - cellFillW);
        const float troughPadX = 3.0f * xs;
        const float troughPadY = 3.0f;
        const float troughW = trackW + 2.0f * troughPadX;
        float tagRight;
        float cellsX;
        float troughX;
        if (solo)
        {
            troughX = (ox + bw - 2.0f * xs) - troughW;
            cellsX = troughX + troughPadX;
            // Clear the 1px dark outer knockout (troughX - xs) by 5px*xs of clean air.
            tagRight = troughX - 6.0f * xs;
        }
        else
        {
            tagRight = ox + (wide ? 23.0f : 29.0f);
            // Clear the 1px dark outer knockout (cellsX - 4*xs) by 5px*xs of clean air.
            cellsX = tagRight + 9.0f * xs;
            troughX = cellsX - troughPadX;
        }
        const float troughY = rowY[0] - troughPadY;
        const float troughH = (solo ? rowH : ((rowY[1] + rowH) - rowY[0])) + 2.0f * troughPadY;

        // Pass 1: razor-sharp 90-degree SF6 precision rail + 5f/10f caliper ticks + semantic cells.
        u8 cbMode = ui::activeColorblindMode();
        gfx::Rgba xluCapCol = ui::stateColor(ui::kStateColorGalint, cbMode);
        drawSharpFrameRail(troughX, troughY, troughW, troughH, xs);
        if (!solo)
        {
            // Subtle 1px horizontal seam rule aligning P1 & CPU columns cleanly.
            gfx::fillRect(troughX + xs, rowY[0] + rowH + 0.5f, troughW - 2.0f * xs, 1.0f, 0xDCE8F428u);
        }
        // Precision 5-frame / 10-frame caliper notch ticks inside the top & bottom rail bevel.
        float gutterHalf = (cellPitch - cellFillW) * 0.5f;
        for (int c = 5; c < visibleCells; c += 5)
        {
            bool major = (c % 10) == 0;
            float tickW = major ? (1.2f * xs) : (0.9f * xs);
            float tx = cellsX + static_cast<float>(c) * cellPitch - gutterHalf - tickW * 0.5f;
            gfx::Rgba tCol = major ? 0xDCE8F49Au : 0xDCE8F446u;
            gfx::fillRect(tx, troughY + 1.0f, tickW, 2.0f, tCol);
            gfx::fillRect(tx, troughY + troughH - 3.0f, tickW, 2.0f, tCol);
        }

        for (int r = 0; r < rowCount; r++)
        {
            for (int c = 0; c < visibleCells; c++)
            {
                int src = startIdx + c;
                u8 raw = (src < filled) ? sf6CellAt(sf, r, src) : static_cast<u8>(kSf6Empty);
                u8 kind = sf6CellKind(raw);
                bool hasXlu = sf6CellHasXlu(raw);
                float cx = cellsX + static_cast<float>(c) * cellPitch;
                gfx::Rgba cellCol = sf6CellColor(raw, cbMode);
                gfx::fillRect(cx, rowY[r], cellFillW, rowH, cellCol);
                if (hasXlu && kind != kSf6Galint)
                {
                    // Crisp 2.5px Bright Ice-Aqua top cap showing exact intangible/XLU frames.
                    gfx::fillRect(cx, rowY[r], cellFillW, 2.5f, xluCapCol);
                }
                else if (kind != kSf6Empty && kind != kSf6Recovery)
                {
                    // Raised glossy live cells get subtle top specular; Dead Ash Lag & Empty stay flat matte.
                    gfx::fillRect(cx, rowY[r], cellFillW, 2.0f, kHudCellSheen);
                }
            }
        }

        // Pass 2: all text (bare 1px-shadowed P1/CPU tags + proportional DisplayFont advantage readout).
        for (int r = 0; r < rowCount; r++)
        {
            float capTop = rowY[r] + (rowH - tagCap) * 0.5f;
            drawShadowCapText(tagRight, capTop, rowTags[r], tagCols[r], tagCap, true);
        }

        if (!solo)
        {
            // Proportional Brawl Display Font (15 scanlines, matches +0f sign of Frame Advantage OSD).
            char advBuf[12];
            gfx::Rgba topCol = kHudTextValue;
            gfx::Rgba botCol = kHudTextLabel;
            if (sf.hasAdvantage)
            {
                int adv = static_cast<int>(sf.advantage);
                if (adv > 0)
                {
                    snprintf(advBuf, sizeof(advBuf), "+%df", adv);
                    topCol = ui::gradeColor(ui::kGradeGood, cbMode);
                    botCol = cbMode == main::kColorblindOff ? 0x24C068FFu : topCol;
                }
                else if (adv < 0)
                {
                    snprintf(advBuf, sizeof(advBuf), "%df", adv);
                    topCol = ui::gradeColor(ui::kGradeBad, cbMode);
                    botCol = cbMode == main::kColorblindOff ? 0xD83232FFu : topCol;
                }
                else
                {
                    strcpy(advBuf, "+0f");
                    topCol = ui::gradeColor(ui::kGradeOkay, cbMode);
                    botCol = cbMode == main::kColorblindOff ? 0xD89B00FFu : topCol;
                }
            }
            else
            {
                strcpy(advBuf, "--");
            }
            const float advCap = 15.0f;
            float advSc = ui::style::displayScaleForCap(advCap);
            float advAreaX = troughX + troughW + 4.0f * xs;
            float advAreaW = (ox + bw - 2.0f * xs) - advAreaX;
            float advW = gfx::displayTextWidth(advBuf, advSc);
            float advSx = (advW > advAreaW && advW > 0.0f) ? (advSc * advAreaW / advW) : advSc;
            float drawW = advW > advAreaW ? advAreaW : advW;
            float advX = advAreaX + (advAreaW - drawW) * 0.5f;
            float stripMidY = (rowY[0] + rowY[1] + rowH) * 0.5f;
            float advY = ui::style::displayYForCap(stripMidY - advCap * 0.5f, advSc);
            gfx::displayText(advX, advY, advBuf, topCol, botCol, advSx, advSc, 1.25f, kHudOutlineEdge);
        }

#if TM_TEST_TELEMETRY
        s_net->debug.sf6VisibleCells = static_cast<u8>(visibleCells);
        s_net->debug.sf6RelocatedTop = players > 2 ? 1u : 0u;
        s_net->debug.drawCalls++;
#endif
    }
}
}
