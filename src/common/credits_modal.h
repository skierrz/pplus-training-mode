#pragma once

#include <gf/gf_pad_status.h>
#include <types.h>

#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/ui/style.h"
#if defined(__MWERKS__) && defined(TM_MODULE_MENU)
#include "menu/menu_strings.h"
#elif defined(__MWERKS__) && defined(TM_MODULE_EXTRA)
#include "extra/menu_descriptions.h"
#endif
#include "shared/game/menu_sound.h"
#include "shared/game/pad_bits.h"

// Native Wii GX scrollable Credits modal shared by extra (in-match Lab Menu)
// and menu (CSS Boot Menu). Reuses style.cpp's native P+ modal frame, slanted
// teal header ribbon, scrollbar, and glossy vector footer badges with clean
// typographic credit rows (zero nested cards, zero vertical accent stripes).

#define TM_CREDITS_RIBBON      "Credits"
#define TM_CREDITS_TITLE       "Project+ Training Mode Mod (P+TMM)"
#define TM_CREDITS_SUBTITLE    "v1.0.1-pre4 - discord.gg/WHNtJd2KAJ"
#define TM_CREDITS_LICENSE     "GPL-3.0-or-later - github.com/skierrz/pplus-training-mode"
#define TM_CREDITS_BTN_DPAD    "D-Pad"
#define TM_CREDITS_HINT_SCROLL "Scroll"
#define TM_CREDITS_HINT_CLOSE  "Close"
#define TM_CREDITS_BTN_B       "B"
#define TM_CREDITS_BTN_1       "1"
#define TM_CREDITS_MENU_DESC   "View project credits, attributions, and license info."

#define TM_CREDITS_N0 "skier"
#define TM_CREDITS_R0A "Lead Developer, Maintainer,"
#define TM_CREDITS_R0B "Systems & UX/UI Design, Testing"

#define TM_CREDITS_N1 "Wisp"
#define TM_CREDITS_R1A "ProjectPunch (MIT, with blessing)"

#define TM_CREDITS_N2 "fudgepop01"
#define TM_CREDITS_R2A "PPlusAI & SuperTraining (with permission)"

#define TM_CREDITS_N3 "lil klon"
#define TM_CREDITS_R3A "Start On Input, On-Ledge reversals"
#define TM_CREDITS_R3B "& P+ 3.2.1 notes (with permission)"

#define TM_CREDITS_N4 "ilikepizza107"
#define TM_CREDITS_R4A "P+TMM Logo & Partially Invisible Techs"

#define TM_CREDITS_N5 "Project+ Dev Team & PMDT"
#define TM_CREDITS_R5A "Eon, QuickLava, Magus, DukeItOut,"
#define TM_CREDITS_R5B "Fracture17, Kapedani & contributors"

#define TM_CREDITS_N6 "Sammi Husky"
#define TM_CREDITS_R6A "Syriinge, Plugin Template & BrawlHeaders"

#define TM_CREDITS_N7 "doldecomp/brawl & BrawlRE"
#define TM_CREDITS_R7A "Brawl disassembly & documentation"

#define TM_CREDITS_N8 "Brawl Online & Brawlback"
#define TM_CREDITS_R8A "sarahkittyy & the Brawlback team"

#define TM_CREDITS_N9 "Ethical Melee Unlocked"
#define TM_CREDITS_R9A "0xburn - Replay Takeover HUD (GPL-2.0-or-later)"

namespace tm {
namespace common {
    struct CreditsEntry {
        const char* name;
        const char* role1;
        const char* role2;
    };

    enum {
        kCreditsEntryCount = 10
    };

    // Modal frame layout in 4:3 coordinates matching quick_setup.cpp (56..584 x 34..446,
    // well inside the 5% 480i CRT safe area 32..608 x 24..456).
    static const float kCreditsLeft43 = 56.0f;
    static const float kCreditsRight43 = 584.0f;
    static const float kCreditsTopY = 34.0f;
    static const float kCreditsBotY = 446.0f;
    static const float kCreditsHdrBot = 71.0f;   // 34 px (kFibBandH) native header
    static const float kCreditsMetaTop = 73.0f;  // + 2 px divider
    static const float kCreditsMetaBot = 94.0f;  // 21 px (kFibRowH) meta band (matches Lab crumb bar)
    static const float kCreditsViewTopY = 96.0f; // + 2 px divider
    static const float kCreditsViewBotY = 379.0f;
    static const float kCreditsFootTop = 407.0f; // 26 px license strip + 2 px divider -> 34 px footer
    static const float kCreditsRibbonR43 = 188.0f;

    static const float kCreditsInL43 = 59.0f;
    static const float kCreditsInR43 = 581.0f;
    static const float kCreditsTextX43 = 75.0f;
    static const float kCreditsScrollL43 = 565.0f;
    static const float kCreditsTextMaxW43 = 480.0f;
    static const float kCreditsRuleW43 = 480.0f;

    // Open typographic vertical rhythm (tight inside each credit, generous between credits).
    static const float kCreditsTopPad = 12.0f;
    static const float kCreditsBotPad = 14.0f;
    static const float kCreditsLeadStep = 59.0f;   // skier (2 lines + section breath + 2px divider)
    static const float kCreditsRow1H = 24.0f;      // name (10.5) + gap (4.5) + role1 (9.0)
    static const float kCreditsRow2H = 37.0f;      // + role2 (13.0 pitch)
    static const float kCreditsRowGap = 16.0f;     // generous vertical separation w/ centered 2px hairline
    // Content height: 12 + 59 + 2*(37+16) + 6*(24+16) + 24 + 14 = 455.0 px; viewH = 283.0 px.
    static const float kCreditsContentH = 455.0f;
    static const float kCreditsMaxScroll = 172.0f;

    static const float kCreditsTitleCap = ui::style::kTypeBody;
    static const float kCreditsSubCap = 10.0f;
    static const float kCreditsNameCap = ui::style::kTypeBody;
    static const float kCreditsRoleCap = ui::style::kTypeMeta;
    static const float kCreditsLicCap = ui::style::kTypeMeta;

    struct CreditsModalState {
        float targetScroll;
        float visualScroll;
        u8 open;
        u8 ctrlType;
        u8 waitNeutral;
        u8 enterTick;
        u8 exitTick;
    };

    static inline const CreditsEntry* creditsEntries()
    {
        static const CreditsEntry kEntries[kCreditsEntryCount] = {
            {TM_CREDITS_N0, TM_CREDITS_R0A, TM_CREDITS_R0B},
            {TM_CREDITS_N1, TM_CREDITS_R1A, NULL},
            {TM_CREDITS_N2, TM_CREDITS_R2A, NULL},
            {TM_CREDITS_N3, TM_CREDITS_R3A, TM_CREDITS_R3B},
            {TM_CREDITS_N4, TM_CREDITS_R4A, NULL},
            {TM_CREDITS_N5, TM_CREDITS_R5A, TM_CREDITS_R5B},
            {TM_CREDITS_N6, TM_CREDITS_R6A, NULL},
            {TM_CREDITS_N7, TM_CREDITS_R7A, NULL},
            {TM_CREDITS_N8, TM_CREDITS_R8A, NULL},
            {TM_CREDITS_N9, TM_CREDITS_R9A, NULL}
        };
        return kEntries;
    }

    inline float creditsModalContentHeight()
    {
        return kCreditsContentH;
    }

    inline float creditsModalMaxScroll()
    {
        return kCreditsMaxScroll;
    }

    inline void creditsModalReset(CreditsModalState& st)
    {
        st.targetScroll = 0.0f;
        st.visualScroll = 0.0f;
        st.open = 0;
        st.ctrlType = 0;
        st.waitNeutral = 0;
        st.enterTick = 0;
        st.exitTick = 0;
    }

    inline void creditsModalOpen(CreditsModalState& st, u8 ctrlType)
    {
        st.targetScroll = 0.0f;
        st.visualScroll = 0.0f;
        st.open = 1;
        st.ctrlType = ctrlType;
        st.waitNeutral = 1;
        st.enterTick = 8;
        st.exitTick = 0;
    }

    inline bool creditsModalVisible(const CreditsModalState& st)
    {
        return st.open != 0 || st.exitTick != 0;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // Steps 60fps scrolling and close handling. Returns a game::kSound* id or -1.
    static int creditsModalStep(CreditsModalState& st, u32 held, u32 pressed, s8 stickY, u8 ctrlType)
    {
        if (!st.open)
        {
            return -1;
        }
        st.ctrlType = ctrlType;
        const u32 closeMask = game::kPadB | game::kPadStart | game::kPadClassicPlus;
        if (st.waitNeutral && (held & closeMask) == 0u)
        {
            st.waitNeutral = 0;
        }
        if (!st.waitNeutral && (pressed & closeMask) != 0u)
        {
            st.open = 0;
            st.enterTick = 0;
            st.exitTick = 4;
            return game::kSoundBack;
        }

        float delta = 0.0f;
        if ((held & game::kPadDUp) != 0u) delta -= 3.75f;
        if ((held & game::kPadDDown) != 0u) delta += 3.75f;
        int sy = static_cast<int>(stickY);
        if (sy > 28 || sy < -28)
        {
            int mag = (sy > 0 ? sy : -sy) - 28;
            float frac = static_cast<float>(mag) / 64.0f;
            if (frac > 1.0f) frac = 1.0f;
            float spd = 1.25f + 4.25f * frac;
            delta += sy > 0 ? -spd : spd;
        }

        if (delta != 0.0f)
        {
            st.targetScroll += delta;
            if (st.targetScroll < 0.0f) st.targetScroll = 0.0f;
            else if (st.targetScroll > kCreditsMaxScroll) st.targetScroll = kCreditsMaxScroll;
        }
        st.visualScroll = ui::style::chase60(st.visualScroll, st.targetScroll, 0.35f);
        if (st.visualScroll < 0.0f) st.visualScroll = 0.0f;
        else if (st.visualScroll > kCreditsMaxScroll) st.visualScroll = kCreditsMaxScroll;
        return -1;
    }

    static void creditsModalDraw(CreditsModalState& st)
    {
        if (!creditsModalVisible(st) || gfx::lineHeight(ui::style::scaleForCap(kCreditsNameCap)) <= 0.0f)
        {
            return;
        }

        using namespace ui::style;
        ModalAnim anim = {
            0.0f, 0.0f,
            st.open ? st.enterTick : static_cast<u8>(0),
            st.open ? static_cast<u8>(0) : st.exitTick,
            0, 0
        };
        float alpha = 1.0f;
        float dy = modalAnimStep(anim, alpha);
        if (st.open)
        {
            st.enterTick = anim.enter;
            dy = -dy;
        }
        else
        {
            st.exitTick = anim.exit;
        }
        if (alpha <= 0.01f)
        {
            return;
        }

        float pa = alpha >= 0.99f ? 1.0f : (0.25f + 0.75f * alpha);

        // 1. Native P+ modal frame (slanted teal header ribbon + // stripes + smoked charcoal body + license band).
        static const ModalFrame kFrame = {
            kCreditsLeft43, kCreditsRight43, kCreditsTopY, kCreditsBotY, kCreditsHdrBot, kCreditsViewBotY,
            kCreditsFootTop, kCreditsRibbonR43, kLabModalBackdropHeavy
        };
        drawModalFrame(kFrame, TM_CREDITS_RIBBON, dy, alpha);

        float bodyX = cx(kCreditsInL43);
        float bodyW = w(kCreditsInR43 - kCreditsInL43);
        float padX = cx(kCreditsInL43 + kFibPad);
        static const gfx::Rgba kPal[11] = {
            kLabDivider, kLabDescText, kLabMutedText, kLabRailTop, kLabRailBot, kLabTitleBot,
            0x283444B0u, kLabFocusGold, kLabWhiteText, kLabTealTop, kLabTealBot
        };
        gfx::Rgba cols[11];
        for (int c = 0; c < 11; c++)
        {
            cols[c] = scaleAlpha(kPal[c], pa);
        }
        gfx::Rgba divCol = cols[0];
        gfx::Rgba descCol = cols[1];
        gfx::Rgba mutedCol = cols[2];

        // 2. Sub-header meta strip (21 px, matching Lab subpage breadcrumb band; zero accent stripes).
        gfx::fillGradV(bodyX, kCreditsMetaTop + dy, bodyW, kCreditsMetaBot - kCreditsMetaTop, cols[3], cols[4]);
        gfx::fillRect(bodyX, kCreditsMetaBot + dy, bodyW, kFibHair, divCol);

        // 3. Header right title + sub-header version/Discord line.
#if defined(__MWERKS__) && defined(TM_MODULE_MENU)
        const char* titleStr = menu::menuStrNth(menu::kMs_credits, 0u);
        const char* subStr = menu::menuStrNth(menu::kMs_credits, 1u);
        const char* licStr = menu::menuStrNth(menu::kMs_credits, 2u);
#elif defined(__MWERKS__) && defined(TM_MODULE_EXTRA)
        const char* titleStr = extra::extraString(extra::kExtraStrCredits, 0u);
        const char* subStr = extra::extraString(extra::kExtraStrCredits, 1u);
        const char* licStr = extra::extraString(extra::kExtraStrCredits, 2u);
#else
        const char* titleStr = TM_CREDITS_TITLE;
        const char* subStr = TM_CREDITS_SUBTITLE;
        const char* licStr = TM_CREDITS_LICENSE;
#endif
        float hdrMid = (kCreditsTopY + kLabBorder + kCreditsHdrBot) * 0.5f + dy;
        float titleScale = scaleForCap(kCreditsTitleCap);
        float titleMaxW = w(kCreditsInR43 - kCreditsRibbonR43 - kFibPad - 6.0f);
        float titleW = gfx::textWidth(titleStr, titleScale);
        float titleDrawW = titleW > titleMaxW ? titleMaxW : titleW;
        drawFitText(cx(kCreditsInR43 - kFibPad) - titleDrawW, textYForCap(hdrMid - kCreditsTitleCap * 0.5f, titleScale),
                    titleStr, cols[5], titleScale, titleMaxW);

        float subScale = scaleForCap(kCreditsSubCap);
        float metaMid = (kCreditsMetaTop + kCreditsMetaBot) * 0.5f + dy;
        float metaY = textYForCap(metaMid - kCreditsSubCap * 0.5f, subScale);
        float metaMaxW = w(496.0f);
        const char* sep = NULL;
        for (const char* p = subStr; p != NULL && p[0] != '\0'; p++)
        {
            if (p[0] == ' ' && p[1] == '-' && p[2] == ' ')
            {
                sep = p;
                break;
            }
        }
        if (sep != NULL)
        {
            char verBuf[32];
            int verLen = static_cast<int>(sep - subStr);
            if (verLen >= static_cast<int>(sizeof(verBuf)))
            {
                verLen = static_cast<int>(sizeof(verBuf)) - 1;
            }
            for (int i = 0; i < verLen; i++)
            {
                verBuf[i] = subStr[i];
            }
            verBuf[verLen] = '\0';
            const char* urlStr = sep + 3;
            float halfW = w(236.0f);
            drawFitText(padX, metaY, verBuf, descCol, subScale, halfW);
            float urlW = gfx::textWidth(urlStr, subScale);
            float urlDrawW = urlW > halfW ? halfW : urlW;
            drawFitText(cx(kCreditsInR43 - kFibPad) - urlDrawW, metaY, urlStr, scaleAlpha(0x7CE4D6FFu, pa),
                        subScale, halfW);
        }
        else
        {
            drawFitText(padX, metaY, subStr, mutedCol, subScale, metaMaxW);
        }

        // 4. Hardware scissor-clipped open typographic credits list (batched: pass 0 rules, pass 1 text).
        float viewTop = kCreditsViewTopY + dy;
        float viewBot = kCreditsViewBotY + dy;
        float diff = st.targetScroll - st.visualScroll;
        float drawScroll = (diff > -0.25f && diff < 0.25f) ? snapPx(st.targetScroll) : st.visualScroll;

        gfx::ScissorState sc;
        if (gfx::pushScissor(bodyX, viewTop, cx(kCreditsScrollL43 - 2.0f), viewBot, sc))
        {
#if !defined(__MWERKS__) || (!defined(TM_MODULE_MENU) && !defined(TM_MODULE_EXTRA))
            const CreditsEntry* entries = creditsEntries();
#endif
            float tx = cx(kCreditsTextX43);
            float maxW = w(kCreditsTextMaxW43);
            float nameScale = scaleForCap(kCreditsNameCap);
            float roleScale = scaleForCap(kCreditsRoleCap);
            // Entries 0, 3, 5 have a second role line (compile-time verified layout).
            enum { kTwoLineMask = (1u << 0) | (1u << 3) | (1u << 5) };

            for (int pass = 0; pass < 2; pass++)
            {
                float y = viewTop + kCreditsTopPad - drawScroll;
                for (int i = 0; i < kCreditsEntryCount; i++)
                {
                    bool twoLine = (kTwoLineMask & (1u << i)) != 0u;
                    float bodyH = twoLine ? kCreditsRow2H : kCreditsRow1H;
                    float step = i == 0 ? kCreditsLeadStep : (bodyH + kCreditsRowGap);
                    if (pass == 0)
                    {
                        if (i + 1 < kCreditsEntryCount)
                        {
                            float ruleY = i == 0 ? (y + 47.0f) : (y + bodyH + 7.0f);
                            if (ruleY + kFibHair > viewTop && ruleY < viewBot)
                            {
                                gfx::fillRect(tx, snapPx(ruleY), maxW, kFibHair, i == 0 ? divCol : cols[6]);
                            }
                        }
                    }
                    else if (y + bodyH > viewTop - 2.0f && y < viewBot + 2.0f)
                    {
#if defined(__MWERKS__) && defined(TM_MODULE_MENU)
                        u32 base = static_cast<u32>(3 + i * 3);
                        const char* lines[3] = {
                            menu::menuStrNth(menu::kMs_credits, base),
                            menu::menuStrNth(menu::kMs_credits, base + 1u),
                            twoLine ? menu::menuStrNth(menu::kMs_credits, base + 2u) : NULL
                        };
#elif defined(__MWERKS__) && defined(TM_MODULE_EXTRA)
                        u8 base = static_cast<u8>(3 + i * 3);
                        const char* lines[3] = {
                            extra::extraString(extra::kExtraStrCredits, base),
                            extra::extraString(extra::kExtraStrCredits, static_cast<u8>(base + 1u)),
                            twoLine ? extra::extraString(extra::kExtraStrCredits, static_cast<u8>(base + 2u)) : NULL
                        };
#else
                        const char* lines[3] = {entries[i].name, entries[i].role1, entries[i].role2};
#endif
                        static const float kLineOff[3] = {0.0f, 15.0f, 28.0f};
                        gfx::Rgba roleCol = i == 0 ? descCol : mutedCol;
                        for (int k = 0; k < (twoLine ? 3 : 2); k++)
                        {
                            float scLine = k == 0 ? nameScale : roleScale;
                            gfx::Rgba colLine = k == 0 ? (i == 0 ? cols[7] : cols[8]) : roleCol;
                            drawFitText(tx, textYForCap(y + kLineOff[k], scLine), lines[k], colLine, scLine, maxW);
                        }
                    }
                    y += step;
                }
            }

            // Soft edge fades when scrollable content extends past top/bottom.
            float fadeW = cx(kCreditsScrollL43 - 4.0f) - bodyX;
            if (drawScroll > 1.0f)
            {
                gfx::fillGradV(bodyX, viewTop, fadeW, 14.0f, scaleAlpha(0x131921E8u, pa), 0x13192100u);
            }
            if (drawScroll < kCreditsMaxScroll - 1.0f)
            {
                gfx::fillGradV(bodyX, viewBot - 14.0f, fadeW, 14.0f, 0x0D111700u, scaleAlpha(0x0D1117E8u, pa));
            }
            gfx::popScissor(sc);
        }

        // 5. Native shared scrollbar (matching Lab Menu & Quick Setup).
        drawScrollBarFloat(kCreditsScrollL43, viewTop + kFibGap, (viewBot - viewTop) - 2.0f * kFibGap,
                           static_cast<int>(kCreditsContentH), drawScroll,
                           static_cast<int>(kCreditsViewBotY - kCreditsViewTopY), divCol, cols[9], cols[10]);

        // 6. License strip + unified glossy vector footer badges (matching Lab Menu, Quick Setup & Settings Modal).
        float licScale = scaleForCap(kCreditsLicCap);
        float licMid = (kCreditsViewBotY + kFibHair + kCreditsFootTop) * 0.5f + dy;
        drawFitText(padX, textYForCap(licMid - kCreditsLicCap * 0.5f, licScale), licStr, descCol, licScale, metaMaxW);

        float footMid = (kCreditsFootTop + kFibHair + (kCreditsBotY - kLabBorder)) * 0.5f + dy;
        const char* closeBtn = st.ctrlType == gfPadType::WIIMOTE ? TM_CREDITS_BTN_1 : TM_CREDITS_BTN_B;
        FooterBadgeItem foot[2] = {
            {TM_CREDITS_BTN_DPAD, TM_CREDITS_HINT_SCROLL, kBtnLight, kBadgeTightGap | kBadgeWidePad, mutedCol},
            {closeBtn, TM_CREDITS_HINT_CLOSE, kBtnB, kBadgeRound | kBadgeTightGap, mutedCol}
        };
        drawFooterBadges(padX, footMid, 16.0f, foot, 2);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
