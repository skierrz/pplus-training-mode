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
#include "extra/replay_menu.h"
#include "main/display/input_display.h"
#include "main/game/fighters.h"
#include "main/game/pad_inmatch.h"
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
            kColWash = 0x000000CCu,          // 80% feathered dark wash center (bright-stage safe)
            kColWashWhisper = 0x000000BDu,   // 74% feathered whisper center
            kColSeekTrack = 0xFFFFFF58u,     // 35% hairline future track (bright-stage safe)
            kColSoloGold = 0xF7CE38FFu,
            kColLocatorGold = 0xFFE038FFu,
            kColLiveTop = 0xD8242EFFu,       // Brawl slanted crimson plate top (>= 6:1 w/ pure white ink)
            kColLiveBot = 0xA61622FFu,       // Brawl slanted crimson plate bottom
            kColP1Red = 0xFF5A64FFu,
            kColP2Blue = 0x4CA4FFFFu,
            kColP3Yellow = 0xFFD840FFu,
            kColP4Green = 0x44DC74FFu,
            kColSeekCyan = 0x4CEEFFFFu,
            kColShadow = 0x05080DF2u,
            kColOutline = 0x05080DFFu,
            kColTextBright = 0xF8FCFFFFu,
            kColTextGold = 0xFFE478FFu
        };

#ifndef TM_MODULE_EXTRA
        // Packed NUL-separated string table scraped by scripts/gen_menu_descriptions.py.
        static const char kReplayHudStr[] =
            // 0..11: transient notices (ReplayNoticeKind 1..12)
            "Bookmarked\0Moment saved\0Export failed\0Returned to Watch\0Takeover Active\0"
            "No watch keyframe yet\0Retry\0Jumped -1s\0Paused\0Playing\0"
            "Positions reset\0Co-op joined\0"
            // 12..13: hidden HUD whisper (standard / Sideways Wiimote)
            "Replay HUD hidden - press B to show\0"
            "Replay HUD hidden - press 1 to show";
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

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        float outlinedText(float x, float y, const char* s, gfx::Rgba col, gfx::Rgba outCol, float scale, float xs)
        {
            if (s == NULL || *s == '\0')
            {
                return x;
            }
            return gfx::textOutlined(x, y, s, col, outCol, scale, scale, 1.25f * xs, 1.25f);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        const char* noticeLabel(u8 kind)
        {
            if (kind >= 1u && kind <= 12u)
            {
                return rhStr(static_cast<u8>(kind - 1u));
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

        void drawRing24(float cxPos, float cyPos, float radius, float thick, float xs, gfx::Rgba col)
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
                gfx::vertex(cxPos + ux * outRx, cyPos - uy * outRy, col);
                gfx::vertex(cxPos + ux * inRx, cyPos - uy * inRy, col);
            }
#else
            (void)cxPos;
            (void)cyPos;
            (void)outRx;
            (void)outRy;
            (void)inRx;
            (void)inRy;
            (void)col;
#endif
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        // Shared Brawl-official slanted gradient plate with obsidian border + drop shadow.
        void drawSlantedPlate(float left, float top, float bw, float bh, float slant, float xs,
                              gfx::Rgba topCol, gfx::Rgba botCol, float alpha)
        {
            float sx = 1.5f * xs;
            float ex = 1.4f * xs;
            float r = left + bw;
            float b = top + bh;
            gfx::Rgba shCol = scaleAlpha(0x04060AEBu, alpha);
            gfx::Rgba edgeCol = scaleAlpha(0x07090FFFu, alpha);
            drawSlantGradV(left + slant + sx, left + sx, r + sx, r - slant + sx, top + 2.0f, b + 2.0f, shCol, shCol);
            drawSlantGradV(left + slant - ex, left - ex, r + ex, r - slant + ex, top - 1.4f, b + 1.4f, edgeCol,
                           edgeCol);
            drawSlantGradV(left + slant, left, r, r - slant, top, b, topCol, botCol);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        // Port palette table: [0..3] = P1 Red, P2 Blue, P3 Gold (also Solo YOU), P4 Green.
        // Columns: {topCol, botCol, chevCol, inkCol}.
        static const u32 kEmblemPal[4][4] = {
            {0xF24444FFu, 0xB4161EFFu, 0xE52828FFu, 0xFFFFFFFFu}, // P1 Red
            {0x468CFFFFu, 0x1C4EB8FFu, 0x2E74F0FFu, 0xFFFFFFFFu}, // P2 Blue
            {0xFFF5B0FFu, 0xC88A0AFFu, kColSoloGold, 0x090C12FFu}, // P3 Gold / Solo YOU
            {0x36C85CFFu, 0x168034FFu, 0x26AE4AFFu, 0xFFFFFFFFu}  // P4 Green
        };

        // Brawl-official slanted emblem plate ("YOU" in Solo-Gold for 1P; Smash port colors for Co-Op P1..P4).
        void drawBrawlYouEmblem(float cxPos, float bottomY, float alpha, float scale, float xs,
                                const char* label = "YOU", int portPalette = 2)
        {
            if (alpha <= 0.02f)
            {
                return;
            }
            int pi = (portPalette >= 0 && portPalette < 4) ? portPalette : 2;
            float bw = 42.0f * scale * xs;
            float bh = 16.0f * scale;
            float slant = 4.5f * scale * xs;
            float left = cxPos - bw * 0.5f;
            float top = bottomY - bh - 5.5f * scale;

            gfx::Rgba edgeCol = scaleAlpha(0x07090FFFu, alpha);
            gfx::Rgba topCol = scaleAlpha(kEmblemPal[pi][0], alpha);
            gfx::Rgba botCol = scaleAlpha(kEmblemPal[pi][1], alpha);
            gfx::Rgba chevCol = scaleAlpha(kEmblemPal[pi][2], alpha);
            gfx::Rgba inkCol = scaleAlpha(kEmblemPal[pi][3], alpha);

            drawSlantedPlate(left, top, bw, bh, slant, xs, topCol, botCol, alpha);
            float cw = 5.2f * scale * xs;
            gfx::fillTri(cxPos - cw - xs, bottomY - 5.2f * scale, cxPos + cw + xs, bottomY - 5.2f * scale, cxPos,
                         bottomY + 2.0f * scale, edgeCol);
            gfx::fillTri(cxPos - cw, bottomY - 4.4f * scale, cxPos + cw, bottomY - 4.4f * scale, cxPos,
                         bottomY + 0.8f * scale, chevCol);

            float cap = 10.2f * scale;
            float dScale = displayScaleForCap(cap);
            const char* txt = (label != NULL && label[0] != '\0') ? label : "YOU";
            float tw = gfx::displayTextWidth(txt, dScale);
            float tx = cxPos - tw * 0.5f;
            float ty = displayYForCap(top + (bh - cap) * 0.5f, dScale);
            gfx::displayText(tx, ty, txt, inkCol, inkCol, dScale, dScale, 0.0f, 0u);
        }

        // Projects an armed/active fighter and draws the 18f contracting locator ring + Brawl-official emblem
        // cleanly ABOVE Brawl's native P1-P4 / nametag marker (never overwriting native Brawl tags!).
        void drawOverheadPointer(const game::ReplayTakeoverCore& core, int activePlayer,
                                 const game::FighterRef* refs, int fighterCount, const char* label = "YOU",
                                 int portPalette = 4)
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
                int pi = (portPalette >= 0 && portPalette < 4) ? portPalette : 2;
                gfx::Rgba ringCol = (portPalette >= 0 && portPalette < 4) ? kEmblemPal[pi][2] : kColLocatorGold;
                if (core.lockRingTimer > 0u)
                {
                    float prog = 1.0f - static_cast<float>(core.lockRingTimer) / static_cast<float>(game::kReplayLockRingFrames);
                    float inv = 1.0f - prog;
                    float ease = 1.0f - inv * inv;
                    float radius = 64.0f - ease * 36.0f;
                    float alpha = 4.0f * prog * inv * 0.95f;
                    drawRing24(spCenter.m_x, spCenter.m_y, radius, 3.0f, xs, scaleAlpha(ringCol, alpha));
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
            float anchorY = spTop.m_y - 68.0f - popLift;
            if (anchorX >= 48.0f && anchorX <= 592.0f && anchorY >= 46.0f && anchorY <= 408.0f)
            {
                if (core.phase == game::kReplayWatching)
                {
                    int cyc = static_cast<int>(core.watchTicks % 60u);
                    float bob = (cyc < 30 ? (static_cast<float>(cyc) / 15.0f - 1.0f)
                                          : (1.0f - static_cast<float>(cyc - 30) / 15.0f)) * 1.6f;
                    drawBrawlYouEmblem(anchorX, anchorY + bob, 0.96f, 0.96f, xs, label, portPalette);
                }
                else if (core.phase == game::kReplayActive && core.youTagTimer > 0u)
                {
                    float a = core.youTagTimer >= 22u ? 1.0f : (static_cast<float>(core.youTagTimer) / 22.0f);
                    drawBrawlYouEmblem(anchorX, anchorY, a, 1.05f, xs, label, portPalette);
                }
            }
#else
            (void)core;
            (void)activePlayer;
            (void)refs;
            (void)fighterCount;
            (void)label;
            (void)portPalette;
#endif
        }

        // Exact width measurement matching drawFooterBadges() with kBadgeTightGap (full kTypeMeta
        // CRT-safe cap height) and tight paired pills (discrete [X] [Y] Stock with zero slash).
        float watchBadgeWidth(const FooterBadgeItem& it, float badgeH, float xs, bool pairedPrev, float itemPad)
        {
            float scale = scaleForCap(kTypeMeta);
            float gwPx = gfx::textWidth(it.glyph, scale);
            float lwPx = gfx::textWidth(it.label, scale);
            bool round = (it.flags & kBadgeRound) != 0;
            float bw = round ? (badgeH * xs) : (gwPx + 18.0f * xs);
            float minW = (round ? badgeH : (badgeH + 3.0f)) * xs;
            if (bw < minW) bw = minW;
            if (pairedPrev)
            {
                return bw + 2.5f * xs;
            }
            return bw + kFibTight * xs + lwPx + itemPad * xs;
        }

        static void pushBadge(FooterBadgeItem* items, int& n, const char* glyph, const char* label, u8 theme, u8 flags)
        {
            FooterBadgeItem& it = items[n++];
            it.glyph = glyph;
            it.label = label;
            it.theme = theme;
            it.flags = flags;
            it.labelCol = kColTextBright;
        }

        void drawWatchBadgeRow(float cy, const char* takeLbl, const char* pauseLbl, bool watchPaused, float xs,
                               bool wide, u8 ct)
        {
            const float badgeH = 16.0f;
            const u8 bf = kBadgeTightGap;
            const float itemPad = wide ? 9.0f : 7.5f;
            const char* rLbl = watchPaused ? "+1f" : "4x";
            const bool isWiimote = (ct == 2u);  // gfPadType::WIIMOTE
            const bool isNunchuk = (ct == 3u);  // gfPadType::NUNCHUK
            const bool isClassic = (ct == 1u);  // gfPadType::WII_CLASSIC
            const bool isWii = (ct != 0u);

            FooterBadgeItem items[8];
            int n = 0;
            int pairIdx = -1;
            pushBadge(items, n, isWiimote ? "2" : "A", takeLbl, kBtnA, static_cast<u8>(kBadgeRound | bf));
            pushBadge(items, n, "D-Pad", "Port", kBtnLight, bf);
            if (!isWiimote && !isNunchuk)
            {
                // Discrete [X] [Y] Stock pills on GCC & Classic (zero "X/Y" slash).
                pairIdx = n;
                pushBadge(items, n, "X", "", kBtnLight, bf);
                pushBadge(items, n, "Y", "Stock", kBtnLight, bf);
            }
            else if (isNunchuk)
            {
                pushBadge(items, n, "C", "Stock", kBtnLight, static_cast<u8>(kBadgeRound | bf));
            }
            if (!isWiimote)
            {
                pushBadge(items, n, isClassic ? "ZL/ZR" : "Z", pauseLbl, isClassic ? kBtnLight : kBtnZ, bf);
            }
            if (!isWiimote && !isNunchuk)
            {
                pushBadge(items, n, "R", rLbl, kBtnLight, bf);
                if (watchPaused) items[n - 1].labelCol = kColTextGold;
            }
            int hideIdx = n;
            pushBadge(items, n, isWiimote ? "1" : "B", "Hide", kBtnB, static_cast<u8>(kBadgeRound | bf));
            pushBadge(items, n, isWii ? "+" : "START", "Menu", kBtnLight,
                      static_cast<u8>((isWii ? kBadgeRound : 0u) | bf));

            float totalW = 0.0f;
            for (int i = 0; i < n; i++)
            {
                totalW += watchBadgeWidth(items[i], badgeH, xs, i == pairIdx, itemPad);
            }
            totalW -= itemPad * xs; // no trailing pad after final badge
            // Only drop [B] Hide dynamically if wide glyphs (e.g. Classic ZL/ZR in 4:3) exceed safe strip width.
            if (totalW > 552.0f && hideIdx == n - 2)
            {
                totalW -= watchBadgeWidth(items[hideIdx], badgeH, xs, false, itemPad);
                items[hideIdx] = items[n - 1];
                n--;
            }

            float curX = snapPx(320.0f - totalW * 0.5f);
            if (curX < 36.0f)
            {
                curX = 36.0f;
            }
            for (int i = 0; i < n; i++)
            {
                drawFooterBadges(curX, cy, badgeH, &items[i], 1);
                curX += watchBadgeWidth(items[i], badgeH, xs, i == pairIdx, itemPad);
            }
        }

        // Frameless top-right Live Takeover cue (zero scrim, full CRT-safe kTypeMeta badges):
        //   [D-Pad Left] Retry   [START/+] Menu  (or Reset in 4P local replays)
        void drawLiveTopRightCue(float tlCapY, float scLead, float xs, const char* retryLbl, u8 ct)
        {
            const float badgeH = 16.0f;
            const float scPill = scaleForCap(kTypeMeta);
            const bool isWii = (ct != 0u);
            const char* startGlyph = isWii ? "+" : "START";
            const u8 startFlags = static_cast<u8>((isWii ? kBadgeRound : 0u) | kBadgeTightGap);
            float startW = isWii ? (badgeH * xs) : (gfx::textWidth(startGlyph, scPill) + 18.0f * xs);
            float menuW = gfx::textWidth("Menu", scLead);
            float gap = kFibTight * xs;
            float airGap = 11.0f * xs;
            float pillCy = tlCapY + 5.5f;
            float txtY = textYForCap(tlCapY + 1.0f, scLead);
            FooterBadgeItem stItem = {startGlyph, "", kBtnLight, startFlags, kColTextBright};
            const char* retryGlyph = (ct == 2u) ? "- + D-Pad Left" : "D-Pad Left";
            float dLeftW = retryLbl != NULL ? (gfx::textWidth(retryGlyph, scPill) + 18.0f * xs) : 0.0f;
            float totalW = startW + gap + menuW;
            if (retryLbl != NULL)
            {
                totalW += dLeftW + gap + gfx::textWidth(retryLbl, scLead) + airGap;
            }
            float x = snapPx(608.0f - totalW);
            if (retryLbl != NULL)
            {
                FooterBadgeItem dlItem = {retryGlyph, "", kBtnLight, kBadgeTightGap, kColTextBright};
                drawFooterBadges(x, pillCy, badgeH, &dlItem, 1);
                x = outlinedText(x + dLeftW + gap, txtY, retryLbl, kColTextBright, kColOutline, scLead, xs) + airGap;
            }
            drawFooterBadges(x, pillCy, badgeH, &stItem, 1);
            outlinedText(x + startW + gap, txtY, "Menu", kColTextBright, kColOutline, scLead, xs);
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
                    bool isWii = (game::replayViewerControllerType() == game::kPadTypeWiimote);
                    const char* msg = rhStr(isWii ? 13u : 12u);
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
            if (!isLive && fighterCount > 0)
            {
                bool present = false;
                for (int i = 0; i < fighterCount; i++)
                {
                    if (refs[i].playerNo == activePlayer)
                    {
                        present = true;
                        break;
                    }
                }
                if (!present && refs[0].playerNo >= 0 && refs[0].playerNo < game::kReplayMaxPlayers)
                {
                    activePlayer = refs[0].playerNo;
                }
            }

            const char* fighterName = fighterNameForPlayer(activePlayer);
            const int humanCnt = isLive ? game::replayHumanCount(core) : 1;

            // 1. Peripheral-first overhead locator ring + Brawl-official YOU / port-colored P1..P4 emblem(s).
            if (isLive && humanCnt >= 2)
            {
                for (int p = 0; p < game::kReplayMaxPlayers; p++)
                {
                    if ((core.targetMask & (1u << p)) == 0u) continue;
                    char pTag[4];
                    pTag[0] = 'P';
                    pTag[1] = static_cast<char>('1' + p);
                    pTag[2] = '\0';
                    drawOverheadPointer(core, p, refs, fighterCount, pTag, p);
                }
            }
            else
            {
                drawOverheadPointer(core, activePlayer, refs, fighterCount, "YOU", 4);
            }

            // 2. TOP-LEFT: 100% frameless outlined status (zero scrim wash).
            const float tlX = ui::layout::kSafeMarginX;
            const float tlCapY = ui::layout::kSafeMarginY + 1.0f;
            const float scLead = scaleForCap(kTypeMeta);
            const float scName = scaleForCap(kTypeBody);
            char portBuf[32];
            if (isLive && humanCnt >= 2)
            {
                u32 pos = 0u;
                for (int p = 0; p < game::kReplayMaxPlayers; p++)
                {
                    if ((core.targetMask & (1u << p)) == 0u) continue;
                    if (pos > 0u) portBuf[pos++] = '+';
                    portBuf[pos++] = 'P';
                    portBuf[pos++] = static_cast<char>('1' + p);
                }
                portBuf[pos] = '\0';
            }
            else
            {
                snprintf(portBuf, sizeof(portBuf), "P%d %s", activePlayer + 1, fighterName);
            }

            float curX = tlX;
            if (isLive)
            {
                // Compact Brawl-official slanted crimson plate + bold pure white text (>= 6:1 contrast
                // over dark FD, dusk blue, and bright daylight clouds at 1x IR CRT), leaving fighter name
                // and Try counter cleanly frameless beside it.
                const char* tagLbl = humanCnt >= 2 ? "CO-OP" : "LIVE";
                float tagTw = gfx::textWidth(tagLbl, scLead);
                float tagSlant = 3.5f * xs;
                float tagW = tagTw + 14.0f * xs;
                float tagH = 14.5f;
                float tagTop = snapPx(tlCapY - 1.5f);
                drawSlantedPlate(curX, tagTop, tagW, tagH, tagSlant, xs, kColLiveTop, kColLiveBot, 1.0f);
                gfx::text(snapPx(curX + (tagW - tagTw) * 0.5f), textYForCap(tagTop + (tagH - kTypeMeta) * 0.5f, scLead),
                          tagLbl, 0xFFFFFFFFu, scLead);
                curX += tagW + 7.0f * xs;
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
                snprintf(preBuf, sizeof(preBuf), "LEAD-IN %u.%us", static_cast<unsigned>(rem / 60u),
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
                    outlinedText(curX + 12.0f * xs, textYForCap(tlCapY + 1.0f, scLead), "PAUSED", kColSoloGold,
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
            const bool suppressEcho = (isLive && core.modal.noticeKind == game::kReplayNoticeTakeover)
                                      || (core.watchPaused != 0u && core.modal.noticeKind == game::kReplayNoticePaused);
            const char* note = (!suppressEcho && core.modal.noticeTimer > 0u) ? noticeLabel(core.modal.noticeKind) : NULL;
            if (note != NULL)
            {
                float a = core.modal.noticeTimer >= 20u ? 1.0f : (static_cast<float>(core.modal.noticeTimer) / 20.0f);
                float nw = gfx::textWidth(note, scLead);
                float noteY = isLive ? (tlCapY + 24.0f) : (tlCapY + 1.0f);
                outlinedText(608.0f - nw, textYForCap(noteY, scLead), note, scaleAlpha(kColSoloGold, a),
                             scaleAlpha(kColOutline, a), scLead, xs);
            }

            const u8 ct = game::replayViewerControllerType();
            if (!isLive)
            {
                // 3. WATCH 3-segment feathered dark wash with clear air above bottom P1-P4 stocks/portraits (y=324..372).
                float stripW = wide ? 560.0f : 576.0f;
                float stripX = 320.0f - stripW * 0.5f;
                float stripH = 48.0f;
                float stripTop = 324.0f;
                drawFeatheredWash(stripX, stripTop, stripW, stripH, kColWash);

                // Upper row: CRT-safe tabular timestamp + centered 3px hairline seekbar + total duration.
                const float ty = stripTop + 13.0f;
                const float scTime = scaleForCap(kTypeMeta);
                u32 curF = core.watchFrame;
                u32 span = core.totalFrames;
                if (span < curF + 180u) span = curF + 180u;
                if (span < 600u) span = 600u;

                char timeBuf[16];
                formatFrameTime(curF, timeBuf, sizeof(timeBuf));
                float tw = gfx::textTabularWidth(timeBuf, scTime);
                bool hasTotal = (core.totalFrames > 0u);
                float barW = stripW * (hasTotal ? 0.54f : 0.62f);
                float barX = hasTotal ? (320.0f - barW * 0.5f) : (320.0f - barW * 0.5f + tw * 0.45f);
                float timeY = textYForCap(ty - kTypeMeta * 0.5f, scTime);
                gfx::textTabular(barX - 8.0f * xs - tw + xs, timeY + 1.0f, timeBuf, kColShadow, scTime);
                gfx::textTabular(barX - 8.0f * xs - tw, timeY, timeBuf, kColTextBright, scTime);
                if (hasTotal)
                {
                    char durBuf[16];
                    formatFrameTime(core.totalFrames, durBuf, sizeof(durBuf));
                    float dx = barX + barW + 8.0f * xs;
                    gfx::textTabular(dx + xs, timeY + 1.0f, durBuf, kColShadow, scTime);
                    gfx::textTabular(dx, timeY, durBuf, kLabMutedText, scTime);
                }

                gfx::fillRect(barX, ty - 1.5f, barW, 3.0f, kColSeekTrack);
                float frac = static_cast<float>(curF) / static_cast<float>(span);
                if (frac < 0.0f) frac = 0.0f;
                if (frac > 1.0f) frac = 1.0f;
                float px = barX + barW * frac;
                if (px > barX)
                {
                    gfx::fillRect(barX, ty - 1.5f, px - barX, 3.0f, kColSoloGold);
                }

                for (int m = 0; m < static_cast<int>(core.markers.count); m++)
                {
                    const game::ReplayMarker& mk = core.markers.items[m];
                    if ((mk.kind != game::kReplayMarkStock && mk.kind != game::kReplayMarkBookmark) || mk.frame > span)
                    {
                        continue;
                    }
                    float mx = snapPx(barX + barW * (static_cast<float>(mk.frame) / static_cast<float>(span)));
                    static const gfx::Rgba kPlayerCols[4] = {
                        kColP1Red, kColP2Blue, kColP3Yellow, kColP4Green
                    };
                    gfx::Rgba mc = (mk.kind == game::kReplayMarkBookmark)
                                       ? kColSoloGold
                                       : kPlayerCols[mk.playerNo & 3u];
                    gfx::fillRect(mx - xs, ty - 4.5f, 2.2f * xs, 9.0f, mc);
                }
                if (core.pendingSeekTimer > 0u && core.pendingSeekFrame <= span)
                {
                    float sx = snapPx(barX + barW * (static_cast<float>(core.pendingSeekFrame) / static_cast<float>(span)));
                    gfx::fillRect(sx - 1.5f * xs, ty - 6.0f, 3.0f * xs, 12.0f, kColSeekCyan);
                }
                gfx::fillEllipse(px, ty, 4.4f * xs, 4.4f, kColOutline);
                gfx::fillEllipse(px, ty, 3.2f * xs, 3.2f, 0xFFFFFFFFu);

                // Lower row: mathematically centered full kTypeMeta glossy badges on BOTH 16:9 and 4:3.
                char takeLbl[16];
                snprintf(takeLbl, sizeof(takeLbl), "Take P%d", activePlayer + 1);
                const char* pauseLbl = core.watchPaused != 0u ? "Play" : "Pause";
                drawWatchBadgeRow(stripTop + 34.5f, takeLbl, pauseLbl, core.watchPaused != 0u, xs, wide, ct);
            }
            else
            {
                bool canSavestateRetry = (core.sourceKind == game::kReplaySrcExternalBridge)
                                         || game::replaySavestateAllowed(core, fighterCount);
                const char* retryLbl = canSavestateRetry ? "Retry"
                                                         : (core.liteResetReady != 0u ? "Reset" : NULL);
                drawLiveTopRightCue(tlCapY, scLead, xs, retryLbl, ct);
            }
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        // Native Brawl-style mid-replay desync dialog (shown strictly on unexpected same-build checksum mismatch).
        void drawDesyncDialog(const game::ReplayTakeoverCore& core)
        {
            static const ModalFrame kFrame = {
                148.0f, 492.0f, 146.0f, 334.0f, 182.0f, 294.0f, 296.0f, 418.0f, kLabModalBackdropHeavy
            };
            drawModalFrame(kFrame, "Replay Desynced", 0.0f, 1.0f);

            const float scBody = scaleForCap(kTypeBody);
            const float scMeta = scaleForCap(kTypeMeta);
            char subBuf[44];
            snprintf(subBuf, sizeof(subBuf), "Playback diverged at frame %u.",
                     static_cast<unsigned>(core.modal.desyncFrame));
            drawFitText(cx(320.0f), textYForCap(193.0f, scBody), subBuf, kText, scBody, w(304.0f), true);
            drawFitText(cx(320.0f), textYForCap(211.0f, scMeta),
                        "Playback may differ from here on.", kLabDescText, scMeta, w(304.0f), true);

            static const char* const kActions[2] = {"Continue Watching", "Exit to Vault"};
            const float rowLeft = 172.0f;
            const float rowRight = 468.0f;
            const float rowH = 22.0f;
            const float rowY0 = 234.0f;
            const float rowPitch = 28.0f;
            for (int i = 0; i < 2; i++)
            {
                float y = rowY0 + static_cast<float>(i) * rowPitch;
                bool sel = (core.modal.desyncCursor == static_cast<u8>(i));
                drawSlantBar(rowLeft, rowRight, y, rowH, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
                if (sel)
                {
                    drawGoldBar(rowLeft, rowRight, y, rowH, 7.0f, false, rowRight);
                }
                gfx::Rgba col = sel ? kLabBtnDarkText : kText;
                drawFitText(cx(320.0f), textYForCap(y + 5.0f, scBody), kActions[i], col, scBody, w(256.0f), true);
            }

            const bool isWiimote = (game::replayViewerControllerType() == 2u);
            const FooterBadgeItem footer[2] = {
                {isWiimote ? "2" : "A", "Select", kBtnA, kBadgeRound | kBadgeTightGap, kText},
                {isWiimote ? "1" : "B", "Continue", kBtnB, kBadgeRound | kBadgeTightGap, kText}
            };
            drawFooterBadges(cx(148.0f + kLabBorder + kFibPad), 314.0f, 16.0f, footer, 2);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
    }

    bool replayHudWantsDraw(const game::MatchState& match)
    {
        if (!game::replaySession() || !match.running)
        {
            return false;
        }
        if (game::replayModalOpen() || replayMenuWantsDraw())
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
        if (core.modal.desyncOpen != 0u)
        {
            drawDesyncDialog(core);
        }
        else if (core.modal.open != 0u)
        {
            replayMenuDraw();
        }
        else
        {
            drawTimelineHud(core);
            if (replayMenuWantsDraw())
            {
                replayMenuDraw(); // 4f non-blocking exit animation over live HUD
            }
        }
    }
}
}
