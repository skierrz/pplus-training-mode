#!/usr/bin/env python3
"""Generate Canonical Huffman + LZSS compressed src/main/game/status_names.cpp from readable names.

Usage:
  python scripts/gen_status_names.py          # regenerate status_names.cpp
  python scripts/gen_status_names.py --check  # verify file is up to date
"""
import pathlib
import sys

_SCRIPT_DIR = str(pathlib.Path(__file__).resolve().parent)
if _SCRIPT_DIR not in sys.path:
    sys.path.insert(0, _SCRIPT_DIR)

from gen_codec import check_or_write, decode_huff_lzss, encode_huff_lzss, format_u8_array

# Common status kinds 0x00-0x111 in the order of Fighter::Status::Kind
# (lib/BrawlHeaders ft/fighter.h) with underscores dropped.
COMMON_STATUS_NAMES = [
    "Wait", "Walk", "WalkBrake", "Dash", "Run", "RunBrake", "Turn", "TurnDash", "TurnRun", "TurnRunBrake",
    "JumpSquat", "Jump", "JumpAerial", "Fly", "Fall", "FallAerial", "FallSpecial", "Squat", "SquatWait",
    "SquatF", "SquatB", "SquatRv", "Landing", "LandingLight", "LandingAttackAir", "LandingFallSpecial",
    "GuardOn", "Guard", "GuardOff", "GuardDamage", "Escape", "EscapeF", "EscapeB", "EscapeAir",
    "ReboundStop", "Rebound", "Attack", "Attack100", "AttackDash", "AttackS3", "AttackHi3", "AttackLw3",
    "AttackS4Start", "AttackS4Hold", "AttackS4", "AttackLw4Start", "AttackLw4Hold", "AttackLw4",
    "AttackHi4Start", "AttackHi4Hold", "AttackHi4", "AttackAir", "Catch", "CatchPull", "CatchDash",
    "CatchDashPull", "CatchTurn", "CatchWait", "CatchAttack", "CatchCut", "Throw", "CapturePulled",
    "CaptureWait", "CaptureDamage", "CaptureCut", "CaptureJump", "CaptureThrown", "Damage", "DamageAir",
    "DamageFly", "DamageFlyRoll", "DamageFlyReflectLr", "DamageFlyReflectU", "DamageFall", "Down",
    "DownSpot", "DownContinue", "DownWait", "DownWaitContinue", "DownEat", "LayDown", "DownStand",
    "DownStandFb", "DownStandAttack", "DownDamage", "DownReflectLr", "ShieldBreakFly", "ShieldBreakFall",
    "ShieldBreakDown", "FuraFuraStand", "FuraFura", "FuraFuraEnd", "DamageSongStart", "DamageSong",
    "DamageSongEnd", "Bind", "Passive", "PassiveFb", "PassiveWall", "PassiveWallJump", "PassiveCeil",
    "StopWall", "StopCeil", "WallJump", "AttachWall", "AttachWallWait", "DetachWall", "DetachWallFall",
    "DetachWallJump", "TreadJump", "TreadDamage", "TreadDamageRv", "TreadDamageAir", "TreadFall", "Pass",
    "CliffCatchMove", "CliffCatch", "CliffWait", "CliffAttack", "CliffClimb", "CliffEscape", "CliffJump1",
    "CliffJump2", "CliffJump3", "Ottoto", "OttotoWait", "MissFoot", "AirLasso", "AirLassoReach",
    "AirLassoHang", "AirLassoRewind", "AirLassoFailure", "GlideStart", "Glide", "GlideLanding",
    "GlideAttack", "GlideEnd", "Slip", "SlipDown", "SlipTurn", "SlipDash", "SlipWait", "SlipStand",
    "SlipStandAttack", "SlipStandF", "SlipStandB", "LadderCatch", "LadderCatchEnd", "LadderWait",
    "LadderEnd", "ItemPickupLight", "ItemPickupHeavy", "ItemLiftWait", "ItemLiftTurn", "ItemLiftWalk",
    "ItemThrow", "ItemThrowDash", "ItemThrowHeavy", "ItemSwing", "ItemSwingS3", "ItemSwingS4Start",
    "ItemSwingS4", "ItemSwingS4Hold", "ItemSwingDash", "ItemShootWait", "ItemShootWalkF",
    "ItemShootWalkBrakeF", "ItemShootWalkB", "ItemShootWalkBrakeB", "ItemShootDashF", "ItemShootDashB",
    "ItemShootJumpSquat", "ItemShootJump", "ItemShootAir", "ItemShootLanding", "ItemScrewJump",
    "ItemScrewJumpAerial", "ItemScrewFall", "ItemAssistHoist", "SwimDive", "SwimRise", "SwimUp",
    "SwimWait", "Swim", "SwimEnd", "SwimTurn", "SwimJump", "SwimDrown", "SwimDrownOut", "Dead", "Rebirth",
    "GimmickDoor", "GimmickBarrel", "GimmickCatapult", "GimmickTruck", "GimmickSpring", "GimmickSpringJump",
    "GimmickSpringBack", "GimmickEaten", "Bury", "BuryWait", "BuryJump", "Ice", "IceJump",
    "BittenWarioStart", "BittenWario", "BittenWarioEnd", "ClungCaptain", "Swallowed", "SwallowedDrink",
    "SwallowedCapture", "SwallowedThrownStar", "SwallowedThrown", "SwallowedCanceled", "ClungDiddy",
    "ClungDamageDiddy", "ClungThrownDiddy", "ShoulderedDonkeyStart", "ShoulderedDonkey",
    "ShoulderedDonkeyThrown", "Warpstar", "WarpstarJump", "DragoonRide", "HammerWait", "HammerWalk",
    "HammerTurn", "HammerJumpSquat", "HammerJump", "HammerFall", "HammerLanding", "ClungGanon",
    "CatchedGanon", "CatchedAirGanon", "CatchedAirFallGanon", "CatchedAirEndGanon", "CaptureYoshi",
    "YoshiEgg", "LinkFinal", "KoopaDived", "MetaknightFinal", "PitFall", "ThrowKirby", "Big", "Small",
    "HeartSwap", "HeartSwapEnd", "AdvFollow", "IkeFinalDamageFly", "IkeFinalDamage", "IkeFinalDamageFall",
    "CaptureMasterhand", "FinalVisualAttackOther", "CaptainFinalStart", "CaptainFinalFuraFura",
    "CaptainFinalClash", "CaptainFinalEnd", "KirbyFinalDamageFly", "KirbyFinalDamageWait",
    "CaptureGokulin", "CaptureCutGokulin", "CaptureTaboo", "CaptureBucyulus", "CaptureCutBucyulus",
    "CapturePulledYoshi", "CaptureWaitYoshi", "CaptureDamageYoshi", "CaptureCutYoshi", "Standby", "Appeal",
    "SmashAppeal", "Entry", "Win", "Lose", "TestMotion",
]


def generate_cpp():
    assert len(COMMON_STATUS_NAMES) == 0x112
    for s in COMMON_STATUS_NAMES:
        for ch in s:
            b = ord(ch)
            if b < 0x20 or b >= 0x7F:
                raise ValueError(f"Non-printable ASCII byte {b:#x} in {s!r}")
    raw = b"".join(s.encode("ascii") + b"\x00" for s in COMMON_STATUS_NAMES)
    comp = encode_huff_lzss(raw)
    if decode_huff_lzss(comp, len(raw)) != raw:
        raise AssertionError("Huff+LZSS round-trip mismatch in status names")

    return f"""// Generated by scripts/gen_status_names.py - edit status names there.
#include "main/game/status_names.h"

#include <cstdio>

#include "extra/lz77_ascii.h"
#ifdef __MWERKS__
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#endif
#include "main/game/status_ids.h"

// Names of the common status kinds 0x00-0x111, in the order of
// Fighter::Status::Kind (lib/BrawlHeaders ft/fighter.h) with underscores
// dropped. Stored as Canonical Huffman + LZSS and decompressed once into Heaps::Network.
namespace tm {{
namespace game {{
    enum {{
        kRawBytes = {len(raw)},
        kCompBytes = {len(comp)}
    }};

    struct StatusNamesNet {{
        char text[kRawBytes];
        u16 offsets[kCommonStatusCount];
    }};

    // Compressed NUL-terminated status names ({len(comp)} B vs {len(raw)} B raw + 548 B offsets).
    static const u8 kNamesComp[kCompBytes] = {{
{format_u8_array(comp)}
    }};

    // Statuses from 0x112 are each fighter's own; the first five are shared
    // by every fighter (ProjectPunch's actions.h, MIT; see
    // THIRD_PARTY_NOTICES.md).
    static const char* const kSpecialNames[] = {{"SpecialN", "SpecialS", "SpecialHi", "SpecialLw", "Final"}};

#ifdef __MWERKS__
    static StatusNamesNet* s_net = NULL;
#else
    static StatusNamesNet s_hostNet;
    static StatusNamesNet* s_net = NULL;
#endif

    static bool populate(StatusNamesNet* net)
    {{
        if (net == NULL)
        {{
            return false;
        }}
        return extra::decompressHuffLzss(kNamesComp, net->text, kRawBytes)
               && extra::indexPackedStrings(net->text, kRawBytes, net->offsets, kCommonStatusCount);
    }}

#ifdef __MWERKS__
#pragma force_active on
#endif
    void statusNamesAttach()
    {{
#ifdef __MWERKS__
        statusNamesDetach();
        s_net = static_cast<StatusNamesNet*>(allocNetworkZero(static_cast<u32>(sizeof(StatusNamesNet))));
        if (!populate(s_net))
        {{
            statusNamesDetach();
        }}
#else
        if (s_net == NULL && populate(&s_hostNet))
        {{
            s_net = &s_hostNet;
        }}
#endif
    }}

    void statusNamesDetach()
    {{
#ifdef __MWERKS__
        freeNetworkSlot(reinterpret_cast<void**>(&s_net));
#else
        s_net = NULL;
#endif
    }}

    const char* statusName(int status)
    {{
        if (status >= 0 && status < kCommonStatusCount)
        {{
#ifndef __MWERKS__
            if (s_net == NULL)
            {{
                statusNamesAttach();
            }}
#endif
            return s_net != NULL ? (s_net->text + s_net->offsets[status]) : NULL;
        }}
        if (status >= kStatusSpecialN && status <= kStatusFinal)
        {{
            return kSpecialNames[status - kStatusSpecialN];
        }}
        return NULL;
    }}

    void statusText(int status, char* buf, u32 size)
    {{
        const char* name = statusName(status);
        if (name != NULL)
        {{
            snprintf(buf, size, "%s", name);
        }}
        else
        {{
            snprintf(buf, size, "0x%X", status);
        }}
    }}
#ifdef __MWERKS__
#pragma force_active reset
#endif
}}
}}
"""


def main():
    root = pathlib.Path(__file__).resolve().parent.parent
    out_path = root / "src" / "main" / "game" / "status_names.cpp"
    cpp = generate_cpp()
    return check_or_write(
        [(out_path, cpp)],
        check="--check" in sys.argv[1:],
        script_rel="scripts/gen_status_names.py",
        ok_msg="status_names: up to date",
        wrote_msg=f"wrote {out_path} ({len(cpp)} bytes)",
    )


if __name__ == "__main__":
    sys.exit(main())
