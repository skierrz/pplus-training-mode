// Host unit tests for collision-based stage ledge resolution (no-ledge,
// Training Room, 1-ledge, 2-ledge, and ray-fallback safety).
#include <string.h>

#include "extra/stage_geom_math.h"
#include "host/test.h"

using namespace tm::extra;

namespace {
    StageGeometry mkBaseGeom(float fl, float fr, float fy, float bl, float br, float bt, float bb)
    {
        StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.floor.leftX = fl;
        g.floor.rightX = fr;
        g.floor.leftY = fy;
        g.floor.rightY = fy;
        g.floor.centerY = fy;
        g.floor.valid = true;
        g.blast.left = bl;
        g.blast.right = br;
        g.blast.top = bt;
        g.blast.bottom = bb;
        g.blast.valid = true;
        return g;
    }
}

TEST(stage_geom, walled_no_ledge_stage_never_invents_ledges)
{
    // Shadow Moses Island / Flat Zone style walled box: 0 grabbable cliffs.
    StageGeometry g = mkBaseGeom(-120.0f, 120.0f, 0.0f, -170.0f, 170.0f, 200.0f, -60.0f);
    resolveStageLedgesFromCliffs(NULL, 0, true, g.blast, g.floor, false, false, g);

    CHECK(!g.hasLedges);
    CHECK(!g.hasLedge[0]);
    CHECK(!g.hasLedge[1]);
    CHECK(!stageHasLedgeSide(g, 0));
    CHECK(!stageHasLedgeSide(g, 1));

    LedgeInfo out;
    CHECK(!nearestLedge(g, 0.0f, 0.0f, out));

    u32 rng = 0x12345678u;
    float ox = 0.0f, oy = 0.0f;
    CHECK(!sampleOffstageMode(g, 2, 0, rng, ox, oy));

    // Even when collision walk is unavailable (fallback), wall/limit-blocked
    // ray edges must never claim ledges.
    resolveStageLedgesFromCliffs(NULL, 0, false, g.blast, g.floor, false, false, g);
    CHECK(!g.hasLedges);
    CHECK(!g.hasLedge[0]);
    CHECK(!g.hasLedge[1]);
}

TEST(stage_geom, training_room_filters_wall_caps_and_picks_floating_ledges)
{
    // P+ 3.2.1b STGTRAININGROOM.pac exact COLL geometry:
    // main walled floor (-240..+200, y=0), blast (-300..+280, -115..+280),
    // wall-top caps at y=300 (outside blast.top=280), and floating BF island at y=64.
    StageGeometry g = mkBaseGeom(-240.0f, 200.0f, 0.0f, -300.0f, 280.0f, 280.0f, -115.0f);
    const StageCliffCandidate cands[6] = {
        {200.0f, 300.0f, 0u},
        {210.0f, 300.0f, 1u},
        {-250.0f, 300.0f, 0u},
        {-240.0f, 300.0f, 1u},
        {-68.4f, 64.0f, 0u},
        {68.4f, 64.0f, 1u}
    };
    resolveStageLedgesFromCliffs(cands, 6, true, g.blast, g.floor, false, false, g);

    CHECK(g.hasLedges);
    CHECK(g.hasLedge[0]);
    CHECK(g.hasLedge[1]);
    CHECK_NEAR(-68.4f, g.leftLedge.x, 0.01f);
    CHECK_NEAR(64.0f, g.leftLedge.y, 0.01f);
    CHECK_NEAR(1.0f, g.leftLedge.dir, 0.01f);
    CHECK_NEAR(68.4f, g.rightLedge.x, 0.01f);
    CHECK_NEAR(64.0f, g.rightLedge.y, 0.01f);
    CHECK_NEAR(-1.0f, g.rightLedge.dir, 0.01f);
}

TEST(stage_geom, single_ledge_stages_clamp_queries_to_valid_side)
{
    // Onett (left ledge only) & Training Room Sandbag alt (right ledge only, y=300 wall-cap ignored).
    StageGeometry onett = mkBaseGeom(-91.1f, 160.0f, 0.0f, -195.0f, 180.0f, 200.0f, -70.0f);
    const StageCliffCandidate onettCands[1] = {{-91.1f, 36.5f, 0u}};
    resolveStageLedgesFromCliffs(onettCands, 1, true, onett.blast, onett.floor, true, false, onett);
    CHECK(onett.hasLedges);
    CHECK(onett.hasLedge[0]);
    CHECK(!onett.hasLedge[1]);
    CHECK(stageHasLedgeSide(onett, 0));
    CHECK(!stageHasLedgeSide(onett, 1));

    // Nearest ledge even from far right returns the sole left ledge.
    LedgeInfo nearest;
    CHECK(nearestLedge(onett, 140.0f, 0.0f, nearest));
    CHECK_NEAR(-91.1f, nearest.x, 0.01f);
    CHECK_NEAR(36.5f, nearest.y, 0.01f);

    // Offstage sampling forces left side even when right (sideChoice=0) or random (2) is asked.
    u32 rng = 0xCAFEBABEu;
    for (int sc = 0; sc <= 2; sc++)
    {
        float ox = 0.0f, oy = 0.0f;
        CHECK(sampleOffstageMode(onett, sc, 0, rng, ox, oy));
        CHECK(ox < onett.leftLedge.x);
    }

    StageGeometry sandbag = mkBaseGeom(-240.0f, 200.0f, 0.0f, -300.0f, 280.0f, 280.0f, -115.0f);
    const StageCliffCandidate sbCands[3] = {
        {-250.0f, 300.0f, 0u},
        {-240.0f, 300.0f, 1u},
        {200.0f, 0.0f, 1u}
    };
    resolveStageLedgesFromCliffs(sbCands, 3, true, sandbag.blast, sandbag.floor, false, true, sandbag);
    CHECK(sandbag.hasLedges);
    CHECK(!sandbag.hasLedge[0]);
    CHECK(sandbag.hasLedge[1]);
    CHECK_NEAR(200.0f, sandbag.rightLedge.x, 0.01f);
    CHECK(nearestLedge(sandbag, -200.0f, 0.0f, nearest));
    CHECK_NEAR(200.0f, nearest.x, 0.01f);
}

TEST(stage_geom, two_ledge_and_multi_island_and_legacy_compat)
{
    // Multi-island (Cheese Bridge): picks cliffs closest to main floor edges.
    StageGeometry cb = mkBaseGeom(-97.5f, 107.5f, 0.0f, -200.0f, 200.0f, 220.0f, -112.0f);
    const StageCliffCandidate cands[4] = {
        {-97.5f, 0.0f, 0u},
        {52.2f, 30.0f, 0u},
        {25.0f, 0.0f, 1u},
        {107.5f, 30.0f, 1u}
    };
    resolveStageLedgesFromCliffs(cands, 4, true, cb.blast, cb.floor, true, true, cb);
    CHECK(cb.hasLedges && cb.hasLedge[0] && cb.hasLedge[1]);
    CHECK_NEAR(-97.5f, cb.leftLedge.x, 0.01f);
    CHECK_NEAR(107.5f, cb.rightLedge.x, 0.01f);

    // Ray fallback (collScanOk = false) respects per-side ray validity.
    StageGeometry fb = mkBaseGeom(-68.4f, 68.4f, 0.0f, -224.0f, 224.0f, 200.0f, -108.0f);
    resolveStageLedgesFromCliffs(NULL, 0, false, fb.blast, fb.floor, true, true, fb);
    CHECK(fb.hasLedges && fb.hasLedge[0] && fb.hasLedge[1]);

    // Legacy tests setting only hasLedges = true (hasLedge[0..1] == false) still work on both sides.
    StageGeometry legacy = mkBaseGeom(-68.4f, 68.4f, 0.0f, -224.0f, 224.0f, 200.0f, -108.0f);
    legacy.hasLedges = true;
    legacy.leftLedge.x = -68.4f;
    legacy.leftLedge.dir = 1.0f;
    legacy.rightLedge.x = 68.4f;
    legacy.rightLedge.dir = -1.0f;
    CHECK(stageHasLedgeSide(legacy, 0));
    CHECK(stageHasLedgeSide(legacy, 1));
    CHECK_NEAR(0.0f, stageLowestFloorY(legacy), 0.01f);
}
