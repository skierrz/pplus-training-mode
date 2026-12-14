#include "extra/frame_meter.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <cstdio>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include <so/collision/so_collision_attack_module_impl.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/frame_meter_core.h"
#include "extra/drill_practice_driver.h"
#include "extra/frame_data.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/pplus_collision.h"
#include "main/display/display.h"
#include "main/game/body.h"
#include "main/game/freeze.h"
#include "main/game/motion.h"
#include "main/game/replay_takeover.h"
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
        // Razor-sharp 90-degree monochrome frame rail (zero blue-slate tint).
        void drawSharpFrameRail(float x, float y, float w, float h, float xs)
        {
            gfx::fillRect(x - xs, y - 1.0f, w + 2.0f * xs, h + 2.0f, 0x080808E8u);
            gfx::fillRect(x, y, w, h, 0xCCCCCC44u);
            gfx::fillRect(x + xs, y + 1.0f, w - 2.0f * xs, h - 2.0f, 0x0A0A0AF0u);
        }

        // Single-pass Gouraud luminance lift / shade for live raised cells.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
        gfx::Rgba shiftCellRgb(gfx::Rgba col, int delta)
        {
            int r = static_cast<int>((col >> 24) & 0xFFu) + delta;
            int g = static_cast<int>((col >> 16) & 0xFFu) + delta;
            int b = static_cast<int>((col >> 8) & 0xFFu) + delta;
            r = r < 0 ? 0 : (r > 255 ? 255 : r);
            g = g < 0 ? 0 : (g > 255 ? 255 : g);
            b = b < 0 ? 0 : (b > 255 ? 255 : b);
            return (static_cast<u32>(r) << 24) | (static_cast<u32>(g) << 16) | (static_cast<u32>(b) << 8)
                   | (col & 0xFFu);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        struct FrameMeterNet {
#if TM_TEST_TELEMETRY
            FrameMeterLogState st;
            FrameMeterDebugBlock debug;
#endif
            FrameStripState strip;
            MoveFrameCard moveCard;
            u8 activeTarget;
            u8 topIsCpu;
            u8 botIsCpu;
            u8 topPlayer;
            u8 botPlayer;
        };

        static FrameMeterNet* s_net = NULL;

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
                if (frameStripIsLedgeStatus(t->events[k].status))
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
        void syncDebug(FrameMeterNet& net, u8 mode, u8 slot)
        {
            FrameMeterDebugBlock& d = net.debug;
            const FrameMeterLogState& st = net.st;
            const FrameStripState& sf = net.strip;
            d.magic = kFrameMeterDebugMagic;
            d.version = kFrameMeterDebugVersion;
            d.targetMode = mode;
            d.trackedSlot = slot;
            d.count = st.count;
            d.totalTransitions = st.totalTransitions;
            d.lastFrame = st.lastFrame;
            for (int i = 0; i < kFrameMeterLogCap; i++)
            {
                const FrameMeterLogEntry* e = frameMeterLogAt(st, i);
                if (e != NULL)
                {
                    memcpy(&d.entries[i], e, sizeof(*e));
                }
                else
                {
                    d.entries[i].frames = 0;
                    d.entries[i].label[0] = '\0';
                }
            }
            d.stripAdvantage = sf.advantage;
            d.stripHasAdvantage = sf.hasAdvantage;
            d.stripFilled = sf.filled;
            for (int r = 0; r < 2; r++)
            {
                for (int k = 0; k < kFmMaxCells; k++)
                {
                    d.stripCells[r][k] = k < static_cast<int>(sf.filled) ? frameStripCellAt(sf, r, k) : 0u;
                }
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#else
        inline void syncDebug(FrameMeterNet&, u8, u8) {}
#endif
        struct FrameStripSideSample {
            int st;
            bool act;
            bool cellAct;
            bool hit;
            bool grab;
            bool xlu;
            bool ledge;
            bool stun;
        };

        void sampleFrameStripSide(const game::Tracked* tr, FrameStripSideSample& out)
        {
            out.st = tr != NULL ? static_cast<int>(tr->cur.status) : 0;
            out.act = tr == NULL || tr->cur.actionable != 0;
            out.cellAct = tr == NULL
                          || frameStripCellActionable(out.st, tr->cur.airborne != 0, tr->cur.groups, tr->cur.cancel,
                                               tr->cur.hitlag, tr->cur.hitstun, out.act);
            out.hit = trackedHasActiveHitbox(tr);
            out.grab = trackedHasActiveGrab(tr);
            out.xlu = trackedHasXlu(tr);
            out.ledge = trackedSawLedgeEvent(tr);
            out.stun = tr != NULL
                       && frameStripIsDefenderStun(out.st, tr->cur.hitstun, tr->cur.shieldStun, tr->cur.hitReceived,
                                            tr->cur.shieldReceived);
        }
    }

    void frameMeterAttach()
    {
        FrameMeterNet* net = s_net;
        if (net == NULL)
        {
            net = allocNetArray<FrameMeterNet>(1);
            s_net = net;
        }
        if (net == NULL)
        {
            return;
        }
#if TM_TEST_TELEMETRY
        frameMeterLogReset(net->st);
#endif
        net->activeTarget = main::kFrameMeterOff;
        frameStripReset(net->strip);
        memset(&net->moveCard, 0, sizeof(net->moveCard));
        syncDebug(*net, main::settings().general.frameMeter, 0xFF);
#if TM_TEST_TELEMETRY
        TM_LOG("action_log: debug block at %08x\n", reinterpret_cast<u32>(&net->debug));
#endif
    }

    void frameMeterDetach()
    {
        freeNetPtr(s_net);
    }

    void frameMeterReset()
    {
        FrameMeterNet* const net = s_net;
        if (net != NULL)
        {
#if TM_TEST_TELEMETRY
            frameMeterLogReset(net->st);
#endif
            net->activeTarget = main::kFrameMeterOff;
            frameStripReset(net->strip);
            memset(&net->moveCard, 0, sizeof(net->moveCard));
            syncDebug(*net, main::settings().general.frameMeter, 0xFF);
        }
    }

    void frameMeterFrame()
    {
        FrameMeterNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        u8 mode = main::settings().general.frameMeter;
        bool changed = (mode != net->activeTarget);
        if (changed)
        {
#if TM_TEST_TELEMETRY
            frameMeterLogReset(net->st);
            net->st.activeTarget = mode;
#endif
            net->activeTarget = mode;
            frameStripReset(net->strip);
            memset(&net->moveCard, 0, sizeof(net->moveCard));
        }
        if (mode == main::kFrameMeterOff)
        {
            if (changed)
            {
                syncDebug(*net, mode, 0xFF);
            }
            return;
        }
        const game::Tracked* p1 = NULL;
        const game::Tracked* p2 = NULL;
        u8 slot = 0xFF;
        bool wantCpu = (mode == main::kFrameMeterCpu);
        int replayPrimary = game::replayPrimaryPlayer();
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const game::Tracked* t = game::tracked(i);
            if (t == NULL || !t->used || t->partner)
            {
                continue;
            }
            bool tCpu = (replayPrimary >= 0) ? (t->playerNo != replayPrimary) : t->cpu;
            if (p1 == NULL && !tCpu)
            {
                p1 = t;
            }
            else if (p2 == NULL && (tCpu || t != p1))
            {
                p2 = t;
            }
            if (slot == 0xFF && tCpu == wantCpu)
            {
                slot = static_cast<u8>(i);
#if TM_TEST_TELEMETRY
                int status = static_cast<int>(t->cur.status);
                game::MotionInfo mi;
                bool gotM = (t->fighter != NULL && game::readMotion(t->fighter, mi));
                frameMeterLogPushFrame(net->st, game::trackerFrame(), status, gotM ? mi.kind : -1,
                                   t->cur.airborne != 0, NULL, gotM ? mi.name : NULL);
#endif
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
        net->topIsCpu = (topRow != NULL && topRow->cpu) ? 1u : 0u;
        net->botIsCpu = (botRow != NULL && botRow->cpu) ? 1u : 0u;
        net->topPlayer = (topRow != NULL && topRow->playerNo >= 0 && topRow->playerNo < 4)
                             ? static_cast<u8>(topRow->playerNo)
                             : 0u;
        net->botPlayer = (botRow != NULL && botRow->playerNo >= 0 && botRow->playerNo < 4)
                             ? static_cast<u8>(botRow->playerNo)
                             : 1u;
        const game::Tracked* topS = (standby && net->topIsCpu != 0u) ? NULL : topRow;
        const game::Tracked* botS = (standby && net->botIsCpu != 0u) ? NULL : botRow;
        FrameStripSideSample s0;
        FrameStripSideSample s1;
        sampleFrameStripSide(topS, s0);
        sampleFrameStripSide(botS, s1);
        frameStripPushDualFrame(net->strip, game::trackerFrame(), s0.st, s0.act, s0.hit, s0.stun, s1.st, s1.act, s1.hit,
                         s1.stun, s0.grab, s0.xlu, s0.ledge, s1.grab, s1.xlu, s1.ledge, s0.cellAct ? 1 : 0,
                         s1.cellAct ? 1 : 0);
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
                moveFrameCardLatch(net->moveCard, s0.st, gotM ? mi.kind : static_cast<int>(fr->motionKind),
                                   gotM ? mi.name : NULL, gotM ? mi.length : 0, hc, hOn, hOff, hKind, bc, bOn, bOff,
                                   fr->openTime);
            }
        }
        syncDebug(*net, mode, slot);
    }

    void frameMeterDraw(const game::MatchState& match)
    {
        FrameMeterNet* const net = s_net;
        u8 mode = main::settings().general.frameMeter;
        if (net == NULL || mode == main::kFrameMeterOff || !match.running || match.paused
            || gfx::lineHeight(0.5f) <= 0.0f)
        {
            return;
        }

        const bool wide = gfx::widescreen();
        const float xs = ui::layout::xsOf(wide);
        const int players = activePlayerCount();
        const bool timerOn = !match.training || display::hudShown();
        const ui::layout::Box b = ui::layout::frameMeterBox(wide, players, timerOn);
        const float ox = b.x0, oy = b.y0, bw = b.x1 - b.x0, bh = b.y1 - b.y0;
        const int visibleCells = wide ? kFmCells16 : kFmCells43;
        const float cellPitch = wide ? 6.0f : 8.0f;
        const float cellFillW = wide ? 4.8f : 6.4f;

        // Frameless dual-row Frame Strip strictly inside frameMeterBox:
        // zero outer slab box and zero top sheen bar. In 2P modes, one unified recessed
        // dark trough holds both rows cleanly; in solo standby modes (BTT, Ledgedash, etc.),
        // collapses to a compact right-anchored 1-row P1 strip with no dead CPU row or "--".
        const bool solo = drillPracticeCpuInStandby();
        const bool inFrameAdv =
            (match.training
             && (main::settings().general.frameAdvance != 0u || game::heldByOthers() || game::otherStopBits() != 0u))
            || (game::replaySession() && game::replayWatchPaused());
        const bool hasCard = net->moveCard.valid != 0u
                             && main::studyDisplayActive(main::settings().inputViewerOpts.moveFrameData, inFrameAdv);
        const int rowCount = solo ? 1 : 2;
        const float rowH = hasCard ? 8.5f : 9.5f;
        const float rowGap = 2.0f;
        const float rowY[2] = {solo ? (oy + (hasCard ? 7.5f : 10.5f)) : (oy + (hasCard ? 4.0f : 5.0f)),
                               oy + (hasCard ? 4.0f : 5.0f) + rowH + rowGap};
        static const char* const kPTags[4] = {"P1", "P2", "P3", "P4"};
        const char* topTag = (!solo && net->topIsCpu) ? "CPU" : kPTags[net->topPlayer & 3u];
        const char* botTag = net->botIsCpu ? "CPU" : kPTags[net->botPlayer & 3u];
        const char* const rowTags[2] = {topTag, botTag};
        const gfx::Rgba tagCols[2] = {(!solo && net->topIsCpu) ? 0x9CE8FFFFu : 0xFF444CFFu,
                                      net->botIsCpu ? 0x9CE8FFFFu : 0xFF444CFFu};

        const FrameStripState& sf = net->strip;
        int filled = static_cast<int>(sf.filled);
        int startIdx = filled > visibleCells ? (filled - visibleCells) : 0;
        const float tagCap = 9.0f;
        const float trackW = i2f(visibleCells) * cellPitch - (cellPitch - cellFillW);
        const float troughPadX = 3.0f * xs;
        // 4.5px top/bottom trough padding cleanly houses the exterior 2px XLU rail (1px outside cells).
        const float troughPadY = 4.5f;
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

        // Pass 1: razor-sharp 90-degree monochrome frame trough +
        // single-pass Gouraud vertical sheen on live cells + exterior 2px XLU rail.
        u8 cbMode = ui::activeColorblindMode();
        gfx::Rgba xluRailCol = ui::stateColor(ui::kStateColorGalint, cbMode);
        drawSharpFrameRail(troughX, troughY, troughW, troughH, xs);
        if (!solo)
        {
            // Subtle 1px horizontal seam rule aligning P1 & CPU columns cleanly.
            gfx::fillRect(troughX + xs, rowY[0] + rowH + 0.5f, troughW - 2.0f * xs, 1.0f, 0xCCCCCC24u);
        }

        for (int r = 0; r < rowCount; r++)
        {
            const float xluY = (r == 0) ? (rowY[0] - 3.0f) : (rowY[1] + rowH + 1.0f);
            for (int c = 0; c < visibleCells; c++)
            {
                int src = startIdx + c;
                u8 raw = (src < filled) ? frameStripCellAt(sf, r, src) : static_cast<u8>(kFmCellEmpty);
                u8 kind = frameStripCellKind(raw);
                bool hasXlu = frameStripCellHasXlu(raw);
                float cx = cellsX + i2f(c) * cellPitch;
                gfx::Rgba cellCol = frameStripCellColor(raw, cbMode);
                if (kind != kFmCellEmpty && kind != kFmCellRecovery)
                {
                    // Single-pass Gouraud vertical sheen (+14% top lift -> -10% bot shade).
                    gfx::fillGradV(cx, rowY[r], cellFillW, rowH, shiftCellRgb(cellCol, 36),
                                   shiftCellRgb(cellCol, -26));
                }
                else
                {
                    // Dead Ash Lag & Empty cells remain pure flat matte for instant figure-ground pop.
                    gfx::fillRect(cx, rowY[r], cellFillW, rowH, cellCol);
                }
                if (hasXlu && kind != kFmCellGalint)
                {
                    // Exterior 2px Bright Ice-Aqua XLU rail outside row 0 / below row 1 (zero cell occlusion).
                    gfx::fillRect(cx, xluY, cellFillW, 2.0f, xluRailCol);
                }
            }
        }

        // Pass 2: all text (bare 1px-shadowed P1/CPU tags + proportional DisplayFont advantage readout).
        for (int r = 0; r < rowCount; r++)
        {
            float capTop = rowY[r] + (rowH - tagCap) * 0.5f;
            drawShadowCapText(tagRight, capTop, rowTags[r], tagCols[r], tagCap, true);
        }

        if (!solo && sf.hasAdvantage)
        {
            // Proportional Brawl Display Font (15 scanlines; hidden cleanly when idle, no "--" clutter).
            char advBuf[12];
            gfx::Rgba topCol = kHudTextValue;
            gfx::Rgba botCol = kHudTextLabel;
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

        // Compact frameless Live Move Frame-Data strip under the sharp trough (strictly inside frameMeterBox).
        if (hasCard)
        {
            char cardBuf[56];
            formatMoveFrameCard(net->moveCard, cardBuf, sizeof(cardBuf));
            if (cardBuf[0] != '\0')
            {
                const float cardCap = 8.0f;
                float cardSc = ui::style::scaleForCap(cardCap);
                float maxW = troughW;
                float tw = gfx::textWidth(cardBuf, cardSc);
                float sx = (tw > maxW && tw > 0.0f) ? (cardSc * maxW / tw) : cardSc;
                float cardY = ui::style::textYForCap(troughY + troughH + 2.5f, cardSc);
                gfx::text(troughX + xs, cardY + 1.0f, cardBuf, 0x080808E8u, sx, cardSc);
                gfx::text(troughX, cardY, cardBuf, 0xF4F4F4FFu, sx, cardSc);
            }
        }

#if TM_TEST_TELEMETRY
        net->debug.stripVisibleCells = static_cast<u8>(visibleCells);
        net->debug.stripRelocatedTop = players > 2 ? 1u : 0u;
        net->debug.drawCalls++;
#endif
    }
}
}
