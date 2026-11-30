#include "extra/action_log.h"

#include <cstdio>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include <so/collision/so_collision_attack_module_impl.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/action_log_core.h"
#include "extra/drill_practice_driver.h"
#include "extra/frame_data.h"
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
        struct ActionLogNet {
            ActionLogState st;
            Sf6StripState sf6;
            MoveFrameCard moveCard;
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

#ifdef __MWERKS__
#pragma force_active on
#endif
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
        memset(&s_net->moveCard, 0, sizeof(s_net->moveCard));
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
            memset(&s_net->moveCard, 0, sizeof(s_net->moveCard));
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
            memset(&s_net->moveCard, 0, sizeof(s_net->moveCard));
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
        const game::Tracked* topRow = wantCpu && p2 != NULL ? p2 : p1;
        const game::Tracked* botRow = wantCpu && p2 != NULL ? p1 : p2;
        s_net->topIsCpu = (topRow != NULL && topRow->cpu) ? 1u : 0u;
        s_net->botIsCpu = (botRow != NULL && botRow->cpu) ? 1u : 0u;
        bool standby = drillPracticeCpuInStandby();
        const game::Tracked* topS = (standby && s_net->topIsCpu != 0u) ? NULL : topRow;
        const game::Tracked* botS = (standby && s_net->botIsCpu != 0u) ? NULL : botRow;
        int st0 = topS != NULL ? static_cast<int>(topS->cur.status) : 0;
        bool act0 = topS == NULL || topS->cur.actionable != 0;
        bool hit0 = trackedHasActiveHitbox(topS);
        bool grab0 = trackedHasActiveGrab(topS);
        bool xlu0 = trackedHasXlu(topS);
        bool ledge0 = trackedSawLedgeEvent(topS);
        bool stun0 = topS != NULL
                     && sf6IsDefenderStun(st0, topS->cur.hitstun, topS->cur.shieldStun, topS->cur.hitReceived,
                                          topS->cur.shieldReceived);
        int st1 = botS != NULL ? static_cast<int>(botS->cur.status) : 0;
        bool act1 = botS == NULL || botS->cur.actionable != 0;
        bool hit1 = trackedHasActiveHitbox(botS);
        bool grab1 = trackedHasActiveGrab(botS);
        bool xlu1 = trackedHasXlu(botS);
        bool ledge1 = trackedSawLedgeEvent(botS);
        bool stun1 = botS != NULL
                     && sf6IsDefenderStun(st1, botS->cur.hitstun, botS->cur.shieldStun, botS->cur.hitReceived,
                                          botS->cur.shieldReceived);
        sf6PushDualFrame(s_net->sf6, game::trackerFrame(), st0, act0, hit0, stun0, st1, act1, hit1, stun1,
                         grab0, xlu0, ledge0, grab1, xlu1, ledge1);
        if (topS != NULL && topS->fighter != NULL)
        {
            const FrameRecord* fr = frameRecord(topS->fighter);
            game::MotionInfo mi;
            bool gotM = game::readMotion(topS->fighter, mi);
            if (fr != NULL && (fr->flags & kFdValid) != 0)
            {
                float hOn[kFdMaxHit], hOff[kFdMaxHit];
                u8 hKind[kFdMaxHit];
                int hc = fr->hitCount < kFdMaxHit ? fr->hitCount : kFdMaxHit;
                for (int k = 0; k < hc; k++)
                {
                    hOn[k] = fr->hit[k].on;
                    hOff[k] = fr->hit[k].off;
                    hKind[k] = fr->hit[k].kind;
                }
                float bOn[kFdMaxBody], bOff[kFdMaxBody];
                int bc = fr->bodyCount < kFdMaxBody ? fr->bodyCount : kFdMaxBody;
                for (int k = 0; k < bc; k++)
                {
                    bOn[k] = fr->body[k].on;
                    bOff[k] = fr->body[k].off;
                }
                moveFrameCardLatch(s_net->moveCard, st0, gotM ? mi.kind : static_cast<int>(fr->motionKind),
                                   gotM ? mi.name : NULL, gotM ? mi.length : 0, hc, hOn, hOff, hKind, bc, bOn, bOff,
                                   fr->openTime);
            }
        }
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

        // Cohesive smoked-glass SF6 Dual Frame Strip strictly inside actionLogBox:
        // batched quad pass first (scrim card, cell troughs/cells/sheen/gaps, active-frame tick),
        // then text pass (P1/CPU tags and Brawl Display Font advantage readout).
        const float tagRight = ox + (wide ? 24.0f : 30.0f);
        const float cellsX = tagRight + 3.5f * xs;
        const bool hasCard = s_net->moveCard.valid != 0u;
        const float rowH = hasCard ? 9.0f : 10.0f;
        const float rowY[2] = {oy + (hasCard ? 4.0f : 6.0f), oy + (hasCard ? 15.0f : 19.0f)};
        const bool swapCpu = (mode == main::kActionLogCpu);
        const char* topTag = s_net->topIsCpu ? "CPU" : (swapCpu ? "P2" : "P1");
        const char* botTag = s_net->botIsCpu ? "CPU" : (swapCpu ? "P1" : "P2");
        const char* const rowTags[2] = {topTag, botTag};
        const gfx::Rgba tagCols[2] = {s_net->topIsCpu ? 0xC6F0FFFFu : 0xFFE2E2FFu,
                                      s_net->botIsCpu ? 0xC6F0FFFFu : 0xFFE2E2FFu};

        const Sf6StripState& sf = s_net->sf6;
        int filled = static_cast<int>(sf.filled);
        int startIdx = filled > visibleCells ? (filled - visibleCells) : 0;
        const float tagSc = ui::style::scaleForCap(9.5f);
        const float trackW = static_cast<float>(visibleCells) * cellPitch + (cellPitch - cellFillW);

        // Pass 1: subtle translucent glass container + matte recessed troughs + semantic cells.
        // Outer container gets a clean 2px white-alpha top bevel (nothing sits on top of it);
        // cell troughs stay matte dark; Dead Ash Lag cells stay flat matte (zero sheen).
        u8 cbMode = ui::activeColorblindMode();
        gfx::Rgba xluCapCol = ui::stateColor(ui::kStateColorGalint, cbMode);
        gfx::fillRect(ox, oy, bw, bh, 0x0C121B80u);
        gfx::fillRect(ox, oy, bw, 2.0f, kHudCellSheen);

        for (int r = 0; r < 2; r++)
        {
            gfx::fillRect(cellsX - 1.0f * xs, rowY[r] - 1.0f, trackW + 1.0f * xs, rowH + 2.0f, kHudTroughBg);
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

        // Pass 2: all text (P1/CPU tags + Brawl Display Font frame advantage readout).
        for (int r = 0; r < 2; r++)
        {
            float tw = gfx::textWidth(rowTags[r], tagSc);
            float tx = tagRight - tw;
            if (tx < ox + 3.0f * xs)
            {
                tx = ox + 3.0f * xs;
            }
            float ty = ui::style::textYForCap(rowY[r] + (rowH - 9.5f) * 0.5f, tagSc);
            drawOutlinedText(tx, ty, rowTags[r], tagCols[r], tagSc, tagSc);
        }

        // Bold Brawl Display Font (0x80497DA4, 21 scanlines) frame advantage readout on right.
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
                strcpy(advBuf, "0f");
                topCol = ui::gradeColor(ui::kGradeOkay, cbMode);
                botCol = cbMode == main::kColorblindOff ? 0xD89B00FFu : topCol;
            }
        }
        else
        {
            strcpy(advBuf, "--");
        }
        float advSc = 21.0f / 24.0f;
        float advAreaX = cellsX + static_cast<float>(visibleCells) * cellPitch + 4.0f * xs;
        float advAreaW = (ox + bw - 3.5f * xs) - advAreaX;
        float advW = gfx::displayTextWidth(advBuf, advSc);
        float advSx = (advW > advAreaW && advW > 0.0f) ? (advSc * advAreaW / advW) : advSc;
        float drawW = advW > advAreaW ? advAreaW : advW;
        float advX = advAreaX + (advAreaW - drawW) * 0.5f;
        float stripMidY = (rowY[0] + rowY[1] + rowH) * 0.5f;
        float advY = stripMidY - 10.5f - 2.0f * advSc;
        gfx::displayText(advX, advY, advBuf, topCol, botCol, advSx, advSc, 1.6f, kHudOutlineEdge);

        // Integrated Live Move Frame-Data footer bar inside actionLogBox (zero external footprint).
        if (hasCard)
        {
            float divY = rowY[1] + rowH + 2.0f;
            gfx::fillRect(ox + 4.0f * xs, divY, bw - 8.0f * xs, 1.0f, kSmokedDivider);
            char cardBuf[56];
            formatMoveFrameCard(s_net->moveCard, cardBuf, sizeof(cardBuf));
            if (cardBuf[0] != '\0')
            {
                float cardSc = ui::style::scaleForCap(8.0f);
                float maxW = bw - 10.0f * xs;
                float tw = gfx::textWidth(cardBuf, cardSc);
                float sx = (tw > maxW && tw > 0.0f) ? (cardSc * maxW / tw) : cardSc;
                float cy = ui::style::textYForCap(divY + 2.5f, cardSc);
                drawOutlinedText(ox + 5.0f * xs, cy, cardBuf, 0xE2EEFAFFu, sx, cardSc);
            }
        }

#if TM_TEST_TELEMETRY
        s_net->debug.sf6VisibleCells = static_cast<u8>(visibleCells);
        s_net->debug.sf6RelocatedTop = players > 2 ? 1u : 0u;
        s_net->debug.drawCalls++;
#endif
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif
}
}
