// Host unit tests for Replay Takeover backend:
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
#include "shared/brep_core.h"
#include "shared/drill_session.h"
#include "shared/game/name_tags.h"
#include "shared/replay_bridge.h"
#include "stub/load_policy_core.h"

using namespace tm;

TEST(replay_takeover, load_policy_opt_in_netplay_block_and_mode_gate)
{
    CHECK(!policy::replayTakeoverOptIn(NULL));
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    // Uninitialized settings block defaults Replay Takeover ON (first-boot Vault -> Replays).
    CHECK(policy::replayTakeoverOptIn(block));

    main::loadSettings(block);
    CHECK_EQ(1u, main::settings().controls.replayTakeover);
    CHECK(policy::replayTakeoverOptIn(block));

    // Explicitly toggling Off disables Replay Takeover on stock sqReplay.
    main::settings().controls.replayTakeover = 0;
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
    in.assistTrophiesEnabled = false;
    in.pokeBallsEnabled = false;
    in.sdBrepArmed = false;
    in.distinctSets = 2u;

    // Standard VS replays with <= 3 distinct fighter sets (1v1, 3P, 4P with any ditto)
    // route extra into Fighter4Resource2 (leaving PokemonResource, AssistFigureResource,
    // Fighter3Resource, and Fighter4Resource untouched), regardless of item switches.
    CHECK_EQ(static_cast<int>(policy::kPlanMatchExtraAndReplay), static_cast<int>(policy::decideReplayLoad(in)));
    CHECK_EQ(static_cast<int>(policy::kExtraHeapFighter4Res2), static_cast<int>(policy::decideReplayExtraHeap(in)));
    in.distinctSets = 3u;
    in.pokeBallsEnabled = true;
    in.assistTrophiesEnabled = true;
    CHECK_EQ(static_cast<int>(policy::kExtraHeapFighter4Res2), static_cast<int>(policy::decideReplayExtraHeap(in)));
    // 4P with 4 distinct fighter sets prefers empty PokemonResource (1,024 KiB) when Poke Balls
    // are off, AssistFigureResource when Poke Balls are on and Assist Trophies are off,
    // and shared PokemonResource when both are on.
    in.distinctSets = 4u;
    in.pokeBallsEnabled = false;
    in.assistTrophiesEnabled = false;
    CHECK_EQ(static_cast<int>(policy::kExtraHeapPokemon), static_cast<int>(policy::decideReplayExtraHeap(in)));
    in.pokeBallsEnabled = true;
    in.assistTrophiesEnabled = false;
    CHECK_EQ(static_cast<int>(policy::kExtraHeapAssist), static_cast<int>(policy::decideReplayExtraHeap(in)));
    in.assistTrophiesEnabled = true;
    CHECK_EQ(static_cast<int>(policy::kExtraHeapPokemon), static_cast<int>(policy::decideReplayExtraHeap(in)));
    // Special VS (All-Star swaps) also falls back off Fighter4Resource2.
    in.distinctSets = 2u;
    in.assistTrophiesEnabled = false;
    in.pokeBallsEnabled = false;
    in.gameMode = policy::kSpecialMeleeGameMode;
    CHECK_EQ(static_cast<int>(policy::kPlanMatchExtraAndReplay), static_cast<int>(policy::decideReplayLoad(in)));
    CHECK_EQ(static_cast<int>(policy::kExtraHeapPokemon), static_cast<int>(policy::decideReplayExtraHeap(in)));
    in.pokeBallsEnabled = true;
    CHECK_EQ(static_cast<int>(policy::kExtraHeapAssist), static_cast<int>(policy::decideReplayExtraHeap(in)));

    // An SD .brep with an unused port uses its lowest unused FighterResource, in any mode and with any
    // items (Fighter4Resource2 stays the savestates'); 4P or unknown falls back to the rules above.
    in.gameMode = policy::kMeleeGameMode;
    in.sdBrepArmed = true;
    in.activePorts = 0x05u;
    CHECK_EQ(static_cast<int>(policy::kPlanMatchExtraAndReplay), static_cast<int>(policy::decideReplayLoad(in)));
    CHECK_EQ(static_cast<int>(policy::kExtraHeapFighter), static_cast<int>(policy::decideReplayExtraHeap(in)));
    CHECK_EQ(1, policy::freeFighterPort(0x05u));
    CHECK_EQ(2, policy::freeFighterPort(0x0Bu));
    CHECK_EQ(2, policy::freeFighterPort(0x03u));
    CHECK_EQ(0, policy::freeFighterPort(0x0Eu));
    CHECK_EQ(3, policy::freeFighterPort(0x07u));
    CHECK_EQ(-1, policy::freeFighterPort(0x0Fu));
    CHECK_EQ(-1, policy::freeFighterPort(0x00u));
    in.activePorts = 0x0Fu;
    CHECK_EQ(static_cast<int>(policy::kExtraHeapFighter4Res2), static_cast<int>(policy::decideReplayExtraHeap(in)));
    in.activePorts = 0u;
    in.sdBrepArmed = false;

    // Verify countReplayDistinctSets handles active/absent ports and shared fighter-set aliases.
    u8 modeBuf[0x210];
    memset(modeBuf, 0, sizeof(modeBuf));
    for (int i = 0; i < 4; i++) modeBuf[0x98 + i * 0x5C + 1] = 3u; // all absent
    CHECK_EQ(0u, policy::countReplayDistinctSets(modeBuf));
    // 2P: Fox (7) + Marth (17) -> 2 sets.
    modeBuf[0x98 + 0 * 0x5C + 0] = 7u;  modeBuf[0x98 + 0 * 0x5C + 1] = 0u;
    modeBuf[0x98 + 1 * 0x5C + 0] = 17u; modeBuf[0x98 + 1 * 0x5C + 1] = 0u;
    CHECK_EQ(2u, policy::countReplayDistinctSets(modeBuf));
    // 4P with Zelda (0x0E) + Sheik (0x0F) shared set -> 3 distinct sets!
    modeBuf[0x98 + 2 * 0x5C + 0] = 0x0Eu; modeBuf[0x98 + 2 * 0x5C + 1] = 0u;
    modeBuf[0x98 + 3 * 0x5C + 0] = 0x0Fu; modeBuf[0x98 + 3 * 0x5C + 1] = 0u;
    CHECK_EQ(3u, policy::countReplayDistinctSets(modeBuf));
    // 4P with 4 distinct sets (Fox, Marth, Zelda, Falcon 0x09) -> 4 distinct sets.
    modeBuf[0x98 + 3 * 0x5C + 0] = 0x09u;
    CHECK_EQ(4u, policy::countReplayDistinctSets(modeBuf));

    // Opt-in OFF -> kPlanNone for stock replays, but armed SD .brep still loads playback engine.
    in.gameMode = policy::kMeleeGameMode;
    in.replayOptInEnabled = false;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideReplayLoad(in)));
    in.sdBrepArmed = true;
    CHECK_EQ(static_cast<int>(policy::kPlanMatchExtraAndReplay), static_cast<int>(policy::decideReplayLoad(in)));
    // Netplay ALWAYS blocked even when SD .brep is armed.
    in.isNetplayGct = true;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideReplayLoad(in)));
    in.isNetplayGct = false;
    in.sdBrepArmed = false;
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
    CHECK(game::replaySavestateAllowed(core, 3));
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

    // vWii Wiimote & Nunchuk Minus (-) custom chordHold masks fire takeover cleanly
    // without colliding with Nunchuk live Jump (C/kPadX) + Shield (Z/kPadZ) inputs.
    game::replayCoreReset(core, true);
    memset(btns, 0, sizeof(btns));
    u32 holds[game::kReplayMaxPorts];
    for (int p = 0; p < game::kReplayMaxPorts; p++)
    {
        holds[p] = game::kReplayChordHold;
    }
    holds[4] = game::kReplayChordHoldWiimote;
    holds[5] = game::kReplayChordHoldNunchuk;
    conn[5] = true;
    btns[4] = game::kReplayChordHoldWiimote | game::kReplayChordP1;
    CHECK_EQ(static_cast<int>(game::kReplayActTakeover),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, holds)));
    CHECK_EQ(0, target);
    CHECK_EQ(4, port);
    // Holding Nunchuk C (0x40000 | kPadX 0x400) + Z (kPadZ 0x10) while watching
    // must NOT fire chord CycleSpeed (only normal single-button Watch actions).
    btns[4] = 0u;
    btns[5] = 0x00040400u;
    CHECK_EQ(static_cast<int>(game::kReplayActJumpPrevMarker),
             static_cast<int>(game::replayPollChords(core, btns, conn, 4, target, port, holds)));
    btns[5] = 0x00040410u;
    CHECK_EQ(static_cast<int>(game::kReplayActTogglePlayPause),
             static_cast<int>(game::replayPollChords(core, btns, conn, 4, target, port, holds)));
    btns[5] = game::kReplayChordHoldNunchuk | game::kReplayChordP2;
    CHECK_EQ(static_cast<int>(game::kReplayActTakeover),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, holds)));
    CHECK_EQ(1, target);
    CHECK_EQ(5, port);

    // During live takeover on port 5, Nunchuk Jump (C) + Shield (Z) must NOT
    // trigger ReturnToWatch; Minus (-) + Z cleanly triggers ReturnToWatch.
    core.phase = game::kReplayActive;
    core.livePort = 5u;
    btns[5] = 0u;
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, holds)));
    btns[5] = 0x00040400u;
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, holds)));
    btns[5] = 0x00040410u;
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, holds)));
    btns[5] = game::kReplayChordHoldNunchuk;
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, holds)));
    btns[5] = game::kReplayChordHoldNunchuk | game::kReplayChordZ;
    CHECK_EQ(static_cast<int>(game::kReplayActReturnToWatch),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, holds)));
}

TEST(replay_takeover, stage2_cursor_snapshot_preroll_and_return_to_watch)
{
    // 1,168 B replay stream cursor snapshot pack + validate.
    CHECK_EQ(1168u, static_cast<u32>(game::kReplayCursorRawBytes));
    u8 keyRec[game::kReplayKeyRecBytes];
    u8 swTail[game::kReplayIpSwitchTailBytes];
    u8 scratch[game::kReplayScratchTailBytes];
    memset(keyRec, 0x11, sizeof(keyRec));
    memset(swTail, 0x22, sizeof(swTail));
    memset(scratch, 0x33, sizeof(scratch));

    game::ReplayCursorSnapshot snap;
    const u32 kReplayEnd = 0x91329E00u;
    CHECK(!game::replayCursorPack(snap, 300u, 0x100u, keyRec, swTail, scratch));
    CHECK(game::replayCursorPack(snap, 300u, kReplayEnd, keyRec, swTail, scratch));
    CHECK(game::replayCursorValidate(snap, kReplayEnd));
    CHECK(!game::replayCursorValidate(snap, kReplayEnd + 0x20u));
    CHECK_EQ(0x11u, snap.keyRecorder[0]);
    CHECK_EQ(0x22u, snap.ipSwitchTail[11]);
    CHECK_EQ(0x33u, snap.replayScratch[game::kReplayScratchTailBytes - 1]);

    // Rolling keyframe capture & 15f/30f/60f pre-roll planning.
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true);
    CHECK(!game::replayShouldCaptureKeyframe(core.keyframes, 30u, 180u));
    CHECK(game::replayShouldCaptureKeyframe(core.keyframes, 60u, 180u));
    CHECK_EQ(1u, game::replayRecordKeyframe(core.keyframes, 60u));
    CHECK(!game::replayShouldCaptureKeyframe(core.keyframes, 200u, 180u));
    CHECK(game::replayShouldCaptureKeyframe(core.keyframes, 240u, 180u));
    CHECK_EQ(2u, game::replayRecordKeyframe(core.keyframes, 240u));

    u8 slot = 0u;
    u32 burst = 0u;
    // At frame 270 with 30f pre-roll -> target 240 -> picks slot 2 with 0f burst!
    CHECK(game::replayPlanPreroll(core.keyframes, 270u, 30u, 300u, slot, burst));
    CHECK_EQ(2u, slot);
    CHECK_EQ(0u, burst);
    // At frame 270 with 60f pre-roll -> target 210 -> picks older slot 1 (frame 60) with 150f burst!
    CHECK(game::replayPlanPreroll(core.keyframes, 270u, 60u, 300u, slot, burst));
    CHECK_EQ(1u, slot);
    CHECK_EQ(150u, burst);

    // Activate takeover, then Return-to-Watch cleanly restores watching phase for re-takeover.
    CHECK(game::replayCoreActivate(core, 0, 4, game::kReplayOppLabCpu, 270u, 2));
    CHECK_EQ(static_cast<int>(game::kReplayActive), static_cast<int>(core.phase));
    CHECK(game::replayCoreReturnToWatch(core, 240u));
    CHECK_EQ(static_cast<int>(game::kReplayWatching), static_cast<int>(core.phase));
    CHECK_EQ(240u, core.watchFrame);
    CHECK(game::replayCoreActivate(core, 1, 4, game::kReplayOppStand, 360u, 2));
    CHECK_EQ(static_cast<int>(game::kReplayActive), static_cast<int>(core.phase));
    CHECK_EQ(1u, core.targetPlayer);
}

TEST(replay_takeover, stage3_method_b2_slice_capture_handoff_and_fast_forward)
{
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true);

    // Begin Method B2 capture for P2 opponent up to 180 frames.
    CHECK(game::replaySliceBeginCapture(core, 0, 0, 1, 180u));
    CHECK_EQ(static_cast<int>(game::kReplayCaptureSlice), static_cast<int>(core.phase));
    for (int f = 0; f < 50; f++)
    {
        CHECK(game::replaySliceRecordStep(core.slice, true));
    }
    // Replay EOF stops capture early at 50 frames cleanly.
    CHECK(!game::replaySliceRecordStep(core.slice, false));
    CHECK_EQ(50u, core.slice.capturedFrames);

    // Activate & start slice playback.
    CHECK(game::replayCoreActivate(core, 0, 0, game::kReplayOppReplaySlice, 400u, 2));
    CHECK(game::replaySliceStartPlayback(core));
    CHECK_EQ(static_cast<int>(game::kReplayRoleReplaySlice), static_cast<int>(game::replayRoleForPlayer(core, 1)));

    u16 idx = 999u;
    CHECK(game::replaySliceAdvancePlayback(core, false, idx));
    CHECK_EQ(0u, idx);
    CHECK(game::replaySliceAdvancePlayback(core, false, idx));
    CHECK_EQ(1u, idx);

    // Opponent gets hit -> hands off seamlessly from Replay Slice to Lab CPU!
    CHECK(!game::replaySliceAdvancePlayback(core, true, idx));
    CHECK_EQ(static_cast<int>(game::kReplayOppLabCpu), static_cast<int>(core.opponentMode));
    CHECK_EQ(static_cast<int>(game::kReplayRoleLabCpu), static_cast<int>(game::replayRoleForPlayer(core, 1)));

    // Runtime opponent mode cycling skips Replay Slice when no slice captured, includes it when present.
    CHECK_EQ(static_cast<int>(game::kReplayOppGameAi), static_cast<int>(game::replayCoreCycleOpponentMode(core, true)));
    CHECK_EQ(static_cast<int>(game::kReplayOppReplaySlice), static_cast<int>(game::replayCoreCycleOpponentMode(core, true)));
    CHECK_EQ(static_cast<int>(game::kReplayOppStand), static_cast<int>(game::replayCoreCycleOpponentMode(core, true)));
    core.opponentMode = static_cast<u8>(game::kReplayOppGameAi);
    CHECK_EQ(static_cast<int>(game::kReplayOppStand), static_cast<int>(game::replayCoreCycleOpponentMode(core, false)));

    // P3/P4 chords + Wii/Classic port + Watching fast-forward + Active chords.
    game::replayCoreReset(core, true);
    u32 btns[game::kReplayMaxPorts];
    bool conn[game::kReplayMaxPorts];
    memset(btns, 0, sizeof(btns));
    memset(conn, 0, sizeof(conn));
    conn[5] = true; // Wii port 6
    int target = -1, port = -1;
    btns[5] = game::kReplayChordHold | game::kReplayChordP3;
    CHECK_EQ(static_cast<int>(game::kReplayActTakeover),
             static_cast<int>(game::replayPollChords(core, btns, conn, 4, target, port)));
    CHECK_EQ(2, target);
    CHECK_EQ(5, port);

    btns[5] = game::kReplayChordHold | game::kReplayChordZ;
    CHECK_EQ(static_cast<int>(game::kReplayActCycleSpeed),
             static_cast<int>(game::replayPollChords(core, btns, conn, 4, target, port)));

    // Exact maxFrames cap accepts final frame (maxFrames - 1) and stops next call.
    game::ReplayTakeoverCore capCore;
    game::replayCoreReset(capCore, true);
    CHECK(game::replaySliceBeginCapture(capCore, 0, 0, 1, 3u));
    CHECK(game::replaySliceRecordStep(capCore.slice, true)); // frame 0
    CHECK(game::replaySliceRecordStep(capCore.slice, true)); // frame 1
    CHECK(game::replaySliceRecordStep(capCore.slice, true)); // frame 2 (final accepted!)
    CHECK_EQ(3u, capCore.slice.capturedFrames);
    CHECK_EQ(0u, capCore.slice.capturing);
    CHECK(!game::replaySliceRecordStep(capCore.slice, true)); // already done

    // Dynamic OSGetTick-throttled fast-forward budget capping (12 ms Wii sim cap).
    CHECK_EQ(1u, game::replayComputeFastForwardSteps(1u, 3000u));
    CHECK_EQ(4u, game::replayComputeFastForwardSteps(8u, 3000u, 12000u));
    CHECK_EQ(8u, game::replayComputeFastForwardSteps(8u, 1200u, 12000u));
    CHECK_EQ(1u, game::replayComputeFastForwardSteps(4u, 15000u, 12000u));
    CHECK_EQ(-179, game::replayStepBudgetForSteps(4u));
}

TEST(replay_takeover, external_bridge_mailbox_boot_token_and_offline_policy_gate)
{
    CHECK_EQ(64u, static_cast<u32>(sizeof(replay::ExternalReplayBridge)));
    CHECK_EQ(16u, static_cast<u32>(sizeof(replay::BootToken)));
    CHECK_EQ(8u, static_cast<u32>(sizeof(replay::SliceFrame)));

    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    replay::bridgeInit(block);
    replay::ExternalReplayBridge* br = replay::bridgeIn(block);
    REQUIRE(br != NULL);
    CHECK_EQ(static_cast<u32>(replay::kBridgeMagic), br->magic);
    CHECK(!replay::bridgeOfflinePlaybackArmed(block));

    // Live netplay or missing either offline flag or bad CRC MUST NOT arm the bridge.
    br->sourceKind = replay::kSrcBrawlOnline;
    br->flags = replay::kFlagOfflinePlayback;
    br->headerCrc = replay::bridgeHeaderCrc(br->flags, br->sourceKind, br->totalFrames);
    CHECK(!replay::bridgeOfflinePlaybackArmed(block));
    br->flags = replay::kFlagNetplayInactive;
    br->headerCrc = replay::bridgeHeaderCrc(br->flags, br->sourceKind, br->totalFrames);
    CHECK(!replay::bridgeOfflinePlaybackArmed(block));
    replay::bridgeArmHost(*br, replay::kSrcBrawlOnline, replay::kFlagSliceSupported, 3600u, 0x03u);
    CHECK(replay::bridgeOfflinePlaybackArmed(block));
    br->headerCrc ^= 1u;
    CHECK(!replay::bridgeOfflinePlaybackArmed(block));
    replay::bridgeArmHost(*br, replay::kSrcBrawlOnline, replay::kFlagSliceSupported, 3600u, 0x03u);
    CHECK(replay::bridgeOfflinePlaybackArmed(block));

    // BootToken CRC verification rejects tampering and accepts exact match.
    replay::BootToken tok;
    memset(&tok, 0, sizeof(tok));
    tok.magic = replay::kBridgeMagic;
    tok.flags = static_cast<u32>(replay::kFlagOfflinePlayback | replay::kFlagNetplayInactive);
    tok.crc = replay::bridgeTokenCrc(tok.magic, tok.flags);
    CHECK(replay::bridgeBootTokenValid(&tok));
    tok.flags = static_cast<u32>(replay::kFlagOfflinePlayback);
    CHECK(!replay::bridgeBootTokenValid(&tok)); // CRC mismatch
    tok.crc = replay::bridgeTokenCrc(tok.magic, tok.flags);
    CHECK(!replay::bridgeBootTokenValid(&tok)); // missing kFlagNetplayInactive

    // Load policy gate for external bridge offline playback (sqVsMelee + kMeleeGameMode).
    policy::ExternalReplayGateInput in;
    in.sceneIsMelee = true;
    in.isSqVsMelee = true;
    in.gameMode = policy::kMeleeGameMode;
    in.bridgeArmed = true;
    CHECK_EQ(static_cast<int>(policy::kPlanMatchExtraAndReplay), static_cast<int>(policy::decideExternalReplayLoad(in)));

    // Unarmed bridge, non-VS sequence, or non-melee mode hard-blocks.
    in.bridgeArmed = false;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideExternalReplayLoad(in)));
    in.bridgeArmed = true;
    in.isSqVsMelee = false;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideExternalReplayLoad(in)));
    in.isSqVsMelee = true;
    in.gameMode = policy::kTrainingGameMode;
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideExternalReplayLoad(in)));
}

TEST(replay_takeover, preroll_events_bookmarks_and_pause_modal_state_machine)
{
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true, game::kReplaySrcExternalBridge);
    CHECK_EQ(static_cast<u8>(game::kReplaySrcExternalBridge), core.sourceKind);
    CHECK_EQ(30u, core.keyframes.prerollFrames);

    // Pre-Roll cycle: 30 -> 60 -> 0 -> 15 -> 30.
    CHECK_EQ(60u, game::replayCyclePreroll(30u, 1));
    CHECK_EQ(0u, game::replayCyclePreroll(60u, 1));
    CHECK_EQ(15u, game::replayCyclePreroll(0u, 1));
    CHECK_EQ(30u, game::replayCyclePreroll(15u, 1));
    CHECK_EQ(15u, game::replayCyclePreroll(30u, -1));

    // Pre-Roll burst + countdown progression.
    CHECK(game::replayBeginPreroll(core, 1, 0, game::kReplayOppLabCpu, 45u, 3u));
    CHECK_EQ(static_cast<u8>(game::kReplayPrerollBurst), core.phase);
    CHECK_EQ(45u, core.prerollBurstRemaining);
    core.phase = static_cast<u8>(game::kReplayPrerollCountdown);
    CHECK(!game::replayStepPrerollCountdown(core)); // 3 -> 2
    CHECK(!game::replayStepPrerollCountdown(core)); // 2 -> 1
    CHECK(game::replayStepPrerollCountdown(core));  // 1 -> 0 -> engage!

    // Auto event detection (stock loss + heavy hit >= 12% + cooldown) & 1-tap bookmark.
    game::replayCoreReset(core, true);
    u8 alive[4] = {1, 1, 0, 0};
    u16 pcts[4] = {0, 0, 0, 0};
    game::replayDetectEvents(core, 100u, alive, pcts, 2);
    CHECK_EQ(0u, core.markers.count);
    pcts[1] = 14u; // +14% heavy hit -> amber marker
    game::replayDetectEvents(core, 120u, alive, pcts, 2);
    CHECK_EQ(1u, core.markers.count);
    CHECK_EQ(static_cast<u8>(game::kReplayMarkHeavyHit), core.markers.items[0].kind);
    pcts[1] = 28u; // within cooldown (< 20f) -> suppressed
    game::replayDetectEvents(core, 130u, alive, pcts, 2);
    CHECK_EQ(1u, core.markers.count);
    alive[1] = 0u; // stock loss -> crimson marker
    game::replayDetectEvents(core, 200u, alive, pcts, 2);
    CHECK_EQ(2u, core.markers.count);
    CHECK_EQ(static_cast<u8>(game::kReplayMarkStock), core.markers.items[1].kind);

    // Bare D-Up tap while watching cycles armed port; D-Right emits 1-tap bookmark.
    u32 btns[game::kReplayMaxPorts];
    bool conn[game::kReplayMaxPorts];
    memset(btns, 0, sizeof(btns));
    memset(conn, 0, sizeof(conn));
    conn[0] = true;
    btns[0] = game::kReplayChordDUp;
    int target = -1, port = -1;
    CHECK_EQ(static_cast<int>(game::kReplayActCyclePort),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    CHECK_EQ(-1, target);
    btns[0] = 0x0002u; // D-Right
    CHECK_EQ(static_cast<int>(game::kReplayActBookmark),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));

    // Pause Modal: while watching, Return-to-Watch & Export are disabled; navigation skips them.
    core.modal.open = 1u;
    core.modal.cursor = static_cast<u8>(game::kReplayRowBookmark);
    CHECK_EQ(static_cast<int>(game::kReplayModalCmdNone),
             static_cast<int>(game::replayModalStep(core, false, true, false, false, false, false, 2)));
    CHECK_EQ(static_cast<u8>(game::kReplayRowVanillaPause), core.modal.cursor);
    // Pressing A on Takeover P1 closes modal and emits command.
    core.modal.cursor = static_cast<u8>(game::kReplayRowTakeoverP1);
    CHECK_EQ(static_cast<int>(game::kReplayModalCmdTakeoverP1),
             static_cast<int>(game::replayModalStep(core, false, false, false, false, true, false, 2)));
    CHECK_EQ(0u, core.modal.open);

    // While active as P1: Takeover P1 row resumes (closes modal), Takeover P2 row switches target!
    CHECK(game::replayCoreActivate(core, 0, 0, game::kReplayOppLabCpu, 300u, 2));
    CHECK(!game::replayCanSwitchTarget(core, true, false, false, 2, 0, 0));
    CHECK(game::replayCanSwitchTarget(core, true, false, false, 2, 1, 0));
    core.modal.open = 1u;
    core.modal.cursor = static_cast<u8>(game::kReplayRowTakeoverP1);
    CHECK_EQ(static_cast<int>(game::kReplayModalCmdClose),
             static_cast<int>(game::replayModalStep(core, false, false, false, false, true, false, 2)));
    core.modal.open = 1u;
    core.modal.cursor = static_cast<u8>(game::kReplayRowExportMoment);
    CHECK(game::replayModalRowEnabled(core, game::kReplayRowExportMoment, 2));
    CHECK_EQ(static_cast<int>(game::kReplayModalCmdExportMoment),
             static_cast<int>(game::replayModalStep(core, false, false, false, false, true, false, 2)));
}

TEST(replay_takeover, gf_slice_translation_and_footstool_best_slot)
{
    CHECK_EQ(0x0001u, game::replayGfToIpButtons(0x0100u)); // A -> Attack
    CHECK_EQ(0x0002u, game::replayGfToIpButtons(0x0200u)); // B -> Special
    CHECK_EQ(0x0004u, game::replayGfToIpButtons(0x0400u)); // X -> Jump
    CHECK_EQ(0x0004u, game::replayGfToIpButtons(0x0800u)); // Y -> Jump
    CHECK_EQ(0x0008u, game::replayGfToIpButtons(0x0040u)); // L -> Guard
    CHECK_EQ(0x0008u, game::replayGfToIpButtons(0x0020u)); // R -> Guard
    CHECK_EQ(0x0009u, game::replayGfToIpButtons(0x0010u)); // Z -> Attack | Guard
    CHECK_EQ(0x0400u, game::replayGfToIpButtons(0x0008u)); // D-Up
    CHECK_EQ(0x1000u, game::replayGfToIpButtons(0x0004u)); // D-Down
    CHECK_EQ(0x2800u, game::replayGfToIpButtons(0x0001u)); // D-Left
    CHECK_EQ(0x4800u, game::replayGfToIpButtons(0x0002u)); // D-Right
    CHECK_EQ(0u, game::replayGfToIpButtons(0u));

    CHECK(game::replayNormStick(0) == 0.0f);
    CHECK(game::replayNormStick(80) == 1.0f);
    CHECK(game::replayNormStick(-80) == -1.0f);
    CHECK(game::replayNormStick(127) == 1.0f);
    CHECK(game::replayNormStick(-128) == -1.0f);
    CHECK(game::replayNormStick(40) > 0.49f && game::replayNormStick(40) < 0.51f);

    // Footstool & AGT (drill ID 18) must map to PB slot 26, never Max Combo slot 18.
    CHECK_EQ(static_cast<u8>(drills::kBestSlotFootstool),
             drills::drillBestSlot(drills::kDrillFootstool));
    CHECK(drills::drillBestSlot(drills::kDrillFootstool) != drills::kBestSlotMaxCombo);

    // Fast-forward end clamp: 1x never clamps; stream end, match end, or <=60f to known end clamps.
    CHECK(!game::replayShouldClampFastForward(1u, false, false, 999u, 1000u));
    CHECK(!game::replayShouldClampFastForward(4u, true, true, 500u, 0u));
    CHECK(game::replayShouldClampFastForward(4u, false, true, 500u, 0u));
    CHECK(game::replayShouldClampFastForward(4u, true, false, 500u, 0u));
    CHECK(!game::replayShouldClampFastForward(4u, true, true, 939u, 1000u));
    CHECK(game::replayShouldClampFastForward(4u, true, true, 940u, 1000u));
    CHECK(game::replayShouldClampFastForward(4u, true, true, 10u, 60u));
    CHECK(game::replayShouldClampFastForward(4u, true, true, 0xFFFFFFF0u, 1000u));
}

TEST(replay_takeover, stream_d_ergonomics_markers_divergence_and_live_start)
{
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true);
    u32 btns[game::kReplayMaxPorts];
    bool conn[game::kReplayMaxPorts];
    memset(btns, 0, sizeof(btns));
    memset(conn, 0, sizeof(conn));
    conn[0] = true;
    int target = -1, port = -1;

    // Watch 1-button ergonomics: A takes over armed port, D-Down cycles forward,
    // X/Y jump markers, Z toggles pause, B hides HUD, hold R sets ffHoldActive.
    core.armedPlayer = 1u;
    btns[0] = 0x0100u; // A
    CHECK_EQ(static_cast<int>(game::kReplayActTakeover),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    CHECK_EQ(1, target);
    CHECK_EQ(0, port);

    btns[0] = 0x0004u; // D-Down
    CHECK_EQ(static_cast<int>(game::kReplayActCyclePort),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    CHECK_EQ(1, target);

    btns[0] = 0x0400u; // X
    CHECK_EQ(static_cast<int>(game::kReplayActJumpPrevMarker),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    btns[0] = 0x0800u; // Y
    CHECK_EQ(static_cast<int>(game::kReplayActJumpNextMarker),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    btns[0] = 0x0010u; // Z
    CHECK_EQ(static_cast<int>(game::kReplayActTogglePlayPause),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    btns[0] = 0x0200u; // B
    CHECK_EQ(static_cast<int>(game::kReplayActToggleHud),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));

    // Hold R without L engages temporary 4x fast-forward; releasing clears it.
    btns[0] = 0x0020u; // R
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    CHECK_EQ(1u, core.ffHoldActive);
    btns[0] = 0u;
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    CHECK_EQ(0u, core.ffHoldActive);

    // Marker jump planner: -60f lead + 4s (240f) music-player Prev rule + wrap.
    game::ReplayMarkerRing ring;
    memset(&ring, 0, sizeof(ring));
    u32 jumpTarget = 0u;
    CHECK(!game::replayPlanMarkerJump(ring, 500u, 1, jumpTarget));
    game::replayRecordMarker(ring, 600u, game::kReplayMarkStock, 0u);    // lead 540
    game::replayRecordMarker(ring, 300u, game::kReplayMarkBookmark, 0u); // lead 240 (unsorted input)
    game::replayRecordMarker(ring, 450u, game::kReplayMarkStock, 1u);    // lead 390
    game::replayRecordMarker(ring, 350u, game::kReplayMarkHeavyHit, 0u); // ignored by X/Y

    CHECK(game::replayPlanMarkerJump(ring, 100u, 1, jumpTarget));
    CHECK_EQ(240u, jumpTarget);
    CHECK(game::replayPlanMarkerJump(ring, 240u, 1, jumpTarget));
    CHECK_EQ(390u, jumpTarget);
    CHECK(game::replayPlanMarkerJump(ring, 540u, 1, jumpTarget));
    CHECK_EQ(240u, jumpTarget); // wraps to first

    // Prev (>4s past lead 540 -> restart 540; <=4s at/after 540 -> jump back to 390).
    CHECK(game::replayPlanMarkerJump(ring, 900u, -1, jumpTarget));
    CHECK_EQ(540u, jumpTarget);
    CHECK(game::replayPlanMarkerJump(ring, 540u, -1, jumpTarget));
    CHECK_EQ(390u, jumpTarget);
    CHECK(game::replayPlanMarkerJump(ring, 420u, -1, jumpTarget));
    CHECK_EQ(240u, jumpTarget);
    CHECK(game::replayPlanMarkerJump(ring, 250u, -1, jumpTarget));
    CHECK_EQ(540u, jumpTarget); // wraps to last

    // 2-frame divergence defense: >0.5u position drift or status mismatch on 2 consecutive frames.
    u8 divF = 0u;
    CHECK(!game::replayCheckSliceDivergence(divF, 0.3f, 0.3f, 10, 10)); // dist^2=0.18 <= 0.25
    CHECK_EQ(0u, divF);
    CHECK(!game::replayCheckSliceDivergence(divF, 0.6f, 0.0f, 10, 10)); // 1st diverged frame
    CHECK_EQ(1u, divF);
    CHECK(!game::replayCheckSliceDivergence(divF, 0.0f, 0.0f, 10, 10)); // recovers -> resets
    CHECK_EQ(0u, divF);
    CHECK(!game::replayCheckSliceDivergence(divF, 0.0f, 0.0f, 11, 10)); // status mismatch #1
    CHECK(game::replayCheckSliceDivergence(divF, 0.0f, 0.0f, 11, 10));  // status mismatch #2 -> handoff!

    // Try Ends auto-retry trigger & modal row cycling.
    CHECK_EQ(static_cast<u8>(game::kReplayTryComboDrops), game::replayCycleTryEnd(game::kReplayTryManual, 1));
    CHECK_EQ(static_cast<u8>(game::kReplayTry20s), game::replayCycleTryEnd(game::kReplayTryManual, -1));
    u8 wasInCombo = 0u;
    CHECK(!game::replayTryEndTriggered(game::kReplayTryManual, 5000u, false, wasInCombo));
    CHECK(!game::replayTryEndTriggered(game::kReplayTryComboDrops, 10u, false, wasInCombo));
    CHECK(!game::replayTryEndTriggered(game::kReplayTryComboDrops, 10u, true, wasInCombo));
    CHECK_EQ(1u, wasInCombo);
    CHECK(!game::replayTryEndTriggered(game::kReplayTryComboDrops, 14u, false, wasInCombo));
    CHECK(game::replayTryEndTriggered(game::kReplayTryComboDrops, 15u, false, wasInCombo));
    CHECK(!game::replayTryEndTriggered(game::kReplayTry10s, 599u, false, wasInCombo));
    CHECK(game::replayTryEndTriggered(game::kReplayTry10s, 600u, false, wasInCombo));
    CHECK(!game::replayTryEndTriggered(game::kReplayTry20s, 1199u, false, wasInCombo));
    CHECK(game::replayTryEndTriggered(game::kReplayTry20s, 1200u, false, wasInCombo));

    // Live Takeover Start tap (<36f) -> Retry; Hold Start (>=36f) -> Return to Watch; B never triggers anything.
    CHECK(game::replayCoreActivate(core, 0, 0, game::kReplayOppLabCpu, 500u, 2));
    CHECK_EQ(static_cast<u8>(game::kReplayLockRingFrames), core.lockRingTimer);
    CHECK_EQ(static_cast<u8>(game::kReplayBodyFlashFrames), core.bodyFlashTimer);
    CHECK_EQ(static_cast<u8>(game::kReplayYouBeaconFrames), core.youTagTimer);
    game::replayTickVisualTimers(core);
    CHECK_EQ(static_cast<u8>(game::kReplayLockRingFrames - 1u), core.lockRingTimer);

    // Quick Start tap (5 frames then release) -> Retry.
    for (int f = 0; f < 5; f++)
    {
        CHECK_EQ(static_cast<int>(game::kReplayActNone),
                 static_cast<int>(game::replayLiveStartStep(core, true, false)));
    }
    CHECK_EQ(static_cast<int>(game::kReplayActRetry),
             static_cast<int>(game::replayLiveStartStep(core, false, false)));

    // Holding Start for 36 frames -> Return to Watch.
    for (int f = 0; f < static_cast<int>(game::kReplayHoldStartFrames) - 1; f++)
    {
        CHECK_EQ(static_cast<int>(game::kReplayActNone),
                 static_cast<int>(game::replayLiveStartStep(core, true, false)));
    }
    CHECK_EQ(static_cast<int>(game::kReplayActReturnToWatch),
             static_cast<int>(game::replayLiveStartStep(core, true, false)));

    // Modal Try Ends row cycles via Left/Right and A.
    core.modal.open = 1u;
    core.modal.cursor = static_cast<u8>(game::kReplayRowTryEnds);
    CHECK_EQ(static_cast<int>(game::kReplayModalCmdNone),
             static_cast<int>(game::replayModalStep(core, false, false, false, true, false, false, 2)));
    CHECK_EQ(static_cast<u8>(game::kReplayTryComboDrops), core.tryEndMode);

    // Hide Short Games (<30s = 1800f) browser filter; unknown length (0) always shown.
    CHECK(game::replayShouldShowInBrowser(0u, true));
    CHECK(game::replayShouldShowInBrowser(600u, false));
    CHECK(!game::replayShouldShowInBrowser(1799u, true));
    CHECK(game::replayShouldShowInBrowser(1800u, true));

    // Combo extension status coverage for Auto-Retry "Combo Ends" (grabs, knockdown, bury, footstool).
    CHECK(game::replayIsComboExtensionStatus(0x00, 1));    // hitstun > 0
    CHECK(game::replayIsComboExtensionStatus(0x3E, 0));    // CaptureWait (grabbed)
    CHECK(game::replayIsComboExtensionStatus(0x4D, 0));    // DownWait (knockdown)
    CHECK(game::replayIsComboExtensionStatus(0x70, 0));    // TreadDamageAir (footstool)
    CHECK(game::replayIsComboExtensionStatus(0xC7, 0));    // Bury
    CHECK(game::replayIsComboExtensionStatus(0x5A, 0));    // FuraFura (shield break)
    CHECK(!game::replayIsComboExtensionStatus(0x00, 0));   // Wait
    CHECK(!game::replayIsComboExtensionStatus(0x0E, 0));   // Fall
}

TEST(replay_takeover, watch_paused_step_one_frame_dpad_left_retry_and_opp_order)
{
    // Default Original Inputs sits leftmost (index 0) and round-trips cleanly.
    CHECK_EQ(0u, game::replayOppModeToMenuIdx(game::kReplayOppReplaySlice));
    CHECK_EQ(1u, game::replayOppModeToMenuIdx(game::kReplayOppLabCpu));
    CHECK_EQ(2u, game::replayOppModeToMenuIdx(game::kReplayOppGameAi));
    CHECK_EQ(3u, game::replayOppModeToMenuIdx(game::kReplayOppStand));
    for (u8 idx = 0u; idx < 4u; idx++)
    {
        CHECK_EQ(idx, game::replayOppModeToMenuIdx(game::replayMenuIdxToOppMode(idx)));
    }

    // Watch-paused R tap steps +1f without engaging 4x fast-forward hold.
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true);
    core.watchPaused = 1u;
    u32 btns[game::kReplayMaxPorts];
    bool conn[game::kReplayMaxPorts];
    memset(btns, 0, sizeof(btns));
    memset(conn, 0, sizeof(conn));
    conn[0] = true;
    int target = -1, port = -1;
    btns[0] = 0x0020u; // R tap while paused
    CHECK_EQ(static_cast<int>(game::kReplayActStepOneFrame),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    CHECK_EQ(0u, core.ffHoldActive);
    // Holding R while paused does not re-fire every frame.
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    btns[0] = 0u;
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));

    // Live Takeover: bare D-Pad Left on livePort triggers Instant Retry; non-live port ignored.
    CHECK(game::replayCoreActivate(core, 0, 0, game::kReplayOppReplaySlice, 300u, 2));
    conn[1] = true;
    btns[1] = 0x0001u; // D-Left on non-live port 2
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    btns[0] = 0x0001u; // D-Left on live port 1
    CHECK_EQ(static_cast<int>(game::kReplayActRetry),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port)));
    CHECK_EQ(0, port);
}

TEST(replay_takeover, sparse_ports_and_4p_savestate_retry_gate)
{
    // Non-contiguous 2P replay on P1 + P3 (mask 0x05) and P2 + P4 (mask 0x0A).
    CHECK_EQ(0u, game::replayFirstOccupiedPort(0x05u, 2));
    CHECK_EQ(1u, game::replayFirstOccupiedPort(0x0Au, 2));
    CHECK_EQ(2u, game::replayStepOccupiedPort(0u, 0x05u, 1, 2));
    CHECK_EQ(0u, game::replayStepOccupiedPort(2u, 0x05u, 1, 2));
    CHECK_EQ(2u, game::replayStepOccupiedPort(0u, 0x05u, -1, 2));
    CHECK_EQ(1u, game::replayStepOccupiedPort(0u, 0x0Au, 1, 2)); // unoccupied P1 snaps to P2
    CHECK_EQ(3u, game::replayStepOccupiedPort(1u, 0x0Au, 1, 2));
    CHECK_EQ(1u, game::replayStepOccupiedPort(3u, 0x0Au, -1, 2));

    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true, game::kReplaySrcSdBrep);
    core.armedPlayer = 0u; // P1 is unoccupied in P2+P4 (0x0A)
    u32 btns[game::kReplayMaxPorts];
    bool conn[game::kReplayMaxPorts];
    memset(btns, 0, sizeof(btns));
    memset(conn, 0, sizeof(conn));
    conn[0] = true;
    int target = -1, port = -1;

    // Pressing A in P2+P4 snaps unoccupied armedPlayer=0 to P2 (index 1).
    btns[0] = 0x0100u;
    CHECK_EQ(static_cast<int>(game::kReplayActTakeover),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, NULL, 0x0Au)));
    CHECK_EQ(1, target);
    btns[0] = 0u;
    (void)game::replayPollChords(core, btns, conn, 2, target, port, NULL, 0x0Au);

    // L+R+Y targets P4 (index 3) even though fighterCount == 2!
    btns[0] = game::kReplayChordHold | game::kReplayChordP4;
    CHECK_EQ(static_cast<int>(game::kReplayActTakeover),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, NULL, 0x0Au)));
    CHECK_EQ(3, target);
    btns[0] = game::kReplayChordHold;
    (void)game::replayPollChords(core, btns, conn, 2, target, port, NULL, 0x0Au);

    // L+R+X (P3) is rejected when P3 is absent in 0x0A.
    btns[0] = game::kReplayChordHold | game::kReplayChordP3;
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, NULL, 0x0Au)));

    // Savestate Retry gate: allowed in 2P/3P, blocked in 4P.
    CHECK(game::replayCoreActivate(core, 1, 0, game::kReplayOppLabCpu, 300u, 2));
    CHECK(game::replaySavestateAllowed(core, 2));
    CHECK(game::replaySavestateAllowed(core, 3));
    CHECK(!game::replaySavestateAllowed(core, 4));
}

TEST(replay_takeover, bridge_init_and_arm_preserve_vault_takeover_pref)
{
    u8 block[iface::kSettingsBlockSize];
    memset(block, 0xA5, sizeof(block));

    // Uninitialized block resets vaultTakeoverPref to 0 (no garbage preserved).
    replay::bridgeInit(block);
    CHECK_EQ(0, static_cast<int>(replay::bridgeVaultTakeoverPref(block)));

    // Once set, arming SD .brep and clearing it must preserve the Vault toggle.
    replay::bridgeSetVaultTakeoverPref(block, true);
    CHECK_EQ(2, static_cast<int>(replay::bridgeVaultTakeoverPref(block)));

    replay::ExternalReplayBridge* b = replay::bridgeIn(block);
    CHECK(b != NULL);
    replay::bridgeArmSdBrep(*b, 0x90123400u, 1200u, 2u);
    CHECK(replay::bridgeSdBrepArmed(block));
    CHECK_EQ(2, static_cast<int>(replay::bridgeVaultTakeoverPref(block)));

    replay::bridgeClearSdBrep(block);
    CHECK(!replay::bridgeSdBrepArmed(block));
    CHECK_EQ(2, static_cast<int>(replay::bridgeVaultTakeoverPref(block)));
}

TEST(replay_takeover, short_replay_browser_filter_and_settings_default)
{
    // Controls > Hide Short Replays defaults On (1) and clamps cleanly.
    main::resetSettings();
    CHECK_EQ(1, static_cast<int>(main::settings().controls.hideShortReplays));
    main::settings().controls.hideShortReplays = 7;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(1, static_cast<int>(main::settings().controls.hideShortReplays));

    // Boundary checks on replayShouldShowInBrowser (kReplayShortGameFrames = 1800 = 30s).
    CHECK(game::replayShouldShowInBrowser(0u, true));
    CHECK(!game::replayShouldShowInBrowser(1u, true));
    CHECK(!game::replayShouldShowInBrowser(1799u, true));
    CHECK(game::replayShouldShowInBrowser(1800u, true));
    CHECK(game::replayShouldShowInBrowser(5400u, true));
    CHECK(game::replayShouldShowInBrowser(300u, false));

    // Progressive hydration: unread (ready=0) & invalid (ready=0) stay visible and are NOT counted as short;
    // ready entries with 0 < frameCount < 1800 are filtered & counted; selection tracks the same entry!
    const u8 ready[5] = {1u, 1u, 0u, 1u, 1u};
    const u32 frames[5] = {600u, 2400u, 0u, 1799u, 1800u};
    u8 vis[5];
    int visCount = 0, hidden = 0;

    // Selected entry index 4 (1800f) moves to visible row 2 when entries 0 and 3 are hidden.
    int row = game::replayFilterBrowserEntries(ready, frames, 5, true, 4, 4, vis, visCount, hidden);
    CHECK_EQ(3, visCount);
    CHECK_EQ(2, hidden);
    CHECK_EQ(1, static_cast<int>(vis[0]));
    CHECK_EQ(2, static_cast<int>(vis[1]));
    CHECK_EQ(4, static_cast<int>(vis[2]));
    CHECK_EQ(2, row);

    // If the currently selected entry itself is hidden (index 3), cursor clamps safely within visCount.
    row = game::replayFilterBrowserEntries(ready, frames, 5, true, 3, 4, vis, visCount, hidden);
    CHECK_EQ(3, visCount);
    CHECK_EQ(2, row);

    // Turning Hide Short Replays Off shows all 5 entries with 0 hidden.
    row = game::replayFilterBrowserEntries(ready, frames, 5, false, 4, 2, vis, visCount, hidden);
    CHECK_EQ(5, visCount);
    CHECK_EQ(0, hidden);
    CHECK_EQ(4, row);

    // All-short case yields 0 visible, hidden == count, row == 0.
    const u8 allReady[2] = {1u, 1u};
    const u32 allShort[2] = {120u, 1799u};
    row = game::replayFilterBrowserEntries(allReady, allShort, 2, true, 1, 1, vis, visCount, hidden);
    CHECK_EQ(0, visCount);
    CHECK_EQ(2, hidden);
    CHECK_EQ(0, row);
}

TEST(replay_takeover, sideways_wiimote_bare_dleft_walks_and_minus_dleft_retries)
{
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true, game::kReplaySrcSdBrep);
    CHECK(game::replayCoreActivate(core, 0, 4, game::kReplayOppLabCpu, 300u, 2));

    u32 btns[game::kReplayMaxPorts];
    u32 holds[game::kReplayMaxPorts];
    u8 ctypes[game::kReplayMaxPorts];
    bool conn[game::kReplayMaxPorts];
    memset(btns, 0, sizeof(btns));
    memset(holds, 0, sizeof(holds));
    memset(ctypes, 0, sizeof(ctypes));
    memset(conn, 0, sizeof(conn));
    conn[4] = true;
    holds[4] = game::kReplayChordHoldWiimote;
    ctypes[4] = 2u; // gfPadType::WIIMOTE

    int target = -1, port = -1;
    // Bare D-Pad Left on Sideways Wiimote must NOT trigger Retry (walks left).
    btns[4] = 0x0001u;
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, holds, 0u, ctypes)));

    // Release, then hold Minus + D-Pad Left -> triggers Instant Retry.
    btns[4] = game::kReplayChordHoldWiimote;
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, holds, 0u, ctypes)));
    btns[4] = game::kReplayChordHoldWiimote | 0x0001u;
    CHECK_EQ(static_cast<int>(game::kReplayActRetry),
             static_cast<int>(game::replayPollChords(core, btns, conn, 2, target, port, holds, 0u, ctypes)));
    CHECK_EQ(4, port);
}

TEST(replay_takeover, mid_takeover_target_switch_invalidates_stale_opponent_slice)
{
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true, game::kReplaySrcSqReplay);
    // Start active takeover on P1 with a captured slice belonging to opponent P2 (player 1).
    core.slice.opponentPlayer = 1u;
    core.slice.capturedFrames = 90u;
    CHECK(game::replayCoreActivate(core, 0, 0, game::kReplayOppReplaySlice, 200u, 2));
    CHECK(game::replaySliceStartPlayback(core));
    CHECK_EQ(1u, core.slice.active);
    CHECK(game::replaySliceValidForTarget(core, 0));

    // Switch active Human target to P2 (player 1): stale P2 slice must be cleared and
    // opponentMode downgraded to Lab CPU so P2 is never hijacked by its own old slice.
    CHECK(game::replayCoreActivate(core, 1, 0, game::kReplayOppReplaySlice, 200u, 2));
    CHECK_EQ(0u, core.slice.capturedFrames);
    CHECK_EQ(0u, core.slice.active);
    CHECK_EQ(static_cast<int>(game::kReplayOppLabCpu), static_cast<int>(core.opponentMode));
    CHECK(!game::replaySliceStartPlayback(core));

    // Even if a stale slice somehow remains with opponentPlayer == targetPlayer,
    // cycling opponentMode skips ReplaySlice and advancePlayback refuses to run.
    core.slice.opponentPlayer = 1u;
    core.slice.capturedFrames = 60u;
    core.slice.active = 1u;
    core.opponentMode = static_cast<u8>(game::kReplayOppReplaySlice);
    u16 frameOut = 0u;
    CHECK(!game::replaySliceAdvancePlayback(core, false, frameOut));
    game::ReplayOpponentMode nextMode = game::replayCoreCycleOpponentMode(core, true, 1);
    CHECK(nextMode != game::kReplayOppReplaySlice);
    CHECK_EQ(0u, core.slice.active);
}

TEST(replay_takeover, heavy_hits_never_evict_stocks_or_bookmarks_and_bookmark_count_tracks_eviction)
{
    game::ReplayMarkerRing ring;
    memset(&ring, 0, sizeof(ring));

    // Seed 2 bookmarks + 2 stock losses, then flood with 40 heavy hits.
    CHECK(game::replayRecordMarker(ring, 100u, game::kReplayMarkBookmark, 0u));
    CHECK(game::replayRecordMarker(ring, 200u, game::kReplayMarkStock, 1u));
    CHECK(game::replayRecordMarker(ring, 300u, game::kReplayMarkBookmark, 0u));
    CHECK(game::replayRecordMarker(ring, 400u, game::kReplayMarkStock, 0u));
    CHECK_EQ(2u, ring.bookmarkCount);
    for (u32 i = 0u; i < 40u; i++)
    {
        game::replayRecordMarker(ring, 500u + i * 30u, game::kReplayMarkHeavyHit, 0u);
    }
    int stocks = 0;
    int bookmarks = 0;
    for (int i = 0; i < static_cast<int>(ring.count); i++)
    {
        if (ring.items[i].kind == static_cast<u8>(game::kReplayMarkStock)) stocks++;
        if (ring.items[i].kind == static_cast<u8>(game::kReplayMarkBookmark)) bookmarks++;
    }
    CHECK_EQ(2, stocks);
    CHECK_EQ(2, bookmarks);
    CHECK_EQ(2u, ring.bookmarkCount);

    // Fill all 16 slots with bookmarks -> heavy hits are dropped, and a 17th bookmark
    // evicts one bookmark while keeping bookmarkCount exact at 16.
    memset(&ring, 0, sizeof(ring));
    for (u32 i = 0u; i < game::kReplayMaxMarkers; i++)
    {
        CHECK(game::replayRecordMarker(ring, 100u + i * 60u, game::kReplayMarkBookmark, 0u));
    }
    CHECK_EQ(static_cast<u8>(game::kReplayMaxMarkers), ring.bookmarkCount);
    CHECK(!game::replayRecordMarker(ring, 5000u, game::kReplayMarkHeavyHit, 0u));
    CHECK_EQ(static_cast<u8>(game::kReplayMaxMarkers), ring.bookmarkCount);
    CHECK(game::replayRecordMarker(ring, 6000u, game::kReplayMarkStock, 1u));
    CHECK_EQ(static_cast<u8>(game::kReplayMaxMarkers - 1u), ring.bookmarkCount);
}

TEST(replay_takeover, brawl_name_tags_picker_rumble_and_atomic_settings_persistence)
{
    static u8 recs[game::tags::kSlots * game::tags::kRecordSize];
    memset(recs, 0, sizeof(recs));

    // Populate slot 2 ("SKIER", rumble OFF) and slot 9 (fullwidth "ＡＢ" + "1", rumble ON).
    u8* r0 = recs + 2 * game::tags::kRecordSize;
    const char* s0 = "SKIER";
    for (int k = 0; k < 5; k++)
    {
        r0[k * 2] = 0u;
        r0[k * 2 + 1] = static_cast<u8>(s0[k]);
    }
    r0[game::tags::kRumbleOff] = 0u;
    r0[game::tags::kLayoutOff] = 0x2Au;

    u8* r1 = recs + 9 * game::tags::kRecordSize;
    r1[0] = 0xFFu; r1[1] = 0x21u; // fullwidth 'A'
    r1[2] = 0xFFu; r1[3] = 0x22u; // fullwidth 'B'
    r1[4] = 0x00u; r1[5] = '1';
    r1[game::tags::kRumbleOff] = 1u;
    r1[game::tags::kLayoutOff] = 0x3Bu;

    CHECK_EQ(2, game::tags::count(recs));
    CHECK_EQ(0, game::tags::count(NULL));

    char buf[16];
    CHECK(strcmp(game::tags::formatChoiceLabel(recs, 0, buf, sizeof(buf)), "From Replay") == 0);
    CHECK(strcmp(game::tags::formatChoiceLabel(recs, 1, buf, sizeof(buf)), "SKIER") == 0);
    CHECK(strcmp(game::tags::formatChoiceLabel(recs, 2, buf, sizeof(buf)), "AB1") == 0);
    CHECK(strcmp(game::tags::formatChoiceLabel(recs, 3, buf, sizeof(buf)), "From Replay") == 0);

    const u8* rec1 = game::tags::recordAtIndex(recs, 1);
    const u8* rec2 = game::tags::recordAtIndex(recs, 2);
    CHECK(rec1 != NULL && rec2 != NULL);
    CHECK(!game::tags::rumbleOf(rec1));
    CHECK(game::tags::rumbleOf(rec2));
    CHECK_EQ(0x2Au, game::tags::layoutOf(rec1)[0]);
    CHECK_EQ(0x3Bu, game::tags::layoutOf(rec2)[0]);

    u16 tagName[game::tags::kNameChars];
    game::tags::nameOf(rec1, tagName);
    CHECK_EQ(1, game::tags::findIndex(recs, tagName));
    CHECK_EQ(2, game::tags::find(recs, tagName));

    u16 missing[game::tags::kNameChars] = {'N', 'O', 'P', 'E', 0u};
    CHECK_EQ(0, game::tags::findIndex(recs, missing));
    CHECK_EQ(-1, game::tags::find(recs, missing));

    // Verify 4P Replay Pause Menu toggle-off does not fail when no watch keyframe exists.
    u8* block = host::fakes::block();
    main::bindSettings(block);
    main::resetSettings();
    game::replayAttach(true);
    CHECK(!game::replayCanReturnToWatch());
    game::replayMenuSyncSettings(game::kReplayOppReplaySlice, 30u, game::kReplayTryManual, 1u, false);
    CHECK_EQ(0u, main::settings().controls.replayTakeover);
    game::replayDetach();
}

TEST(replay_takeover, coop_multi_human_pad_map_and_duplicate_port_guard)
{
    u8 p2port[game::kReplayMaxPlayers];
    s32 port2p[game::kReplayMaxPorts];

    // 2v2 Co-Op: P1 driven by GC Port 1 (0), P3 driven by GC Port 2 (1), P2/P4 non-human.
    u8 humanPort[game::kReplayMaxPlayers] = {0u, 0xFFu, 1u, 0xFFu};
    u8 targetMask = static_cast<u8>((1u << 0) | (1u << 2));
    game::replayComputePadMapMulti(targetMask, humanPort, p2port, port2p);
    CHECK_EQ(0u, p2port[0]);
    CHECK_EQ(0xFFu, p2port[1]);
    CHECK_EQ(1u, p2port[2]);
    CHECK_EQ(0xFFu, p2port[3]);
    CHECK_EQ(0, port2p[0]);
    CHECK_EQ(2, port2p[1]);
    for (int port = 2; port < game::kReplayMaxPorts; port++)
    {
        CHECK_EQ(-1, port2p[port]);
    }

    // Duplicate physical port guard: if two fighters claim Port 0, only the first wins.
    u8 dupPort[game::kReplayMaxPlayers] = {0u, 0u, 5u, 6u};
    game::replayComputePadMapMulti(0x0Fu, dupPort, p2port, port2p);
    CHECK_EQ(0u, p2port[0]);
    CHECK_EQ(0xFFu, p2port[1]);
    CHECK_EQ(5u, p2port[2]);
    CHECK_EQ(6u, p2port[3]);
    CHECK_EQ(0, port2p[0]);
    CHECK_EQ(2, port2p[5]);
    CHECK_EQ(3, port2p[6]);
}

TEST(replay_takeover, teams_role_dispatch_opponent_selection_and_coop_join_leave)
{
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true, game::kReplaySrcSdBrep);
    // 2v2 Teams: Red Team = P1 (0) + P2 (1), Blue Team = P3 (2) + P4 (3).
    core.isTeams = 1u;
    core.teamOf[0] = 0u;
    core.teamOf[1] = 0u;
    core.teamOf[2] = 1u;
    core.teamOf[3] = 1u;

    CHECK(game::replayIsSameTeam(core, 0, 1));
    CHECK(!game::replayIsSameTeam(core, 0, 2));
    CHECK_EQ(1, game::replayFindTeammate(core, 0, 0x0Fu));
    CHECK_EQ(3, game::replayFindTeammate(core, 2, 0x0Fu));
    // Primary opponent for P1 must skip teammate P2 and pick Blue Team P3 (2).
    CHECK_EQ(2, game::replayFindPrimaryOpponent(core, 0, 0x0Fu));
    CHECK_EQ(0, game::replayFindPrimaryOpponent(core, 2, 0x0Fu));

    // Activate P1 on Port 0 with 4-port .brep multi-slice active for P2, P3, P4.
    core.multiSliceMask = 0x0Eu;
    CHECK(game::replayCoreActivate(core, 0, 0, game::kReplayOppReplaySlice, 240u, 4));
    CHECK_EQ(1, game::replayHumanCount(core));
    CHECK_EQ(static_cast<u8>(1u << 0), core.targetMask);
    CHECK_EQ(0u, core.pendingSave); // 4P local disables full-RAM savestate
    CHECK(!game::replaySavestateAllowed(core, 4));
    CHECK_EQ(static_cast<int>(game::kReplayRoleHuman), static_cast<int>(game::replayRoleForPlayer(core, 0)));
    // Teammate P2 defaults to Original Inputs (kReplayMateReplaySlice) when multiSliceMask has bit 1.
    CHECK_EQ(static_cast<int>(game::kReplayRoleReplaySlice), static_cast<int>(game::replayRoleForPlayer(core, 1)));
    CHECK_EQ(static_cast<int>(game::kReplayRoleReplaySlice), static_cast<int>(game::replayRoleForPlayer(core, 2)));
    CHECK_EQ(static_cast<int>(game::kReplayRoleReplaySlice), static_cast<int>(game::replayRoleForPlayer(core, 3)));

    // Dropping P2's multiSlice bit falls back to Brawl Team Match AI (not Lab CPU).
    core.multiSliceMask = 0x0Cu;
    CHECK_EQ(static_cast<int>(game::kReplayRoleGameAi), static_cast<int>(game::replayRoleForPlayer(core, 1)));
    core.teammateMode = static_cast<u8>(game::kReplayMateStand);
    CHECK_EQ(static_cast<int>(game::kReplayRoleStand), static_cast<int>(game::replayRoleForPlayer(core, 1)));
    core.teammateMode = static_cast<u8>(game::kReplayMateLabCpu);
    CHECK_EQ(static_cast<int>(game::kReplayRoleLabCpu), static_cast<int>(game::replayRoleForPlayer(core, 1)));
    // Switching Opponent mode to Stand affects P3 & P4 but leaves teammate P2 under teammateMode.
    core.opponentMode = static_cast<u8>(game::kReplayOppStand);
    CHECK_EQ(static_cast<int>(game::kReplayRoleLabCpu), static_cast<int>(game::replayRoleForPlayer(core, 1)));
    CHECK_EQ(static_cast<int>(game::kReplayRoleStand), static_cast<int>(game::replayRoleForPlayer(core, 2)));
    CHECK_EQ(static_cast<int>(game::kReplayRoleStand), static_cast<int>(game::replayRoleForPlayer(core, 3)));

    // Co-Op join: Port 1 joins as teammate P2 (1). Duplicate port or already-human fighter is rejected.
    CHECK(!game::replayCoopJoin(core, 1, 0)); // Port 0 already owns P1
    CHECK(!game::replayCoopJoin(core, 0, 1)); // P1 already human
    CHECK(game::replayCoopJoin(core, 1, 1));
    CHECK_EQ(2, game::replayHumanCount(core));
    CHECK(game::replayIsHumanFighter(core, 1));
    CHECK(game::replayPortHasHuman(core, 1));
    CHECK_EQ(1, game::replayPlayerForPort(core, 1));
    CHECK_EQ(static_cast<int>(game::kReplayRoleHuman), static_cast<int>(game::replayRoleForPlayer(core, 1)));
    CHECK_EQ(static_cast<u8>(game::kReplayNoticeCoopJoined), core.modal.noticeKind);

    // Co-Op leave cannot evict primary targetPlayer (P1), but cleanly releases partner P2.
    CHECK(!game::replayCoopLeave(core, 0));
    CHECK(game::replayCoopLeave(core, 1));
    CHECK_EQ(1, game::replayHumanCount(core));
    CHECK(!game::replayPortHasHuman(core, 1));
    CHECK_EQ(static_cast<int>(game::kReplayRoleLabCpu), static_cast<int>(game::replayRoleForPlayer(core, 1)));
}

TEST(replay_takeover, coop_secondary_controller_dropin_and_multi_human_retry_chords)
{
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true, game::kReplaySrcSdBrep);
    core.isTeams = 1u;
    core.teamOf[0] = 0u;
    core.teamOf[1] = 0u;
    core.teamOf[2] = 1u;
    core.teamOf[3] = 1u;
    CHECK(game::replayCoreActivate(core, 0, 0, game::kReplayOppLabCpu, 300u, 4));

    u32 btns[game::kReplayMaxPorts];
    bool conn[game::kReplayMaxPorts];
    memset(btns, 0, sizeof(btns));
    memset(conn, 0, sizeof(conn));
    conn[0] = true;
    conn[1] = true;

    int target = -1, port = -1;
    // Prime prevButtons with clean neutral state.
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 4, target, port, NULL, 0x0Fu)));

    // Secondary Port 2 (index 1) presses L+R+D-Right (P2) -> kReplayActCoopJoin for player 1, port 1.
    btns[1] = game::kReplayChordHold | game::kReplayChordP2;
    CHECK_EQ(static_cast<int>(game::kReplayActCoopJoin),
             static_cast<int>(game::replayPollChords(core, btns, conn, 4, target, port, NULL, 0x0Fu)));
    CHECK_EQ(1, target);
    CHECK_EQ(1, port);
    CHECK(game::replayCoopJoin(core, target, port));

    // Release Port 2 chord, then tap bare D-Pad Left on Port 2 -> triggers Retry/Reset Pos for co-op human!
    btns[1] = 0u;
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 4, target, port, NULL, 0x0Fu)));
    btns[1] = 0x0001u;
    CHECK_EQ(static_cast<int>(game::kReplayActRetry),
             static_cast<int>(game::replayPollChords(core, btns, conn, 4, target, port, NULL, 0x0Fu)));
    CHECK_EQ(1, port);

    // Unclaimed Port 3 (index 2) pressing bare D-Pad Left must NOT trigger Retry.
    conn[2] = true;
    btns[1] = 0u;
    btns[2] = 0x0001u;
    CHECK_EQ(static_cast<int>(game::kReplayActNone),
             static_cast<int>(game::replayPollChords(core, btns, conn, 4, target, port, NULL, 0x0Fu)));

    // Verify .brep multi-slice expiration / hitstun never wakes stale core.slice.active.
    core.slice.opponentPlayer = 2u;
    core.slice.capturedFrames = 180u;
    core.multiSliceMask = 0u;
    CHECK(!game::replaySliceValidForTarget(core, 0));
    core.opponentMode = static_cast<u8>(game::kReplayOppGameAi);
    game::ReplayOpponentMode cyc = game::replayCoreCycleOpponentMode(core, true, 1);
    CHECK(cyc != game::kReplayOppReplaySlice);
    CHECK_EQ(0u, core.slice.active);
    // When multiSliceMask IS active on .brep, cycling to ReplaySlice keeps core.slice.active == 0.
    core.multiSliceMask = 0x0Cu;
    CHECK(game::replaySliceValidForTarget(core, 0));
    core.opponentMode = static_cast<u8>(game::kReplayOppGameAi);
    cyc = game::replayCoreCycleOpponentMode(core, true, 1);
    CHECK_EQ(static_cast<int>(game::kReplayOppReplaySlice), static_cast<int>(cyc));
    CHECK_EQ(0u, core.slice.active);
}

TEST(replay_takeover, native_brep_takeover_pad_plan_collision_free_and_exhaustive)
{
    const u8 allGc[4] = {0u, 1u, 2u, 3u};
    const u8 mixed[4] = {4u, 1u, 6u, 3u};

    // Case 1: 1v1 no collision - Human P1 on Port 0, Replay P2 keeps GC slot 1.
    {
        const u8 hp[4] = {0u, 0xFFu, 0xFFu, 0xFFu};
        brep::TakeoverPadPlan plan;
        brep::planTakeoverPadMap(0x01u, hp, 0x02u, allGc, plan);
        CHECK_EQ(0u, static_cast<u32>(plan.playerToPort[0]));
        CHECK_EQ(1u, static_cast<u32>(plan.playerToPort[1]));
        CHECK_EQ(0, plan.portToPlayer[0]);
        CHECK_EQ(1, plan.portToPlayer[1]);
        CHECK_EQ(0x02u, static_cast<u32>(plan.replayMask));
        CHECK_EQ(1u, static_cast<u32>(plan.replaySlot[1]));
        CHECK_EQ(0x02u, static_cast<u32>(plan.replaySlotMask));
    }

    // Case 2: 1v1 collision - Human P2 takes over on Port 0, Replay P1 (recorded on GC0) shifts to GC1.
    {
        const u8 hp[4] = {0xFFu, 0u, 0xFFu, 0xFFu};
        brep::TakeoverPadPlan plan;
        brep::planTakeoverPadMap(0x02u, hp, 0x01u, allGc, plan);
        CHECK_EQ(1u, static_cast<u32>(plan.playerToPort[0]));
        CHECK_EQ(0u, static_cast<u32>(plan.playerToPort[1]));
        CHECK_EQ(1, plan.portToPlayer[0]);
        CHECK_EQ(0, plan.portToPlayer[1]);
        CHECK_EQ(0x01u, static_cast<u32>(plan.replayMask));
        CHECK_EQ(1u, static_cast<u32>(plan.replaySlot[0]));
        CHECK_EQ(0x02u, static_cast<u32>(plan.replaySlotMask));
    }

    // Case 3: Mixed GC + Wii - Human P2 on GC0, Replay P1 (recorded Wii0=4) stays in Wii domain (4).
    {
        const u8 hp[4] = {0xFFu, 0u, 0xFFu, 0xFFu};
        brep::TakeoverPadPlan plan;
        brep::planTakeoverPadMap(0x02u, hp, 0x01u, mixed, plan);
        CHECK_EQ(4u, static_cast<u32>(plan.playerToPort[0]));
        CHECK_EQ(0u, static_cast<u32>(plan.playerToPort[1]));
        CHECK_EQ(0x01u, static_cast<u32>(plan.replayMask));
        CHECK_EQ(4u, static_cast<u32>(plan.replaySlot[0]));
        CHECK_EQ(0x10u, static_cast<u32>(plan.replaySlotMask));
    }

    // Case 4: 4P Co-Op GC - Human P2 on Port 0, Human P4 on Port 2; Replay P1->1, P3->3.
    {
        const u8 hp[4] = {0xFFu, 0u, 0xFFu, 2u};
        brep::TakeoverPadPlan plan;
        brep::planTakeoverPadMap(0x0Au, hp, 0x05u, allGc, plan);
        CHECK_EQ(1u, static_cast<u32>(plan.playerToPort[0]));
        CHECK_EQ(0u, static_cast<u32>(plan.playerToPort[1]));
        CHECK_EQ(3u, static_cast<u32>(plan.playerToPort[2]));
        CHECK_EQ(2u, static_cast<u32>(plan.playerToPort[3]));
        CHECK_EQ(0x05u, static_cast<u32>(plan.replayMask));
        CHECK_EQ(0x0Au, static_cast<u32>(plan.replaySlotMask));
    }

    // Case 5: Exhaustive pigeonhole & bijection sweep over all targetMask x replayWantMask x GC/Wii domains.
    const u8* recSets[2] = {allGc, mixed};
    for (int ds = 0; ds < 2; ds++)
    {
        const u8* rec = recSets[ds];
        for (u32 tMask = 1u; tMask < 16u; tMask++)
        {
            // Assign distinct physical ports to all human bits in tMask (test both GC-only and Wii humans).
            for (int humWii = 0; humWii < 2; humWii++)
            {
                u8 hp[4] = {0xFFu, 0xFFu, 0xFFu, 0xFFu};
                u8 humSlotMask = 0u;
                u8 nextPort = humWii != 0 ? 4u : 0u;
                for (int p = 0; p < 4; p++)
                {
                    if ((tMask & (1u << p)) != 0u)
                    {
                        hp[p] = nextPort;
                        humSlotMask |= static_cast<u8>(1u << nextPort);
                        nextPort++;
                    }
                }
                for (u32 rMask = 0u; rMask < 16u; rMask++)
                {
                    brep::TakeoverPadPlan plan;
                    brep::planTakeoverPadMap(static_cast<u8>(tMask), hp, static_cast<u8>(rMask), rec, plan);
                    // Pigeonhole completeness: every wanted non-human fighter gets a slot.
                    CHECK_EQ(static_cast<u32>(rMask & ~tMask), static_cast<u32>(plan.replayMask));
                    // Zero overlap between .brep injected slots and live human ports.
                    CHECK_EQ(0u, static_cast<u32>(plan.replaySlotMask & humSlotMask));
                    // Exact bijection and domain preservation.
                    u8 seenSlots = 0u;
                    for (int p = 0; p < 4; p++)
                    {
                        u8 slot = plan.playerToPort[p];
                        if ((tMask & (1u << p)) != 0u)
                        {
                            CHECK_EQ(static_cast<u32>(hp[p]), static_cast<u32>(slot));
                            CHECK_EQ(p, plan.portToPlayer[slot]);
                            CHECK((seenSlots & (1u << slot)) == 0u);
                            seenSlots |= static_cast<u8>(1u << slot);
                        }
                        else if ((rMask & (1u << p)) != 0u)
                        {
                            CHECK(slot < 8u);
                            CHECK_EQ(static_cast<u32>(slot), static_cast<u32>(plan.replaySlot[p]));
                            CHECK_EQ(p, plan.portToPlayer[slot]);
                            CHECK((seenSlots & (1u << slot)) == 0u);
                            seenSlots |= static_cast<u8>(1u << slot);
                            // Recorded controller domain (GC 0..3 vs Wii 4..7) preserved.
                            CHECK_EQ(rec[p] >= 4u ? 1 : 0, slot >= 4u ? 1 : 0);
                        }
                        else
                        {
                            CHECK_EQ(0xFFu, static_cast<u32>(slot));
                            CHECK_EQ(0xFFu, static_cast<u32>(plan.replaySlot[p]));
                        }
                    }
                }
            }
        }
    }
}
