// Host unit & fuzz tests for the composable shareable lab state codec
// (src/main/storage/share_code.h).
#include <string.h>

#include "host/fakes.h"
#include "host/test.h"
#include "main/settings.h"
#include "main/ui/info_display.h"
#include "main/storage/areas.h"
#include "main/storage/share_code.h"

using namespace tm;

static storage::ShareCodeScratch s_scratch;

static void initCleanSettings(main::Settings& out)
{
    u8* blk = host::fakes::block();
    memset(blk, 0, iface::kSettingsBlockSize);
    main::loadSettings(blk);
    out = main::settings();
}

TEST(share_code, single_and_multi_area_roundtrip_and_compression)
{
    main::Settings src;
    initCleanSettings(src);
    src.cpu.options.control = cpu::kControlLab;
    src.cpu.options.tdi = 3;
    src.cpu.options.tech = 2;
    src.cpu.percent = 75;
    src.cpuTables.hits[0].action[0] = 4;
    src.comboTrainer.fixPosition = 1;
    src.comboTrainer.fixedDamage = 42;
    src.stageOptions.hazards = main::kStageHazardOff;

    char code[storage::kShareMaxCodeChars];
    storage::ShareCodeStats encStats;
    u32 mask = storage::kShareMaskCpu | storage::kShareMaskCombo | storage::areaBit(storage::kAreaStageOptions);
    CHECK_EQ(storage::kShareOk, storage::encodeShareCode(src, mask, code, sizeof(code), s_scratch, &encStats));
    CHECK_EQ(mask, encStats.codeMask);
    CHECK(encStats.compressed);
    CHECK(encStats.wireBytes < encStats.rawBytes);
    // Hyphen grouping sanity: index 4 must be '-' for codes longer than 4 chars.
    CHECK(strlen(code) > 8);
    CHECK_EQ('-', code[4]);

    storage::ShareCodeInfo info;
    CHECK_EQ(storage::kShareOk, storage::inspectShareCode(code, info, s_scratch));
    CHECK_EQ(storage::kShareVersion, info.version);
    CHECK_EQ(mask, info.areaMask);
    CHECK_EQ(4, info.areaCount);
    CHECK(info.compressed);

    main::Settings dst;
    initCleanSettings(dst);
    // Put sentinel values in an area NOT in the share code (General & Controls).
    dst.general.playerPercent = 123;
    dst.controls.skipReadyGo = 1;

    storage::ShareCodeStats decStats;
    CHECK_EQ(storage::kShareOk, storage::applyShareCode(code, dst, storage::kShareMaskAll, s_scratch, &decStats));
    CHECK_EQ(mask, decStats.appliedMask);
    CHECK_EQ(0u, decStats.skippedMask);
    CHECK_EQ(0u, decStats.genMismatchMask);
    CHECK_EQ(cpu::kControlLab, dst.cpu.options.control);
    CHECK_EQ(3, dst.cpu.options.tdi);
    CHECK_EQ(2, dst.cpu.options.tech);
    CHECK_EQ(75, dst.cpu.percent);
    CHECK_EQ(4, dst.cpuTables.hits[0].action[0]);
    CHECK_EQ(1, dst.comboTrainer.fixPosition);
    CHECK_EQ(42, dst.comboTrainer.fixedDamage);
    CHECK_EQ(main::kStageHazardOff, dst.stageOptions.hazards);
    // Areas outside the share code stayed untouched.
    CHECK_EQ(123, dst.general.playerPercent);
    CHECK_EQ(1, dst.controls.skipReadyGo);
}

TEST(share_code, selective_apply_preserves_excluded_areas_and_sanitizes)
{
    main::Settings src;
    initCleanSettings(src);
    src.cpu.percent = 88;
    src.comboTrainer.fixedDamage = 55;
    src.comboTrainer.resetTarget = 77;   // deliberately out-of-range enum to verify sanitizeSettings()
    src.display.hitboxColorMode = 99;    // deliberately out-of-range enum to verify sanitizeSettings()
    src.general.playerPercent = 321;

    char code[storage::kShareMaxCodeChars];
    u32 fullMask = storage::kShareMaskAll;
    CHECK_EQ(storage::kShareOk, storage::encodeShareCode(src, fullMask, code, sizeof(code), s_scratch));

    // Apply ONLY Combo Trainer + Display; CPU and General must remain untouched.
    main::Settings dst;
    initCleanSettings(dst);
    dst.cpu.percent = 17;
    dst.general.playerPercent = 64;
    dst.comboTrainer.fixedDamage = 10;

    u32 allowed = storage::areaBit(storage::kAreaComboTrainer) | storage::areaBit(storage::kAreaDisplay);
    storage::ShareCodeStats stats;
    CHECK_EQ(storage::kShareOk, storage::applyShareCode(code, dst, allowed, s_scratch, &stats));
    CHECK_EQ(fullMask, stats.codeMask);
    CHECK_EQ(allowed, stats.appliedMask);
    CHECK_EQ(fullMask & ~allowed, stats.skippedMask);
    CHECK_EQ(55, dst.comboTrainer.fixedDamage);
    CHECK_EQ(17, dst.cpu.percent);
    CHECK_EQ(64, dst.general.playerPercent);
    // Out-of-range enum values were clamped by main::sanitizeSettings().
    CHECK(dst.display.hitboxColorMode < main::kHitboxColorModeCount);
    CHECK(dst.comboTrainer.resetTarget < main::kComboResetTargetCount);
}

TEST(share_code, case_whitespace_crockford_typos_and_forward_backward_compat)
{
    main::Settings src;
    initCleanSettings(src);
    src.characterRng.peachTurnip = main::kTurnipStitchFace;
    src.characterRng.luigiMisfire = main::kMisfireAlways;

    char code[storage::kShareMaxCodeChars];
    u32 mask = storage::areaBit(storage::kAreaCharacterRng);
    CHECK_EQ(storage::kShareOk, storage::encodeShareCode(src, mask, code, sizeof(code), s_scratch));

    // Build lowercase, whitespace-sprinkled, Crockford typo variant (0->o, 1->i/l).
    char messy[storage::kShareMaxCodeChars];
    u32 out = 0u;
    messy[out++] = ' ';
    messy[out++] = '\t';
    for (u32 i = 0u; code[i] != '\0'; i++)
    {
        char c = code[i];
        if (c == '-')
        {
            messy[out++] = '\n';
            continue;
        }
        if (c == '0')
        {
            c = 'o';
        }
        else if (c == '1')
        {
            c = (i & 1u) ? 'i' : 'l';
        }
        else if (c >= 'A' && c <= 'Z')
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
        messy[out++] = c;
    }
    messy[out++] = ' ';
    messy[out] = '\0';

    main::Settings dst;
    initCleanSettings(dst);
    CHECK_EQ(storage::kShareOk, storage::applyShareCode(messy, dst, storage::kShareMaskAll, s_scratch));
    CHECK_EQ(main::kTurnipStitchFace, dst.characterRng.peachTurnip);
    CHECK_EQ(main::kMisfireAlways, dst.characterRng.luigiMisfire);

    // Forward/backward compat: hand-craft a valid-CRC wire payload containing:
    //  - kAreaCharacterRng with only 2 bytes (grown area: trailing 2 bytes reset to default)
    //  - kAreaCpu with wrong generation (99 -> skipped as genMismatch without mutating dst.cpu)
    //  - Unknown future area id 25 (skipped cleanly without error)
    u8 wire[64];
    u32 w = 0u;
    u32 craftMask = (1u << storage::kAreaCpu) | (1u << storage::kAreaCharacterRng) | (1u << 25);
    wire[w++] = storage::kShareMagic;
    wire[w++] = storage::kShareVersion; // uncompressed
    storage::shareWriteBe32(wire + w, craftMask);
    w += 4u;
    // Area 7 (CPU) with mismatched generation 99.
    wire[w++] = storage::kAreaCpu;
    wire[w++] = 99u;
    wire[w++] = 2u;
    wire[w++] = 0xAAu;
    wire[w++] = 0xBBu;
    // Area 13 (CharacterRng) with generation 1 and shorter length 2 (only turnip + smash).
    wire[w++] = storage::kAreaCharacterRng;
    wire[w++] = 1u;
    wire[w++] = 2u;
    wire[w++] = main::kTurnipMrSaturn;
    wire[w++] = main::kSmashFryingPan;
    // Unknown future area 25 with 3 bytes.
    wire[w++] = 25u;
    wire[w++] = 1u;
    wire[w++] = 3u;
    wire[w++] = 1u;
    wire[w++] = 2u;
    wire[w++] = 3u;
    u16 crc = storage::shareCrc16(wire, w);
    storage::shareWriteBe16(wire + w, crc);
    w += 2u;

    char compatCode[256];
    CHECK(storage::shareBase32Encode(wire, w, compatCode, sizeof(compatCode), true) > 0u);

    main::Settings defaults;
    initCleanSettings(defaults);
    main::Settings target = defaults;
    target.cpu.percent = 45;
    target.characterRng.gnwHammer = 9;
    target.characterRng.luigiMisfire = main::kMisfireNever;

    storage::ShareCodeStats cstats;
    CHECK_EQ(storage::kShareOk,
             storage::applyShareCode(compatCode, target, storage::kShareMaskAll | (1u << 25), s_scratch, &cstats,
                                     &defaults));
    CHECK_EQ(storage::areaBit(storage::kAreaCharacterRng), cstats.appliedMask);
    CHECK_EQ(storage::areaBit(storage::kAreaCpu), cstats.genMismatchMask);
    CHECK_EQ(1u << 25, cstats.skippedMask);
    CHECK_EQ(1, cstats.grownAreas);
    CHECK_EQ(45, target.cpu.percent); // untouched by mismatched gen
    CHECK_EQ(main::kTurnipMrSaturn, target.characterRng.peachTurnip);
    CHECK_EQ(main::kSmashFryingPan, target.characterRng.peachSmash);
    CHECK_EQ(0, target.characterRng.gnwHammer);       // trailing byte reset to default
    CHECK_EQ(0, target.characterRng.luigiMisfire);    // trailing byte reset to default
}

TEST(share_code, every_bit_flip_truncation_and_hostile_fuzz_rejected_atomically)
{
    main::Settings src;
    initCleanSettings(src);
    src.cpu.percent = 60;
    src.comboTrainer.fixPosition = 1;
    src.stageOptions.fodLeft = main::kFodHighest;

    char code[storage::kShareMaxCodeChars];
    u32 mask = storage::areaBit(storage::kAreaCpu) | storage::areaBit(storage::kAreaComboTrainer)
               | storage::areaBit(storage::kAreaStageOptions);
    CHECK_EQ(storage::kShareOk, storage::encodeShareCode(src, mask, code, sizeof(code), s_scratch));

    u8 wire[storage::kShareMaxWire];
    u32 wireLen = 0u;
    CHECK_EQ(storage::kShareOk, storage::shareBase32Decode(code, wire, sizeof(wire), wireLen));
    CHECK(wireLen > storage::kShareHeaderBytes + storage::kShareTrailerBytes);

    // Flip every single bit of every single wire byte: EVERY flip must fail decode/CRC/header
    // and leave target Settings 100% byte-identical!
    main::Settings sentinel;
    initCleanSettings(sentinel);
    sentinel.cpu.percent = 111;
    sentinel.comboTrainer.fixedDamage = 33;

    for (u32 b = 0u; b < wireLen; b++)
    {
        for (int bit = 0; bit < 8; bit++)
        {
            u8 mutated[storage::kShareMaxWire];
            memcpy(mutated, wire, wireLen);
            mutated[b] ^= static_cast<u8>(1u << bit);
            char badCode[storage::kShareMaxCodeChars];
            CHECK(storage::shareBase32Encode(mutated, wireLen, badCode, sizeof(badCode), false) > 0u);
            main::Settings probe = sentinel;
            storage::ShareCodeResult r = storage::applyShareCode(badCode, probe, storage::kShareMaskAll, s_scratch);
            CHECK(r != storage::kShareOk);
            CHECK_EQ(0, memcmp(&sentinel, &probe, sizeof(sentinel)));
        }
    }

    // Truncations at every length must fail cleanly.
    u32 codeLen = static_cast<u32>(strlen(code));
    for (u32 cut = 0u; cut < codeLen; cut++)
    {
        char trunc[storage::kShareMaxCodeChars];
        memcpy(trunc, code, cut);
        trunc[cut] = '\0';
        main::Settings probe = sentinel;
        CHECK(storage::applyShareCode(trunc, probe, storage::kShareMaskAll, s_scratch) != storage::kShareOk);
        CHECK_EQ(0, memcmp(&sentinel, &probe, sizeof(sentinel)));
    }

    // Invalid Base32 chars ('U', '!', '@'), empty mask, tiny buffer, NULL args.
    main::Settings probe = sentinel;
    CHECK_EQ(storage::kShareErrBadChar,
             storage::applyShareCode("UUUU-UUUU-UUUU", probe, storage::kShareMaskAll, s_scratch));
    CHECK_EQ(storage::kShareErrBadChar,
             storage::applyShareCode("1234-!@#$", probe, storage::kShareMaskAll, s_scratch));
    CHECK_EQ(storage::kShareErrEmptyMask, storage::encodeShareCode(src, 0u, code, sizeof(code), s_scratch));
    CHECK_EQ(storage::kShareErrBufTooSmall, storage::encodeShareCode(src, mask, code, 8u, s_scratch));
    CHECK_EQ(storage::kShareErrNull, storage::applyShareCode(NULL, probe, storage::kShareMaskAll, s_scratch));

    // Deterministic pseudo-random hostile valid-CRC payload fuzz (128 cases).
    u32 rng = 0xC0DE1234u;
    for (int iter = 0; iter < 128; iter++)
    {
        u32 payLen = (rng % 48u);
        rng = rng * 1664525u + 1013904223u;
        u8 fuzzWire[96];
        fuzzWire[0] = storage::kShareMagic;
        fuzzWire[1] = static_cast<u8>(storage::kShareVersion | ((iter & 1) ? storage::kShareFlagRle : 0u));
        for (u32 j = 2u; j < storage::kShareHeaderBytes + payLen; j++)
        {
            rng = rng * 1664525u + 1013904223u;
            fuzzWire[j] = static_cast<u8>(rng >> 24);
        }
        u32 total = storage::kShareHeaderBytes + payLen;
        u16 crc = storage::shareCrc16(fuzzWire, total);
        storage::shareWriteBe16(fuzzWire + total, crc);
        total += 2u;

        char fcode[256];
        CHECK(storage::shareBase32Encode(fuzzWire, total, fcode, sizeof(fcode), false) > 0u);
        main::Settings fdst = sentinel;
        // Must never crash or overrun buffers regardless of valid-CRC random bytes.
        storage::ShareCodeResult fr = storage::applyShareCode(fcode, fdst, storage::kShareMaskAll, s_scratch);
        CHECK(fr != storage::kShareOk);
        CHECK_EQ(0, memcmp(&sentinel, &fdst, sizeof(sentinel)));
    }
}

TEST(share_code, big_endian_wire_format_and_menu_field_clamping)
{
    main::Settings src;
    initCleanSettings(src);
    src.general.playerPercent = 0x0123u;       // 291 -> wire bytes 0x01, 0x23
    src.osdPresets.customMask[0] = 0x80012345u; // wire bytes 0x80, 0x01, 0x23, 0x45

    char beCode[storage::kShareMaxCodeChars];
    u32 beMask = storage::areaBit(storage::kAreaGeneral) | storage::areaBit(storage::kAreaOsdPresets);
    CHECK_EQ(storage::kShareOk, storage::encodeShareCode(src, beMask, beCode, sizeof(beCode), s_scratch));

    storage::ShareCodeInfo info;
    CHECK_EQ(storage::kShareOk, storage::shareDecodeAndVerify(beCode, s_scratch, info));
    // First area is kAreaGeneral (id 1): payload starts at offset 3 -> playerPercent BE bytes [0x01, 0x23].
    CHECK_EQ(storage::kAreaGeneral, s_scratch.raw[0]);
    CHECK_EQ(0x01u, s_scratch.raw[3]);
    CHECK_EQ(0x23u, s_scratch.raw[4]);

    main::Settings roundtrip;
    initCleanSettings(roundtrip);
    CHECK_EQ(storage::kShareOk, storage::applyShareCode(beCode, roundtrip, storage::kShareMaskAll, s_scratch));
    CHECK_EQ(0x0123u, roundtrip.general.playerPercent);
    CHECK_EQ(0x80012345u, roundtrip.osdPresets.customMask[0]);

    // Hostile out-of-range menu-bound values must be clamped safely on apply.
    main::Settings hostile;
    initCleanSettings(hostile);
    hostile.general.playerPercent = 65535u;
    hostile.general.cameraMode = 99u;
    hostile.general.gameSpeed = 99u;
    hostile.cpu.percent = 5000u;
    hostile.cpu.options.behavior = 99u;
    hostile.cpu.options.counterGround = 255u;
    hostile.osd.position = 99u;
    hostile.osd.maxMessages = 0u;
    hostile.recording.hmnSlot = 99u;
    hostile.comboTrainer.fixedDamage = 9999u;

    char hCode[storage::kShareMaxCodeChars];
    CHECK_EQ(storage::kShareOk, storage::encodeShareCode(hostile, storage::kShareMaskAll, hCode, sizeof(hCode), s_scratch));
    main::Settings dst;
    initCleanSettings(dst);
    CHECK_EQ(storage::kShareOk, storage::applyShareCode(hCode, dst, storage::kShareMaskAll, s_scratch));
    CHECK_EQ(999u, dst.general.playerPercent);
    CHECK(dst.general.cameraMode <= 2u);
    CHECK(dst.general.gameSpeed <= 4u);
    CHECK(dst.controls.advanceDelay >= 5u && dst.controls.advanceDelay <= 60u);
    CHECK(dst.controls.dpadLeft <= 1u);
    CHECK(dst.controls.dpadRight <= 1u);
    CHECK(dst.cpu.options.advHit >= 1u && dst.cpu.options.advHit <= cpu::kAdvancedHits);
    CHECK(dst.cpu.options.advDelayGround <= 99u);
    CHECK_EQ(999u, dst.cpu.percent);
    CHECK(dst.cpu.options.behavior <= 4u);
    CHECK(dst.cpu.options.counterGround < static_cast<u8>(cpu::actionCount(cpu::kListGround)));
    CHECK(dst.osd.position <= 3u);
    CHECK(dst.osd.maxMessages >= 1u && dst.osd.maxMessages <= 6u);
    CHECK(dst.recording.hmnSlot <= 12u);
    CHECK_EQ(999u, dst.comboTrainer.fixedDamage);
    for (int side = 0; side < main::kSideCount; side++)
    {
        for (int r = 0; r < main::kInfoRows; r++)
        {
            CHECK(dst.info[side].rows[r] < ui::kInfoValueCount);
        }
    }
    for (int i = 0; i < 4; i++)
    {
        CHECK(dst.cpu.options.techChance[i] <= 100u);
        CHECK(dst.cpu.options.getupChance[i] <= 100u);
    }
    for (int i = 0; i < 6; i++)
    {
        CHECK(dst.recording.hmnChance[i] <= 100u);
        CHECK(dst.recording.cpuChance[i] <= 100u);
        CHECK(dst.recording.hmnChanceExt[i] <= 100u);
        CHECK(dst.recording.cpuChanceExt[i] <= 100u);
    }
    CHECK(dst.cpu.options.revSlot2Action[cpu::kRevOnHit] < static_cast<u8>(cpu::actionCount(cpu::kListGround)));
    CHECK(dst.cpu.options.revSlot2Action[cpu::kRevOnShield] < static_cast<u8>(cpu::actionCount(cpu::kListShield)));
    CHECK(dst.cpu.options.revSlot2Action[cpu::kRevOnGetup] <= 4u);
    CHECK(dst.cpu.options.revSlot2Action[cpu::kRevOnLedge] <= 5u);

    // Legitimate high Advanced Counter delays (e.g. 60f) and advHit == kAdvancedHits must survive clamping.
    dst.cpu.options.advHit = cpu::kAdvancedHits;
    dst.cpu.options.advDelayGround = 60u;
    dst.cpu.options.advDelayAir = 75u;
    dst.cpu.options.advDelayShield = 99u;
    dst.controls.advanceDelay = 0u;
    storage::shareClampMenuSettings(dst);
    CHECK_EQ(static_cast<u32>(cpu::kAdvancedHits), static_cast<u32>(dst.cpu.options.advHit));
    CHECK_EQ(60u, static_cast<u32>(dst.cpu.options.advDelayGround));
    CHECK_EQ(75u, static_cast<u32>(dst.cpu.options.advDelayAir));
    CHECK_EQ(99u, static_cast<u32>(dst.cpu.options.advDelayShield));
    CHECK_EQ(5u, static_cast<u32>(dst.controls.advanceDelay));
}
