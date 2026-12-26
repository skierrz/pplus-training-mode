#include "extra/scenario_presets_core.h"
#include "extra/scenario_presets_core_internal.h"

#include <cstdio>
#include <string.h>

#include "extra/net_alloc.h"
#include "main/cpu/fighter_input.h"
#include "main/game/tracker.h"
#include "shared/game/status_ids.h"
#include "shared/math_util.h"

namespace tm {
namespace extra {
    using namespace scenario_detail;
    namespace {
#pragma dont_inline on
        bool isGuardStatus(int s)
        {
            return s >= game::kStatusGuardOn && s <= game::kStatusGuardDamage;
        }

        bool isTumbleStatus(int s)
        {
            return s >= game::kStatusDamageFly && s <= game::kStatusDamageFall;
        }

        bool isDeadOrStandby(int s)
        {
            return s == game::kStatusDead || s == game::kStatusStandby;
        }

        bool isDownOrTechStatus(int s)
        {
            return (s >= game::kStatusDown && s <= game::kStatusDownStandAttack) || s == game::kStatusPassive
                   || s == game::kStatusPassiveFb || (s >= game::kStatusSlip && s <= game::kStatusSlipStandB);
        }


        bool isAttackOrSpecial(int s)
        {
            return (s >= game::kStatusAttack && s <= game::kStatusThrow) || s >= game::kStatusSpecialN;
        }

        bool isCatchStatus(int s)
        {
            return s >= game::kStatusCatch && s <= game::kStatusCatchTurn;
        }

        // True when a fighter is approaching a blast zone so auto-reset can warp
        // it cleanly before Brawl starts a KO respawn countdown.
        bool nearBlastZone(const StageGeometry& geom, float x, float y, bool inTumble)
        {
            if (!geom.blast.valid)
            {
                return false;
            }
            float lowY = geom.blast.bottom + 28.0f;
            if (geom.floor.valid)
            {
                lowY = maxf(lowY, stageLowestFloorY(geom) - 95.0f);
            }
            if (y < lowY || x < geom.blast.left + 20.0f || x > geom.blast.right - 20.0f)
            {
                return true;
            }
            return inTumble && y > geom.blast.top - 20.0f;
        }

#pragma dont_inline reset
        inline bool isShieldBreakStatus(int s)
        {
            return s >= game::kStatusShieldBreakFly && s <= game::kStatusFuraFuraEnd;
        }

        inline bool isAirEscapeStatus(int s)
        {
            return (s >= game::kStatusJump && s <= game::kStatusFallAerial) || s == game::kStatusEscapeAir;
        }

        inline bool isNeutralGrounded(int s, bool air, int hitstun, int hitlag)
        {
            if (air || hitstun > 0 || hitlag > 0)
            {
                return false;
            }
            return s <= game::kStatusWalkBrake || s == game::kStatusSquat || s == game::kStatusSquatWait || s == game::kStatusGuardOn || s == game::kStatusGuard;
        }

        inline bool isCaptureEscapeStatus(int s)
        {
            return s == game::kStatusCaptureCut || s == game::kStatusCaptureJump || s == game::kStatusCaptureCutYoshi;
        }

        inline bool isWallTechStatus(int s)
        {
            return s == game::kStatusPassiveWall || s == game::kStatusPassiveWallJump;
        }

        inline bool isLedgeStatus(int s)
        {
            return s == game::kStatusCliffCatchMove || s == game::kStatusCliffCatch || s == game::kStatusCliffWait;
        }

        bool sdiHasLowPlatformAt(const StageGeometry& geom, float x, float floorY, float halfSpan)
        {
            const float pad = halfSpan + 6.0f;
            for (int i = 0; i < geom.platformCount && i < kMaxStagePlatforms; i++)
            {
                const StagePlatform& p = geom.platforms[i];
                if (p.valid && p.y < floorY + 36.0f && (x + pad) >= p.leftX && (x - pad) <= p.rightX)
                {
                    return true;
                }
            }
            return false;
        }

        bool sdiRoutineIsVertical(u8 rt)
        {
            return rt == kSdiRtFoxUthrow || rt == kSdiRtLucasUsmash || rt == kSdiRtLucasDairUsm
                   || rt == kSdiRtSquirtleUsm || rt == kSdiRtSonicUsm;
        }

        inline bool isTetherGrabStatus(int s)
        {
            return s >= game::kStatusAirLasso && s <= game::kStatusAirLassoRewind;
        }

    }

    static inline void setSpawnPair(ScenarioSpawns& out, float hx, float hy, float hlr, float cx, float cy, float clr)
    {
        out.hmnX = hx;
        out.hmnY = hy;
        out.hmnLr = hlr;
        out.cpuX = cx;
        out.cpuY = cy;
        out.cpuLr = clr;
    }

#pragma dont_inline on
    static void setSymmetricFloor(ScenarioSpawns& out, float centerX, float floorY, float dir, float span)
    {
        setSpawnPair(out, centerX - dir * span, floorY, dir, centerX + dir * span, floorY, -dir);
    }

    static float clampFloorX(const StageGeometry& geom, float x, float pad)
    {
        return clampf(x, geom.floor.leftX + pad, geom.floor.rightX - pad);
    }

    static float ledgeMaxOut(const StageGeometry& geom, bool leftSide, float pad)
    {
        return leftSide ? (geom.leftLedge.x - geom.blast.left - pad) : (geom.blast.right - geom.rightLedge.x - pad);
    }

    static float clampBlastY(const StageGeometry& geom, float targetY, float botPad, float fbBot)
    {
        float loY = geom.blast.valid ? (geom.blast.bottom + botPad) : fbBot;
        float hiY = geom.blast.valid ? (geom.blast.top - 30.0f) : (fbBot + 74.0f);
        return clampf(targetY, loY, maxf(loY, hiY));
    }
#pragma dont_inline reset

    static void applySpawnVariance(const ScenarioConfig& cfg, const StageGeometry& geom, bool leftSide, u32& rng,
                                   ScenarioSpawns& out);

    void computeScenarioSpawnsEx(const ScenarioConfig& rawCfg, int cpuFtKind, u32& rng, const StageGeometry& geom,
                                 ScenarioSpawns& out, const TechCustomSpot* customSpot, int hmnFtKind,
                                 const EdgeguardCustomHmnSpot* egCustom, float ltCalibInset)
    {
        memset(&out, 0, sizeof(out));
        if (!geom.floor.valid)
        {
            return;
        }
        ScenarioConfig cfg;
        sanitizeScenarioConfigInto(rawCfg, cfg);
        if (cfg.preset == kScenarioOff || cfg.preset >= kScenarioCount)
        {
            return;
        }
        u8 effSide = cfg.side == kScenarioSideRandom ? static_cast<u8>(geomNextRng(rng) & 1u) : cfg.side;
        bool leftSide = effSide == kScenarioSideLeft;
        float dir = leftSide ? -1.0f : 1.0f;
        float centerX = 0.5f * (geom.floor.leftX + geom.floor.rightX);
        float halfW = 0.5f * (geom.floor.rightX - geom.floor.leftX);
        float floorY = geom.floor.centerY;

        out.valid = true;
        out.resolvedPlatformSlot = kPlatSlotLeft;

        const ScenarioSpec& spec = kScenarioSpecs[cfg.preset];
        if (spec.floorSpan4 != 0u)
        {
            setSymmetricFloor(out, centerX, floorY, dir,
                              minf(i2fScale(spec.floorSpan4, 0.25f), halfW * i2fScale(spec.floorRatio20, 0.05f)));
        }

        switch (cfg.preset)
        {
        case kScenarioTechchase:
        {
            if (cfg.techchaseRole == kTcRoleDefense)
            {
                out.resolvedTechPos = 0;
                setSymmetricFloor(out, centerX, floorY, dir, minf(10.0f, halfW * 0.26f));
                break;
            }
            StagePlatform sortedPlats[kMaxStagePlatforms];
            int nPlats = sortPlatformsLowestLeftToRight(geom, sortedPlats);
            bool tumbleDrop = cfg.techSetup == kTechSetupTumbleDrop;
            if (cfg.techPosition == kTechPosCustom && customSpot != NULL && customSpot->valid)
            {
                float hx = centerX, hy = floorY, cx = centerX, cy = floorY;
                snapTechCustomAnchor(geom, customSpot->hmnX, customSpot->hmnY, hx, hy);
                snapTechCustomAnchor(geom, customSpot->cpuX, customSpot->cpuY, cx, cy);
                float hlr = customSpot->hmnLr < 0.0f ? -1.0f : 1.0f;
                float clr = cx >= hx ? -1.0f : 1.0f;
                out.hasPlatform = (cy > floorY + 2.0f);
                out.resolvedTechPos = kTechPosCustom;
                setSpawnPair(out, hx, hy, hlr, cx, tumbleDrop ? (cy + 18.0f) : cy, clr);
            }
            else if (cfg.techPosition >= 1 && cfg.techPosition <= kTechPosMax && nPlats > 0)
            {
                int idx = static_cast<int>(cfg.techPosition) - 1;
                if (idx >= nPlats) idx = nPlats - 1;
                const StagePlatform& plat = sortedPlats[idx];
                float platMid = 0.5f * (plat.leftX + plat.rightX);
                out.hasPlatform = true;
                out.resolvedTechPos = static_cast<u8>(idx + 1);
                if (tumbleDrop)
                {
                    float hx = clampFloorX(geom, platMid - dir * 6.0f, 8.0f);
                    float hlr = platMid >= hx ? 1.0f : -1.0f;
                    setSpawnPair(out, hx, floorY, hlr, platMid, plat.y + 18.0f, -hlr);
                }
                else
                {
                    float pHalf = minf(5.0f, 0.35f * (plat.rightX - plat.leftX));
                    setSpawnPair(out, clampf(platMid - dir * pHalf, plat.leftX + 3.0f, plat.rightX - 3.0f), plat.y, dir,
                                 clampf(platMid + dir * pHalf, plat.leftX + 3.0f, plat.rightX - 3.0f), plat.y, -dir);
                }
            }
            else
            {
                out.resolvedTechPos = 0;
                setSymmetricFloor(out, centerX, floorY, dir,
                                  tumbleDrop ? minf(10.0f, halfW * 0.26f) : minf(14.0f, halfW * 0.35f));
                if (tumbleDrop) out.cpuY = floorY + 18.0f;
            }
            if (tumbleDrop)
            {
                out.cpuFalling = true;
                out.cpuTumbleDrop = true;
            }
            break;
        }

        case kScenarioEdgeguard:
        {
            const LedgeInfo& ledge = leftSide ? geom.leftLedge : geom.rightLedge;
            int wSide = leftSide ? 0 : 1;
            float outward = leftSide ? -1.0f : 1.0f;
            float sx = ledge.x + outward * 38.0f;
            float sy = ledge.y - 10.0f;
            if (cfg.edgeguardSetup == kEgSetupSpawn)
            {
                sampleEdgeguardSpawn(geom, cfg.edgeguardDist, effSide, rng, sx, sy);
                int recFtKind = (cfg.edgeguardRole == kEgRoleDefense) ? hmnFtKind : cpuFtKind;
                if (geom.hasWall[wSide] && sy < geom.wallBottomY[wSide] - 12.0f)
                {
                    sy = maxf(geom.wallBottomY[wSide] - 12.0f, geom.blast.valid ? (geom.blast.bottom + 36.0f) : -50.0f);
                }
                if (recFtKind == 0x04 && cfg.edgeguardDj == kEgDjSpent && sy < ledge.y - 20.0f)
                {
                    sy = ledge.y - 20.0f;
                }
                if (recFtKind == 0x0A || recFtKind == 0x1A)
                {
                    float wx = stageWallXAt(geom, wSide, sy);
                    float outerX = (outward > 0.0f) ? maxf(ledge.x, wx) : minf(ledge.x, wx);
                    if ((sx - outerX) * outward < 16.0f) sx = outerX + outward * 16.0f;
                }
            }
            else
            {
                float maxOut = ledgeMaxOut(geom, leftSide, 28.0f);
                sx = ledge.x + outward * (maxOut >= 4.0f ? clampf(38.0f, minf(18.0f, maxOut), maxOut) : maxOut);
                sy = clampBlastY(geom, ledge.y - 10.0f, 40.0f, ledge.y - 40.0f);
            }
            if (cfg.edgeguardRole == kEgRoleDefense)
            {
                setSpawnPair(out, sx, sy, -outward, ledge.x - outward * minf(12.0f, halfW * 0.35f), ledge.y, outward);
                out.hmnFalling = true;
            }
            else
            {
                float hx = ledge.x - outward * minf(14.0f, halfW * 0.40f);
                float hy = ledge.y;
                float hlr = outward;
                if (egCustom != NULL && egCustom->valid)
                {
                    resolveEdgeguardHmnSpawn(geom, effSide, kScenarioVarOff, egCustom, rng, hx, hy, hlr);
                }
                setSpawnPair(out, hx, hy, hlr, sx, sy, -outward);
                out.hasPlatform = (geom.floor.valid && hy > geom.floor.centerY + 2.0f);
                out.cpuFalling = true;
            }
            break;
        }

        case kScenarioShieldPressure:
        {
            float baseDist = 12.0f;
            if (cfg.shieldRole == kShieldRoleDefense)
            {
                if (cfg.shieldDefAttack == kShieldDefGetup) out.cpuDownWait = true;
                float defBase = cfg.shieldDefAttack == kShieldDefGetup
                                    ? 9.0f
                                    : (cfg.shieldDefAttack == kShieldDefDash ? 20.0f : 12.5f);
                baseDist = clampf(defBase + i2f(cfg.spacingOffset), 7.0f, 34.0f);
            }
            setSymmetricFloor(out, centerX, floorY, dir, minf(baseDist * 0.5f, halfW * 0.42f));
            break;
        }

        case kScenarioShieldDrop:
        {
            StagePlatform plat;
            u8 actualSlot = kPlatSlotLeft;
            if (selectPlatformBySlot(geom, cfg.shieldDropPlat, rng, plat, &actualSlot))
            {
                out.hasPlatform = true;
                out.resolvedPlatformSlot = actualSlot;
                float platMid = 0.5f * (plat.leftX + plat.rightX);
                float platW = plat.rightX - plat.leftX;
                float inward = platMid >= centerX ? -1.0f : 1.0f;
                // When called from triggerWarp, resolvedCfg.shieldDropAttack carries
                // the resolved ShieldDropResolvedAtk (kSdResOnPlatDair/Ftilt = 4/5);
                // direct computeScenarioSpawns callers pass kSdAtkOnPlat (4).
                bool onPlat = (cfg.shieldDropAttack == kSdResOnPlatDair || cfg.shieldDropAttack == kSdResOnPlatFtilt);
                if (onPlat)
                {
                    float gap = clampf(9.0f + i2f(cfg.spacingOffset), 5.0f, maxf(5.0f, minf(16.0f, platW - 6.0f)));
                    float hx = clampf(platMid - inward * (gap * 0.45f), plat.leftX + 3.0f, plat.rightX - 3.0f);
                    float cx = clampf(hx + inward * gap, plat.leftX + 3.0f, plat.rightX - 3.0f);
                    float towardP1 = hx >= cx ? 1.0f : -1.0f;
                    setSpawnPair(out, hx, plat.y, -towardP1, cx, plat.y, towardP1);
                }
                else
                {
                    u8 spaceMode = cfg.shieldDropSpacing == kSdSpaceRandom
                                       ? static_cast<u8>(geomNextRng(rng) % 3u)
                                       : cfg.shieldDropSpacing;
                    static const u8 kSdOff[4] = {6, 0, 14, 0};
                    float cx = clampFloorX(
                        geom, platMid + inward * i2f((spaceMode < 4 ? kSdOff[spaceMode] : 0) + cfg.spacingOffset),
                        10.0f);
                    float towardP1 = math::absf(platMid - cx) > 0.5f ? (platMid >= cx ? 1.0f : -1.0f) : -inward;
                    u8 faceMode = cfg.shieldDropFacing == kSdFaceRandom ? static_cast<u8>(geomNextRng(rng) & 1u)
                                                                        : cfg.shieldDropFacing;
                    setSpawnPair(out, platMid, plat.y, inward, cx, floorY,
                                 faceMode == kSdFaceAway ? -towardP1 : towardP1);
                }
            }
            break;
        }

        case kScenarioLedgetech:
        {
            const LedgeInfo& ledge = leftSide ? geom.leftLedge : geom.rightLedge;
            int wSide = leftSide ? 0 : 1;
            float outward = leftSide ? -1.0f : 1.0f;
            float maxOut = minf(50.0f, ledgeMaxOut(geom, leftSide, 24.0f));
            u8 spawnMode = cfg.ledgetechSpawn == kLtSpawnRandom ? static_cast<u8>(geomNextRng(rng) % 4u)
                                                                : cfg.ledgetechSpawn;
            float minOut = (hmnFtKind == 0x0A || hmnFtKind == 0x1A) ? 16.0f : 6.0f;
            u8 effLtAtk = cfg.ledgetechAttack < kLtAtkRandom ? cfg.ledgetechAttack : static_cast<u8>(kLtAtkFsmash);
            if (ledgetechIsOffstageDair(effLtAtk))
            {
                // Close Low, Deep Low, Far Out, High (aligned honestly to kLedgetechSpawns labels).
                static const s8 kSpkPos[4][2] = {{10, -10}, {14, -24}, {28, -6}, {18, 10}};
                float rawY = ledge.y + i2f(kSpkPos[spawnMode][1]);
                if (geom.hasWall[wSide] && spawnMode <= kLtSpawnDeepLow)
                {
                    float wallLo = geom.wallBottomY[wSide] - 8.0f;
                    if (rawY < wallLo) rawY = wallLo;
                }
                if (hmnFtKind == 0x04 && cfg.ledgetechDj == kLtDjSpent && rawY < ledge.y - 20.0f)
                {
                    rawY = ledge.y - 20.0f;
                }
                float hy = clampBlastY(geom, rawY, 36.0f, ledge.y - 44.0f);
                float baseWallX = stageWallXAt(geom, wSide, hy);
                float outerRefX = (outward > 0.0f) ? maxf(ledge.x, baseWallX) : minf(ledge.x, baseWallX);
                float maxWallOut = leftSide ? (outerRefX - geom.blast.left - 24.0f)
                                            : (geom.blast.right - outerRefX - 24.0f);
                if (!geom.blast.valid) maxWallOut = maxOut;
                float wantOut = maxf(minOut, i2f(kSpkPos[spawnMode][0]));
                float outDist = maxWallOut >= minOut ? clampf(wantOut, minOut, minf(50.0f, maxWallOut))
                                                     : maxf(0.0f, maxWallOut);
                float hx = outerRefX + outward * outDist;
                if (cfg.ledgetechTiming == kLtTimeHoldActive)
                {
                    float cpuOut = clampf(8.5f + i2f(cfg.spacingOffset), 5.0f, minf(18.0f, maxOut >= 5.0f ? maxOut : 5.0f));
                    setSpawnPair(out, hx, hy, -outward, ledge.x + outward * cpuOut,
                                 clampBlastY(geom, ledge.y - 6.0f, 36.0f, ledge.y - 36.0f), -outward);
                    out.cpuFalling = true;
                }
                else
                {
                    float maxInward = minf(18.0f, halfW * 0.45f);
                    float inwardOff = clampf(6.0f + i2f(cfg.spacingOffset), 2.5f, maxInward);
                    float cx = clampFloorX(geom, ledge.x - outward * inwardOff, 1.8f);
                    setSpawnPair(out, hx, hy, -outward, cx, ledge.y, outward);
                }
            }
            else
            {
                static const s8 kLtPos[4][2] = {{8, -20}, {12, -36}, {26, -12}, {18, 10}};
                float rawY = ledge.y + i2f(kLtPos[spawnMode][1]);
                if (geom.hasWall[wSide] && spawnMode <= kLtSpawnDeepLow)
                {
                    float wallLo = geom.wallBottomY[wSide] - 8.0f;
                    if (rawY < wallLo) rawY = wallLo;
                }
                if (hmnFtKind == 0x04 && cfg.ledgetechDj == kLtDjSpent && rawY < ledge.y - 20.0f)
                {
                    rawY = ledge.y - 20.0f;
                }
                float hy = clampBlastY(geom, rawY, 36.0f, ledge.y - 44.0f);
                float baseWallX = stageWallXAt(geom, wSide, hy);
                float outerRefX = (outward > 0.0f) ? maxf(ledge.x, baseWallX) : minf(ledge.x, baseWallX);
                float maxWallOut = leftSide ? (outerRefX - geom.blast.left - 24.0f)
                                            : (geom.blast.right - outerRefX - 24.0f);
                if (!geom.blast.valid) maxWallOut = maxOut;
                float wantOut = maxf(minOut, i2f(kLtPos[spawnMode][0]));
                float outDist = maxWallOut >= minOut ? clampf(wantOut, minOut, minf(50.0f, maxWallOut))
                                                     : maxf(0.0f, maxWallOut);
                float maxInward = minf(22.0f, halfW * 0.45f);
                float baseInset = ltCalibInset > 0.5f ? ltCalibInset
                                                      : ledgetechInitialInwardOffset(cpuFtKind, effLtAtk);
                float inwardOff = clampf(baseInset + i2f(cfg.spacingOffset), 1.8f, maxInward);
                float cx = clampFloorX(geom, ledge.x - outward * inwardOff, 1.8f);
                setSpawnPair(out, outerRefX + outward * outDist, hy, -outward, cx, ledge.y, outward);
            }
            out.hmnFalling = true;
            out.hmnRevivalPlat = cfg.ledgetechStart == kLtStartRevival;
            break;
        }

        case kScenarioSlideOff:
        {
            StagePlatform plat;
            u8 effAtk = cfg.slideOffPreset < kSlidePresetCustom ? static_cast<u8>(kSlideAtkUnderUair)
                                                                : cfg.slideOffAttack;
            if (selectPlatform(geom, leftSide, plat))
            {
                out.hasPlatform = true;
                bool rightPlat = 0.5f * (plat.leftX + plat.rightX) >= centerX;
                float edgeX = rightPlat ? plat.leftX : plat.rightX;
                float intoPlat = rightPlat ? 1.0f : -1.0f;
                float platW = plat.rightX - plat.leftX;
                bool onPlat = effAtk == kSlideAtkOnPlatFtilt;
                float edgeDist = minf(clampf(9.0f + i2f(cfg.spacingOffset), 5.0f, 14.0f), platW * 0.45f);
                float hx = edgeX + intoPlat * edgeDist;
                float cx = onPlat
                               ? clampf(hx + intoPlat * minf(9.0f, maxf(5.5f, platW - 6.0f)), plat.leftX + 3.0f,
                                        plat.rightX - 3.0f)
                               : clampFloorX(geom, hx + intoPlat * (effAtk == kSlideAtkUnderFair ? 5.0f : 2.0f), 8.0f);
                bool syncRise = !onPlat && cfg.slideOffStart != kSlideStartTumble;
                float cy = onPlat ? plat.y : (syncRise ? maxf(floorY + 1.5f, plat.y - 25.0f) : floorY);
                setSpawnPair(out, hx, plat.y, intoPlat, cx, cy, -intoPlat);
                if (syncRise)
                {
                    out.cpuFalling = true;
                    out.cpuSlideRise = true;
                    if (cfg.slideOffStart == kSlideStartStanding)
                    {
                        out.hmnSlideLag = true;
                    }
                }
            }
            else
            {
                const LedgeInfo& ledge = leftSide ? geom.leftLedge : geom.rightLedge;
                float inward = ledge.dir;
                float edgeDist = clampf(9.0f + i2f(cfg.spacingOffset), 5.0f, 14.0f);
                setSpawnPair(out, ledge.x + inward * edgeDist, ledge.y, inward,
                             ledge.x + inward * minf(edgeDist + 9.0f, halfW * 0.45f), ledge.y, -inward);
            }
            if (cfg.slideOffStart == kSlideStartKnockdown)
            {
                out.hmnDownWait = true;
            }
            else if (cfg.slideOffStart == kSlideStartTumble)
            {
                out.hmnY += 12.0f;
                out.hmnFalling = true;
                out.hmnTumbleDrop = true;
            }
            break;
        }

        case kScenarioMultiHitSdi:
        {
            u8 rt = (cfg.multiHitMove != kMultiHitAuto && cfg.multiHitMove < kMultiHitMoveCount)
                        ? multiHitMoveToRoutineId(cfg.multiHitMove)
                        : sdiResolveRoutine(cpuFtKind, cfg.sdiRoutine);
            float span = 2.75f;
            if (rt == kSdiRtFoxUthrow)
            {
                span = 2.0f; // 4.0u apart for immediate standing grab
            }
            else if (rt == kSdiRtLucasDairUsm)
            {
                span = 5.0f;
            }
            else if (rt == kSdiRtLucasUsmash || rt == kSdiRtSonicUsm || rt == kSdiRtMkTornado)
            {
                span = 4.25f;
            }
            else if (rt == kSdiRtSquirtleUsm)
            {
                span = 4.5f;
            }
            else if (rt == kSdiRtFoxDrillShine)
            {
                span = 5.75f;
            }
            else if (rt == kSdiRtPeachDsmash)
            {
                span = 3.5f; // 7.0u apart for multi-hit D-Smash
            }
            else if (rt == kSdiRtPikaFair)
            {
                span = 3.5f; // 7.0u apart for short-hop 5-hit F-Air
            }
            else if (rt == kSdiRtNessPkFire)
            {
                span = 6.5f; // 13.0u apart so PK Fire projectile ignites cleanly on P1
            }
            else
            {
                static const u8 kSdiSp2[8] = {12, 15, 11, 10, 14, 11, 21, 11};
                u8 idx = (rt >= kSdiRtNair && rt <= kSdiRtDownB) ? static_cast<u8>(rt - kSdiRtNair) : 3u;
                span = i2fScale(kSdiSp2[idx], 0.25f);
            }
            float effSpan = minf(span, halfW * 0.30f);
            float spawnMid = centerX;
            if (geom.platformCount > 0 && sdiRoutineIsVertical(rt)
                && sdiHasLowPlatformAt(geom, spawnMid, floorY, effSpan))
            {
                static const float kFracs[4] = {-0.35f, 0.35f, -0.55f, 0.55f};
                float minMid = geom.floor.leftX + effSpan + 10.0f;
                float maxMid = geom.floor.rightX - effSpan - 10.0f;
                for (int ci = 0; ci < 4; ci++)
                {
                    float cand = centerX + kFracs[ci] * halfW;
                    if (cand >= minMid && cand <= maxMid && !sdiHasLowPlatformAt(geom, cand, floorY, effSpan))
                    {
                        spawnMid = cand;
                        break;
                    }
                }
            }
            setSymmetricFloor(out, spawnMid, floorY, -dir, effSpan);
            break;
        }

        case kScenarioCrouchCancel:
        {
            // Close Pressure: close-mid (10u, 18u when Dash Attack selected),
            // CPU Dash-In: neutral approach (32u so Dash Attack / crouch-brake connects cleanly without sliding past),
            // Attack vs Grab / CC Cutoff %: midrange (11u).
            static const u8 kCcHalf4[kCcSitCount] = {20, 64, 22, 22};
            float halfSpan = i2fScale(cfg.ccPreset < kCcSitCount ? kCcHalf4[cfg.ccPreset] : 22, 0.25f);
            if (cfg.ccMove == kCcAtkDash && halfSpan < 11.0f)
            {
                halfSpan = 11.0f;
            }
            float maxRatio = (cfg.ccPreset == kCcSitRunUp) ? 0.45f : 0.36f;
            setSymmetricFloor(out, centerX, floorY, -dir, minf(halfSpan, halfW * maxRatio));
            break;
        }

        default:
            break;
        }
        applySpawnVariance(cfg, geom, leftSide, rng, out);
        if (out.valid && geom.blast.valid)
        {
            float minX = geom.blast.left + 24.0f;
            float maxX = geom.blast.right - 24.0f;
            if (minX <= maxX)
            {
                out.hmnX = clampf(out.hmnX, minX, maxX);
                out.cpuX = clampf(out.cpuX, minX, maxX);
            }
            float minY = maxf(geom.blast.bottom + 32.0f, stageLowestFloorY(geom) - 90.0f);
            float maxY = geom.blast.top - 24.0f;
            if (minY <= maxY)
            {
                out.hmnY = clampf(out.hmnY, minY, maxY);
                out.cpuY = clampf(out.cpuY, minY, maxY);
            }
        }
    }

#pragma dont_inline on
    static float randSym(u32& rng, float mag)
    {
        return i2f(static_cast<int>(geomNextRng(rng) % 201u) - 100) * (0.01f * mag);
    }

    static void applySpawnVariance(const ScenarioConfig& cfg, const StageGeometry& geom, bool leftSide, u32& rng,
                                   ScenarioSpawns& out)
    {
        if (!out.valid || cfg.variance == kScenarioVarOff || cfg.variance >= kScenarioVarCount)
        {
            return;
        }
        static const float kScale[kScenarioVarCount] = {0.0f, 1.0f, 2.0f, 3.2f};
        float sc = kScale[cfg.variance];

        if (!out.hasPlatform && !out.hmnFalling && !out.cpuFalling)
        {
            float mid = 0.5f * (out.hmnX + out.cpuX);
            float half = 0.5f * (out.cpuX - out.hmnX);
            float sign = half >= 0.0f ? 1.0f : -1.0f;
            float absHalf = math::absf(half);
            float maxHalf = maxf(4.0f, 0.5f * (geom.floor.rightX - geom.floor.leftX) - 10.0f);
            // SDI Training preserves each routine's exact attacker-victim spacing;
            // Random Spacing shifts only the stage X anchor.
            float newHalf = (cfg.preset == kScenarioMultiHitSdi)
                                ? absHalf
                                : clampf(absHalf + randSym(rng, 1.8f * sc), 3.0f, maxHalf);
            float margin = (cfg.preset == kScenarioMultiHitSdi) ? 10.0f : 8.0f;
            float minMid = geom.floor.leftX + margin + newHalf;
            float maxMid = geom.floor.rightX - margin - newHalf;
            float newMid = minMid <= maxMid ? clampf(mid + randSym(rng, 4.5f * sc), minMid, maxMid) : mid;
            if (cfg.preset == kScenarioMultiHitSdi && geom.platformCount > 0 && geom.floor.valid)
            {
                float floorY = geom.floor.centerY;
                if (sdiHasLowPlatformAt(geom, newMid, floorY, newHalf)
                    && !sdiHasLowPlatformAt(geom, mid, floorY, newHalf))
                {
                    newMid = mid;
                }
            }
            out.hmnX = clampFloorX(geom, newMid - sign * newHalf, margin);
            out.cpuX = clampFloorX(geom, newMid + sign * newHalf, margin);
            float dir = out.cpuX >= out.hmnX ? 1.0f : -1.0f;
            out.hmnLr = dir;
            out.cpuLr = -dir;
        }
        else if (cfg.preset == kScenarioEdgeguard || cfg.preset == kScenarioLedgetech)
        {
            const LedgeInfo& ledge = leftSide ? geom.leftLedge : geom.rightLedge;
            float outward = leftSide ? -1.0f : 1.0f;
            float maxOut = ledgeMaxOut(geom, leftSide, 24.0f);
            float dxOff = randSym(rng, 3.0f * sc);
            float dyOff = randSym(rng, 3.0f * sc);
            float dxOn = randSym(rng, 2.0f * sc);
            if (cfg.preset == kScenarioEdgeguard && cfg.edgeguardRole == kEgRoleOffense)
            {
                float curOut = (out.cpuX - ledge.x) * outward;
                float newOut = maxOut >= 6.0f ? clampf(curOut + dxOff, 6.0f, maxOut) : curOut;
                out.cpuX = ledge.x + outward * newOut;
                out.cpuY = clampBlastY(geom, out.cpuY + dyOff, 36.0f, ledge.y - 44.0f);
                clampEdgeguardHmnVarianceX(geom, out.hmnX, out.hmnY, dxOn, out.hmnX, out.hmnY);
            }
            else
            {
                float curOut = (out.hmnX - ledge.x) * outward;
                float newOut = maxOut >= 6.0f ? clampf(curOut + dxOff, 6.0f, maxOut) : curOut;
                out.hmnX = ledge.x + outward * newOut;
                out.hmnY = clampBlastY(geom, out.hmnY + dyOff, 36.0f, ledge.y - 44.0f);
                out.cpuX = clampFloorX(geom, out.cpuX + dxOn, 1.8f);
            }
        }
        else if (out.hasPlatform)
        {
            float dxFloor = randSym(rng, 2.5f * sc);
            if (cfg.preset == kScenarioTechchase && out.cpuFalling)
            {
                out.hmnX = clampFloorX(geom, out.hmnX + dxFloor, 8.0f);
                out.hmnLr = out.cpuX >= out.hmnX ? 1.0f : -1.0f;
                out.cpuLr = -out.hmnLr;
            }
            else if (cfg.preset == kScenarioShieldDrop
                     || (cfg.preset == kScenarioSlideOff
                         && (cfg.slideOffPreset < kSlidePresetCustom || cfg.slideOffAttack != kSlideAtkOnPlatFtilt)))
            {
                out.cpuX = clampFloorX(geom, out.cpuX + dxFloor, 8.0f);
            }
        }
    }

    static u8 resolveCcRepAttack(u8 situation, u8 attackMode, u32& rng)
    {
        if (situation == kCcSitVsGrab && (geomNextRng(rng) % 100u) < 35u)
        {
            return kCcResGrab;
        }
        switch (attackMode)
        {
        case kCcAtkPokes:
            return static_cast<u8>(geomNextRng(rng) % 3u); // Jab, D-Tilt, F-Tilt
        case kCcAtkDashAir:
            return static_cast<u8>(kCcResDash + (geomNextRng(rng) % 3u)); // Dash, SHFFL Nair, SHFFL Fair
        case kCcAtkFullMix:
            return static_cast<u8>(geomNextRng(rng) % 6u); // Full neutral mix
        case kCcAtkJab:
            return kCcResJab;
        case kCcAtkDTilt:
            return kCcResDTilt;
        case kCcAtkFTilt:
            return kCcResFTilt;
        case kCcAtkDash:
            return kCcResDash;
        case kCcAtkShfflAir:
            return (geomNextRng(rng) & 1u) != 0u ? static_cast<u8>(kCcResShfflFair) : static_cast<u8>(kCcResShfflNair);
        default:
            return kCcResDTilt;
        }
    }

    static void triggerWarp(ScenarioState& st, const ScenarioConfig& cfg, int cpuFtKind, const StageGeometry& geom,
                            const main::Settings& s, ScenarioStepAction& act, bool warpHmn, bool warpCpu,
                            int hmnFtKind = -1, float ltCalibInset = 0.0f)
    {
        st.resolvedMultiHit = resolveMultiHitMove(cfg.multiHitMove, cpuFtKind);
        st.resolvedSdiRoutine = (cfg.multiHitMove != kMultiHitAuto && cfg.multiHitMove < kMultiHitMoveCount)
                                    ? multiHitMoveToRoutineId(cfg.multiHitMove)
                                    : sdiResolveRoutine(cpuFtKind, cfg.sdiRoutine);
        st.resolvedLedgetechAttack = cfg.ledgetechAttack == kLtAtkRandom
                                         ? static_cast<u8>(geomNextRng(st.rng) % 6u)
                                         : cfg.ledgetechAttack;
        st.resolvedShieldDefAtk = cfg.shieldDefAttack == kShieldDefRandom
                                      ? static_cast<u8>(geomNextRng(st.rng) % 5u)
                                      : cfg.shieldDefAttack;
        st.resolvedShieldDropAtk = resolveShieldDropRepAttack(cfg.shieldDropAttack, cfg.shieldDropMixMask, st.rng);
        st.resolvedSlideOffAtk = cfg.slideOffPreset < kSlidePresetCustom
                                     ? static_cast<u8>(kSlideAtkUnderUair)
                                     : (cfg.slideOffAttack == kSlideAtkRandom
                                            ? static_cast<u8>(geomNextRng(st.rng) % 4u)
                                            : cfg.slideOffAttack);
        st.resolvedCcAtk = resolveCcRepAttack(cfg.ccPreset, cfg.ccMove, st.rng);
        st.resolvedSide = resolveScenarioSide(cfg.side, st.altSideToggle, st.rng);
        st.egResolvedCpuGuard = cfg.edgeguardCpuGuard == kEgCpuMix
                                    ? static_cast<u8>(kEgCpuHoldLedge + (geomNextRng(st.rng) % 4u))
                                    : cfg.edgeguardCpuGuard;

        ScenarioConfig resolvedCfg;
        memcpy(&resolvedCfg, &cfg, sizeof(cfg));
        resolvedCfg.side = st.resolvedSide;
        resolvedCfg.ledgetechAttack = st.resolvedLedgetechAttack;
        resolvedCfg.shieldDefAttack = st.resolvedShieldDefAtk;
        resolvedCfg.shieldDropAttack = st.resolvedShieldDropAtk;
        resolvedCfg.slideOffAttack = st.resolvedSlideOffAtk;
        ScenarioSpawns sp;
        computeScenarioSpawnsEx(resolvedCfg, cpuFtKind, st.rng, geom, sp, &st.techCustom, hmnFtKind, &st.egCustomHmn,
                                ltCalibInset);
        if (!sp.valid)
        {
            return;
        }
        st.hasPlatform = sp.hasPlatform;
        st.resolvedPlatformSlot = sp.resolvedPlatformSlot;
        st.resolvedTechPos = sp.resolvedTechPos;
        st.sdPlatY = sp.hmnY;
        st.sdOnPlat = sp.hasPlatform && shieldDropResolvedIsOnPlat(st.resolvedShieldDropAtk);
        if (cfg.preset == kScenarioSlideOff)
        {
            bool leftSide = st.resolvedSide == kScenarioSideLeft;
            StagePlatform plat;
            if (sp.hasPlatform && selectPlatform(geom, leftSide, plat))
            {
                float centerX = 0.5f * (geom.floor.leftX + geom.floor.rightX);
                bool rightPlat = 0.5f * (plat.leftX + plat.rightX) >= centerX;
                st.slideTargetEdgeX = rightPlat ? plat.leftX : plat.rightX;
                st.slideTargetPlatY = plat.y;
                st.slideOutDir = rightPlat ? -1.0f : 1.0f;
                st.slideEdgeDist = math::absf(sp.hmnX - st.slideTargetEdgeX);
            }
            else
            {
                const LedgeInfo& ledge = leftSide ? geom.leftLedge : geom.rightLedge;
                st.slideTargetEdgeX = ledge.x;
                st.slideTargetPlatY = ledge.y;
                st.slideOutDir = -ledge.dir;
                st.slideEdgeDist = math::absf(sp.hmnX - ledge.x);
            }
        }
        st.hmnSpawnX = sp.hmnX;
        st.hmnSpawnY = sp.hmnY;
        st.cpuSpawnX = sp.cpuX;
        st.cpuSpawnY = sp.cpuY;
        st.resetCount++;
        st.pendingReset = false;
        clearCycleTrackers(st);
        if (cfg.preset == kScenarioSlideOff)
        {
            st.slideCuePhase = cfg.slideTimingCue != 0u
                                   ? static_cast<u8>(kSlideCueReady)
                                   : static_cast<u8>(kSlideCueHidden);
            st.slideCueTimer = 0u;
        }
        if (cfg.preset == kScenarioEdgeguard && cfg.edgeguardRole == kEgRoleDefense)
        {
            st.egDefPhase = kEgDefLaunch;
        }
        bool activeCpuScenario = cfg.preset == kScenarioMultiHitSdi || cfg.preset == kScenarioLedgetech
                                 || cfg.preset == kScenarioSlideOff || cfg.preset == kScenarioGrabDefense
                                 || cfg.preset == kScenarioShieldDrop || cfg.preset == kScenarioCrouchCancel
                                 || cfg.preset == kScenarioShieldPressure;
        st.idleGatePending = activeCpuScenario && !sp.hmnRevivalPlat;
        st.idleGateFrames = 0;

        memcpy(&act.spawns, &sp, sizeof(sp));
        act.warpHmn = warpHmn;
        act.warpCpu = warpCpu;
        act.resetComboTrainer = warpCpu || cfg.preset != kScenarioEdgeguard;
        bool varCpu = scenarioVarianceTargetsCpu(cfg.preset, cfg.shieldRole, cfg.grabAction, cfg.edgeguardRole);
        bool allowRandPct = cfg.randomPercent != kScenarioVarOff
                            && cfg.preset != kScenarioShieldPressure && cfg.preset != kScenarioShieldDrop;
        if (warpHmn)
        {
            act.refreshHmnAir = sp.hmnFalling;
            bool egDefSpendDj = cfg.preset == kScenarioEdgeguard && cfg.edgeguardRole == kEgRoleDefense
                                && cfg.edgeguardSetup == kEgSetupSpawn
                                && (cfg.edgeguardDj == kEgDjSpent
                                    || (cfg.edgeguardDj == kEgDjRandom && (geomNextRng(st.rng) & 1u) != 0u));
            act.hmnSpendDj = (cfg.preset == kScenarioLedgetech && cfg.ledgetechDj == kLtDjSpent) || egDefSpendDj;
            act.edgeguardLaunchHmn = cfg.preset == kScenarioEdgeguard && cfg.edgeguardRole == kEgRoleDefense
                                     && cfg.edgeguardSetup == kEgSetupLaunch;
            if (cfg.preset == kScenarioGrabDefense && cfg.grabAction != kGrabActStand)
            {
                act.useExplicitHmnDmg = true;
                if (cfg.grabPctMode == kGrabPctRandom)
                {
                    act.hmnDmg = static_cast<float>(geomNextRng(st.rng) % 80u);
                }
                else
                {
                    static const u8 kGrabTierPcts[3] = {20, 65, 110};
                    u8 ti = (cfg.grabPctMode >= kGrabPctLow20 && cfg.grabPctMode < kGrabPctCount)
                                ? static_cast<u8>(cfg.grabPctMode - 1u)
                                : 0u;
                    float base = i2f(kGrabTierPcts[ti]);
                    act.hmnDmg = allowRandPct
                                     ? applyScenarioPercentVariance(cfg.randomPercent, base, st.rng)
                                     : base;
                }
            }
            else if (cfg.preset == kScenarioCrouchCancel)
            {
                if (cfg.ccPreset == kCcSitCutoffRead)
                {
                    u8 cut = st.ccCutoffValid != 0u ? st.ccCutoffPct : 35u;
                    st.ccCutoffAbove = static_cast<u8>(geomNextRng(st.rng) & 1u);
                    int rolled = 0;
                    if (st.ccCutoffAbove != 0u)
                    {
                        rolled = static_cast<int>(cut) + 5 + static_cast<int>(geomNextRng(st.rng) % 12u);
                    }
                    else
                    {
                        rolled = static_cast<int>(cut) - (4 + static_cast<int>(geomNextRng(st.rng) % 9u));
                    }
                    if (rolled < 0) rolled = 0;
                    if (rolled > 220) rolled = 220;
                    act.useExplicitHmnDmg = true;
                    act.hmnDmg = i2f(rolled);
                }
                else
                {
                    st.ccCutoffAbove = 0u;
                    static const u8 kCcBasePcts[4] = {0, 15, 30, 50};
                    float base = cfg.ccPercent < kCcPctCurrent ? i2f(kCcBasePcts[cfg.ccPercent])
                                                               : i2f(s.general.playerPercent);
                    act.useExplicitHmnDmg = (cfg.ccPercent < kCcPctCurrent) || allowRandPct;
                    act.hmnDmg = allowRandPct ? applyScenarioPercentVariance(cfg.randomPercent, base, st.rng) : base;
                }
            }
            else if (allowRandPct && !varCpu)
            {
                act.useExplicitHmnDmg = true;
                act.hmnDmg = applyScenarioPercentVariance(cfg.randomPercent, i2f(s.general.playerPercent), st.rng);
            }
            st.lastCorrectWritten[0] = sp.hmnFalling ? kCorrectAir : kCorrectGroundCliffStop;
        }
        if (warpCpu)
        {
            act.refreshCpuAir = sp.cpuFalling;
            act.edgeguardLaunchCpu = cfg.preset == kScenarioEdgeguard && cfg.edgeguardRole == kEgRoleOffense
                                     && cfg.edgeguardSetup == kEgSetupLaunch;
            act.cpuDownWait = sp.cpuDownWait;
            if (allowRandPct && varCpu)
            {
                act.useExplicitCpuDmg = true;
                act.cpuDmg = applyScenarioPercentVariance(cfg.randomPercent, i2f(s.cpu.percent), st.rng);
            }
            st.lastCorrectWritten[1] = sp.cpuFalling ? kCorrectAir : kCorrectGroundCliffStop;
        }
    }
#pragma dont_inline reset

#pragma dont_inline on
    static void recordRepTip(ScenarioState& st, bool passed, u8 failReason)
    {
        if (passed)
        {
            st.lastFailReason = kFailNone;
            st.consecutiveSameFail = 0;
            st.activeTipReason = kFailNone;
            st.tipTimer = 0;
            return;
        }
        if (failReason == kFailNone)
        {
            return;
        }
        if (st.lastFailReason == failReason)
        {
            if (st.consecutiveSameFail < 255u) st.consecutiveSameFail++;
        }
        else
        {
            st.lastFailReason = failReason;
            st.consecutiveSameFail = 1u;
        }
        u8 tipThresh = (failReason == kFailSdSpotDodge
                        || (failReason >= kFailSdiNoSdi && failReason <= kFailSdiDir))
                           ? 3u
                           : 2u;
        if (st.consecutiveSameFail >= tipThresh)
        {
            st.activeTipReason = failReason;
            st.tipTimer = kRepeatTipFrames;
        }
    }

    static u8 sdiMinInputsForRoutine(u8 routineId, u8 leniency)
    {
        // Ordered magnitude: 0 = Forgiving, 1 = Normal, 2 = Strict.
        u8 l = leniency < 3 ? leniency : 1u;
        if (routineId == kSdiRtSonicUsm) return 1u; // Hit 1 has 2f hitlag (max 1 SDI shift)
        if (routineId == kSdiRtFoxUthrow)
        {
            static const u8 kFox[3] = {1, 1, 2};
            return kFox[l];
        }
        if (routineId == kSdiRtLucasUsmash || routineId == kSdiRtLucasDairUsm)
        {
            static const u8 kLuc[3] = {1, 2, 3};
            return kLuc[l];
        }
        static const u8 kStd[3] = {1, 1, 2};
        return kStd[l];
    }

    // Matches techniques.cpp::sdiShifted: requires both flick counters reset to
    // 254 alongside a genuine X or Y flick, subtracts moving floor OR ground
    // velocity (never both), and checks > 0.01u displacement.
    static bool scenarioSdiShifted(float rawDx, float rawDy, bool grounded, u8 prevValid, u8 prevFlickX, u8 prevFlickY,
                                   const ScenarioStepInput& in, float& outSdx, float& outSdy)
    {
        static const u8 kFlickReset = 254u;
        static const u8 kSdiFlickWindow = 4u;
        float envDx = in.sdiGroundDx;
        float envDy = in.sdiGroundDy;
        if (in.sdiSampleValid != 0u)
        {
            if (prevValid != 0u)
            {
                bool flickedX = in.sdiFlickNoResetX == 0u
                                || (prevFlickX < kSdiFlickWindow - 1u && in.sdiFlickNoResetX < kSdiFlickWindow);
                bool flickedY = in.sdiFlickNoResetY == 0u
                                || (prevFlickY < kSdiFlickWindow - 1u && in.sdiFlickNoResetY < kSdiFlickWindow);
                if (in.sdiFlickX != kFlickReset || in.sdiFlickY != kFlickReset || (!flickedX && !flickedY))
                {
                    outSdx = 0.0f;
                    outSdy = 0.0f;
                    return false;
                }
            }
            else if (in.sdiFlickX != kFlickReset || in.sdiFlickY != kFlickReset)
            {
                outSdx = 0.0f;
                outSdy = 0.0f;
                return false;
            }
            if (in.sdiTouchDown != 0u)
            {
                if (grounded)
                {
                    envDx = in.sdiFloorDx;
                    envDy = in.sdiFloorDy;
                }
                else if (math::absf(in.sdiFloorDy) > math::absf(in.sdiGroundDy))
                {
                    envDy = in.sdiFloorDy;
                }
            }
        }
        float sdx = rawDx - envDx;
        float sdy = rawDy - envDy;
        if (math::absf(sdx) >= 15.0f || math::absf(sdy) >= 15.0f)
        {
            outSdx = 0.0f;
            outSdy = 0.0f;
            return false;
        }
        outSdx = sdx;
        outSdy = sdy;
        return sdx > 0.01f || sdx < -0.01f || sdy > 0.01f || sdy < -0.01f;
    }

    static inline u8 sdiFailOutcome(u16 inputs)
    {
        return inputs == 0u ? static_cast<u8>(kSdiOutNoSdi) : static_cast<u8>(kSdiOutLowSdi);
    }

    static inline u8 sdiFailReason(u16 inputs)
    {
        return inputs == 0u ? static_cast<u8>(kFailSdiNoSdi) : static_cast<u8>(kFailSdiWeak);
    }

    static u8 classifyLtFailDiagnostic(ScenarioState& st, bool noWallCase)
    {
        u32 contact = st.ltWallContactTick != 0u ? st.ltWallContactTick : st.ltLaunchTick;
        if (contact == 0u) contact = st.ltTick;
        u32 press = st.ltLastGuardTick;
        st.ltFrameInWin = 0u;
        st.ltDeltaFrames = 0;
        if (noWallCase && !st.ltTouchedWall && press != 0u && contact >= press
            && (contact - press) <= kTechWindowFrames && st.ltLockoutLeft == 0u)
        {
            u32 d = contact - press;
            st.ltFrameInWin = static_cast<u8>(d == 0u ? 1u : (d > kTechWindowFrames ? kTechWindowFrames : d));
            return kFailLtNoWall;
        }
        if (st.ltLockoutLeft > 0u)
        {
            return kFailLtLockout;
        }
        if (press == 0u)
        {
            return kFailLtNoPress;
        }
        s32 delta = static_cast<s32>(press) - static_cast<s32>(contact);
        st.ltDeltaFrames = static_cast<s16>(delta < -99 ? -99 : (delta > 99 ? 99 : delta));
        if (delta < -static_cast<s32>(kTechWindowFrames))
        {
            return kFailLtEarly;
        }
        if (delta > 0)
        {
            return kFailLtLate;
        }
        return noWallCase ? kFailLtNoWall : kFailLtLate;
    }

    static void computeLtSuccessFrame(ScenarioState& st)
    {
        u32 contact = st.ltWallContactTick != 0u ? st.ltWallContactTick : st.ltTick;
        u32 press = st.ltLastGuardTick;
        if (press != 0u && contact >= press)
        {
            u32 d = contact - press;
            if (d < 1u) d = 1u;
            if (d > kTechWindowFrames) d = kTechWindowFrames;
            st.ltFrameInWin = static_cast<u8>(d);
        }
        else
        {
            st.ltFrameInWin = 1u;
        }
    }

    static void finishLtPass(ScenarioState& st, u8 outcome, u8 jumpWatch)
    {
        st.ltPhase = kLtGradedPass;
        st.ltOutcome = outcome;
        st.ltDispSdiCount = st.ltSdiCount;
        st.ltJumpWatch = jumpWatch;
        computeLtSuccessFrame(st);
        if (!st.sawWallTech) { st.sawWallTech = true; st.completionCount++; }
        st.graceFrames = 0;
        recordRepTip(st, true, kFailNone);
    }

    static void finishSdiRep(ScenarioState& st, u8 outcome, bool pass, u8 failReason, u8 minIn)
    {
        st.sdiPhase = kSdiGraded;
        st.sdiOutcome = outcome;
        if (pass)
        {
            st.sdiEscaped = true;
            st.completionCount++;
        }
        // Freeze Panel B snapshot atomically on rep completion (zero mid-rep churn).
        st.sdiDispHitCount = st.sdiHitCount;
        st.sdiDispHitlagFrames = st.sdiHitlagFrames;
        st.sdiDispX = st.sdiLiveDispX;
        st.sdiDispY = st.sdiLiveDispY;
        memcpy(st.sdiDispHits, st.sdiHits, sizeof(st.sdiDispHits));
        st.sdiDispHitRecCount = st.sdiHitRecCount;
        st.sdiDispTotalInputs = st.sdiTotalInputs;
        st.sdiDispTotalPossible = st.sdiTotalPossible;
        st.sdiDispOutcome = outcome;
        st.sdiDispMinInputs = minIn;
        st.sdiDispEscaped = st.sdiEscaped;
        recordRepTip(st, pass, failReason);
    }

    static void finishSdiWhiff(ScenarioState& st, u16& graceLim)
    {
        st.sdiPhase = kSdiWhiffed;
        st.sdiOutcome = kSdiOutWhiffed;
        st.repNoContest = true;
        st.sdiNoContest = true;
        st.sdiDispHitCount = 0u;
        st.sdiDispHitlagFrames = 0u;
        st.sdiDispX = 0.0f;
        st.sdiDispY = 0.0f;
        memset(st.sdiDispHits, 0, sizeof(st.sdiDispHits));
        st.sdiDispHitRecCount = 0u;
        st.sdiDispTotalInputs = 0u;
        st.sdiDispTotalPossible = 0u;
        st.sdiDispOutcome = kSdiOutWhiffed;
        st.sdiDispMinInputs = 0u;
        st.sdiDispEscaped = false;
        graceLim = kSdiWhiffGraceFrames;
    }

    static void stepLedgetechCase(ScenarioState& st, const ScenarioConfig& cfg, const ScenarioStepInput& in,
                                  bool hmnFree, bool hmnDanger, bool cpuDanger, bool autoReset, u16 specGrace,
                                  u16& graceLim, bool& wantReset)
    {
        st.ltTick++;
        if (st.ltJumpWatch > 0u && !in.hmnDamageHitlag)
        {
            st.ltJumpWatch--;
        }

        const u32 kGuardBit = 1u << 3;
        bool guardNow = ((in.hmnButtons | in.hmnTriggerButtons) & kGuardBit) != 0u;
        bool engineTechEdge = in.hmnTechValid != 0u && in.hmnTechCount == 0u
                              && (st.ltPrevTechCount > 0u || !st.havePrev);
        if ((guardNow && !st.ltPrevGuardHeld) || engineTechEdge)
        {
            if (in.hmnTechValid != 0u)
            {
                if (in.hmnTechPrev < 40u)
                {
                    st.ltLockoutLeft = static_cast<u8>(40u - in.hmnTechPrev);
                    st.ltPrevGuardTick = st.ltLastGuardTick;
                }
                else
                {
                    st.ltPrevGuardTick = st.ltLastGuardTick;
                    st.ltLastGuardTick = st.ltTick != 0u ? st.ltTick : 1u;
                    st.ltLockoutLeft = 0u;
                }
            }
            else
            {
                u32 guardDelta = st.ltTick - st.ltLastGuardTick;
                if (st.ltLastGuardTick != 0u && guardDelta < kTechLockoutFrames)
                {
                    st.ltLockoutLeft = static_cast<u8>(kTechLockoutFrames - guardDelta);
                    st.ltPrevGuardTick = st.ltLastGuardTick;
                }
                else
                {
                    st.ltPrevGuardTick = st.ltLastGuardTick;
                    st.ltLastGuardTick = st.ltTick != 0u ? st.ltTick : 1u;
                    st.ltLockoutLeft = 0u;
                }
            }
        }
        else if (st.ltLockoutLeft > 0u && st.ltPhase == kLtApproach)
        {
            if (in.hmnTechValid != 0u && in.hmnTechCount >= 40u)
            {
                st.ltLockoutLeft = 0u;
            }
            else
            {
                st.ltLockoutLeft--;
            }
        }
        st.ltPrevGuardHeld = guardNow;
        if (in.hmnTechValid != 0u)
        {
            st.ltPrevTechCount = in.hmnTechCount;
        }

        bool hmnInDamageLag = in.hmnHitlag > 0 && in.hmnDamageHitlag;
        if (hmnInDamageLag && st.ltPhase != kLtHitTaken && st.ltPhase != kLtGradedPass && st.ltPhase != kLtGradedFail)
        {
            st.ltPhase = kLtHitTaken;
            st.ltHitStartTick = st.ltTick;
            st.ltTouchedWall = false;
            st.ltWallContactTick = 0u;
            st.ltLaunchTick = 0u;
            st.ltSdiCount = 0u;
            st.sdiPrevX = in.hmnX;
            st.sdiPrevY = in.hmnY;
            st.sdiPrevFlickX = in.sdiFlickX;
            st.sdiPrevFlickY = in.sdiFlickY;
            st.sdiPrevSampleValid = in.sdiSampleValid;
            st.repNoContest = false;
        }
        else if (hmnInDamageLag && st.ltPhase == kLtHitTaken)
        {
            float sdx = 0.0f, sdy = 0.0f;
            if (scenarioSdiShifted(in.hmnX - st.sdiPrevX, in.hmnY - st.sdiPrevY, !in.hmnAir,
                                   st.sdiPrevSampleValid, st.sdiPrevFlickX, st.sdiPrevFlickY, in, sdx, sdy)
                && st.ltSdiCount < 255u)
            {
                st.ltSdiCount++;
            }
            st.sdiPrevX = in.hmnX;
            st.sdiPrevY = in.hmnY;
            st.sdiPrevFlickX = in.sdiFlickX;
            st.sdiPrevFlickY = in.sdiFlickY;
            st.sdiPrevSampleValid = in.sdiSampleValid;
        }
        bool leftSide = st.resolvedSide == kScenarioSideLeft;
        int wSide = leftSide ? 0 : 1;
        float wallX = stageWallXAt(in.geom, wSide, in.hmnY);
        float inwardWallDir = leftSide ? 1.0f : -1.0f;
        if (hmnInDamageLag && !st.ltTouchedWall)
        {
            bool yInWall = !in.geom.hasWall[wSide] || in.hmnY >= in.geom.wallBottomY[wSide] - 6.0f;
            bool nearWall = in.geom.hasLedges && yInWall && math::absf(in.hmnX - wallX) <= 9.0f;
            bool sdiInFlick = nearWall && in.sdiSampleValid != 0u && in.sdiFlickNoResetX < 4u
                              && (in.hmnStickX * inwardWallDir) >= 0.70f;
            if (in.hmnTouchWall || sdiInFlick)
            {
                st.ltWallContactTick = st.ltTick;
                st.ltTouchedWall = true;
            }
        }
        if (st.ltPhase == kLtHitTaken && st.prevHmnHitlag > 0 && in.hmnHitlag == 0 && st.ltLaunchTick == 0u)
        {
            st.ltLaunchTick = st.ltTick;
        }
        if (st.ltPhase == kLtHitTaken && in.hmnTouchWall && !st.ltTouchedWall)
        {
            st.ltWallContactTick = st.ltTick;
            st.ltTouchedWall = true;
        }

        const bool graded = st.ltPhase == kLtGradedPass || st.ltPhase == kLtGradedFail;
        if (in.hmnStatus == game::kStatusPassiveWallJump)
        {
            if (st.ltPhase == kLtGradedPass && st.ltOutcome == kLtOutWallTech && st.ltJumpWatch > 0u)
            {
                st.ltOutcome = kLtOutWallJumpTech;
                st.ltJumpWatch = 0u;
            }
            else if (!graded)
            {
                finishLtPass(st, kLtOutWallJumpTech, 0u);
            }
        }
        else if (in.hmnStatus == game::kStatusPassiveWall)
        {
            if (!graded) finishLtPass(st, kLtOutWallTech, kWallJumpWatchFrames);
        }
        else if (in.hmnStatus == game::kStatusPassiveCeil)
        {
            if (!graded) finishLtPass(st, kLtOutCeilTech, 0u);
        }
        else if (!graded && in.hmnStatus == game::kStatusDamageFlyReflectLr)
        {
            st.ltPhase = kLtGradedFail;
            if (st.ltWallContactTick == 0u) st.ltWallContactTick = st.ltTick;
            st.ltTouchedWall = true;
            st.ltOutcome = kLtOutWallBounce;
            st.graceFrames = 0;
            recordRepTip(st, false, classifyLtFailDiagnostic(st, false));
        }
        else if (!graded && st.ltPhase == kLtHitTaken
                 && (in.hmnStatus == game::kStatusPassive || in.hmnStatus == game::kStatusPassiveFb))
        {
            st.ltPhase = kLtGradedFail;
            st.ltOutcome = kLtOutGroundTech;
            st.graceFrames = 0;
            recordRepTip(st, false, kFailLtMissedWall);
        }
        else if (!graded && st.ltPhase == kLtHitTaken
                 && (hmnDanger
                     || (in.hmnStatus >= game::kStatusDown && in.hmnStatus <= game::kStatusDownContinue)
                     || (st.ltLaunchTick > 0u
                         && (((st.ltTick - st.ltLaunchTick) >= kNoTechTimeoutFrames && (in.hmnHitstun <= 0 || !in.hmnAir))
                             || (st.ltTick - st.ltLaunchTick) >= kNoTechMaxCapFrames))))
        {
            st.ltPhase = kLtGradedFail;
            st.ltOutcome = kLtOutNoTech;
            st.ltDispSdiCount = st.ltSdiCount;
            st.graceFrames = 0;
            recordRepTip(st, false, classifyLtFailDiagnostic(st, true));
        }

        bool hmnOnStage = st.sinceResetFrames > 6u && !in.hmnAir && in.geom.floor.valid
                          && in.hmnX >= in.geom.floor.leftX && in.hmnX <= in.geom.floor.rightX && hmnFree;
        if (st.ltPhase == kLtGradedPass)
        {
            if (isLedgeStatus(in.hmnStatus) || (hmnOnStage && in.hmnActionable))
            {
                if (++st.ltRecoveryHold >= kLedgetechEarlyRecoveryHold)
                {
                    if (autoReset) wantReset = true;
                    else { st.ltPhase = kLtApproach; st.ltRecoveryHold = 0u; st.graceFrames = 0; st.sawWallTech = false; }
                }
            }
            else st.ltRecoveryHold = 0u;
            if (!wantReset && st.ltPhase == kLtGradedPass)
            {
                if (hmnDanger && autoReset) wantReset = true;
                else
                {
                    graceLim = kLedgetechRecoveryFollowThrough;
                    if (!autoReset && st.graceFrames + 1u >= graceLim)
                    {
                        st.ltPhase = kLtApproach;
                        st.graceFrames = 0;
                        st.sawWallTech = false;
                        st.autoResetRepDone++;
                        graceLim = 0;
                    }
                }
            }
        }
        else if (st.ltPhase == kLtGradedFail)
        {
            if (hmnDanger && autoReset) wantReset = true;
            else
            {
                graceLim = kLedgetechFailGraceFrames;
                if (!autoReset && st.graceFrames + 1u >= graceLim)
                {
                    st.ltPhase = kLtApproach;
                    st.graceFrames = 0;
                    st.autoResetRepDone++;
                    graceLim = 0;
                }
            }
        }
        else if (isLedgeStatus(in.hmnStatus) || hmnOnStage)
        {
            st.ltPhase = kLtNoContest;
            st.ltOutcome = kLtOutNone;
            st.ltDispSdiCount = 0u;
            st.repNoContest = true;
            st.sdiNoContest = true;
            graceLim = specGrace;
            if (!autoReset && st.graceFrames + 1u >= graceLim)
            {
                st.ltPhase = kLtApproach;
                st.repNoContest = false;
                st.graceFrames = 0;
                graceLim = 0;
            }
        }
        else if (autoReset && (hmnDanger || (!ledgetechIsOffstageDair(st.resolvedLedgetechAttack) && cpuDanger)))
        {
            wantReset = true;
        }
    }

    static void stepMultiHitSdiCase(ScenarioState& st, const ScenarioConfig& cfg, const ScenarioStepInput& in,
                                    bool hmnDanger, bool cpuDanger, bool autoReset, u16 specGrace,
                                    u16& graceLim, bool& wantReset, ScenarioStepAction& act)
    {
        const u8 rt = (st.resolvedSdiRoutine != kSdiRtAuto && st.resolvedSdiRoutine < kSdiRtCount)
                          ? st.resolvedSdiRoutine
                          : ((cfg.multiHitMove != kMultiHitAuto && cfg.multiHitMove < kMultiHitMoveCount)
                                 ? multiHitMoveToRoutineId(cfg.multiHitMove)
                                 : sdiResolveRoutine(in.cpuFtKind, cfg.sdiRoutine));
        const bool isSurvUsmashRt = (rt == kSdiRtLucasUsmash || rt == kSdiRtLucasDairUsm || rt == kSdiRtSquirtleUsm);
        const bool isAttackHi4Now = (in.cpuStatus >= game::kStatusAttackHi4Start && in.cpuStatus <= game::kStatusAttackHi4);
        const bool isFoxAirHit = (in.cpuStatus == game::kStatusAttackAir)
                                 || (in.cpuStatus == game::kStatusLandingAttackAir
                                     && st.prevCpuStatus == game::kStatusAttackAir);
        const bool sdiDone = st.sdiPhase == kSdiGraded || st.sdiPhase == kSdiWhiffed;

        // Track single-attack completion so CPU holds idle after finishing its move
        // instead of infinitely re-hitting P1 before hitstun ends.
        if (!sdiDone)
        {
            bool cpuSwinging = false;
            if (rt == kSdiRtFoxUthrow)
            {
                cpuSwinging = (in.cpuStatus == game::kStatusAttackAir || in.cpuStatus == game::kStatusLandingAttackAir);
            }
            else if (rt == kSdiRtLucasDairUsm)
            {
                cpuSwinging = isAttackHi4Now;
            }
            else if (rt == kSdiRtFoxDrillShine)
            {
                cpuSwinging = (in.cpuStatus >= game::kStatusSpecialLw);
            }
            else
            {
                cpuSwinging = (isAttackOrSpecial(in.cpuStatus) && in.cpuStatus != game::kStatusThrow)
                              || in.cpuStatus == game::kStatusLandingAttackAir;
            }
            if (cpuSwinging)
            {
                st.sdiCpuSawAttack = true;
            }
            else if (st.sdiCpuSawAttack && !in.cpuAir && in.cpuActionable && !isCatchStatus(in.cpuStatus)
                     && in.cpuStatus != game::kStatusThrow)
            {
                st.sdiCpuAttackDone = true;
            }
        }

        bool hmnInDamageLag = in.hmnHitlag > 0 && in.hmnDamageHitlag;
        bool dmgUp = st.havePrev && in.hmnDamage > st.sdiPrevDamage + 0.05f;
        bool newHit = !sdiDone && hmnInDamageLag
                      && (!st.prevInDamageHitlag || in.hmnHitlag > st.prevHmnHitlag || in.hmnHitThisFrame || dmgUp);
        if (newHit)
        {
            // Ignore non-U-Air damage hits (e.g. U-Throw lasers) on Fox U-Throw -> U-Air so
            // they never churn Panel B, clear sdiNoContest, or break whiff detection.
            if (rt == kSdiRtFoxUthrow && !isFoxAirHit)
            {
                newHit = false;
            }
        }
        if (newHit)
        {
            if (st.sdiPhase != kSdiTracking)
            {
                st.sdiWhiffFrames = 0u;
                st.repNoContest = false;
                st.sdiNoContest = false;
                st.sdiPhase = kSdiTracking;
            }
            st.sdiHitCount++;
            st.sdiHitlagFrames++;
            u8 poss = in.hmnHitlag > 1 ? static_cast<u8>(in.hmnHitlag - 1) : 0u;
            bool countRecord = true;
            if (rt == kSdiRtFoxUthrow)
            {
                st.sdiUairHits++;
            }
            else if (rt == kSdiRtFoxDrillShine)
            {
                if (in.cpuStatus >= game::kStatusSpecialLw)
                {
                    st.sdiHitByShine = true;
                    countRecord = false;
                }
                else if (isFoxAirHit)
                {
                    st.sdiUairHits++;
                }
            }
            else if (isSurvUsmashRt || rt == kSdiRtSonicUsm)
            {
                if (isAttackHi4Now)
                {
                    st.sdiSawLaunchHit = true;
                }
            }
            if (countRecord)
            {
                st.sdiTotalPossible = static_cast<u16>(st.sdiTotalPossible + poss);
                if (st.sdiHitIdx < 4u)
                {
                    st.sdiHits[st.sdiHitIdx].inputs = 0u;
                    st.sdiHits[st.sdiHitIdx].possible = poss;
                    st.sdiHitRecCount = static_cast<u8>(st.sdiHitIdx + 1u);
                }
                if (st.sdiHitIdx < 255u) st.sdiHitIdx++;
            }
            st.sdiPrevX = in.hmnX;
            st.sdiPrevY = in.hmnY;
            st.sdiPrevFlickX = in.sdiFlickX;
            st.sdiPrevFlickY = in.sdiFlickY;
            st.sdiPrevSampleValid = in.sdiSampleValid;
            st.sdiLaunchFrames = 0u;
            st.graceFrames = 0;
        }
        else if (!sdiDone && hmnInDamageLag && st.sdiPhase == kSdiTracking)
        {
            st.sdiHitlagFrames++;
            bool countLag = (rt != kSdiRtFoxUthrow || st.sdiUairHits > 0u)
                            && (rt != kSdiRtFoxDrillShine || !st.sdiHitByShine);
            float sdx = 0.0f, sdy = 0.0f;
            if (countLag
                && scenarioSdiShifted(in.hmnX - st.sdiPrevX, in.hmnY - st.sdiPrevY, !in.hmnAir,
                                      st.sdiPrevSampleValid, st.sdiPrevFlickX, st.sdiPrevFlickY, in, sdx, sdy))
            {
                st.sdiLiveDispX += sdx;
                st.sdiLiveDispY += sdy;
                if (st.sdiTotalInputs < st.sdiTotalPossible)
                {
                    st.sdiTotalInputs++;
                }
                if (st.sdiHitIdx >= 1u && st.sdiHitIdx <= 4u)
                {
                    SdiHitRecord& rec = st.sdiHits[st.sdiHitIdx - 1u];
                    if (rec.inputs < rec.possible)
                    {
                        rec.inputs++;
                    }
                }
            }
            st.sdiPrevX = in.hmnX;
            st.sdiPrevY = in.hmnY;
            st.sdiPrevFlickX = in.sdiFlickX;
            st.sdiPrevFlickY = in.sdiFlickY;
            st.sdiPrevSampleValid = in.sdiSampleValid;
        }

        if (!sdiDone && !hmnInDamageLag)
        {
            u8 minIn = sdiMinInputsForRoutine(rt, cfg.leniency);
            bool cpuIdle = !in.cpuAir && in.cpuActionable && !isAttackOrSpecial(in.cpuStatus)
                           && !isCatchStatus(in.cpuStatus);
            bool hmnDownOrTech = isDownOrTechStatus(in.hmnStatus);

            if (rt == kSdiRtFoxUthrow)
            {
                if (st.sdiPhase == kSdiTracking)
                {
                    u8 h1In = st.sdiHitRecCount > 0u ? st.sdiHits[0].inputs : 0u;
                    if (st.sdiUairHits >= 2u)
                    {
                        finishSdiRep(st, kSdiOutHit2, false, sdiFailReason(h1In), minIn);
                        graceLim = specGrace;
                    }
                    else if (st.sdiUairHits == 1u)
                    {
                        if (st.sdiLaunchFrames < 255u) st.sdiLaunchFrames++;
                        if ((in.cpuStatus != game::kStatusAttackAir && in.cpuStatus != game::kStatusLandingAttackAir)
                            || in.hmnHitstun == 0 || st.sdiLaunchFrames >= 14u)
                        {
                            bool pass = h1In >= minIn;
                            finishSdiRep(st, pass ? kSdiOutEscaped : sdiFailOutcome(h1In), pass,
                                         pass ? kFailNone : sdiFailReason(h1In), minIn);
                            graceLim = specGrace;
                        }
                    }
                }
                else
                {
                    if (st.sdiCpuSawAttack && in.cpuStatus != game::kStatusAttackAir
                        && in.cpuStatus != game::kStatusLandingAttackAir)
                    {
                        if (++st.sdiWhiffFrames >= 14u)
                        {
                            finishSdiWhiff(st, graceLim);
                        }
                    }
                    else if (!st.sdiCpuSawAttack && st.sinceResetFrames > 35u && cpuIdle && !in.hmnAir
                             && !isCaptureHoldStatus(in.hmnStatus) && in.hmnHitstun == 0 && in.hmnHitlag == 0)
                    {
                        if (++st.sdiWhiffFrames >= 20u)
                        {
                            finishSdiWhiff(st, graceLim);
                        }
                    }
                    else if (st.sinceResetFrames >= kSdiStallCapFrames)
                    {
                        finishSdiWhiff(st, graceLim);
                    }
                    else
                    {
                        st.sdiWhiffFrames = 0u;
                    }
                }
            }
            else if (rt == kSdiRtSonicUsm)
            {
                if (st.sdiPhase == kSdiTracking)
                {
                    if (hmnDanger)
                    {
                        finishSdiRep(st, kSdiOutKo, false, sdiFailReason(st.sdiTotalInputs), minIn);
                        if (autoReset) wantReset = true;
                    }
                    else if (st.sdiHitCount >= 2u)
                    {
                        u8 h1In = st.sdiHitRecCount > 0u ? st.sdiHits[0].inputs : 0u;
                        finishSdiRep(st, kSdiOutHit2, false, sdiFailReason(h1In), minIn);
                        graceLim = specGrace;
                    }
                    else
                    {
                        if (st.sdiLaunchFrames < 255u) st.sdiLaunchFrames++;
                        if ((!isAttackHi4Now || st.sdiLaunchFrames >= 12u)
                            && (in.hmnHitstun == 0 || !isAttackHi4Now || st.sdiLaunchFrames >= 16u))
                        {
                            bool pass = st.sdiTotalInputs >= minIn;
                            finishSdiRep(st, pass ? kSdiOutEscaped : sdiFailOutcome(st.sdiTotalInputs), pass,
                                         pass ? kFailNone : sdiFailReason(st.sdiTotalInputs), minIn);
                            graceLim = specGrace;
                        }
                    }
                }
                else
                {
                    if ((st.sinceResetFrames > 35u && cpuIdle && in.hmnHitstun == 0 && in.hmnHitlag == 0
                         && ++st.sdiWhiffFrames >= 18u)
                        || st.sinceResetFrames >= kSdiStallCapFrames)
                    {
                        finishSdiWhiff(st, graceLim);
                    }
                    else if (!cpuIdle)
                    {
                        st.sdiWhiffFrames = 0u;
                    }
                }
            }
            else if (isSurvUsmashRt)
            {
                if (st.sdiPhase == kSdiTracking)
                {
                    bool launched = st.sdiSawLaunchHit || (st.sdiHitCount > 0u && rt != kSdiRtLucasDairUsm);
                    if (launched)
                    {
                        if (st.sdiLaunchFrames < 255u) st.sdiLaunchFrames++;
                        bool topKo = in.geom.blast.valid && isTumbleStatus(in.hmnStatus)
                                     && in.hmnY > in.geom.blast.top - 14.0f;
                        if (hmnDanger || topKo)
                        {
                            finishSdiRep(st, kSdiOutKo, false, sdiFailReason(st.sdiTotalInputs), minIn);
                            if (autoReset) wantReset = true;
                        }
                        else
                        {
                            bool canGradeSurv = !isAttackHi4Now || st.sdiLaunchFrames >= 10u;
                            bool survived = canGradeSurv
                                            && (((in.hmnHitstun == 0 && !isTumbleStatus(in.hmnStatus)) || hmnDownOrTech)
                                                || (in.hmnVy <= 0.0f && st.sdiLaunchFrames >= 24u
                                                    && (!in.geom.blast.valid || in.hmnY < in.geom.blast.top - 12.0f)));
                            if (survived)
                            {
                                bool pass = st.sdiTotalInputs >= minIn;
                                finishSdiRep(st, pass ? kSdiOutSurvived : sdiFailOutcome(st.sdiTotalInputs), pass,
                                             pass ? kFailNone : sdiFailReason(st.sdiTotalInputs), minIn);
                                graceLim = specGrace;
                            }
                        }
                    }
                    else if ((st.sinceResetFrames > 35u && cpuIdle && in.hmnHitstun == 0 && in.hmnHitlag == 0
                              && ++st.sdiWhiffFrames >= 18u)
                             || st.sinceResetFrames >= kSdiStallCapFrames)
                    {
                        // Player SDI'd out of D-Air confirm so U-Smash missed: clean escape!
                        bool pass = st.sdiTotalInputs >= minIn;
                        finishSdiRep(st, pass ? kSdiOutEscaped : sdiFailOutcome(st.sdiTotalInputs), pass,
                                     pass ? kFailNone : sdiFailReason(st.sdiTotalInputs), minIn);
                        graceLim = specGrace;
                    }
                    else if (!cpuIdle)
                    {
                        st.sdiWhiffFrames = 0u;
                    }
                }
                else
                {
                    if ((st.sinceResetFrames > 35u && cpuIdle && in.hmnHitstun == 0 && in.hmnHitlag == 0
                         && ++st.sdiWhiffFrames >= 18u)
                        || st.sinceResetFrames >= kSdiStallCapFrames)
                    {
                        finishSdiWhiff(st, graceLim);
                    }
                    else if (!cpuIdle)
                    {
                        st.sdiWhiffFrames = 0u;
                    }
                }
            }
            else if (rt == kSdiRtFoxDrillShine)
            {
                if (st.sdiPhase == kSdiTracking)
                {
                    if (st.sdiHitByShine)
                    {
                        finishSdiRep(st, kSdiOutHitShine, false,
                                     st.sdiTotalInputs == 0u ? kFailSdiNoSdi : kFailSdiDir, minIn);
                        graceLim = specGrace;
                    }
                    else if (st.sdiUairHits > 0u)
                    {
                        if (st.sdiLaunchFrames < 255u) st.sdiLaunchFrames++;
                        if (in.cpuStatus != game::kStatusAttackAir && in.cpuStatus != game::kStatusLandingAttackAir
                            && ((in.hmnHitstun == 0 && (in.hmnActionable || hmnDownOrTech)) || st.sdiLaunchFrames >= 24u))
                        {
                            bool pass = st.sdiTotalInputs >= minIn;
                            finishSdiRep(st, pass ? kSdiOutEscaped : sdiFailOutcome(st.sdiTotalInputs), pass,
                                         pass ? kFailNone : sdiFailReason(st.sdiTotalInputs), minIn);
                            graceLim = specGrace;
                        }
                    }
                }
                else
                {
                    if ((st.sinceResetFrames > 45u && cpuIdle && in.hmnHitstun == 0 && in.hmnHitlag == 0
                         && ++st.sdiWhiffFrames >= 20u)
                        || st.sinceResetFrames >= kSdiStallCapFrames)
                    {
                        finishSdiWhiff(st, graceLim);
                    }
                    else if (!cpuIdle)
                    {
                        st.sdiWhiffFrames = 0u;
                    }
                }
            }
            else
            {
                if (st.sdiPhase == kSdiTracking)
                {
                    if (st.sdiLaunchFrames < 255u) st.sdiLaunchFrames++;
                    if (hmnDanger)
                    {
                        finishSdiRep(st, kSdiOutKo, false, sdiFailReason(st.sdiTotalInputs), minIn);
                        if (autoReset) wantReset = true;
                    }
                    else
                    {
                        bool separated = st.sdiTotalInputs >= minIn
                                         && (math::absf(in.hmnX - in.cpuX) > 16.0f || in.hmnY - in.cpuY > 14.0f);
                        bool ended = (in.hmnHitstun == 0 && (in.hmnActionable || hmnDownOrTech))
                                     || (st.sdiCpuAttackDone && st.sdiLaunchFrames >= 24u);
                        if (rt == kSdiRtNessPkFire && st.sdiLaunchFrames < 14u)
                        {
                            separated = false;
                            ended = false;
                        }
                        if (separated || ended)
                        {
                            bool pass = st.sdiTotalInputs >= minIn;
                            finishSdiRep(st, pass ? kSdiOutEscaped : sdiFailOutcome(st.sdiTotalInputs), pass,
                                         pass ? kFailNone : sdiFailReason(st.sdiTotalInputs), minIn);
                            graceLim = specGrace;
                        }
                    }
                }
                else
                {
                    if ((st.sdiCpuAttackDone && in.hmnHitstun == 0 && in.hmnHitlag == 0 && ++st.sdiWhiffFrames >= 18u)
                        || st.sinceResetFrames >= kSdiStallCapFrames)
                    {
                        finishSdiWhiff(st, graceLim);
                    }
                    else if (!st.sdiCpuAttackDone)
                    {
                        st.sdiWhiffFrames = 0u;
                    }
                }
            }
        }
        else if (sdiDone)
        {
            if (hmnDanger && autoReset) wantReset = true;
            else
            {
                graceLim = (st.sdiPhase == kSdiWhiffed) ? kSdiWhiffGraceFrames : specGrace;
                if (!autoReset && st.graceFrames + 1u >= graceLim)
                {
                    clearCycleTrackers(st);
                    st.autoResetRepDone++;
                    if (!st.sdiUserPctOverride)
                    {
                        act.applyHmnPercent = true;
                    }
                    graceLim = 0;
                }
            }
        }
        if (!wantReset && autoReset && (hmnDanger || cpuDanger)) wantReset = true;
    }

    static bool cpuPostAttackGrounded(const ScenarioStepInput& in)
    {
        return !in.cpuAir && !isAttackOrSpecial(in.cpuStatus)
               && in.cpuStatus != game::kStatusLandingAttackAir
               && in.cpuStatus != game::kStatusDownStandAttack
               && in.cpuActionable && in.cpuHitstun == 0 && in.cpuHitlag == 0;
    }

    static bool cpuHitOrGrabbed(const ScenarioStepInput& in)
    {
        return in.cpuHitstun > 0 || isCaptureHoldStatus(in.cpuStatus)
               || (in.cpuStatus >= game::kStatusDamage && in.cpuStatus <= game::kStatusDamageFall);
    }

    static bool hmnHitOrGrabbed(const ScenarioStepInput& in)
    {
        return in.hmnHitstun > 0 || (in.hmnDamageHitlag && in.hmnHitlag > 0)
               || isCaptureHoldStatus(in.hmnStatus)
               || (in.hmnStatus >= game::kStatusDamage && in.hmnStatus <= game::kStatusDamageFall);
    }

    static bool isDefensiveOosStatus(int s)
    {
        return (s >= 0x1E && s <= 0x21) || s == game::kStatusLandingFallSpecial;
    }

    static bool tickPunishFlash(const ScenarioStepInput& in, u8& actFrames, bool& flashed, ScenarioStepAction& act)
    {
        if (!cpuPostAttackGrounded(in)) return false;
        if (actFrames < 99u) actFrames++;
        if (actFrames == 1u && !flashed)
        {
            flashed = true;
            act.techFlashCpu = true;
        }
        return true;
    }

    static void freezeOffenseSnapshot(ScenarioState& st, u8 outcome, u8 gapVal, bool hasGap, u8 feelBeat)
    {
        st.spOffPhase = kSpOffResolved;
        st.spOffResolveTimer = feelBeat;
        st.spOffResult = outcome;
        st.spOffDispGap = gapVal;
        st.spOffDispHasGap = hasGap;
        st.spOffDispAdv = st.spOffLastAdv;
        st.spOffDispHasAdv = st.spOffHasAdv;
        st.spOffDispString = st.spOffStringHits;
        if (st.spOffStringHits > st.spOffBestString)
        {
            st.spOffBestString = st.spOffStringHits;
        }
    }

    static void stepShieldPressureOffense(ScenarioState& st, const ScenarioStepInput& in,
                                          bool hmnFree, bool cpuFree, bool autoReset, bool& wantReset)
    {
        const bool cpuBlocked = in.cpuStatus == game::kStatusGuardDamage || in.cpuShieldStun > 0;
        const bool risingBlock = cpuBlocked && !st.prevCpuGuardDamage;
        st.prevCpuGuardDamage = cpuBlocked;

        switch (st.spOffPhase)
        {
        case kSpOffReady:
            if (isShieldBreakStatus(in.cpuStatus))
            {
                st.completionCount++;
                recordRepTip(st, true, kFailNone);
                freezeOffenseSnapshot(st, kSpOffOutShieldBreak, 0u, false, 30u);
                break;
            }
            if (cpuHitOrGrabbed(in))
            {
                st.completionCount++;
                recordRepTip(st, true, kFailNone);
                freezeOffenseSnapshot(st, kSpOffOutStuffed, 0u, false, 22u);
                break;
            }
            if (risingBlock)
            {
                st.shieldHitCount++;
                st.spOffPhase = kSpOffPressure;
                st.spOffStringHits = 1u;
                st.spOffCpuGapFrames = 0u;
                st.spOffLastGap = 0u;
                st.spOffHasGap = false;
                st.spOffLastAdv = 0;
                st.spOffHasAdv = false;
                st.spOffInStun = true;
                st.spOffCpuActedOos = false;
                st.spOffCpuDefOos = false;
                st.spOffIdleFrames = 0u;
                st.spOffPressureTimer = 0u;
                st.spOffResolveTimer = 0u;
                if (in.lastAdvShield != 0u && in.lastAdvFrame != st.spOffSeenAdvFrame)
                {
                    st.spOffSeenAdvFrame = in.lastAdvFrame;
                    st.spOffLastAdv = in.lastAdvValue;
                    st.spOffHasAdv = true;
                }
            }
            else if (in.lastAdvShield != 0u)
            {
                // Ignore stale pre-rep advantage from a previous exchange.
                st.spOffSeenAdvFrame = in.lastAdvFrame;
            }
            break;

        case kSpOffPressure:
        {
            if (in.lastAdvShield != 0u
                && (in.lastAdvFrame != st.spOffSeenAdvFrame
                    || (st.spOffHasAdv && in.lastAdvValue != st.spOffLastAdv)))
            {
                st.spOffSeenAdvFrame = in.lastAdvFrame;
                st.spOffLastAdv = in.lastAdvValue;
                st.spOffHasAdv = true;
            }
            if (risingBlock)
            {
                st.shieldHitCount++;
                if (st.spOffStringHits < 65535u) st.spOffStringHits++;
                if (!st.spOffInStun)
                {
                    st.spOffLastGap = st.spOffCpuGapFrames;
                    st.spOffHasGap = true;
                }
                st.spOffCpuGapFrames = 0u;
                st.spOffInStun = true;
                st.spOffIdleFrames = 0u;
            }
            else if (cpuBlocked)
            {
                st.spOffInStun = true;
                st.spOffIdleFrames = 0u;
            }
            else
            {
                if (st.spOffInStun)
                {
                    st.spOffInStun = false;
                    st.spOffCpuGapFrames = 0u;
                }
                bool cpuOosOffensive = isAttackOrSpecial(in.cpuStatus) || isCatchStatus(in.cpuStatus);
                bool cpuOosDefensive = isDefensiveOosStatus(in.cpuStatus);
                if (cpuOosOffensive)
                {
                    st.spOffCpuActedOos = true;
                    st.spOffCpuDefOos = false;
                }
                else if (cpuOosDefensive && !st.spOffCpuActedOos)
                {
                    st.spOffCpuDefOos = true;
                }
                else if (!st.spOffCpuActedOos
                         && (in.cpuStatus == game::kStatusJumpSquat || in.cpuStatus == game::kStatusJump))
                {
                    // Jump out of shield may transition into SH Nair/Bair (offensive) or wavedash/jump-out (defensive).
                    st.spOffCpuDefOos = true;
                }
                if (in.cpuActionable || cpuOosOffensive || cpuOosDefensive
                    || in.cpuStatus == game::kStatusJumpSquat || in.cpuStatus == game::kStatusJump
                    || in.cpuStatus == game::kStatusGuardOff)
                {
                    if (st.spOffCpuGapFrames < 99u) st.spOffCpuGapFrames++;
                }
            }

            // Hard terminal transitions into kSpOffResolved (strict bounded feel beat -> reset,
            // ignoring extra follow-up combo/knockdown drag-out!).
            if (isShieldBreakStatus(in.cpuStatus))
            {
                st.completionCount++;
                recordRepTip(st, true, kFailNone);
                freezeOffenseSnapshot(st, kSpOffOutShieldBreak, st.spOffLastGap, st.spOffHasGap, 30u);
                break;
            }
            if (cpuHitOrGrabbed(in))
            {
                st.completionCount++;
                recordRepTip(st, true, kFailNone);
                freezeOffenseSnapshot(st, kSpOffOutStuffed, st.spOffLastGap, st.spOffHasGap, 22u);
                break;
            }
            if (hmnHitOrGrabbed(in))
            {
                st.oosPunishCount++;
                bool hasLethalGap = !st.spOffInStun || st.spOffHasGap;
                u8 lethalGap = !st.spOffInStun ? st.spOffCpuGapFrames : st.spOffLastGap;
                freezeOffenseSnapshot(st, kSpOffOutPunished, lethalGap, hasLethalGap, 26u);
                break;
            }

            if (!cpuBlocked && st.spOffPressureTimer < 255u)
            {
                st.spOffPressureTimer++;
            }
            else if (cpuBlocked)
            {
                st.spOffPressureTimer = 0u;
            }
            bool cpuOosBusy = isAttackOrSpecial(in.cpuStatus) || isCatchStatus(in.cpuStatus)
                              || isDefensiveOosStatus(in.cpuStatus)
                              || in.cpuStatus == game::kStatusJumpSquat || in.cpuStatus == game::kStatusJump
                              || in.cpuStatus == game::kStatusFall || in.cpuStatus == game::kStatusFallAerial
                              || in.cpuStatus == game::kStatusFallSpecial
                              || (in.cpuStatus >= game::kStatusLanding && in.cpuStatus <= game::kStatusLandingFallSpecial);
            bool cpuGroundedFree = cpuFree && !in.cpuAir;
            if (!cpuBlocked && !cpuOosBusy && cpuGroundedFree)
            {
                if (st.spOffIdleFrames < 255u) st.spOffIdleFrames++;
            }
            else
            {
                st.spOffIdleFrames = 0u;
            }

            if (st.spOffCpuActedOos && !cpuOosBusy && cpuGroundedFree && st.spOffIdleFrames >= 6u)
            {
                bool crossedUp = ((in.hmnX - in.cpuX) * in.cpuLr) < 0.0f;
                st.completionCount++;
                recordRepTip(st, true, kFailNone);
                freezeOffenseSnapshot(st, crossedUp ? kSpOffOutCrossUp : kSpOffOutSafe,
                                      st.spOffLastGap, st.spOffHasGap, 18u);
                break;
            }
            if (st.spOffCpuDefOos && !st.spOffCpuActedOos && !cpuOosBusy && cpuGroundedFree && st.spOffIdleFrames >= 6u)
            {
                freezeOffenseSnapshot(st, kSpOffOutEscaped, st.spOffLastGap, st.spOffHasGap, 18u);
                break;
            }
            if ((!cpuBlocked && hmnFree && cpuGroundedFree && st.spOffIdleFrames >= 35u)
                || st.spOffPressureTimer >= 150u)
            {
                freezeOffenseSnapshot(st, kSpOffOutDisengaged, st.spOffLastGap, st.spOffHasGap, 18u);
                break;
            }
            break;
        }

        case kSpOffResolved:
            if (in.lastAdvShield != 0u
                && (in.lastAdvFrame != st.spOffSeenAdvFrame
                    || (st.spOffHasAdv && in.lastAdvValue != st.spOffLastAdv)))
            {
                bool sameHit = (in.lastAdvFrame == st.spOffSeenAdvFrame);
                st.spOffSeenAdvFrame = in.lastAdvFrame;
                st.spOffLastAdv = in.lastAdvValue;
                st.spOffHasAdv = true;
                if (!st.spOffDispHasAdv || sameHit)
                {
                    st.spOffDispAdv = in.lastAdvValue;
                    st.spOffDispHasAdv = true;
                }
            }
            if (st.spOffResolveTimer > 0u)
            {
                st.spOffResolveTimer--;
            }
            if (st.spOffResolveTimer == 0u)
            {
                if (autoReset)
                {
                    wantReset = true;
                }
                else
                {
                    st.spOffPhase = kSpOffReady;
                }
            }
            break;

        default:
            st.spOffPhase = kSpOffReady;
            break;
        }
    }

    static void stepShieldPressureDefense(ScenarioState& st, const ScenarioConfig& cfg, const ScenarioStepInput& in,
                                          bool hmnFree, bool cpuFree, bool autoReset, bool& wantReset,
                                          ScenarioStepAction& act)
    {
        const bool hmnHoldingShield = in.hmnStatus == game::kStatusGuardOn || in.hmnStatus == game::kStatusGuard
                                      || in.hmnStatus == game::kStatusGuardDamage;
        const bool hmnBlocked = in.hmnStatus == game::kStatusGuardDamage || in.hmnShieldStun > 0;
        const bool risingBlock = hmnBlocked && !st.prevCpuGuardDamage;
        st.prevCpuGuardDamage = hmnBlocked;

        switch (st.spDefPhase)
        {
        case kSpDefWaitShield:
            st.spDefFlashed = false;
            st.spDefCpuActFrames = 0u;
            if (hmnHoldingShield && !st.idleGatePending)
            {
                st.spDefPhase = kSpDefWindup;
                st.spDefTimer = cfg.shieldDefRandomDelay != 0u
                                    ? static_cast<u8>(8u + (geomNextRng(st.rng) % 29u))
                                    : 10u;
            }
            break;

        case kSpDefWindup:
            if (!hmnHoldingShield)
            {
                st.spDefPhase = kSpDefWaitShield;
                st.spDefTimer = 0u;
                break;
            }
            if (st.spDefTimer > 0u)
            {
                st.spDefTimer--;
            }
            if (st.spDefTimer == 0u)
            {
                st.spDefPhase = kSpDefAttack;
                st.spDefTimer = 0u;
            }
            break;

        case kSpDefAttack:
            if (risingBlock || hmnBlocked)
            {
                st.shieldHitCount++;
                st.oosLastResult = kOosOutBlocked;
                st.spDefPhase = kSpDefPunishWin;
                st.spDefActOosFrames = 0u;
                st.spDefActedFrame = 0u;
                st.spDefStunEnded = false;
                st.spDefFlashed = false;
                st.spDefCpuActFrames = 0u;
                st.spDefTimer = 0u;
                break;
            }
            if (cpuHitOrGrabbed(in))
            {
                st.oosPunishCount++;
                st.completionCount++;
                st.oosLastResult = kOosOutPunished;
                st.oosActFrame = 1u;
                if (st.scenarioStreak < 65535u) st.scenarioStreak++;
                if (st.scenarioStreak > st.scenarioBest) st.scenarioBest = st.scenarioStreak;
                recordRepTip(st, true, kFailNone);
                st.spDefPhase = kSpDefResolved;
                st.spDefTimer = 20u;
                break;
            }
            if (hmnHitOrGrabbed(in))
            {
                st.oosLastResult = kOosOutHit;
                st.scenarioStreak = 0;
                st.spDefPhase = kSpDefResolved;
                st.spDefTimer = 24u;
                break;
            }
            if (st.spDefTimer < 255u) st.spDefTimer++;
            if (st.spDefTimer >= 110u && ((cpuFree && hmnFree && !isAttackOrSpecial(in.cpuStatus)) || st.spDefTimer >= 180u))
            {
                if (autoReset) wantReset = true;
                else
                {
                    st.spDefPhase = kSpDefWaitShield;
                    st.spDefTimer = 0u;
                    if (st.resolvedShieldDefAtk == kShieldDefGetup && !isDeadOrStandby(in.cpuStatus))
                    {
                        act.warpCpu = true;
                        act.cpuDownWait = true;
                        act.spawns.cpuX = st.cpuSpawnX;
                        act.spawns.cpuY = st.cpuSpawnY;
                        act.spawns.cpuLr = in.cpuLr != 0.0f ? in.cpuLr : -1.0f;
                    }
                }
            }
            break;

        case kSpDefPunishWin:
        {
            if (hmnHitOrGrabbed(in) || isShieldBreakStatus(in.hmnStatus))
            {
                st.oosLastResult = kOosOutHit;
                st.scenarioStreak = 0;
                st.spDefPhase = kSpDefResolved;
                st.spDefTimer = 24u;
                break;
            }
            if (hmnBlocked)
            {
                st.spDefStunEnded = false;
                st.spDefActOosFrames = 0u;
                st.spDefActedFrame = 0u;
                st.spDefTimer = 0u;
            }
            else
            {
                st.spDefStunEnded = true;
                if (st.spDefTimer < 255u) st.spDefTimer++;
                if (st.spDefActedFrame == 0u)
                {
                    if (st.spDefActOosFrames < 99u) st.spDefActOosFrames++;
                    if (!isGuardStatus(in.hmnStatus))
                    {
                        st.spDefActedFrame = st.spDefActOosFrames;
                    }
                }
            }

            if (cpuHitOrGrabbed(in))
            {
                if (!st.spDefFlashed)
                {
                    st.oosPunishCount++;
                    st.completionCount++;
                    st.oosLastResult = kOosOutPunished;
                    st.oosActFrame = st.spDefActedFrame > 0u ? st.spDefActedFrame : 1u;
                    if (st.scenarioStreak < 65535u) st.scenarioStreak++;
                    if (st.scenarioStreak > st.scenarioBest) st.scenarioBest = st.scenarioStreak;
                    recordRepTip(st, true, kFailNone);
                    st.spDefPhase = kSpDefResolved;
                    st.spDefTimer = 20u;
                }
                else
                {
                    st.oosLastResult = kOosOutLate;
                    st.oosLateFrames = st.spDefCpuActFrames > 0u ? st.spDefCpuActFrames : 1u;
                    st.scenarioStreak = 0;
                    recordRepTip(st, false, kFailOosLate);
                    st.spDefPhase = kSpDefResolved;
                    st.spDefTimer = 22u;
                }
                break;
            }

            if (tickPunishFlash(in, st.spDefCpuActFrames, st.spDefFlashed, act))
            {
                bool hmnSwung = isAttackOrSpecial(in.hmnStatus) || isCatchStatus(in.hmnStatus);
                if (st.spDefFlashed && hmnSwung)
                {
                    st.oosLastResult = kOosOutLate;
                    st.oosLateFrames = st.spDefCpuActFrames > 0u ? st.spDefCpuActFrames : 1u;
                    st.scenarioStreak = 0;
                    recordRepTip(st, false, kFailOosLate);
                    st.spDefPhase = kSpDefResolved;
                    st.spDefTimer = 22u;
                    break;
                }
                if (st.spDefFlashed && st.spDefCpuActFrames >= 24u)
                {
                    st.oosLastResult = kOosOutBlocked;
                    st.scenarioStreak = 0;
                    st.spDefPhase = kSpDefResolved;
                    st.spDefTimer = 15u;
                    break;
                }
            }
            if (st.spDefTimer >= 90u)
            {
                st.oosLastResult = kOosOutBlocked;
                st.scenarioStreak = 0;
                st.spDefPhase = kSpDefResolved;
                st.spDefTimer = 15u;
            }
            break;
        }

        case kSpDefResolved:
            if (st.spDefTimer > 0u)
            {
                st.spDefTimer--;
            }
            if (st.spDefTimer == 0u)
            {
                st.spDefFlashed = false;
                st.spDefCpuActFrames = 0u;
                if (autoReset)
                {
                    wantReset = true;
                }
                else
                {
                    st.spDefPhase = kSpDefWaitShield;
                    if (st.resolvedShieldDefAtk == kShieldDefGetup && !isDeadOrStandby(in.cpuStatus)
                        && in.cpuStatus != 0x4D && in.cpuStatus != 0x4E && in.cpuStatus != 0x50)
                    {
                        act.warpCpu = true;
                        act.cpuDownWait = true;
                        act.spawns.cpuX = st.cpuSpawnX;
                        act.spawns.cpuY = st.cpuSpawnY;
                        act.spawns.cpuLr = in.cpuLr != 0.0f ? in.cpuLr : -1.0f;
                    }
                }
            }
            break;

        default:
            st.spDefPhase = kSpDefWaitShield;
            break;
        }
    }

    static void stepShieldPressureCase(ScenarioState& st, const ScenarioConfig& cfg, const ScenarioStepInput& in,
                                       bool hmnFree, bool cpuFree, bool autoReset, bool& wantReset,
                                       ScenarioStepAction& act)
    {
        if (cfg.shieldRole == kShieldRoleDefense)
        {
            stepShieldPressureDefense(st, cfg, in, hmnFree, cpuFree, autoReset, wantReset, act);
        }
        else
        {
            stepShieldPressureOffense(st, in, hmnFree, cpuFree, autoReset, wantReset);
        }
    }

    static void stepShieldDropCase(ScenarioState& st, const ScenarioConfig& cfg, const ScenarioStepInput& in,
                                   bool hmnFree, bool autoReset, u16 specGrace, u16& graceLim,
                                   ScenarioStepAction& act)
    {
        bool blocked = in.hmnStatus == game::kStatusGuardDamage || in.hmnShieldStun > 0;
        if (blocked) { st.sdBlockedHit = true; st.sdSinceStunFrames = 0; }
        else if (st.sdBlockedHit && st.sdPhase == kSdWaitShield && st.sdSinceStunFrames < 99u) st.sdSinceStunFrames++;

        // Explicit CPU post-landing shield punish phase machine (24f window -> flash intangible).
        const bool sdCpuActive = st.resolvedShieldDropAtk != kSdResOff;
        if (sdCpuActive)
        {
            if (st.sdCpuPunishPhase == kSdCpuIdle && isAttackOrSpecial(in.cpuStatus))
            {
                st.sdCpuPunishPhase = kSdCpuSwung;
            }
            if (st.sdCpuPunishPhase == kSdCpuPunished && st.sdPhase == kSdWaitShield
                && !cpuHitOrGrabbed(in) && cpuPostAttackGrounded(in))
            {
                st.sdCpuPunishPhase = kSdCpuIdle;
            }
            if (st.sdCpuPunishPhase != kSdCpuIdle && st.sdCpuPunishPhase != kSdCpuPunished && cpuHitOrGrabbed(in))
            {
                st.sdCpuPunishPhase = kSdCpuPunished;
                st.sdPunishFrames = 0u;
            }
            else if (st.sdCpuPunishPhase == kSdCpuSwung && cpuPostAttackGrounded(in))
            {
                st.sdCpuPunishPhase = kSdCpuWindow;
                st.sdPunishFrames = 24u;
            }
            else if (st.sdCpuPunishPhase == kSdCpuWindow)
            {
                if (st.sdPunishFrames > 0u) st.sdPunishFrames--;
                else
                {
                    bool flashed = false;
                    tickPunishFlash(in, st.sdCpuActFrames, flashed, act);
                    if (flashed) st.sdCpuPunishPhase = kSdCpuFlashed;
                }
            }
            else if (st.sdCpuPunishPhase == kSdCpuFlashed)
            {
                bool flashed = true;
                tickPunishFlash(in, st.sdCpuActFrames, flashed, act);
                if (st.sdPhase == kSdWaitShield && st.sdCpuActFrames >= 35u)
                {
                    // Player never blocked or dropped after CPU swung: release intangibility cleanly.
                    st.sdCpuPunishPhase = kSdCpuIdle;
                    st.sdCpuActFrames = 0u;
                    st.sdBlockedHit = false;
                }
            }
        }

        bool passNow = in.hmnStatus == game::kStatusPass || in.hmnEnteredPass || in.sdDroppedNow;
        bool wasGuard = isGuardStatus(st.prevHmnStatus) || isGuardStatus(in.hmnStatus) || st.sdBlockedHit;
        if (st.sdPhase == kSdWaitShield && wasGuard)
        {
            if (passNow)
            {
                st.sdPhase = kSdResolved;
                st.graceFrames = 0;
                if (st.sdCpuPunishPhase == kSdCpuFlashed && sdCpuActive)
                {
                    st.sdExitKind = kSdExitLate;
                    st.sdLateFrames = st.sdCpuActFrames > 0u ? st.sdCpuActFrames : 1u;
                    recordRepTip(st, false, kFailNone);
                }
                else
                {
                    st.sdExitKind = kSdExitPass;
                    st.sdDropFrames = st.sdBlockedHit ? (st.sdSinceStunFrames > 0u ? st.sdSinceStunFrames : 1u) : 1u;
                    st.sdMethod = in.sdMethod;
                    st.sawShieldDrop = true;
                    st.completionCount++;
                    recordRepTip(st, true, kFailNone);
                }
            }
            else if (in.hmnStatus == game::kStatusEscape)
            {
                st.sdPhase = kSdResolved;
                st.sdExitKind = kSdExitSpotDodge;
                st.graceFrames = 0;
                recordRepTip(st, false, kFailSdSpotDodge);
            }
            else if (in.hmnStatus == game::kStatusEscapeF || in.hmnStatus == game::kStatusEscapeB)
            {
                st.sdPhase = kSdResolved;
                st.sdExitKind = kSdExitRoll;
                st.graceFrames = 0;
                recordRepTip(st, false, kFailNone);
            }
            else if (in.hmnStatus == game::kStatusJumpSquat)
            {
                st.sdPhase = kSdResolved;
                st.sdExitKind = kSdExitJump;
                st.graceFrames = 0;
                recordRepTip(st, false, kFailNone);
            }
            else if (in.hmnStatus == game::kStatusGuardOff && st.sdBlockedHit)
            {
                st.sdPhase = kSdResolved;
                st.sdExitKind = kSdExitGuardOff;
                st.graceFrames = 0;
                recordRepTip(st, false, kFailNone);
            }
            else if (in.hmnStatus == game::kStatusCatch)
            {
                st.sdPhase = kSdResolved;
                st.sdExitKind = kSdExitGrab;
                st.graceFrames = 0;
                recordRepTip(st, false, kFailNone);
            }
            else if (in.hmnStatus == game::kStatusMissFoot || in.hmnEnteredMissFoot
                     || (in.hmnStatus == game::kStatusFall && !passNow && isGuardStatus(st.prevHmnStatus)))
            {
                st.sdPhase = kSdResolved;
                st.sdExitKind = kSdExitSlidOff;
                st.repNoContest = true;
                st.sdiNoContest = true; // Unscored: preserves streak!
                st.graceFrames = 0;
            }
        }
        else if (st.sdPhase == kSdResolved)
        {
            if (st.sdResolveTimer < 255u) st.sdResolveTimer++;
            bool settled = (!in.hmnAir && hmnFree && in.hmnActionable)
                           || isLedgeStatus(in.hmnStatus) || st.sdResolveTimer >= 75u
                           || st.graceFrames > 0;
            if (settled)
            {
                graceLim = (st.sdExitKind == kSdExitPass) ? specGrace : 18u;
                if (!autoReset && st.graceFrames + 1u >= graceLim)
                {
                    st.sdPhase = kSdWaitShield;
                    st.sdCpuPunishPhase = kSdCpuIdle;
                    st.sdBlockedHit = false;
                    st.sdSinceStunFrames = 0u;
                    st.sdPunishFrames = 0u;
                    st.sdCpuActFrames = 0u;
                    st.sdResolveTimer = 0u;
                    st.repNoContest = false;
                    st.graceFrames = 0;
                    st.autoResetRepDone++;
                    graceLim = 0;
                }
            }
        }
    }

    static bool isSlideEligibleStatus(int s)
    {
        return s == game::kStatusDamage || s == game::kStatusDamageAir
               || s == game::kStatusDamageFly || s == game::kStatusDamageFlyRoll
               || s == game::kStatusDamageFall || (s >= 0x4A && s <= 0x4E) || s == game::kStatusPassive
               || s == game::kStatusLanding || s == game::kStatusLandingLight;
    }

    static void stepSlideOffCase(ScenarioState& st, const ScenarioConfig& cfg, const ScenarioStepInput& in,
                                 bool hmnFree, bool autoReset, u16 specGrace, u16& graceLim)
    {
        bool newHit = in.hmnHitThisFrame
                      || (in.hmnDamageHitlag && (!st.prevInDamageHitlag || in.hmnHitlag > st.prevHmnHitlag))
                      || (st.slidePhase == kSlideWaitHit && in.hmnHitstun > 0);
        if (cfg.slideTimingCue == 0u)
        {
            st.slideCuePhase = kSlideCueHidden;
            st.slideCueTimer = 0u;
        }
        else if (newHit)
        {
            // Impact beat: 12f crisp full-alpha NOW! hold + 6f smooth monotonic fade-out.
            st.slideCuePhase = kSlideCueNow;
            st.slideCueTimer = 18u;
        }
        else if (st.slideCuePhase == kSlideCueReady)
        {
            if (st.slideCueTimer < 255u) st.slideCueTimer++;
        }
        else if (st.slideCuePhase == kSlideCueNow)
        {
            if (!in.hmnDamageHitlag)
            {
                if (st.slideCueTimer > 0u) st.slideCueTimer--;
                if (st.slideCueTimer == 0u) st.slideCuePhase = kSlideCueHidden;
            }
        }

        if (newHit)
        {
            // Multi-hit aerial / Auto-Reset: Off re-open cleanly into kSlideHitstun and clear stale eval overlay.
            st.slidePhase = kSlideHitstun;
            st.slideFailTimer = 0;
            st.slidePhaseTimer = 0u;
            st.slidePunishFrames = 0u;
            st.slidePunishTick = 0u;
            st.slidePrevHitstun = in.hmnHitstun > 0
                                      ? static_cast<u8>(in.hmnHitstun > 99 ? 99 : in.hmnHitstun)
                                      : 0u;
            st.slideEvalOutcome = 0u;
            st.slideEvalWasted = 0u;
            st.graceFrames = 0;
        }
        if (in.hmnY <= st.slideTargetPlatY + 4.5f
            && (isSlideEligibleStatus(in.hmnStatus) || (!in.hmnAir && st.sinceResetFrames >= 1u)))
        {
            st.slideSawSlideState = true;
        }

        if (st.slidePhase == kSlideHitstun)
        {
            if (st.slidePhaseTimer < 255u) st.slidePhaseTimer++;
            bool crossedLip = !st.hasPlatform || ((in.hmnX - st.slideTargetEdgeX) * st.slideOutDir > 0.0f);
            if (!crossedLip && st.hasPlatform)
            {
                // Allow sliding off either edge of the target platform cleanly.
                for (int pi = 0; pi < in.geom.platformCount && pi < kMaxStagePlatforms; pi++)
                {
                    const StagePlatform& pl = in.geom.platforms[pi];
                    if (pl.valid && math::absf(pl.y - st.slideTargetPlatY) <= 3.0f
                        && (in.hmnX < pl.leftX - 0.5f || in.hmnX > pl.rightX + 0.5f))
                    {
                        crossedLip = true;
                        break;
                    }
                }
            }
            bool f1CancelSlide = in.hmnAir
                                 && (in.hmnStatus == game::kStatusEscapeAir || in.hmnStatus == game::kStatusJumpAerial
                                     || in.hmnStatus == game::kStatusFly || in.hmnStatus == game::kStatusAttackAir
                                     || (in.hmnStatus >= game::kStatusSpecialN && in.hmnStatus <= game::kStatusSpecialLw)
                                     || in.hmnStatus == game::kStatusMissFoot || isLedgeStatus(in.hmnStatus));
            bool groundedSlideAir = (st.prevHmnStatus == game::kStatusDamage
                                     && in.hmnStatus == game::kStatusDamageAir && in.hmnAir);
            bool fallNow = in.hmnEnteredFall || in.hmnStatus == game::kStatusFall
                           || in.hmnEnteredMissFoot || groundedSlideAir || f1CancelSlide;
            bool techRollNow = in.hmnEnteredTechRoll || in.hmnStatus == game::kStatusPassiveFb;
            bool fromSlide = in.hmnHitstun > 0 || st.slidePrevHitstun > 0u
                             || isSlideEligibleStatus(st.prevHmnStatus) || isTumbleStatus(st.prevHmnStatus);
            if (st.slideSawSlideState && crossedLip && in.hmnY <= st.slideTargetPlatY + 4.5f
                && fallNow && fromSlide)
            {
                u8 saved = in.hmnHitstun > 0
                               ? static_cast<u8>(in.hmnHitstun > 99 ? 99 : in.hmnHitstun)
                               : st.slidePrevHitstun;
                st.slideSavedLag = saved;
                st.slidePunishElapsed = 0u;
                st.slidePunishTick = 0u;
                st.slideOutcome = kSlideOutPass;
                st.sawSlideOff = true;
                st.slidePhase = kSlidePunishWin;
                st.completionCount++;
                st.slidePunishFrames = 45u;
                st.slidePhaseTimer = 0u;
                st.graceFrames = 0;
                recordRepTip(st, true, kFailNone);
            }
            else if (techRollNow)
            {
                st.slideOutcome = kSlideOutTechRoll;
                st.slidePhase = kSlideResolved;
                st.slidePhaseTimer = 0u;
                st.graceFrames = 0;
                recordRepTip(st, false, kFailSlideTechRoll);
            }
            else if (in.hmnAir && isTumbleStatus(in.hmnStatus) && (!st.hasPlatform || in.hmnY > st.slideTargetPlatY + 4.5f))
            {
                if (++st.slideFailTimer >= 15u)
                {
                    st.slideOutcome = kSlideOutLaunched;
                    st.slidePhase = kSlideResolved;
                    st.slidePhaseTimer = 0u;
                    st.graceFrames = 0;
                    recordRepTip(st, false, kFailNone);
                }
            }
            else if (!in.hmnAir && in.hmnHitlag == 0
                     && (in.hmnHitstun == 0 || in.hmnStatus == game::kStatusDownWait
                         || in.hmnStatus == game::kStatusDownWaitContinue))
            {
                if (++st.slideFailTimer >= 15u)
                {
                    st.slideOutcome = kSlideOutStuck;
                    st.slidePhase = kSlideResolved;
                    st.slidePhaseTimer = 0u;
                    st.graceFrames = 0;
                    recordRepTip(st, false, kFailNone);
                }
            }
            else if (st.slidePhaseTimer >= 120u)
            {
                st.slideOutcome = kSlideOutStuck;
                st.slidePhase = kSlideResolved;
                st.slidePhaseTimer = 0u;
                st.graceFrames = 0;
                recordRepTip(st, false, kFailNone);
            }
            else
            {
                st.slideFailTimer = 0;
            }
            if (in.hmnHitstun > 0)
            {
                st.slidePrevHitstun = static_cast<u8>(in.hmnHitstun > 99 ? 99 : in.hmnHitstun);
            }
        }
        else if (st.slidePhase == kSlidePunishWin)
        {
            if (st.slidePunishTick < 255u) st.slidePunishTick++;
            if (st.slidePunishFrames > 0u)
            {
                if (cpuHitOrGrabbed(in))
                {
                    st.slideOutcome = kSlideOutPunished;
                    st.slidePunishElapsed = st.slidePunishTick > 0u ? st.slidePunishTick : 1u;
                    st.slidePunishFrames = 0u;
                    st.slidePhase = kSlideResolved;
                    st.slidePhaseTimer = 0u;
                    st.graceFrames = 0;
                }
                else if (!in.cpuAir)
                {
                    st.slidePunishFrames--;
                    if (st.slidePunishFrames == 0u) { st.slidePhase = kSlideResolved; st.slidePhaseTimer = 0u; }
                }
                else if (++st.slidePhaseTimer >= 75u)
                {
                    st.slidePunishFrames = 0u;
                    st.slidePhase = kSlideResolved;
                    st.slidePhaseTimer = 0u;
                }
            }
            else
            {
                st.slidePhase = kSlideResolved;
                st.slidePhaseTimer = 0u;
            }
        }
        else if (st.slidePhase == kSlideResolved)
        {
            if (st.slidePhaseTimer < 255u) st.slidePhaseTimer++;
            bool passed = (st.slideOutcome == kSlideOutPass || st.slideOutcome == kSlideOutPunished);
            bool settled = !passed
                           || ((!in.hmnAir || (in.geom.floor.valid && in.hmnY > in.geom.floor.centerY + 80.0f))
                               && hmnFree
                               && (in.hmnActionable || isDownOrTechStatus(in.hmnStatus) || isTumbleStatus(in.hmnStatus)))
                           || isLedgeStatus(in.hmnStatus) || st.slidePhaseTimer >= 75u
                           || st.graceFrames > 0;
            if (settled)
            {
                graceLim = passed ? specGrace : 15u;
                if (!autoReset && st.graceFrames + 1u >= graceLim)
                {
                    st.slidePhase = kSlideWaitHit;
                    st.slideFailTimer = 0;
                    st.slidePhaseTimer = 0u;
                    st.slideSawSlideState = false;
                    st.slidePrevHitstun = 0u;
                    st.slidePunishTick = 0u;
                    st.slideCuePhase = cfg.slideTimingCue != 0u
                                           ? static_cast<u8>(kSlideCueReady)
                                           : static_cast<u8>(kSlideCueHidden);
                    st.slideCueTimer = 0u;
                    st.graceFrames = 0;
                    st.autoResetRepDone++;
                    graceLim = 0;
                }
            }
        }
        if (st.slidePhase == kSlidePunishWin || st.slidePhase == kSlideResolved)
        {
            if (st.slideCuePhase == kSlideCueNow && st.slideCueTimer > 4u)
            {
                st.slideCueTimer = 4u;
            }
            else if (st.slideCuePhase == kSlideCueReady)
            {
                st.slideCuePhase = kSlideCueHidden;
                st.slideCueTimer = 0u;
            }
        }
    }

    static void stepGrabEscapeCase(ScenarioState& st, const ScenarioConfig& cfg, const ScenarioStepInput& in,
                                   const main::Settings& s, bool hmnFree, bool cpuFree, bool autoReset,
                                   u16 specGrace, u16& graceLim)
    {
        bool anyHeld = isCaptureHoldStatus(in.hmnStatus) || isCaptureHoldStatus(in.cpuStatus);
        bool anyEscaped = isCaptureEscapeStatus(in.hmnStatus) || isCaptureEscapeStatus(in.cpuStatus);
        bool anyThrown = in.hmnStatus == game::kStatusCaptureThrown || in.cpuStatus == game::kStatusCaptureThrown;
        if (cfg.grabAction == kGrabActStand)
        {
            // P1 Grabs mode: CPU stands for P1 throw / mash-out practice.
            // P1 throwing CPU resolves unscored (never a throw-DI miss), while
            // holding CPU and CPU breaking free (CaptureCut) fall through to
            // record grabEscapeFrames and sawGrabEscape.
            if (in.cpuStatus == game::kStatusCaptureThrown
                || (st.gdPhase == kGdHeld && !anyHeld && !anyEscaped && !anyThrown))
            {
                st.gdPhase = kGdResolved;
                st.gdResolveTimer = 0u;
                st.repNoContest = true;
                st.sdiNoContest = true;
                st.graceFrames = 0;
                return;
            }
        }
        bool directThrowDamage = st.gdPhase == kGdHeld && !anyHeld && !anyEscaped && !anyThrown
                                 && (in.hmnHitstun > 0 || isTumbleStatus(in.hmnStatus)
                                     || (in.hmnStatus >= game::kStatusDamage && in.hmnStatus <= game::kStatusDamageFall));
        if (anyHeld)
        {
            if (st.gdPhase != kGdHeld)
            {
                st.gdPhase = kGdHeld;
                st.activeGrabFrames = 0;
                st.grabStartClatter = 0.0f;
            }
            if (in.hmnClatter > st.grabStartClatter) st.grabStartClatter = in.hmnClatter;
            st.grabEscapeFrames = ++st.activeGrabFrames;
            st.gdResolveTimer = 0u;
            st.graceFrames = 0;
        }
        else if (anyThrown || directThrowDamage)
        {
            st.gdPhase = kGdThrownEval;
            st.grabSavedStickX = in.hmnStickX;
            st.grabSavedStickY = in.hmnStickY;
            st.gdResolveTimer = 0u;
            st.graceFrames = 0;
        }
        else if (anyEscaped
                 || (st.gdPhase == kGdHeld && !anyThrown && cfg.grabAction == kGrabActHold))
        {
            if (st.gdPhase != kGdResolved)
            {
                st.sawGrabEscape = true;
                st.grabDiGrade = kGrabDiNone;
                st.gdPhase = kGdResolved;
                st.gdResolveTimer = 0u;
                u32 x = st.activeGrabFrames > 0 ? st.activeGrabFrames : 1u;
                st.grabEscapeFrames = x;
                float perF = in.hmnClatterPerFrame >= 0.1f ? math::clampf(in.hmnClatterPerFrame, 0.1f, 100.0f) : 1.0f;
                float perM = in.hmnClatterPerMash >= 0.5f ? math::clampf(in.hmnClatterPerMash, 0.5f, 100.0f) : 8.0f;
                float rate = perF + 2.0f * perM;
                float startC = st.grabStartClatter > 0.1f ? math::clampf(st.grabStartClatter, 0.0f, 10000.0f) : 0.0f;
                int opt = startC > 0.1f
                              ? (math::clampFloatToS32((startC + rate - 0.001f) / rate, 0, 9999) + 1)
                              : 1;
                if (opt < 1) opt = 1;
                st.grabOptFrames = static_cast<u16>(opt);
                int sp = x > 0u ? static_cast<int>((static_cast<u32>(opt) * 100u) / x) : 100;
                if (sp < 1) sp = 1;
                if (sp > 100) sp = 100;
                st.grabSpeedPct = static_cast<u8>(sp);
                st.completionCount++;
                st.graceFrames = anyEscaped ? 0 : 1;
                recordRepTip(st, true, kFailNone);
            }
        }
        else if (st.gdPhase == kGdThrownEval)
        {
            if (st.gdResolveTimer < 255u) st.gdResolveTimer++;
            if (in.hmnDamageHitlag)
            {
                st.grabSavedStickX = in.hmnStickX;
                st.grabSavedStickY = in.hmnStickY;
                st.graceFrames = 0;
            }
            else if (isTumbleStatus(in.hmnStatus) || in.hmnHitstun > 0)
            {
                float kx = (math::absf(in.hmnKbVx) + math::absf(in.hmnKbVy)) > 0.05f ? in.hmnKbVx : in.hmnVx;
                float ky = (math::absf(in.hmnKbVx) + math::absf(in.hmnKbVy)) > 0.05f ? in.hmnKbVy : in.hmnVy;
                float cx = in.geom.floor.valid ? 0.5f * (in.geom.floor.leftX + in.geom.floor.rightX) : 0.0f;
                float livePct = in.hmnDamage > 0.0f ? in.hmnDamage : i2f(s.general.playerPercent);
                u8 grade = gradeGrabThrowDi(kx, ky, st.grabSavedStickX, st.grabSavedStickY, in.hmnX, in.cpuX,
                                            cx, livePct, cfg.grabDiGoal);
                st.grabDiGrade = grade;
                st.gdPhase = kGdResolved;
                st.gdResolveTimer = 0u;
                if (grade == kGrabDiGood)
                {
                    st.completionCount++;
                    recordRepTip(st, true, kFailNone);
                }
                else
                {
                    recordRepTip(st, false, kFailGrabBadDi);
                }
                st.graceFrames = 0;
            }
            else if (isDownOrTechStatus(in.hmnStatus))
            {
                // Grounded/non-tumble throw (e.g. Snake D-Throw): resolve cleanly without false bad-DI fail.
                st.gdPhase = kGdResolved;
                st.gdResolveTimer = 0u;
                st.repNoContest = true;
                st.sdiNoContest = true;
                st.graceFrames = 0;
            }
            else if ((hmnFree && !in.hmnAir) || st.gdResolveTimer >= 60u)
            {
                st.gdPhase = kGdResolved;
                st.gdResolveTimer = 0u;
            }
        }
        else if (st.gdPhase == kGdResolved)
        {
            if (st.gdResolveTimer < 255u) st.gdResolveTimer++;
            bool settled = (hmnFree && cpuFree && !in.hmnAir && !in.cpuAir)
                           || isLedgeStatus(in.hmnStatus) || isLedgeStatus(in.cpuStatus)
                           || st.gdResolveTimer >= 90u || st.graceFrames > 0;
            if (settled)
            {
                graceLim = specGrace;
                if (!autoReset && st.graceFrames + 1u >= graceLim)
                {
                    st.gdPhase = kGdWaitGrab;
                    st.gdResolveTimer = 0u;
                    st.graceFrames = 0;
                    st.autoResetRepDone++;
                    graceLim = 0;
                }
            }
        }
    }

    static void stepCrouchCancelCase(ScenarioState& st, const ScenarioConfig& cfg, const ScenarioStepInput& in,
                                 bool autoReset, u16 specGrace, u16& graceLim, ScenarioStepAction& act)
    {
        if (in.ccLiveCutoffValid != 0u)
        {
            st.ccCutoffPct = in.ccLiveCutoffPct;
            st.ccCutoffValid = 1u;
        }
        if (!st.ccDetSyncReady)
        {
            st.ccDetSeenHitCount = in.ccDetHitCount;
            st.ccDetSyncReady = true;
        }

        // Track CPU grab attempts for CC vs Grab situation.
        if (isCatchStatus(in.cpuStatus))
        {
            st.ccSawCpuGrab = 1u;
        }

        if (st.ccPhase == kCcWaitHit)
        {
            // CC vs Grab: getting grabbed while crouching/standing is a direct fail.
            if (isCaptureHoldStatus(in.hmnStatus) || in.hmnStatus == game::kStatusCaptureThrown)
            {
                st.ccPhase = kCcMissed;
                st.ccOutcome = kCcOutGrabbed;
                st.ccMethod = kCcMethodNone;
                st.ccPhaseTimer = 0u;
                st.graceFrames = 0;
            }
            // Cutoff Read above cutoff: shielding, spotdodging, or stuffing the unsafe attack passes!
            else if (cfg.ccPreset == kCcSitCutoffRead && st.ccCutoffAbove != 0u
                     && (in.hmnShieldReceived || in.hmnShieldStun > 0
                         || in.hmnStatus == game::kStatusGuardDamage
                         || cpuHitOrGrabbed(in)
                         || ((in.hmnStatus == game::kStatusEscape || in.hmnStatus == game::kStatusEscapeF
                              || in.hmnStatus == game::kStatusEscapeB)
                             && isAttackOrSpecial(in.cpuStatus))))
            {
                st.ccPhase = kCcPunished;
                st.ccOutcome = kCcOutGoodRead;
                st.ccMethod = kCcMethodNone;
                st.completionCount++;
                recordRepTip(st, true, kFailNone);
                st.ccPhaseTimer = 0u;
                st.graceFrames = 0;
            }
            // CC vs Grab: punishing or dodging a CPU grab passes cleanly!
            else if (cfg.ccPreset == kCcSitVsGrab && st.ccSawCpuGrab != 0u
                     && (cpuHitOrGrabbed(in)
                         || (!isCatchStatus(in.cpuStatus) && !isCaptureHoldStatus(in.hmnStatus)
                             && in.hmnHitstun == 0 && in.cpuActionable)))
            {
                st.ccPhase = kCcPunished;
                st.ccOutcome = cpuHitOrGrabbed(in) ? static_cast<u8>(kCcOutPunished)
                                                   : static_cast<u8>(kCcOutGoodRead);
                st.ccMethod = kCcMethodNone;
                st.completionCount++;
                recordRepTip(st, true, kFailNone);
                st.ccPhaseTimer = 0u;
                st.graceFrames = 0;
            }
            else if (in.ccDetHitCount != st.ccDetSeenHitCount)
            {
                st.ccDetSeenHitCount = in.ccDetHitCount;
                st.ccDetLastOutcome = in.ccDetLastOutcome;
                st.ccDetLastSaved = in.ccDetLastSaved;
                st.ccCpuActFrames = 0u;
                st.ccPhaseTimer = 0u;
                if (in.ccDetLastOutcome == 1u || in.ccDetLastOutcome == 3u)
                {
                    st.ccMethod = kCcMethodTrueCc;
                }
                else if (in.ccDetLastOutcome == 2u)
                {
                    st.ccMethod = kCcMethodAsdiDown;
                }
                else if (in.ccDetLastOutcome == 4u)
                {
                    st.ccMethod = kCcMethodAsdiTech;
                }
                else
                {
                    st.ccMethod = kCcMethodNone;
                }

                if (in.ccDetLastOutcome == 4u)
                {
                    // ASDI-Down Ground Tech out of tumble passes cleanly.
                    st.ccPhase = kCcPunished;
                    st.ccOutcome = kCcOutAsdiTech;
                    st.completionCount++;
                    recordRepTip(st, true, kFailNone);
                }
                else if (in.ccDetLastOutcome >= 1u && in.ccDetLastOutcome <= 3u)
                {
                    // Absorbed via True CC or ASDI-Down: now grade the counter-punish window!
                    st.ccPhase = kCcAbsorbedHit;
                    st.ccOutcome = kCcOutCcOnly;
                }
                else
                {
                    st.ccPhase = kCcMissed;
                    st.ccOutcome = in.ccDetLastOutcome == 5u ? static_cast<u8>(kCcOutTooHigh)
                                                          : static_cast<u8>(kCcOutNoDown);
                }
                st.graceFrames = 0;
            }
        }
        else if (st.ccPhase == kCcAbsorbedHit)
        {
            if (cpuHitOrGrabbed(in))
            {
                st.ccPhase = kCcPunished;
                st.ccOutcome = kCcOutPunished;
                st.completionCount++;
                recordRepTip(st, true, kFailNone);
                st.graceFrames = 0;
            }
            else
            {
                bool flashed = false;
                if (tickPunishFlash(in, st.ccCpuActFrames, flashed, act) && flashed)
                {
                    st.ccPhase = kCcLateFlashed;
                }
            }
        }
        else if (st.ccPhase == kCcLateFlashed)
        {
            bool flashed = true;
            if (tickPunishFlash(in, st.ccCpuActFrames, flashed, act))
            {
                bool hmnSwung = isAttackOrSpecial(in.hmnStatus) || isCatchStatus(in.hmnStatus);
                if (hmnSwung && st.ccOutcome != kCcOutLate)
                {
                    st.ccOutcome = kCcOutLate;
                    st.ccLateFrames = st.ccCpuActFrames > 0u ? st.ccCpuActFrames : 1u;
                }
            }
        }
        if (st.ccPhase != kCcWaitHit)
        {
            if (st.ccPhaseTimer < 255u) st.ccPhaseTimer++;
            bool settled = (st.sinceResetFrames > 6u && in.hmnHitstun == 0 && in.hmnActionable && in.cpuActionable
                            && (st.ccPhase == kCcMissed || st.ccPhase == kCcPunished || st.ccCpuActFrames >= 18u))
                           || st.ccPhaseTimer >= 95u || st.graceFrames > 0;
            if (settled)
            {
                graceLim = specGrace;
                if (!autoReset && st.graceFrames + 1u >= graceLim)
                {
                    st.ccPhase = kCcWaitHit;
                    st.ccCpuActFrames = 0u;
                    st.ccSawCpuGrab = 0u;
                    st.ccPhaseTimer = 0u;
                    st.graceFrames = 0;
                    st.autoResetRepDone++;
                    st.resolvedCcAtk = resolveCcRepAttack(cfg.ccPreset, cfg.ccMove, st.rng);
                    graceLim = 0;
                }
            }
        }
    }

    static bool tickGrace(ScenarioState& st, bool autoReset, u16 limit)
    {
        st.graceFrames++;
        return autoReset && st.graceFrames >= limit;
    }

    static void resetTechCounters(ScenarioState& st)
    {
        st.techFrames = 0;
        st.techWasPassive = false;
        st.techActFrames = 0;
        st.techEarlyFrames = 0;
        st.techEarlyCounting = false;
        st.graceFrames = 0;
    }
#pragma dont_inline reset

    void stepScenario(ScenarioState& st, const ScenarioConfig& rawCfg, const ScenarioStepInput& in, main::Settings& s,
                      ScenarioStepAction& act)
    {
        memset(&act, 0, sizeof(act));

        u8 prevPreset = st.activePreset;
        u16 prevPct = s.general.playerPercent;
        u16 prevCpuPct = s.cpu.percent;
        ScenarioConfig cfg;
        sanitizeScenarioConfigInto(rawCfg, cfg);
        // Detect manual Tab-0 P1 Damage edits in SDI Training so Difficulty changes
        // never clobber user-edited %, while switching routines/presets resets cleanly.
        if (st.activePreset == kScenarioMultiHitSdi && cfg.preset == kScenarioMultiHitSdi)
        {
            bool drillChanged = (cfg.sdiRoutine != st.lastCfg.sdiRoutine
                                 || cfg.sdiMatchupPreset != st.lastCfg.sdiMatchupPreset
                                 || cfg.multiHitMove != st.lastCfg.multiHitMove);
            if (drillChanged)
            {
                st.sdiUserPctOverride = false;
            }
            else if (s.general.playerPercent != st.sdiLastAutoPct)
            {
                st.sdiUserPctOverride = true;
            }
        }
        applyScenarioConfig(st, cfg, s);
        if (st.activePreset == kScenarioMultiHitSdi && !st.sdiUserPctOverride)
        {
            st.sdiLastAutoPct = s.general.playerPercent;
        }
        bool leftToOff = prevPreset != kScenarioOff && st.activePreset == kScenarioOff;
        if (s.general.playerPercent != prevPct || leftToOff
            || (prevPreset == kScenarioGrabDefense && st.activePreset != kScenarioGrabDefense))
        {
            act.applyHmnPercent = true;
        }
        if (s.cpu.percent != prevCpuPct || leftToOff)
        {
            act.applyCpuPercent = true;
        }
        if (st.activePreset == kScenarioOff)
        {
            return;
        }
        if (in.cpuFtKind >= 0)
        {
            bool cpuChanged = (st.liveCpuFtKind != static_cast<s16>(in.cpuFtKind));
            st.liveCpuFtKind = static_cast<s16>(in.cpuFtKind);
            if (cpuChanged && st.activePreset == kScenarioMultiHitSdi)
            {
                st.sdiUserPctOverride = false;
                applyPresetOverrides(cfg, s, st.liveCpuFtKind, false);
                st.sdiLastAutoPct = s.general.playerPercent;
                if (s.general.playerPercent != prevPct)
                {
                    act.applyHmnPercent = true;
                }
            }
        }
        if (st.activePreset == kScenarioMultiHitSdi && in.sdiLiveSurvValid != 0u)
        {
            st.sdiSurvPct = in.sdiLiveSurvPct;
            st.sdiSurvValid = 1u;
            u8 liveRt = (cfg.multiHitMove != kMultiHitAuto && cfg.multiHitMove < kMultiHitMoveCount)
                            ? multiHitMoveToRoutineId(cfg.multiHitMove)
                            : sdiResolveRoutine(in.cpuFtKind, cfg.sdiRoutine);
            if (!st.sdiUserPctOverride
                && (liveRt == kSdiRtLucasUsmash || liveRt == kSdiRtLucasDairUsm || liveRt == kSdiRtSquirtleUsm)
                && s.general.playerPercent != static_cast<u16>(in.sdiLiveSurvPct))
            {
                s.general.playerPercent = static_cast<u16>(in.sdiLiveSurvPct);
                st.sdiLastAutoPct = s.general.playerPercent;
                act.applyHmnPercent = true;
            }
        }

        if (in.ccLiveCutoffValid != 0u)
        {
            st.ccCutoffPct = in.ccLiveCutoffPct;
            st.ccCutoffValid = 1u;
        }
        if (st.pendingReset)
        {
            if (isDeadOrStandby(in.hmnStatus) || isDeadOrStandby(in.cpuStatus))
            {
                return;
            }
            triggerWarp(st, cfg, in.cpuFtKind, in.geom, s, act, true, true, in.hmnFtKind, in.ltCalibInset);
            return;
        }

        if (st.sinceResetFrames < 0xFFFFu)
        {
            st.sinceResetFrames++;
        }
        if (st.tipTimer > 0u)
        {
            st.tipTimer--;
            if (st.tipTimer == 0u) st.activeTipReason = kFailNone;
        }
        // Brief 8f (~133ms) settle beat on attacking-CPU scenarios so players see their
        // fresh spawn before the CPU swings/jumps; Shield Pressure uses 1f so Offense
        // raises shield immediately and Defense can hold shield right away (with its own windup).
        const u16 idleMinFrames = (cfg.preset == kScenarioShieldPressure) ? 1u : 8u;
        if (st.idleGatePending && st.sinceResetFrames >= idleMinFrames)
        {
            // ipPadButton bit 15 (MASK_FLICK_JUMP = 0x8000) is the player's persistent
            // Tap Jump setting flag, not a held button; mask to real pressed buttons only.
            static const u32 kIdleGateButtonMask = 0x7D3Fu;
            bool neutral = (in.hmnButtons & kIdleGateButtonMask) == 0u && math::absf(in.hmnStickX) <= 0.28f
                           && math::absf(in.hmnStickY) <= 0.28f;
            if (neutral || ++st.idleGateFrames >= kIdleGateMaxFrames)
            {
                st.idleGatePending = false;
            }
        }
        bool wantReset = false;
        bool resetHmn = true;
        bool resetCpu = true;
        bool autoReset = cfg.autoReset != 0;
        bool hmnFree = in.hmnHitstun == 0 && in.hmnHitlag == 0;
        bool cpuFree = in.cpuHitstun == 0 && in.cpuHitlag == 0;
        const ScenarioSpec& spec = kScenarioSpecs[st.activePreset];
        const u16 specGrace = spec.graceFrames;
        u16 graceLim = 0;
        bool canProactive = st.sinceResetFrames >= 2;
        bool hmnDanger =
            in.hmnOutOfPlay || (canProactive && nearBlastZone(in.geom, in.hmnX, in.hmnY, isTumbleStatus(in.hmnStatus)));
        bool cpuDanger =
            in.cpuOutOfPlay || (canProactive && nearBlastZone(in.geom, in.cpuX, in.cpuY, isTumbleStatus(in.cpuStatus)));

        // Ledgetech & SDI Training grade KO / offstage blastzone inside their switch cases
        // before resetting so diagnostic outcomes & repeat-mistake tips are never lost.
        bool customDanger = (st.activePreset == kScenarioLedgetech || st.activePreset == kScenarioMultiHitSdi);
        if (autoReset && !customDanger && (spec.flags & kScenarioFlagDangerResetAny) != 0u && (hmnDanger || cpuDanger))
        {
            wantReset = true;
        }
        else switch (st.activePreset)
        {
        case kScenarioComboLab:
            if (autoReset && hmnDanger) wantReset = true;
            break;

        case kScenarioTechchase:
        {
            if (cfg.techchaseRole == kTcRoleDefense)
            {
                break;
            }
            bool inPassiveTech = in.cpuStatus == game::kStatusPassive || in.cpuStatus == game::kStatusPassiveFb;
            bool inTechOrDown = isDownOrTechStatus(in.cpuStatus);
            bool inTumble = in.cpuAir && isTumbleStatus(in.cpuStatus);
            // Brawl/P+ leaves residual LA-Int[0x38] hitstun after DamageFly exits into
            // Passive / Down / Wait; mask to live hitstun statuses so consecutive
            // chained techchases without resetting re-enter kTcTechWindow cleanly.
            int cpuEffHitstun = game::effectiveHitstun(in.cpuStatus, in.cpuHitstun);
            bool cpuStruck = in.cpuHitlag > 0 || cpuEffHitstun > 0 || isCaptureHoldStatus(in.cpuStatus)
                             || in.cpuStatus == game::kStatusCaptureThrown || in.cpuStatus == game::kStatusDownDamage
                             || (in.cpuStatus >= game::kStatusDamage && in.cpuStatus <= game::kStatusDamageFlyReflectU);
            bool hmnSwungNow = (isAttackOrSpecial(in.hmnStatus) && !isAttackOrSpecial(st.prevHmnStatus))
                               || (st.techActFrames == 0 && isAttackOrSpecial(in.hmnStatus));

            if (st.tcPhase != kTcWaitDrop && cpuStruck)
            {
                if (st.tcPhase == kTcTechWindow && st.techFrames > 0)
                {
                    st.tcPhase = kTcCovered;
                    st.techResult = kTechResCover;
                    st.techDeltaFrames = 0;
                    st.techReactionFrames =
                        (st.techWasPassive && in.cpuTechDist > 0 && static_cast<int>(st.techFrames) >= in.cpuTechDist)
                            ? static_cast<s16>(static_cast<int>(st.techFrames) - in.cpuTechDist)
                            : static_cast<s16>(-1);
                    if (st.techStreak < 65535u) st.techStreak++;
                    if (st.techStreak > st.techBest) st.techBest = st.techStreak;
                }
                resetTechCounters(st);
            }
            else if (inTechOrDown)
            {
                // Allow chained techchases to re-enter kTcTechWindow on a fresh knockdown/tech,
                // while keeping jab-reset DownDamage -> DownStand from double-counting one missed tech.
                if (st.tcPhase != kTcCovered
                    || (!isDownOrTechStatus(st.prevCpuStatus) && st.prevCpuStatus != game::kStatusDownDamage))
                {
                    st.tcPhase = kTcTechWindow;
                }
                st.graceFrames = 0;
                st.techActFrames = 0;
                if (inPassiveTech)
                {
                    if (!st.techWasPassive) { st.techFrames = 0; st.techWasPassive = true; }
                }
                else
                {
                    st.techWasPassive = false;
                }
                if (st.techFrames < 600) st.techFrames++;
                if (st.techEarlyCounting)
                {
                    if (in.cpuIntangible)
                    {
                        if (in.hmnAttackActive)
                        {
                            // Keep restarting from 1 on every active hitbox frame so we measure
                            // exact frames between hitbox expiry and CPU vulnerability!
                            st.techEarlyFrames = 1;
                        }
                        else if (st.techEarlyFrames < 99)
                        {
                            st.techEarlyFrames++;
                        }
                    }
                    else
                    {
                        st.techEarlyCounting = false;
                    }
                }
                else if (in.cpuIntangible && in.hmnAttackActive && !st.prevHmnAttackActive && st.techEarlyFrames == 0)
                {
                    st.techEarlyCounting = true;
                    st.techEarlyFrames = 1;
                }
            }
            else if (inTumble)
            {
                if (st.tcPhase == kTcWaitDrop || !isTumbleStatus(st.prevCpuStatus))
                {
                    resetTechCounters(st);
                    st.tcPhase = kTcAirborne;
                }
                st.graceFrames = 0;
                st.techActFrames = 0;
            }
            else if (st.tcPhase != kTcWaitDrop)
            {
                st.techEarlyCounting = false;
                bool groundedSettled = isNeutralGrounded(in.cpuStatus, in.cpuAir, cpuEffHitstun, in.cpuHitlag)
                                       || (!in.cpuAir
                                           && (in.cpuActionable || isDefensiveOosStatus(in.cpuStatus)
                                               || isAttackOrSpecial(in.cpuStatus)));
                bool airEscaped = in.cpuAir && !isTumbleStatus(in.cpuStatus) && !isDownOrTechStatus(in.cpuStatus)
                                  && (in.cpuActionable || isAirEscapeStatus(in.cpuStatus) || isLedgeStatus(in.cpuStatus));
                if (groundedSettled || airEscaped)
                {
                    if (st.tcPhase == kTcAirborne && st.techFrames == 0 && groundedSettled
                        && cfg.techSetup == kTechSetupFreeHit)
                    {
                        // Light non-knockdown hit in Free Hit ended grounded without entering knockdown/tech:
                        // return calmly to WaitDrop without flashing or wiping streak.
                        st.tcPhase = kTcWaitDrop;
                        resetTechCounters(st);
                        break;
                    }
                    const bool sawTechWin = (st.tcPhase == kTcTechWindow || st.tcPhase == kTcMissed);
                    if (st.techActFrames < 600) st.techActFrames++;
                    if (st.techActFrames == 1 && sawTechWin && cfg.techEscape == kTechEscIntangFlash)
                    {
                        act.techFlashCpu = true;
                    }
                    if (st.tcPhase == kTcTechWindow && hmnSwungNow)
                    {
                        st.tcPhase = kTcMissed;
                        st.techResult = kTechResLate;
                        st.techDeltaFrames = static_cast<u8>(st.techActFrames > 99 ? 99 : st.techActFrames);
                        st.techReactionFrames = -1;
                        st.techStreak = 0;
                    }
                    if (st.graceFrames == 0) st.completionCount++;
                    if (tickGrace(st, autoReset, specGrace))
                    {
                        if (st.tcPhase == kTcTechWindow)
                        {
                            if (st.techEarlyFrames > 0)
                            {
                                st.techResult = kTechResEarly;
                                st.techDeltaFrames = st.techEarlyFrames;
                                st.techReactionFrames = -1;
                            }
                            else
                            {
                                st.techResult = kTechResNone;
                                st.techDeltaFrames = 0;
                                st.techReactionFrames = -1;
                            }
                            st.techStreak = 0;
                        }
                        wantReset = true;
                    }
                    else if (!autoReset && st.graceFrames >= specGrace)
                    {
                        if (st.tcPhase == kTcTechWindow)
                        {
                            if (st.techEarlyFrames > 0)
                            {
                                st.techResult = kTechResEarly;
                                st.techDeltaFrames = st.techEarlyFrames;
                                st.techReactionFrames = -1;
                            }
                            else
                            {
                                st.techResult = kTechResNone;
                                st.techDeltaFrames = 0;
                                st.techReactionFrames = -1;
                            }
                            st.techStreak = 0;
                        }
                        st.tcPhase = kTcWaitDrop;
                        resetTechCounters(st);
                    }
                }
            }
            break;
        }

        case kScenarioEdgeguard:
            if (cfg.edgeguardRole == kEgRoleDefense)
            {
                if (st.egDefPhase == kEgDefLaunch)
                {
                    if (st.egDefTimer < 255u) st.egDefTimer++;
                    if (hmnDanger || (st.egDefTimer >= 12u && in.hmnHitlag == 0))
                    {
                        st.egDefPhase = kEgDefRecovering;
                        st.egDefTimer = 0u;
                        st.egDefSafeFrames = 0u;
                    }
                }
                else if (st.egDefPhase == kEgDefRecovering)
                {
                    bool blastKo = in.geom.blast.valid
                                   && (in.hmnX < in.geom.blast.left + 18.0f || in.hmnX > in.geom.blast.right - 18.0f
                                       || in.hmnY < in.geom.blast.bottom + 20.0f);
                    if (hmnDanger || in.hmnOutOfPlay || blastKo || st.sinceResetFrames >= 600u)
                    {
                        st.egDefPhase = kEgDefResolved;
                        st.egLastOutcome = kEgOutKoFail;
                        st.egLastCpuGuard = st.egResolvedCpuGuard;
                        st.egDefTimer = 0u;
                        if (!autoReset)
                        {
                            st.scenarioStreak = 0u;
                        }
                    }
                    else if (cfg.edgeguardReset == kEgResetLedgeGrab && isLedgeStatus(in.hmnStatus)
                             && in.hmnHitstun == 0 && in.hmnHitlag == 0)
                    {
                        if (++st.egDefSafeFrames >= 6u)
                        {
                            st.egDefPhase = kEgDefResolved;
                            st.egLastOutcome = kEgOutLedge;
                            st.egLastCpuGuard = st.egResolvedCpuGuard;
                            st.completionCount++;
                            st.egDefTimer = 0u;
                        }
                    }
                    else if (isOnStageSurface(in.geom, in.hmnX, in.hmnY, in.hmnAir) && hmnFree
                             && in.hmnActionable && in.hmnHitstun == 0 && in.hmnHitlag == 0)
                    {
                        if (++st.egDefSafeFrames >= 12u)
                        {
                            st.egDefPhase = kEgDefResolved;
                            st.egLastOutcome = kEgOutRecovered;
                            st.egLastCpuGuard = st.egResolvedCpuGuard;
                            st.completionCount++;
                            st.egDefTimer = 0u;
                        }
                    }
                    else if (st.egDefSafeFrames > 0u)
                    {
                        st.egDefSafeFrames--;
                    }
                }
                else if (st.egDefPhase == kEgDefResolved)
                {
                    if (st.egDefTimer < 255u) st.egDefTimer++;
                    if (autoReset)
                    {
                        if (st.egDefTimer >= 36u) wantReset = true;
                    }
                    else if (st.egDefTimer >= 36u && !hmnDanger && !in.hmnOutOfPlay
                             && isOffstageGeom(in.geom, in.hmnX, in.hmnY, 6.0f))
                    {
                        st.egDefPhase = kEgDefRecovering;
                        st.egDefTimer = 0u;
                        st.egDefSafeFrames = 0u;
                        st.sinceResetFrames = 0u;
                        st.egResolvedCpuGuard = cfg.edgeguardCpuGuard == kEgCpuMix
                                                    ? static_cast<u8>(kEgCpuHoldLedge + (geomNextRng(st.rng) % 4u))
                                                    : cfg.edgeguardCpuGuard;
                    }
                }
            }
            else if (autoReset && hmnDanger)
            {
                wantReset = true;
            }
            break;

        case kScenarioShieldPressure:
            stepShieldPressureCase(st, cfg, in, hmnFree, cpuFree, autoReset, wantReset, act);
            break;

        case kScenarioShieldDrop:
            stepShieldDropCase(st, cfg, in, hmnFree, autoReset, specGrace, graceLim, act);
            break;

        case kScenarioLedgetech:
            stepLedgetechCase(st, cfg, in, hmnFree, hmnDanger, cpuDanger, autoReset, specGrace, graceLim, wantReset);
            break;

        case kScenarioSlideOff:
            stepSlideOffCase(st, cfg, in, hmnFree, autoReset, specGrace, graceLim);
            break;

        case kScenarioGrabDefense:
            stepGrabEscapeCase(st, cfg, in, s, hmnFree, cpuFree, autoReset, specGrace, graceLim);
            break;

        case kScenarioMultiHitSdi:
            stepMultiHitSdiCase(st, cfg, in, hmnDanger, cpuDanger, autoReset, specGrace, graceLim, wantReset, act);
            break;

        case kScenarioCrouchCancel:
            stepCrouchCancelCase(st, cfg, in, autoReset, specGrace, graceLim, act);
            break;

        default:
            break;
        }
        if (graceLim != 0 && tickGrace(st, autoReset, graceLim))
        {
            wantReset = true;
        }

        st.havePrev = true;
        st.prevHmnStatus = in.hmnStatus;
        st.prevHmnHitlag = in.hmnHitlag;
        st.prevInDamageHitlag = in.hmnHitlag > 0 && in.hmnDamageHitlag;
        st.prevHmnAir = in.hmnAir;
        st.prevHmnX = in.hmnX;
        st.prevHmnY = in.hmnY;
        st.prevCpuStatus = in.cpuStatus;
        st.prevHmnAttackActive = in.hmnAttackActive;
        st.sdiPrevDamage = in.hmnDamage;

        if (wantReset)
        {
            if ((resetHmn && isDeadOrStandby(in.hmnStatus)) || (resetCpu && isDeadOrStandby(in.cpuStatus)))
            {
                st.pendingReset = true;
            }
            else
            {
                triggerWarp(st, cfg, in.cpuFtKind, in.geom, s, act, resetHmn, resetCpu, in.hmnFtKind, in.ltCalibInset);
            }
        }
    }

}
}
