# External Replay Takeover Bridge (`TMRB`) Integration Spec

Project+ Training Mode Mod (`P+TMM`) exposes a versioned, zero-allocation guest-RAM mailbox (`TMRB`, defined in [src/shared/replay_bridge.h](../src/shared/replay_bridge.h)) so external offline replay players - specifically **Brawl Online `.brep` Playback** and **Brawlback offline replay playback** - can hand off directly into P+TMM's unified Replay Takeover engine, Timeline HUD, Savestates, Lab CPU, DI Display, Frame Meter, and `Start` Takeover Pause Modal with zero manual replay import and zero SD card writes (`WiiSDCardAllowWrites=False`).

---

## 1. Strict Live-Netplay Non-Interference Guarantee

- **Live Netplay (`Mode::Online`):** `TrainingMode.rel` checks `isNetplay()` at `_prolog` (`NETBOOST.GCT` / `Netplay.asm` VSync NOP). When the 16-byte offline-playback boot token at `0x80003EC0` is absent (always zero in live netplay and stock Wii), `_prolog` returns immediately with **0 patched instructions, 0 hooks installed, and 0 RAM allocations**.
- **Offline Playback (`Mode::Playback` / `LS_PLAYBACK`):** The host emulator explicitly opts in ONLY while running offline replay playback, verified by magic (`"TMRB"`), version (`1`), dual flags (`kFlagOfflinePlayback | kFlagNetplayInactive`), and FNV-1a CRC-32.

---

## 2. Guest-RAM Contract (`src/shared/replay_bridge.h`)

### 2.1 Boot Opt-In Token (`0x80003EC0`, 16 bytes, big-endian)

Before booting the game in offline `Mode::Playback` under `NETBOOST.GCT`, the host writes:

| Offset | Type | Field | Value |
| :--- | :--- | :--- | :--- |
| `+0x00` | `u32` | `magic` | `0x544D5242` (`"TMRB"`) |
| `+0x04` | `u32` | `flags` | `0x00000003` (`kFlagOfflinePlayback \| kFlagNetplayInactive`) |
| `+0x08` | `u32` | `crc` | `bridgeTokenCrc(magic, flags)` (FNV-1a over the 8 bytes above) |
| `+0x0C` | `u32` | `bridgePtr` | `0` (filled by `TrainingMode.rel` `_prolog` with the exact guest address of `ExternalReplayBridge`) |

Once `_prolog` runs, `0x80003ECC` holds the guest pointer to the 64-byte `ExternalReplayBridge` mailbox (also logged via OSReport as `[TrainingMode] v... loaded [ext-playback] (TMRB 805xxxxx)`).

### 2.2 Bidirectional Mailbox (`ExternalReplayBridge`, 64 bytes, big-endian)

| Offset | Type | Field | Owner | Description |
| :--- | :--- | :--- | :--- | :--- |
| `+0x00` | `u32` | `magic` | Both | `0x544D5242` (`"TMRB"`) |
| `+0x04` | `u16` | `version` | Both | `1` |
| `+0x06` | `u16` | `size` | Both | `64` |
| `+0x08` | `u32` | `flags` | Host | `kFlagOfflinePlayback \| kFlagNetplayInactive` + optional `kFlagKeyframesReady \| kFlagSliceSupported \| kFlagSeekSupported \| kFlagTakeoverActive` |
| `+0x0C` | `u32` | `headerCrc` | Host | `bridgeHeaderCrc(flags, sourceKind, totalFrames)` |
| `+0x10` | `u8` | `sourceKind` | Host | `1` = Brawl Online `.brep`, `2` = Brawlback, `3` = Test Harness |
| `+0x11` | `u8` | `hostCmd` | Host | `0` Idle, `1` Watching, `2` TakeoverReady, `3` Refused |
| `+0x12` | `u8` | `guestCmd` | Guest | `0` None, `1` Takeover, `2` ReturnToWatch, `3` SeekToFrame, `4` SetSpeed |
| `+0x13` | `u8` | `targetPlayer` | Guest | `0..3` fighter slot to control |
| `+0x14` | `u8` | `livePort` | Guest | `0..7` physical controller port |
| `+0x15` | `u8` | `oppMode` | Guest | `0` Stand, `1` Lab CPU, `2` Game AI, `3` Replay Slice |
| `+0x16` | `u8` | `prerollFrames` | Guest | `0`, `15`, `30`, or `60` |
| `+0x17` | `u8` | `fastForwardMult` | Guest | `1`, `2`, `4`, or `8` |
| `+0x18` | `u32` | `hostSeq` | Host | Monotonic counter bumped after updating `hostCmd` / slice |
| `+0x1C` | `u32` | `guestSeq` | Guest | Monotonic counter bumped after writing `guestCmd` |
| `+0x20` | `u32` | `curFrame` | Host | Current playback frame |
| `+0x24` | `u32` | `totalFrames` | Host | Total replay length in frames (`0` if streaming) |
| `+0x28` | `u32` | `seekTargetFrame` | Guest | Target frame for `kCmdSeekToFrame` |
| `+0x2C` | `u32` | `sliceBufAddr` | Guest | Guest RAM pointer to `SliceFrame[sliceCapacity]` (`Heaps::Network`) |
| `+0x30` | `u16` | `sliceCapacity` | Guest | Capacity of `sliceBufAddr` (`300` frames = 5 seconds) |
| `+0x32` | `u16` | `sliceCount` | Host | Opponent frames written into `sliceBufAddr` |
| `+0x34` | `u8` | `sliceOpponent` | Host | Opponent player slot (`0..3`) whose `.brep` `FRMS` inputs were copied |
| `+0x35` | `u8` | `activePlayers` | Host | Bitmask of present fighters |

Each `SliceFrame` at `sliceBufAddr` is **8 bytes** (big-endian): `u32 buttons` (`gfPadButtons`), `s8 stickX`, `s8 stickY`, `s8 cStickX`, `s8 cStickY`.

---

## 3. Reference Brawl Online Integration (~50 Lines)

Brawl Online's Playback Dolphin already owns the `.brep` file on PC disk (`[Online] ReplayDir`), already maintains rollback keyframes, and already runs `Mode::Playback` on `sqVsMelee`. Minimal host changes:

1. **Boot (`Core/Online/GameBridge.cpp`, ~8 lines):**
   - Only when `Gprb::Session::IsPlaybackMode()` (never `Mode::Online`), write the 16-byte `BootToken` at `0x80003EC0`.
   - Once `0x80003ECC` becomes non-zero, cache `s_tmrb_addr`, arm `ExternalReplayBridge` (`sourceKind = 1`, `totalFrames = replay.pads.size()`, `flags = kFlagOfflinePlayback | kFlagNetplayInactive | kFlagKeyframesReady | kFlagSliceSupported`, `headerCrc`), and exclude `[s_tmrb_addr, s_tmrb_addr + 64)` from rollback savestates (same exclusion list as `m_mailbox_region`).
2. **Per-Frame Sync (`Core/Rollback/GameplaySession.cpp`, ~35 lines):**
   - While `Mode::Playback` is active, update `curFrame`.
   - On `guestSeq` bump:
     - `kCmdTakeover`: pause `.brep` pad injection on `livePort`, seek back `prerollFrames` using Dolphin's existing keyframe if available, copy up to `min(sliceCapacity, 300)` upcoming opponent frames from `replay.pads[f]` (`FRMS`) into `sliceBufAddr`, set `sliceCount` and `sliceOpponent`, set `hostCmd = kAckTakeoverReady`, bump `hostSeq`.
     - `kCmdReturnToWatch`: restore the watch keyframe, re-enable `NeutralForPlayback` / `.brep` pad injection, set `hostCmd = kAckWatching`, bump `hostSeq`.
     - `kCmdSetSpeed`: update playback frame-step multiplier (`1x/2x/4x/8x`).
3. **Controller Un-Neutralize (`Core/HW/SI/SI_DeviceGCController.cpp`, ~6 lines):**
   - While `GameplaySession::IsTakeoverActive()`, bypass `NeutralForPlayback` for `livePort` so the player's physical controller feeds `targetPlayer` at native 0-frame local latency.

---

## 4. Optional In-Game `.brep` Browser Extension (Zero Host Path Exposure)

To let players browse and switch `.brep` replays without leaving Dolphin (and without ever exposing host filesystem paths to Wii guest code), extend `PPOM`'s existing `GameBridge` mailbox (`Core/Online/GameBridge.cpp`) with two opaque-ID commands:

1. **`CMD_LIST_REPLAYS` (`page: u16`, `perPage: u8`):** Dolphin enumerates its already-configured `[Online] ReplayDir` (`Documents/Brawl Online/<YYYY-MM>/*.brep`), assigns session-scoped opaque integer IDs (`replayId: u32`), and returns compact fixed-size rows (`{u32 replayId, u32 dateYyyymmdd, u32 totalFrames, u8 stageId, u8 p1Kind, u8 p2Kind, u8 flags, char p1Tag[16], char p2Tag[16]}`). Guest code never receives a file path.
2. **`CMD_PLAY_REPLAY` (`replayId: u32`):** Dolphin validates `replayId` against its vetted in-memory index and invokes the existing no-reboot `ArmPlayback(path)` flow directly into `Mode::Playback` with `TMRB` armed.

---

## 5. Brawlback Compatibility

Any Brawlback offline replay playback build can plug into the exact same `TMRB` contract by setting `sourceKind = 2` (`kSrcBrawlback`). P+TMM's Replay Takeover core, Timeline HUD, `Start` Pause Modal, Method B2 slice playback, Lab CPU, and Savestates require zero changes.
