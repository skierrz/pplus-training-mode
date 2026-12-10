#pragma once

#include <string.h>
#include <types.h>

// Pure C++03 streaming persistent SD savestate (.tms, "TMSV" v1) header codec,
// IEEE CRC-32 verifier, compatibility validator, filename sanitizer, and
// zero-allocation chunked I/O planner. Matches tools/tm_cli.py `tms` bit-for-bit.
namespace tm {
namespace savestate {
    enum {
        kTmsMagic = 0x544D5356u, // "TMSV"
        kTmsVersion = 1u,
        kTmsHeaderBytes = 128u,  // 0x80 bytes (32-byte DMA aligned)
        kTmsSetupWords = 14u,
        kTmsMaxChunks = 8u,
        kTmsIoChunkBytes = 65536u, // 64 KiB streaming I/O step
        kTmsMaxPayloadBytes = 16777216u // 16 MiB hard safety cap
    };

    enum TmsFlags {
        kTmsFlagRle = 1u << 0,
        kTmsFlagDataDiff = 1u << 1,
        kTmsFlag3P = 1u << 2,
        kTmsFlagReplayCursor = 1u << 3
    };

    enum TmsResult {
        kTmsOk = 0,
        kTmsErrInvalidArg,
        kTmsErrBadMagic,
        kTmsErrBadVersion,
        kTmsErrBadHeaderSize,
        kTmsErrBadHeaderCrc,
        kTmsErrBadPayloadCrc,
        kTmsErrTooBig,
        kTmsErrMismatchSetup,
        kTmsErrMismatchLayout,
        kTmsErrMismatchArchives,
        kTmsErrMismatchSndArcs,
        kTmsErrMismatchCodeset,
        kTmsErrIoOpen,
        kTmsErrIoRead,
        kTmsErrIoWrite,
        kTmsErrBadFileName
    };

    // Exact 128-byte big-endian on-disk layout:
    //   0x00: magic(u32), version(u16), headerBytes(u16)
    //   0x08: flags(u32), layoutHash(u32), archivesHash(u32), sndArcsHash(u32), codesetSig(u32)
    //   0x1C: setup[14] (14 x u32 = 56 B)
    //   0x54: stageId(u16), fighterCount(u8), slotEncoding(u8), fighterKinds[4](4 B), costumes[4](4 B)
    //   0x60: segmentCount(u32), rawBytes(u32), storedBytes(u32), chunkCount(u32),
    //         maxChunkBytes(u32), frameNumber(u32), payloadCrc(u32), headerCrc(u32)
    struct TmsHeader {
        u32 magic;
        u16 version;
        u16 headerBytes;
        u32 flags;
        u32 layoutHash;
        u32 archivesHash;
        u32 sndArcsHash;
        u32 codesetSig;
        u32 setup[kTmsSetupWords];
        u16 stageId;
        u8 fighterCount;
        u8 slotEncoding;
        u8 fighterKinds[4];
        u8 costumes[4];
        u32 segmentCount;
        u32 rawBytes;
        u32 storedBytes;
        u32 chunkCount;
        u32 maxChunkBytes;
        u32 frameNumber;
        u32 payloadCrc;
        u32 headerCrc;
    };

    struct TmsCompatContext {
        u32 layoutHash;
        u32 archivesHash;
        u32 sndArcsHash;
        u32 codesetSig;
        u32 setup[kTmsSetupWords];
        u32 maxBankBytes;
    };

    struct TmsSpan {
        u8* ptr;
        u32 bytes;
    };

    struct TmsOpArgs {
        int arg;
        u32 loopPass;
        const char** outMsg;
        bool notify;
    };

    struct TmsStreamPlan {
        u32 spanIndex;
        u32 spanOffset;
        u32 totalBytes;
        u32 doneBytes;
        u32 crcState;
    };

    inline void tmsWriteBe16(u8* p, u16 v)
    {
        p[0] = static_cast<u8>((v >> 8) & 0xFFu);
        p[1] = static_cast<u8>(v & 0xFFu);
    }

    inline void tmsWriteBe32(u8* p, u32 v)
    {
        p[0] = static_cast<u8>((v >> 24) & 0xFFu);
        p[1] = static_cast<u8>((v >> 16) & 0xFFu);
        p[2] = static_cast<u8>((v >> 8) & 0xFFu);
        p[3] = static_cast<u8>(v & 0xFFu);
    }

    inline u16 tmsReadBe16(const u8* p)
    {
        return static_cast<u16>((static_cast<u16>(p[0]) << 8) | static_cast<u16>(p[1]));
    }

    inline u32 tmsReadBe32(const u8* p)
    {
        return (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16)
               | (static_cast<u32>(p[2]) << 8) | static_cast<u32>(p[3]);
    }

    // Standard IEEE 802.3 CRC-32 (polynomial 0xEDB88320, nibble-free bitwise
    // implementation -> 0 B lookup table, bit-exact with Python zlib.crc32).
    inline u32 tmsCrc32Init()
    {
        return 0xFFFFFFFFu;
    }

    inline u32 tmsCrc32Update(u32 state, const void* data, u32 bytes)
    {
        if (data == NULL || bytes == 0u)
        {
            return state;
        }
        const u8* p = static_cast<const u8*>(data);
        u32 crc = state;
        for (u32 i = 0u; i < bytes; i++)
        {
            crc ^= static_cast<u32>(p[i]);
            for (int b = 0; b < 8; b++)
            {
                u32 mask = static_cast<u32>(-static_cast<s32>(crc & 1u));
                crc = (crc >> 1) ^ (0xEDB88320u & mask);
            }
        }
        return crc;
    }

    inline u32 tmsCrc32Finish(u32 state)
    {
        return state ^ 0xFFFFFFFFu;
    }

    inline u32 tmsCrc32(const void* data, u32 bytes)
    {
        return tmsCrc32Finish(tmsCrc32Update(tmsCrc32Init(), data, bytes));
    }

    // Strict filename validator for .tms saves (no path separators, no "..",
    // printable ASCII [A-Za-z0-9._-] only, must end with ".tms").
    inline bool tmsValidFileName(const char* name)
    {
        if (name == NULL)
        {
            return false;
        }
        u32 len = 0u;
        while (name[len] != '\0')
        {
            char ch = name[len];
            bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')
                      || ch == '_' || ch == '-' || ch == '.';
            if (!ok || len >= 36u)
            {
                return false;
            }
            if (ch == '.' && len > 0u && name[len - 1u] == '.')
            {
                return false;
            }
            len++;
        }
        if (len < 5u || name[0] == '.')
        {
            return false;
        }
        return name[len - 4u] == '.' && name[len - 3u] == 't' && name[len - 2u] == 'm' && name[len - 1u] == 's';
    }

    // Serializes TmsHeader into 128-byte big-endian wire buffer and stamps headerCrc.
    inline bool tmsPackHeader(TmsHeader& hdr, u8 out[kTmsHeaderBytes])
    {
        if (out == NULL)
        {
            return false;
        }
        hdr.magic = kTmsMagic;
        hdr.version = static_cast<u16>(kTmsVersion);
        hdr.headerBytes = static_cast<u16>(kTmsHeaderBytes);
        memset(out, 0, kTmsHeaderBytes);

        tmsWriteBe32(out + 0x00u, hdr.magic);
        tmsWriteBe16(out + 0x04u, hdr.version);
        tmsWriteBe16(out + 0x06u, hdr.headerBytes);
        tmsWriteBe32(out + 0x08u, hdr.flags);
        tmsWriteBe32(out + 0x0Cu, hdr.layoutHash);
        tmsWriteBe32(out + 0x10u, hdr.archivesHash);
        tmsWriteBe32(out + 0x14u, hdr.sndArcsHash);
        tmsWriteBe32(out + 0x18u, hdr.codesetSig);
        for (u32 i = 0u; i < kTmsSetupWords; i++)
        {
            tmsWriteBe32(out + 0x1Cu + i * 4u, hdr.setup[i]);
        }
        tmsWriteBe16(out + 0x54u, hdr.stageId);
        out[0x56u] = hdr.fighterCount;
        out[0x57u] = hdr.slotEncoding;
        for (int i = 0; i < 4; i++)
        {
            out[0x58u + i] = hdr.fighterKinds[i];
            out[0x5Cu + i] = hdr.costumes[i];
        }
        tmsWriteBe32(out + 0x60u, hdr.segmentCount);
        tmsWriteBe32(out + 0x64u, hdr.rawBytes);
        tmsWriteBe32(out + 0x68u, hdr.storedBytes);
        tmsWriteBe32(out + 0x6Cu, hdr.chunkCount);
        tmsWriteBe32(out + 0x70u, hdr.maxChunkBytes);
        tmsWriteBe32(out + 0x74u, hdr.frameNumber);
        tmsWriteBe32(out + 0x78u, hdr.payloadCrc);
        hdr.headerCrc = tmsCrc32(out, kTmsHeaderBytes - 4u);
        tmsWriteBe32(out + 0x7Cu, hdr.headerCrc);
        return true;
    }

    inline TmsResult tmsUnpackAndValidateHeader(const u8* buf, u32 bytes, TmsHeader& out)
    {
        memset(&out, 0, sizeof(out));
        if (buf == NULL || bytes < kTmsHeaderBytes)
        {
            return kTmsErrBadHeaderSize;
        }
        out.magic = tmsReadBe32(buf + 0x00u);
        if (out.magic != kTmsMagic)
        {
            return kTmsErrBadMagic;
        }
        out.version = tmsReadBe16(buf + 0x04u);
        if (out.version != kTmsVersion)
        {
            return kTmsErrBadVersion;
        }
        out.headerBytes = tmsReadBe16(buf + 0x06u);
        if (out.headerBytes != kTmsHeaderBytes)
        {
            return kTmsErrBadHeaderSize;
        }
        out.headerCrc = tmsReadBe32(buf + 0x7Cu);
        u32 expectCrc = tmsCrc32(buf, kTmsHeaderBytes - 4u);
        if (out.headerCrc != expectCrc)
        {
            return kTmsErrBadHeaderCrc;
        }

        out.flags = tmsReadBe32(buf + 0x08u);
        out.layoutHash = tmsReadBe32(buf + 0x0Cu);
        out.archivesHash = tmsReadBe32(buf + 0x10u);
        out.sndArcsHash = tmsReadBe32(buf + 0x14u);
        out.codesetSig = tmsReadBe32(buf + 0x18u);
        for (u32 i = 0u; i < kTmsSetupWords; i++)
        {
            out.setup[i] = tmsReadBe32(buf + 0x1Cu + i * 4u);
        }
        out.stageId = tmsReadBe16(buf + 0x54u);
        out.fighterCount = buf[0x56u];
        out.slotEncoding = buf[0x57u];
        for (int i = 0; i < 4; i++)
        {
            out.fighterKinds[i] = buf[0x58u + i];
            out.costumes[i] = buf[0x5Cu + i];
        }
        out.segmentCount = tmsReadBe32(buf + 0x60u);
        out.rawBytes = tmsReadBe32(buf + 0x64u);
        out.storedBytes = tmsReadBe32(buf + 0x68u);
        out.chunkCount = tmsReadBe32(buf + 0x6Cu);
        out.maxChunkBytes = tmsReadBe32(buf + 0x70u);
        out.frameNumber = tmsReadBe32(buf + 0x74u);
        out.payloadCrc = tmsReadBe32(buf + 0x78u);

        if (out.storedBytes == 0u || out.storedBytes > kTmsMaxPayloadBytes || out.rawBytes == 0u
            || (out.storedBytes & 7u) != 0u || out.segmentCount == 0u || out.fighterCount < 2u
            || out.fighterCount > 4u || out.slotEncoding > 2u || out.chunkCount == 0u
            || out.chunkCount > kTmsMaxChunks || out.maxChunkBytes == 0u
            || ((out.storedBytes - 1u) / out.chunkCount) >= out.maxChunkBytes)
        {
            return kTmsErrTooBig;
        }
        return kTmsOk;
    }

    inline TmsResult tmsCheckCompatibility(const TmsHeader& hdr, const TmsCompatContext& ctx)
    {
        if (hdr.codesetSig != ctx.codesetSig)
        {
            return kTmsErrMismatchCodeset;
        }
        if (hdr.layoutHash != ctx.layoutHash)
        {
            return kTmsErrMismatchLayout;
        }
        if (hdr.archivesHash != ctx.archivesHash)
        {
            return kTmsErrMismatchArchives;
        }
        if (hdr.sndArcsHash != ctx.sndArcsHash)
        {
            return kTmsErrMismatchSndArcs;
        }
        for (u32 i = 0u; i < kTmsSetupWords; i++)
        {
            if (hdr.setup[i] != ctx.setup[i])
            {
                return kTmsErrMismatchSetup;
            }
        }
        if (hdr.storedBytes > ctx.maxBankBytes)
        {
            return kTmsErrTooBig;
        }
        return kTmsOk;
    }

    // Initializes a bounded chunked streaming transfer over `spans[0..spanCount)`
    // totalling `totalBytes` with 0 B heap allocation.
    inline bool tmsStreamInit(TmsStreamPlan& plan, const TmsSpan* spans, u32 spanCount, u32 totalBytes)
    {
        memset(&plan, 0, sizeof(plan));
        if (spans == NULL || spanCount == 0u || totalBytes == 0u)
        {
            return false;
        }
        u32 cap = 0u;
        for (u32 i = 0u; i < spanCount; i++)
        {
            if (spans[i].ptr == NULL && spans[i].bytes > 0u)
            {
                return false;
            }
            if (cap > 0xFFFFFFFFu - spans[i].bytes)
            {
                return false;
            }
            cap += spans[i].bytes;
        }
        if (cap < totalBytes)
        {
            return false;
        }
        plan.totalBytes = totalBytes;
        plan.crcState = tmsCrc32Init();
        return true;
    }

    // Yields the next contiguous streaming slice (up to `maxStepBytes`, e.g. 64 KiB)
    // directly inside one of `spans[]`. Returns false once `doneBytes == totalBytes`.
    inline bool tmsStreamNextStep(TmsStreamPlan& plan, const TmsSpan* spans, u32 spanCount, u32 maxStepBytes,
                                  u8*& outPtr, u32& outBytes)
    {
        outPtr = NULL;
        outBytes = 0u;
        if (spans == NULL || spanCount == 0u || plan.doneBytes >= plan.totalBytes || maxStepBytes == 0u)
        {
            return false;
        }
        while (plan.spanIndex < spanCount && plan.spanOffset >= spans[plan.spanIndex].bytes)
        {
            plan.spanIndex++;
            plan.spanOffset = 0u;
        }
        if (plan.spanIndex >= spanCount)
        {
            return false;
        }
        u32 remTotal = plan.totalBytes - plan.doneBytes;
        u32 remSpan = spans[plan.spanIndex].bytes - plan.spanOffset;
        u32 step = remSpan < remTotal ? remSpan : remTotal;
        if (step > maxStepBytes)
        {
            step = maxStepBytes;
        }
        outPtr = spans[plan.spanIndex].ptr + plan.spanOffset;
        outBytes = step;
        return true;
    }

    inline void tmsStreamCommitStep(TmsStreamPlan& plan, const u8* ptr, u32 bytes)
    {
        plan.crcState = tmsCrc32Update(plan.crcState, ptr, bytes);
        plan.spanOffset += bytes;
        plan.doneBytes += bytes;
    }

    inline u32 tmsStreamFinishCrc(const TmsStreamPlan& plan)
    {
        return tmsCrc32Finish(plan.crcState);
    }
}
}
