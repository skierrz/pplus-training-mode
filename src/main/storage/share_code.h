#pragma once

#include <string.h>
#include <types.h>

#include "main/cpu/actions.h"
#include "main/savestate/settings.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/ui/info_display.h"
#include "shared/game/menu_sound.h"
#include "shared/telemetry.h"

// Composable, CRC-16 protected, Crockford Base32 shareable lab state codec.
// Encodes any non-empty subset of main::Settings storage areas into a compact,
// copy-pasteable ASCII code (XXXX-XXXX-...) and selectively applies only
// caller-allowed areas with forward/backward length tolerance and sanitization.
// Pure C++03, zero heap allocation, zero mutable global state.
namespace tm {
namespace storage {
    enum {
        kShareMagic = 0x54u,        // 'T'
        kShareVersion = 1u,
        kShareVerMask = 0x0Fu,
        kShareFlagRle = 0x10u,
        kShareHeaderBytes = 6u,     // magic(1) + verFlags(1) + areaMask(4 BE)
        kShareTrailerBytes = 2u,    // CRC-16/CCITT-FALSE (2 BE)
        kShareAreaHeaderBytes = 3u, // id(1) + gen(1) + len(1)
        kShareMaxRaw = 800u,        // 20 areas * 3 + 728 Settings <= 788
        kShareMaxWire = 832u,       // header + max payload + trailer
        kShareMaxCodeChars = 1700u  // worst-case Base32 + hyphens + NUL
    };

    // Composable preset masks for selective export/import.
    static const u32 kShareMaskCpu = (1u << kAreaCpu) | (1u << kAreaCpuTables);
    static const u32 kShareMaskCombo = (1u << kAreaComboTrainer);
    static const u32 kShareMaskLab = kShareMaskCpu | kShareMaskCombo | (1u << kAreaStageOptions)
                                     | (1u << kAreaCharacterRng) | (1u << kAreaFighterMechanics)
                                     | (1u << kAreaFighterKits);
    static const u32 kShareMaskVisuals = (1u << kAreaDisplay) | (1u << kAreaInfoHmn) | (1u << kAreaInfoCpu)
                                         | (1u << kAreaOsd) | (1u << kAreaOverlayHmn) | (1u << kAreaOverlayCpu)
                                         | (1u << kAreaTechInvis) | (1u << kAreaOsdPresets) | (1u << kAreaDrillOsds)
                                         | (1u << kAreaInputViewer);
    static const u32 kShareMaskAll = kAllAreas;

    enum ShareCodeResult {
        kShareOk = 0,
        kShareErrNull,
        kShareErrEmptyMask,
        kShareErrBufTooSmall,
        kShareErrBadChar,
        kShareErrBadPadding,
        kShareErrTruncated,
        kShareErrBadMagic,
        kShareErrUnsupportedVersion,
        kShareErrBadCrc,
        kShareErrBadRle,
        kShareErrBadPayload
    };

    struct ShareCodeInfo {
        u8 version;
        u8 areaCount;
        bool compressed;
        u32 areaMask;
        u32 wireBytes;
        u32 rawBytes;
    };

    struct ShareCodeStats {
        u32 codeMask;        // areas present in the share code
        u32 appliedMask;     // areas actually applied to settings
        u32 skippedMask;     // areas in code excluded by allowedMask or unknown
        u32 genMismatchMask; // allowed areas skipped due to generation mismatch
        u32 wireBytes;
        u32 rawBytes;
        u8 grownAreas;       // applied areas whose payload was shorter than current used
        bool compressed;
    };

    // CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF).
    inline u16 shareCrc16(const u8* data, u32 len)
    {
        u16 crc = 0xFFFFu;
        for (u32 i = 0u; i < len; i++)
        {
            crc ^= static_cast<u16>(static_cast<u16>(data[i]) << 8);
            for (int b = 0; b < 8; b++)
            {
                if ((crc & 0x8000u) != 0u)
                {
                    crc = static_cast<u16>((crc << 1) ^ 0x1021u);
                }
                else
                {
                    crc = static_cast<u16>(crc << 1);
                }
            }
        }
        return crc;
    }

    // Zero-run RLE: each 0x00 run of length 1..255 becomes {0x00, count};
    // non-zero bytes pass through verbatim. Returns encoded bytes, or 0 on overflow.
    inline u32 shareZeroRleEncode(const u8* in, u32 inLen, u8* out, u32 outCap)
    {
        if (in == NULL || out == NULL)
        {
            return 0u;
        }
        u32 ip = 0u;
        u32 op = 0u;
        while (ip < inLen)
        {
            if (in[ip] == 0u)
            {
                u32 run = 1u;
                while (ip + run < inLen && in[ip + run] == 0u && run < 255u)
                {
                    run++;
                }
                if (outCap - op < 2u)
                {
                    return 0u;
                }
                out[op++] = 0u;
                out[op++] = static_cast<u8>(run);
                ip += run;
            }
            else
            {
                if (op >= outCap)
                {
                    return 0u;
                }
                out[op++] = in[ip++];
            }
        }
        return op;
    }

    inline bool shareZeroRleDecode(const u8* in, u32 inLen, u8* out, u32 outCap, u32& outLen)
    {
        outLen = 0u;
        if (in == NULL || out == NULL)
        {
            return false;
        }
        u32 ip = 0u;
        u32 op = 0u;
        while (ip < inLen)
        {
            u8 b = in[ip++];
            if (b == 0u)
            {
                if (ip >= inLen)
                {
                    return false;
                }
                u32 run = in[ip++];
                if (run == 0u || run > outCap - op)
                {
                    return false;
                }
                memset(out + op, 0, run);
                op += run;
            }
            else
            {
                if (op >= outCap)
                {
                    return false;
                }
                out[op++] = b;
            }
        }
        outLen = op;
        return true;
    }

    inline int shareBase32Val(char ch)
    {
        if (ch >= '0' && ch <= '9')
        {
            return ch - '0';
        }
        if (ch >= 'a' && ch <= 'z')
        {
            ch = static_cast<char>(ch - 'a' + 'A');
        }
        if (ch == 'O')
        {
            return 0;
        }
        if (ch == 'I' || ch == 'L')
        {
            return 1;
        }
        if (ch >= 'A' && ch <= 'H')
        {
            return 10 + (ch - 'A');
        }
        if (ch == 'J' || ch == 'K')
        {
            return 18 + (ch - 'J');
        }
        if (ch == 'M' || ch == 'N')
        {
            return 20 + (ch - 'M');
        }
        if (ch >= 'P' && ch <= 'T')
        {
            return 22 + (ch - 'P');
        }
        if (ch >= 'V' && ch <= 'Z')
        {
            return 27 + (ch - 'V');
        }
        return -1;
    }

    // Encodes bytes as Crockford Base32 (uppercase, optional XXXX-XXXX hyphen grouping).
    // Returns string length excluding NUL, or 0 if buffer is too small or inputs invalid.
    static inline u32 shareBase32Encode(const u8* in, u32 inLen, char* out, u32 outCap, bool hyphenGroups = true)
    {
        static const char kAlpha[32] = {
            '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F',
            'G', 'H', 'J', 'K', 'M', 'N', 'P', 'Q', 'R', 'S', 'T', 'V', 'W', 'X', 'Y', 'Z'
        };
        if (in == NULL || out == NULL || inLen == 0u || outCap == 0u)
        {
            return 0u;
        }
        u32 acc = 0u;
        int bits = 0;
        u32 op = 0u;
        u32 emitted = 0u;
        for (u32 i = 0u; i < inLen; i++)
        {
            acc = (acc << 8) | in[i];
            bits += 8;
            while (bits >= 5)
            {
                bits -= 5;
                if (hyphenGroups && emitted > 0u && (emitted & 3u) == 0u)
                {
                    if (op + 1u >= outCap)
                    {
                        return 0u;
                    }
                    out[op++] = '-';
                }
                if (op + 1u >= outCap)
                {
                    return 0u;
                }
                out[op++] = kAlpha[(acc >> bits) & 0x1Fu];
                emitted++;
            }
        }
        if (bits > 0)
        {
            if (hyphenGroups && emitted > 0u && (emitted & 3u) == 0u)
            {
                if (op + 1u >= outCap)
                {
                    return 0u;
                }
                out[op++] = '-';
            }
            if (op + 1u >= outCap)
            {
                return 0u;
            }
            out[op++] = kAlpha[(acc << (5 - bits)) & 0x1Fu];
            emitted++;
        }
        out[op] = '\0';
        return op;
    }

    inline ShareCodeResult shareBase32Decode(const char* in, u8* out, u32 outCap, u32& outLen)
    {
        outLen = 0u;
        if (in == NULL || out == NULL)
        {
            return kShareErrNull;
        }
        u32 acc = 0u;
        int bits = 0;
        u32 op = 0u;
        for (const char* p = in; *p != '\0'; p++)
        {
            char c = *p;
            if (c == '-' || c == ' ' || c == '\t' || c == '\r' || c == '\n')
            {
                continue;
            }
            int v = shareBase32Val(c);
            if (v < 0)
            {
                return kShareErrBadChar;
            }
            acc = (acc << 5) | static_cast<u32>(v);
            bits += 5;
            if (bits >= 8)
            {
                bits -= 8;
                if (op >= outCap)
                {
                    return kShareErrBufTooSmall;
                }
                out[op++] = static_cast<u8>((acc >> bits) & 0xFFu);
            }
        }
        if (bits >= 5)
        {
            // A valid byte stream leaves 0..4 trailing zero bits after Base32 decode.
            return kShareErrBadPadding;
        }
        if (bits > 0 && (acc & ((1u << bits) - 1u)) != 0u)
        {
            return kShareErrBadPadding;
        }
        if (op == 0u)
        {
            return kShareErrTruncated;
        }
        outLen = op;
        return kShareOk;
    }

    inline u32 shareReadBe32(const u8* p)
    {
        return (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16)
               | (static_cast<u32>(p[2]) << 8) | static_cast<u32>(p[3]);
    }

    inline u16 shareReadBe16(const u8* p)
    {
        return static_cast<u16>((static_cast<u16>(p[0]) << 8) | static_cast<u16>(p[1]));
    }

    inline void shareWriteBe32(u8* p, u32 v)
    {
        p[0] = static_cast<u8>((v >> 24) & 0xFFu);
        p[1] = static_cast<u8>((v >> 16) & 0xFFu);
        p[2] = static_cast<u8>((v >> 8) & 0xFFu);
        p[3] = static_cast<u8>(v & 0xFFu);
    }

    inline void shareWriteBe16(u8* p, u16 v)
    {
        p[0] = static_cast<u8>((v >> 8) & 0xFFu);
        p[1] = static_cast<u8>(v & 0xFFu);
    }

    // Caller-owned scratch buffers (2,432 B). Allocate in Heaps::Network on Wii
    // (never on Brawl's thread stack) so encode/inspect/apply keep stack < 128 B.
    struct ShareCodeScratch {
        u8 raw[kShareMaxRaw];
        u8 rle[kShareMaxRaw];
        u8 wire[kShareMaxWire];
    };

    static inline bool shareHostIsLittleEndian()
    {
        const u16 probe = 1u;
        return *reinterpret_cast<const u8*>(&probe) == 1u;
    }

    inline void shareSwap16At(u8* buf, u16 len, u16 off)
    {
        if (static_cast<u32>(off) + 2u <= len)
        {
            u8 t = buf[off];
            buf[off] = buf[off + 1u];
            buf[off + 1u] = t;
        }
    }

    inline void shareSwap32At(u8* buf, u16 len, u16 off)
    {
        if (static_cast<u32>(off) + 4u <= len)
        {
            u8 t0 = buf[off];
            u8 t1 = buf[off + 1u];
            buf[off] = buf[off + 3u];
            buf[off + 1u] = buf[off + 2u];
            buf[off + 2u] = t1;
            buf[off + 3u] = t0;
        }
    }

    // Canonicalizes multi-byte Settings fields to big-endian on the wire so x86 host/web
    // tools and big-endian PowerPC Wii produce bit-for-bit identical share codes.
    inline void shareSwapAreaEndianIfLE(u8 id, u8* buf, u16 len)
    {
        if (!shareHostIsLittleEndian())
        {
            return;
        }
        switch (id)
        {
        case kAreaGeneral:
            shareSwap16At(buf, len, static_cast<u16>(offsetof(main::GeneralSettings, playerPercent)));
            break;
        case kAreaCpu:
            shareSwap16At(buf, len, static_cast<u16>(offsetof(main::CpuSettings, percent)));
            break;
        case kAreaComboTrainer:
            shareSwap16At(buf, len, static_cast<u16>(offsetof(main::ComboTrainerSettings, fixedDamage)));
            break;
        case kAreaFighterMechanics:
            shareSwap16At(buf, len, static_cast<u16>(offsetof(main::FighterMechanicsSettings, olimarColorMatAndMode)));
            shareSwap16At(buf, len, static_cast<u16>(offsetof(main::FighterMechanicsSettings, olimarStartLineup)));
            shareSwap16At(buf, len, static_cast<u16>(offsetof(main::FighterMechanicsSettings, olimarDpadPresets)));
            break;
        case kAreaOsdPresets:
            for (u16 i = 0u; i < main::kOsdCustomSlotCount; i++)
            {
                shareSwap32At(buf, len, static_cast<u16>(i * 4u));
            }
            break;
        case kAreaDrillOsds:
            for (u16 i = 0u; i < main::kDrillOsdSlotCount; i++)
            {
                u16 base = static_cast<u16>(i * sizeof(main::DrillOsdSlot));
                shareSwap32At(buf, len, base);
                shareSwap32At(buf, len, static_cast<u16>(base + 4u));
            }
            break;
        default:
            break;
        }
    }

    inline u8 shareClampU8(u8 v, u8 lo, u8 hi)
    {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    inline u16 shareClampU16(u16 v, u16 hi)
    {
        return v > hi ? hi : v;
    }

    // Clamps menu-bound Settings fields that main::sanitizeSettings() leaves to
    // ui::clampSettings(), so untrusted share codes can never inject out-of-range
    // menu indices even when applied outside the lab menu.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline void shareClampMenuSettings(main::Settings& s)
    {
        s.general.playerPercent = shareClampU16(s.general.playerPercent, 999u);
        s.general.lockPlayerPercent = shareClampU8(s.general.lockPlayerPercent, 0u, 1u);
        s.general.frameAdvance = shareClampU8(s.general.frameAdvance, 0u, 1u);
        s.general.ledgeHud = shareClampU8(s.general.ledgeHud, 0u, 1u);
        s.general.ledgeMaxFrames = shareClampU8(s.general.ledgeMaxFrames, 30u, 64u);
        s.general.ledgeGalint = shareClampU8(s.general.ledgeGalint, 0u, 1u);
        s.general.ledgePanel = shareClampU8(s.general.ledgePanel, 0u, 1u);
        s.general.cameraMode = shareClampU8(s.general.cameraMode, 0u, 2u);
        s.general.gameSpeed = shareClampU8(s.general.gameSpeed, 0u, 4u);
        s.general.moveStaling = shareClampU8(s.general.moveStaling, 0u, 1u);
        s.general.diDisplay = shareClampU8(s.general.diDisplay, 0u, 1u);
        s.general.playerInfiniteShields = shareClampU8(s.general.playerInfiniteShields, 0u, 2u);
        s.general.offlineVersus = shareClampU8(s.general.offlineVersus, 0u, 1u);

        s.controls.advanceButton = shareClampU8(s.controls.advanceButton, 0u, main::kAdvanceButtonCount - 1u);
        s.controls.advanceDelay = shareClampU8(s.controls.advanceDelay, 5u, 60u);
        s.controls.startOpensMenu = main::kDefaultStartOpensMenu;
        s.controls.dpadLeft = shareClampU8(s.controls.dpadLeft, 0u, 1u);
        s.controls.dpadRight = shareClampU8(s.controls.dpadRight, 0u, 1u);
        s.controls.rewindButton = shareClampU8(s.controls.rewindButton, 0u, main::kRewindButtonCount - 1u);
        s.controls.dpadUp = shareClampU8(s.controls.dpadUp, 0u, main::kUpCount - 1u);
        s.controls.dpadDown = shareClampU8(s.controls.dpadDown, 0u, main::kDownCount - 1u);
        s.controls.allowCodeMenu = shareClampU8(s.controls.allowCodeMenu, 0u, 1u);
        s.controls.drillSuccessSound = shareClampU8(s.controls.drillSuccessSound, 0u, game::kDrillSfxSuccessCount - 1u);
        s.controls.drillMissSound = shareClampU8(s.controls.drillMissSound, 0u, game::kDrillSfxMissCount - 1u);

#if TM_TEST_TELEMETRY
        s.display.debugOverlay = shareClampU8(s.display.debugOverlay, 0u, 1u);
#else
        s.display.debugOverlay = 0u;
#endif
        s.display.hud = shareClampU8(s.display.hud, 0u, main::kMatchHudModeCount - 1u);
        s.display.hitboxes = shareClampU8(s.display.hitboxes, 0u, 3u);
        s.display.models = shareClampU8(s.display.models, 0u, 3u);
        s.display.envCollision = shareClampU8(s.display.envCollision, 0u, 1u);
        s.display.stageModel = shareClampU8(s.display.stageModel, 0u, 1u);
        s.display.effects = shareClampU8(s.display.effects, 0u, 1u);
        s.display.inputViewer = shareClampU8(s.display.inputViewer, 0u, 3u);

        for (int side = 0; side < main::kSideCount; side++)
        {
            s.info[side].preset = shareClampU8(s.info[side].preset, 0u, 5u);
            s.info[side].size = shareClampU8(s.info[side].size, 0u, main::kInfoSizeCount - 1u);
            for (int r = 0; r < main::kInfoRows; r++)
            {
                s.info[side].rows[r] = shareClampU8(s.info[side].rows[r], 0u, ui::kInfoValueCount - 1u);
            }
            s.overlay[side].preset = shareClampU8(s.overlay[side].preset, 0u, 4u);
        }

        s.osd.position = shareClampU8(s.osd.position, 0u, 3u);
        s.osd.frameAdvantage = shareClampU8(s.osd.frameAdvantage, 0u, 1u);
        s.osd.frameAdvantageOnHit = shareClampU8(s.osd.frameAdvantageOnHit, 0u, 1u);
        s.osd.advantageTolerance = shareClampU8(s.osd.advantageTolerance, 0u, 5u);
        s.osd.wavedash = shareClampU8(s.osd.wavedash, 0u, 1u);
        s.osd.lCancel = shareClampU8(s.osd.lCancel, 0u, 1u);
        s.osd.actOos = shareClampU8(s.osd.actOos, 0u, 1u);
        s.osd.actOoLag = shareClampU8(s.osd.actOoLag, 0u, 1u);
        s.osd.jumpCancel = shareClampU8(s.osd.jumpCancel, 0u, 1u);
        s.osd.fastfall = shareClampU8(s.osd.fastfall, 0u, 1u);
        s.osd.comboCounter = shareClampU8(s.osd.comboCounter, 0u, 1u);
        s.osd.sdi = shareClampU8(s.osd.sdi, 0u, 1u);
        s.osd.ledgedashInfo = shareClampU8(s.osd.ledgedashInfo, 0u, 1u);
        s.osd.actOoHitstun = shareClampU8(s.osd.actOoHitstun, 0u, 1u);
        s.osd.actOoAirborne = shareClampU8(s.osd.actOoAirborne, 0u, 1u);
        s.osd.dashback = shareClampU8(s.osd.dashback, 0u, 1u);
        s.osd.powershield = shareClampU8(s.osd.powershield, 0u, 1u);
        s.osd.lockoutTimers = shareClampU8(s.osd.lockoutTimers, 0u, 1u);
        s.osd.boostGrab = shareClampU8(s.osd.boostGrab, 0u, 1u);
        s.osd.grabBreakout = shareClampU8(s.osd.grabBreakout, 0u, 1u);
        s.osd.itemThrow = shareClampU8(s.osd.itemThrow, 0u, 1u);
        s.osd.maxMessages = shareClampU8(s.osd.maxMessages, 1u, 6u);
        s.osd.bgColor = shareClampU8(s.osd.bgColor, 0u, main::kOsdBgColorCount - 1u);
        s.osd.bgAlpha = shareClampU8(s.osd.bgAlpha, 0u, main::kOsdAlphaMax);
        s.osd.infoBgColor = shareClampU8(s.osd.infoBgColor, 0u, main::kInfoBgColorCount - 1u);
        s.osd.infoBgAlpha = shareClampU8(s.osd.infoBgAlpha, 0u, main::kInfoAlphaCount - 1u);
        if (s.osd.timingBar >= main::kTimingBarCount)
        {
            s.osd.timingBar = main::kTimingBarOff;
        }
        s.osd.timingBar = shareClampU8(s.osd.timingBar, 0u, main::kTimingBarCount - 1u);
        s.osdPresets.rarOsd = shareClampU8(s.osdPresets.rarOsd, 0u, 1u);
        s.osdPresets.bReverseOsd = shareClampU8(s.osdPresets.bReverseOsd, 0u, 1u);
        s.stageOptions.ledgeGrabBox = shareClampU8(s.stageOptions.ledgeGrabBox, 0u, 3u);
        s.stageOptions.labItemChoice = shareClampU8(s.stageOptions.labItemChoice, 0u, 8u);
        s.stageOptions.labItemFuse = shareClampU8(s.stageOptions.labItemFuse, 0u, 1u);
        s.stageOptions.kirbyCopyHat = shareClampU8(s.stageOptions.kirbyCopyHat, 0u, main::kKirbyCopyCount - 1u);

        s.cpu.percent = shareClampU16(s.cpu.percent, 999u);
        s.cpu.lockPercent = shareClampU8(s.cpu.lockPercent, 0u, 1u);
        cpu::CpuOptions& o = s.cpu.options;
        u8 maxGround = cpu::actionCount(cpu::kListGround) > 0 ? static_cast<u8>(cpu::actionCount(cpu::kListGround) - 1) : 0u;
        u8 maxAir = cpu::actionCount(cpu::kListAir) > 0 ? static_cast<u8>(cpu::actionCount(cpu::kListAir) - 1) : 0u;
        u8 maxShield = cpu::actionCount(cpu::kListShield) > 0 ? static_cast<u8>(cpu::actionCount(cpu::kListShield) - 1) : 0u;
        o.control = shareClampU8(o.control, 0u, 1u);
        o.behavior = shareClampU8(o.behavior, 0u, 4u);
        o.sdiAmount = shareClampU8(o.sdiAmount, 0u, 7u);
        o.sdiDir = shareClampU8(o.sdiDir, 0u, 7u);
        o.counterGround = shareClampU8(o.counterGround, 0u, maxGround);
        o.counterAir = shareClampU8(o.counterAir, 0u, maxAir);
        o.counterShield = shareClampU8(o.counterShield, 0u, maxShield);
        o.counterDelay = shareClampU8(o.counterDelay, 0u, 30u);
        o.infiniteShields = shareClampU8(o.infiniteShields, 0u, 2u);
        o.shieldHealth = shareClampU8(o.shieldHealth, 0u, cpu::kShieldFull);
        o.intangible = shareClampU8(o.intangible, 0u, 2u);
        o.tech = shareClampU8(o.tech, 0u, cpu::kTechCount - 1u);
        o.getup = shareClampU8(o.getup, 0u, cpu::kGetupCount - 1u);
        o.asdi = shareClampU8(o.asdi, 0u, 6u);
        o.shieldAngle = shareClampU8(o.shieldAngle, 0u, 4u);
        o.grabEscape = shareClampU8(o.grabEscape, 0u, 3u);
        o.grabRelease = shareClampU8(o.grabRelease, 0u, 1u);
        o.controlledBy = shareClampU8(o.controlledBy, 0u, 4u);
        o.techSound = shareClampU8(o.techSound, 0u, 1u);
        o.techTrap = shareClampU8(o.techTrap, 0u, 2u);
        o.techLockout = shareClampU8(o.techLockout, 0u, 1u);
        o.missTechWait = shareClampU8(o.missTechWait, 0u, 100u);
        o.advHit = shareClampU8(o.advHit, 1u, cpu::kAdvancedHits);
        o.advLogic = shareClampU8(o.advLogic, 0u, 2u);
        o.advGround = shareClampU8(o.advGround, 0u, maxGround);
        o.advAir = shareClampU8(o.advAir, 0u, maxAir);
        o.advShield = shareClampU8(o.advShield, 0u, maxShield);
        o.advDelayGround = shareClampU8(o.advDelayGround, 0u, 99u);
        o.advDelayAir = shareClampU8(o.advDelayAir, 0u, 99u);
        o.advDelayShield = shareClampU8(o.advDelayShield, 0u, 99u);
        for (int i = 0; i < 4; i++)
        {
            o.techChance[i] = shareClampU8(o.techChance[i], 0u, 100u);
            o.getupChance[i] = shareClampU8(o.getupChance[i], 0u, 100u);
        }
        o.recovery = shareClampU8(o.recovery, 0u, cpu::kRecoveryCount - 1u);
        o.ledgeOption = shareClampU8(o.ledgeOption, 0u, cpu::kLedgeOptionCount - 1u);
        o.clatterEscape = shareClampU8(o.clatterEscape, 0u, 3u);
        o.adaptiveMode = shareClampU8(o.adaptiveMode, 0u, cpu::kAdaptiveModeCount - 1u);
        o.dualStickSdi = shareClampU8(o.dualStickSdi, 0u, 1u);
        o.autoLCancel = shareClampU8(o.autoLCancel, 0u, 1u);
        o.shfflTiming = shareClampU8(o.shfflTiming, 0u, cpu::kShfflTimingCount - 1u);
        o.multiReversal = shareClampU8(o.multiReversal, 0u, 1u);
        const u8 revMax[cpu::kRevTriggerCount] = {maxGround, maxShield, 4u, 5u};
        for (int tr = 0; tr < cpu::kRevTriggerCount; tr++)
        {
            o.revSlot2Action[tr] = shareClampU8(o.revSlot2Action[tr], 0u, revMax[tr]);
            o.revSlot2Delay[tr] = shareClampU8(o.revSlot2Delay[tr], 0u, 30u);
            o.revSlot2Weight[tr] = shareClampU8(o.revSlot2Weight[tr], 0u, 100u);
        }
        o.techTrackerOsd = shareClampU8(o.techTrackerOsd, 0u, 1u);

        s.recording.randomPercent[0] = shareClampU8(s.recording.randomPercent[0], 0u, savestate::kMaxRandomPercent);
        s.recording.randomPercent[1] = shareClampU8(s.recording.randomPercent[1], 0u, savestate::kMaxRandomPercent);
        s.recording.hmnMode = shareClampU8(s.recording.hmnMode, 0u, 3u);
        s.recording.hmnSlot = shareClampU8(s.recording.hmnSlot, 0u, 12u);
        s.recording.cpuMode = shareClampU8(s.recording.cpuMode, 0u, 4u);
        s.recording.cpuSlot = shareClampU8(s.recording.cpuSlot, 0u, 12u);
        s.recording.mirrored = shareClampU8(s.recording.mirrored, 0u, 2u);
        s.recording.cpuCounter = shareClampU8(s.recording.cpuCounter, 0u, 4u);
        s.recording.loop = shareClampU8(s.recording.loop, 0u, 1u);
        s.recording.autoRestore = shareClampU8(s.recording.autoRestore, 0u, 2u);
        s.recording.startPaused = shareClampU8(s.recording.startPaused, 0u, 1u);
        s.recording.takeover = shareClampU8(s.recording.takeover, 0u, 2u);
        s.recording.manageSide = shareClampU8(s.recording.manageSide, 0u, 1u);
        s.recording.manageSlot = shareClampU8(s.recording.manageSlot, 0u, 11u);
        s.recording.manageCopyTo = shareClampU8(s.recording.manageCopyTo, 0u, 11u);
        for (int i = 0; i < 6; i++)
        {
            s.recording.hmnChance[i] = shareClampU8(s.recording.hmnChance[i], 0u, 100u);
            s.recording.cpuChance[i] = shareClampU8(s.recording.cpuChance[i], 0u, 100u);
            s.recording.hmnChanceExt[i] = shareClampU8(s.recording.hmnChanceExt[i], 0u, 100u);
            s.recording.cpuChanceExt[i] = shareClampU8(s.recording.cpuChanceExt[i], 0u, 100u);
        }

        s.techInvis.delay = shareClampU8(s.techInvis.delay, 0u, 15u);
        s.characterRng.peachTurnip = shareClampU8(s.characterRng.peachTurnip, 0u, main::kPeachTurnipCount - 1u);
        s.characterRng.peachSmash = shareClampU8(s.characterRng.peachSmash, 0u, main::kPeachSmashCount - 1u);
        s.characterRng.gnwHammer = shareClampU8(s.characterRng.gnwHammer, 0u, main::kGnwHammerCount - 1u);
        s.characterRng.luigiMisfire = shareClampU8(s.characterRng.luigiMisfire, 0u, main::kLuigiMisfireCount - 1u);

        s.comboTrainer.enabled = shareClampU8(s.comboTrainer.enabled, 0u, 1u);
        s.comboTrainer.fixPosition = shareClampU8(s.comboTrainer.fixPosition, 0u, 1u);
        s.comboTrainer.randomizePosition = shareClampU8(s.comboTrainer.randomizePosition, 0u, 1u);
        s.comboTrainer.randOnGround = shareClampU8(s.comboTrainer.randOnGround, 0u, 1u);
        s.comboTrainer.randomizeDamage = shareClampU8(s.comboTrainer.randomizeDamage, 0u, 1u);
        s.comboTrainer.recoveryTrainer = shareClampU8(s.comboTrainer.recoveryTrainer, 0u, 1u);
        if (s.comboTrainer.comboTimerAdjustment < -60)
        {
            s.comboTrainer.comboTimerAdjustment = -60;
        }
        else if (s.comboTrainer.comboTimerAdjustment > 60)
        {
            s.comboTrainer.comboTimerAdjustment = 60;
        }
        s.comboTrainer.fixedDamage = shareClampU16(s.comboTrainer.fixedDamage, 999u);

        main::FighterMechanicsSettings& fm = s.fighterMechanics;
        fm.peachFloat = shareClampU8(fm.peachFloat, 0u, main::kMechToggleCount - 1u);
        fm.gnwBucket = shareClampU8(fm.gnwBucket, 0u, main::kGnwBucketCount - 1u);
        fm.samusCharge = shareClampU8(fm.samusCharge, 0u, main::kCharge3Count - 1u);
        fm.samusBeam = shareClampU8(fm.samusBeam, 0u, main::kSamusBeamCount - 1u);
        fm.samusAirBombs = shareClampU8(fm.samusAirBombs, 0u, main::kMechToggleCount - 1u);
        fm.mewtwoShadowBall = shareClampU8(fm.mewtwoShadowBall, 0u, main::kCharge3Count - 1u);
        fm.mewtwoHover = shareClampU8(fm.mewtwoHover, 0u, main::kMechToggleCount - 1u);
        fm.lucarioAura = shareClampU8(fm.lucarioAura, 0u, main::kLucarioAuraCount - 1u);
        fm.lucarioSphere = shareClampU8(fm.lucarioSphere, 0u, main::kCharge2Count - 1u);
        fm.warioWaft = shareClampU8(fm.warioWaft, 0u, main::kWarioWaftCount - 1u);
        fm.dkPunch = shareClampU8(fm.dkPunch, 0u, main::kCharge2Count - 1u);
        fm.ivysaurSolarbeam = shareClampU8(fm.ivysaurSolarbeam, 0u, main::kCharge3Count - 1u);
        fm.robAirBoosts = shareClampU8(fm.robAirBoosts, 0u, main::kMechToggleCount - 1u);
        fm.robGyro = shareClampU8(fm.robGyro, 0u, main::kCharge2Count - 1u);
        fm.robBeam = shareClampU8(fm.robBeam, 0u, main::kRobBeamCount - 1u);
        fm.lucasOffenseUp = shareClampU8(fm.lucasOffenseUp, 0u, main::kLucasOffenseCount - 1u);
        fm.squirtleWaterGun = shareClampU8(fm.squirtleWaterGun, 0u, main::kCharge2Count - 1u);
        fm.sheikNeedles = shareClampU8(fm.sheikNeedles, 0u, main::kSheikNeedlesCount - 1u);
        fm.dededeWaddle = shareClampU8(fm.dededeWaddle, 0u, main::kDededeWaddleCount - 1u);
        fm.snakeTranq = shareClampU8(fm.snakeTranq, 0u, main::kMechToggleCount - 1u);
        fm.snakeCypher = shareClampU8(fm.snakeCypher, 0u, main::kSnakeCypherCount - 1u);
        fm.ganonFloat = shareClampU8(fm.ganonFloat, 0u, main::kMechToggleCount - 1u);
        fm.nanaThrow = shareClampU8(fm.nanaThrow, 0u, main::kNanaThrowCount - 1u);
        fm.olimarPikmin = shareClampU8(fm.olimarPikmin, 0u, main::kOlimarPikminCount - 1u);
        fm.olimarMaturity = shareClampU8(fm.olimarMaturity, 0u, main::kOlimarGlobalMaturityCount - 1u);

        main::FighterKitsSettings& fk = s.fighterKits;
        fk.bowserFireball = shareClampU8(fk.bowserFireball, 0u, main::kBowserFireCount - 1u);
        fk.warioManWaft = shareClampU8(fk.warioManWaft, 0u, main::kWarioManWaftCount - 1u);
        fk.zssFlipJump = shareClampU8(fk.zssFlipJump, 0u, main::kMechToggleCount - 1u);
        fk.ikeQdCharge = shareClampU8(fk.ikeQdCharge, 0u, main::kIkeQdCount - 1u);
        fk.knucklesGlide = shareClampU8(fk.knucklesGlide, 0u, main::kMechToggleCount - 1u);
        fk.mkGlide = shareClampU8(fk.mkGlide, 0u, main::kMechToggleCount - 1u);
        fk.pitGlide = shareClampU8(fk.pitGlide, 0u, main::kMechToggleCount - 1u);
        fk.charizardGlide = shareClampU8(fk.charizardGlide, 0u, main::kMechToggleCount - 1u);
        fk.olimarShuffleOnReset = shareClampU8(fk.olimarShuffleOnReset, 0u, 1u);
        fk.icNanaState = shareClampU8(fk.icNanaState, 0u, main::kIcNanaStateCount - 1u);
        fk.icNanaOffset = shareClampU8(fk.icNanaOffset, 0u, main::kIcOffsetCount - 1u);
        fk.icNanaAi = shareClampU8(fk.icNanaAi, 0u, main::kIcAiCount - 1u);
        fk.luigiMisfirePower = shareClampU8(fk.luigiMisfirePower, 0u, main::kLuigiPowerCount - 1u);
        fk.luigiCyclone = shareClampU8(fk.luigiCyclone, 0u, main::kMechToggleCount - 1u);
        fk.gnwBucketPower = shareClampU8(fk.gnwBucketPower, 0u, main::kGnwPowerCount - 1u);
        fk.startHoldingItem = shareClampU8(fk.startHoldingItem, 0u, 1u);

        for (int h = 0; h < cpu::kAdvancedHits; h++)
        {
            s.cpuTables.hits[h].logic = shareClampU8(s.cpuTables.hits[h].logic, 0u, 2u);
            s.cpuTables.hits[h].action[0] = shareClampU8(s.cpuTables.hits[h].action[0], 0u, maxGround);
            s.cpuTables.hits[h].action[1] = shareClampU8(s.cpuTables.hits[h].action[1], 0u, maxAir);
            s.cpuTables.hits[h].action[2] = shareClampU8(s.cpuTables.hits[h].action[2], 0u, maxShield);
            for (int k = 0; k < 3; k++)
            {
                s.cpuTables.hits[h].delay[k] = shareClampU8(s.cpuTables.hits[h].delay[k], 0u, 99u);
            }
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Decodes wire text, verifies header, CRC-16, RLE stream, and every area frame.
    inline ShareCodeResult shareDecodeAndVerify(const char* code, ShareCodeScratch& scratch, ShareCodeInfo& info)
    {
        memset(&info, 0, sizeof(info));
        if (code == NULL)
        {
            return kShareErrNull;
        }
        u8* wire = scratch.wire;
        u8* rawOut = scratch.raw;
        u32 wireLen = 0u;
        ShareCodeResult dr = shareBase32Decode(code, wire, kShareMaxWire, wireLen);
        if (dr != kShareOk)
        {
            return dr;
        }
        if (wireLen < kShareHeaderBytes + kShareTrailerBytes)
        {
            return kShareErrTruncated;
        }
        if (wire[0] != kShareMagic)
        {
            return kShareErrBadMagic;
        }
        u8 verFlags = wire[1];
        u8 version = static_cast<u8>(verFlags & kShareVerMask);
        if (version != kShareVersion)
        {
            return kShareErrUnsupportedVersion;
        }
        if ((verFlags & static_cast<u8>(~(kShareVerMask | kShareFlagRle))) != 0u)
        {
            return kShareErrUnsupportedVersion;
        }
        u16 storedCrc = shareReadBe16(wire + wireLen - kShareTrailerBytes);
        u16 actualCrc = shareCrc16(wire, wireLen - kShareTrailerBytes);
        if (storedCrc != actualCrc)
        {
            return kShareErrBadCrc;
        }

        u32 headerMask = shareReadBe32(wire + 2u);
        if (headerMask == 0u || (headerMask & 1u) != 0u)
        {
            return kShareErrBadPayload;
        }
        bool compressed = (verFlags & kShareFlagRle) != 0u;
        const u8* pay = wire + kShareHeaderBytes;
        u32 payLen = wireLen - kShareHeaderBytes - kShareTrailerBytes;
        u32 rawLen = 0u;
        if (compressed)
        {
            if (!shareZeroRleDecode(pay, payLen, rawOut, kShareMaxRaw, rawLen))
            {
                return kShareErrBadRle;
            }
        }
        else
        {
            if (payLen > kShareMaxRaw)
            {
                return kShareErrBufTooSmall;
            }
            memcpy(rawOut, pay, payLen);
            rawLen = payLen;
        }

        // Validate area framing: strictly ascending valid ids [1..31], exact mask match, no truncation.
        u32 at = 0u;
        u32 seenMask = 0u;
        int prevId = 0;
        u8 areaCount = 0u;
        while (at < rawLen)
        {
            if (rawLen - at < kShareAreaHeaderBytes)
            {
                return kShareErrBadPayload;
            }
            u8 id = rawOut[at];
            u8 gen = rawOut[at + 1u];
            u8 len = rawOut[at + 2u];
            at += kShareAreaHeaderBytes;
            if (id < 1u || id > 31u || static_cast<int>(id) <= prevId || gen == 0u || len == 0u
                || len > rawLen - at)
            {
                return kShareErrBadPayload;
            }
            prevId = static_cast<int>(id);
            seenMask |= (1u << id);
            areaCount++;
            at += len;
        }
        if (at != rawLen || seenMask != headerMask || areaCount == 0u)
        {
            return kShareErrBadPayload;
        }

        info.version = version;
        info.areaCount = areaCount;
        info.compressed = compressed;
        info.areaMask = headerMask;
        info.wireBytes = wireLen;
        info.rawBytes = rawLen;
        return kShareOk;
    }

    // Encodes the selected areas (`areaMask & kAllAreas`) from `settings` into `outCode`.
    // Multi-byte Settings fields are canonicalized to big-endian on the wire.
    inline ShareCodeResult encodeShareCode(const main::Settings& settings, u32 areaMask, char* outCode, u32 outCap,
                                           ShareCodeScratch& scratch, ShareCodeStats* stats = NULL)
    {
        if (stats != NULL)
        {
            memset(stats, 0, sizeof(*stats));
        }
        if (outCode == NULL)
        {
            return kShareErrNull;
        }
        u32 mask = areaMask & kAllAreas;
        if (mask == 0u)
        {
            return kShareErrEmptyMask;
        }

        const u8* src = reinterpret_cast<const u8*>(&settings);
        u8* raw = scratch.raw;
        u32 rawLen = 0u;
        u32 encodedMask = 0u;
        for (int id = 1; id <= kAreaLast; id++)
        {
            u32 bit = areaBit(id);
            if ((mask & bit) == 0u)
            {
                continue;
            }
            u16 offset = 0u;
            u16 size = 0u;
            u8 gen = 0u;
            u16 used = 0u;
            if (!areaBounds(id, offset, size) || !areaMeta(id, gen, used) || used == 0u || used > 255u
                || used > size || static_cast<u32>(offset) + used > sizeof(main::Settings))
            {
                return kShareErrBadPayload;
            }
            if (kShareMaxRaw - rawLen < static_cast<u32>(kShareAreaHeaderBytes) + static_cast<u32>(used))
            {
                return kShareErrBufTooSmall;
            }
            raw[rawLen++] = static_cast<u8>(id);
            raw[rawLen++] = gen;
            raw[rawLen++] = static_cast<u8>(used);
            memcpy(raw + rawLen, src + offset, used);
            shareSwapAreaEndianIfLE(static_cast<u8>(id), raw + rawLen, used);
            rawLen += used;
            encodedMask |= bit;
        }
        if (encodedMask == 0u)
        {
            return kShareErrEmptyMask;
        }

        u8* rle = scratch.rle;
        u32 rleLen = shareZeroRleEncode(raw, rawLen, rle, kShareMaxRaw);
        bool useRle = (rleLen > 0u && rleLen < rawLen);
        const u8* pay = useRle ? rle : raw;
        u32 payLen = useRle ? rleLen : rawLen;

        u32 wireLen = kShareHeaderBytes + payLen + kShareTrailerBytes;
        if (wireLen > kShareMaxWire)
        {
            return kShareErrBufTooSmall;
        }
        u8* wire = scratch.wire;
        wire[0] = kShareMagic;
        wire[1] = static_cast<u8>(kShareVersion | (useRle ? kShareFlagRle : 0u));
        shareWriteBe32(wire + 2u, encodedMask);
        memcpy(wire + kShareHeaderBytes, pay, payLen);
        u16 crc = shareCrc16(wire, wireLen - kShareTrailerBytes);
        shareWriteBe16(wire + wireLen - kShareTrailerBytes, crc);

        u32 chars = shareBase32Encode(wire, wireLen, outCode, outCap, true);
        if (chars == 0u)
        {
            return kShareErrBufTooSmall;
        }
        if (stats != NULL)
        {
            stats->codeMask = encodedMask;
            stats->appliedMask = encodedMask;
            stats->wireBytes = wireLen;
            stats->rawBytes = rawLen;
            stats->compressed = useRle;
        }
        return kShareOk;
    }

    // Validates a share code and returns its header metadata without mutating Settings.
    inline ShareCodeResult inspectShareCode(const char* code, ShareCodeInfo& outInfo, ShareCodeScratch& scratch)
    {
        return shareDecodeAndVerify(code, scratch, outInfo);
    }

    // Atomically validates and applies only the areas in `allowedMask` to `settings`.
    // Excluded areas and areas with mismatched generations are left untouched.
    // On success, clamps all menu-bound fields and sanitizes via main::sanitizeSettings().
    inline ShareCodeResult applyShareCode(const char* code, main::Settings& settings, u32 allowedMask,
                                          ShareCodeScratch& scratch, ShareCodeStats* stats = NULL,
                                          const main::Settings* areaDefaults = NULL)
    {
        if (stats != NULL)
        {
            memset(stats, 0, sizeof(*stats));
        }
        ShareCodeInfo info;
        ShareCodeResult vr = shareDecodeAndVerify(code, scratch, info);
        if (vr != kShareOk)
        {
            return vr;
        }
        const u8* raw = scratch.raw;

        u8* dst = reinterpret_cast<u8*>(&settings);
        const u8* defBytes = areaDefaults != NULL ? reinterpret_cast<const u8*>(areaDefaults) : NULL;
        u32 appliedMask = 0u;
        u32 skippedMask = 0u;
        u32 genMismatchMask = 0u;
        u8 grownAreas = 0u;

        u32 at = 0u;
        while (at < info.rawBytes)
        {
            u8 id = raw[at];
            u8 gen = raw[at + 1u];
            u8 len = raw[at + 2u];
            const u8* data = raw + at + kShareAreaHeaderBytes;
            at += kShareAreaHeaderBytes + len;

            u32 bit = (1u << id);
            if ((allowedMask & bit) == 0u)
            {
                skippedMask |= bit;
                continue;
            }
            u16 offset = 0u;
            u16 size = 0u;
            u8 curGen = 0u;
            u16 curUsed = 0u;
            if (!areaBounds(id, offset, size) || !areaMeta(id, curGen, curUsed))
            {
                skippedMask |= bit;
                continue;
            }
            if (gen != curGen)
            {
                genMismatchMask |= bit;
                continue;
            }
            u16 copyLen = static_cast<u16>(len) < curUsed ? static_cast<u16>(len) : curUsed;
            if (static_cast<u16>(len) < curUsed)
            {
                if (defBytes != NULL)
                {
                    memcpy(dst + offset, defBytes + offset, curUsed);
                    // Put defaults in wire (big-endian) order before overlaying truncated wire bytes.
                    shareSwapAreaEndianIfLE(id, dst + offset, curUsed);
                }
                else
                {
                    memset(dst + offset, 0, curUsed);
                }
                memcpy(dst + offset, data, copyLen);
                shareSwapAreaEndianIfLE(id, dst + offset, curUsed);
                grownAreas++;
            }
            else
            {
                memcpy(dst + offset, data, copyLen);
                shareSwapAreaEndianIfLE(id, dst + offset, copyLen);
            }
            appliedMask |= bit;
        }

        if (appliedMask != 0u)
        {
            shareClampMenuSettings(settings);
            main::sanitizeSettings(settings);
        }
        if (stats != NULL)
        {
            stats->codeMask = info.areaMask;
            stats->appliedMask = appliedMask;
            stats->skippedMask = skippedMask;
            stats->genMismatchMask = genMismatchMask;
            stats->wireBytes = info.wireBytes;
            stats->rawBytes = info.rawBytes;
            stats->grownAreas = grownAreas;
            stats->compressed = info.compressed;
        }
        return kShareOk;
    }
}
}
