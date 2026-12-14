#pragma once

#include <string.h>
#include <types.h>

#include "extra/stage_geom_math.h"
#include "shared/math_util.h"

// Pure host-testable Break the Targets! challenge engine: stage-aware 3D target
// spawning, live attack hitbox intersection, combo multiplier x1..x8, chain
// decay timer, Timed (30s/60s) and Free Practice modes, plus streaming LZ77
// extractor for Brawl's native STGTARGET CMPR bullseye TEX0 (zero Brawl headers).
namespace tm {
namespace extra {
    enum ComboBreakMode {
        kBttOff = 0,
        kBttTimed30 = 1,
        kBttTimed60 = 2,
        kBttFree = 3,
        kBttModeCount = 4
    };

    enum {
        kBttMaxTargets = 4,
        kBttActiveSlots = 2,
        kBttMaxMult = 8,
        kBttChainMaxFrames = 210, // 3.5 seconds at 60fps
        kBttTimed30Frames = 1800, // 30 seconds
        kBttTimed60Frames = 3600, // 60 seconds
        kBttBurstFrames = 14,
        kBttRespawnDelay = 10,
        kBttDefaultMode = kBttTimed60,
        kBttBestSlot = 17,   // drills::kBestSlotBreakTargets (Timed 60s primary PB)
        kBttBestSlot30 = 25, // drills::kBestSlotBreakTargets30 (Timed 30s separate PB)
        kBttTimeUpResults = 0,
        kBttTimeUpModeSelect = 1,
        kBttDebugMagic = 0x544D4252u, // "TMBR"
        kBttDebugVersion = 2,
        kBttCmdIdle = 0xFF,
        kBttCmdSnapTarget = 0xFE,
        kBttCmdForceFinish = 0xFD,
        kBttTexSrcWidth = 256,
        kBttTexSrcHeight = 256,
        kBttTexWidth = 128,
        kBttTexHeight = 128,
        kBttTexFmtCmpr = 14,
        kBttTexMip0Bytes = 32768, // 256x256 GX_TF_CMPR mip 0 (skipped)
        kBttTexMip1Bytes = 8192,  // 128x128 GX_TF_CMPR mip 1 (resident, 8 KiB)
        kBttLzRingSize = 4096
    };

    inline u8 bttNextMode(u8 mode)
    {
        if (mode == kBttFree) return static_cast<u8>(kBttTimed30);
        if (mode == kBttTimed30) return static_cast<u8>(kBttTimed60);
        return static_cast<u8>(kBttFree);
    }

    inline int bttBestSlotForMode(u8 mode)
    {
        if (mode == kBttTimed60) return kBttBestSlot;
        if (mode == kBttTimed30) return kBttBestSlot30;
        return -1;
    }

    // Pure knockback-hitbox predicate against soCollisionAttackData fields
    // (lib/BrawlHeaders/Brawl/Include/so/collision/so_collision_attack_part.h):
    // allows any damaging, knockback-dealing attack/projectile/item while
    // ignoring grab-catch parts, windboxes, and 0-KB flinchless pokes (Fox laser).
    inline bool bttAttackPartHasKnockback(int power, int kbg, int fkb, int bkb, u32 word0, u32 word2)
    {
        if (power <= 0) return false;
        if ((word2 & 0x00000200u) != 0u) return false; // m_isCatch
        if ((word2 & 0x00000020u) != 0u) return false; // m_noTransaction (flinchless)
        if ((word0 & 0x0000001Fu) == 0x18u) return false; // Attribute_Flinchless
        return kbg > 0 || fkb > 0 || bkb > 0;
    }

    struct BttTarget {
        float x;
        float y;
        float radius;
        u8 active;     // 0 = empty, 1 = live, 2 = breaking shatter
        u8 tier;       // 0 = standard floor/arc, 1 = platform arc
        u8 animFrames; // spawn pop (0..12) when live, shatter countdown (14..0) when breaking
        u8 cooldown;   // frames before respawning when empty
    };

    struct BttState {
        u8 mode;       // ComboBreakMode
        u8 finished;   // 1 when timed countdown reached 0
        u8 multiplier; // 1..kBttMaxMult
        u8 hitEvent;   // transient SFX cue: 0=none, 1=break, 2=milestone, 3=finish
        u8 newBest;    // 1 once timed score surpassed pre-run bestScore
        u8 pad[3];
        u32 score;
        u32 bestScore;
        u32 startBestScore;
        u16 streak;
        u16 bestStreak;
        u16 breaks;
        u16 chainFrames;
        u16 timerFrames;
        u16 tickCount;
        u32 rng;
        BttTarget targets[kBttMaxTargets];
    };

    // RAM debug block exposed for live verification ("TMBR").
    // Offsets 0x00..0x57 are layout-compatible with v1; v2 appends texLoaded/cpuHidden at 0x58.
    struct BttDebugBlock {
        u32 magic;          // 0x00 "TMBR"
        u32 version;        // 0x04 = 2
        u8 mode;            // 0x08 active ComboBreakMode
        u8 cmdMode;         // 0x09 0xFF idle; 0..3 switch mode; 0xFE snap target 0 in front of P1
        u8 active;          // 0x0A 1 if mode != kBttOff
        u8 finished;        // 0x0B 1 if timed round ended
        u8 multiplier;      // 0x0C 1..8
        u8 activeTargets;   // 0x0D count of live targets
        u8 stagePlatforms;  // 0x0E live platform count from StageGeometry
        u8 shapeOk;         // 0x0F collShapeSupported()
        u32 score;          // 0x10
        u32 bestScore;      // 0x14
        u16 streak;         // 0x18
        u16 breaks;         // 0x1A
        u16 chainFrames;    // 0x1C
        u16 timerFrames;    // 0x1E
        u32 draw3dCalls;    // 0x20
        u32 draw2dCalls;    // 0x24
        float targetX[kBttMaxTargets]; // 0x28
        float targetY[kBttMaxTargets]; // 0x38
        float targetR[kBttMaxTargets]; // 0x48
        u8 texLoaded;       // 0x58 1 when Brawl STGTARGET CMPR texture is resident
        u8 cpuHidden;       // 0x59 1 when CPU is parked via shared solo standby
        u8 lastSfxOk;       // 0x5A 1 if native Brawl break SFX handle >= 0
        u8 lastVfxOk;       // 0x5B 1 if native ef_common burst spawned
        u8 timeUpPhase;     // 0x5C 0=live, 1=TIME! banner, 2=Results modal, 3=Mode Select beat
        u8 timeUpAction;    // 0x5D 0=Results & Retry, 1=Mode Select
        u8 newBest;         // 0x5E 1 once timed run broke PB
        u8 pad2;            // 0x5F
    };

    // Streaming LZ77 + TEX0 extractor for Brawl STGTARGET*.PAC Outer[1].
    // Uses only a 4 KiB sliding window and extracts the 128x128 CMPR mip 1
    // (8,192 B) from Brawl's 256x256 mipped target TEX0 without decompressing
    // the 4.3 MiB stage archive, fitting comfortably above kCostumeReserve even
    // on Ice Climbers vs Olimar on Fountain of Dreams.
    struct BttTexStream {
        u8* ring;       // caller-supplied 4096 B sliding window
        u8* outTex;     // caller-supplied 8192 B destination (128x128 CMPR mip 1)
        u32 outPos;     // total decompressed bytes produced so far
        u32 outLimit;   // uncompressed stream length from LZ77 header
        u32 texCopied;  // bytes written into outTex (0..8192)
        u32 skipData;   // bytes between TEX0 header end and mip 1 data
        u8 hdrPos;      // bytes read of 4-byte LZ77 header
        u8 lzHeader[4];
        u8 flags;       // current LZ77 flag byte
        u8 bitIdx;      // 0..8 remaining flag bits
        u8 pendingHi;   // 1 if holding first byte of 2-byte back-ref
        u8 hiByte;
        u8 scanState;   // 0=seek TEX0, 1=read 64B TEX0 hdr, 2=skip to mip1, 3=copy mip1
        u8 texHdrPos;
        u8 texHdr[64];
        u8 done;
        u8 failed;
    };

    // Parses an outer Brawl ARC header (first 256 bytes) to locate Entry 1's
    // file offset and compressed byte length (e.g. STGTARGETLv5.PAC Outer[1]).
    inline bool bttParseOuterArcEntry1(const u8* hdr, u32 hdrLen, u32& outStreamOff, u32& outCompSize)
    {
        outStreamOff = 0u;
        outCompSize = 0u;
        if (hdr == NULL || hdrLen < 0xA0u) return false;
        if (hdr[0] != 'A' || hdr[1] != 'R' || hdr[2] != 'C' || hdr[3] != 0) return false;
        u16 count = math::be16(hdr + 6);
        if (count < 2u) return false;
        // Entry 0 header at 0x40: +4..+7 = size0 (big-endian).
        u32 size0 = math::be32(hdr + 0x44);
        // Guard against u32 wrap in ((size0 + 31) & ~31) + 0x60 + 0x20.
        if (size0 > hdrLen - 0x80u || size0 > 0x00100000u) return false;
        u32 e1 = 0x60u + ((size0 + 31u) & ~31u);
        if (e1 + 0x20u > hdrLen) return false;
        u32 compSize = math::be32(hdr + e1 + 4);
        if (compSize < 16u || compSize > 8u * 1024u * 1024u) return false;
        outStreamOff = e1 + 0x20u;
        outCompSize = compSize;
        return true;
    }

    inline void bttTexStreamInit(BttTexStream& s, u8* ring4096, u8* outTex8192)
    {
        memset(&s, 0, sizeof(s));
        s.ring = ring4096;
        s.outTex = outTex8192;
    }

    static inline void bttTexEmitByte(BttTexStream& s, u8 b)
    {
        s.ring[s.outPos & (kBttLzRingSize - 1u)] = b;
        s.outPos++;
        if (s.done) return;

        if (s.scanState == 0u)
        {
            static const u8 kMagic[4] = {'T', 'E', 'X', '0'};
            if (b == kMagic[s.texHdrPos])
            {
                s.texHdr[s.texHdrPos++] = b;
                if (s.texHdrPos == 4u)
                {
                    s.scanState = 1u;
                }
            }
            else
            {
                s.texHdrPos = (b == 'T') ? 1u : 0u;
                if (s.texHdrPos == 1u) s.texHdr[0] = 'T';
            }
        }
        else if (s.scanState == 1u)
        {
            s.texHdr[s.texHdrPos++] = b;
            if (s.texHdrPos == 64u)
            {
                u32 blkSz = math::be32(s.texHdr + 4);
                u32 ofsData = math::be32(s.texHdr + 16);
                u16 w = math::be16(s.texHdr + 28);
                u16 h = math::be16(s.texHdr + 30);
                u32 fmt = math::be32(s.texHdr + 32);
                if (w == kBttTexSrcWidth && h == kBttTexSrcHeight && fmt == kBttTexFmtCmpr
                    && ofsData >= 64u && ofsData <= 128u
                    && blkSz >= ofsData + kBttTexMip0Bytes + kBttTexMip1Bytes)
                {
                    s.skipData = (ofsData - 64u) + kBttTexMip0Bytes;
                    s.texCopied = 0u;
                    s.scanState = 2u;
                }
                else
                {
                    s.scanState = 0u;
                    s.texHdrPos = 0u;
                }
            }
        }
        else if (s.scanState == 2u)
        {
            if (--s.skipData == 0u) s.scanState = 3u;
        }
        else if (s.scanState == 3u)
        {
            s.outTex[s.texCopied++] = b;
            if (s.texCopied >= kBttTexMip1Bytes)
            {
                s.done = 1u;
            }
        }
    }

    inline void bttTexStreamFeed(BttTexStream& s, const u8* src, u32 len)
    {
        if (s.ring == NULL || s.outTex == NULL || src == NULL || s.done || s.failed) return;
        u32 i = 0u;
        while (i < len && !s.done && !s.failed)
        {
            if (s.hdrPos < 4u)
            {
                s.lzHeader[s.hdrPos++] = src[i++];
                if (s.hdrPos == 4u)
                {
                    if (s.lzHeader[0] != 0x10u)
                    {
                        s.failed = 1u;
                        return;
                    }
                    s.outLimit = static_cast<u32>(s.lzHeader[1]) | (static_cast<u32>(s.lzHeader[2]) << 8)
                                 | (static_cast<u32>(s.lzHeader[3]) << 16);
                    if (s.outLimit < kBttTexMip0Bytes)
                    {
                        s.failed = 1u;
                        return;
                    }
                }
                continue;
            }
            if (s.outPos >= s.outLimit)
            {
                s.failed = 1u;
                return;
            }
            if (s.pendingHi)
            {
                u8 b2 = src[i++];
                s.pendingHi = 0u;
                u32 count = static_cast<u32>((s.hiByte >> 4) & 0xFu) + 3u;
                u32 disp = (static_cast<u32>(s.hiByte & 0xFu) << 8) | static_cast<u32>(b2);
                disp += 1u;
                if (disp > s.outPos)
                {
                    s.failed = 1u;
                    return;
                }
                for (u32 k = 0u; k < count && s.outPos < s.outLimit && !s.done; k++)
                {
                    u8 v = s.ring[(s.outPos - disp) & (kBttLzRingSize - 1u)];
                    bttTexEmitByte(s, v);
                }
                continue;
            }
            if (s.bitIdx == 0u)
            {
                s.flags = src[i++];
                s.bitIdx = 8u;
                continue;
            }
            bool comp = (s.flags & 0x80u) != 0u;
            s.flags = static_cast<u8>(s.flags << 1);
            s.bitIdx--;
            if (comp)
            {
                s.hiByte = src[i++];
                s.pendingHi = 1u;
            }
            else
            {
                bttTexEmitByte(s, src[i++]);
            }
        }
    }

#if defined(__MWERKS__) && !defined(TM_COMBO_BREAK_CORE_IMPL)
    void bttInit(BttState& st, u8 mode, u32 priorBest, u32 seed);
    bool bttHitboxHitsTarget(const float pos1[3], const float pos2[3], float hitRadius, const BttTarget& t);
    bool bttSpawnOne(BttState& st, int slot, const StageGeometry& g, float fighterX, float fighterY);
    u8 bttCountLive(const BttState& st);
    void bttBreakTarget(BttState& st, int slot);
    void bttStepFrame(BttState& st, const StageGeometry& g, float fighterX, float fighterY);
#else
#ifdef __MWERKS__
#define TM_BTT_CORE_FN
#pragma dont_inline on
#else
#define TM_BTT_CORE_FN inline
#endif
    static inline float bttRandRange(u32& rng, float lo, float hi)
    {
        u32 x = rng != 0u ? rng : 0x6D2B79F5u;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        rng = x;
        return lo + static_cast<float>(x & 0xFFFFu) * (hi - lo) * (1.0f / 65536.0f);
    }

    TM_BTT_CORE_FN void bttInit(BttState& st, u8 mode, u32 priorBest, u32 seed)
    {
        memset(&st, 0, sizeof(st));
        st.mode = mode < kBttModeCount ? mode : static_cast<u8>(kBttOff);
        st.multiplier = 1;
        st.bestScore = (st.mode == kBttTimed30 || st.mode == kBttTimed60) ? priorBest : 0u;
        st.startBestScore = st.bestScore;
        st.newBest = 0u;
        st.rng = seed != 0u ? seed : 0xC0B0B2E4u;
        st.timerFrames = st.mode == kBttTimed30 ? kBttTimed30Frames
                                                 : (st.mode == kBttTimed60 ? kBttTimed60Frames : 0);
    }

    // Pure 2D XY segment-to-circle intersection for swept hitbox capsule vs target disc
    // (matches Smash's 2D fight plane with zero Z-axis rejection shenanigans).
    TM_BTT_CORE_FN bool bttHitboxHitsTarget(const float pos1[3], const float pos2[3], float hitRadius,
                                              const BttTarget& t)
    {
        if (t.active != 1 || hitRadius <= 0.0f)
        {
            return false;
        }
        float sumR = hitRadius + t.radius;
        float abx = pos1[0] - pos2[0];
        float aby = pos1[1] - pos2[1];
        float len2 = abx * abx + aby * aby;
        float u = 0.0f;
        if (len2 > 1e-5f)
        {
            u = ((t.x - pos2[0]) * abx + (t.y - pos2[1]) * aby) / len2;
            if (u < 0.0f) u = 0.0f;
            else if (u > 1.0f) u = 1.0f;
        }
        float dx = t.x - (pos2[0] + u * abx);
        float dy = t.y - (pos2[1] + u * aby);
        return (dx * dx + dy * dy) <= (sumR * sumR);
    }

    // Computes platform eligibility and vertical spawn ceiling for Break the Targets!,
    // keeping open-floor airspace capped at floorY + 46 while allowing accessible
    // stage platforms (e.g. Battlefield 54.4, Dream Land 51.4, Yoshi's 42.0, FoD 42.75)
    // to spawn targets 7.5..14.5 units above them well below the top blastzone.
    inline float bttSpawnPlatLimitY(const StageGeometry& g)
    {
        float floorY = g.floor.valid ? g.floor.centerY : 0.0f;
        float minY = floorY + 12.0f;
        float blastCeil = g.blast.valid ? g.blast.top - 32.0f : floorY + 96.0f;
        if (blastCeil < minY + 10.0f) blastCeil = minY + 10.0f;
        float platLimitY = floorY + 72.0f;
        if (blastCeil - 16.0f < platLimitY) platLimitY = blastCeil - 16.0f;
        return platLimitY;
    }

    inline bool bttPlatformEligible(const StageGeometry& g, const StagePlatform& p, float platLimitY)
    {
        float floorY = g.floor.valid ? g.floor.centerY : 0.0f;
        return p.valid && p.rightX > p.leftX + 4.0f && p.y >= floorY - 4.0f && p.y <= platLimitY;
    }

    inline float bttSpawnMaxY(const StageGeometry& g)
    {
        float floorY = g.floor.valid ? g.floor.centerY : 0.0f;
        float minY = floorY + 12.0f;
        float blastCeil = g.blast.valid ? g.blast.top - 32.0f : floorY + 96.0f;
        if (blastCeil < minY + 10.0f) blastCeil = minY + 10.0f;
        float maxY = floorY + 46.0f;
        if (maxY > blastCeil) maxY = blastCeil;
        float platLimitY = bttSpawnPlatLimitY(g);
        int lim = g.platformCount > kMaxStagePlatforms ? kMaxStagePlatforms : g.platformCount;
        for (int i = 0; i < lim; i++)
        {
            if (bttPlatformEligible(g, g.platforms[i], platLimitY))
            {
                float platTop = g.platforms[i].y + 14.5f;
                if (platTop > maxY) maxY = platTop;
            }
        }
        if (maxY > blastCeil) maxY = blastCeil;
        if (maxY < minY + 10.0f) maxY = minY + 10.0f;
        return maxY;
    }

    // Spawns one target inside reachable live StageGeometry airspace/platform arcs.
    TM_BTT_CORE_FN bool bttSpawnOne(BttState& st, int slot, const StageGeometry& g, float fighterX,
                                      float fighterY)
    {
        if (slot < 0 || slot >= kBttMaxTargets)
        {
            return false;
        }
        float floorL = g.floor.valid ? g.floor.leftX : -68.0f;
        float floorR = g.floor.valid ? g.floor.rightX : 68.0f;
        float floorY = g.floor.valid ? g.floor.centerY : 0.0f;
        float safeL = floorL + 10.0f;
        float safeR = floorR - 10.0f;
        if (g.blast.valid)
        {
            if (g.blast.left + 28.0f > safeL) safeL = g.blast.left + 28.0f;
            if (g.blast.right - 28.0f < safeR) safeR = g.blast.right - 28.0f;
        }
        if (safeR <= safeL + 8.0f) { safeL = floorL; safeR = floorR; }
        // Keep vertical target airspace comfortably between bottom % portraits and top blastzone.
        float minY = floorY + 12.0f;
        float platLimitY = bttSpawnPlatLimitY(g);
        float maxY = bttSpawnMaxY(g);

        int lim = g.platformCount > kMaxStagePlatforms ? kMaxStagePlatforms : g.platformCount;
        int eligPlats[kMaxStagePlatforms];
        int eligCount = 0;
        for (int i = 0; i < lim; i++)
        {
            if (bttPlatformEligible(g, g.platforms[i], platLimitY))
            {
                eligPlats[eligCount++] = i;
            }
        }
        float cx = 0.5f * (safeL + safeR);
        float cy = minY + 6.0f;
        u8 tier = 0;

        for (int attempt = 0; attempt < 8; attempt++)
        {
            float r0 = bttRandRange(st.rng, 0.0f, 1.0f);
            u32 roll = st.rng;
            int pi = (eligCount > 0 && (roll % 5u) < 3u)
                         ? eligPlats[static_cast<int>((roll >> 3) % static_cast<u32>(eligCount))]
                         : -1;
            if (pi >= 0)
            {
                const StagePlatform& p = g.platforms[pi];
                float pl = p.leftX + 3.0f; if (pl < safeL) pl = safeL;
                float pr = p.rightX - 3.0f; if (pr > safeR) pr = safeR;
                if (pr < pl) { pl = safeL; pr = safeR; }
                cx = pl + r0 * (pr - pl);
                if (cx < safeL) cx = safeL;
                if (cx > safeR) cx = safeR;
                float hiY = p.y + 14.5f;
                if (hiY > maxY) hiY = maxY;
                float loY = p.y + 7.5f;
                if (loY > hiY) loY = hiY;
                cy = bttRandRange(st.rng, loY, hiY);
                tier = 1;
            }
            else
            {
                cx = safeL + r0 * (safeR - safeL);
                cy = bttRandRange(st.rng, minY, floorY + 30.0f);
                tier = 0;
            }
            if (cy < minY) cy = minY;
            if (cy > maxY) cy = maxY;

            bool clear = true;
            for (int k = 0; k < kBttActiveSlots && clear; k++)
            {
                if (k != slot && st.targets[k].active == 1)
                {
                    float dx = cx - st.targets[k].x, dy = cy - st.targets[k].y;
                    if (dx * dx + dy * dy < 324.0f) clear = false;
                }
            }
            if (clear && attempt < 6)
            {
                float dx = cx - fighterX, dy = cy - (fighterY + 8.0f);
                if (dx * dx + dy * dy < 121.0f) clear = false;
            }
            if (clear) break;
        }

        BttTarget& t = st.targets[slot];
        t.x = cx;
        t.y = cy;
        t.radius = 4.8f;
        t.active = 1;
        t.tier = tier;
        t.animFrames = 0;
        t.cooldown = 0;
        return true;
    }

    TM_BTT_CORE_FN u8 bttCountLive(const BttState& st)
    {
        u8 n = 0;
        for (int i = 0; i < kBttMaxTargets; i++)
        {
            if (st.targets[i].active == 1) n++;
        }
        return n;
    }

    // Pure centroid of live targets for native smoothed camera-subject framing
    // (100% independent of P1 movement so walking/dashing never kicks the target anchor).
    inline bool bttCameraGoal(const BttState& st, float& outX, float& outY)
    {
        float sx = 0.0f, sy = 0.0f;
        int n = 0;
        for (int i = 0; i < kBttActiveSlots; i++)
        {
            if (st.targets[i].active == 1)
            {
                sx += st.targets[i].x;
                sy += st.targets[i].y;
                n++;
            }
        }
        if (n == 0)
        {
            return false;
        }
        float inv = 1.0f / i2f(n);
        outX = sx * inv;
        outY = sy * inv;
        return true;
    }

    TM_BTT_CORE_FN void bttBreakTarget(BttState& st, int slot)
    {
        if (slot < 0 || slot >= kBttMaxTargets || st.targets[slot].active != 1 || st.finished)
        {
            return;
        }
        BttTarget& t = st.targets[slot];
        st.multiplier = (st.chainFrames > 0)
                            ? static_cast<u8>(st.multiplier < kBttMaxMult ? st.multiplier + 1 : kBttMaxMult)
                            : 1;
        st.chainFrames = kBttChainMaxFrames;
        st.score += 100u * static_cast<u32>(st.multiplier);
        if (st.mode != kBttFree && st.score > st.bestScore)
        {
            st.bestScore = st.score;
            st.newBest = 1u;
        }
        if (++st.streak > st.bestStreak) st.bestStreak = st.streak;
        st.breaks++;
        t.active = 2;
        t.animFrames = kBttBurstFrames;
        t.cooldown = 0;
        u8 ev = (st.multiplier == 4 || st.multiplier == kBttMaxMult) ? 2 : 1;
        if (ev > st.hitEvent) st.hitEvent = ev;
    }

    TM_BTT_CORE_FN void bttStepFrame(BttState& st, const StageGeometry& g, float fighterX, float fighterY)
    {
        st.hitEvent = 0;
        if (st.mode == kBttOff) return;
        st.tickCount++;
        if (st.finished) return;

        if (st.chainFrames > 0 && --st.chainFrames == 0)
        {
            st.multiplier = 1;
            st.streak = 0;
        }
        if ((st.mode == kBttTimed30 || st.mode == kBttTimed60) && st.timerFrames > 0 && --st.timerFrames == 0)
        {
            st.finished = 1;
            st.hitEvent = 3;
            return;
        }

        for (int i = 0; i < kBttActiveSlots; i++)
        {
            BttTarget& t = st.targets[i];
            if (t.active == 1)
            {
                if (t.animFrames < 20) t.animFrames++;
            }
            else if (t.active == 2)
            {
                if (t.animFrames > 0 && --t.animFrames == 0)
                {
                    t.active = 0;
                    t.cooldown = kBttRespawnDelay;
                }
            }
            else if (t.cooldown > 0)
            {
                t.cooldown--;
            }
            else
            {
                bttSpawnOne(st, i, g, fighterX, fighterY);
            }
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#undef TM_BTT_CORE_FN
#endif
}
}
