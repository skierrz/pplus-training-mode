// Host unit tests for Replay Takeover Stage 1 backend:
//  - sqReplay opt-in load policy & Netplay/HRC hard-blocks (load_policy_core.h)
//  - Settings::controls.replayTakeover ABI offset & sanitization
//  - ReplayTakeoverCore passive-watch -> active-takeover state machine,
//    single-controller ipPadConfig pad-map math, role dispatch, 1v1 savestate
//    gating, and L+R+D-Pad edge-triggered chord detection.
#include <string.h>

#include "host/fakes.h"
#include "host/test.h"
#include "main/game/replay_takeover.h"
#include "main/game/replay_takeover_core.h"
#include "main/settings.h"
#include "shared/block_layout.h"
#include "stub/load_policy_core.h"

using namespace tm;

TEST(replay_takeover, load_policy_opt_in_netplay_block_and_mode_gate)
{
    CHECK(!policy::replayTakeoverOptIn(NULL));
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    CHECK(!policy::replayTakeoverOptIn(block));
    block[block::kReplayTakeoverOffset] = 1;
    CHECK(!policy::replayTakeoverOptIn(block));

    main::loadSettings(block);
    CHECK_EQ(0u, main::settings().controls.replayTakeover);
    CHECK(!policy::replayTakeoverOptIn(block));

    main::settings().controls.replayTakeover = 7;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(1u, main::settings().controls.replayTakeover);
    CHECK(policy::replayTakeoverOptIn(block));

    policy::ReplayGateInput in;
    in.sceneIsMelee = true;
    in.isSqReplay = true;
    in.gameMode = policy::kMeleeGameMode;
    in.isNetplayGct = false;
    in.isNetplayVsync = false;
    in.replayOptInEnabled = true;

    // Standard VS & Special VS replays load match (OverlayMenu) + extra (PokemonResource).
    CHECK_EQ(static_cast<int>(policy::kPlanMatchAndExtra), static_cast<int>(policy::decideReplayLoad(in)));
    CHECK_EQ(static_cast<int>(policy::kExtraHeapPokemon), static_cast<int>(policy::decideReplayExtraHeap(in)));
    in.gameMode = policy::kSpecialMeleeGameMode;
    CHECK_EQ(static_cast<int>(policy::kPlanMatchAndExtra), static_cast<int>(policy::decideReplayLoad(in)));
    CHECK_EQ(static_cast<int>(policy::kExtraHeapPokemon), static_cast<int>(policy::decideReplayExtraHeap(in)));

    // Opt-in OFF -> kPlanNone.
    in.gameMode = policy::kMeleeGameMode;
    in.replayOptInEnabled = false;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideReplayLoad(in)));
    in.replayOptInEnabled = true;

    // Netplay ALWAYS blocked even when opted in.
    in.isNetplayGct = true;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideReplayLoad(in)));
    in.isNetplayGct = false;
    in.isNetplayVsync = true;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideReplayLoad(in)));
    in.isNetplayVsync = false;

    // Non-VS replay modes (HRC/Multi-Man/Event) & non-sqReplay rejected.
    in.gameMode = 9;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideReplayLoad(in)));
    in.gameMode = policy::kTrainingGameMode;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideReplayLoad(in)));
    in.gameMode = policy::kMeleeGameMode;
    in.isSqReplay = false;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideReplayLoad(in)));
    in.isSqReplay = true;
    in.sceneIsMelee = false;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideReplayLoad(in)));
}

TEST(replay_takeover, single_controller_pad_map_rebinds_any_player_and_wii_port)
{
    u8 p2port[game::kReplayMaxPlayers];
    s32 port2p[game::kReplayMaxPorts];

    // Solo player in GC Port 1 (livePort=0) taking over P2 (targetPlayer=1).
    game::replayComputePadMap(1, 0, p2port, port2p);
    CHECK_EQ(0xFFu, p2port[0]);
    CHECK_EQ(0u, p2port[1]);
    CHECK_EQ(0xFFu, p2port[2]);
    CHECK_EQ(0xFFu, p2port[3]);
    CHECK_EQ(1, port2p[0]);
    for (int port = 1; port < game::kReplayMaxPorts; port++)
    {
        CHECK_EQ(-1, port2p[port]);
    }

    // Wii controller in port 5 taking over P4 (targetPlayer=3).
    game::replayComputePadMap(3, 5, p2port, port2p);
    CHECK_EQ(0xFFu, p2port[0]);
    CHECK_EQ(0xFFu, p2port[1]);
    CHECK_EQ(0xFFu, p2port[2]);
    CHECK_EQ(5u, p2port[3]);
    for (int port = 0; port < game::kReplayMaxPorts; port++)
    {
        CHECK_EQ(port == 5 ? 3 : -1, port2p[port]);
    }
}

TEST(replay_takeover, state_machine_guards_roles_and_1v1_savestate_gate)
{
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, false);
    CHECK_EQ(static_cast<u8>(game::kReplayOff), core.phase);
    CHECK(!game::replayCanTakeover(core, true, false, false, 2, 0, 0));
    CHECK(!game::replaySavestateAllowed(core, 2));

    game::replayCoreReset(core, true);
    CHECK_EQ(static_cast<u8>(game::kReplayWatching), core.phase);
    // Blocked during intro, pause, file load, <2 fighters, or OOB target/port.
    CHECK(!game::replayCanTakeover(core, false, false, false, 2, 0, 0));
    CHECK(!game::replayCanTakeover(core, true, true, false, 2, 0, 0));
    CHECK(!game::replayCanTakeover(core, true, false, true, 2, 0, 0));
    CHECK(!game::replayCanTakeover(core, true, false, false, 1, 0, 0));
    CHECK(!game::replayCanTakeover(core, true, false, false, 2, 4, 0));
    CHECK(!game::replayCanTakeover(core, true, false, false, 2, 0, 8));
    CHECK(game::replayCanTakeover(core, true, false, false, 2, 1, 0));
    CHECK(!game::replaySavestateAllowed(core, 2));
    CHECK_EQ(static_cast<int>(game::kReplayRoleNone), static_cast<int>(game::replayRoleForPlayer(core, 0)));

    // Activate P2 takeover via Port 1 with Lab CPU opponent in 1v1.
    CHECK(game::replayCoreActivate(core, 1, 0, game::kReplayOppLabCpu, 220u, 2));
    CHECK_EQ(static_cast<u8>(game::kReplayActive), core.phase);
    CHECK_EQ(1u, core.pendingSave);
    CHECK_EQ(220u, core.takeoverFrame);
    CHECK(!game::replayCanTakeover(core, true, false, false, 2, 0, 0)); // no double activate
    CHECK_EQ(static_cast<int>(game::kReplayRoleLabCpu), static_cast<int>(game::replayRoleForPlayer(core, 0)));
    CHECK_EQ(static_cast<int>(game::kReplayRoleHuman), static_cast<int>(game::replayRoleForPlayer(core, 1)));
    CHECK(game::replaySavestateAllowed(core, 2));
    CHECK(!game::replaySavestateAllowed(core, 3));
    CHECK(!game::replaySavestateAllowed(core, 4));

    // 4P replay: takeover activates cleanly with pendingSave == 0 (live takeover without savestate).
    game::replayCoreReset(core, true);
    CHECK(game::replayCoreActivate(core, 2, 0, game::kReplayOppGameAi, 500u, 4));
    CHECK_EQ(0u, core.pendingSave);
    CHECK_EQ(static_cast<int>(game::kReplayRoleHuman), static_cast<int>(game::replayRoleForPlayer(core, 2)));
    CHECK_EQ(static_cast<int>(game::kReplayRoleGameAi), static_cast<int>(game::replayRoleForPlayer(core, 0)));
    CHECK_EQ(static_cast<int>(game::kReplayRoleGameAi), static_cast<int>(game::replayRoleForPlayer(core, 1)));
    CHECK_EQ(static_cast<int>(game::kReplayRoleGameAi), static_cast<int>(game::replayRoleForPlayer(core, 3)));
}

TEST(replay_takeover, chord_trigger_is_edge_triggered_across_ports)
{
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true);
    u32 btns[game::kReplayMaxPorts];
    bool conn[game::kReplayMaxPorts];
    memset(btns, 0, sizeof(btns));
    memset(conn, 0, sizeof(conn));
    conn[0] = true;
    conn[4] = true; // Wii port 5

    int target = -1, port = -1;
    // Holding L+R alone does not fire.
    btns[0] = game::kReplayChordHold;
    CHECK(!game::replayCheckTriggerChord(core, btns, conn, target, port));

    // Rising edge on D-Pad Right while holding L+R on Wii port 5 -> Takeover P2 on port 4!
    btns[4] = game::kReplayChordHold | game::kReplayChordP2;
    CHECK(game::replayCheckTriggerChord(core, btns, conn, target, port));
    CHECK_EQ(1, target);
    CHECK_EQ(4, port);

    // Holding same chord on next frame does NOT re-fire.
    CHECK(!game::replayCheckTriggerChord(core, btns, conn, target, port));

    // D-Pad Left on port 0 while holding L+R -> Takeover P1 on port 0.
    btns[0] = game::kReplayChordHold | game::kReplayChordP1;
    CHECK(game::replayCheckTriggerChord(core, btns, conn, target, port));
    CHECK_EQ(0, target);
    CHECK_EQ(0, port);
}
