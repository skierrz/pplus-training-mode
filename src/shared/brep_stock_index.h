#pragma once

#include "shared/brep_core.h"
#include "shared/replay_bridge.h"

namespace tm {
namespace brep {
    // Current and legacy Brawl Online fighter dumps start with the same entry
    // (128 bytes) and owner blocks. Stocks is the big-endian word at owner+52.
    enum {
        kStockOffset = 180u,
        kMaxFtrmStride = 2256u,
        kMaxFtrmFrames = 60u,
        kFtrmHeader = 16u
    };

    struct StockScan {
        u32 nextFrame;
        u32 stride;
        u32 previous[4];
    };

    static inline u32 stockBufferSize(u32 mask)
    {
        if (mask == 0u || mask > 15u)
        {
            return 0u;
        }
        u32 size = kFtrmHeader;
        for (u32 p = 0; p < 4; ++p)
        {
            if (mask & (1u << p))
            {
                size += kMaxFtrmFrames * kMaxFtrmStride;
            }
        }
        return size;
    }

    // Discard the entire index on any failure. Only publish once nextFrame
    // reaches the end of the recording. Frame numbers are replay-relative.
    static inline bool appendStockChunk(StockScan& scan, replay::StockIndex& index, u32 ports, u32 lastFrame,
                                        const u8* raw, u32 len)
    {
        if (raw == NULL || len < kFtrmHeader || ports == 0u || ports > 15u || lastFrame >= 0x40000000u)
        {
            return false;
        }
        u32 first = readLe32(raw);
        u32 count = readLe32(raw + 4);
        u32 stride = readLe32(raw + 12);
        if (first != scan.nextFrame || count == 0u || count > kMaxFtrmFrames
            || first > lastFrame || count - 1u > lastFrame - first || readLe32(raw + 8) != ports
            || (stride != kMaxFtrmStride && stride != 2248u) || (first != 0u && scan.stride != stride))
        {
            return false;
        }
        u32 off = kFtrmHeader;
        for (u32 p = 0; p < 4; ++p)
        {
            if ((ports & (1u << p)) == 0u)
            {
                continue;
            }
            if (count * stride > len - off)
            {
                return false;
            }
            // Each active port has a separate XOR stream, reset at every
            // chunk. Keep the last absolute value across chunk boundaries.
            u32 stocks = 0u;
            for (u32 j = 0; j < count; ++j, off += stride)
            {
                stocks ^= readBe32(raw + off + kStockOffset);
                if (stocks > 99u)
                {
                    return false;
                }
                if (first + j != 0u && scan.previous[p] == stocks + 1u)
                {
                    if (index.count >= replay::kMaxStockLosses)
                    {
                        return false;
                    }
                    index.losses[index.count++] = ((first + j) << 2) | p;
                }
                scan.previous[p] = stocks;
            }
        }
        if (off != len)
        {
            return false;
        }
        scan.stride = stride;
        scan.nextFrame += count;
        return true;
    }
}
}
