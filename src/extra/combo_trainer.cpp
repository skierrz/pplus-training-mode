#include "extra/combo_trainer.h"

#include <GX/GXTypes.h>
#include <cstdio>
#include <ft/fighter.h>
#include <gf/gf_camera.h>
#include <mt/mt_vector.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/drill_hud.h"
#include "extra/drill_practice_driver.h"
#include "extra/frame_data.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/pplus_recovery.h"
#include "extra/scenario_presets.h"
#include "extra/stage_geom.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/status_ids.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/savestate/savestate.h"
#include "main/settings.h"
#include "main/storage/notice.h"
#include "main/ui/hud_layout.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/game/frame.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    enum {
#if TM_TEST_TELEMETRY
        kComboDebugMagic = 0x544D4354, // "TMCT"
#endif
        kCliffFirst = 0x73,
        kCliffWait = 0x75,
        kCliffLast = 0x7B
    };

#if TM_TEST_TELEMETRY
    // Per-player snapshot exposed for live RAM verification in Dolphin tests.
    struct ComboDebugSlot {
        u32 resetCount;
        u32 recoveryResets;
        u8 lastCorrectWritten;
        u8 observedCorrect;
        u8 activeMeterMask;
        u8 restorePending;
        float anchorX;
        float anchorY;
        float hitlagRatio;
        float hitstunRatio;
        float shieldStunRatio;
        float diX;
        float diY;
        float iasaRatio;
        float ledgeIntangRatio;
        float intangRatio;
        s16 hitlagFrames;
        s16 hitstunFrames;
        s16 shieldStunFrames;
        s16 iasaFrames;
        s16 ledgeIntangFrames;
        s16 intangFrames;
    };

    struct ComboDebugBlock {
        u32 magic; // kComboDebugMagic
        u32 frame;
        ComboDebugSlot slots[game::kMaxFighters];
    };
#endif

    struct HmnAnchor {
        float x;
        float y;
        float lr;
        bool valid;
        bool restoreCorrect;
        u8 restoreCorrectKind;
    };

    struct ComboNet {
        ComboSlotState slots[game::kMaxFighters];
        ComboMeterValues meters[game::kMaxFighters];
        bool meterValid[game::kMaxFighters];
        HmnAnchor hmnAnchors[game::kMaxFighters];
        float smoothY[game::kMaxFighters];
        u8 smoothValid[game::kMaxFighters];
#if TM_TEST_TELEMETRY
        ComboDebugBlock debug;
#endif
    };

    static ComboNet* s_net = NULL;
    static u32 s_rng = 0x51A7F3C9u;

    void comboTrainerSetAnchors(float hmnX, float hmnY, float hmnLr, float cpuX, float cpuY)
    {
        ComboNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        float lr = hmnLr != 0.0f ? hmnLr : 1.0f;
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        const bool cpuStandby = drillPracticeCpuInStandby();
        for (int i = 0; i < n; i++)
        {
            if (cpuStandby && refs[i].cpu)
            {
                continue;
            }
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            if (refs[i].cpu)
            {
                net->slots[p].anchorX = cpuX;
                net->slots[p].anchorY = cpuY;
                net->slots[p].anchorValid = true;
            }
            else
            {
                net->hmnAnchors[p].x = hmnX;
                net->hmnAnchors[p].y = hmnY;
                net->hmnAnchors[p].lr = lr;
                net->hmnAnchors[p].valid = true;
            }
        }
    }

    void comboTrainerRepositionCpu()
    {
        ComboNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        game::FighterRef hmnRef;
        game::FighterRef cpuRef;
        bool haveHmn = false;
        bool haveCpu = false;
        if (!findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu))
        {
            return;
        }
        game::FighterState hmnFs;
        if (!game::readState(hmnRef, hmnFs))
        {
            return;
        }
        const soModuleEnumeration* hm = game::fighterModules(hmnRef.fighter);
        if (hm == NULL || isFighterAir(hm))
        {
            return;
        }
        float lr = fighterFacing(hm);
        float targetX = hmnFs.x + lr * 10.0f;
        float targetY = hmnFs.y;
        StageGeometry geom;
        if (queryStageGeometry(geom, false, true) && geom.floor.valid)
        {
            bool onPlat = false;
            if (hmnFs.y > geom.floor.centerY + 2.0f)
            {
                for (int pi = 0; pi < geom.platformCount; pi++)
                {
                    const StagePlatform& plat = geom.platforms[pi];
                    if (!plat.valid)
                    {
                        continue;
                    }
                    float dy = hmnFs.y - plat.y;
                    if (dy < 0.0f) dy = -dy;
                    if (dy <= 4.0f && hmnFs.x >= plat.leftX - 2.0f && hmnFs.x <= plat.rightX + 2.0f)
                    {
                        float lo = plat.leftX + 2.0f;
                        float hi = plat.rightX - 2.0f;
                        targetX = lo <= hi ? clampf(targetX, lo, hi) : (plat.leftX + plat.rightX) * 0.5f;
                        targetY = plat.y;
                        onPlat = true;
                        break;
                    }
                }
                if (!onPlat)
                {
                    targetY = geom.floor.centerY;
                }
            }
            if (!onPlat)
            {
                targetX = clampf(targetX, geom.floor.leftX + 6.0f, geom.floor.rightX - 6.0f);
            }
        }
        int p = cpuRef.playerNo;
        if (p >= 0 && p < game::kMaxFighters)
        {
            ComboSlotState& st = net->slots[p];
            u32 prevResets = st.resetCount;
            u32 prevRecResets = st.recoveryResets;
            comboSlotReset(st);
            st.resetCount = prevResets;
            st.recoveryResets = prevRecResets;
            st.anchorX = targetX;
            st.anchorY = targetY;
            st.anchorValid = true;
            st.restoreCorrect = true;
            st.restoreCorrectKind = kCorrectGroundCliffStop;
            st.lastCorrectWritten = kCorrectNone;
        }
        int hp = hmnRef.playerNo;
        if (hp >= 0 && hp < game::kMaxFighters)
        {
            net->hmnAnchors[hp].x = hmnFs.x;
            net->hmnAnchors[hp].y = hmnFs.y;
            net->hmnAnchors[hp].lr = lr;
            net->hmnAnchors[hp].valid = true;
        }
        float cpuDmg = i2f(main::settings().cpu.percent);
        warpGroundClean(cpuRef, targetX, targetY, true, cpuDmg, -lr, true);
        cpu::optionsResetSlot(p);
        pplusRecoveryReset(p);
        storage::notice(storage::kNoticeOk, "CPU anchor updated");
    }

    void comboTrainerReset()
    {
        ComboNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        const bool cpuStandby = drillPracticeCpuInStandby();
        for (int i = 0; i < n; i++)
        {
            if (cpuStandby && refs[i].cpu)
            {
                continue;
            }
            int p = refs[i].playerNo;
            if (p >= 0 && p < game::kMaxFighters)
            {
                if (net->slots[p].restoreCorrect)
                {
                    setFighterCorrect(refs[i], net->slots[p].restoreCorrectKind);
                }
                if (net->hmnAnchors[p].restoreCorrect)
                {
                    setFighterCorrect(refs[i], net->hmnAnchors[p].restoreCorrectKind);
                }
            }
        }
        memset(net, 0, sizeof(*net));
        for (int i = 0; i < game::kMaxFighters; i++)
        {
            net->slots[i].restoreCorrectKind = kCorrectAir;
            net->slots[i].lastCorrectWritten = 0xFF;
            net->hmnAnchors[i].lr = 1.0f;
            net->hmnAnchors[i].restoreCorrectKind = kCorrectGroundCliffStop;
        }
#if TM_TEST_TELEMETRY
        net->debug.magic = kComboDebugMagic;
#endif
    }

    void comboTrainerAttach()
    {
        freeNetPtr(s_net);
        s_net = allocNetArray<ComboNet>(1);
        s_rng = game::frameCounter() | 1u;
        if (s_net == NULL)
        {
            return;
        }
        comboTrainerReset();
#if TM_TEST_TELEMETRY
        TM_LOG("combo: debug block at %08x\n", &s_net->debug);
#endif
    }

    void comboTrainerDetach()
    {
        comboTrainerReset();
        freeNetPtr(s_net);
    }

    const ComboMeterValues* comboTrainerMeters(int playerNo)
    {
        if (s_net == NULL || playerNo < 0 || playerNo >= game::kMaxFighters || !s_net->meterValid[playerNo])
        {
            return NULL;
        }
        return &s_net->meters[playerNo];
    }

#if TM_TEST_TELEMETRY
    static void copyDebugSlot(int p, Fighter* f)
    {
        ComboNet* net = s_net;
        ComboDebugSlot& d = net->debug.slots[p];
        const ComboSlotState& st = net->slots[p];
        const ComboMeterValues& mv = net->meters[p];
        d.resetCount = st.resetCount;
        d.recoveryResets = st.recoveryResets;
        d.lastCorrectWritten = st.lastCorrectWritten;
        int curCorr = getFighterCorrect(f);
        d.observedCorrect = curCorr >= 0 ? static_cast<u8>(curCorr) : 0xFF;
        d.activeMeterMask = mv.activeMask;
        d.restorePending = st.restoreCorrect ? 1 : 0;
        d.anchorX = st.anchorX;
        d.anchorY = st.anchorY;
        const size_t kMeterTailBytes =
            static_cast<size_t>(reinterpret_cast<const char*>(&mv + 1) - reinterpret_cast<const char*>(&mv.hitlagRatio));
        memcpy(&d.hitlagRatio, &mv.hitlagRatio, kMeterTailBytes);
    }
#else
    static inline void copyDebugSlot(int, Fighter*) {}
#endif

    void comboTrainerFrame()
    {
        ComboNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        const main::ComboTrainerSettings& cfg = main::settings().comboTrainer;
#if TM_TEST_TELEMETRY
        net->debug.frame = game::frameCounter();
#endif
        memset(net->meterValid, 0, sizeof(net->meterValid));

        const bool trainerOn = cfg.enabled != 0 && drillHudActiveId() == 0;
        if (!trainerOn && cfg.enabledMeters == 0)
        {
            bool anyRestore = false;
            for (int p = 0; p < game::kMaxFighters; p++)
            {
                net->hmnAnchors[p].valid = false;
                comboSlotClearMeters(net->slots[p]);
#if TM_TEST_TELEMETRY
                ComboDebugSlot& d = net->debug.slots[p];
                d.activeMeterMask = 0;
                const size_t kMeterTailBytes = static_cast<size_t>(
                    reinterpret_cast<const char*>(&d + 1) - reinterpret_cast<const char*>(&d.hitlagRatio));
                memset(&d.hitlagRatio, 0, kMeterTailBytes);
#endif
                if (net->hmnAnchors[p].restoreCorrect || net->slots[p].restoreCorrect)
                {
                    anyRestore = true;
                }
            }
            if (!anyRestore)
            {
                return;
            }
        }

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        const bool cpuStandby = drillPracticeCpuInStandby();
        for (int i = 0; i < n; i++)
        {
            if (cpuStandby && refs[i].cpu)
            {
                continue;
            }
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            if (net->hmnAnchors[p].restoreCorrect)
            {
                setFighterCorrect(refs[i], net->hmnAnchors[p].restoreCorrectKind);
                net->hmnAnchors[p].restoreCorrect = false;
            }
            if (!trainerOn && net->slots[p].restoreCorrect)
            {
                setFighterCorrect(refs[i], net->slots[p].restoreCorrectKind);
                net->slots[p].lastCorrectWritten = net->slots[p].restoreCorrectKind;
                net->slots[p].restoreCorrect = false;
            }
            if (!trainerOn)
            {
                net->hmnAnchors[p].valid = false;
            }
            else if (!refs[i].cpu && !net->hmnAnchors[p].valid)
            {
                game::FighterState hfs;
                const soModuleEnumeration* hm = game::fighterModules(refs[i].fighter);
                if (hm != NULL && !isFighterAir(hm) && game::readState(refs[i], hfs)
                    && !game::outOfPlay(hfs.status, true))
                {
                    net->hmnAnchors[p].x = hfs.x;
                    net->hmnAnchors[p].y = hfs.y;
                    net->hmnAnchors[p].lr = fighterFacing(hm);
                    net->hmnAnchors[p].valid = true;
                }
            }
        }
        StageGeometry geom;
        bool haveGeom = trainerOn ? queryStageGeometry(geom) : false;

        for (int i = 0; i < n; i++)
        {
            const game::FighterRef& ref = refs[i];
            if (cpuStandby && ref.cpu)
            {
                continue;
            }
            int p = ref.playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            const soModuleEnumeration* m = game::fighterModules(ref.fighter);
            game::FighterState fs;
            if (m == NULL || !game::readState(ref, fs))
            {
                continue;
            }
            game::Body body;
            bool haveBody = game::readBody(ref.fighter, body);

            ComboStepInput in;
            memset(&in, 0, sizeof(in));
            in.status = fs.status;
            in.hitlag = readFighterHitlag(m);
            in.hitstun = fs.hitstun;
            in.shieldStun = fs.shieldStun;
            ActIn actIn = frameDataActIn(ref.fighter);
            in.framesUntilIasa = actIn.frames > 0 ? actIn.frames : 0;
            in.xluFrames = haveBody ? body.xluFrames : 0;
            in.invFrames = haveBody ? static_cast<int>(body.invFrames) : 0;
            in.bodyIntangible = haveBody && body.intangible != 0;
            in.onLedge = fs.status >= kCliffFirst && fs.status <= kCliffLast;
            in.ignoreLedgeReset = !scenarioPresetsEdgeguardResetOnLedge();
            in.air = isFighterAir(m);
            in.outOfPlay = game::outOfPlay(fs.status, true);
            in.hasQuickSavestate = savestate::hasQuickState();
            in.x = fs.x;
            in.y = fs.y;
            in.stickX = haveBody ? body.stickX : 0.0f;
            in.stickY = haveBody ? body.stickY : 0.0f;

            if (haveGeom && geom.floor.valid)
            {
                float lowY = maxf(geom.blast.bottom + 24.0f, stageLowestFloorY(geom) - 95.0f);
                bool below = fs.y < lowY;
                if (!below && geom.blast.valid && cfg.recoveryTrainer && net->slots[p].recoveryAirFrames >= 2)
                {
                    bool koTumble = in.hitstun > 0 || (fs.status >= 0x45 && fs.status <= 0x49);
                    if (koTumble
                        && (fs.x < geom.blast.left + 20.0f || fs.x > geom.blast.right - 20.0f
                            || fs.y > geom.blast.top - 20.0f))
                    {
                        below = true;
                    }
                }
                in.belowRecoveryReset = below;
                bool actionable = false;
                if (ref.cpu && cfg.recoveryTrainer && !in.air && in.hitstun == 0 && in.hitlag == 0)
                {
                    cpu::View cv;
                    actionable = cpu::readView(ref.fighter, cv) && cpu::canAct(cv);
                }
                in.landedSafeOnStage = isLandedSafeOnStage(fs.status, in.air, actionable, in.hitstun, in.hitlag, fs.x,
                                                           geom.floor.leftX, geom.floor.rightX);
            }

            // Compute all 7 meters for every fighter (human and CPU).
            ComboSlotState& st = net->slots[p];
            computeComboMeters(cfg.enabledMeters, in, st, net->meters[p]);
            net->meterValid[p] = true;

            // Reset / noclip / recovery-trainer actions apply only to CPU fighters.
            if (ref.cpu && trainerOn)
            {
                ComboStepAction act;
                stepComboTrainer(cfg, in, st, act);
                if (act.restoreCorrect)
                {
                    setFighterCorrect(ref, act.restoreCorrectKind);
                }
                if (act.requestSavestateLoad)
                {
                    savestate::requestLoad();
                }
                else if (act.doWarp)
                {
                    s_rng ^= game::frameCounter() * 0x9E3779B9u;
                    float wx = st.anchorX;
                    float wy = st.anchorY;
                    if (act.pickOffstagePos && haveGeom)
                    {
                        sampleRecoveryCandidate(geom, s_rng, wx, wy, scenarioPresetsEdgeguardSide());
                    }
                    else if (act.pickRandomPos && haveGeom)
                    {
                        findSafeRandomPoint(geom, s_rng, cfg.randOnGround != 0, wx, wy);
                    }
                    float dmg = -1.0f;
                    if (act.pickRandomDamage)
                    {
                        dmg = i2f(static_cast<int>(geomNextRng(s_rng) % 100u));
                    }
                    else if (act.applyFixedDamage)
                    {
                        dmg = i2f(cfg.fixedDamageMode != main::kComboDmgCpu ? cfg.fixedDamage
                                                                            : main::settings().cpu.percent);
                    }
                    bool customEdgeguard = act.pickOffstagePos && haveGeom
                                           && scenarioPresetsEdgeguardRespawn(ref, geom, s_rng, act.setCorrectNone,
                                                                              dmg);
                    if (!customEdgeguard && !act.pickOffstagePos && !act.pickRandomPos && haveGeom)
                    {
                        for (int h = 0; h < n; h++)
                        {
                            int hp = refs[h].playerNo;
                            if (!refs[h].cpu && hp >= 0 && hp < game::kMaxFighters && net->hmnAnchors[hp].valid)
                            {
                                float nextHx = net->hmnAnchors[hp].x;
                                float nextHy = net->hmnAnchors[hp].y;
                                if (scenarioPresetsComboLabNextAnchors(geom, s_rng, nextHx, nextHy, wx, wy, dmg))
                                {
                                    net->hmnAnchors[hp].x = nextHx;
                                    net->hmnAnchors[hp].y = nextHy;
                                    net->hmnAnchors[hp].valid = true;
                                }
                                break;
                            }
                        }
                    }
                    if (!customEdgeguard)
                    {
                        if (act.warpFalling)
                        {
                            warpAirClean(ref, wx, wy, act.setCorrectNone, dmg, 0.0f, true, false);
                        }
                        else
                        {
                            warpGroundClean(ref, wx, wy, act.setCorrectNone, dmg, 0.0f, true);
                        }
                        cpu::optionsResetSlot(p);
                    }
                    pplusRecoveryReset(p);

                    // Reset active human position(s) + damage back to starting anchors unless Reset Target is CPU Only.
                    if (act.resetP1)
                    {
                        float hmnDmg = i2f(main::settings().general.playerPercent);
                        for (int h = 0; h < n; h++)
                        {
                            int hp = refs[h].playerNo;
                            if (refs[h].cpu || hp < 0 || hp >= game::kMaxFighters || !net->hmnAnchors[hp].valid)
                            {
                                continue;
                            }
                            HmnAnchor& anc = net->hmnAnchors[hp];
                            float hlr = wx >= anc.x ? 1.0f : -1.0f;
                            warpGroundClean(refs[h], anc.x, anc.y, act.setCorrectNone, hmnDmg, hlr, true);
                            if (act.setCorrectNone)
                            {
                                anc.restoreCorrect = true;
                                anc.restoreCorrectKind = kCorrectGroundCliffStop;
                            }
                        }
                    }
                }
            }

            copyDebugSlot(p, ref.fighter);
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void drawFudgeBar2d(float cx, float cy, float w, float h, float xs, float ratio, gfx::Rgba fillCol,
                               int frames, bool actTag)
    {
        float x0 = i2f(f2i(cx - w * 0.5f + 0.5f));
        float y0 = i2f(f2i(cy - h * 0.5f + 0.5f));
        static const float kPad[3] = {2.0f, 1.0f, 0.0f};
        static const gfx::Rgba kRim[3] = {0xFFFFFFFFu, 0x06090EFFu, 0x101620E8u};
        for (int k = 0; k < 3; k++)
        {
            float p = kPad[k];
            gfx::fillRect(x0 - p * xs, y0 - p, w + 2.0f * p * xs, h + 2.0f * p, kRim[k]);
        }
        if (ratio > 0.0f)
        {
            float fw = w * (ratio > 1.0f ? 1.0f : ratio);
            if (fw < 1.5f * xs) fw = 1.5f * xs;
            gfx::fillRect(x0, y0, fw, h, fillCol);
        }
        char tag[10];
        if (actTag) strcpy(tag, "ACT");
        else snprintf(tag, sizeof(tag), "%df", frames);
        const float sc = ui::style::scaleForCap(8.5f);
        drawOutlinedText(x0 + w + 5.0f * xs, ui::style::textYForCap(y0 + (h - 8.5f) * 0.5f, sc), tag, 0xF4F8FCFFu,
                         sc, sc);
    }

    // Fudgepop signature filled #CCCCCC DI stick circle: white outer + black inner rim,
    // black stem, white center pivot dot, and black-outlined #FF8800 orange tip dot.
    static void drawFudgeDiCircle2d(float cx, float cy, float r, float xs, float dx, float dy)
    {
        static const float kDr[3] = {2.0f, 1.0f, 0.0f};
        static const gfx::Rgba kDc[3] = {0xFFFFFFFFu, 0x06090EFFu, 0xCCCCCCFFu};
        for (int k = 0; k < 3; k++)
        {
            float rr = r + kDr[k];
            gfx::fillEllipse(cx, cy, rr * xs, rr, kDc[k]);
        }
        float tx = cx + dx * r * 0.84f * xs;
        float ty = cy - dy * r * 0.84f;
        gfx::lineBegin(GX_LINES, 2, 12);
        gfx::vertex(cx, cy, 0x101010FFu);
        gfx::vertex(tx, ty, 0x101010FFu);
        gfx::fillEllipse(cx, cy, 2.0f * xs, 2.0f, 0xFFFFFFFFu);
        gfx::fillEllipse(tx, ty, 3.0f * xs, 3.0f, 0x06090EFFu);
        gfx::fillEllipse(tx, ty, 1.9f * xs, 1.9f, 0xFF8800FFu);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void comboTrainerDraw(const game::MatchState& match)
    {
        (void)match;
    }

    void comboTrainerDraw2d(const game::MatchState& match)
    {
        ComboNet* net = s_net;
        const main::ComboTrainerSettings& cfg = main::settings().comboTrainer;
        gfCameraManager* camMgr = gfCameraManager::getManager();
        if (net == NULL || !match.running || match.paused || cfg.enabledMeters == 0
            || gfx::lineHeight(0.5f) <= 0.0f || !game::isRam(camMgr))
        {
            return;
        }
        const float xs = ui::layout::xsOf(gfx::widescreen());
        const u8 cbMode = ui::activeColorblindMode();
        const bool cb = (cbMode != main::kColorblindOff);

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        const bool cpuStandby = drillPracticeCpuInStandby();
        float usedX[game::kMaxFighters];
        float usedTopY[game::kMaxFighters];
        int usedCount = 0;
        for (int i = 0; i < n; i++)
        {
            if (cpuStandby && refs[i].cpu) continue;
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters || !net->meterValid[p]) continue;
            const ComboMeterValues& mv = net->meters[p];
            if (mv.activeMask == 0) { net->smoothValid[p] = 0u; continue; }
            const soModuleEnumeration* m = game::fighterModules(refs[i].fighter);
            if (m == NULL || !game::isRam(m->m_groundModule)) continue;

            Vec2f top = m->m_groundModule->getUpPos(0);
            Vec3f wp(top.m_x, top.m_y + 8.5f, 0.0f);
            Vec2f sp(0.0f, 0.0f);
            camMgr->m_cameras[0].calcProjection3Dto2D(&wp, &sp);
            float sx = clampf(sp.m_x, 54.0f, 566.0f);
            float rawY = clampf(sp.m_y - 12.0f, 44.0f, 392.0f);
            float dy = rawY - net->smoothY[p];
            if (net->smoothValid[p] == 0u) { net->smoothY[p] = rawY; net->smoothValid[p] = 1u; }
            else if (dy > 18.0f || dy < -18.0f) net->smoothY[p] += dy * 0.45f;
            else if (dy > 1.5f || dy < -1.5f) net->smoothY[p] += dy * 0.22f;

            float cx = i2f(f2i(sx + 0.5f));
            float cy = i2f(f2i(net->smoothY[p] + 0.5f));
            // De-overlap vertically when fighters stand on top of each other (shield pressure/grab/hitlag).
            for (int u = 0; u < usedCount; u++)
            {
                float dxu = cx - usedX[u];
                if (dxu > -98.0f * xs && dxu < 98.0f * xs && cy > usedTopY[u] - 22.0f && cy < usedTopY[u] + 22.0f)
                {
                    cy = usedTopY[u] - 22.0f;
                    if (cy < 42.0f) cy = 42.0f;
                }
            }

            // 1. Main state bar (priority: Shieldstun > Hitlag fill-up > Hitstun > IASA 2-phase).
            float r = -1.0f;
            int frms = 0;
            bool act = false;
            gfx::Rgba col = 0u;
            u8 cbSt = ui::kStateColorStun;
            if ((mv.activeMask & main::kMeterShieldstun) != 0)
            {
                r = mv.shieldStunRatio; frms = mv.shieldStunFrames; col = 0x0088FFFFu; cbSt = ui::kStateColorStartup;
            }
            else if ((mv.activeMask & main::kMeterHitlag) != 0)
            {
                frms = mv.hitlagFrames;
                r = frms <= 1 ? 1.0f : clampf(1.0f - mv.hitlagRatio, 0.14f, 0.94f);
                col = 0x00CC00FFu; cbSt = ui::kStateColorActionable;
            }
            else if ((mv.activeMask & main::kMeterHitstun) != 0)
            {
                r = mv.hitstunRatio; frms = mv.hitstunFrames; col = 0xFF8800FFu;
            }
            else if ((mv.activeMask & main::kMeterIasa) != 0)
            {
                frms = mv.iasaFrames; act = (frms <= 1);
                r = act ? 1.0f : mv.iasaRatio;
                col = act ? 0x00CC00FFu : 0xCCFF00FFu; cbSt = ui::kStateColorActionable;
            }
            if (r >= 0.0f)
            {
                drawFudgeBar2d(cx, cy, 64.0f * xs, 8.0f, xs, r, cb ? ui::stateColor(cbSt, cbMode) : col, frms, act);
                cy -= 14.0f;
            }

            // 2. Secondary Intangibility / Ledge Invincibility bar.
            if ((mv.activeMask & (main::kMeterLedgeIntang | main::kMeterIntang)) != 0)
            {
                bool ledge = (mv.activeMask & main::kMeterLedgeIntang) != 0;
                drawFudgeBar2d(cx, cy, 52.0f * xs, 6.0f, xs, ledge ? mv.ledgeIntangRatio : mv.intangRatio,
                               cb ? ui::stateColor(ui::kStateColorGalint, cbMode)
                                  : (ledge ? 0x00CC00FFu : 0x0088DDFFu),
                               ledge ? mv.ledgeIntangFrames : mv.intangFrames, false);
                cy -= 12.0f;
            }

            // 3. Fudgepop signature filled DI stick circle.
            if ((mv.activeMask & main::kMeterDi) != 0)
            {
                drawFudgeDiCircle2d(cx, cy - 8.0f, 10.0f, xs, mv.diX, mv.diY);
                cy -= 22.0f;
            }
            if (usedCount < game::kMaxFighters)
            {
                usedX[usedCount] = cx;
                usedTopY[usedCount] = cy;
                usedCount++;
            }
        }
    }
}
}
