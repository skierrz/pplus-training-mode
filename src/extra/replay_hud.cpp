#include "extra/replay_hud.h"

#include <cstdio>

#include "main/game/fighters.h"
#include "main/game/replay_takeover.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/ui/style.h"

namespace tm {
namespace extra {
    using namespace ui::style;

    namespace {
        enum {
            kColRailFuture = 0x38485CE4u, // High-contrast unfilled future track
            kColRailBorder = 0x05080DF4u,
            kColWatchFill = 0x2DB3A1FFu,
            kColPrerollFill = 0x38D0FFFFu,
            kColLiveFill = 0xF7CE38FFu,
            kColMarkStock = 0xEF4444FFu,
            kColMarkHeavy = 0xF59E0BFFu,
            kColMarkBook = 0xF7CE38FFu,
            kColMarkTake = 0xFFE478FFu,
            kColKfNotch = 0x9BB2C8E8u,
            kColStateScrim = 0x0D131C88u,
            kColChipScrim = 0x0D131C96u,
            kColShadow = 0x05080DE8u,
            kColP1Accent = 0xF0564CFFu,
            kColP2Accent = 0x3B8BFFFFu,
            kColSpeedChip = 0xF59E0BFFu,
            kColTextBright = 0xF8FCFFFFu,
            kColTextMuted = 0xB8C7D6FFu,
            kColTextGold = 0xFFE98AFFu,
            kColTextCyan = 0x9EF0E4FFu
        };

        void shadowText(float x, float y, const char* s, gfx::Rgba col, float scale)
        {
            float xs = gfx::xScale();
            gfx::text(x + xs, y + 1.0f, s, kColShadow, scale);
            gfx::text(x, y, s, col, scale);
        }

        const char* oppModeLabel(u8 mode)
        {
            if (mode == game::kReplayOppReplaySlice) return "Replay Slice";
            if (mode == game::kReplayOppLabCpu) return "Lab CPU";
            if (mode == game::kReplayOppGameAi) return "Game AI";
            return "Stand";
        }

        const char* oppModeShort(u8 mode)
        {
            if (mode == game::kReplayOppReplaySlice) return "SLICE";
            if (mode == game::kReplayOppLabCpu) return "LAB CPU";
            if (mode == game::kReplayOppGameAi) return "GAME AI";
            return "STAND";
        }

        const char* noticeLabel(u8 kind)
        {
            if (kind == game::kReplayNoticeBookmarked) return "Bookmarked";
            if (kind == game::kReplayNoticeExported) return "Exported .tmr";
            if (kind == game::kReplayNoticeExportFail) return "Export failed";
            if (kind == game::kReplayNoticeReturned) return "Returned to Watch";
            if (kind == game::kReplayNoticeTakeover) return "Takeover Active";
            if (kind == game::kReplayNoticeNoKeyframe) return "No watch keyframe yet";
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

        void drawTimelineHud(const game::ReplayTakeoverCore& core)
        {
            // Whisper-quiet peripheral top strip inside 5% CRT safe zone (zero card box).
            // Row 1 (y=24) flanks left/right of Brawl's center VS timer (x=248..392, y=32..68);
            // Row 2 (y=74) places the 7px seekbar rail cleanly below the timer with 0px overlap.
            const float x0 = cx(46.0f);
            const float x1 = cx(594.0f);
            const float rowTop = 24.0f;
            const float trackY = 74.0f;
            const float trackH = 7.0f;
            const float scMeta = scaleForCap(kTypeMicro);
            const float xs = gfx::xScale();

            // 1. State tag (left) -- 3px semantic left bar + bare smoked text backing.
            char stateBuf[32];
            gfx::Rgba accent = kColWatchFill;
            gfx::Rgba stateCol = kColTextBright;
            if (core.phase == game::kReplayActive)
            {
                snprintf(stateBuf, sizeof(stateBuf), "TAKEOVER P%u", static_cast<unsigned>(core.targetPlayer + 1u));
                accent = kColLiveFill;
                stateCol = kColTextGold;
            }
            else if (core.phase == game::kReplayPrerollCountdown || core.phase == game::kReplayPrerollBurst)
            {
                u32 rem = core.prerollCountdown;
                snprintf(stateBuf, sizeof(stateBuf), "PRE-ROLL %u.%us", static_cast<unsigned>(rem / 60u),
                         static_cast<unsigned>(((rem % 60u) * 10u) / 60u));
                accent = kColPrerollFill;
                stateCol = kColTextCyan;
            }
            else
            {
                if (core.sourceKind == game::kReplaySrcExternalBridge)
                {
                    snprintf(stateBuf, sizeof(stateBuf), "REPLAY  BO");
                }
                else
                {
                    snprintf(stateBuf, sizeof(stateBuf), "REPLAY");
                }
            }
            float stW = gfx::textWidth(stateBuf, scMeta) + 14.0f * xs;
            gfx::fillRect(x0, rowTop, stW, 15.0f, kColStateScrim);
            gfx::fillRect(x0, rowTop, 3.0f * xs, 15.0f, accent);
            shadowText(x0 + 7.0f * xs, textYForCap(rowTop + 3.5f, scMeta), stateBuf, stateCol, scMeta);

            float curX = x0 + stW + 6.0f * xs;
            // Opponent cue while active, or speed chip while watching > 1x.
            if (core.phase == game::kReplayActive)
            {
                const char* opp = oppModeShort(core.opponentMode);
                float ow = gfx::textWidth(opp, scMeta) + 12.0f * xs;
                gfx::fillRect(curX, rowTop, ow, 15.0f, kColChipScrim);
                gfx::fillRect(curX, rowTop + 13.0f, ow, 2.0f,
                              core.opponentMode == game::kReplayOppReplaySlice ? kColPrerollFill : kColWatchFill);
                shadowText(curX + 6.0f * xs, textYForCap(rowTop + 3.5f, scMeta), opp, kColTextCyan, scMeta);
                curX += ow + 6.0f * xs;
            }
            else if (core.fastForwardMult > 1u)
            {
                char spd[8];
                snprintf(spd, sizeof(spd), "%ux", static_cast<unsigned>(core.fastForwardMult));
                float sw = gfx::textWidth(spd, scMeta) + 10.0f * xs;
                gfx::fillRect(curX, rowTop, sw, 15.0f, kColSpeedChip);
                gfx::text(curX + 5.0f * xs, textYForCap(rowTop + 3.5f, scMeta), spd, 0x05080DFFu, scMeta);
                curX += sw + 6.0f * xs;
            }

            // Transient toast or quiet discoverability cue on the right.
            const char* rightNote = core.modal.noticeTimer > 0u ? noticeLabel(core.modal.noticeKind) : NULL;
            gfx::Rgba rightCol = kColTextGold;
            char hintBuf[40];
            if (rightNote == NULL)
            {
                if (core.phase == game::kReplayActive)
                {
                    snprintf(hintBuf, sizeof(hintBuf), "D-Left: Retry   START: Menu");
                    rightNote = hintBuf;
                    rightCol = kColTextMuted;
                }
                else if (core.watchTicks < 240u)
                {
                    snprintf(hintBuf, sizeof(hintBuf), "D-Up: Mark   START: Takeover");
                    rightNote = hintBuf;
                    rightCol = kColTextMuted;
                }
            }
            if (rightNote != NULL)
            {
                float rw = gfx::textWidth(rightNote, scMeta);
                shadowText(x1 - rw, textYForCap(rowTop + 3.5f, scMeta), rightNote, rightCol, scMeta);
            }

            // 2. Timestamp + Razor-sharp 90-degree seekbar rail.
            u32 curF = (core.phase == game::kReplayActive && core.takeoverFrame > 0u) ? core.takeoverFrame
                                                                                      : core.watchFrame;
            u32 span = core.totalFrames;
            if (span < curF + 180u)
            {
                span = curF + 180u;
            }
            if (span < 600u)
            {
                span = 600u;
            }
            char timeBuf[20];
            formatFrameTime(curF, timeBuf, sizeof(timeBuf));
            float tw = gfx::textWidth(timeBuf, scMeta);
            shadowText(x0, textYForCap(trackY - 1.0f, scMeta), timeBuf, kColTextBright, scMeta);

            float railX = x0 + tw + 8.0f * xs;
            float railW = x1 - railX;
            if (railW < 60.0f)
            {
                return;
            }
            // Outer 1px obsidian frame + distinct unfilled future track.
            gfx::fillRect(railX - xs, trackY - 1.0f, railW + 2.0f * xs, trackH + 2.0f, kColRailBorder);
            gfx::fillRect(railX, trackY, railW, trackH, kColRailFuture);

            float frac = static_cast<float>(curF) / static_cast<float>(span);
            if (frac < 0.0f) frac = 0.0f;
            if (frac > 1.0f) frac = 1.0f;
            float fillW = snapPx(railW * frac);
            gfx::Rgba fillCol = (core.phase == game::kReplayActive)
                                    ? kColLiveFill
                                    : (core.phase == game::kReplayPrerollCountdown ? kColPrerollFill : kColWatchFill);
            if (fillW > 0.0f)
            {
                gfx::fillRect(railX, trackY, fillW, trackH, fillCol);
            }

            // Rolling keyframe notches along the bottom edge of the rail.
            for (int k = 0; k < game::kReplayKeyframeCount; k++)
            {
                const game::ReplayKeyframeEntry& kf = core.keyframes.entries[k];
                if (kf.valid == 0u || kf.frame > span)
                {
                    continue;
                }
                float kx = snapPx(railX + railW * (static_cast<float>(kf.frame) / static_cast<float>(span)));
                gfx::fillRect(kx, trackY + trackH - 3.0f, 2.0f * xs, 3.0f, kColKfNotch);
            }

            // Event markers (Crimson stock, Amber heavy hit, Gold bookmark, Bright takeover).
            for (int m = 0; m < static_cast<int>(core.markers.count); m++)
            {
                const game::ReplayMarker& mk = core.markers.items[m];
                if (mk.kind == game::kReplayMarkNone || mk.frame > span)
                {
                    continue;
                }
                float mx = snapPx(railX + railW * (static_cast<float>(mk.frame) / static_cast<float>(span)));
                if (mk.kind == game::kReplayMarkBookmark || mk.kind == game::kReplayMarkTakeover)
                {
                    gfx::Rgba mc = (mk.kind == game::kReplayMarkBookmark) ? kColMarkBook : kColMarkTake;
                    gfx::fillRect(mx - xs, trackY - 3.0f, 4.0f * xs, trackH + 6.0f, kColRailBorder);
                    gfx::fillRect(mx, trackY - 2.0f, 2.0f * xs, trackH + 4.0f, mc);
                }
                else
                {
                    gfx::Rgba mc = (mk.kind == game::kReplayMarkStock) ? kColMarkStock : kColMarkHeavy;
                    gfx::fillRect(mx, trackY, 2.0f * xs, trackH, mc);
                }
            }

            // Crisp playhead needle.
            float hx = snapPx(railX + fillW);
            gfx::fillRect(hx - 2.0f * xs, trackY - 3.0f, 5.0f * xs, trackH + 6.0f, kColRailBorder);
            gfx::fillRect(hx - xs, trackY - 2.0f, 3.0f * xs, trackH + 4.0f, kColTextBright);
        }

        const char* modalRowDesc(int row)
        {
            static const char* const kDescs[game::kReplayModalRowCount] = {
                "Take live control of Player 1 from this moment.",
                "Take live control of Player 2 from this moment.",
                "Replay Slice plays the real opponent inputs, then hands off to Lab CPU.",
                "Rewind and play a brief visual lead-in before handing you control.",
                "Adjust passive replay playback speed while watching.",
                "Drop a gold bookmark on the timeline at the current frame.",
                "Leave live Takeover and resume watching the replay.",
                "Save this moment (positions + opponent slice) as a .tmr recording.",
                "Open Brawl's native pause screen to adjust camera or exit replay."
            };
            return (row >= 0 && row < game::kReplayModalRowCount) ? kDescs[row] : "";
        }

        void drawPauseModal(const game::ReplayTakeoverCore& core)
        {
            static const ModalFrame kFrame = {
                128.0f, 512.0f, 58.0f, 422.0f, 94.0f, 342.0f, 382.0f, 372.0f, kLabModalBackdropHeavy
            };
            drawModalFrame(kFrame, "Replay Takeover", 0.0f, 1.0f);

            const float rowLeft = 144.0f;
            const float rowRight = 496.0f;
            const float pillLeft = 374.0f;
            const float pillRight = 496.0f;
            const float rowTop = 104.0f;
            const float rowH = 22.0f;
            const float rowPitch = 26.0f;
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
                    drawGoldBar(rowLeft, rowRight, y, rowH, 7.5f, false, pillLeft - 4.0f);
                }

                const char* label = "";
                const char* val = NULL;
                char valBuf[24];
                bool valActive = false;
                if (i == game::kReplayRowTakeoverP1)
                {
                    label = (core.phase == game::kReplayActive && core.targetPlayer == 0u) ? "Resume P1 Takeover"
                                                                                           : "Take Over P1";
                }
                else if (i == game::kReplayRowTakeoverP2)
                {
                    label = (core.phase == game::kReplayActive && core.targetPlayer == 1u) ? "Resume P2 Takeover"
                                                                                           : "Take Over P2";
                }
                else if (i == game::kReplayRowOpponent)
                {
                    label = "Opponent";
                    val = oppModeLabel(core.opponentMode);
                    valActive = (core.opponentMode != game::kReplayOppStand);
                }
                else if (i == game::kReplayRowPreroll)
                {
                    label = "Pre-Roll";
                    if (core.keyframes.prerollFrames == 0u) val = "Off";
                    else
                    {
                        snprintf(valBuf, sizeof(valBuf), "%uf", static_cast<unsigned>(core.keyframes.prerollFrames));
                        val = valBuf;
                        valActive = true;
                    }
                }
                else if (i == game::kReplayRowSpeed)
                {
                    label = "Playback Speed";
                    snprintf(valBuf, sizeof(valBuf), "%ux", static_cast<unsigned>(core.fastForwardMult));
                    val = valBuf;
                    valActive = (core.fastForwardMult > 1u);
                }
                else if (i == game::kReplayRowBookmark)
                {
                    label = "Bookmark Frame";
                    if (core.markers.bookmarkCount > 0u)
                    {
                        snprintf(valBuf, sizeof(valBuf), "%u saved", static_cast<unsigned>(core.markers.bookmarkCount));
                        val = valBuf;
                        valActive = true;
                    }
                }
                else if (i == game::kReplayRowReturnWatch)
                {
                    label = "Return to Watch";
                }
                else if (i == game::kReplayRowExportMoment)
                {
                    label = "Export Moment (.tmr)";
                }
                else if (i == game::kReplayRowVanillaPause)
                {
                    label = "Brawl Pause / Exit Replay";
                }

                gfx::Rgba lCol = !en ? kTextDisabled : (sel ? kLabBtnDarkText : kText);
                drawFitText(cx(rowLeft + 24.0f), textYForCap(y + 5.5f, scRow), label, lCol, scRow, w(200.0f), false);

                if (val != NULL)
                {
                    drawValuePill(pillLeft, pillRight, y, rowH, valActive, en, sel);
                    gfx::Rgba vCol = !en ? kTextDisabled : (valActive ? kText : (sel ? kLabBtnDarkText : kText));
                    drawFitText(cx((pillLeft + pillRight) * 0.5f), textYForCap(y + 6.0f, scVal), val, vCol, scVal,
                                w(100.0f), true);
                }
            }

            // Highlighted row description inside the smoked description strip (y 342..382).
            const char* desc = modalRowDesc(static_cast<int>(core.modal.cursor));
            if (desc[0] != '\0')
            {
                drawFitText(cx(320.0f), textYForCap(356.0f, scVal), desc, kLabDescText, scVal, w(356.0f), true);
            }

            static const FooterBadgeItem kFooter[3] = {
                {"A", "Select", kBtnA, kBadgeRound | kBadgeTightGap, kText},
                {"D-Pad", "Adjust", kBtnLight, kBadgeTightGap, kText},
                {"B", "Resume", kBtnB, kBadgeRound | kBadgeTightGap, kText}
            };
            drawFooterBadges(cx(148.0f), 401.0f, 16.0f, kFooter, 3);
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
