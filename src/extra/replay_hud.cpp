#include "extra/replay_hud.h"

#include <cstdio>
#ifdef __MWERKS__
#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <gf/gf_camera.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/so_module_accesser.h>
#endif

#include "extra/fighter_swap.h"
#include "extra/menu_descriptions.h"
#include "main/game/fighters.h"
#include "main/game/replay_takeover.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/ui/hud_layout.h"
#include "main/ui/style.h"
#include "shared/game/mem.h"

namespace tm {
namespace extra {
    using namespace ui::style;

    namespace {
        enum {
            kColWash = 0x000000BDu,          // 74% feathered dark wash center
            kColWashWhisper = 0x000000ADu,   // 68% feathered whisper center
            kColSeekTrack = 0xFFFFFF3Du,     // 24% hairline future track
            kColSoloGold = 0xF7CE38FFu,
            kColLocatorGold = 0xFFE038FFu,
            kColLiveRed = 0xFF3B48FFu,
            kColP1Red = 0xFF3B48FFu,
            kColP2Blue = 0x2E90FFFFu,
            kColSeekCyan = 0x38E8FFFFu,
            kColShadow = 0x05080DE8u,
            kColOutline = 0x05080DF2u,
            kColTextBright = 0xF8FCFFFFu,
            kColTextGold = 0xFFE478FFu
        };

#ifndef TM_MODULE_EXTRA
        // Single packed NUL-separated string table scraped by scripts/gen_menu_descriptions.py.
        static const char kReplayHudStr[] =
            // 0..3: opponent modes
            "Stand\0Lab CPU\0Game AI\0Replay Slice\0"
            // 4..7: Try Ends modes
            "Manual\0Combo Drops\0" "10s\0" "20s\0"
            // 8..17: transient notices (ReplayNoticeKind 1..10)
            "Bookmarked\0Exported .tmr\0Export failed\0Returned to Watch\0Takeover Active\0"
            "No watch keyframe yet\0Retry\0Jumped -1s\0Paused\0Playing\0"
            // 18..27: modal row descriptions (ReplayModalRow 0..9)
            "Take live control of Player 1 from this moment.\0"
            "Take live control of Player 2 from this moment.\0"
            "Replay Slice plays real opponent inputs, then hands off to Lab CPU.\0"
            "Rewind and play a brief visual lead-in before handing you control.\0"
            "Choose whether a live try runs manually or auto-retries.\0"
            "Adjust passive replay playback speed while watching.\0"
            "Drop a gold bookmark on the timeline at the current frame.\0"
            "Leave live Takeover and resume watching the replay.\0"
            "Save this moment (positions + opponent slice) as a .tmr recording.\0"
            "Open Brawl's native pause screen to adjust camera or exit replay.\0"
            // 28..40: modal row labels & whisper
            "Take Over P1\0Resume P1 Takeover\0Take Over P2\0Resume P2 Takeover\0"
            "Opponent\0Pre-Roll\0Try Ends\0Playback Speed\0Bookmark Frame\0"
            "Return to Watch\0Export Moment (.tmr)\0Brawl Pause / Exit Replay\0"
            "Replay HUD hidden - press B to show";
#endif

        const char* rhStr(u8 idx)
        {
#ifdef TM_MODULE_EXTRA
            return extraString(kExtraStrReplayHud, idx);
#else
            const char* p = kReplayHudStr;
            for (u8 i = 0u; i < idx; i++)
            {
                while (*p++ != '\0') {}
            }
            return p;
#endif
        }

        const char* oppModeLabel(u8 mode)
        {
            return rhStr(mode < game::kReplayOppModeCount ? mode : 0u);
        }

        const char* tryEndLabel(u8 mode)
        {
            return rhStr(static_cast<u8>(4u + (mode < game::kReplayTryEndCount ? mode : 0u)));
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        float outlinedText(float x, float y, const char* s, gfx::Rgba col, gfx::Rgba outCol, float scale, float xs)
        {
            if (s == NULL || *s == '\0')
            {
                return x;
            }
            const float dx[4] = {-xs, xs, 0.0f, 0.0f};
            const float dy[4] = {0.0f, 0.0f, -1.0f, 1.0f};
            for (int i = 0; i < 4; i++)
            {
                gfx::text(x + dx[i], y + dy[i], s, outCol, scale, scale);
            }
            return gfx::text(x, y, s, col, scale, scale);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        const char* noticeLabel(u8 kind)
        {
            if (kind >= 1u && kind <= 10u)
            {
                return rhStr(static_cast<u8>(7u + kind));
            }
            return NULL;
        }

        void formatFrameTime(u32 frames, char* out, u32 cap)
        {
            u32 mins = frames / 3600u;
            u32 secs = (frames / 60u) % 60u;
            u32 rem = frames % 60u;
            snprintf(out, cap, "%u:%02u.%02u", static_cast<unsigned>(mins), static_cast<unsigned>(secs),
                     static_cast<unsigned>(rem));
        }

        // 3-segment feathered horizontal dark wash (0% -> centerCol -> centerCol -> 0%).
        void drawFeatheredWash(float x, float y, float w, float h, gfx::Rgba centerCol)
        {
            float feather = w * 0.16f;
            float midX0 = x + feather;
            float midX1 = x + w - feather;
            gfx::Rgba clear = centerCol & 0xFFFFFF00u;
#ifdef __MWERKS__
            gfx::prepare();
            GXBegin(GX_QUADS, GX_VTXFMT1, 12);
            // Left feather
            gfx::vertex(x, y, clear);
            gfx::vertex(midX0, y, centerCol);
            gfx::vertex(midX0, y + h, centerCol);
            gfx::vertex(x, y + h, clear);
            // Solid center
            gfx::vertex(midX0, y, centerCol);
            gfx::vertex(midX1, y, centerCol);
            gfx::vertex(midX1, y + h, centerCol);
            gfx::vertex(midX0, y + h, centerCol);
            // Right feather
            gfx::vertex(midX1, y, centerCol);
            gfx::vertex(x + w, y, clear);
            gfx::vertex(x + w, y + h, clear);
            gfx::vertex(midX1, y + h, centerCol);
#else
            gfx::fillRect(midX0, y, midX1 - midX0, h, centerCol);
#endif
        }

        // 24-segment unit circle cos/sin lookup for contracting Smash locator ring (zero <cmath> bloat).
        void unitCircle24(int idx, float& ox, float& oy)
        {
            static const float kSinQ[7] = {0.0f, 0.25882f, 0.50000f, 0.70711f, 0.86603f, 0.96593f, 1.0f};
            int k = ((idx % 24) + 24) % 24;
            int q = k / 6;
            int r = k % 6;
            if (q == 0) { ox = kSinQ[6 - r]; oy = kSinQ[r]; }
            else if (q == 1) { ox = -kSinQ[r]; oy = kSinQ[6 - r]; }
            else if (q == 2) { ox = -kSinQ[6 - r]; oy = -kSinQ[r]; }
            else { ox = kSinQ[r]; oy = -kSinQ[6 - r]; }
        }

        void drawRing24(float cx, float cy, float radius, float thick, float xs, gfx::Rgba col)
        {
            if (radius <= thick)
            {
                return;
            }
            float outRx = (radius + thick * 0.5f) * xs;
            float outRy = radius + thick * 0.5f;
            float inRx = (radius - thick * 0.5f) * xs;
            float inRy = radius - thick * 0.5f;
#ifdef __MWERKS__
            gfx::prepare();
            GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT1, 50);
            for (int i = 0; i <= 24; i++)
            {
                float ux, uy;
                unitCircle24(i, ux, uy);
                gfx::vertex(cx + ux * outRx, cy - uy * outRy, col);
                gfx::vertex(cx + ux * inRx, cy - uy * inRy, col);
            }
#else
            (void)cx;
            (void)cy;
            (void)outRx;
            (void)outRy;
            (void)inRx;
            (void)inRy;
            (void)col;
#endif
        }

        // Brawl-official slanted metallic-gold YOU emblem plate + obsidian border + specular top rim + chevron.
        void drawBrawlYouEmblem(float cxPos, float bottomY, float alpha, float scale, float xs)
        {
            if (alpha <= 0.02f)
            {
                return;
            }
            float bw = 42.0f * scale * xs;
            float bh = 16.0f * scale;
            float slant = 4.5f * scale * xs;
            float left = cxPos - bw * 0.5f;
            float top = bottomY - bh - 5.5f * scale;

            gfx::Rgba shCol = scaleAlpha(0x04060AEBu, alpha);
            gfx::Rgba edgeCol = scaleAlpha(0x07090FFFu, alpha);
            gfx::Rgba topCol = scaleAlpha(0xFFF5B0FFu, alpha);
            gfx::Rgba botCol = scaleAlpha(0xC88A0AFFu, alpha);
            gfx::Rgba specCol = scaleAlpha(0xFFFFFFC8u, alpha);
            gfx::Rgba inkCol = scaleAlpha(0x090C12FFu, alpha);
            gfx::Rgba chevCol = scaleAlpha(kColSoloGold, alpha);

#ifdef __MWERKS__
            gfx::prepare();
            GXBegin(GX_QUADS, GX_VTXFMT1, 16);
            // 1. Sharp obsidian drop shadow
            gfx::vertex(left + slant + 1.5f * xs, top + 2.0f, shCol);
            gfx::vertex(left + bw + 1.5f * xs, top + 2.0f, shCol);
            gfx::vertex(left + bw - slant + 1.5f * xs, top + bh + 2.0f, shCol);
            gfx::vertex(left + 1.5f * xs, top + bh + 2.0f, shCol);
            // 2. Outer obsidian border
            gfx::vertex(left + slant - 1.4f * xs, top - 1.4f, edgeCol);
            gfx::vertex(left + bw + 1.4f * xs, top - 1.4f, edgeCol);
            gfx::vertex(left + bw - slant + 1.4f * xs, top + bh + 1.4f, edgeCol);
            gfx::vertex(left - 1.4f * xs, top + bh + 1.4f, edgeCol);
            // 3. Metallic Solo-Gold gradient fill
            gfx::vertex(left + slant, top, topCol);
            gfx::vertex(left + bw, top, topCol);
            gfx::vertex(left + bw - slant, top + bh, botCol);
            gfx::vertex(left, top + bh, botCol);
            // 4. Crisp 1px specular top rim
            gfx::vertex(left + slant + 1.0f * xs, top + 1.0f, specCol);
            gfx::vertex(left + bw - 1.5f * xs, top + 1.0f, specCol);
            gfx::vertex(left + bw - 2.0f * xs, top + 2.2f, specCol);
            gfx::vertex(left + slant + 0.5f * xs, top + 2.2f, specCol);
#else
            gfx::fillRect(left, top, bw, bh, botCol);
#endif
            // Gold downward chevron pointing cleanly at intact native Brawl P1/P2 tag below.
            float cw = 5.2f * scale * xs;
            gfx::fillTri(cxPos - cw - xs, bottomY - 5.2f * scale, cxPos + cw + xs, bottomY - 5.2f * scale, cxPos,
                         bottomY + 2.0f * scale, edgeCol);
            gfx::fillTri(cxPos - cw, bottomY - 4.4f * scale, cxPos + cw, bottomY - 4.4f * scale, cxPos,
                         bottomY + 0.8f * scale, chevCol);

            // Bold dark-ink Brawl DisplayFont "YOU" centered in plate.
            float cap = 10.2f * scale;
            float dScale = displayScaleForCap(cap);
            float tw = gfx::displayTextWidth("YOU", dScale);
            float tx = cxPos - tw * 0.5f;
            float ty = displayYForCap(top + (bh - cap) * 0.5f, dScale);
            gfx::displayText(tx, ty, "YOU", inkCol, inkCol, dScale, dScale, 0.0f, 0u);
        }

        // Subtle Solo-Gold corner bracket highlighting the armed/active fighter's bottom % portrait (2P only).
        void drawPortraitBracket(int playerNo, int fighterCount, bool wide)
        {
            if (fighterCount != 2 || (playerNo != 0 && playerNo != 1))
            {
                return;
            }
            float xs = gfx::xScale();
            float x0 = wide ? (playerNo == 0 ? 194.0f : 400.0f) : (playerNo == 0 ? 156.0f : 424.0f);
            float bw = wide ? 44.0f : 58.0f;
            float y0 = 395.0f;
            float bh = 42.0f;
            float t = 2.0f;
            float tx = t * xs;
            gfx::Rgba col = scaleAlpha(kColSoloGold, 0.88f);
            gfx::fillRect(x0, y0, bw, t, col);
            gfx::fillRect(x0, y0 + bh - t, bw, t, col);
            gfx::fillRect(x0, y0, tx, bh, col);
            gfx::fillRect(x0 + bw - tx, y0, tx, bh, col);
        }

        // Projects the armed/active fighter and draws the 18f contracting locator ring + Brawl-official YOU emblem
        // cleanly ABOVE Brawl's native P1-P4 / nametag marker (never overwriting native Brawl tags!).
        void drawOverheadPointer(const game::ReplayTakeoverCore& core, int activePlayer,
                                 const game::FighterRef* refs, int fighterCount)
        {
#ifdef __MWERKS__
            gfCameraManager* camMgr = gfCameraManager::getManager();
            if (!game::isRam(camMgr))
            {
                return;
            }
            const game::FighterRef* target = NULL;
            for (int i = 0; i < fighterCount; i++)
            {
                if (refs[i].playerNo == activePlayer)
                {
                    target = &refs[i];
                    break;
                }
            }
            if (target == NULL)
            {
                return;
            }
            game::FighterState fs;
            if (!game::readState(*target, fs) || fs.status == game::kStatusDead)
            {
                return;
            }
            float topWorldY = fs.y + 22.0f;
            const soModuleEnumeration* mods = game::fighterModules(target->fighter);
            if (mods != NULL && game::isRam(mods->m_groundModule))
            {
                Vec2f up = mods->m_groundModule->getUpPos(0);
                if (up.m_y > fs.y + 4.0f && up.m_y < fs.y + 60.0f)
                {
                    topWorldY = up.m_y;
                }
            }
            Vec3f wpCenter(fs.x, fs.y + 9.0f, 0.0f);
            Vec2f spCenter(0.0f, 0.0f);
            camMgr->m_cameras[0].calcProjection3Dto2D(&wpCenter, &spCenter);

            Vec3f wpTop(fs.x, topWorldY, 0.0f);
            Vec2f spTop(0.0f, 0.0f);
            camMgr->m_cameras[0].calcProjection3Dto2D(&wpTop, &spTop);

            float xs = gfx::xScale();
            if (spCenter.m_x >= 16.0f && spCenter.m_x <= 624.0f && spCenter.m_y >= 16.0f && spCenter.m_y <= 464.0f)
            {
                if (core.lockRingTimer > 0u)
                {
                    float prog = 1.0f - static_cast<float>(core.lockRingTimer) / static_cast<float>(game::kReplayLockRingFrames);
                    float inv = 1.0f - prog;
                    float ease = 1.0f - inv * inv;
                    float radius = 64.0f - ease * 36.0f;
                    // Smooth arch alpha peaking at 0.95 mid-contraction.
                    float alpha = 4.0f * prog * inv * 0.95f;
                    drawRing24(spCenter.m_x, spCenter.m_y, radius, 3.0f, xs, scaleAlpha(kColLocatorGold, alpha));
                    // 4 crisp white Smash cardinal tick notches pointing inward toward fighter center.
                    gfx::Rgba tickCol = scaleAlpha(0xFFFFFFFFu, alpha);
                    float tw = 2.4f * xs;
                    gfx::fillRect(spCenter.m_x - tw * 0.5f, spCenter.m_y - (radius + 6.0f), tw, 10.0f, tickCol);
                    gfx::fillRect(spCenter.m_x - tw * 0.5f, spCenter.m_y + (radius - 4.0f), tw, 10.0f, tickCol);
                    gfx::fillRect(spCenter.m_x - (radius + 6.0f) * xs, spCenter.m_y - 1.2f, 10.0f * xs, 2.4f, tickCol);
                    gfx::fillRect(spCenter.m_x + (radius - 4.0f) * xs, spCenter.m_y - 1.2f, 10.0f * xs, 2.4f, tickCol);
                }
                else if (core.switchPopTimer > 0u && core.phase == game::kReplayWatching)
                {
                    float prog = 1.0f - static_cast<float>(core.switchPopTimer) / static_cast<float>(game::kReplaySwitchPopFrames);
                    float radius = 44.0f - prog * 14.0f;
                    drawRing24(spCenter.m_x, spCenter.m_y, radius, 2.2f, xs,
                               scaleAlpha(kColSoloGold, (1.0f - prog) * 0.75f));
                }
            }

            float popLift = 0.0f;
            if (core.switchPopTimer > 0u)
            {
                float p = static_cast<float>(core.switchPopTimer) / static_cast<float>(game::kReplaySwitchPopFrames);
                popLift = 4.0f * p * (1.0f - p) * 5.0f;
            }
            float anchorX = spTop.m_x;
            float anchorY = spTop.m_y - 26.0f - popLift;
            if (anchorX >= 48.0f && anchorX <= 592.0f && anchorY >= 46.0f && anchorY <= 408.0f)
            {
                if (core.phase == game::kReplayWatching)
                {
                    // Gentle 60fps 1.6px triangular bob in Watch mode.
                    int cyc = static_cast<int>(core.watchTicks % 60u);
                    float bob = (cyc < 30 ? (static_cast<float>(cyc) / 15.0f - 1.0f)
                                          : (1.0f - static_cast<float>(cyc - 30) / 15.0f)) * 1.6f;
                    drawBrawlYouEmblem(anchorX, anchorY + bob, 0.96f, 0.96f, xs);
                }
                else if (core.phase == game::kReplayActive && core.youTagTimer > 0u)
                {
                    float a = core.youTagTimer >= 22u ? 1.0f : (static_cast<float>(core.youTagTimer) / 22.0f);
                    drawBrawlYouEmblem(anchorX, anchorY, a, 1.05f, xs);
                }
            }
#else
            (void)core;
            (void)activePlayer;
            (void)refs;
            (void)fighterCount;
#endif
        }

        void drawTimelineHud(const game::ReplayTakeoverCore& core)
        {
            const float xs = gfx::xScale();
            const bool wide = gfx::widescreen();

            if (core.hudHidden != 0u)
            {
                if (core.whisperTimer > 0u)
                {
                    float a = core.whisperTimer >= 25u ? 1.0f : (static_cast<float>(core.whisperTimer) / 25.0f);
                    drawFeatheredWash(140.0f, 434.0f, 360.0f, 22.0f, scaleAlpha(kColWashWhisper, a));
                    float sc = scaleForCap(kTypeMicro);
                    const char* msg = rhStr(40u);
                    float tw = gfx::textWidth(msg, sc);
                    float ty = textYForCap(441.0f, sc);
                    gfx::text(320.0f - tw * 0.5f + xs, ty + 1.0f, msg, scaleAlpha(kColShadow, a), sc);
                    gfx::text(320.0f - tw * 0.5f, ty, msg, scaleAlpha(kColTextBright, a), sc);
                }
                return;
            }

            game::FighterRef refs[game::kMaxFighters];
            int fighterCount = game::listFighters(refs, game::kMaxFighters);
            bool isLive = (core.phase == game::kReplayActive);
            int activePlayer = isLive ? static_cast<int>(core.targetPlayer) : static_cast<int>(core.armedPlayer);
            if (activePlayer < 0 || activePlayer >= game::kReplayMaxPlayers)
            {
                activePlayer = 0;
            }

            // Resolve canonical fighter name for active port via zero-alloc fighterNameForPlayer().
            const char* fighterName = fighterNameForPlayer(activePlayer);

            // 1. Peripheral-first overhead locator ring + Brawl-official YOU emblem + subtle 2P portrait bracket.
            drawOverheadPointer(core, activePlayer, refs, fighterCount);
            if (core.phase == game::kReplayWatching || isLive)
            {
                drawPortraitBracket(activePlayer, fighterCount, wide);
            }

            // 2. TOP-LEFT: 100% FRAMELESS outlined/shadowed status (ZERO wash per locked v3.1!).
            const float tlX = ui::layout::kSafeMarginX;
            const float tlCapY = ui::layout::kSafeMarginY + 1.0f;
            const float scLead = scaleForCap(kTypeMeta);
            const float scName = scaleForCap(kTypeBody);
            char portBuf[32];
            snprintf(portBuf, sizeof(portBuf), "P%d %s", activePlayer + 1, fighterName);

            float curX = tlX;
            if (isLive)
            {
                curX = outlinedText(curX, textYForCap(tlCapY + 1.0f, scLead), "LIVE", kColLiveRed, kColOutline, scLead,
                                    xs);
                curX += 6.0f * xs;
                curX = outlinedText(curX, textYForCap(tlCapY, scName), portBuf, kColTextBright, kColOutline, scName, xs);
                char tryBuf[16];
                snprintf(tryBuf, sizeof(tryBuf), "Try %u", static_cast<unsigned>(core.tryCount > 0u ? core.tryCount : 1u));
                outlinedText(curX + 7.0f * xs, textYForCap(tlCapY + 1.0f, scLead), tryBuf, kColTextGold, kColOutline,
                             scLead, xs);
            }
            else if (core.phase == game::kReplayPrerollCountdown || core.phase == game::kReplayPrerollBurst)
            {
                char preBuf[24];
                u32 rem = core.prerollCountdown;
                snprintf(preBuf, sizeof(preBuf), "PRE-ROLL %u.%us", static_cast<unsigned>(rem / 60u),
                         static_cast<unsigned>(((rem % 60u) * 10u) / 60u));
                outlinedText(curX, textYForCap(tlCapY, scLead), preBuf, kColSeekCyan, kColOutline, scLead, xs);
            }
            else
            {
                curX = outlinedText(curX, textYForCap(tlCapY + 1.0f, scLead), "TAKE OVER", kColSoloGold, kColOutline,
                                    scLead, xs);
                curX += 6.0f * xs;
                curX = outlinedText(curX, textYForCap(tlCapY, scName), portBuf, kColTextBright, kColOutline, scName, xs);
                u8 effMult = core.watchPaused != 0u ? 1u : (core.ffHoldActive != 0u ? 4u : core.fastForwardMult);
                if (core.watchPaused != 0u)
                {
                    outlinedText(curX + 7.0f * xs, textYForCap(tlCapY + 1.0f, scLead), "PAUSED", kColSoloGold,
                                 kColOutline, scLead, xs);
                }
                else if (effMult > 1u)
                {
                    char spd[8];
                    snprintf(spd, sizeof(spd), "%ux", static_cast<unsigned>(effMult));
                    outlinedText(curX + 7.0f * xs, textYForCap(tlCapY + 1.0f, scLead), spd, kColSoloGold, kColOutline,
                                 scLead, xs);
                }
            }

            // Top-right transient notice toast (frameless outlined gold, fades over last 20f).
            const char* note = core.modal.noticeTimer > 0u ? noticeLabel(core.modal.noticeKind) : NULL;
            if (note != NULL)
            {
                float a = core.modal.noticeTimer >= 20u ? 1.0f : (static_cast<float>(core.modal.noticeTimer) / 20.0f);
                float nw = gfx::textWidth(note, scLead);
                outlinedText(608.0f - nw, textYForCap(tlCapY + 1.0f, scLead), note, scaleAlpha(kColSoloGold, a),
                             scaleAlpha(kColOutline, a), scLead, xs);
            }

            // 3. BOTTOM-ONLY 3-SEGMENT FEATHERED DARK WASH (0% -> 74% -> 74% -> 0%, inside 5% CRT safe y <= 456).
            float stripW = isLive ? (wide ? 310.0f : 340.0f) : (wide ? 548.0f : 560.0f);
            float stripX = 320.0f - stripW * 0.5f;
            float stripH = isLive ? 30.0f : 44.0f;
            float stripTop = 456.0f - stripH;
            drawFeatheredWash(stripX, stripTop, stripW, stripH, kColWash);

            if (!isLive)
            {
                // Upper row: tabular fixed-cell timestamp + 3px hairline seekbar + P1/P2/Gold/Cyan ticks + playhead dot.
                const float ty = stripTop + 12.0f;
                const float scTime = scaleForCap(kTypeMicro);
                u32 curF = core.watchFrame;
                u32 span = core.totalFrames;
                if (span < curF + 180u) span = curF + 180u;
                if (span < 600u) span = 600u;

                char timeBuf[16];
                formatFrameTime(curF, timeBuf, sizeof(timeBuf));
                float tw = gfx::textTabularWidth(timeBuf, scTime);
                float barW = stripW * 0.66f;
                float barX = 320.0f - barW * 0.5f + tw * 0.45f;
                float timeY = textYForCap(ty - 4.0f, scTime);
                gfx::textTabular(barX - 8.0f * xs - tw + xs, timeY + 1.0f, timeBuf, kColShadow, scTime);
                gfx::textTabular(barX - 8.0f * xs - tw, timeY, timeBuf, kColTextBright, scTime);

                // 3px hairline track + Solo-Gold elapsed fill
                gfx::fillRect(barX, ty - 1.5f, barW, 3.0f, kColSeekTrack);
                float frac = static_cast<float>(curF) / static_cast<float>(span);
                if (frac < 0.0f) frac = 0.0f;
                if (frac > 1.0f) frac = 1.0f;
                float px = barX + barW * frac;
                if (px > barX)
                {
                    gfx::fillRect(barX, ty - 1.5f, px - barX, 3.0f, kColSoloGold);
                }

                // Event ticks: P1 crimson / P2 blue stock losses + Solo-Gold bookmarks
                for (int m = 0; m < static_cast<int>(core.markers.count); m++)
                {
                    const game::ReplayMarker& mk = core.markers.items[m];
                    if ((mk.kind != game::kReplayMarkStock && mk.kind != game::kReplayMarkBookmark) || mk.frame > span)
                    {
                        continue;
                    }
                    float mx = snapPx(barX + barW * (static_cast<float>(mk.frame) / static_cast<float>(span)));
                    gfx::Rgba mc = (mk.kind == game::kReplayMarkBookmark)
                                       ? kColSoloGold
                                       : (mk.playerNo == 0u ? kColP1Red : kColP2Blue);
                    gfx::fillRect(mx - xs, ty - 4.5f, 2.2f * xs, 9.0f, mc);
                }
                if (core.pendingSeekTimer > 0u && core.pendingSeekFrame <= span)
                {
                    float sx = snapPx(barX + barW * (static_cast<float>(core.pendingSeekFrame) / static_cast<float>(span)));
                    gfx::fillRect(sx - 1.5f * xs, ty - 6.0f, 3.0f * xs, 12.0f, kColSeekCyan);
                }
                // Crisp white playhead dot with dark rim
                gfx::fillEllipse(px, ty, 4.4f * xs, 4.4f, kColOutline);
                gfx::fillEllipse(px, ty, 3.2f * xs, 3.2f, 0xFFFFFFFFu);

                // Lower row: native glossy GCC badges (compact 5-item set on 4:3, full 7-item set on 16:9).
                char takeLbl[16];
                snprintf(takeLbl, sizeof(takeLbl), "Take P%d", activePlayer + 1);
                const char* pauseLbl = core.watchPaused != 0u ? "Play" : "Pause";
                FooterBadgeItem items[7];
                int nItems = 0;
                items[nItems].glyph = "A"; items[nItems].label = takeLbl; items[nItems].theme = kBtnA;
                items[nItems].flags = kBadgeRound | kBadgeTightGap | kBadgeDense; items[nItems].labelCol = kColTextBright; nItems++;
                items[nItems].glyph = "D-U/D"; items[nItems].label = "Port"; items[nItems].theme = kBtnLight;
                items[nItems].flags = kBadgeTightGap | kBadgeDense; items[nItems].labelCol = kColTextBright; nItems++;
                items[nItems].glyph = "X/Y"; items[nItems].label = "Stock"; items[nItems].theme = kBtnLight;
                items[nItems].flags = kBadgeTightGap | kBadgeDense; items[nItems].labelCol = kColTextBright; nItems++;
                items[nItems].glyph = "Z"; items[nItems].label = pauseLbl; items[nItems].theme = kBtnZ;
                items[nItems].flags = kBadgeTightGap | kBadgeDense; items[nItems].labelCol = kColTextBright; nItems++;
                if (wide)
                {
                    items[nItems].glyph = "R"; items[nItems].label = "4x"; items[nItems].theme = kBtnLight;
                    items[nItems].flags = kBadgeTightGap | kBadgeDense; items[nItems].labelCol = kColTextBright; nItems++;
                }
                items[nItems].glyph = "B"; items[nItems].label = "Hide"; items[nItems].theme = kBtnB;
                items[nItems].flags = kBadgeRound | kBadgeTightGap | kBadgeDense; items[nItems].labelCol = kColTextBright; nItems++;
                if (wide)
                {
                    items[nItems].glyph = "START"; items[nItems].label = "Menu"; items[nItems].theme = kBtnLight;
                    items[nItems].flags = kBadgeTightGap | kBadgeDense; items[nItems].labelCol = kColTextBright; nItems++;
                }
                float startX = wide ? 86.0f : 72.0f;
                drawFooterBadges(startX, stripTop + 31.5f, 14.0f, items, nItems);
            }
            else
            {
                // Live Takeover compact bottom strip: [START] Retry   [START] Hold: Back to Replay + 3px Gold progress bar.
                FooterBadgeItem liveItems[2] = {
                    {"START", "Retry", kBtnLight, kBadgeTightGap | kBadgeDense, kColTextBright},
                    {"START", "Hold: Back to Replay", kBtnLight, kBadgeTightGap | kBadgeDense, kColTextBright}
                };
                float startX = wide ? 212.0f : 186.0f;
                drawFooterBadges(startX, stripTop + 13.0f, 14.0f, liveItems, 2);
                if (core.holdStartTicks > 0u)
                {
                    float prog = static_cast<float>(core.holdStartTicks) / static_cast<float>(game::kReplayHoldStartFrames);
                    if (prog > 1.0f) prog = 1.0f;
                    float barX = wide ? 286.0f : 276.0f;
                    float barW = wide ? 140.0f : 172.0f;
                    float barY = stripTop + 23.0f;
                    gfx::fillRect(barX, barY, barW, 4.0f, 0x05080DD8u);
                    gfx::fillRect(barX, barY + 0.5f, barW * prog, 3.0f, kColSoloGold);
                }
            }
        }

        void drawPauseModal(const game::ReplayTakeoverCore& core)
        {
            static const ModalFrame kFrame = {
                128.0f, 512.0f, 54.0f, 426.0f, 90.0f, 344.0f, 384.0f, 372.0f, kLabModalBackdropHeavy
            };
            drawModalFrame(kFrame, "Replay Takeover", 0.0f, 1.0f);

            const float rowLeft = 144.0f;
            const float rowRight = 496.0f;
            const float pillLeft = 374.0f;
            const float pillRight = 496.0f;
            const float rowTop = 100.0f;
            const float rowH = 20.0f;
            const float rowPitch = 23.8f;
            const float scRow = scaleForCap(kTypeBody);
            const float scVal = scaleForCap(kTypeMeta);

            game::FighterRef refs[game::kMaxFighters];
            int fighterCount = game::listFighters(refs, game::kMaxFighters);

            for (int i = 0; i < game::kReplayModalRowCount; i++)
            {
                float y = rowTop + static_cast<float>(i) * rowPitch;
                bool sel = (static_cast<int>(core.modal.cursor) == i);
                bool en = game::replayModalRowEnabled(core, i, fighterCount);
                drawSlantBar(rowLeft, rowRight, y, rowH, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
                if (sel)
                {
                    drawGoldBar(rowLeft, rowRight, y, rowH, 7.0f, false, pillLeft - 4.0f);
                }

                const char* label = "";
                const char* val = NULL;
                char valBuf[24];
                bool valActive = false;
                if (i == game::kReplayRowTakeoverP1)
                {
                    label = rhStr((core.phase == game::kReplayActive && core.targetPlayer == 0u) ? 29u : 28u);
                }
                else if (i == game::kReplayRowTakeoverP2)
                {
                    label = rhStr((core.phase == game::kReplayActive && core.targetPlayer == 1u) ? 31u : 30u);
                }
                else if (i == game::kReplayRowOpponent)
                {
                    label = rhStr(32u);
                    val = oppModeLabel(core.opponentMode);
                    valActive = (core.opponentMode != game::kReplayOppStand);
                }
                else if (i == game::kReplayRowPreroll)
                {
                    label = rhStr(33u);
                    if (core.keyframes.prerollFrames == 0u) val = "Off";
                    else
                    {
                        snprintf(valBuf, sizeof(valBuf), "%uf", static_cast<unsigned>(core.keyframes.prerollFrames));
                        val = valBuf;
                        valActive = true;
                    }
                }
                else if (i == game::kReplayRowTryEnds)
                {
                    label = rhStr(34u);
                    val = tryEndLabel(core.tryEndMode);
                    valActive = (core.tryEndMode != game::kReplayTryManual);
                }
                else if (i == game::kReplayRowSpeed)
                {
                    label = rhStr(35u);
                    snprintf(valBuf, sizeof(valBuf), "%ux", static_cast<unsigned>(core.fastForwardMult));
                    val = valBuf;
                    valActive = (core.fastForwardMult > 1u);
                }
                else if (i == game::kReplayRowBookmark)
                {
                    label = rhStr(36u);
                    if (core.markers.bookmarkCount > 0u)
                    {
                        snprintf(valBuf, sizeof(valBuf), "%u saved", static_cast<unsigned>(core.markers.bookmarkCount));
                        val = valBuf;
                        valActive = true;
                    }
                }
                else if (i == game::kReplayRowReturnWatch)
                {
                    label = rhStr(37u);
                }
                else if (i == game::kReplayRowExportMoment)
                {
                    label = rhStr(38u);
                }
                else if (i == game::kReplayRowVanillaPause)
                {
                    label = rhStr(39u);
                }

                gfx::Rgba lCol = !en ? kTextDisabled : (sel ? kLabBtnDarkText : kText);
                drawFitText(cx(rowLeft + 24.0f), textYForCap(y + 4.5f, scRow), label, lCol, scRow, w(200.0f), false);

                if (val != NULL)
                {
                    drawValuePill(pillLeft, pillRight, y, rowH, valActive, en, sel);
                    gfx::Rgba vCol = !en ? kTextDisabled : (valActive ? kText : (sel ? kLabBtnDarkText : kText));
                    drawFitText(cx((pillLeft + pillRight) * 0.5f), textYForCap(y + 5.0f, scVal), val, vCol, scVal,
                                w(100.0f), true);
                }
            }

            const char* desc = core.modal.cursor < game::kReplayModalRowCount
                                   ? rhStr(static_cast<u8>(18u + core.modal.cursor))
                                   : "";
            if (desc[0] != '\0')
            {
                drawFitText(cx(320.0f), textYForCap(358.0f, scVal), desc, kLabDescText, scVal, w(356.0f), true);
            }

            static const FooterBadgeItem kFooter[3] = {
                {"A", "Select", kBtnA, kBadgeRound | kBadgeTightGap, kText},
                {"D-Pad", "Adjust", kBtnLight, kBadgeTightGap, kText},
                {"B", "Resume", kBtnB, kBadgeRound | kBadgeTightGap, kText}
            };
            drawFooterBadges(cx(148.0f), 403.0f, 16.0f, kFooter, 3);
        }
    }

    bool replayHudWantsDraw(const game::MatchState& match)
    {
        if (!game::replaySession() || !match.running)
        {
            return false;
        }
        if (game::replayModalOpen())
        {
            return true;
        }
        return !match.paused;
    }

    void replayHudDraw(const game::MatchState& match)
    {
        if (!replayHudWantsDraw(match))
        {
            return;
        }
        const game::ReplayTakeoverCore& core = game::replayCoreState();
        if (core.modal.open != 0u)
        {
            drawPauseModal(core);
        }
        else
        {
            drawTimelineHud(core);
        }
    }
}
}
