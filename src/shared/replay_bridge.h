#pragma once

#include <stddef.h>
#include <string.h>
#include <types.h>

#include "shared/block_layout.h"
#include "shared/version.h"

// Versioned guest-RAM mailbox contract ("TMRB") connecting Project+ Training
// Mode Mod's unified Replay Takeover engine with external offline replay
// players (Brawl Online .brep Playback, Brawlback offline playback, or test
// harnesses). Strictly gated on offline Playback mode -- never armed during
// live netplay.
namespace tm {
namespace replay {
    enum {
        kBridgeMagic = 0x544D5242u, // "TMRB"
        kBridgeVersion = 1u,
        kBridgeSize = 64u,
        kBootTokenSize = 16u,

        // ExternalReplayBridge::flags (host-written; BOTH low bits required).
        kFlagOfflinePlayback = 1u << 0, // host is in offline replay playback (Mode::Playback)
        kFlagNetplayInactive = 1u << 1, // host confirms live netplay is NOT active
        kFlagKeyframesReady = 1u << 2,  // host can rewind to pre-roll / watch keyframes
        kFlagSliceSupported = 1u << 3,  // host can populate sliceBufAddr from replay FRMS
        kFlagSeekSupported = 1u << 4,   // host supports kCmdSeekToFrame
        kFlagTakeoverActive = 1u << 5,  // host has un-neutralized livePort for takeover
        kFlagSdBrep = 1u << 6,          // console-native SD .brep playback armed from scReplay

        // ExternalReplayBridge::sourceKind.
        kSrcNone = 0u,
        kSrcBrawlOnline = 1u,
        kSrcBrawlback = 2u,
        kSrcHarness = 3u,
        kSrcSdBrep = 4u,

        kSdBrepMagic = 0x53444252u,     // "SDBR"
        kSdBrepPathMax = 256u,
        kSdBrepSetupKeyMax = 640u,
        kSdBrepCodeMenuMax = 96u,
        kSdBrepLayoutSize = 45u,
        kSdBrepSelCharBytes = 4u * 0x5Cu,
        kSdBrepMaxCdFrames = 600u,

        // Guest -> Host commands (guestCmd; guest bumps guestSeq after writing).
        kCmdNone = 0u,
        kCmdTakeover = 1u,      // seek back prerollFrames, fill sliceBufAddr, un-neutralize livePort
        kCmdReturnToWatch = 2u, // restore watch keyframe, re-neutralize livePort
        kCmdSeekToFrame = 3u,   // jump to seekTargetFrame while watching
        kCmdSetSpeed = 4u,      // set playback speed fastForwardMult (1/2/4/8)

        // Host -> Guest status/acknowledgments (hostCmd; host bumps hostSeq).
        kAckIdle = 0u,
        kAckWatching = 1u,
        kAckTakeoverReady = 2u, // takeover active & sliceBufAddr populated (if supported)
        kAckRefused = 3u,

        kSliceMaxFrames = 300u // 5 seconds at 60 fps (2,400 B in Heaps::Network)
    };

    // 16-byte boot opt-in token written by an external emulator ONLY when
    // launching offline Playback mode under NETBOOST.GCT (never in live netplay).
    struct BootToken {
        u32 magic;     // +0x00: kBridgeMagic ("TMRB")
        u32 flags;     // +0x04: kFlagOfflinePlayback | kFlagNetplayInactive
        u32 crc;       // +0x08: bridgeTokenCrc(magic, flags)
        u32 bridgePtr; // +0x0C: guest writes &ExternalReplayBridge on stub init
    };
    TM_STATIC_ASSERT(sizeof(BootToken) == kBootTokenSize, tm_tmrb_boot_token_16b);

    // Compact 8-byte opponent input frame written by host into sliceBufAddr.
    struct SliceFrame {
        u32 buttons; // gfPadButtons bitmask
        s8 stickX;   // -128..127
        s8 stickY;   // -128..127
        s8 cStickX;  // -128..127
        s8 cStickY;  // -128..127
    };
    TM_STATIC_ASSERT(sizeof(SliceFrame) == 8u, tm_tmrb_slice_frame_8b);

    // 64-byte bidirectional mailbox resident at block::kReplayBridge (offset 960).
    struct ExternalReplayBridge {
        u32 magic;           // +0x00: kBridgeMagic ("TMRB")
        u16 version;         // +0x04: kBridgeVersion (1)
        u16 size;            // +0x06: kBridgeSize (64)
        u32 flags;           // +0x08: kFlag*
        u32 headerCrc;       // +0x0C: bridgeHeaderCrc(flags, sourceKind, totalFrames)
        u8 sourceKind;       // +0x10: kSrc*
        u8 hostCmd;          // +0x11: kAck*
        u8 guestCmd;         // +0x12: kCmd*
        u8 targetPlayer;     // +0x13: 0..3
        u8 livePort;         // +0x14: 0..7
        u8 oppMode;          // +0x15: ReplayOpponentMode
        u8 prerollFrames;    // +0x16: 0/15/30/60
        u8 fastForwardMult;  // +0x17: 1/2/4/8
        u32 hostSeq;         // +0x18: bumped by host
        u32 guestSeq;        // +0x1C: bumped by guest
        u32 curFrame;        // +0x20: current replay frame (host->guest)
        u32 totalFrames;     // +0x24: total replay frames (host->guest; 0 if unknown)
        u32 seekTargetFrame; // +0x28: guest->host seek frame
        u32 sliceBufAddr;    // +0x2C: guest RAM address of SliceFrame[sliceCapacity]
        u16 sliceCapacity;   // +0x30: max frames in sliceBufAddr
        u16 sliceCount;      // +0x32: frames written by host into sliceBufAddr
        u8 sliceOpponent;    // +0x34: opponent player index (0..3)
        u8 activePlayers;    // +0x35: bitmask of active fighters
        u8 vaultTakeoverPref;// +0x36: first-boot Vault Takeover pref (0=unset, 1=Off, 2=On)
        u8 reserved1;        // +0x37
        u32 pad0;            // +0x38
        u32 pad1;            // +0x3C
    };
    TM_STATIC_ASSERT(sizeof(ExternalReplayBridge) == kBridgeSize, tm_external_replay_bridge_64b);
    TM_STATIC_ASSERT(offsetof(ExternalReplayBridge, vaultTakeoverPref) == 0x36u, tm_bridge_vault_pref_off_36);
    TM_STATIC_ASSERT(block::kReplayBridgeEnd - block::kReplayBridge >= kBridgeSize, tm_bridge_fits_block);

#if defined(__MWERKS__) && defined(TM_MODULE_STUB)
}
namespace packed {
    u32 checksum(const void* data, u32 size, u32 seed);
}
namespace replay {
    static inline u32 bridgeFnvWords(const u32* words, u32 count)
    {
        return packed::checksum(words, count * 4u, 0x811C9DC5u);
    }
#else
    static inline u32 bridgeFnvWords(const u32* words, u32 count)
    {
        u32 h = 0x811C9DC5u;
        for (u32 i = 0; i < count; i++)
        {
            u32 w = words[i];
            for (int shift = 24; shift >= 0; shift -= 8)
            {
                h = (h ^ ((w >> shift) & 0xFFu)) * 0x01000193u;
            }
        }
        return h;
    }
#endif

    static inline u32 bridgeTokenCrc(u32 magic, u32 flags)
    {
        u32 words[2];
        words[0] = magic;
        words[1] = flags;
        return bridgeFnvWords(words, 2u);
    }

    static inline u32 bridgeHeaderCrc(u32 flags, u8 sourceKind, u32 totalFrames)
    {
        u32 words[5];
        words[0] = kBridgeMagic;
        words[1] = (kBridgeVersion << 16) | kBridgeSize;
        words[2] = flags;
        words[3] = static_cast<u32>(sourceKind);
        words[4] = totalFrames;
        return bridgeFnvWords(words, 5u);
    }

    static inline bool bridgeBootTokenValid(const BootToken* tok)
    {
        if (tok == NULL || tok->magic != kBridgeMagic)
        {
            return false;
        }
        const u32 req = kFlagOfflinePlayback | kFlagNetplayInactive;
        if ((tok->flags & req) != req)
        {
            return false;
        }
        return tok->crc == bridgeTokenCrc(tok->magic, tok->flags);
    }

    static inline ExternalReplayBridge* bridgeIn(u8* block)
    {
        return block != NULL ? reinterpret_cast<ExternalReplayBridge*>(block + block::kReplayBridge) : NULL;
    }

    static inline const ExternalReplayBridge* bridgeIn(const u8* block)
    {
        return block != NULL ? reinterpret_cast<const ExternalReplayBridge*>(block + block::kReplayBridge) : NULL;
    }

    // Session-scoped Vault Takeover toggle preference for first-boot before
    // Training initializes main::Settings in the stub block (0=unset, 1=Off, 2=On).
    static inline void bridgeSetVaultTakeoverPref(u8* block, bool on)
    {
        ExternalReplayBridge* b = bridgeIn(block);
        if (b != NULL)
        {
            b->vaultTakeoverPref = on ? 2u : 1u;
        }
    }

    static inline u8 bridgeVaultTakeoverPref(const u8* block)
    {
        const ExternalReplayBridge* b = bridgeIn(block);
        return b != NULL ? b->vaultTakeoverPref : 0u;
    }

    static inline void bridgeInit(u8* block)
    {
        ExternalReplayBridge* b = bridgeIn(block);
        if (b == NULL)
        {
            return;
        }
        u8 savedPref = (b->magic == kBridgeMagic && b->version == kBridgeVersion && b->size == kBridgeSize)
                           ? b->vaultTakeoverPref
                           : 0u;
        memset(b, 0, sizeof(*b));
        b->magic = kBridgeMagic;
        b->version = static_cast<u16>(kBridgeVersion);
        b->size = static_cast<u16>(kBridgeSize);
        b->vaultTakeoverPref = savedPref;
    }

    enum { kMaxStockLosses = 24u };

    struct StockIndex {
        u32 count;
        u32 losses[kMaxStockLosses]; // (frame << 2) | zero-based port
    };

    // Console-native SD .brep launch handoff allocated in Heaps::Network by
    // scReplay (menu) and consumed/freed by scMelee (extra). Pointer lives in
    // ExternalReplayBridge::pad0 with pad1 == kSdBrepMagic.
    struct SdBrepHandoff {
        u32 magic; // kSdBrepMagic ("SDBR")
        char path[kSdBrepPathMax];
        u32 seed;
        u32 matchIndex;
        u32 matchSeeds[3];
        u32 startFrame;
        u32 lastFrame;
        u32 setpFileOff;
        u32 setpStoredLen;
        u32 setpRawLen;
        u32 setpFlags;
        u32 firstFrmsFileOff;
        u32 fileSize;
        u16 aslButtons;
        u16 stageKind;
        u16 holds[4];
        u16 setupKeyLen;
        u16 cmOff;
        u8 simVersion;
        u8 ports;
        u8 isTeams;
        u8 isSpecial;
        u8 hazardsOff;
        u8 restoreActive;
        u8 hasSync;
        u8 hasStartPos;
        u8 syncTaskOrder;
        u8 takeoverAtLaunch;
        u8 portPad[4];
        u8 padLayouts[4][kSdBrepLayoutSize];
        u8 init[32];
        u8 syncGameFrame[24];
        u32 syncApp;
        u32 syncRng[3];
        u32 syncSerial;
        u32 syncStartPos[4];
        u8 setupKey[kSdBrepSetupKeyMax];
        // Viewer's pre-launch state restored cleanly on scMelee exit.
        u8 savedSelChar[kSdBrepSelCharBytes];
        u32 savedAltCostumes[4];
        u32 savedAslAddr;
        u16 savedAslButtons;
        u8 savedSelTeams;
        u8 savedHazardByte;
        u8 savedRule[16];
        u8 savedRuleSpecial[8];
        u8 savedMenuRec[16];
        u8 savedAspectByte;
        u8 savedAspectWide;
        u8 savedValid;
        u32 savedCodeMenuCount;
        u32 savedCodeMenuAddr[kSdBrepCodeMenuMax];
        u32 savedCodeMenuVal[kSdBrepCodeMenuMax];
        // SIM_VERSION 5 live countdown inputs (SETP "cd"; cdFrom == 0 when absent).
        u16 cdFrom;
        u16 cdCount;
        u16 cdButtons[kSdBrepMaxCdFrames][4];
        // Takeover controls picked in the Vault: player's save-file name tag layout
        // applied to the live controller on takeover (0 = use recorded replay layout).
        u8 hasTakeoverLayout;
        u8 takeoverLayout[kSdBrepLayoutSize];
        StockIndex stocks;
    };

    // True ONLY when an external offline playback host (or native SD .brep
    // launcher) explicitly armed the mailbox with valid magic, version, size,
    // both offline+non-netplay flags, a valid source kind, and a matching CRC.
    static inline bool bridgeOfflinePlaybackArmed(const u8* block)
    {
        const ExternalReplayBridge* b = bridgeIn(block);
        if (b == NULL || b->magic != kBridgeMagic || b->version != kBridgeVersion || b->size != kBridgeSize)
        {
            return false;
        }
        const u32 req = kFlagOfflinePlayback | kFlagNetplayInactive;
        if ((b->flags & req) != req || b->sourceKind == kSrcNone || b->sourceKind > kSrcSdBrep)
        {
            return false;
        }
        return b->headerCrc == bridgeHeaderCrc(b->flags, b->sourceKind, b->totalFrames);
    }

    // True ONLY when scReplay armed a console-native SD .brep handoff.
    static inline bool bridgeSdBrepArmed(const u8* block)
    {
        if (!bridgeOfflinePlaybackArmed(block))
        {
            return false;
        }
        const ExternalReplayBridge* b = bridgeIn(block);
        return b->sourceKind == kSrcSdBrep && (b->flags & kFlagSdBrep) != 0 && b->pad0 != 0
               && b->pad1 == kSdBrepMagic;
    }

    // Armed SD .brep handoff address (caller verifies isRam), or 0.
    static inline u32 bridgeSdBrepHandoffAddr(const u8* block)
    {
        return bridgeSdBrepArmed(block) ? bridgeIn(block)->pad0 : 0u;
    }

    static inline void bridgeArmSdBrep(ExternalReplayBridge& b, u32 handoffAddr, u32 totalFrames, u8 activePlayers)
    {
        u8 savedPref = (b.magic == kBridgeMagic && b.version == kBridgeVersion && b.size == kBridgeSize)
                           ? b.vaultTakeoverPref
                           : 0u;
        memset(&b, 0, sizeof(b));
        u32 fl = kFlagOfflinePlayback | kFlagNetplayInactive | kFlagSliceSupported | kFlagSdBrep;
        b.magic = kBridgeMagic;
        b.version = static_cast<u16>(kBridgeVersion);
        b.size = static_cast<u16>(kBridgeSize);
        b.flags = fl;
        b.sourceKind = static_cast<u8>(kSrcSdBrep);
        b.totalFrames = totalFrames;
        b.activePlayers = activePlayers;
        b.hostCmd = static_cast<u8>(kAckWatching);
        b.vaultTakeoverPref = savedPref;
        b.pad0 = handoffAddr;
        b.pad1 = kSdBrepMagic;
        b.headerCrc = bridgeHeaderCrc(fl, static_cast<u8>(kSrcSdBrep), totalFrames);
    }

    static inline void bridgeClearSdBrep(u8* block)
    {
        if (bridgeSdBrepArmed(block))
        {
            bridgeInit(block);
        }
    }

    // Helper for host tests & emulators to arm the bridge cleanly.
    static inline void bridgeArmHost(ExternalReplayBridge& b, u8 sourceKind, u32 extraFlags, u32 totalFrames,
                                     u8 activePlayers)
    {
        u32 fl = kFlagOfflinePlayback | kFlagNetplayInactive | extraFlags;
        b.magic = kBridgeMagic;
        b.version = static_cast<u16>(kBridgeVersion);
        b.size = static_cast<u16>(kBridgeSize);
        b.flags = fl;
        b.sourceKind = sourceKind;
        b.totalFrames = totalFrames;
        b.activePlayers = activePlayers;
        b.hostCmd = static_cast<u8>(kAckWatching);
        b.headerCrc = bridgeHeaderCrc(fl, sourceKind, totalFrames);
    }
}
}
