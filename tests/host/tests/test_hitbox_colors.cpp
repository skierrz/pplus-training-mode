// Host unit tests for projectile & item hitbox filtering and part-status visibility.
#include "extra/hitbox_colors_core.h"
#include "host/test.h"

using namespace tm::extra;

TEST(hitbox_colors, weapon_and_item_owner_filtering)
{
    const bool p1Only[4] = {true, false, false, false};
    const bool cpuOnly[4] = {false, true, false, false};
    const bool bothWanted[4] = {true, true, false, false};

    // Hitboxes: Off (0) hides owned weapons, owned items, and unowned items.
    CHECK(!hitboxObjectWanted(0, 4, p1Only, 0u));
    CHECK(!hitboxObjectWanted(1, 4, cpuOnly, 0u));
    CHECK(!hitboxObjectWanted(-1, 4, bothWanted, 0u));

    // Hitboxes: P1 (1) draws P1-owned projectiles/items and unowned dropped/spawned items,
    // while hiding CPU-owned projectiles/items.
    CHECK(hitboxObjectWanted(0, 4, p1Only, 1u));
    CHECK(!hitboxObjectWanted(1, 4, p1Only, 1u));
    CHECK(hitboxObjectWanted(-1, 4, p1Only, 1u));

    // Hitboxes: CPU (2) draws CPU-owned projectiles/items and unowned items, hiding P1-owned.
    CHECK(!hitboxObjectWanted(0, 4, cpuOnly, 2u));
    CHECK(hitboxObjectWanted(1, 4, cpuOnly, 2u));
    CHECK(hitboxObjectWanted(-1, 4, cpuOnly, 2u));

    // Hitboxes: Both (3) draws all owned wanted slots and unowned items.
    CHECK(hitboxObjectWanted(0, 4, bothWanted, 3u));
    CHECK(hitboxObjectWanted(1, 4, bothWanted, 3u));
    CHECK(!hitboxObjectWanted(2, 4, bothWanted, 3u));
    CHECK(hitboxObjectWanted(-1, 4, bothWanted, 3u));

    // Out-of-bounds owner slots and null tables are safely rejected.
    CHECK(!hitboxObjectWanted(4, 4, bothWanted, 3u));
    CHECK(!hitboxObjectWanted(99, 4, bothWanted, 3u));
    CHECK(!hitboxObjectWanted(0, 4, NULL, 3u));
}

TEST(hitbox_colors, attack_part_status_visibility_matches_pplus_render_debug)
{
    // Status_Inactive (0) is skipped; both Status_Set (1, 1-frame active projectiles)
    // and Status_Active (2) are visible (matching Hurtboxes Hitboxes.asm:68).
    CHECK(!hitboxAttackPartStatusVisible(0u));
    CHECK(hitboxAttackPartStatusVisible(1u));
    CHECK(hitboxAttackPartStatusVisible(2u));
    CHECK(!hitboxAttackPartStatusVisible(3u));
    CHECK(!hitboxAttackPartStatusVisible(0xFFFFFFFFu));

    // Projectile attack properties classify and produce valid launch arrows.
    HitboxPartProps transcendent = decodeAttackPartFlags(3, 361, 1u << 21); // setOff=0, shieldable=1
    CHECK_EQ(static_cast<int>(kHitPropTranscendent), static_cast<int>(classifyHitboxProperty(transcendent, 3, 3)));
    HitboxArrowSpec arrow = computeHitboxLaunchArrow(361, 1.0f, 10.0f, 12.0f, 3.0f);
    CHECK_EQ(static_cast<u8>(kHitboxArrowSakurai), arrow.kind);
    CHECK(arrow.tipX > arrow.cx && arrow.tipY > arrow.cy);
}
