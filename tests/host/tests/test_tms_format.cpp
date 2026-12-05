// Unit & adversarial fuzz tests for persistent streaming .tms savestate format
// (src/main/savestate/tms_format.h).
#include <string.h>

#include "host/test.h"
#include "main/savestate/tms_format.h"

using namespace tm::savestate;

namespace {
    struct TmsRng {
        u32 s;
        u32 next()
        {
            s ^= s << 13;
            s ^= s >> 17;
            s ^= s << 5;
            return s;
        }
    };

    TmsHeader sampleHeader(TmsCompatContext& compat)
    {
        TmsHeader h;
        memset(&h, 0, sizeof(h));
        memset(&compat, 0, sizeof(compat));
        h.flags = kTmsFlagRle | kTmsFlagDataDiff;
        h.layoutHash = compat.layoutHash = 0x11223344u;
        h.archivesHash = compat.archivesHash = 0x55667788u;
        h.sndArcsHash = compat.sndArcsHash = 0x99AABBCCu;
        h.codesetSig = compat.codesetSig = 0xDDEEFF01u;
        for (u32 i = 0u; i < kTmsSetupWords; i++)
        {
            h.setup[i] = compat.setup[i] = 0x10000000u + i * 0x101u;
        }
        h.stageId = 0x0002u;
        h.fighterCount = 2u;
        h.slotEncoding = 1u;
        h.fighterKinds[0] = 0x06u; // Fox
        h.fighterKinds[1] = 0x11u; // Marth
        h.costumes[0] = 1u;
        h.costumes[1] = 3u;
        h.segmentCount = 192u;
        h.rawBytes = 4800000u;
        h.storedBytes = 196608u; // 192 KiB (3 x 64 KiB chunks, 8-byte aligned)
        h.chunkCount = 3u;
        h.maxChunkBytes = 65536u;
        h.frameNumber = 1234u;
        h.payloadCrc = 0xCAFEBABEu;
        compat.maxBankBytes = 12000000u;
        return h;
    }
}

TEST(tms_format, ieee_crc32_standard_vector_and_incremental_parity)
{
    static const char kVec[] = "123456789";
    CHECK_EQ(0xCBF43926u, tmsCrc32(kVec, 9u));

    u32 st = tmsCrc32Init();
    st = tmsCrc32Update(st, kVec, 4u);
    st = tmsCrc32Update(st, kVec + 4u, 5u);
    CHECK_EQ(0xCBF43926u, tmsCrc32Finish(st));
}

TEST(tms_format, header_128b_big_endian_layout_and_crc_validation)
{
    TmsCompatContext compat;
    TmsHeader in = sampleHeader(compat);
    u8 wire[kTmsHeaderBytes];
    CHECK(tmsPackHeader(in, wire));

    // Exact big-endian wire offsets matching tools/tm_cli.py `tms` spec.
    CHECK_EQ('T', wire[0]);
    CHECK_EQ('M', wire[1]);
    CHECK_EQ('S', wire[2]);
    CHECK_EQ('V', wire[3]);
    CHECK_EQ(1u, tmsReadBe16(wire + 0x04u));
    CHECK_EQ(128u, tmsReadBe16(wire + 0x06u));
    CHECK_EQ(in.layoutHash, tmsReadBe32(wire + 0x0Cu));
    CHECK_EQ(in.setup[0], tmsReadBe32(wire + 0x1Cu));
    CHECK_EQ(in.setup[13], tmsReadBe32(wire + 0x50u));
    CHECK_EQ(in.stageId, tmsReadBe16(wire + 0x54u));
    CHECK_EQ(in.storedBytes, tmsReadBe32(wire + 0x68u));
    CHECK_EQ(in.payloadCrc, tmsReadBe32(wire + 0x78u));
    CHECK_EQ(in.headerCrc, tmsReadBe32(wire + 0x7Cu));

    TmsHeader out;
    CHECK_EQ(static_cast<int>(kTmsOk), static_cast<int>(tmsUnpackAndValidateHeader(wire, sizeof(wire), out)));
    CHECK_EQ(in.frameNumber, out.frameNumber);
    CHECK_EQ(in.storedBytes, out.storedBytes);
    CHECK_EQ(in.fighterKinds[1], out.fighterKinds[1]);
    CHECK_EQ(static_cast<int>(kTmsOk), static_cast<int>(tmsCheckCompatibility(out, compat)));

    // Single bit flip anywhere in header bytes 0..127 must fail validation!
    for (u32 b = 0u; b < kTmsHeaderBytes; b++)
    {
        wire[b] ^= 0x01u;
        CHECK(tmsUnpackAndValidateHeader(wire, sizeof(wire), out) != kTmsOk);
        wire[b] ^= 0x01u;
    }
}

TEST(tms_format, compatibility_rejects_every_mismatch_and_filename_guard)
{
    TmsCompatContext compat;
    TmsHeader h = sampleHeader(compat);
    CHECK_EQ(static_cast<int>(kTmsOk), static_cast<int>(tmsCheckCompatibility(h, compat)));

    compat.codesetSig ^= 1u;
    CHECK_EQ(static_cast<int>(kTmsErrMismatchCodeset), static_cast<int>(tmsCheckCompatibility(h, compat)));
    compat.codesetSig ^= 1u;

    compat.layoutHash ^= 1u;
    CHECK_EQ(static_cast<int>(kTmsErrMismatchLayout), static_cast<int>(tmsCheckCompatibility(h, compat)));
    compat.layoutHash ^= 1u;

    compat.archivesHash ^= 1u;
    CHECK_EQ(static_cast<int>(kTmsErrMismatchArchives), static_cast<int>(tmsCheckCompatibility(h, compat)));
    compat.archivesHash ^= 1u;

    compat.sndArcsHash ^= 1u;
    CHECK_EQ(static_cast<int>(kTmsErrMismatchSndArcs), static_cast<int>(tmsCheckCompatibility(h, compat)));
    compat.sndArcsHash ^= 1u;

    compat.setup[7] ^= 1u;
    CHECK_EQ(static_cast<int>(kTmsErrMismatchSetup), static_cast<int>(tmsCheckCompatibility(h, compat)));
    compat.setup[7] ^= 1u;

    compat.maxBankBytes = h.storedBytes - 1u;
    CHECK_EQ(static_cast<int>(kTmsErrTooBig), static_cast<int>(tmsCheckCompatibility(h, compat)));

    // Filename traversal & illegal character rejection.
    CHECK(tmsValidFileName("fox_marth_01.tms"));
    CHECK(tmsValidFileName("slot-A.tms"));
    CHECK(!tmsValidFileName(""));
    CHECK(!tmsValidFileName(".tms"));
    CHECK(!tmsValidFileName("../evil.tms"));
    CHECK(!tmsValidFileName("dir/a.tms"));
    CHECK(!tmsValidFileName("dir\\a.tms"));
    CHECK(!tmsValidFileName("bad..name.tms"));
    CHECK(!tmsValidFileName("wrong.bin"));
}

TEST(tms_format, multi_chunk_stream_roundtrip_and_hostile_header_fuzz)
{
    static u8 chunkA[70000];
    static u8 chunkB[50000];
    static u8 diskBuf[120000];
    static u8 dstA[60000];
    static u8 dstB[60000];

    TmsRng rng = {0x31415927u};
    for (u32 i = 0u; i < sizeof(chunkA); i++) chunkA[i] = static_cast<u8>(rng.next());
    for (u32 i = 0u; i < sizeof(chunkB); i++) chunkB[i] = static_cast<u8>(rng.next());

    TmsSpan srcSpans[2] = {{chunkA, sizeof(chunkA)}, {chunkB, sizeof(chunkB)}};
    const u32 total = sizeof(chunkA) + sizeof(chunkB);
    TmsStreamPlan wp;
    CHECK(tmsStreamInit(wp, srcSpans, 2u, total));
    u32 diskOff = 0u;
    u8* ptr = NULL;
    u32 step = 0u;
    int steps = 0;
    while (tmsStreamNextStep(wp, srcSpans, 2u, kTmsIoChunkBytes, ptr, step))
    {
        CHECK(step <= kTmsIoChunkBytes);
        memcpy(diskBuf + diskOff, ptr, step);
        diskOff += step;
        tmsStreamCommitStep(wp, ptr, step);
        steps++;
    }
    CHECK_EQ(total, diskOff);
    CHECK(steps >= 3);
    u32 savedCrc = tmsStreamFinishCrc(wp);
    CHECK_EQ(tmsCrc32(diskBuf, total), savedCrc);

    // Stream back into differently partitioned destination chunks (0 B extra buffer).
    TmsSpan dstSpans[2] = {{dstA, sizeof(dstA)}, {dstB, sizeof(dstB)}};
    TmsStreamPlan rp;
    CHECK(tmsStreamInit(rp, dstSpans, 2u, total));
    u32 readOff = 0u;
    while (tmsStreamNextStep(rp, dstSpans, 2u, kTmsIoChunkBytes, ptr, step))
    {
        memcpy(ptr, diskBuf + readOff, step);
        readOff += step;
        tmsStreamCommitStep(rp, ptr, step);
    }
    CHECK_EQ(total, readOff);
    CHECK_EQ(savedCrc, tmsStreamFinishCrc(rp));
    CHECK(memcmp(dstA, diskBuf, sizeof(dstA)) == 0);
    CHECK(memcmp(dstB, diskBuf + sizeof(dstA), sizeof(dstB)) == 0);

    // Hostile 1,000-iteration header fuzzer (including valid magic & valid CRC with hostile fields).
    u8 hostile[kTmsHeaderBytes];
    TmsHeader out;
    for (int it = 0; it < 1000; it++)
    {
        for (u32 i = 0u; i < kTmsHeaderBytes; i++) hostile[i] = static_cast<u8>(rng.next());
        if ((it & 1) == 0)
        {
            tmsWriteBe32(hostile + 0x00u, kTmsMagic);
            tmsWriteBe16(hostile + 0x04u, kTmsVersion);
            tmsWriteBe16(hostile + 0x06u, kTmsHeaderBytes);
            tmsWriteBe32(hostile + 0x7Cu, tmsCrc32(hostile, kTmsHeaderBytes - 4u));
        }
        (void)tmsUnpackAndValidateHeader(hostile, (it % 5 == 0) ? (rng.next() % 128u) : kTmsHeaderBytes, out);
    }

    // Stream failure / bounds / single-bit corruption guards.
    TmsStreamPlan badPlan;
    CHECK(!tmsStreamInit(badPlan, NULL, 1u, 64u));
    CHECK(!tmsStreamInit(badPlan, srcSpans, 0u, 64u));
    CHECK(!tmsStreamInit(badPlan, srcSpans, 2u, 0u));
    CHECK(!tmsStreamInit(badPlan, srcSpans, 2u, total + 1u)); // exceeds sum of spans
    TmsSpan zeroSpan[1] = {{NULL, 128u}};
    CHECK(!tmsStreamInit(badPlan, zeroSpan, 1u, 64u));

    // Single-bit flip in streamed payload must invalidate CRC-32.
    u8 flipped[sizeof(dstA) + sizeof(dstB)];
    memcpy(flipped, diskBuf, total);
    flipped[total / 2u] ^= 0x01u;
    TmsStreamPlan corruptPlan;
    CHECK(tmsStreamInit(corruptPlan, dstSpans, 2u, total));
    u32 cOff = 0u;
    while (tmsStreamNextStep(corruptPlan, dstSpans, 2u, kTmsIoChunkBytes, ptr, step))
    {
        memcpy(ptr, flipped + cOff, step);
        cOff += step;
        tmsStreamCommitStep(corruptPlan, ptr, step);
    }
    CHECK(tmsStreamFinishCrc(corruptPlan) != savedCrc);
}
