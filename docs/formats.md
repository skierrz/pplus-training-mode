# Binary Formats & Offline Ecosystem Specification

- **Date:** 2026-12-04
- **Status:** Active technical reference & cross-parity specification (`src/` <-> `tools/tm_cli.py`)
- **Endianness:** All console on-disk binary formats are **big-endian** (PowerPC native) unless explicitly noted.

---

## 1. Format Inventory & Cross-Parity Matrix

| Format | Magic | Version(s) | Header Size | Integrity Check | Canonical C++ Codec | Python CLI (`tools/tm_cli.py`) |
|---|---|---|---|---|---|---|
| **Packed Plugin (`.rel`)** | `TMPK` (`0x544D504B`) | `2` | `32 B` trailer + `32 B/entry` | Chained FNV-1a 32-bit per module | `src/stub/packed_file.*`, `src/stub/loader.cpp` | `scripts/pack-rel.py` |
| **Settings (`settings-a/b.bin`)** | `TMSF` (`0x544D5346`) | Format `1`, Layout `2` | `32 B` + `8 B` head + `20 x 8 B` areas | FNV-1a 32-bit over `[0x10, size)` | `src/main/storage/format.h`, `areas.cpp`, `settings_file.cpp` | `tm sd` / `tm share` |
| **Personal Bests (`bests-a/b.bin`)** | `TMBF` (`0x544D4246`) | `1` (legacy), `2` (per-char matrix) | `32 B` + `8 B` head | FNV-1a 32-bit over `[0x10, size)` | `src/menu/bests_file.cpp`, `src/shared/per_char_bests.h` | `tm sd` |
| **Recordings (`*.tmr`)** | `TMRF` (`0x544D5246`) | `1` (raw 6-slot), `2` (RLE + 12-slot) | `32 B` + `64 B` info + `8 B` head | FNV-1a 32-bit over `[0x10, size)` | `src/main/storage/format.h`, `recording_file.cpp` | `tm tmr` |
| **Persistent Savestates (`*.tms`)** | `TMSV` (`0x544D5356`) | `1` | `128 B` (`0x80`, 32 B DMA aligned) | IEEE CRC-32 (`headerCrc` + `payloadCrc`) | `src/main/savestate/tms_format.h`, `src/extra/tms_streamer.cpp` | `tm tms` |
| **Lab Share Codes (`XXXX-XXXX-...`)** | `'T'` (`0x54`) | `1` | `6 B` wire header + `2 B` CRC trailer | CRC-16/CCITT-FALSE (`poly 0x1021, init 0xFFFF`) | `src/main/storage/share_code.h` | `tm share` |
| **Drill / Content Packs (`.tmpack` archive)** | ZIP / manifest | `1` | Manifest JSON + path-safe archive | SHA-256 + atomic traversal/symlink rejection | Host/CLI only (`tools/tm_cli.py`) | `tm pack` |

---

## 2. Packed Plugin Format (`TMPK` v2, Split-Stream Loader)

Layout on SD (`sd:/Project+/pf/plugins/TrainingMode.rel`):

```text
[Stub REL][0-pad to 32 B][Module 0 REL, 0-pad to 32 B]...[Entry Table (count * 32 B)][Trailer (32 B)]
```

- **Trailer (`32 B`, at `fileSize - 32`):** `magic = 0x544D504B`, `format = 2`, `count (1..8)`, `tableOffset`, `reserved[4] = 0`.
- **Entry (`32 B` each):** `id`, `kind` (`MTCH=0x4D544348`, `MENU=0x4D454E55`, `XTRA=0x58545241`, `RPLY=0x52504C59`, `XLAB=0x584C4142`, `XSCN=0x5853434E`, `XDRL=0x5844524C`, `XCHR=0x58434852`), `offset` (32-aligned), `size` (32-aligned), `checksum` (FNV-1a over `[offset, offset + size)`), `reserved[3] = 0`.
- **Mandatory Loader Safety Invariants (`src/stub/packed_file.cpp`, `scripts/pack-rel.py`):**
  1. `size >= sizeof(OSModuleHeader)` (`0x4C`), `info.version == 3`, `info.id == expectedId`.
  2. `sizeof(OSModuleHeader) <= fixSize <= size` (enforced so split-stream `block = align32(fixSize) + align32(bssSize)` always covers the entire REL header).
  3. All section data, section table, import table, and kept external relocation lists end at or before `fixSize`; game (`id == 0`) and self (`id == moduleId`) relocation lists come last.
  4. Split-stream link streams `[0, fixSize)` into the permanent heap block and only `[fixSize & ~31, size)` into a transient `MenuInstance` buffer (`~34-36 KiB` peak vs. `~349 KiB` largest single packed module), verifying chained FNV-1a across both spans before `OSLinkFixed`.

---

## 3. Settings (`TMSF` v1 / Layout v2) & Share Codes

- **Alternating Dual-Slot Atomicity:** Writes alternate between `settings-a.bin` and `settings-b.bin` with monotonic `sequence` (`1..0xFFFFFFFF`, wrapping to `1`; `0` = invalid). Serial comparison uses signed delta `(s32)(a - b) > 0`.
- **20 Stored Feature Areas (`storage::kAreaCount = 20`, cap `1024 B`):**
  - Additive-only rule: new fields MUST be carved from the front of each area's `reserved[]` array so old saves decode cleanly (`min(file.used, current.used)`).
  - Semantic breaks increment `generation`, cleanly resetting only that area on load.
- **Share Codes (`src/main/storage/share_code.h`):**
  - Wire payload: `magic (0x54)` | `verFlags (ver 1 | optional kShareFlagRle 0x10)` | `areaMask (u32 BE)` | `[areaId(1), gen(1), len(1), bytes[len]]*` (optionally zero-run RLE compressed if shorter) | `CRC-16/CCITT-FALSE (u16 BE)`.
  - Encoded as hyphen-grouped Crockford Base32 (`XXXX-XXXX-...`, max `1,700` chars).
  - Selective apply filters against caller `allowedMask` and clamps every restored field via `shareClampMenuSettings()` (verified against host fuzzers).

---

## 4. Recordings (`TMRF` v1 & v2 RLE)

- **Common Header (`32 B`) + `RecordingInfo` (`64 B`) + `RecordingHead` (`8 B`) + 3 Settings Areas (`Recording`, `CPU Options`, `CPU Tables`) + `2 x 32 B` `Placement` + `slotCount` Slot Blocks.**
- **v2 Extensions (`format = 2`):**
  - Expands slot capacity from `6` (`0..5`) to `12` (`0..11`) via `hmnSlotsHi` / `cpuSlotsHi` at file offsets `0x5D..0x5E` (`RecordingInfo + 0x3D..0x3E`; zero in v1), and uses offset `0x5F` (`RecordingInfo + 0x3F`) for flags (`0x01 = kRecordingInfoFlagReplayMoment` for Replay Takeover exports).
  - Per-slot optional run-length compression: when `SlotHead.side & 0x80` (`kSlotSideRle`), the frame stream stores `u32 runCount` followed by `runCount` 10-byte `RleFrameRun` records (`runLen(u16)`, `buttons(u16)`, `x/y/cx/cy(u8 x 4)`, `lr(u8)`, `press(u8)`), padded to a 4-byte boundary. Falls back automatically to raw 8-byte frames if incompressible.
- **Strict Validation Rules:** Reject non-finite floats, positions outside `[-10000, 10000]`, facing outside `[-1, 1]`, damage outside `[0, 999]`, shield outside `[-200, 200]`, palette entries outside `[-2, 2]`, or `end > kMaxFrames`.

---

## 5. Persistent Streaming Savestates (`.tms`, `TMSV` v1)

Designed for real-Wii DMA alignment and zero large contiguous heap allocations (`src/main/savestate/tms_format.h`, `src/extra/tms_streamer.cpp`):

- **128-Byte (`0x80`) DMA-Aligned Header:**
  - `0x00`: `magic` (`0x544D5356` `"TMSV"`), `version` (`1`), `headerBytes` (`128`).
  - `0x08`: `flags` (`bit 0 = RLE`, `bit 1 = DataDiff`, `bit 2 = 3P`, `bit 3 = ReplayCursor`), `layoutHash`, `archivesHash`, `sndArcsHash`, `codesetSig`.
  - `0x1C`: `setup[14]` (`56 B` match setup fingerprint).
  - `0x54`: `stageId (u16)`, `fighterCount (u8)`, `slotEncoding (u8)`, `fighterKinds[4]`, `costumes[4]`.
  - `0x60`: `segmentCount`, `rawBytes`, `storedBytes`, `chunkCount`, `maxChunkBytes`, `frameNumber`, `payloadCrc`, `headerCrc` (IEEE CRC-32 over `[0x00, 0x7C)`).
- **Streaming I/O Budget:** Uses a single transient `4 KiB` bounce buffer + `128 B` header buffer allocated via `extra::allocNetTransientZero()` (direct `Heaps::Network` with `0x110000` costume reserve, never consuming monotonic resident `s_arena`), with `DCFlushRange` before every `FAFwrite` and hard `16 MiB` payload cap.
- **Fail-Closed Load Order:** Filename validation -> header unpack & `headerCrc` -> `tmsCheckCompatibility()` (`layoutHash`, `archivesHash`, `sndArcsHash`, `codesetSig`, `setup[14]`) -> on-card file size check (`>= 128 + storedBytes`) -> streaming read + `payloadCrc` verification before activating restored memory.

---

## 6. Offline Tooling & Future Web / Community Ecosystem Contracts

`tools/tm_cli.py` (22/22 host unit tests in `tests/host/test_tm_cli.py`, plus bit-exact browser parity in `tools/lab_studio/index.html` checked by `tools/lab_studio/verify_codecs.py`) serves as the reference offline implementation for community tools (web Share Code builders, Discord bots, TAS script compilers, `.tmr` / `.tms` / `.brep` inspectors, and BrawlCrate attack-stat diff generators):

- `tm share inspect|encode|decode|diff|merge` - bit-exact parity with `src/main/storage/share_code.h` (including `--patch-settings`, `--qr-ascii`, and `--qr-svg` flags).
- `tm tmr inspect|validate|compile|import-dtm|trim|mirror|remap|merge` - v1/v2 RLE recording manipulation and Dolphin `.dtm` 2-port slice import.
- `tm brep inspect|extract` - Brawl Online `.brep` replay inspection and `.tmr` v2 moment extraction with `FTRM` fighter placements.
- `tm tms inspect|validate` - header/CRC inspection and compatibility reporting.
- `tm sd bests|settings` - direct inspection of both unpacked SD folders and raw FAT16/FAT32 `sd.raw` images.
- `tm atk format` - parses live Attack Stat Editor `[ATKDIFF]` logs into Markdown, BrawlCrate checklists, or JSON.
- `tm pack create|inspect|extract` - path-traversal-proof `.tmpack` content bundles for community scenario/drill packs.
