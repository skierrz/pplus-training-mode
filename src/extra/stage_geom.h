#pragma once

#include <types.h>

#include "extra/stage_geom_math.h"
#include "main/game/fighters.h"

class Fighter;
struct soModuleEnumeration;

// Live stage geometry queries (main floor edges, ledges, blast zones, ray
// probes) and clean fighter warp/standby helpers for P+ 3.2.1.
namespace tm {
namespace extra {
    void stageGeomAttach();
    void stageGeomDetach();
    void stageGeomReset();

    // Reads live blast zones from CameraController + 0x158, falling back to
    // g_Stage->m_deadRange.
    bool readBlastZones(BlastZones& out);

    // Probes downward from (x, y) along (0, -maxDist). Returns true if a floor
    // surface (normal.y >= 0.5) was hit.
    bool rayCheckGround(float x, float y, float maxDist, float& hitY, bool passThrough);

    // Probes upward from (x, y) along (0, +dist) against solid ceilings.
    bool rayCheckCeiling(float x, float y, float dist = 150.0f);

    // Probes horizontally from (x, y) along (dirX * dist, 0) against solid walls.
    bool rayCheckWall(float x, float y, float dirX, float dist = 45.0f, float* hitDist = NULL);

    // Queries (with short per-match cache) the live stage's main floor, ledges,
    // blast zones, and (when includePlatforms is true) pass-through platforms
    // via stRayCheck + CameraController.
    bool queryStageGeometry(StageGeometry& out, bool forceRefresh = false, bool includePlatforms = false);
    inline bool liveGeometry(StageGeometry& out, bool forceRefresh = false, bool includePlatforms = false)
    {
        return queryStageGeometry(out, forceRefresh, includePlatforms);
    }

    // Rejection-samples a safe stage position verified by downward (0, -80)
    // and upward (0, +150) stRayCheck probes.
    bool findSafeRandomPoint(const StageGeometry& g, u32& rng, bool onGround, float& outX, float& outY);

    // Cleanly warps a fighter (and Ice Climbers partner if present) using the
    // unified Brawl-native Fighter::warp() sequence: pre-warp hitstop/hitstun/
    // intang clean, atomic warp + updateRotYLr, single ground attach (grounded),
    // single changeStatusForce, velocity/knockback/shield/controller reset,
    // single-pass air resource refresh, and cross-mode reset input hygiene.
    void placeStanding(const game::FighterRef& ref, float x, float y, float damage = -1.0f, float lr = 0.0f,
                       bool fallIfNoGround = false, int targetStatus = -1);
    void placeFalling(const game::FighterRef& ref, float x, float y, float damage = -1.0f, float lr = 0.0f,
                      bool refreshAir = false, bool spendDj = false, int targetStatus = -1);

    // Refreshes common and per-fighter P+ 3.2.1 once-per-airtime resources
    // (VariableSet.asm + Fit*.pac) after an airborne warp so double jumps,
    // walljumps, tethers, glides, and specials (Snake Cypher, Peach/Mewtwo
    // Float/Hover, R.O.B. boosters, etc.) are restored. When spendDoubleJump
    // is true, sets LA-Basic[1] = IC-Basic[23003] (0 air jumps remaining).
    void refreshAirResources(const game::FighterRef& ref, bool spendDoubleJump = false);
    // Updates ONLY LA-Basic[1] air jump count (and optional 6f cliff-catch lockout)
    // without calling animCmd reset or wiping active Float/Hover/DJC states.
    void setAirJumpStateOnly(const game::FighterRef& ref, bool spendDoubleJump, bool applyCliffLockout = false);

    // Sets fighter (and Ice Climbers partner) facing direction (+1 right, -1 left).
    void setFighterFacing(const game::FighterRef& ref, float lr);

    // Sets soGroundModule::setCorrect on main fighter and partner (Correct_None
    // = 0, Correct_Air = 5).
    void setFighterCorrect(const game::FighterRef& ref, int correctKind);
    int getFighterCorrect(Fighter* f);

    // Shared fighter warp cleanups, module state queries, and CPU standby/placement.
    void clearWarpIntang(const game::FighterRef& ref);
    void warpAirClean(const game::FighterRef& ref, float x, float y, float dmg, float lr, bool refreshAir,
                      bool spendDj, int targetStatus = -1);
    void warpGroundClean(const game::FighterRef& ref, float x, float y, float dmg, float lr,
                         bool fallIfNoGround = false, int targetStatus = -1);
    void warpGroundCleanPartner(const game::FighterRef& ref, float x, float y, float partnerX, float dmg, float lr,
                                bool fallIfNoGround = false, int targetStatus = -1);
    void warpPartnerStanding(const game::FighterRef& ref, float x, float y, float lr);
    bool findHmnAndCpu(const game::FighterRef* refs, int n, game::FighterRef& hmnRef, game::FighterRef& cpuRef,
                       bool& haveHmn, bool& haveCpu);
    int readFighterHitlag(const soModuleEnumeration* m);
    bool isFighterAir(const soModuleEnumeration* m);
    float fighterFacing(const soModuleEnumeration* m);
    void setNoReactPair(const game::FighterRef& ref, bool on);
    void placeCpuStanding(const game::FighterRef& ref, float x, float y, float lr, bool resetSlot);
    void putCpuStandby(const game::FighterRef* refs, int n, bool want, const StageGeometry& geom,
                       bool keepPrimaryCam = false, bool placeOnStage = true);
}
}
