// Host unit & fuzz tests for the composable shareable lab state codec
// (src/main/storage/share_code.h).
#include <string.h>

#include "host/fakes.h"
#include "host/test.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/share_code.h"

using namespace tm;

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
    CHECK_EQ(storage::kShareOk, storage::encodeShareCode(src, mask, code, sizeof(code), &encStats));
    CHECK_EQ(mask, encStats.codeMask);
    CHECK(encStats.compressed);
    CHECK(encStats.wireBytes < encStats.rawBytes);
    // Hyphen grouping sanity: index 4 must be '-' for codes longer than 4 chars.
    CHECK(strlen(code) > 8);
    CHECK_EQ('-', code[4]);

    storage::ShareCodeInfo info;
    CHECK_EQ(storage::kShareOk, storage::inspectShareCode(code, info));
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
    CHECK_EQ(storage::kShareOk, storage::applyShareCode(code, dst, storage::kShareMaskAll, &decStats));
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
    CHECK_EQ(storage::kShareOk, storage::encodeShareCode(src, fullMask, code, sizeof(code)));

    // Apply ONLY Combo Trainer + Display; CPU and General must remain untouched.
    main::Settings dst;
    initCleanSettings(dst);
    dst.cpu.percent = 17;
    dst.general.playerPercent = 64;
    dst.comboTrainer.fixedDamage = 10;

    u32 allowed = storage::areaBit(storage::kAreaComboTrainer) | storage::areaBit(storage::kAreaDisplay);
    storage::ShareCodeStats stats;
    CHECK_EQ(storage::kShareOk, storage::applyShareCode(code, dst, allowed, &stats));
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
    CHECK_EQ(storage::kShareOk, storage::encodeShareCode(src, mask, code, sizeof(code)));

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
    CHECK_EQ(storage::kShareOk, storage::applyShareCode(messy, dst, storage::kShareMaskAll));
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
             storage::applyShareCode(compatCode, target, storage::kShareMaskAll | (1u << 25), &cstats, &defaults));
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
    CHECK_EQ(storage::kShareOk, storage::encodeShareCode(src, mask, code, sizeof(code)));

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
            storage::ShareCodeResult r = storage::applyShareCode(badCode, probe, storage::kShareMaskAll);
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
        CHECK(storage::applyShareCode(trunc, probe, storage::kShareMaskAll) != storage::kShareOk);
        CHECK_EQ(0, memcmp(&sentinel, &probe, sizeof(sentinel)));
    }

    // Invalid Base32 chars ('U', '!', '@'), empty mask, tiny buffer, NULL args.
    main::Settings probe = sentinel;
    CHECK_EQ(storage::kShareErrBadChar, storage::applyShareCode("UUUU-UUUU-UUUU", probe, storage::kShareMaskAll));
    CHECK_EQ(storage::kShareErrBadChar, storage::applyShareCode("1234-!@#$", probe, storage::kShareMaskAll));
    CHECK_EQ(storage::kShareErrEmptyMask, storage::encodeShareCode(src, 0u, code, sizeof(code)));
    CHECK_EQ(storage::kShareErrBufTooSmall, storage::encodeShareCode(src, mask, code, 8u));
    CHECK_EQ(storage::kShareErrNull, storage::applyShareCode(NULL, probe, storage::kShareMaskAll));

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
        storage::ShareCodeResult fr = storage::applyShareCode(fcode, fdst, storage::kShareMaskAll);
        CHECK(fr != storage::kShareOk);
        CHECK_EQ(0, memcmp(&sentinel, &fdst, sizeof(sentinel)));
    }
}
