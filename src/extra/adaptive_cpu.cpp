#include "extra/adaptive_cpu.h"

#include <cstdio>
#include <string.h>

#include "extra/adaptive_cpu_core.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/stage_geom.h"
#include "main/cpu/actions.h"
#include "main/cpu/cpu_settings.h"
#include "main/game/fighters.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/style.h"
#include "shared/log.h"
#include "shared/math_util.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    enum {
#if TM_TEST_TELEMETRY
        kAdaptiveDebugMagic = 0x544D4143, // "TMAC"
#endif
        kNeutralBiasCooldown = 28
    };

    static const float kNeutralEngageRange = 65.0f;

#if TM_TEST_TELEMETRY
    // RAM-inspectable telemetry block logged once at extra attach.
    struct AdaptiveDebugBlock {
        u32 magic;          // 0x00: kAdaptiveDebugMagic ("TMAC")
        u32 mode;           // 0x04: cpu.options.adaptiveMode (0=Off, 1=Track, 2=Adaptive)
        u32 samples;        // 0x08: total tracker samples recorded
        u32 p1CurrentMov;   // 0x0C: P1 current MovementTracker category (0..15)
        u32 p1RpsCount;     // 0x10: P1 total RPS events pushed into PatternManager
        u32 p1DominantRps;  // 0x14: P1 dominant RPS (0=Null, 1=Attack, 2=Grab, 3=Defend)
        float p1Confidence; // 0x18: P1 PatternManager confidence [0.0, 1.0]
        float p1AttackProb; // 0x1C: P1 MovementTracker approxChance(kMovAttack)
        float p1ShieldProb; // 0x20: P1 MovementTracker approxChance(kMovShield)
        float p1GrabProb;   // 0x24: P1 MovementTracker approxChance(kMovGrab)
        u32 biasAction;     // 0x28: last AdaptiveBiasAction selected (0..5)
        u32 biasTriggers;   // 0x2C: total adaptive bias activations
        u32 hudDraws;       // 0x30: Habit Readout HUD render calls
    };
#endif

    struct AdaptiveNet {
        MovementTracker trackers[game::kMaxFighters];
        PatternManager patterns;
        int prevStatus[game::kMaxFighters];
        u8 prevRps[game::kMaxFighters];
        u16 neutralCooldown[game::kMaxFighters];
        u32 mixCounter[game::kMaxFighters];
        int primaryOpponent[game::kMaxFighters];
        int telemetryPlayer;
        u32 biasAction;
        u32 biasTriggers;
#if TM_TEST_TELEMETRY
        AdaptiveDebugBlock debug;
#endif
    };

    static AdaptiveNet* s_net = NULL;

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static u8 clampU8Float(float v)
    {
        return math::clampU8(f2i(v));
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void adaptiveCpuReset()
    {
        if (s_net == NULL)
        {
            return;
        }
        for (int i = 0; i < game::kMaxFighters; i++)
        {
            s_net->trackers[i].reset();
            s_net->prevStatus[i] = -1;
            s_net->prevRps[i] = kRpsNull;
            s_net->neutralCooldown[i] = 0;
            s_net->mixCounter[i] = 0;
            s_net->primaryOpponent[i] = -1;
        }
        s_net->patterns.clearAll();
        s_net->telemetryPlayer = 0;
        s_net->biasAction = 0;
        s_net->biasTriggers = 0;
#if TM_TEST_TELEMETRY
        memset(&s_net->debug, 0, sizeof(s_net->debug));
        s_net->debug.magic = kAdaptiveDebugMagic;
#endif
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void adaptiveCpuAttach()
    {
        freeNetPtr(s_net);
        s_net = allocNetArray<AdaptiveNet>(1);
        if (s_net == NULL)
        {
            return;
        }
        adaptiveCpuReset();
#if TM_TEST_TELEMETRY
        TM_LOG("adaptive: debug block at %08x\n", &s_net->debug);
#endif
    }

    void adaptiveCpuDetach()
    {
        adaptiveCpuReset();
        freeNetPtr(s_net);
    }

#if TM_TEST_TELEMETRY
    static void updateDebugTelemetry(u8 mode)
    {
        if (s_net == NULL)
        {
            return;
        }
        int p = s_net->telemetryPlayer;
        if (p < 0 || p >= game::kMaxFighters)
        {
            p = 0;
        }
        s_net->debug.magic = kAdaptiveDebugMagic;
        s_net->debug.mode = mode;
        s_net->debug.samples = s_net->trackers[p].sampleCount();
        s_net->debug.p1CurrentMov = s_net->trackers[p].currentMov();
        s_net->debug.p1RpsCount = s_net->patterns.count(p);
        s_net->debug.p1DominantRps = s_net->patterns.dominantRps(p);
        s_net->debug.p1Confidence = s_net->patterns.confidence(p);
        s_net->debug.p1AttackProb = s_net->trackers[p].approxChance(kMovAttack);
        s_net->debug.p1ShieldProb = s_net->trackers[p].approxChance(kMovShield);
        s_net->debug.p1GrabProb = s_net->trackers[p].approxChance(kMovGrab);
    }
#endif

    void adaptiveCpuFrame()
    {
        if (s_net == NULL)
        {
            return;
        }
        u8 mode = main::settings().cpu.options.adaptiveMode;
        if (mode == cpu::kAdaptiveOff)
        {
#if TM_TEST_TELEMETRY
            s_net->debug.mode = cpu::kAdaptiveOff;
#endif
            return;
        }

        game::FighterRef refs[game::kMaxFighters];
        game::FighterState states[game::kMaxFighters];
        bool valid[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        int humanSlot = -1;

        for (int i = 0; i < game::kMaxFighters; i++)
        {
            valid[i] = false;
            if (s_net->neutralCooldown[i] > 0)
            {
                s_net->neutralCooldown[i]--;
            }
        }

        for (int i = 0; i < n; i++)
        {
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            if (game::readState(refs[i], states[p]))
            {
                valid[p] = true;
                if (!refs[i].cpu && humanSlot < 0)
                {
                    humanSlot = p;
                }
            }
        }

        if (humanSlot >= 0)
        {
            s_net->telemetryPlayer = humanSlot;
        }

#if TM_TEST_TELEMETRY
        bool telemetryDirty = (s_net->debug.mode != mode);
#endif

        for (int i = 0; i < n; i++)
        {
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters || !valid[p])
            {
                continue;
            }
            const game::FighterState& st = states[p];
            if (game::outOfPlay(st.status, true))
            {
                s_net->prevStatus[p] = st.status;
                s_net->prevRps[p] = kRpsNull;
                continue;
            }

            // Advance duration timer; only perform rayCheckGround + updateData
            // on an actual status transition or 254-frame timer rollover.
            bool rolled = s_net->trackers[p].incrementTimer();
            bool transitioned = (st.status != s_net->prevStatus[p]);
            if (!transitioned && !rolled)
            {
                continue;
            }

            // Pick nearest active opponent (preferring a human fighter for CPUs).
            int opp = -1;
            float bestDist = 100000.0f;
            for (int pass = 0; pass < 2 && opp < 0; pass++)
            {
                for (int j = 0; j < n; j++)
                {
                    int op = refs[j].playerNo;
                    if (op < 0 || op >= game::kMaxFighters || op == p || !valid[op])
                    {
                        continue;
                    }
                    if (pass == 0 && refs[i].cpu && refs[j].cpu)
                    {
                        continue;
                    }
                    float d = math::absf(states[op].x - st.x);
                    if (d < bestDist)
                    {
                        bestDist = d;
                        opp = op;
                    }
                }
            }
            s_net->primaryOpponent[p] = opp;

            u8 ownAtk = clampU8Float(s_net->trackers[p].cachedChance(kMovAttack) * 200.0f);
            u8 ownShd = clampU8Float(s_net->trackers[p].cachedChance(kMovShield) * 200.0f);

            if (transitioned)
            {
                s_net->trackers[p].trackStatus(st.status);
                u8 rps = statusToRps(st.status);
                if (rps != kRpsNull && rps != s_net->prevRps[p])
                {
                    s_net->patterns.pushNew(p, rps);
                }
                s_net->prevRps[p] = rps;
                s_net->prevStatus[p] = st.status;
            }

            float hitY = 0.0f;
            bool hasFloor = rayCheckGround(st.x, st.y + 4.0f, 120.0f, hitY, true);
            u8 yDist = hasFloor ? clampU8Float(st.y - hitY) : 255;
            u8 xPosByte = clampU8Float(st.x + 128.0f);
            u8 xDistByte = opp >= 0 ? clampU8Float(bestDist) : 255;
            s8 oppMov = opp >= 0 ? static_cast<s8>(s_net->trackers[opp].currentMov()) : static_cast<s8>(-1);

            s_net->trackers[p].updateData(yDist, xPosByte, xDistByte, ownAtk, ownShd, oppMov);
#if TM_TEST_TELEMETRY
            if (p == s_net->telemetryPlayer)
            {
                telemetryDirty = true;
            }
#endif
        }

#if TM_TEST_TELEMETRY
        if (telemetryDirty)
        {
            updateDebugTelemetry(mode);
        }
#endif
    }

    int adaptiveCpuBias(int cpuPlayerNo, int list, bool inCounter, float opponentDist, bool commit)
    {
        u8 mode = main::settings().cpu.options.adaptiveMode;
        if (s_net == NULL || mode != cpu::kAdaptiveActive || cpuPlayerNo < 0 || cpuPlayerNo >= game::kMaxFighters)
        {
            return -1;
        }
        int opp = s_net->primaryOpponent[cpuPlayerNo];
        if (opp < 0 || opp >= game::kMaxFighters || opp == cpuPlayerNo)
        {
            opp = s_net->telemetryPlayer;
        }
        if (opp < 0 || opp >= game::kMaxFighters || opp == cpuPlayerNo)
        {
            return -1;
        }

        u8 dom = s_net->patterns.dominantRps(opp);
        float conf = s_net->patterns.confidence(opp);
        int chosen = selectAdaptiveAction(mode, dom, conf, list, inCounter, false, opponentDist, kNeutralEngageRange,
                                          commit, s_net->mixCounter[cpuPlayerNo], s_net->neutralCooldown[cpuPlayerNo],
                                          kNeutralBiasCooldown, s_net->biasAction, s_net->biasTriggers);
#if TM_TEST_TELEMETRY
        s_net->debug.biasAction = s_net->biasAction;
        s_net->debug.biasTriggers = s_net->biasTriggers;
#endif
        return chosen;
    }

    void adaptiveCpuDraw(const game::MatchState& match)
    {
        const main::Settings& s = main::settings();
        u8 mode = s.cpu.options.adaptiveMode;
        if (s_net == NULL || !match.running || match.paused || lab::menuOpen()
            || s.cpu.options.control != cpu::kControlLab || mode == cpu::kAdaptiveOff
            || gfx::lineHeight(0.5f) <= 0.0f)
        {
            return;
        }
        bool wide = gfx::widescreen();
        float xs = ui::layout::xsOf(wide);
        ui::layout::Box b = hudRightCardBox(kHudCardAdaptive, wide);

        AdaptiveHudView v;
        adaptiveBuildHudView(mode, s_net->patterns, s_net->telemetryPlayer, static_cast<u8>(s_net->biasAction), v);

        float x = b.x0;
        float y = b.y0;
        float bw = b.x1 - b.x0;
        float bh = b.y1 - b.y0;
        bool activeMode = mode == cpu::kAdaptiveActive;

        drawSmokedPlate(x, y, bw, bh);
        drawPlateDivider(x, y + 14.0f, bw, xs);

        float lx = x + 6.0f * xs;
        float rx = x + bw - 6.0f * xs;
        drawShadowCapText(lx, y + 3.5f, activeMode ? "Adaptive" : "Habit Read",
                          activeMode ? 0xFFE24AFFu : 0xF1F5F9FFu, 8.2f);

        char badge[16];
        if (v.rpsCount > 0)
        {
            snprintf(badge, sizeof(badge), "%u%%", static_cast<unsigned>(v.confidencePct));
        }
        else
        {
            strcpy(badge, "--");
        }
        gfx::Rgba badgeCol = v.confident ? 0xFFD300FFu : (v.rpsCount > 0 ? 0xC6D8E4FFu : 0x8094A4FFu);
        drawShadowCapText(rx, y + 3.5f, badge, badgeCol, 8.2f, true);

        static const char* const kBarLabels[3] = {"ATK", "GRB", "DEF"};
        static const gfx::Rgba kBarCols[3] = {0xFF6B54FFu, 0xFFD300FFu, 0x5A96C8FFu};
        const u8 pcts[3] = {v.atkPct, v.grabPct, v.defPct};
        float barX = x + 32.0f * xs;
        float barW = 42.0f * xs;
        for (int r = 0; r < 3; r++)
        {
            float ry = y + 16.5f + i2fScale(r, 9.0f);
            drawShadowCapText(lx, ry, kBarLabels[r], 0xC6D4E0FFu, 8.5f);
            gfx::fillRect(barX, ry + 1.2f, barW, 5.5f, 0x0A141CC8u);
            if (pcts[r] > 0)
            {
                float fw = barW * i2fScale(pcts[r], 0.01f);
                gfx::fillRect(barX, ry + 1.2f, fw, 5.5f, kBarCols[r]);
            }
            char pctBuf[8];
            snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(pcts[r]));
            drawShadowCapText(rx, ry, pctBuf, 0xF1F5F9FFu, 8.5f, true);
        }

        char foot[28];
        gfx::Rgba footCol = 0xC6D4E0FFu;
        if (activeMode)
        {
            if (v.confident && v.biasAction != kBiasNone)
            {
                snprintf(foot, sizeof(foot), "Bias: %s", adaptiveBiasLabel(v.biasAction));
                footCol = 0xFFE24AFFu;
            }
            else
            {
                strcpy(foot, "Sampling");
            }
        }
        else if (v.rpsCount > 0)
        {
            snprintf(foot, sizeof(foot), "Read: %s", adaptiveRpsLabel(v.dominantRps));
            footCol = v.confident ? 0x7CE6E0FFu : 0xD8E6F0FFu;
        }
        else
        {
            strcpy(foot, "Ready");
        }
        drawShadowCapCenter(x + bw * 0.5f, y + 44.0f, foot, footCol, 8.2f, bw - 10.0f * xs);
#if TM_TEST_TELEMETRY
        s_net->debug.hudDraws++;
#endif
    }
}
}
