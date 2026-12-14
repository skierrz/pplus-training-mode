#pragma once

#include <cstdio>
#include <stddef.h>
#include <string.h>
#include <types.h>

#include "main/game/status_ids.h"
#include "main/ui/state_colors.h"
#include "shared/math_util.h"
#include "shared/version.h"

// Pure host-testable Dual-row Frame Meter ring buffer, state-class
// classifier, and compact label formatter (zero Brawl headers).
namespace tm {
namespace extra {
    enum {
        kFrameMeterLogCap = 8,
        kFrameMeterLabelSize = 10,
        kFrameMeterMaxFrames = 999,
        kFrameMeterDebugMagic = 0x544D414Cu, // "TMAL"
        kFrameMeterDebugVersion = 2,
        kFmMaxCells = 32,
        kFmCells16 = 32,
        kFmCells43 = 24
    };

    // Per-frame combat & movement phase for the dual frame strip.
    // Low 4 bits hold FrameStripCellKind; bit 7 (kFmXluBit) marks unactionable intangible
    // frames so the renderer draws a crisp 2.5px Ice-Aqua XLU top cap.
    enum FrameStripCellKind {
        kFmCellEmpty = 0,     // idle / actionable (dark trough)
        kFmCellStartup = 1,   // attack/grab startup / jumpsquat (Cobalt Sky-Blue)
        kFmCellActive = 2,    // active strike hitbox (Vivid Crimson Red)
        kFmCellRecovery = 3,  // unactionable lag / recovery / landing (Flat Matte Dead Ash-Slate)
        kFmCellStun = 4,      // hitstun / shieldstun / hitlag / grabbed (Hot Amber-Orange)
        kFmCellGap = 5,       // actionable advantage gap during exchange (Emerald Green)
        kFmCellGrab = 6,      // active grabbox / tether (Vivid Magenta-Purple)
        kFmCellGalint = 7,    // actionable + intangible / GALINT (Full Ice-Aqua)
        kFmCellLedge = 8,     // ledge hang (Neutral Stone Gray)
        kFmCellLedgeDrop = 9, // ledge drop / fall off ledge (Warm Sand)
        kFmCellDodge = 10,    // airdodge / evade (Indigo-Violet)
        kFmCellJump = 11,     // ledge jump (Emerald Green, synced with Ledgedash HUD)
        kFmCellKindCount
    };

    enum {
        kFmKindMask = 0x0Fu,
        kFmXluBit = 0x80u
    };

    struct FrameStripState {
        u8 cells[2][kFmMaxCells]; // ring buffer [0=P1, 1=CPU], oldest..newest via head
        u8 head;                   // next write index in 0..kFmMaxCells-1
        u8 filled;                 // 0..kFmMaxCells
        u8 sawActive[2];
        u8 fromLedge[2];           // 1 while executing a ledgedash sequence off ledge
        s16 prevStatus[2];
        s16 advantage;             // signed frame advantage (+ = P1 ahead, - = CPU ahead)
        u8 hasAdvantage;
        u8 activeExchange;
        s32 exchangeFrame;
        s32 actFrame[2];
        s32 lastFrame;
    };

    enum ActionStateClass {
        kStateNeutral = 0, // neutral / grounded movement
        kStateAttack,      // normals, aerials, specials, grabs/throws
        kStateDefense,     // shield, dodges, rolls, techs
        kStateHitstun,     // damage, hitstun, tumble, knockdown
        kStateLedgeAir,    // jumps, fall, ledge, teeter
        kStateClassCount
    };

    struct FrameMeterLogEntry {
        s16 status;
        s16 motionKind;
        u16 frames;
        u8 stateClass;
        u8 pad;
        char label[kFrameMeterLabelSize];
    };

    struct FrameMeterLogState {
        FrameMeterLogEntry entries[kFrameMeterLogCap];
        u8 head;  // index of oldest entry when count == kFrameMeterLogCap
        u8 count; // 0..kFrameMeterLogCap
        u8 activeTarget;
        u8 pad;
        u32 totalTransitions;
        s32 lastFrame;
    };

    // RAM debug block exposed for live Dolphin verification ("TMAL").
    // Preserves offsets 0x00..0xA7 verbatim for existing telemetry readers and
    // appends dual Frame Strip state at +0xA8.
    struct FrameMeterDebugBlock {
        u32 magic;            // 0x00 "TMAL"
        u32 version;          // 0x04 = 2
        u8 targetMode;        // 0x08 0=Off, 1=P1, 2=CPU
        u8 trackedSlot;       // 0x09 0xFF if none
        u8 count;             // 0x0A active ring count (0..8)
        u8 pad;               // 0x0B
        u32 totalTransitions; // 0x0C
        u32 drawCalls;        // 0x10
        s32 lastFrame;        // 0x14
        FrameMeterLogEntry entries[kFrameMeterLogCap]; // 0x18 chronological oldest..newest (8 * 18 = 144 bytes)
        s16 stripAdvantage;     // 0xA8 live / last frame advantage
        u8 stripHasAdvantage;   // 0xAA
        u8 stripVisibleCells;   // 0xAB 32 on 16:9, 24 on 4:3
        u8 stripRelocatedTop;   // 0xAC 1 when 3P/4P relocated to top-center
        u8 stripFilled;         // 0xAD 0..32
        u8 stripPad[2];         // 0xAE
        u8 stripCells[2][kFmMaxCells]; // 0xB0 chronological oldest..newest
    };
    TM_STATIC_ASSERT((kFrameMeterLogCap & (kFrameMeterLogCap - 1)) == 0 && (kFmMaxCells & (kFmMaxCells - 1)) == 0,
                     tm_frame_meter_pow2_caps);
    TM_STATIC_ASSERT(sizeof(FrameMeterLogEntry) == 18 && offsetof(FrameMeterDebugBlock, entries) == 0x18
                         && offsetof(FrameMeterDebugBlock, stripAdvantage) == 0xA8
                         && offsetof(FrameMeterDebugBlock, stripCells) == 0xB0
                         && sizeof(FrameMeterDebugBlock) == 0xF0,
                     tm_frame_meter_debug_block_abi);

    inline void frameStripReset(FrameStripState& s)
    {
        memset(&s, 0, sizeof(s));
        s.prevStatus[0] = -1;
        s.prevStatus[1] = -1;
        s.actFrame[0] = -1;
        s.actFrame[1] = -1;
        s.exchangeFrame = -1;
        s.lastFrame = -1;
    }

    inline u8 frameMeterClassify(int status, bool airborne);

    // True only when this fighter is a DEFENDER in hitstun, shieldstun, grab
    // capture (excluding Capture_Cut 0x40 and Capture_Jump 0x41 grab releases),
    // knockdown damage (Down_Damage 0x54, Down_Reflect_Lr 0x55), or victim
    // hitlag (never actionable Damage_Fall 0x49, grounded Down* 0x4A..0x53 with
    // hitstun == 0, or attacker hitlag on a 3rd/4th player).
    inline bool frameStripIsDefenderStun(int status, s16 hitstun, s16 shieldStun, u8 hitReceived, u8 shieldReceived)
    {
        bool stunStatus = status == game::kStatusGuardDamage
                          || (status >= 0x3D && status <= 0x3F)
                          || (status >= 0x42 && status <= 0x48)
                          || status == 0x54 || status == 0x55
                          || (status >= 0x56 && status <= 0x5F)
                          || (status >= 0x6E && status <= 0x70);
        return hitstun > 0 || shieldStun > 0 || hitReceived != 0 || shieldReceived != 0 || stunStatus;
    }

    inline bool frameStripIsLedgeStatus(int status)
    {
        return status == game::kStatusCliffCatchMove || status == game::kStatusCliffCatch
               || status == game::kStatusCliffWait;
    }

    inline bool frameStripIsDodgeStatus(int status)
    {
        return status >= game::kStatusEscape && status <= game::kStatusEscapeAir;
    }

    inline u8 frameStripCellKind(u8 raw)
    {
        return static_cast<u8>(raw & kFmKindMask);
    }

    inline bool frameStripCellHasXlu(u8 raw)
    {
        return (raw & kFmXluBit) != 0;
    }

    inline u8 frameStripClassifyCell(int status, bool actionable, bool activeHitbox, bool inStun, bool sawActive,
                              bool activeGrab = false, bool intangible = false, bool fromLedge = false)
    {
        if (status == game::kStatusStandby || status == game::kStatusDead)
        {
            return static_cast<u8>(kFmCellEmpty);
        }
        u8 xluFlag = intangible ? static_cast<u8>(kFmXluBit) : 0u;
        if (inStun)
        {
            return static_cast<u8>(kFmCellStun | xluFlag);
        }
        if (activeHitbox)
        {
            return static_cast<u8>(kFmCellActive | xluFlag);
        }
        if (activeGrab)
        {
            return static_cast<u8>(kFmCellGrab | xluFlag);
        }
        if (frameStripIsLedgeStatus(status))
        {
            return static_cast<u8>(kFmCellLedge | xluFlag);
        }
        if (frameStripIsDodgeStatus(status))
        {
            return static_cast<u8>(kFmCellDodge | xluFlag);
        }
        if (fromLedge
            && (status == game::kStatusFall || status == game::kStatusFallAerial
                || status == game::kStatusFallSpecial))
        {
            return static_cast<u8>(kFmCellLedgeDrop | xluFlag);
        }
        if (fromLedge && (status == game::kStatusJump || status == game::kStatusJumpAerial))
        {
            return static_cast<u8>(kFmCellJump | xluFlag);
        }
        if (!actionable)
        {
            u8 cls = frameMeterClassify(status, false);
            if ((cls == kStateAttack && !sawActive) || status == game::kStatusJumpSquat
                || status == game::kStatusGuardOn)
            {
                return static_cast<u8>(kFmCellStartup | xluFlag);
            }
            return static_cast<u8>(kFmCellRecovery | xluFlag);
        }
        return intangible ? static_cast<u8>(kFmCellGalint) : static_cast<u8>(kFmCellEmpty);
    }

    static inline u32 frameStripCellColor(u8 rawCell, u8 cbMode = 0)
    {
        // 6 distinct frame-state valence buckets (Startup Blue, Active Crimson/Magenta,
        // Stun Amber, Actionable/Gap Emerald, Galint Ice-Aqua, Unactionable Lag Matte Ash).
        static const u8 kMap[kFmCellKindCount] = {
            ui::kStateColorEmpty,      // kFmCellEmpty
            ui::kStateColorStartup,    // kFmCellStartup
            ui::kStateColorStrike,     // kFmCellActive
            ui::kStateColorLag,        // kFmCellRecovery (Flat Matte Dead Ash-Slate)
            ui::kStateColorStun,       // kFmCellStun (Hot Amber-Orange)
            ui::kStateColorActionable, // kFmCellGap (Emerald Green)
            ui::kStateColorGrab,       // kFmCellGrab (Vivid Magenta-Purple)
            ui::kStateColorGalint,     // kFmCellGalint (Bright Ice-Aqua)
            ui::kStateColorLag,        // kFmCellLedge (collapsed into neutral lag valence)
            ui::kStateColorLag,        // kFmCellLedgeDrop (collapsed into neutral lag valence)
            ui::kStateColorLag,        // kFmCellDodge (collapsed into neutral lag valence)
            ui::kStateColorActionable  // kFmCellJump (Emerald Green)
        };
        u8 kind = frameStripCellKind(rawCell);
        return ui::stateColor(kind < kFmCellKindCount ? kMap[kind] : static_cast<u8>(ui::kStateColorEmpty), cbMode);
    }

    inline u8 frameStripCellAt(const FrameStripState& s, int row, int chronoIdx)
    {
        if (row < 0 || row > 1 || chronoIdx < 0 || chronoIdx >= static_cast<int>(s.filled))
        {
            return kFmCellEmpty;
        }
        int start = s.filled < kFmMaxCells ? 0 : static_cast<int>(s.head);
        int idx = (start + chronoIdx) & (kFmMaxCells - 1);
        return s.cells[row][idx];
    }

    inline void frameStripUpdateLedgeTrack(u8& fromLedge, int status, bool actionable, bool ledgeEvent)
    {
        if (frameStripIsLedgeStatus(status) || ledgeEvent)
        {
            fromLedge = 1;
            return;
        }
        if (!fromLedge)
        {
            return;
        }
        bool keep = status == game::kStatusFall || status == game::kStatusFallAerial
                    || status == game::kStatusFallSpecial
                    || status == game::kStatusJump || status == game::kStatusJumpAerial
                    || frameStripIsDodgeStatus(status)
                    || status == game::kStatusLandingFallSpecial || status == game::kStatusLanding
                    || status == game::kStatusLandingLight;
        if (!keep || (actionable && status != game::kStatusFall && status != game::kStatusFallAerial
                      && status != game::kStatusFallSpecial
                      && status != game::kStatusJump && status != game::kStatusJumpAerial))
        {
            fromLedge = 0;
        }
    }

    // End-of-frame cell actionability for the frame strip.
    // tracker.cpp marks FighterFrame::actionable on frame 1 of an attack, grab,
    // or special entered from an actionable status so Frame Advantage and Act
    // Oo* detect frame-1 choices. For visual cell classification, those moves
    // are only actionable during their actual end-of-frame IASA window (outside
    // hitlag/hitstun), so frame 1 classifies as Startup instead of Empty.
    inline bool frameStripCellActionable(int status, bool airborne, u32 groups, u8 cancel, s16 hitlag, s16 hitstun,
                                  bool intraActionable)
    {
        bool move = (status >= game::kStatusAttack && status <= game::kStatusAttackAirFirst)
                    || (status >= game::kStatusCatch && status <= game::kStatusCatch + 2)
                    || (status >= game::kStatusSpecialN && status < game::kStatusFinal);
        if (!move)
        {
            return intraActionable;
        }
        if (hitlag > 0 || hitstun > 0)
        {
            return false;
        }
        u32 actionGroups = airborne ? game::kAirActionGroups : game::kGroundActionGroups;
        return (groups & actionGroups) != 0 || cancel != 0;
    }

    inline void frameStripPushDualFrame(FrameStripState& s, s32 frame, int st0, bool act0, bool hit0, bool stun0,
                                 int st1, bool act1, bool hit1, bool stun1,
                                 bool grab0 = false, bool xlu0 = false, bool ledgeEv0 = false,
                                 bool grab1 = false, bool xlu1 = false, bool ledgeEv1 = false,
                                 int cellAct0 = -1, int cellAct1 = -1)
    {
        if (frame <= s.lastFrame)
        {
            return;
        }
        s.lastFrame = frame;

        if (st0 != s.prevStatus[0])
        {
            s.sawActive[0] = 0;
            s.prevStatus[0] = static_cast<s16>(st0);
        }
        if (st1 != s.prevStatus[1])
        {
            s.sawActive[1] = 0;
            s.prevStatus[1] = static_cast<s16>(st1);
        }

        bool ca0 = cellAct0 < 0 ? act0 : (cellAct0 != 0);
        bool ca1 = cellAct1 < 0 ? act1 : (cellAct1 != 0);

        frameStripUpdateLedgeTrack(s.fromLedge[0], st0, ca0, ledgeEv0);
        frameStripUpdateLedgeTrack(s.fromLedge[1], st1, ca1, ledgeEv1);

        u8 c0 = frameStripClassifyCell(st0, ca0, hit0, stun0, s.sawActive[0] != 0, grab0, xlu0, s.fromLedge[0] != 0);
        u8 c1 = frameStripClassifyCell(st1, ca1, hit1, stun1, s.sawActive[1] != 0, grab1, xlu1, s.fromLedge[1] != 0);
        u8 k0 = frameStripCellKind(c0);
        u8 k1 = frameStripCellKind(c1);
        if (k0 == kFmCellActive || k0 == kFmCellGrab)
        {
            s.sawActive[0] = 1;
        }
        if (k1 == kFmCellActive || k1 == kFmCellGrab)
        {
            s.sawActive[1] = 1;
        }

        // Track exchange frame advantage (positive = P1 acts before CPU, negative = CPU acts first).
        if (stun0 || stun1)
        {
            if (!s.activeExchange || (stun0 && s.actFrame[0] >= 0) || (stun1 && s.actFrame[1] >= 0))
            {
                s.activeExchange = 1;
                s.exchangeFrame = frame;
                s.actFrame[0] = act0 ? frame : -1;
                s.actFrame[1] = act1 ? frame : -1;
            }
        }
        if (s.activeExchange)
        {
            if (frame < s.exchangeFrame || frame - s.exchangeFrame > 180)
            {
                s.activeExchange = 0;
            }
            else
            {
                if (s.actFrame[0] < 0 && act0)
                {
                    s.actFrame[0] = frame;
                }
                if (s.actFrame[1] < 0 && act1)
                {
                    s.actFrame[1] = frame;
                }
                if (s.actFrame[0] >= 0 && s.actFrame[1] >= 0)
                {
                    s32 diff = s.actFrame[1] - s.actFrame[0];
                    if (diff > -60 && diff < 60)
                    {
                        s.advantage = static_cast<s16>(diff);
                        s.hasAdvantage = 1;
                    }
                    s.activeExchange = 0;
                }
                else if (s.actFrame[0] >= 0 && !act1)
                {
                    s32 diff = frame - s.actFrame[0] + 1;
                    if (diff < 60)
                    {
                        s.advantage = static_cast<s16>(diff);
                        s.hasAdvantage = 1;
                        if (c0 == kFmCellEmpty)
                        {
                            c0 = kFmCellGap;
                        }
                    }
                    else
                    {
                        s.activeExchange = 0;
                    }
                }
                else if (s.actFrame[1] >= 0 && !act0)
                {
                    s32 diff = -(frame - s.actFrame[1] + 1);
                    if (diff > -60)
                    {
                        s.advantage = static_cast<s16>(diff);
                        s.hasAdvantage = 1;
                        if (c1 == kFmCellEmpty)
                        {
                            c1 = kFmCellGap;
                        }
                    }
                    else
                    {
                        s.activeExchange = 0;
                    }
                }
            }
        }

        s.cells[0][s.head] = c0;
        s.cells[1][s.head] = c1;
        s.head = static_cast<u8>((s.head + 1) & (kFmMaxCells - 1));
        if (s.filled < kFmMaxCells)
        {
            s.filled++;
        }
    }

    struct ActionPillPalette {
        u32 border;
        u32 fillTop;
        u32 fillBot;
        u32 text;
    };

    inline const ActionPillPalette& actionPillPalette(u8 stateClass)
    {
        static const ActionPillPalette kPal[kStateClassCount] = {
            {0x4CC2D8FFu, 0x1B5464EEu, 0x0F323CEEu, 0xEBF8FFFFu},
            {0xFF6B5EFFu, 0x8A2628EEu, 0x561418EEu, 0xFFF2EEFFu},
            {0x68B0FFFFu, 0x224B8AEEu, 0x122C54EEu, 0xECF6FFFFu},
            {0xFFBE44FFu, 0x8A5614EEu, 0x56340AEEu, 0xFFF8E0FFu},
            {0x52E29AFFu, 0x186446EEu, 0x0C3C2AEEu, 0xEBFFF4FFu}
        };
        return kPal[stateClass < kStateClassCount ? stateClass : 0];
    }

    inline void frameMeterLogReset(FrameMeterLogState& st)
    {
        memset(&st, 0, sizeof(st));
        st.lastFrame = -1;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline void frameMeterCopyLabel(char out[kFrameMeterLabelSize], const char* src, int maxLen = kFrameMeterLabelSize - 1)
    {
        if (src == NULL || src[0] == '\0')
        {
            out[0] = '-';
            out[1] = '\0';
            return;
        }
        int i = 0;
        for (; i < maxLen && src[i] != '\0'; i++)
        {
            out[i] = src[i];
        }
        out[i] = '\0';
    }

    // Classifies a Brawl/P+ fighter status into one of 5 visual pill classes.
    inline u8 frameMeterClassify(int status, bool airborne)
    {
        if ((status >= game::kStatusGuardOn && status <= game::kStatusEscapeAir)
            || (status >= 0x60 && status <= 0x64))
        {
            return kStateDefense;
        }
        if ((status >= 0x3D && status <= 0x5F) || (status >= 0x6E && status <= 0x70))
        {
            return kStateHitstun;
        }
        if ((status >= game::kStatusAttack && status <= 0x3C) || status >= game::kStatusSpecialN)
        {
            return kStateAttack;
        }
        if ((status >= game::kStatusJumpSquat && status <= 0x10)
            || status == game::kStatusLandingFallSpecial
            || (status >= 0x67 && status <= 0x6D)
            || (status >= 0x71 && status <= 0x7D)
            || airborne)
        {
            return kStateLedgeAir;
        }
        return kStateNeutral;
    }

    // Produces a crisp <= 7-char label for CRT readability from status + subaction name.
    static inline void frameMeterShortLabel(int status, const char* statusName, const char* motionName,
                                           char out[kFrameMeterLabelSize])
    {
        if (status == game::kStatusAttackAirFirst)
        {
            if (motionName != NULL && strncmp(motionName, "AttackAir", 9) == 0)
            {
                static const char kKeys[5] = {'F', 'B', 'N', 'H', 'L'};
                static const char kAir[5][5] = {"Fair", "Bair", "Nair", "Uair", "Dair"};
                char c = motionName[9];
                for (int i = 0; i < 5; i++)
                {
                    if (c == kKeys[i])
                    {
                        frameMeterCopyLabel(out, kAir[i]);
                        return;
                    }
                }
            }
            frameMeterCopyLabel(out, "AirAtk");
            return;
        }
        if (status >= game::kStatusSpecialN && status <= 0x115)
        {
            static const char kSpec[4][7] = {"Neut-B", "Side-B", "Up-B", "Down-B"};
            frameMeterCopyLabel(out, kSpec[status - game::kStatusSpecialN]);
            return;
        }
        if (status >= 0 && status <= 0x7B)
        {
            struct ByteRange {
                u8 lo;
                u8 hi;
                char name[7];
            };
            static const ByteRange kMap[] = {
                {0x00, 0x00, "Wait"},  {0x01, 0x02, "Walk"},  {0x03, 0x03, "Dash"},
                {0x04, 0x05, "Run"},   {0x06, 0x09, "Turn"},  {0x0A, 0x0A, "Jump"},
                {0x0B, 0x0B, "Jump"},  {0x0C, 0x0D, "DJump"}, {0x0E, 0x10, "Fall"},
                {0x11, 0x15, "Crouch"}, {0x16, 0x17, "Land"}, {0x18, 0x18, "LandA"},
                {0x19, 0x19, "LandS"}, {0x1A, 0x1C, "Shield"}, {0x1D, 0x1D, "ShStn"},
                {0x1E, 0x1E, "Dodge"}, {0x1F, 0x1F, "RollF"}, {0x20, 0x20, "RollB"},
                {0x21, 0x21, "ADodge"}, {0x24, 0x25, "Jab"},  {0x26, 0x26, "D-Atk"},
                {0x27, 0x27, "F-Tilt"}, {0x28, 0x28, "U-Tilt"}, {0x29, 0x29, "D-Tilt"},
                {0x2A, 0x2C, "F-Smsh"}, {0x2D, 0x2F, "D-Smsh"}, {0x30, 0x32, "U-Smsh"},
                {0x34, 0x3B, "Grab"},  {0x3C, 0x3C, "Throw"}, {0x3D, 0x42, "Grabd"},
                {0x43, 0x48, "Hitst"}, {0x49, 0x49, "Tumbl"}, {0x4A, 0x55, "Down"},
                {0x56, 0x5F, "Hitst"}, {0x60, 0x64, "Tech"},  {0x72, 0x72, "Pass"},
                {0x73, 0x7B, "Ledge"}
            };
            for (u32 i = 0; i < sizeof(kMap) / sizeof(kMap[0]); i++)
            {
                if (status >= kMap[i].lo && status <= kMap[i].hi)
                {
                    frameMeterCopyLabel(out, kMap[i].name);
                    return;
                }
            }
        }
        const char* fallback = (motionName != NULL && motionName[0] != '\0') ? motionName : statusName;
        if (fallback != NULL && fallback[0] != '\0')
        {
            frameMeterCopyLabel(out, fallback, 7);
            return;
        }
        snprintf(out, kFrameMeterLabelSize, "0x%02X", status & 0xFFFF);
    }

    inline const FrameMeterLogEntry* frameMeterLogAt(const FrameMeterLogState& st, int idx)
    {
        if (idx < 0 || idx >= static_cast<int>(st.count))
        {
            return NULL;
        }
        return &st.entries[(static_cast<int>(st.head) + idx) & (kFrameMeterLogCap - 1)];
    }

    inline void frameMeterLogPushFrame(FrameMeterLogState& st, s32 frame, int status, int motionKind, bool airborne,
                                   const char* statusName, const char* motionName)
    {
        if (frame <= st.lastFrame)
        {
            return;
        }
        st.lastFrame = frame;

        char label[kFrameMeterLabelSize];
        frameMeterShortLabel(status, statusName, motionName, label);
        u8 cls = frameMeterClassify(status, airborne);

        if (st.count > 0)
        {
            FrameMeterLogEntry& cur = st.entries[(static_cast<int>(st.head) + static_cast<int>(st.count) - 1)
                                             & (kFrameMeterLogCap - 1)];
            if (cur.status == static_cast<s16>(status) && strcmp(cur.label, label) == 0)
            {
                if (cur.frames < kFrameMeterMaxFrames)
                {
                    cur.frames++;
                }
                return;
            }
        }

        int slot;
        if (st.count < kFrameMeterLogCap)
        {
            slot = (static_cast<int>(st.head) + static_cast<int>(st.count)) & (kFrameMeterLogCap - 1);
            st.count++;
        }
        else
        {
            slot = static_cast<int>(st.head);
            st.head = static_cast<u8>((st.head + 1) & (kFrameMeterLogCap - 1));
        }

        FrameMeterLogEntry& dst = st.entries[slot];
        dst.status = static_cast<s16>(status);
        dst.motionKind = static_cast<s16>(motionKind);
        dst.frames = 1;
        dst.stateClass = cls;
        dst.pad = 0;
        memcpy(dst.label, label, sizeof(dst.label));
        st.totalTransitions++;
    }

    inline void frameMeterFormatPill(const FrameMeterLogEntry& e, char* out, u32 size)
    {
        snprintf(out, size, "%s %uf", e.label, static_cast<unsigned>(e.frames));
    }

    // Compact live Move Frame-Data Card latched per attack / grab / special / evade
    // from frame_data::FrameRecord + MotionInfo and rendered below the Frame Meter trough.
    struct MoveFrameCard {
        u8 valid;
        u8 startup;   // 1-indexed first active hitbox/grabbox frame (0 if none)
        u8 activeEnd; // 1-indexed last active hitbox/grabbox frame (0 if none)
        u8 isGrab;    // 1 if catch window instead of strike
        u8 iasa;      // 1-indexed first Allow Interrupt frame (0 if none)
        u8 xluStart;  // 1-indexed first body invuln/intang frame (0 if none)
        u8 xluEnd;    // 1-indexed last body invuln/intang frame (0 if none)
        u8 total;     // total animation frames (clamped 0..255)
        s16 status;
        s16 motionKind;
        char label[kFrameMeterLabelSize];
    };

    inline bool moveCardInterestingStatus(int status)
    {
        return (status >= 0x1E && status <= 0x21) // Dodge, RollF, RollB, AirDodge
               || (status >= 0x24 && status <= 0x3C) // Attacks, Aerials, Grabs, Throws
               || status >= 0x112; // Fighter Specials
    }

    inline u8 moveCardClampU8(int v)
    {
        if (v < 0) return 0u;
        if (v > 255) return 255u;
        return static_cast<u8>(v);
    }

    inline bool moveFrameCardLatch(MoveFrameCard& card, int status, int motionKind, const char* motionName,
                                   int animLength, int hitCount, const float* hitOn, const float* hitOff,
                                   const u8* hitKind, int bodyCount, const float* bodyOn, const float* bodyOff,
                                   float openTime)
    {
        bool hasHit = hitCount > 0 && hitOn != NULL && hitOff != NULL;
        bool hasBody = bodyCount > 0 && bodyOn != NULL && bodyOff != NULL;
        if (!moveCardInterestingStatus(status) && !hasHit && !hasBody)
        {
            return false;
        }
        if (card.valid != 0u && card.status == static_cast<s16>(status)
            && card.motionKind == static_cast<s16>(motionKind))
        {
            return false;
        }

        u8 startup = 0u;
        u8 activeEnd = 0u;
        u8 isGrab = 0u;
        for (int i = 0; hasHit && i < hitCount; i++)
        {
            int s = math::clampFloatToS32(hitOn[i] + 0.5f, 0, 254) + 1;
            int e = hitOff[i] >= 0.0f ? math::clampFloatToS32(hitOff[i] + 0.5f, 0, 255)
                                      : (animLength > 0 ? animLength : s);
            if (e < s) e = s;
            u8 su = moveCardClampU8(s);
            u8 eu = moveCardClampU8(e);
            if (startup == 0u || su < startup)
            {
                startup = su;
                isGrab = (hitKind != NULL && hitKind[i] == 1u) ? 1u : 0u;
            }
            if (eu > activeEnd)
            {
                activeEnd = eu;
            }
        }

        u8 xluStart = 0u;
        u8 xluEnd = 0u;
        for (int i = 0; hasBody && i < bodyCount; i++)
        {
            int s = math::clampFloatToS32(bodyOn[i] + 0.5f, 0, 254) + 1;
            int e = bodyOff[i] >= 0.0f ? math::clampFloatToS32(bodyOff[i] + 0.5f, 0, 255)
                                       : (animLength > 0 ? animLength : s);
            if (e < s) e = s;
            u8 su = moveCardClampU8(s);
            u8 eu = moveCardClampU8(e);
            if (xluStart == 0u || su < xluStart) xluStart = su;
            if (eu > xluEnd) xluEnd = eu;
        }

        u8 iasa = openTime >= 0.0f ? moveCardClampU8(math::clampFloatToS32(openTime + 0.5f, 0, 254) + 1) : 0u;
        u8 total = animLength > 0 ? moveCardClampU8(animLength) : 0u;
        if (startup == 0u && xluStart == 0u && iasa == 0u && total == 0u)
        {
            return false;
        }

        card.valid = 1u;
        card.startup = startup;
        card.activeEnd = activeEnd;
        card.isGrab = isGrab;
        card.iasa = iasa;
        card.xluStart = xluStart;
        card.xluEnd = xluEnd;
        card.total = total;
        card.status = static_cast<s16>(status);
        card.motionKind = static_cast<s16>(motionKind);
        frameMeterShortLabel(status, NULL, motionName, card.label);
        return true;
    }

    inline void formatMoveFrameCard(const MoveFrameCard& c, char* out, u32 size)
    {
        if (size == 0u)
        {
            return;
        }
        if (c.valid == 0u)
        {
            out[0] = '\0';
            return;
        }
        int n = snprintf(out, size, "%s", c.label);
        if (n < 0 || static_cast<u32>(n) >= size) return;
        if (c.startup > 0u)
        {
            int k = c.activeEnd > c.startup
                        ? snprintf(out + n, size - static_cast<u32>(n), c.isGrab ? "  Grab %u-%u" : "  Hit %u-%u",
                                   static_cast<unsigned>(c.startup), static_cast<unsigned>(c.activeEnd))
                        : snprintf(out + n, size - static_cast<u32>(n), c.isGrab ? "  Grab %u" : "  Hit %u",
                                   static_cast<unsigned>(c.startup));
            if (k > 0) n += k;
            if (static_cast<u32>(n) >= size) return;
        }
        if (c.xluStart > 0u)
        {
            int k = c.xluEnd > c.xluStart
                        ? snprintf(out + n, size - static_cast<u32>(n), "  XLU %u-%u",
                                   static_cast<unsigned>(c.xluStart), static_cast<unsigned>(c.xluEnd))
                        : snprintf(out + n, size - static_cast<u32>(n), "  XLU %u",
                                   static_cast<unsigned>(c.xluStart));
            if (k > 0) n += k;
            if (static_cast<u32>(n) >= size) return;
        }
        if (c.iasa > 0u)
        {
            int k = snprintf(out + n, size - static_cast<u32>(n), "  IASA %u", static_cast<unsigned>(c.iasa));
            if (k > 0) n += k;
            if (static_cast<u32>(n) >= size) return;
        }
        if (c.total > 0u)
        {
            snprintf(out + n, size - static_cast<u32>(n), "  Tot %u", static_cast<unsigned>(c.total));
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
