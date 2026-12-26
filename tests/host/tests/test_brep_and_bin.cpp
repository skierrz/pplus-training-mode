// Host unit & adversarial tests for Package 3 pure C++03 replay parsers:
//  - Brawl / Brawlback `.bin` outer header, 0xDEADBEEF CRC-32, LZ11, PR05 meta, .npr skip
//  - RFC 1950/1951 zlib inflate (stored, fixed, dynamic + adversarial corruption/bombs)
//  - Brawl Online `.brep` MatchSeeds (5 verified vectors), LE ComputeFrameChecksum (2 live
//    vectors), SetupKey same-build check, CodeMenuLine scanner, CountdownSlots, FRMS XOR-delta
//    + pad sanitization + record::Input conversion, INFO & SETP JSON + task walker, SdBrep bridge.
#include <string.h>

#include "host/fakes.h"
#include "host/test.h"
#include "main/game/replay_takeover_core.h"
#include "shared/brep_core.h"
#include "shared/brep_inflate.h"
#include "shared/replay_bin_core.h"
#include "shared/replay_bridge.h"

using namespace tm;

namespace {
    static void writeBe16(u8* p, u16 v)
    {
        p[0] = static_cast<u8>(v >> 8);
        p[1] = static_cast<u8>(v & 0xFFu);
    }

    static void writeBe32(u8* p, u32 v)
    {
        p[0] = static_cast<u8>(v >> 24);
        p[1] = static_cast<u8>((v >> 16) & 0xFFu);
        p[2] = static_cast<u8>((v >> 8) & 0xFFu);
        p[3] = static_cast<u8>(v & 0xFFu);
    }

    static void writeLe16(u8* p, u16 v)
    {
        p[0] = static_cast<u8>(v & 0xFFu);
        p[1] = static_cast<u8>(v >> 8);
    }

    static void writeLe32(u8* p, u32 v)
    {
        p[0] = static_cast<u8>(v & 0xFFu);
        p[1] = static_cast<u8>((v >> 8) & 0xFFu);
        p[2] = static_cast<u8>((v >> 16) & 0xFFu);
        p[3] = static_cast<u8>(v >> 24);
    }

    struct TaskWalkAccum {
        u32 listsSeen;
        u32 namesSeen;
        char firstTask[32];
        char secondListTask[32];
    };

    static void onTestTask(u32 listIdx, const char* name, void* ctx)
    {
        TaskWalkAccum* a = static_cast<TaskWalkAccum*>(ctx);
        if (listIdx == 0u && a->firstTask[0] == '\0')
        {
            strncpy(a->firstTask, name, sizeof(a->firstTask) - 1u);
            a->firstTask[sizeof(a->firstTask) - 1u] = '\0';
        }
        if (listIdx == 1u && a->secondListTask[0] == '\0')
        {
            strncpy(a->secondListTask, name, sizeof(a->secondListTask) - 1u);
            a->secondListTask[sizeof(a->secondListTask) - 1u] = '\0';
        }
        a->namesSeen++;
    }

    static void onTestListEnd(u32, void* ctx)
    {
        TaskWalkAccum* a = static_cast<TaskWalkAccum*>(ctx);
        a->listsSeen++;
    }
}

TEST(brep_and_bin, match_seeds_verified_vectors)
{
    struct Vec {
        u32 seed;
        u32 matchIndex;
        u32 expect[3];
    };
    static const Vec kVecs[] = {
        {0x00000000u, 0u, {0x25A5B3E7u, 0x474E2888u, 0x2E8D2500u}},
        {0x00000001u, 0u, {0x3EB22F0Du, 0x6BA9CF37u, 0x7D4949B1u}},
        {0x12345678u, 1u, {0x713D75AAu, 0x30F0A5D3u, 0xAE69B90Au}},
        {0xDEADBEEFu, 7u, {0x46257214u, 0x54DB850Eu, 0x4FA4F6EEu}},
        {0xFFFFFFFFu, 0xFFFFFFFFu, {0x1DA89DEDu, 0x4A0FD0B4u, 0x12316109u}}
    };
    for (u32 i = 0u; i < sizeof(kVecs) / sizeof(kVecs[0]); i++)
    {
        u32 got[3] = {0u, 0u, 0u};
        brep::matchSeeds(kVecs[i].seed, kVecs[i].matchIndex, got);
        CHECK_EQ(kVecs[i].expect[0], got[0]);
        CHECK_EQ(kVecs[i].expect[1], got[1]);
        CHECK_EQ(kVecs[i].expect[2], got[2]);
    }
}

TEST(brep_and_bin, frame_checksum_verified_live_vectors)
{
    const u32 top1[5] = {974u, 0x79C26AEBu, 0x324EC10Cu, 0xEDEDA443u, 0x5C6691E8u};
    CHECK_EQ(0xDA705D49u, brep::crc32LeWords(top1, 5u));

    const u32 top2[5] = {120u, 0x271F3DDAu, 0x3CC33F5Au, 0x386EEDB9u, 0xAA28170Au};
    CHECK_EQ(0xD0E13279u, brep::crc32LeWords(top2, 5u));

    u32 fighters[4][6];
    memset(fighters, 0, sizeof(fighters));
    for (int p = 0; p < 4; p++)
    {
        fighters[p][0] = 0xFFu;
    }
    fighters[0][0] = 0u;
    fighters[0][1] = 0x42200000u; // 40.0f
    fighters[0][2] = 4u;
    const u32 rng[3] = {0x11111111u, 0x22222222u, 0x33333333u};
    u32 fcrc = brep::crc32LeWords(&fighters[0][0], 24u);
    const u32 manual[5] = {555u, rng[0], rng[1], rng[2], fcrc};
    CHECK_EQ(brep::crc32LeWords(manual, 5u), brep::computeFrameChecksum(555u, rng, fighters));
}

TEST(brep_and_bin, zlib_inflate_stored_fixed_dynamic_and_adversarial)
{
    brep::InflateWork work;
    u8 out[512];
    u32 outLen = 0u;

    // 1. Stored block: "Hello P+TMM!" (zlib.compress(b"Hello P+TMM!", 0))
    static const u8 kStored[] = {
        0x78, 0x01, 0x01, 0x0C, 0x00, 0xF3, 0xFF,
        'H', 'e', 'l', 'l', 'o', ' ', 'P', '+', 'T', 'M', 'M', '!',
        0x19, 0xC8, 0x03, 0x9F
    };
    CHECK(brep::zlibInflate(kStored, sizeof(kStored), out, sizeof(out), &work, outLen));
    CHECK_EQ(12u, outLen);
    CHECK(memcmp(out, "Hello P+TMM!", 12u) == 0);

    // 2. Fixed Huffman RLE overlapping match: 64 x 'A' (zlib.compress(b"A"*64, 9))
    static const u8 kFixedRle[] = {0x78, 0xDA, 0x73, 0x74, 0xA4, 0x0C, 0x00, 0x00, 0x10, 0x7E, 0x10, 0x41};
    CHECK(brep::zlibInflate(kFixedRle, sizeof(kFixedRle), out, sizeof(out), &work, outLen));
    CHECK_EQ(64u, outLen);
    for (u32 i = 0u; i < 64u; i++) CHECK_EQ(static_cast<u8>('A'), out[i]);

    // 3. Dynamic Huffman (btype == 2) 327-byte JSON payload.
    static const u8 kDynJson[] = {
        0x78, 0xDA, 0x45, 0x8E, 0xE9, 0x4E, 0xC3, 0x30, 0x10, 0x84, 0x5F, 0xA5, 0x2C, 0x87, 0x38, 0x8C,
        0xD4, 0xA4, 0xE5, 0x8A, 0x84, 0x04, 0x14, 0xCA, 0x19, 0x08, 0x4D, 0x39, 0xA3, 0x80, 0x4C, 0xE2,
        0x1C, 0xC4, 0x8E, 0x8B, 0xED, 0x94, 0x86, 0x2A, 0xEF, 0x8E, 0x1D, 0x09, 0xAA, 0xFD, 0xB3, 0x3B,
        0x3B, 0xFB, 0xED, 0xCC, 0x61, 0x0A, 0x8E, 0x85, 0x40, 0xE6, 0x0C, 0x9C, 0x3E, 0x82, 0x09, 0x17,
        0x4A, 0x82, 0xD3, 0xD3, 0x8A, 0xC2, 0x29, 0x01, 0x07, 0x3C, 0x5E, 0x10, 0xC6, 0xCB, 0x8E, 0xAF,
        0x70, 0x9C, 0x57, 0xAC, 0x63, 0x03, 0x82, 0x8C, 0xD3, 0x58, 0xBB, 0x82, 0x2E, 0x6A, 0x2B, 0xD4,
        0x77, 0x14, 0xD7, 0x44, 0x18, 0x6D, 0xDE, 0x32, 0x5A, 0x68, 0x94, 0x61, 0xA1, 0x09, 0x43, 0x3E,
        0xD3, 0x37, 0x1A, 0x67, 0x68, 0x16, 0x34, 0xE8, 0xCF, 0x62, 0x2F, 0x2C, 0x98, 0x46, 0x7C, 0x61,
        0xB2, 0xA1, 0x09, 0xCD, 0x20, 0x0B, 0x43, 0x0C, 0x20, 0x51, 0x2E, 0x2E, 0x75, 0x1C, 0x01, 0x26,
        0x97, 0x4B, 0x28, 0x21, 0xBA, 0x4B, 0x13, 0x0F, 0xC7, 0x7E, 0x2D, 0x15, 0x61, 0x10, 0xA2, 0x00,
        0x58, 0x35, 0xE0, 0x94, 0x92, 0x48, 0xE5, 0xBC, 0xD4, 0xEB, 0x11, 0x31, 0xA1, 0xFE, 0x9B, 0xB1,
        0xA6, 0x41, 0xA8, 0xB1, 0x4C, 0x9A, 0x1F, 0x5D, 0xCB, 0xEE, 0xF5, 0x77, 0x76, 0xF7, 0xF6, 0x0F,
        0xF0, 0x47, 0x14, 0x93, 0x24, 0xCD, 0xF2, 0xCF, 0x82, 0xB2, 0x92, 0x4F, 0xBE, 0x84, 0x54, 0xD5,
        0xF4, 0x7B, 0x56, 0xFF, 0x1C, 0x9F, 0x0C, 0x4E, 0xCF, 0x86, 0xE7, 0x17, 0x97, 0x57, 0xD7, 0x37,
        0xEE, 0xED, 0x9D, 0x77, 0x3F, 0xF2, 0xC7, 0x0F, 0x8F, 0x4F, 0xCF, 0x2F, 0xAF, 0x4B, 0x47, 0xCB,
        0x2B, 0xAB, 0x6F, 0x6B, 0x9B, 0xEB, 0x1B, 0xEF, 0x5B, 0xDB, 0x87, 0xD0, 0xFC, 0x02, 0x6D, 0x76,
        0x65, 0xB8
    };
    const char* expectJson =
        "{\"v\":1,\"sim\":4,\"ports\":3,\"stage\":\"Pokemon Stadium 2\",\"holds\":[0,0,0,0],"
        "\"players\":[{\"port\":1,\"char\":\"Fox\",\"tag\":\"P1\"},{\"port\":2,\"char\":\"Falco\",\"tag\":\"P2\"}],"
        "\"tasks\":[[\"ftManager\",\"stMelee\",\"gfPadSystem\"],[\"muCollection\",\"Replay\",\"ReplayTask\"]],"
        "\"msg\":\"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()_+-=\"}";
    CHECK(brep::zlibInflate(kDynJson, sizeof(kDynJson), out, sizeof(out), &work, outLen));
    CHECK_EQ(static_cast<u32>(strlen(expectJson)), outLen);
    CHECK(memcmp(out, expectJson, outLen) == 0);

    // 4. Adversarial checks: truncated, bad Adler, bad header, tiny output buffer (bomb cap).
    CHECK(!brep::zlibInflate(kDynJson, sizeof(kDynJson) - 1u, out, sizeof(out), &work, outLen));
    CHECK(!brep::zlibInflate(kFixedRle, sizeof(kFixedRle), out, 16u, &work, outLen));
    u8 badAdler[sizeof(kStored)];
    memcpy(badAdler, kStored, sizeof(kStored));
    badAdler[sizeof(badAdler) - 1u] ^= 0x01u;
    CHECK(!brep::zlibInflate(badAdler, sizeof(badAdler), out, sizeof(out), &work, outLen));
    u8 badHdr[8] = {0x78, 0x00, 0x01, 0x00, 0x00, 0xFF, 0xFF, 0x00};
    CHECK(!brep::zlibInflate(badHdr, sizeof(badHdr), out, sizeof(out), &work, outLen));
    // Oversubscribed/corrupt bit patterns must fail cleanly without OOB.
    u8 corrupt[32];
    for (u32 i = 0u; i < 32u; i++) corrupt[i] = static_cast<u8>((i * 73u) ^ 0xA5u);
    corrupt[0] = 0x78u;
    corrupt[1] = 0x9Cu;
    CHECK(!brep::zlibInflate(corrupt, sizeof(corrupt), out, sizeof(out), &work, outLen));
}

TEST(brep_and_bin, bin_container_crc_lz11_pr05_meta_and_npr_skip)
{
    // Synthesize a valid uncompressed `.bin` payload with PR05 + gmGlobalModeMelee+0x08.
    u8 dec[0x3A0];
    memset(dec, 0, sizeof(dec));
    memcpy(dec + 0x34u, "PR05", 4u);
    writeBe16(dec + 0x3Au, 9426u); // frameCount
    dec[0x54u] = static_cast<u8>(0u << 2); // VS mode
    writeBe16(dec + 0x66u, 0x0002u);       // Final Destination
    writeBe32(dec + 0x6Cu, 28800u);        // 8:00
    // P1: Fox (0x06), Human (0), costume 2, tag "SKIER"
    dec[0xE4u + 0x00u] = 0x06u;
    dec[0xE4u + 0x01u] = 0u;
    dec[0xE4u + 0x02u] = 2u;
    dec[0xE4u + 0x05u] = 2u;
    writeBe16(dec + 0xE4u + 0x0Cu, 'S');
    writeBe16(dec + 0xE4u + 0x0Eu, 'K');
    writeBe16(dec + 0xE4u + 0x10u, 'I');
    writeBe16(dec + 0xE4u + 0x12u, 'E');
    writeBe16(dec + 0xE4u + 0x14u, 'R');
    // P2: Mario (0x00), CPU (1)
    dec[0xE4u + 0x5Cu + 0x00u] = 0x00u;
    dec[0xE4u + 0x5Cu + 0x01u] = 1u;
    dec[0xE4u + 2u * 0x5Cu + 0x01u] = 3u;
    dec[0xE4u + 3u * 0x5Cu + 0x01u] = 3u;

    // Wrap in 0x20 outer header with 32 B file padding and 0xDEADBEEF CRC-32.
    u8 fileBuf[0x20 + sizeof(dec) + 16];
    memset(fileBuf, 0, sizeof(fileBuf));
    fileBuf[0x14] = 0x21u;
    fileBuf[0x15] = 0x02u;
    fileBuf[0x16] = 0x00u;
    fileBuf[0x17] = 0xDBu;
    writeBe32(fileBuf + 0x18u, static_cast<u32>(sizeof(dec)));
    writeBe32(fileBuf + 0x1Cu, static_cast<u32>(sizeof(dec)));
    memcpy(fileBuf + 0x20u, dec, sizeof(dec));
    u32 crc = replay::binComputeOuterCrc(fileBuf, 0x20u + static_cast<u32>(sizeof(dec)));
    writeBe32(fileBuf + 0x10u, crc);

    replay::BinHeaderInfo hdr;
    CHECK(replay::binParseOuterHeader(fileBuf, sizeof(fileBuf), hdr));
    CHECK_EQ(0u, hdr.isLz11);
    CHECK(replay::binVerifyOuterCrc(fileBuf, sizeof(fileBuf), hdr));

    // Flipping one payload byte invalidates CRC.
    fileBuf[0x40] ^= 0x01u;
    CHECK(!replay::binVerifyOuterCrc(fileBuf, sizeof(fileBuf), hdr));
    fileBuf[0x40] ^= 0x01u;

    replay::BinMeta meta;
    CHECK(replay::binParseDecompressedMeta(fileBuf + 0x20u, hdr.decompLen, meta));
    CHECK_EQ(9426u, meta.frameCount);
    CHECK_EQ(0x0002u, meta.stageKind);
    CHECK_EQ(28800u, meta.timeLimit);
    CHECK_EQ(2u, meta.playerCount);
    CHECK_EQ(0x03u, meta.activeMask);
    CHECK_EQ(0x06u, meta.charKind[0]);
    CHECK(strcmp(meta.tag[0], "SKIER") == 0);

    // LZ11 round-trip with overlapping RLE backref: literal 'X' + copy disp=1 len=17 (ind=0).
    // Header: 0x11, size=18 (0x12,0x00,0x00); flags=0x40 (bit0=lit, bit1=backref):
    // literal 'X', backref ind=0: b0=0x00, b1=0x00, b2=0x00 -> len=0+0x11=17, disp=0+1=1.
    static const u8 kLz11[] = {0x11, 18, 0, 0, 0x40, 'X', 0x00, 0x00, 0x00};
    u8 lzOut[32];
    u32 lzOutLen = 0u;
    CHECK(replay::binLz11Decompress(kLz11, sizeof(kLz11), lzOut, sizeof(lzOut), lzOutLen));
    CHECK_EQ(18u, lzOutLen);
    for (u32 i = 0u; i < 18u; i++) CHECK_EQ(static_cast<u8>('X'), lzOut[i]);
    // Reject truncated/OOB LZ11 and P0 #2 regressions (lzSize == 0 extended-size bypass & short CRC underflow).
    CHECK(!replay::binLz11Decompress(kLz11, 5u, lzOut, sizeof(lzOut), lzOutLen));
    CHECK(!replay::binLz11Decompress(kLz11, sizeof(kLz11), lzOut, 10u, lzOutLen));
    {
        u8 badExt[0x30];
        memset(badExt, 0, sizeof(badExt));
        badExt[0x15] = 2u;
        badExt[0x17] = 0xDBu;
        writeBe32(badExt + 0x18u, replay::kBinMinDecompLen);
        writeBe32(badExt + 0x1Cu, 0x10u);
        badExt[0x20] = 0x11u; // LZ11 magic with 24-bit lzSize == 0 and extended 32-bit size > decompLen
        writeLe32(badExt + 0x24u, 0x00100000u);
        replay::BinHeaderInfo badHdr;
        CHECK(!replay::binParseOuterHeader(badExt, sizeof(badExt), badHdr));

        // Short buffer (< kBinOuterHdrSize) must never underflow unsigned fileSize - kBinOuterHdrSize.
        replay::BinHeaderInfo dummyHdr;
        memset(&dummyHdr, 0, sizeof(dummyHdr));
        dummyHdr.compLen = 16u;
        CHECK(!replay::binVerifyOuterCrc(badExt, 0u, dummyHdr));
        CHECK(!replay::binVerifyOuterCrc(badExt, replay::kBinOuterHdrSize - 1u, dummyHdr));
    }

    // File type & subdir helpers.
    static const u8 kNpr[8] = {'B', 'B', 'N', 'P', 'R', 0x00, 0x0D, 0x0A};
    static const u8 kBrep[8] = {0x89, 'B', 'R', 'P', 0x0D, 0x0A, 0x1A, 0x0A};
    CHECK(replay::binIsNprMagic(kNpr, 8u));
    CHECK(!replay::binIsBrepMagic(kNpr, 8u));
    CHECK(replay::binIsBrepMagic(kBrep, 8u));
    CHECK(replay::binHasSuffixCi("2026-12-09_Fox_vs_Falco.BIN", ".bin"));
    CHECK(replay::binHasSuffixCi("match.brep", ".brep"));
    CHECK(!replay::binHasSuffixCi("match.npr", ".bin"));
    CHECK(replay::binIsScannableSubdir("2026-12"));
    CHECK(!replay::binIsScannableSubdir("."));
    CHECK(!replay::binIsScannableSubdir(".."));
    CHECK(!replay::binIsScannableSubdir("a/b"));
}

TEST(brep_and_bin, setup_key_same_build_and_code_menu_scanner)
{
    // Standard 1v1 SetupKey: 0x85 + 81*4 = 457 B.
    u8 key[512];
    memset(key, 0, sizeof(key));
    key[0x74u] = 0x20u; // hazards OFF
    brep::SetupKeyInfo info;
    CHECK(brep::parseSetupKey(key, 457u, 81u, info));
    CHECK_EQ(0u, info.isTeams);
    CHECK_EQ(0u, info.hasStockControl);
    CHECK_EQ(1u, info.hazardsOff);
    CHECK_EQ(0x85u, info.cmOff);
    CHECK_EQ(0u, info.extraTailBytes);

    // Teams + Stock Control: 0x91 + 81*4 = 469 B, + 24 B restore tail = 493 B.
    key[0x0B] = 1u;          // isTeams
    key[0x68u + 5u] = 2u;    // rule[5] == 2 (Stock Control)
    CHECK(brep::parseSetupKey(key, 469u, 81u, info));
    CHECK_EQ(1u, info.isTeams);
    CHECK_EQ(1u, info.hasStockControl);
    CHECK_EQ(0x91u, info.cmOff);
    CHECK(brep::parseSetupKey(key, 493u, 81u, info));
    CHECK_EQ(1u, info.hasRestoreTail);

    // Cross-build mismatch: 80 live lines vs 81 recorded -> rejected cleanly!
    CHECK(!brep::parseSetupKey(key, 469u, 80u, info));
    CHECK(!brep::parseSetupKey(key, 470u, 81u, info)); // odd tail rejected

    // Synthetic Code Menu buffer with 4 lines: Compared, Ours (Autosave), Recorded (SlotColor), Excluded (Character Select).
    u8 cmBuf[0x200];
    memset(cmBuf, 0, sizeof(cmBuf));
    const u32 baseAddr = 0x804E0000u;
    // Line 0 at +0x00: type 1 (int), size 0x40, text 0x20, "Input Buffer: %d"
    writeBe16(cmBuf + 0x00u, 0x40u);
    cmBuf[0x02u] = 1u;
    cmBuf[0x06u] = 0x20u;
    writeBe32(cmBuf + 0x08u, 3u);
    strcpy(reinterpret_cast<char*>(cmBuf + 0x20u), "Input Buffer: %d");
    // Line 1 at +0x40: "Autosave Replays: %s" (Ours)
    writeBe16(cmBuf + 0x40u, 0x40u);
    cmBuf[0x42u] = 0u;
    cmBuf[0x46u] = 0x20u;
    writeBe32(cmBuf + 0x48u, 1u);
    writeBe32(cmBuf + 0x58u, baseAddr + 0x100u);
    strcpy(reinterpret_cast<char*>(cmBuf + 0x60u), "Autosave Replays: %s");
    // Line 2 at +0x80: "Player 1 Color: %s" (Recorded via slotColourAddrs)
    writeBe16(cmBuf + 0x80u, 0x40u);
    cmBuf[0x82u] = 0u;
    cmBuf[0x86u] = 0x20u;
    writeBe32(cmBuf + 0x88u, 5u);
    writeBe32(cmBuf + 0x98u, baseAddr + 0x120u);
    strcpy(reinterpret_cast<char*>(cmBuf + 0xA0u), "Player 1 Color: %s");
    // Line 3 at +0xC0: "Character Select: %s" (excluded!)
    writeBe16(cmBuf + 0xC0u, 0x40u);
    cmBuf[0xC2u] = 0u;
    cmBuf[0xC6u] = 0x20u;
    writeBe32(cmBuf + 0xD8u, baseAddr + 0x140u);
    strcpy(reinterpret_cast<char*>(cmBuf + 0xE0u), "Character Select: %s");

    const u32 slotAddrs[4] = {baseAddr + 0x80u, 0u, 0u, 0u};
    brep::CodeMenuLine lines[8];
    u32 n = brep::scanCodeMenuLines(cmBuf, baseAddr, sizeof(cmBuf), slotAddrs, lines, 8u);
    CHECK_EQ(3u, n);
    CHECK_EQ(static_cast<u8>(brep::kCodeMenuClassCompared), lines[0].cls);
    CHECK_EQ(3u, lines[0].value);
    CHECK_EQ(static_cast<u8>(brep::kCodeMenuClassOurs), lines[1].cls);
    CHECK_EQ(1u, lines[1].isAutosave);
    CHECK_EQ(static_cast<u8>(brep::kCodeMenuClassRecorded), lines[2].cls);
    CHECK_EQ(5u, lines[2].value);
}

TEST(brep_and_bin, frms_delta_xor_countdown_sanitize_and_record_input)
{
    // Countdown slots with P1 holding L (0x0040) on GC (type 0, reserved 0x0080 stripped),
    // P2 Wii Classic (type 1 = 0x1000), P3/P4 inactive.
    u16 holds[4] = {0x0040u | 0x0080u, 0x1000u, 0u, 0u};
    u8 cd[4][64];
    brep::buildCountdownSlots(0x03u, holds, cd);
    CHECK_EQ(0x00u, cd[0][0x38]);
    CHECK_EQ(0x40u, cd[0][0x03]);
    CHECK_EQ(0x00u, cd[0][0x02]); // START bit 0x10 stripped by kHoldButtonsMask
    CHECK_EQ(0x00u, cd[0][0x3F]);
    CHECK_EQ(0x00u, cd[1][0x38]);
    CHECK_EQ(0x01u, cd[1][0x3F]); // Wii type 1
    CHECK(brep::isWiiBrepPad(cd[1]));
    CHECK(!brep::isWiiBrepPad(cd[0]));
    CHECK_EQ(0xFFu, cd[2][0x38]);
    CHECK_EQ(0xFFu, cd[3][0x38]);

    // Build a 2-frame FRMS chunk for ports 0x03 (P1 & P2).
    u8 raw[8 + 2 * 2 * 64 + 2 * 4];
    memset(raw, 0, sizeof(raw));
    writeLe32(raw + 0u, 120u); // firstFrame
    writeLe16(raw + 4u, 2u);   // count
    raw[6] = 0x03u;            // ports P1+P2
    // Port 0 frame 0: A (0x0100) + stickX = 80
    u8* p0f0 = raw + 8u;
    p0f0[0x02] = 0x01u;
    p0f0[0x30] = 80u;
    // Port 0 frame 1 XOR delta: flip B (0x0200) and keep A -> XOR byte 0x02 with 0x02
    u8* p0f1 = p0f0 + 64u;
    p0f1[0x02] = 0x02u;
    // Port 1 frame 0: Z (0x0010) + cStickX = 60
    u8* p1f0 = p0f1 + 64u;
    p1f0[0x03] = 0x10u;
    p1f0[0x32] = 60u;
    // Checksums
    u32 crcOff = 8u + 4u * 64u;
    writeLe32(raw + crcOff, 0x11223344u);
    writeLe32(raw + crcOff + 4u, 0x55667788u);

    brep::FrmsHeader fhdr;
    u8 pads[2 * 4 * 64];
    u32 crcs[2] = {0u, 0u};
    CHECK(brep::decodeFrmsChunk(raw, sizeof(raw), fhdr, pads, 2u, crcs));
    CHECK_EQ(120u, fhdr.firstFrame);
    CHECK_EQ(2u, fhdr.count);
    CHECK_EQ(0x11223344u, crcs[0]);
    CHECK_EQ(0x55667788u, crcs[1]);
    // Frame 1 port 0 has A|B (0x03) and stickX still 80 via XOR delta.
    const u8* decP0F1 = pads + (1u * 4u + 0u) * 64u;
    CHECK_EQ(0x03u, decP0F1[0x02]);
    CHECK_EQ(80u, decP0F1[0x30]);
    // Inactive port 2 has 0xFF error.
    CHECK_EQ(0xFFu, pads[2u * 64u + 0x38u]);

    // Pad sanitization: START mask, NaN float zeroed, GON marker clears whole pad.
    u8 badPad[64];
    memset(badPad, 0, sizeof(badPad));
    badPad[0x02] = 0x11u; // START + A
    badPad[0x06] = 0x11u;
    writeBe32(badPad + 0x18u, 0x7FC00000u); // NaN
    badPad[0x3F] = 9u; // invalid controller type
    brep::sanitizeBrepPad(badPad, true);
    CHECK_EQ(0x01u, badPad[0x02]);
    CHECK_EQ(0x01u, badPad[0x06]);
    CHECK_EQ(0u, brep::readBe32(badPad + 0x18u));
    CHECK_EQ(0u, badPad[0x3F]);

    badPad[0x39] = 'G';
    badPad[0x3A] = 'O';
    badPad[0x3B] = 'N';
    brep::sanitizeBrepPad(badPad, true);
    CHECK_EQ(0u, badPad[0x02]);

    // Convert P1 frame 0 (Z + cStickX=60) to record::Input (default GC has Tap Jump ON = 0x8000).
    bool prevC = false;
    float prevL = 0.0f, prevR = 0.0f;
    brep::BrepRecordInput recIn;
    brep::brepPadToRecordInput(pads + 1u * 64u, prevC, prevL, prevR, recIn);
    CHECK(prevC);
    CHECK_EQ(0x8000u | 0x0009u | 0x0100u | 0x0021u, recIn.buttons);
    CHECK(recIn.cx > 0.7f && recIn.cx < 0.8f);
    CHECK(recIn.x > 0.7f && recIn.x < 0.8f);
}

TEST(brep_and_bin, info_setp_json_tasks_and_sd_brep_bridge)
{
    static const char kInfo[] =
        "{\"v\":1,\"stageId\":33,\"asl\":0,\"isTeams\":false,\"players\":["
        "{\"port\":1,\"characterId\":6,\"costume\":2,\"displayName\":\"FoxMain\",\"teamId\":null},"
        "{\"port\":2,\"characterId\":0,\"costume\":0,\"displayName\":\"MarioP2\",\"teamId\":null}]}";
    brep::InfoMeta meta;
    CHECK(brep::parseInfoJson(kInfo, static_cast<u32>(strlen(kInfo)), meta));
    CHECK_EQ(33u, meta.stageId);
    CHECK_EQ(2u, meta.playerCount);
    CHECK_EQ(0x03u, meta.activeMask);
    CHECK_EQ(6u, meta.charKind[0]);
    CHECK(strcmp(meta.tag[0], "FoxMain") == 0);
    CHECK(strcmp(meta.tag[1], "MarioP2") == 0);

    // 5-element Teams/non-contiguous SETP JSON + tasks walker.
    char initHex[65];
    for (int i = 0; i < 64; i++) initHex[i] = '0';
    initHex[0x14 * 2] = '0';
    initHex[0x14 * 2 + 1] = '3'; // substage = 3
    initHex[64] = '\0';
    char skHex[267];
    for (int i = 0; i < 266; i++) skHex[i] = '0';
    skHex[266] = '\0';
    char gfHex[49];
    for (int i = 0; i < 48; i++) gfHex[i] = '0';
    gfHex[48] = '\0';
    char pvHex[121];
    for (int i = 0; i < 120; i++) pvHex[i] = '0';
    pvHex[120] = '\0';

    char setpJson[1024];
    int n = 0;
    // Build compact valid SETP JSON with snprintf-free copy.
    const char* p1 = "{\"v\":1,\"sim\":4,\"seed\":1374130545,\"match_index\":10,\"ports\":5,\"start_frame\":120,"
                     "\"sync_task_order\":true,\"holds\":[64,0,32,0],\"init\":\"";
    const char* p2 = "\",\"setup_key\":\"";
    const char* p3 = "\",\"match_setup\":{\"asl\":16,\"stage\":1,\"game\":11,\"players\":[[42,128,\"";
    const char* p4 = "\",0,0],[34,6,\"";
    const char* p5 = "\",1,2]]},\"sync\":{\"app\":143485,\"serial\":65612,\"game_frame\":\"";
    const char* p6 = "\",\"rng\":[1,2,3],\"start_pos\":[2,0,1,3]},\"tasks\":[[\"ftManager\",\"stMelee\"],[\"muWifiIterface\"]]}";
    setpJson[0] = '\0';
    strcat(setpJson, p1);
    strcat(setpJson, initHex);
    strcat(setpJson, p2);
    strcat(setpJson, skHex);
    strcat(setpJson, p3);
    strcat(setpJson, pvHex);
    strcat(setpJson, p4);
    strcat(setpJson, pvHex);
    strcat(setpJson, p5);
    strcat(setpJson, gfHex);
    strcat(setpJson, p6);
    n = static_cast<int>(strlen(setpJson));

    brep::SetpData setp;
    CHECK(brep::parseSetpJson(setpJson, static_cast<u32>(n), setp));
    CHECK_EQ(4u, setp.sim);
    CHECK_EQ(1374130545u, setp.seed);
    CHECK_EQ(10u, setp.matchIndex);
    CHECK_EQ(5u, setp.ports);
    CHECK_EQ(3u, setp.init[0x14]);
    CHECK_EQ(16u, setp.aslButtons);
    CHECK_EQ(1u, setp.players[0].present);
    CHECK_EQ(42u, setp.players[0].charKind);
    CHECK_EQ(0x80u, setp.players[0].altFlags);
    CHECK_EQ(0u, setp.players[1].present);
    CHECK_EQ(1u, setp.players[2].present);
    CHECK_EQ(34u, setp.players[2].charKind);
    CHECK_EQ(1u, setp.players[2].team);
    CHECK_EQ(1u, setp.hasSync);
    CHECK_EQ(1u, setp.hasStartPos);
    CHECK_EQ(2u, setp.syncStartPos[0]);

    // SETP without match_setup recovers stageKind from init[0x12..0x13] and
    // players + 12-byte GC layouts from setup_key without crashing StageFiles.
    {
        u8 key[457];
        memset(key, 0, sizeof(key));
        key[0x12] = 0x00u;
        key[0x13] = 0x2Du;
        key[0x20] = 0x00u; key[0x21] = 0x00u; key[0x22] = 0x04u; key[0x23] = 0x02u; // P1 Mario c2
        key[0x24] = 0x07u; key[0x25] = 0x00u; key[0x26] = 0x04u; key[0x27] = 0x01u; // P2 Fox c1
        key[0x28] = 0x3Eu; key[0x29] = 0x03u;
        key[0x2C] = 0x3Eu; key[0x2D] = 0x03u;
        key[0x30] = 0x03u; key[0x3B] = 0x80u; // P1 GC layout byte 0 + byte 11
        key[0x3C] = 0x04u; key[0x47] = 0x00u; // P2 GC layout byte 0 + tap-jump off
        brep::SetupKeyInfo sk;
        CHECK(brep::parseSetupKey(key, sizeof(key), 81u, sk));
        brep::SetpData bare;
        memset(&bare, 0, sizeof(bare));
        bare.hasInit = 1u;
        bare.init[0x12] = 0x00u;
        bare.init[0x13] = 0x2Du;
        bare.ports = 0x03u;
        bare.hasSetupKey = 1u;
        bare.setupKeyLen = sizeof(key);
        memcpy(bare.setupKey, key, sizeof(key));
        brep::fillMissingSetupFromKey(sk, bare);
        CHECK_EQ(0x2Du, bare.stageKind);
        CHECK_EQ(1u, bare.players[0].present);
        CHECK_EQ(0x00u, bare.players[0].charKind);
        CHECK_EQ(2u, bare.players[0].costume);
        CHECK_EQ(2u, bare.players[0].hasPortValues);
        CHECK_EQ(1u, bare.players[1].present);
        CHECK_EQ(0x07u, bare.players[1].charKind);
        CHECK_EQ(0u, bare.players[2].present);
        u8 defLay[brep::kPadLayoutBytes];
        memset(defLay, 0x05u, sizeof(defLay));
        u8 outLay[brep::kPadLayoutBytes];
        brep::sanitizeGcLayoutOnly(bare.players[0].portValues + 0x0Cu, defLay, outLay);
        CHECK_EQ(0x03u, outLay[0]);
        CHECK_EQ(0x80u, outLay[0x0B]);
        CHECK_EQ(0x05u, outLay[0x1F]); // Wii tail untouched
        CHECK_EQ(0x05u, outLay[0x2C]);
    }

    TaskWalkAccum accum;
    memset(&accum, 0, sizeof(accum));
    CHECK(brep::walkSetpTasks(setpJson, static_cast<u32>(n), onTestTask, onTestListEnd, &accum));
    CHECK_EQ(2u, accum.listsSeen);
    CHECK_EQ(3u, accum.namesSeen);
    CHECK(strcmp(accum.firstTask, "ftManager") == 0);
    CHECK(strcmp(accum.secondListTask, "muWifiIterface") == 0);

    // Deeply nested adversarial JSON fails cleanly without recursion.
    char deep[128];
    for (int i = 0; i < 60; i++) deep[i] = '[';
    for (int i = 60; i < 120; i++) deep[i] = ']';
    deep[120] = '\0';
    CHECK(!brep::parseInfoJson(deep, 120u, meta));
    char deepObj[160];
    strcpy(deepObj, "{\"x\":");
    strcat(deepObj, deep);
    strcat(deepObj, "}");
    CHECK(!brep::parseInfoJson(deepObj, static_cast<u32>(strlen(deepObj)), meta));

    // SD .brep bridge handoff arm / verify / clear.
    u8* block = host::fakes::block();
    replay::bridgeInit(block);
    CHECK(!replay::bridgeSdBrepArmed(block));
    replay::bridgeArmSdBrep(*replay::bridgeIn(block), 0x91000000u, 3600u, 0x03u);
    CHECK(replay::bridgeOfflinePlaybackArmed(block));
    CHECK(replay::bridgeSdBrepArmed(block));
    replay::bridgeClearSdBrep(block);
    CHECK(!replay::bridgeSdBrepArmed(block));
    CHECK(!replay::bridgeOfflinePlaybackArmed(block));

    // Session-scoped Vault Takeover preference persists in block before Training init.
    CHECK_EQ(0u, replay::bridgeVaultTakeoverPref(block));
    replay::bridgeSetVaultTakeoverPref(block, false);
    CHECK_EQ(1u, replay::bridgeVaultTakeoverPref(block));
    CHECK_EQ(1u, block[block::kReplayBridge + 0x36]);
    replay::bridgeSetVaultTakeoverPref(block, true);
    CHECK_EQ(2u, replay::bridgeVaultTakeoverPref(block));

    // Native Brawl-style mid-replay desync dialog state machine.
    game::ReplayTakeoverCore core;
    game::replayCoreReset(core, true, game::kReplaySrcSdBrep);
    CHECK_EQ(0u, core.modal.desyncOpen);
    game::replayDesyncTrigger(core, 412u);
    CHECK_EQ(1u, core.modal.desyncOpen);
    CHECK_EQ(0u, core.modal.desyncCursor);
    CHECK_EQ(412u, core.modal.desyncFrame);
    // Toggle cursor -> Exit to Vault (1), then confirm -> kReplayDesyncCmdExit.
    CHECK_EQ(static_cast<int>(game::kReplayDesyncCmdNone),
             static_cast<int>(game::replayDesyncStep(core, false, true, false, false, false, false)));
    CHECK_EQ(1u, core.modal.desyncCursor);
    CHECK_EQ(static_cast<int>(game::kReplayDesyncCmdExit),
             static_cast<int>(game::replayDesyncStep(core, false, false, false, false, true, false)));
    CHECK_EQ(0u, core.modal.desyncOpen);
    CHECK_EQ(0u, core.modal.desyncIgnored);

    // Re-trigger and pick Continue Watching -> sets desyncIgnored and never re-pops.
    game::replayDesyncTrigger(core, 500u);
    CHECK_EQ(1u, core.modal.desyncOpen);
    CHECK_EQ(static_cast<int>(game::kReplayDesyncCmdContinue),
             static_cast<int>(game::replayDesyncStep(core, false, false, false, false, true, false)));
    CHECK_EQ(0u, core.modal.desyncOpen);
    CHECK_EQ(1u, core.modal.desyncIgnored);
    game::replayDesyncTrigger(core, 600u);
    CHECK_EQ(0u, core.modal.desyncOpen);
}

TEST(brep_and_bin, frms_3p_4p_120f_buffers_and_adversarial_fuzz)
{
    // Verify full 120-frame 3P (23,528 B) and 4P (31,208 B) FRMS chunks fit within the 32 KiB
    // runtime raw buffer and decode cleanly across delta-XOR frames.
    static const u8 kPortMasks[2] = {0x07u, 0x0Fu};
    static const u32 kPortCounts[2] = {3u, 4u};
    static u8 s_raw[32768];
    static u8 s_pads[120 * 4 * 64];
    static u32 s_crcs[120];
    for (int m = 0; m < 2; m++)
    {
        const u32 nFrames = 120u;
        const u32 nPorts = kPortCounts[m];
        const u32 rawSize = 8u + nFrames * (nPorts * 64u + 4u);
        CHECK(rawSize <= 32768u);
        memset(s_raw, 0, rawSize);
        writeLe32(s_raw + 0u, 240u);
        writeLe16(s_raw + 4u, static_cast<u16>(nFrames));
        s_raw[6] = kPortMasks[m];
        for (u32 pi = 0u; pi < nPorts; pi++)
        {
            u8* pBase = s_raw + 8u + pi * nFrames * 64u;
            pBase[0x02] = static_cast<u8>(1u << pi); // frame 0 button bit
            pBase[64u + 0x02] = 0x08u;               // frame 1 XOR delta
        }
        u32 crcOff = 8u + nPorts * nFrames * 64u;
        writeLe32(s_raw + crcOff + (nFrames - 1u) * 4u, 0xCAFEBABEu);
        brep::FrmsHeader hdr;
        CHECK(brep::decodeFrmsChunk(s_raw, rawSize, hdr, s_pads, nFrames, s_crcs));
        CHECK_EQ(240u, hdr.firstFrame);
        CHECK_EQ(nFrames, static_cast<u32>(hdr.count));
        CHECK_EQ(0xCAFEBABEu, s_crcs[nFrames - 1u]);
        // Frame 1 port 2 should have (1<<2) ^ 0x08 = 0x0C.
        CHECK_EQ(0x0Cu, s_pads[(1u * 4u + 2u) * 64u + 0x02u]);
        if (nPorts == 3u)
        {
            CHECK_EQ(0xFFu, s_pads[3u * 64u + 0x38u]);
        }
    }

    // Adversarial fuzz over .bin outer header, LZ11, metadata, and .brep inflate/JSON/FRMS/SetupKey.
    u32 rng = 0xB5E9A11Fu;
    brep::InflateWork work;
    u8 inBuf[384];
    u8 outBuf[512];
    u8 frmsOut[16 * 4 * 64];
    u32 frmsCrc[16];
    for (int iter = 0; iter < 256; iter++)
    {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        u32 len = rng % sizeof(inBuf);
        for (u32 i = 0u; i < len; i++)
        {
            rng = rng * 1664525u + 1013904223u;
            inBuf[i] = static_cast<u8>(rng >> 24);
        }
        // Bias some iterations toward valid magic prefixes so deep parser paths get hammered.
        if ((iter & 3) == 0 && len >= 40u)
        {
            inBuf[0x15] = 2u;
            inBuf[0x16] = static_cast<u8>(iter & 3);
            inBuf[0x17] = 0xDBu;
            inBuf[0x20] = 0x11u;
        }
        else if ((iter & 3) == 1 && len >= 6u)
        {
            inBuf[0] = 0x78u;
            inBuf[1] = 0x9Cu;
        }
        else if ((iter & 3) == 2 && len >= 2u)
        {
            inBuf[0] = '{';
            inBuf[len - 1u] = '}';
        }

        replay::BinHeaderInfo bhdr;
        if (replay::binParseOuterHeader(inBuf, len, bhdr))
        {
            CHECK(bhdr.compLen > 0u && bhdr.compLen < replay::kBinMaxCompLen);
            CHECK(bhdr.decompLen >= replay::kBinMinDecompLen && bhdr.decompLen <= replay::kBinMaxDecompLen);
            (void)replay::binVerifyOuterCrc(inBuf, len, bhdr);
        }
        u32 decLen = 0u;
        if (replay::binLz11Decompress(inBuf, len, outBuf, sizeof(outBuf), decLen))
        {
            CHECK(decLen > 0u && decLen <= sizeof(outBuf));
            replay::BinMeta bmeta;
            (void)replay::binParseDecompressedMeta(outBuf, decLen, bmeta);
        }
        u32 infLen = 0u;
        if (brep::zlibInflate(inBuf, len, outBuf, sizeof(outBuf), &work, infLen))
        {
            CHECK(infLen <= sizeof(outBuf));
        }
        brep::InfoMeta imeta;
        (void)brep::parseInfoJson(reinterpret_cast<const char*>(inBuf), len, imeta);
        brep::SetpData sdata;
        (void)brep::parseSetpJson(reinterpret_cast<const char*>(inBuf), len, sdata);
        TaskWalkAccum acc;
        memset(&acc, 0, sizeof(acc));
        (void)brep::walkSetpTasks(reinterpret_cast<const char*>(inBuf), len, onTestTask, onTestListEnd, &acc);
        brep::FrmsHeader fhdr;
        if (brep::decodeFrmsChunk(inBuf, len, fhdr, frmsOut, 16u, frmsCrc))
        {
            CHECK(fhdr.count <= 16u);
        }
        brep::SetupKeyInfo ski;
        (void)brep::parseSetupKey(inBuf, len, 81u, ski);
        brep::CodeMenuLine lines[8];
        const u32 slotAddrs[4] = {0u, 0u, 0u, 0u};
        CHECK(brep::scanCodeMenuLines(inBuf, 0x804E0000u, len, slotAddrs, lines, 8u) <= 8u);
    }
}

TEST(brep_and_bin, fill_missing_setup_from_key_alts_pad_index_and_wii_hash)
{
    brep::SetupKeyInfo sk;
    memset(&sk, 0, sizeof(sk));
    sk.isTeams = 0u;

    brep::SetpData setp;
    memset(&setp, 0, sizeof(setp));
    setp.hasInit = 1u;
    setp.init[0x12] = 0x00u;
    setp.init[0x13] = 0x01u; // Battlefield
    setp.ports = 0x0Fu;      // P1..P4 active
    const u32 cfgBase = 0x20u + 4u * 4u;
    setp.setupKeyLen = cfgBase + 52u;

    // P1: AltZ (62 -> altFlags 0x40), mapped to physical GC pad 2
    setp.setupKey[0x20u + 0u] = 0x07u; // Fox
    setp.setupKey[0x20u + 1u] = 0x00u; // Human
    setp.setupKey[0x20u + 3u] = 62u;   // AltZ
    // P2: AltR (61 -> altFlags 0x80), mapped to Wii Remote pad 5 (12B XXH3 hash, NOT GC layout)
    setp.setupKey[0x20u + 4u] = 0x13u; // Falco
    setp.setupKey[0x20u + 5u] = 0x00u;
    setp.setupKey[0x20u + 7u] = 61u;   // AltR
    // P3: regular costume 35 (>= 32 preserved verbatim), mapped to physical GC pad 0
    setp.setupKey[0x20u + 8u] = 0x00u; // Mario
    setp.setupKey[0x20u + 9u] = 0x00u;
    setp.setupKey[0x20u + 11u] = 35u;
    // P4: invalid padByte 0xFF -> no portValues applied
    setp.setupKey[0x20u + 12u] = 0x11u; // Marth
    setp.setupKey[0x20u + 13u] = 0x00u;
    setp.setupKey[0x20u + 15u] = 2u;

    // Physical GC pad 0 layout starts with 0x05; pad 1 (Wii hash) filled with 0xAB; pad 2 starts with 0x09.
    memset(setp.setupKey + cfgBase + 0u, 0x05u, 12u);
    memset(setp.setupKey + cfgBase + 12u, 0xABu, 12u);
    memset(setp.setupKey + cfgBase + 24u, 0x09u, 12u);
    setp.setupKey[cfgBase + 48u + 0u] = 2u;    // P1 -> GC pad 2
    setp.setupKey[cfgBase + 48u + 1u] = 5u;    // P2 -> Wii pad 5
    setp.setupKey[cfgBase + 48u + 2u] = 0u;    // P3 -> GC pad 0
    setp.setupKey[cfgBase + 48u + 3u] = 0xFFu; // P4 -> invalid

    brep::fillMissingSetupFromKey(sk, setp);
    CHECK_EQ(1u, static_cast<u32>(setp.stageKind));

    // P1: AltZ + GC pad 2 layout (0x09), NOT pad 0 (0x05)
    CHECK_EQ(1u, static_cast<u32>(setp.players[0].present));
    CHECK_EQ(0u, static_cast<u32>(setp.players[0].costume));
    CHECK_EQ(0x40u, static_cast<u32>(setp.players[0].altFlags));
    CHECK_EQ(2u, static_cast<u32>(setp.players[0].hasPortValues));
    CHECK_EQ(0x09u, static_cast<u32>(setp.players[0].portValues[0x0Cu]));
    CHECK_EQ(0u, static_cast<u32>(setp.players[0].portValues[0x3Bu]));

    // P2: AltR + Wii flag set, hasPortValues == 3 so XXH3 hash never enters sanitizeGcLayoutOnly
    CHECK_EQ(1u, static_cast<u32>(setp.players[1].present));
    CHECK_EQ(0u, static_cast<u32>(setp.players[1].costume));
    CHECK_EQ(0x80u, static_cast<u32>(setp.players[1].altFlags));
    CHECK_EQ(3u, static_cast<u32>(setp.players[1].hasPortValues));
    CHECK_EQ(1u, static_cast<u32>(setp.players[1].portValues[0x3Bu]));
    CHECK_EQ(0u, static_cast<u32>(setp.players[1].portValues[0x0Cu]));

    // P3: costume 35 preserved + GC pad 0 layout (0x05)
    CHECK_EQ(35u, static_cast<u32>(setp.players[2].costume));
    CHECK_EQ(0u, static_cast<u32>(setp.players[2].altFlags));
    CHECK_EQ(2u, static_cast<u32>(setp.players[2].hasPortValues));
    CHECK_EQ(0x05u, static_cast<u32>(setp.players[2].portValues[0x0Cu]));

    // P4: invalid padByte leaves hasPortValues == 0
    CHECK_EQ(2u, static_cast<u32>(setp.players[3].costume));
    CHECK_EQ(0u, static_cast<u32>(setp.players[3].hasPortValues));

    // Truncated setupKeyLen < cfgBase returns safely without OOB reads.
    brep::SetpData trunc;
    memset(&trunc, 0, sizeof(trunc));
    trunc.ports = 0x03u;
    trunc.setupKeyLen = 0x20u;
    brep::fillMissingSetupFromKey(sk, trunc);
    CHECK_EQ(0u, static_cast<u32>(trunc.players[0].present));
}

TEST(brep_and_bin, pad_to_record_input_honors_custom_gc_layout)
{
    // Custom layout: L=Jump(0x02), R=Shield(0x03), Z=Jump(0x02), X=Grab(0x04), C-Stick=Tilt(0x0C).
    u8 layout[12] = {0x02u, 0x03u, 0x02u, 0x0Au, 0x0Bu, 0x0Cu, 0x00u, 0x01u, 0x0Cu, 0x02u, 0x04u, 0x80u};
    u8 pad[brep::kPadBytes];
    memset(pad, 0, sizeof(pad));
    // Press L (0x0040) + X (0x0400) with analog L=150 and C-Stick right (cx=+60).
    pad[2] = 0x04u;
    pad[3] = 0x40u;
    pad[0x32] = 60u;
    pad[0x34] = 150u;
    bool prevC = false;
    float prevL = 0.0f, prevR = 0.0f;
    brep::BrepRecordInput bi;
    brep::brepPadToRecordInput(pad, prevC, prevL, prevR, bi, layout);
    // L -> Jump (0x0004), X -> Grab (0x0009), C-Stick Tilt -> Attack (0x0001), no C-Smash 0x0100.
    CHECK((bi.buttons & 0x0004u) != 0u);
    CHECK((bi.buttons & 0x0009u) == 0x0009u);
    CHECK((bi.buttons & 0x0100u) == 0u);
    // L was remapped away from Shield -> analog L shield float must stay 0.0f.
    CHECK(bi.l == 0.0f);
    CHECK(bi.cx > 0.7f);
}

namespace {
    static void buildMinimalSetpPrefix(char* dst, u32 simVal, const char* extraJson, u32 startFrame)
    {
        char initHex[65];
        memset(initHex, '0', 64);
        initHex[64] = '\0';
        char skHex[65];
        memset(skHex, '0', 64);
        skHex[64] = '\0';
        // Put extraJson (such as "cd") BEFORE "start_frame" to match picojson alphabetical key order.
        dst[0] = '\0';
        char head[128];
        sprintf(head, "{\"v\":1,\"sim\":%u,\"ports\":3,\"init\":\"", simVal);
        strcat(dst, head);
        strcat(dst, initHex);
        strcat(dst, "\",\"setup_key\":\"");
        strcat(dst, skHex);
        strcat(dst, "\"");
        if (extraJson != NULL && extraJson[0] != '\0')
        {
            strcat(dst, ",");
            strcat(dst, extraJson);
        }
        char tail[48];
        sprintf(tail, ",\"start_frame\":%u}", startFrame);
        strcat(dst, tail);
    }
}

TEST(brep_and_bin, sim_version_5_gate_and_cd_parsing)
{
    // Version gate: accept 1..5, reject 0 and >= 6.
    CHECK(!brep::simVersionSupported(0u));
    CHECK(brep::simVersionSupported(1u));
    CHECK(brep::simVersionSupported(2u));
    CHECK(brep::simVersionSupported(3u));
    CHECK(brep::simVersionSupported(4u));
    CHECK(brep::simVersionSupported(5u));
    CHECK(!brep::simVersionSupported(6u));
    CHECK(!brep::simVersionSupported(0xFFFFFFFFu));

    static brep::SetpData s;
    char buf[2048];

    // 1. Valid SIM_VERSION 5 SETP with "cd" BEFORE "start_frame" and "a" BEFORE "from"
    //    (exact picojson alphabetical key order), non-default start_frame=240, and reserved bits masked.
    buildMinimalSetpPrefix(
        buf, 5u,
        "\"holds\":[64,4096,0,0],"
        "\"cd\":{\"a\":[[0,20,2,5,0,205],[0,10,4351,3,0,217],[0,230],[0,230]],\"from\":10,\"x\":[1,2]}",
        240u);
    CHECK(brep::parseSetpJson(buf, static_cast<u32>(strlen(buf)), s));
    CHECK_EQ(5u, s.sim);
    CHECK_EQ(240u, s.startFrame);
    CHECK_EQ(1u, static_cast<u32>(s.hasCd));
    CHECK_EQ(10u, static_cast<u32>(s.cdFrom));
    CHECK_EQ(230u, static_cast<u32>(s.cdCount));
    // P1: frames 0..19 = 0, 20..24 = 0x0002 (D-Right), 25..229 = 0.
    CHECK_EQ(0u, static_cast<u32>(s.cdButtons[19][0]));
    CHECK_EQ(2u, static_cast<u32>(s.cdButtons[20][0]));
    CHECK_EQ(2u, static_cast<u32>(s.cdButtons[24][0]));
    CHECK_EQ(0u, static_cast<u32>(s.cdButtons[25][0]));
    // P2: 4351 (0x10FF) masked by kHoldButtonsMask (0x0F7F) -> 0x007F (START + 0x0080 stripped).
    CHECK_EQ(0u, static_cast<u32>(s.cdButtons[9][1]));
    CHECK_EQ(0x007Fu, static_cast<u32>(s.cdButtons[10][1]));
    CHECK_EQ(0x007Fu, static_cast<u32>(s.cdButtons[12][1]));
    CHECK_EQ(0u, static_cast<u32>(s.cdButtons[13][1]));
    CHECK_EQ(0u, static_cast<u32>(s.cdButtons[229][2]));
    CHECK_EQ(0u, static_cast<u32>(s.cdButtons[229][3]));

    // 2. SIM_VERSION 4 with all-zero "cd" (recorded when nobody pressed buttons during countdown)
    //    and empty runs [[],[],[],[]] with integer-float "from": 6.0.
    buildMinimalSetpPrefix(
        buf, 4u, "\"cd\":{\"from\":6.0,\"a\":[[0,114],[0,114],[0,114],[0,114]]}", 120u);
    CHECK(brep::parseSetpJson(buf, static_cast<u32>(strlen(buf)), s));
    CHECK_EQ(4u, s.sim);
    CHECK(brep::simVersionSupported(s.sim));
    CHECK_EQ(1u, static_cast<u32>(s.hasCd));
    CHECK_EQ(6u, static_cast<u32>(s.cdFrom));
    CHECK_EQ(114u, static_cast<u32>(s.cdCount));

    buildMinimalSetpPrefix(buf, 5u, "\"cd\":{\"from\":6,\"a\":[[],[],[],[]]}", 120u);
    CHECK(brep::parseSetpJson(buf, static_cast<u32>(strlen(buf)), s));
    CHECK_EQ(1u, static_cast<u32>(s.hasCd));
    CHECK_EQ(6u, static_cast<u32>(s.cdFrom));
    CHECK_EQ(0u, static_cast<u32>(s.cdCount));

    // 3. SIM_VERSION 5 with absent "cd" parses cleanly (falls back to holds only).
    buildMinimalSetpPrefix(buf, 5u, "", 120u);
    CHECK(brep::parseSetpJson(buf, static_cast<u32>(strlen(buf)), s));
    CHECK_EQ(0u, static_cast<u32>(s.hasCd));
    CHECK_EQ(0u, static_cast<u32>(s.cdFrom));
    CHECK_EQ(0u, static_cast<u32>(s.cdCount));

    // 4. SIM_VERSION 6 parses sim=6 and is cleanly rejected by simVersionSupported().
    buildMinimalSetpPrefix(buf, 6u, "\"cd\":{\"from\":6,\"a\":[[0,10],[0,10],[0,10],[0,10]]}", 120u);
    CHECK(brep::parseSetpJson(buf, static_cast<u32>(strlen(buf)), s));
    CHECK_EQ(6u, s.sim);
    CHECK(!brep::simVersionSupported(s.sim));
}

TEST(brep_and_bin, sim_version_5_cd_hostile_and_truncated_json)
{
    static brep::SetpData s;
    char buf[2048];

    // Every malformed / hostile "cd" payload MUST be rejected cleanly.
    static const struct BadCase {
        const char* cdJson;
        u32 startFrame;
    } kBad[] = {
        {"\"cd\":null", 120u},
        {"\"cd\":123", 120u},
        {"\"cd\":[]", 120u},
        {"\"cd\":{}", 120u},
        {"\"cd\":{\"from\":6}", 120u},                                                 // missing "a"
        {"\"cd\":{\"a\":[[],[],[],[]]}", 120u},                                       // missing "from"
        {"\"cd\":{\"from\":0,\"a\":[[],[],[],[]]}", 120u},                            // from == 0
        {"\"cd\":{\"from\":120,\"a\":[[],[],[],[]]}", 120u},                          // from >= start_frame
        {"\"cd\":{\"from\":-1,\"a\":[[],[],[],[]]}", 120u},                           // negative from
        {"\"cd\":{\"from\":65536,\"a\":[[],[],[],[]]}", 120u},                        // from > 0xFFFF
        {"\"cd\":{\"from\":6.5,\"a\":[[],[],[],[]]}", 120u},                          // fractional from
        {"\"cd\":{\"from\":1e2,\"a\":[[],[],[],[]]}", 120u},                          // exponent from
        {"\"cd\":{\"from\":4294967296,\"a\":[[],[],[],[]]}", 120u},                   // u32 overflow
        {"\"cd\":{\"from\":6,\"a\":[[0,115],[0,115],[0,115],[0,115]]}", 120u},        // count > start_frame - from
        {"\"cd\":{\"from\":1,\"a\":[[0,601],[0,601],[0,601],[0,601]]}", 600u},        // count > kMaxCdFrames
        {"\"cd\":{\"from\":1,\"a\":[[0,400,1,201],[0,601],[0,601],[0,601]]}", 600u},  // multi-run overflow > 600
        {"\"cd\":{\"from\":1,\"a\":[[0,10],[0,10],[0,10],[0,10]]}", 601u},            // start_frame > 600
        {"\"cd\":{\"from\":6,\"a\":[[1,0],[1,0],[1,0],[1,0]]}", 120u},                // zero run count
        {"\"cd\":{\"from\":6,\"a\":[[1],[0],[0],[0]]}", 120u},                        // odd-length run array
        {"\"cd\":{\"from\":6,\"a\":[[1,2,3],[0,2],[0,2],[0,2]]}", 120u},              // trailing unpaired value
        {"\"cd\":{\"from\":6,\"a\":[[0,10],[0,9],[0,10],[0,10]]}", 120u},             // mismatched port counts
        {"\"cd\":{\"from\":6,\"a\":[[0,10],[0,10],[0,10]]}", 120u},                   // only 3 ports
        {"\"cd\":{\"from\":6,\"a\":[[0,10],[0,10],[0,10],[0,10],[0,10]]}", 120u},     // 5 ports
        {"\"cd\":{\"from\":6,\"a\":[]}", 120u},                                       // 0 ports
        {"\"cd\":{\"from\":6,\"a\":[[65536,1],[0,1],[0,1],[0,1]]}", 120u},            // button val > 0xFFFF
        {"\"cd\":{\"from\":6,\"a\":[[-1,1],[0,1],[0,1],[0,1]]}", 120u},               // negative button val
        {"\"cd\":{\"from\":6,\"from\":6,\"a\":[[],[],[],[]]}", 120u},                 // duplicate "from"
        {"\"cd\":{\"from\":6,\"a\":[[],[],[],[]],\"a\":[[],[],[],[]]}", 120u},        // duplicate "a"
        {"\"cd\":{\"from\":6,\"a\":[[],[],[],[]]},\"cd\":{\"from\":6,\"a\":[[],[],[],[]]}", 120u}, // duplicate "cd"
        {"\"cd\":{\"from\":6,\"a\":[[0,10,],[0,10],[0,10],[0,10]]}", 120u},           // trailing comma
    };
    for (u32 i = 0u; i < sizeof(kBad) / sizeof(kBad[0]); i++)
    {
        buildMinimalSetpPrefix(buf, 5u, kBad[i].cdJson, kBad[i].startFrame);
        CHECK(!brep::parseSetpJson(buf, static_cast<u32>(strlen(buf)), s));
    }

    // Truncating a valid SIM_VERSION 5 SETP JSON at EVERY prefix length < full length must fail cleanly.
    buildMinimalSetpPrefix(
        buf, 5u, "\"cd\":{\"from\":6,\"a\":[[0,10,2,5],[0,15],[0,15],[0,15]]}", 120u);
    u32 fullLen = static_cast<u32>(strlen(buf));
    CHECK(brep::parseSetpJson(buf, fullLen, s));
    for (u32 trunc = 0u; trunc < fullLen; trunc++)
    {
        CHECK(!brep::parseSetpJson(buf, trunc, s));
    }
}

TEST(brep_and_bin, sim_version_5_countdown_playback_transitions)
{
    // P1: GC holding L (0x0040); P2: Wii Classic (type 1 = 0x1000) holding nothing;
    // P3/P4: inactive (0xFF NO_CONTROLLER).
    u16 holds[4] = {0x0040u, 0x1000u, 0u, 0u};
    u8 basePads[4][brep::kPadBytes];
    brep::buildCountdownSlots(0x03u, holds, basePads);

    static u16 cdBtns[4][4];
    memset(cdBtns, 0, sizeof(cdBtns));
    // cdFrom = 6, cdCount = 4 (covers game frames 6, 7, 8, 9):
    // Frame 6 (idx 0): P1 presses D-Right (0x0002), P2 presses A (0x0100) + START (0x1000 stripped),
    //                  inactive P3 has stray bits 0x000F (must be ignored!).
    cdBtns[0][0] = 0x0002u;
    cdBtns[0][1] = 0x1100u;
    cdBtns[0][2] = 0x000Fu;
    // Frame 7 (idx 1): P1 presses B (0x0200), P2 neutral.
    cdBtns[1][0] = 0x0200u;
    // Frame 8 (idx 2): neutral.
    // Frame 9 (idx 3): P2 presses D-Left (0x0001).
    cdBtns[3][1] = 0x0001u;

    u8 framePads[4][brep::kPadBytes];

    // Barrier frame (0) & pre-cdFrom frame (5): barrier holds ONLY.
    for (u32 fi = 0u; fi <= 5u; fi += 5u)
    {
        memcpy(framePads, basePads, sizeof(framePads));
        brep::applyCountdownLive(0x03u, 6u, 4u, cdBtns, fi, framePads);
        CHECK_EQ(0x00u, framePads[0][0x02]);
        CHECK_EQ(0x40u, framePads[0][0x03]);
        CHECK_EQ(0x00u, framePads[1][0x02]);
        CHECK_EQ(0x00u, framePads[1][0x03]);
        CHECK_EQ(0x01u, framePads[1][0x3F]); // Wii type preserved
        CHECK_EQ(0xFFu, framePads[2][0x38]);
    }

    // Frame 6 (first live cd frame): P1 gets L | D-Right (0x0042) in BOTH +0x02 and +0x06;
    // P2 gets A (0x0100, START stripped) with Wii type 1 preserved; inactive P3 stays 0xFF/0.
    memcpy(framePads, basePads, sizeof(framePads));
    brep::applyCountdownLive(0x03u, 6u, 4u, cdBtns, 6u, framePads);
    CHECK_EQ(0x00u, framePads[0][0x02]);
    CHECK_EQ(0x42u, framePads[0][0x03]);
    CHECK_EQ(0x00u, framePads[0][0x06]);
    CHECK_EQ(0x42u, framePads[0][0x07]);
    CHECK_EQ(0x01u, framePads[1][0x02]);
    CHECK_EQ(0x00u, framePads[1][0x03]);
    CHECK_EQ(0x01u, framePads[1][0x06]);
    CHECK_EQ(0x00u, framePads[1][0x07]);
    CHECK_EQ(0x01u, framePads[1][0x3F]);
    CHECK_EQ(0xFFu, framePads[2][0x38]);
    CHECK_EQ(0x00u, framePads[2][0x03]);

    // Frame 7: P1 gets L | B (0x0240); P2 returns to neutral holds.
    memcpy(framePads, basePads, sizeof(framePads));
    brep::applyCountdownLive(0x03u, 6u, 4u, cdBtns, 7u, framePads);
    CHECK_EQ(0x02u, framePads[0][0x02]);
    CHECK_EQ(0x40u, framePads[0][0x03]);
    CHECK_EQ(0x00u, framePads[1][0x02]);

    // Frame 9 (last live cd frame): P2 gets D-Left (0x0001).
    memcpy(framePads, basePads, sizeof(framePads));
    brep::applyCountdownLive(0x03u, 6u, 4u, cdBtns, 9u, framePads);
    CHECK_EQ(0x00u, framePads[1][0x02]);
    CHECK_EQ(0x01u, framePads[1][0x03]);

    // Frame 10 (past cdFrom + cdCount - 1): reverts cleanly to barrier holds only.
    memcpy(framePads, basePads, sizeof(framePads));
    brep::applyCountdownLive(0x03u, 6u, 4u, cdBtns, 10u, framePads);
    CHECK_EQ(0x00u, framePads[0][0x02]);
    CHECK_EQ(0x40u, framePads[0][0x03]);
    CHECK_EQ(0x00u, framePads[1][0x02]);
    CHECK_EQ(0x00u, framePads[1][0x03]);

    // Absent cd (cdFrom == 0) is a clean no-op even on matching frame numbers.
    memcpy(framePads, basePads, sizeof(framePads));
    brep::applyCountdownLive(0x03u, 0u, 4u, cdBtns, 6u, framePads);
    CHECK_EQ(0x40u, framePads[0][0x03]);
    CHECK_EQ(0x00u, framePads[1][0x02]);
}

TEST(brep_and_bin, info_local_timestamps_and_overhead_name_tags)
{
    // Negative utcOffsetMin (UTC-5 = -300) rolls 2026-04-17T03:30Z back to 2026-04-16 22:30.
    const char* infoJson =
        "{\"stageId\":2,\"startTime\":\"2026-04-17T03:30:12Z\",\"utcOffsetMin\":-300,"
        "\"players\":[{\"port\":1,\"characterId\":7,\"displayName\":\"a\\\\b`c\"}]}";
    brep::InfoMeta meta;
    CHECK(brep::parseInfoJson(infoJson, static_cast<u32>(strlen(infoJson)), meta));
    CHECK_EQ(1u, meta.hasStart);
    CHECK_EQ(-300, meta.utcOffsetMin);
    s32 local = static_cast<s32>(meta.startUtcMin) + meta.utcOffsetMin;
    CHECK(local > 0);
    s32 y = 0;
    u32 m = 0u, d = 0u;
    brep::civilFromDays(static_cast<s32>(static_cast<u32>(local) / 1440u) + brep::kDays1970To2000, y, m, d);
    CHECK_EQ(2026, y);
    CHECK_EQ(4u, m);
    CHECK_EQ(16u, d);
    CHECK_EQ(22u, (static_cast<u32>(local) % 1440u) / 60u);
    CHECK_EQ(30u, (static_cast<u32>(local) % 1440u) % 60u);

    // Out-of-range utcOffsetMin clamps cleanly to 0 rather than failing INFO parse.
    const char* badOff = "{\"stageId\":2,\"startTime\":\"2026-04-17T03:30:00Z\",\"utcOffsetMin\":-9999,"
                         "\"players\":[{\"port\":1,\"characterId\":7}]}";
    CHECK(brep::parseInfoJson(badOff, static_cast<u32>(strlen(badOff)), meta));
    CHECK_EQ(1u, meta.hasStart);
    CHECK_EQ(0, meta.utcOffsetMin);

    // Played UTF-16BE tag in portValues takes precedence over INFO displayName and maps font_hira gaps.
    u8 pv[brep::kPortValuesBytes];
    memset(pv, 0, sizeof(pv));
    pv[0] = 1u;
    // Tag: "[A\x5C`]" -> fullwidth '(' (0xFF08), 'A', '/', '\'', fullwidth ')' (0xFF09)
    pv[0x03] = '[';
    pv[0x05] = 'A';
    pv[0x07] = '\\';
    pv[0x09] = '`';
    pv[0x0B] = ']';
    u8 tagOut[brep::kNameTagBytes];
    brep::writeNameTag(tagOut, pv, 1u, "FALLBACK");
    CHECK_EQ(0xFF08u, brep::readBe16(tagOut + 0));
    CHECK_EQ(static_cast<u16>('A'), brep::readBe16(tagOut + 2));
    CHECK_EQ(static_cast<u16>('/'), brep::readBe16(tagOut + 4));
    CHECK_EQ(static_cast<u16>('\''), brep::readBe16(tagOut + 6));
    CHECK_EQ(0xFF09u, brep::readBe16(tagOut + 8));
    CHECK_EQ(0u, brep::readBe16(tagOut + 10));

    // When portValues has no tag bit, fall back to INFO displayName with '%' stripped and '|' -> 'l'.
    pv[0] = 0u;
    brep::writeNameTag(tagOut, pv, 1u, "%|_*#x");
    CHECK_EQ(static_cast<u16>(' '), brep::readBe16(tagOut + 0));
    CHECK_EQ(static_cast<u16>('l'), brep::readBe16(tagOut + 2));
    CHECK_EQ(0xFF3Fu, brep::readBe16(tagOut + 4));
    CHECK_EQ(0x00D7u, brep::readBe16(tagOut + 6));
    CHECK_EQ(0xFF03u, brep::readBe16(tagOut + 8));
    CHECK_EQ(0u, brep::readBe16(tagOut + 10));
}

TEST(brep_and_bin, pad_to_record_input_deadzone_tilt_cstick_tap_jump_and_next_idx)
{
    // 1. Brawl GC stick deadzone (|v| < 15 -> 0).
    CHECK(brep::brepNormStick(0) == 0.0f);
    CHECK(brep::brepNormStick(14) == 0.0f);
    CHECK(brep::brepNormStick(-14) == 0.0f);
    CHECK(brep::brepNormStick(15) > 0.18f);
    CHECK(brep::brepNormStick(-15) < -0.18f);
    CHECK(brep::brepNormStick(80) == 1.0f);
    CHECK(brep::brepNormStick(-100) == -1.0f);

    // Small stick drift and sub-threshold C-stick (< radius 50) must stay neutral.
    u8 pad[brep::kPadBytes];
    memset(pad, 0, sizeof(pad));
    pad[0x30] = static_cast<u8>(static_cast<s8>(12));
    pad[0x31] = static_cast<u8>(static_cast<s8>(-14));
    pad[0x32] = static_cast<u8>(static_cast<s8>(40)); // 40^2 = 1600 < 2500
    pad[0x33] = static_cast<u8>(static_cast<s8>(25)); // 1600 + 625 = 2225 < 2500
    bool prevC = false;
    float prevL = 0.0f, prevR = 0.0f;
    brep::BrepRecordInput bi;
    brep::brepPadToRecordInput(pad, prevC, prevL, prevR, bi);
    CHECK(bi.x == 0.0f && bi.y == 0.0f);
    CHECK(!prevC);
    CHECK_EQ(0x8000u, bi.buttons); // Default GC layout has Tap Jump ON

    // 2. DK crouch + C-Stick Up-Tilt (0x0C) with Tap Jump OFF (layout[11] = 0x00).
    u8 tiltOffLay[12] = {0x03u, 0x03u, 0x04u, 0x0Au, 0x0Bu, 0x0Cu, 0x00u, 0x01u, 0x0Cu, 0x02u, 0x02u, 0x00u};
    memset(pad, 0, sizeof(pad));
    pad[0x31] = static_cast<u8>(static_cast<s8>(-80)); // main stick holding full crouch
    pad[0x33] = static_cast<u8>(static_cast<s8>(80));  // C-stick flicked Up
    prevC = false;
    brep::brepPadToRecordInput(pad, prevC, prevL, prevR, bi, tiltOffLay);
    CHECK(prevC);
    CHECK_EQ(0x0001u, bi.buttons); // Attack only (no 0x0100 C-Smash, no 0x8000 Tap Jump)
    CHECK(bi.x == 0.0f);
    CHECK(bi.y > 0.45f && bi.y < 0.55f); // C-stick Up-Tilt overrides crouch (-1.0 -> +0.502)
    CHECK(bi.cy == 1.0f);

    // Frame 2 holding the same C-stick Up + crouch must NOT re-emit Attack or override crouch.
    brep::brepPadToRecordInput(pad, prevC, prevL, prevR, bi, tiltOffLay);
    CHECK(prevC);
    CHECK_EQ(0u, bi.buttons);
    CHECK(bi.y == -1.0f);

    // Frame 3 releasing C-stick re-arms prevC; Attack C-Stick (0x00) uses 0.35 scale.
    pad[0x33] = 0u;
    brep::brepPadToRecordInput(pad, prevC, prevL, prevR, bi, tiltOffLay);
    CHECK(!prevC);
    tiltOffLay[8] = 0x00u;
    pad[0x33] = static_cast<u8>(static_cast<s8>(80));
    brep::brepPadToRecordInput(pad, prevC, prevL, prevR, bi, tiltOffLay);
    CHECK_EQ(0x0001u, bi.buttons);
    CHECK(bi.y > 0.30f && bi.y < 0.40f);

    // 3. Default Smash C-Stick (0x05) while crouching overrides direction on edge frame only.
    prevC = false;
    brep::brepPadToRecordInput(pad, prevC, prevL, prevR, bi);
    CHECK_EQ(0x8000u | 0x0121u, bi.buttons);
    CHECK(bi.y == 1.0f);
    brep::brepPadToRecordInput(pad, prevC, prevL, prevR, bi);
    CHECK_EQ(0x8000u | 0x0100u, bi.buttons);
    CHECK(bi.y == -1.0f);

    // 4. Light L press (>= 45) triggers remapped Jump when L is not Shield.
    u8 lightLay[12] = {0x02u, 0x03u, 0x04u, 0x0Au, 0x0Bu, 0x0Cu, 0x00u, 0x01u, 0x05u, 0x02u, 0x02u, 0x00u};
    memset(pad, 0, sizeof(pad));
    pad[0x34] = 44u;
    prevC = false;
    brep::brepPadToRecordInput(pad, prevC, prevL, prevR, bi, lightLay);
    CHECK_EQ(0u, bi.buttons);
    pad[0x34] = 45u;
    brep::brepPadToRecordInput(pad, prevC, prevL, prevR, bi, lightLay);
    CHECK_EQ(0x0004u, bi.buttons);
    CHECK(bi.l == 0.0f);

    // 5. Port/player chunk slot alignment & nextReplayIdx off-by-1 contract.
    const u8 pp[4] = {2u, 0u, 5u, 0xFFu};
    CHECK_EQ(2, brep::resolveBrepChunkSlot(0, pp));
    CHECK_EQ(0, brep::resolveBrepChunkSlot(1, pp));
    CHECK_EQ(1, brep::resolveBrepChunkSlot(2, pp));
    CHECK_EQ(-1, brep::resolveBrepChunkSlot(3, pp));
    CHECK_EQ(-1, brep::resolveBrepChunkSlot(-1, pp));
    CHECK_EQ(-1, brep::resolveBrepChunkSlot(4, pp));

    CHECK_EQ(0u, brep::nextReplayIdx(50u, 100u));
    CHECK_EQ(0u, brep::nextReplayIdx(99u, 100u));
    CHECK_EQ(1u, brep::nextReplayIdx(100u, 100u));
    CHECK_EQ(501u, brep::nextReplayIdx(600u, 100u));
}
