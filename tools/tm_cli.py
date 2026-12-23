#!/usr/bin/env python3
"""Project+ Training Mode Mod offline CLI toolkit (tm_cli.py).

Pure Python 3 standard-library tool for inspecting, encoding, validating,
and transforming P+ Training Mode artifacts:
  - share: Crockford Base32 Share Code codec + ISO/IEC 18004 QR generator
  - tmr:   Recording (.tmr v1/v2 RLE) inspector, editor, TAS compiler, DTM importer
  - sd:    SD card / sd.raw FAT16/FAT32 bests and settings inspector
  - pack:  .tmpack training pack creator, validator, and safe extractor
  - atk:   Attack Editor [ATKDIFF] Markdown & BrawlCrate checklist formatter
  - tms:   Persistent savestate (.tms TMSV v1) inspector & validator
  - brep:  Brawl Online (.brep) replay inspector & .tmr v2 moment extractor
"""

import argparse
import csv
import datetime
import hashlib
import io
import json
import math
import os
import re
import struct
import sys
import zipfile
import zlib


# =============================================================================
# Constants & P+ Lookup Tables
# =============================================================================

FNV1A_OFFSET = 0x811C9DC5
FNV1A_PRIME = 0x01000193

SETTINGS_MAGIC = 0x544D5346   # "TMSF"
SETTINGS_FORMAT = 1
SETTINGS_LAYOUT_V2 = 2
SETTINGS_FILE_CAP = 1024

BESTS_MAGIC = 0x544D4246      # "TMBF"
BESTS_FORMAT_V1 = 1
BESTS_FORMAT_V2 = 2
BESTS_CAP = 4096
BESTS_SLOTS = 32
BESTS_FIGHTERS = 56

RECORDING_MAGIC = 0x544D5246  # "TMRF"
RECORDING_FORMAT_V1 = 1
RECORDING_FORMAT_V2 = 2
RECORDING_MAX_FRAMES = 3600
RECORDING_PALETTE_SIZE = 256
RECORDING_SLOT_COUNT = 12
RECORDING_V1_SLOT_COUNT = 6
RECORDING_SLOT_SIDE_RLE = 0x80
RECORDING_INFO_FLAG_REPLAY_MOMENT = 0x01
RECORDING_TEMP_MAX = 0x30000  # 196,608 B Wii Network heap export/import cap
RECORDING_AREAS_MASK = (1 << 7) | (1 << 8) | (1 << 12)  # cpu, recording, cpu_tables

CHECKSUM_FROM = 16
FILE_HEADER_SIZE = 32

SHARE_MAGIC = 0x54            # 'T'
SHARE_VERSION = 1
SHARE_VER_MASK = 0x0F
SHARE_FLAG_RLE = 0x10
SHARE_HEADER_BYTES = 6
SHARE_TRAILER_BYTES = 2
SHARE_AREA_HEADER_BYTES = 3
SHARE_MAX_RAW = 800
SHARE_MAX_WIRE = 832

TMS_MAGIC = 0x544D5356        # "TMSV"
TMS_VERSION = 1
TMS_HEADER_BYTES = 128

CROCKFORD_ALPHABET = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"

# P+ canonical gmCharacterKind names (src/menu/names.cpp)
CHARACTER_NAMES = {
    0x00: "Mario",
    0x01: "Donkey Kong",
    0x02: "Link",
    0x03: "Samus",
    0x04: "Zero Suit Samus",
    0x05: "Yoshi",
    0x06: "Kirby",
    0x07: "Fox",
    0x08: "Pikachu",
    0x09: "Luigi",
    0x0A: "Captain Falcon",
    0x0B: "Ness",
    0x0C: "Bowser",
    0x0D: "Peach",
    0x0E: "Zelda",
    0x0F: "Sheik",
    0x10: "Ice Climbers",
    0x11: "Popo",
    0x12: "Nana",
    0x13: "Marth",
    0x14: "Mr. Game & Watch",
    0x15: "Falco",
    0x16: "Ganondorf",
    0x17: "Wario",
    0x18: "Meta Knight",
    0x19: "Pit",
    0x1A: "Olimar",
    0x1B: "Lucas",
    0x1C: "Diddy Kong",
    0x1D: "Charizard",
    0x1E: "Charizard",
    0x1F: "Squirtle",
    0x20: "Squirtle",
    0x21: "Ivysaur",
    0x22: "Ivysaur",
    0x23: "Dedede",
    0x24: "Lucario",
    0x25: "Ike",
    0x26: "R.O.B.",
    0x27: "Jigglypuff",
    0x28: "Toon Link",
    0x29: "Wolf",
    0x2A: "Snake",
    0x2B: "Sonic",
    0x2C: "Giga Bowser",
    0x2D: "Wario-Man",
    0x32: "Roy",
    0x33: "Mewtwo",
    0x35: "Knuckles",
}

# P+ base stage names by srStageKind (src/menu/names.cpp)
STAGE_NAMES = {
    0x01: "Battlefield",
    0x02: "Final Destination",
    0x03: "Delfino's Secret",
    0x04: "Luigi's Mansion",
    0x05: "Metal Cavern",
    0x06: "Bowser's Castle",
    0x07: "Kongo Jungle",
    0x08: "Rumble Falls",
    0x09: "Temple of Time",
    0x0B: "Norfair",
    0x0C: "Frigate Husk",
    0x0D: "Yoshi's Island",
    0x0E: "Halberd",
    0x13: "Lylat Cruise",
    0x14: "Saffron City",
    0x15: "Spear Pillar",
    0x16: "Port Town Aero Dive",
    0x17: "Infinite Glacier",
    0x18: "Flat Zone 2",
    0x19: "Castle Siege",
    0x1C: "Wario Land",
    0x1D: "Distant Planet",
    0x1E: "Skyworld",
    0x1F: "Fountain of Dreams",
    0x20: "Fourside",
    0x21: "Smashville",
    0x22: "Shadow Moses Island",
    0x23: "Green Hill Zone",
    0x24: "PictoChat",
    0x25: "Hanenbow",
    0x29: "Hyrule Temple",
    0x2A: "Yoshi's Story",
    0x2B: "Jungle Japes",
    0x2C: "Onett",
    0x2D: "Dream Land",
    0x2E: "Pokemon Stadium 2",
    0x2F: "Peach's Castle",
    0x30: "Corneria",
    0x31: "Big Blue",
    0x32: "Planet Zebes",
    0x33: "Hyrule Castle",
    0x35: "Stage Builder",
    0x37: "Training Room",
    0x40: "Dracula's Castle",
    0x41: "Mario Circuit",
    0x42: "Clock Town",
    0x43: "Sky Sanctuary Zone",
    0x44: "Dead Line",
    0x45: "Dinosaur Land",
    0x46: "Minecart Madness",
    0x47: "Golden Temple",
    0x48: "Bell Tower",
    0x49: "Ceres Space Colony",
    0x4A: "Cookie Country",
    0x4B: "Venus Lighthouse",
    0x4C: "Mushroom Kingdom",
    0x4D: "WarioWare, Inc.",
    0x4E: "Subspace",
    0x4F: "Rainbow Cruise",
    0x50: "Poke Floats",
    0x51: "Pirate Ship",
    0x52: "Venom",
}

# Drill & scenario personal best slots (src/shared/drill_session.h + src/menu/drill_list.cpp)
BEST_SLOT_NAMES = {
    1: "Ledgedash",
    2: "Wavedash / Waveland",
    3: "L-Cancel",
    4: "Float / Hover & DJC",
    5: "Powershield",
    6: "RAR",
    7: "DACUS",
    8: "B-Reverse / Wavebounce",
    9: "Cancel Practice: Endurance",
    10: "Movement Flow Course",
    11: "Situational Reaction Lab",
    12: "Universal Techchase Escape",
    13: "Universal Recovery Sweetspot",
    14: "CC / ASDI-Down",
    15: "Snake C4 Recovery",
    16: "Techchase",
    17: "Break the Targets!",
    18: "Max Combo",
    19: "Edgeguard",
    20: "Shield Drop",
    21: "Ledgetech",
    22: "Slide-Off",
    23: "Grab Defense / Throw DI",
    24: "SDI Training",
    25: "Break the Targets! (30s)",
    26: "Footstool",
    27: "Item Training",
    28: "Recovery Practice",
}

TMS_ENCODING_NAMES = {
    0: "Raw",
    1: "WordRLE",
    2: "DataDiffRLE",
}

TMS_MAX_CHUNKS = 8
TMS_MAX_PAYLOAD_BYTES = 16777216
TMS_FLAG_NAMES = (
    (1 << 0, "RLE"),
    (1 << 1, "DataDiff"),
    (1 << 2, "3P"),
    (1 << 3, "ReplayCursor"),
)


class CliError(Exception):
    """Structured error raised for user-facing failures."""


def character_name(kind):
    return CHARACTER_NAMES.get(kind, "Fighter %d" % kind)


def stage_name(kind):
    return STAGE_NAMES.get(kind, "Stage %d" % kind)


def resolve_character_id(value):
    s = str(value).strip()
    try:
        v = int(s, 0)
        if 0 <= v <= 255:
            return v
    except ValueError:
        pass
    low = s.lower()
    for cid, cname in CHARACTER_NAMES.items():
        if cname.lower() == low:
            return cid
    raise CliError("unknown character id or name: %r" % value)


def resolve_stage_id(value):
    s = str(value).strip()
    try:
        v = int(s, 0)
        if 0 <= v <= 0xFFFF:
            return v
    except ValueError:
        pass
    low = s.lower()
    for sid, sname in STAGE_NAMES.items():
        if sname.lower() == low:
            return sid
    raise CliError("unknown stage id or name: %r" % value)


def unpack_best_score(slot_id, raw_score):
    """Unpack stored u16 personal best value (BTT slots 17 & 25 store score / 100)."""
    if slot_id in (17, 25):
        return int(raw_score) * 100
    return int(raw_score)


def best_medal(slot_id, score):
    if score <= 0:
        return "None"
    if slot_id in (17, 25):  # Break the Targets score (unpacked display value)
        if score >= 1000:
            return "Gold"
        if score >= 500:
            return "Silver"
        if score >= 200:
            return "Bronze"
        return "Clear"
    if slot_id == 18:  # Max Combo
        if score >= 10:
            return "Gold"
        if score >= 6:
            return "Silver"
        if score >= 3:
            return "Bronze"
        return "Clear"
    # Streak drills & scenarios
    if score >= 20:
        return "Gold"
    if score >= 10:
        return "Silver"
    if score >= 5:
        return "Bronze"
    return "Clear"


# =============================================================================
# Core Checksum, Sequence & Codec Primitives
# =============================================================================

def fnv1a_32(data, seed=FNV1A_OFFSET):
    """32-bit FNV-1a checksum matching src/main/storage/file_io.cpp:checksum()."""
    h = seed & 0xFFFFFFFF
    for b in data:
        h = ((h ^ b) * FNV1A_PRIME) & 0xFFFFFFFF
    return h


def crc16_ccitt_false(data):
    """CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) matching share_code.h."""
    crc = 0xFFFF
    for b in data:
        crc ^= (b << 8)
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def crc32_ieee(data):
    """Standard IEEE 802.3 CRC-32."""
    return zlib.crc32(data) & 0xFFFFFFFF


def padded32(size):
    """Align byte length up to 32-byte SD write boundary."""
    return (size + 31) & ~31


def padded4(size):
    """Align byte length up to 4-byte boundary."""
    return (size + 3) & ~3


def next_sequence(seq):
    """Next dual-slot save sequence matching format.h:nextSequence()."""
    seq &= 0xFFFFFFFF
    return 1 if seq == 0xFFFFFFFF else seq + 1


def sequence_newer(a, b):
    """Serial-number comparison matching format.h:sequenceNewer()."""
    diff = (a - b) & 0xFFFFFFFF
    return 0 < diff < 0x80000000


def share_zero_rle_encode(data, max_out=SHARE_MAX_RAW):
    """Zero-run RLE matching share_code.h:shareZeroRleEncode().

    Returns encoded bytes, or None on overflow past max_out.
    """
    out = bytearray()
    n = len(data)
    i = 0
    while i < n:
        if data[i] == 0:
            run = 1
            while i + run < n and data[i + run] == 0 and run < 255:
                run += 1
            if max_out - len(out) < 2:
                return None
            out.append(0)
            out.append(run)
            i += run
        else:
            if len(out) >= max_out:
                return None
            out.append(data[i])
            i += 1
    return bytes(out)


def share_zero_rle_decode(data, max_out=SHARE_MAX_RAW):
    """Zero-run RLE decode matching share_code.h:shareZeroRleDecode()."""
    out = bytearray()
    n = len(data)
    i = 0
    while i < n:
        b = data[i]
        i += 1
        if b == 0:
            if i >= n:
                raise CliError("truncated zero-RLE run")
            run = data[i]
            i += 1
            if run == 0 or run > max_out - len(out):
                raise CliError("invalid zero-RLE run length %d" % run)
            out.extend(b"\x00" * run)
        else:
            if len(out) >= max_out:
                raise CliError("zero-RLE output overflow")
            out.append(b)
    return bytes(out)


def _crockford_val(ch):
    if "0" <= ch <= "9":
        return ord(ch) - ord("0")
    if "a" <= ch <= "z":
        ch = ch.upper()
    if ch == "O":
        return 0
    if ch in ("I", "L"):
        return 1
    if "A" <= ch <= "H":
        return 10 + (ord(ch) - ord("A"))
    if ch in ("J", "K"):
        return 18 + (ord(ch) - ord("J"))
    if ch in ("M", "N"):
        return 20 + (ord(ch) - ord("M"))
    if "P" <= ch <= "T":
        return 22 + (ord(ch) - ord("P"))
    if "V" <= ch <= "Z":
        return 27 + (ord(ch) - ord("V"))
    return -1


def crockford_b32_encode(data, hyphen_groups=True):
    """Crockford Base32 encoder matching share_code.h:shareBase32Encode()."""
    if not data:
        raise CliError("cannot encode empty byte stream")
    out = []
    acc = 0
    bits = 0
    emitted = 0
    for b in data:
        acc = (acc << 8) | b
        bits += 8
        while bits >= 5:
            bits -= 5
            if hyphen_groups and emitted > 0 and (emitted & 3) == 0:
                out.append("-")
            out.append(CROCKFORD_ALPHABET[(acc >> bits) & 0x1F])
            emitted += 1
    if bits > 0:
        if hyphen_groups and emitted > 0 and (emitted & 3) == 0:
            out.append("-")
        out.append(CROCKFORD_ALPHABET[(acc << (5 - bits)) & 0x1F])
    return "".join(out)


def crockford_b32_decode(text, max_out=SHARE_MAX_WIRE):
    """Crockford Base32 decoder matching share_code.h:shareBase32Decode()."""
    if text is None:
        raise CliError("share code is empty")
    out = bytearray()
    acc = 0
    bits = 0
    for ch in text:
        if ch in ("-", " ", "\t", "\r", "\n"):
            continue
        v = _crockford_val(ch)
        if v < 0:
            raise CliError("invalid Crockford Base32 character: %r" % ch)
        acc = (acc << 5) | v
        bits += 5
        if bits >= 8:
            bits -= 8
            if len(out) >= max_out:
                raise CliError("share code exceeds maximum wire length (%d B)" % max_out)
            out.append((acc >> bits) & 0xFF)
    if bits >= 5:
        raise CliError("invalid trailing Base32 padding (%d leftover bits)" % bits)
    if bits > 0 and (acc & ((1 << bits) - 1)) != 0:
        raise CliError("non-zero trailing Base32 padding bits")
    if not out:
        raise CliError("share code is empty or truncated")
    return bytes(out)


# =============================================================================
# Settings Feature Area Schema (src/main/storage/areas.cpp + src/main/settings.h)
# =============================================================================

# Field spec tuples: (name, offset, fmt, count)
# fmt is one of: 'B' (u8), 'b' (s8), 'H' (u16 BE), 'I' (u32 BE)
# If count == 1, value is scalar int; if count > 1, value is list of ints.
# Special structured fields are handled cleanly via custom codecs where needed.

AREA_DEFS = [
    {
        "id": 1,
        "name": "general",
        "gen": 1,
        "offset": 8,
        "used": 16,
        "size": 16,
        "fields": [
            ("playerPercent", 0, "H", 1),
            ("lockPlayerPercent", 2, "B", 1),
            ("frameAdvance", 3, "B", 1),
            ("ledgeHud", 4, "B", 1),
            ("ledgeMaxFrames", 5, "B", 1),
            ("ledgeGalint", 6, "B", 1),
            ("ledgePanel", 7, "B", 1),
            ("cameraMode", 8, "B", 1),
            ("gameSpeed", 9, "B", 1),
            ("moveStaling", 10, "B", 1),
            ("diDisplay", 11, "B", 1),
            ("playerInfiniteShields", 12, "B", 1),
            ("offlineVersus", 13, "B", 1),
            ("actionLog", 14, "B", 1),
            ("comboCounter", 15, "B", 1),
        ],
    },
    {
        "id": 2,
        "name": "controls",
        "gen": 1,
        "offset": 24,
        "used": 16,
        "size": 16,
        "fields": [
            ("advanceButton", 0, "B", 1),
            ("advanceDelay", 1, "B", 1),
            ("startOpensMenu", 2, "B", 1),
            ("dpadLeft", 3, "B", 1),
            ("dpadRight", 4, "B", 1),
            ("decrementButton", 5, "B", 1),
            ("dpadUp", 6, "B", 1),
            ("dpadDown", 7, "B", 1),
            ("allowCodeMenu", 8, "B", 1),
            ("menuStyle", 9, "B", 1),
            ("skipReadyGo", 10, "B", 1),
            ("replayTakeover", 11, "B", 1),
            ("drillSuccessSound", 12, "B", 1),
            ("drillMissSound", 13, "B", 1),
            ("hideShortReplays", 14, "B", 1),
            ("snapbackFilter", 15, "B", 1),
        ],
    },
    {
        "id": 3,
        "name": "display",
        "gen": 1,
        "offset": 40,
        "used": 16,
        "size": 16,
        "fields": [
            ("debugOverlay", 0, "B", 1),
            ("hud", 1, "B", 1),
            ("hitboxes", 2, "B", 1),
            ("models", 3, "B", 1),
            ("envCollision", 4, "B", 1),
            ("stageModel", 5, "B", 1),
            ("effects", 6, "B", 1),
            ("heatmap", 7, "B", 1),
            ("heatmapBounds", 8, "B", 1),
            ("heatmapOpacity", 9, "B", 1),
            ("heatmapColorFrames", 10, "B", 1),
            ("grabVisualizer", 11, "B", 1),
            ("inputViewer", 12, "B", 1),
            ("hitboxColorMode", 13, "B", 1),
            ("diVectorMode", 14, "B", 1),
            ("psaInspector", 15, "B", 1),
        ],
    },
    {
        "id": 4,
        "name": "info_hmn",
        "gen": 1,
        "offset": 56,
        "used": 10,
        "size": 16,
        "fields": [
            ("preset", 0, "B", 1),
            ("size", 1, "B", 1),
            ("rows", 2, "B", 8),
        ],
    },
    {
        "id": 5,
        "name": "info_cpu",
        "gen": 1,
        "offset": 72,
        "used": 10,
        "size": 16,
        "fields": [
            ("preset", 0, "B", 1),
            ("size", 1, "B", 1),
            ("rows", 2, "B", 8),
        ],
    },
    {
        "id": 6,
        "name": "osd",
        "gen": 1,
        "offset": 88,
        "used": 32,
        "size": 32,
        "fields": [
            ("position", 0, "B", 1),
            ("frameAdvantage", 1, "B", 1),
            ("frameAdvantageOnHit", 2, "B", 1),
            ("advantageTolerance", 3, "B", 1),
            ("wavedash", 4, "B", 1),
            ("lCancel", 5, "B", 1),
            ("actOos", 6, "B", 1),
            ("actOoLag", 7, "B", 1),
            ("jumpCancel", 8, "B", 1),
            ("fastfall", 9, "B", 1),
            ("comboCounter", 10, "B", 1),
            ("sdi", 11, "B", 1),
            ("ledgedashInfo", 12, "B", 1),
            ("actOoHitstun", 13, "B", 1),
            ("actOoAirborne", 14, "B", 1),
            ("dashback", 15, "B", 1),
            ("powershield", 16, "B", 1),
            ("lockoutTimers", 17, "B", 1),
            ("boostGrab", 18, "B", 1),
            ("grabBreakout", 19, "B", 1),
            ("itemThrow", 20, "B", 1),
            ("maxMessages", 21, "B", 1),
            ("bgColor", 22, "B", 1),
            ("bgAlpha", 23, "B", 1),
            ("menuAccent", 24, "B", 1),
            ("infoBgColor", 25, "B", 1),
            ("infoBgAlpha", 26, "B", 1),
            ("timingMeter", 27, "B", 1),
            ("preset", 28, "B", 1),
            ("techSparkle", 29, "B", 1),
            ("colorblindMode", 30, "B", 1),
            ("suggestedOsds", 31, "B", 1),
        ],
    },
    {
        "id": 7,
        "name": "cpu",
        "gen": 2,
        "offset": 120,
        "used": 64,
        "size": 64,
        "fields": [
            ("percent", 0, "H", 1),
            ("lockPercent", 2, "B", 1),
            ("control", 3, "B", 1),
            ("behavior", 4, "B", 1),
            ("tdi", 5, "B", 1),
            ("sdiAmount", 6, "B", 1),
            ("sdiDir", 7, "B", 1),
            ("counterGround", 8, "B", 1),
            ("counterAir", 9, "B", 1),
            ("counterShield", 10, "B", 1),
            ("counterDelay", 11, "B", 1),
            ("infiniteShields", 12, "B", 1),
            ("shieldHealth", 13, "B", 1),
            ("intangible", 14, "B", 1),
            ("tech", 15, "B", 1),
            ("getup", 16, "B", 1),
            ("techChance", 17, "B", 4),
            ("getupChance", 21, "B", 4),
            ("asdi", 25, "B", 1),
            ("shieldAngle", 26, "B", 1),
            ("grabEscape", 27, "B", 1),
            ("grabRelease", 28, "B", 1),
            ("controlledBy", 29, "B", 1),
            ("techSound", 30, "B", 1),
            ("techTrap", 31, "B", 1),
            ("techLockout", 32, "B", 1),
            ("missTechWait", 33, "B", 1),
            ("advHit", 34, "B", 1),
            ("advLogic", 35, "B", 1),
            ("advGround", 36, "B", 1),
            ("advAir", 37, "B", 1),
            ("advShield", 38, "B", 1),
            ("advDelayGround", 39, "B", 1),
            ("advDelayAir", 40, "B", 1),
            ("advDelayShield", 41, "B", 1),
            ("recovery", 42, "B", 1),
            ("ledgeOption", 43, "B", 1),
            ("clatterEscape", 44, "B", 1),
            ("adaptiveMode", 45, "B", 1),
            ("dualStickSdi", 46, "B", 1),
            ("autoLCancel", 47, "B", 1),
            ("shfflTiming", 48, "B", 1),
            ("multiReversal", 49, "B", 1),
            ("revSlot2Action", 50, "B", 4),
            ("revSlot2Delay", 54, "B", 4),
            ("revSlot2Weight", 58, "B", 4),
            ("techTrackerOsd", 62, "B", 1),
            ("shieldTiming", 63, "B", 1),
        ],
    },
    {
        "id": 8,
        "name": "recording",
        "gen": 1,
        "offset": 184,
        "used": 42,
        "size": 64,
        "fields": [
            ("randomPercent", 0, "B", 2),
            ("hmnMode", 2, "B", 1),
            ("hmnSlot", 3, "B", 1),
            ("cpuMode", 4, "B", 1),
            ("cpuSlot", 5, "B", 1),
            ("mirrored", 6, "B", 1),
            ("cpuCounter", 7, "B", 1),
            ("loop", 8, "B", 1),
            ("autoRestore", 9, "B", 1),
            ("startPaused", 10, "B", 1),
            ("takeover", 11, "B", 1),
            ("hmnChance", 12, "B", 6),
            ("cpuChance", 18, "B", 6),
            ("manageSide", 24, "B", 1),
            ("manageSlot", 25, "B", 1),
            ("manageCopyTo", 26, "B", 1),
            ("startOnFirstInput", 27, "B", 1),
            ("hmnChanceExt", 28, "B", 6),
            ("cpuChanceExt", 34, "B", 6),
            ("respawnAutoDrop", 40, "B", 1),
            ("savestateRng", 41, "B", 1),
        ],
    },
    {
        "id": 9,
        "name": "overlay_hmn",
        "gen": 1,
        "offset": 248,
        "used": 18,
        "size": 20,
        "fields": [
            ("preset", 0, "B", 1),
            ("groups", 1, "B", 17),
        ],
    },
    {
        "id": 10,
        "name": "overlay_cpu",
        "gen": 1,
        "offset": 268,
        "used": 18,
        "size": 20,
        "fields": [
            ("preset", 0, "B", 1),
            ("groups", 1, "B", 17),
        ],
    },
    {
        "id": 11,
        "name": "tech_invis",
        "gen": 1,
        "offset": 288,
        "used": 3,
        "size": 4,
        "fields": [
            ("mode", 0, "B", 1),
            ("delay", 1, "B", 1),
            ("preTechDrift", 2, "B", 1),
        ],
    },
    {
        "id": 12,
        "name": "cpu_tables",
        "gen": 2,
        "offset": 296,
        "used": 98,
        "size": 104,
        "fields": [
            ("ready", 0, "B", 1),
            ("hitsRaw", 1, "B", 70),
            ("poolReady", 71, "B", 1),
            ("poolBits", 72, "B", 24),
            ("customDiX", 96, "b", 1),
            ("customDiY", 97, "b", 1),
        ],
    },
    {
        "id": 13,
        "name": "character_rng",
        "gen": 1,
        "offset": 292,
        "used": 4,
        "size": 4,
        "fields": [
            ("peachTurnip", 0, "B", 1),
            ("peachSmash", 1, "B", 1),
            ("gnwHammer", 2, "B", 1),
            ("luigiMisfire", 3, "B", 1),
        ],
    },
    {
        "id": 14,
        "name": "stage_options",
        "gen": 1,
        "offset": 400,
        "used": 9,
        "size": 16,
        "fields": [
            ("hazards", 0, "B", 1),
            ("platformMode", 1, "B", 1),
            ("fodLeft", 2, "B", 1),
            ("fodRight", 3, "B", 1),
            ("wolfFlashGuide", 4, "B", 1),
            ("ledgeGrabBox", 5, "B", 1),
            ("labItemChoice", 6, "B", 1),
            ("labItemFuse", 7, "B", 1),
            ("kirbyCopyHat", 8, "B", 1),
        ],
    },
    {
        "id": 15,
        "name": "combo_trainer",
        "gen": 3,
        "offset": 416,
        "used": 16,
        "size": 16,
        "fields": [
            ("enabled", 0, "B", 1),
            ("resetTarget", 1, "B", 1),
            ("fixPosition", 2, "B", 1),
            ("randomizePosition", 3, "B", 1),
            ("randOnGround", 4, "B", 1),
            ("randomizeDamage", 5, "B", 1),
            ("recoveryTrainer", 6, "B", 1),
            ("comboTimerAdjustment", 7, "b", 1),
            ("fixedDamage", 8, "H", 1),
            ("enabledMeters", 10, "B", 1),
            ("fixedDamageMode", 11, "B", 1),
            ("resetDelay", 12, "B", 1),
            ("postHitstunEscape", 13, "B", 1),
            ("recoveryMixup", 14, "B", 1),
            ("meterNumbers", 15, "B", 1),
        ],
    },
    {
        "id": 16,
        "name": "fighter_mechanics",
        "gen": 1,
        "offset": 432,
        "used": 32,
        "size": 32,
        "fields": [
            ("peachFloat", 0, "B", 1),
            ("gnwBucket", 1, "B", 1),
            ("samusCharge", 2, "B", 1),
            ("samusBeam", 3, "B", 1),
            ("samusAirBombs", 4, "B", 1),
            ("mewtwoShadowBall", 5, "B", 1),
            ("mewtwoHover", 6, "B", 1),
            ("lucarioAura", 7, "B", 1),
            ("lucarioSphere", 8, "B", 1),
            ("warioWaft", 9, "B", 1),
            ("dkPunch", 10, "B", 1),
            ("ivysaurSolarbeam", 11, "B", 1),
            ("robAirBoosts", 12, "B", 1),
            ("robGyro", 13, "B", 1),
            ("robBeam", 14, "B", 1),
            ("lucasOffenseUp", 15, "B", 1),
            ("squirtleWaterGun", 16, "B", 1),
            ("sheikNeedles", 17, "B", 1),
            ("dededeWaddle", 18, "B", 1),
            ("snakeTranq", 19, "B", 1),
            ("snakeCypher", 20, "B", 1),
            ("ganonFloat", 21, "B", 1),
            ("reservedNanaThrow", 22, "B", 1),
            ("olimarPikmin", 23, "B", 1),
            ("olimarMaturity", 24, "B", 1),
            ("olimarPullAndWhistle", 25, "B", 1),
            ("olimarColorMatAndMode", 26, "H", 1),
            ("olimarStartLineup", 28, "H", 1),
            ("olimarDpadPresets", 30, "H", 1),
        ],
    },
    {
        "id": 17,
        "name": "osd_presets",
        "gen": 1,
        "offset": 464,
        "used": 16,
        "size": 16,
        "fields": [
            ("customMask", 0, "I", 3),
            ("techSparkleStyle", 12, "B", 1),
            ("rarOsd", 13, "B", 1),
            ("bReverseOsd", 14, "B", 1),
            ("flags", 15, "B", 1),
        ],
    },
    {
        "id": 18,
        "name": "drill_osds",
        "gen": 1,
        "offset": 480,
        "used": 224,
        "size": 224,
        "fields": [
            ("slotsFlat", 0, "I", 56),
        ],
    },
    {
        "id": 19,
        "name": "input_viewer",
        "gen": 1,
        "offset": 704,
        "used": 8,
        "size": 8,
        "fields": [
            ("mode", 0, "B", 1),
            ("labels", 1, "B", 1),
            ("moveFrameData", 2, "B", 1),
            ("hitboxArrows", 3, "B", 1),
            ("fighterTechOverlay", 4, "B", 1),
            ("threatRange", 5, "B", 1),
            ("antiCrutch", 6, "B", 1),
            ("threatTrigger", 7, "B", 1),
        ],
    },
    {
        "id": 20,
        "name": "fighter_kits",
        "gen": 1,
        "offset": 712,
        "used": 16,
        "size": 16,
        "fields": [
            ("bowserFireball", 0, "B", 1),
            ("warioManWaft", 1, "B", 1),
            ("zssFlipJump", 2, "B", 1),
            ("ikeQdCharge", 3, "B", 1),
            ("knucklesGlide", 4, "B", 1),
            ("mkGlide", 5, "B", 1),
            ("pitGlide", 6, "B", 1),
            ("charizardGlide", 7, "B", 1),
            ("olimarShuffleOnReset", 8, "B", 1),
            ("icNanaState", 9, "B", 1),
            ("icNanaOffset", 10, "B", 1),
            ("icNanaAi", 11, "B", 1),
            ("luigiMisfirePower", 12, "B", 1),
            ("luigiCyclone", 13, "B", 1),
            ("gnwBucketPower", 14, "B", 1),
            ("startHoldingItem", 15, "B", 1),
        ],
    },
    {
        "id": 21,
        "name": "replay_controls",
        "gen": 1,
        "offset": 728,
        "used": 10,
        "size": 12,
        "fields": [
            ("tag", 0, "H", 5),
        ],
    },
    {
        "id": 22,
        "name": "input_history",
        "gen": 1,
        "offset": 740,
        "used": 2,
        "size": 4,
        "fields": [
            ("mode", 0, "B", 1),
            ("bg", 1, "B", 1),
        ],
    },
]

AREA_BY_ID = {a["id"]: a for a in AREA_DEFS}
AREA_BY_NAME = {a["name"]: a for a in AREA_DEFS}

ALL_AREAS_MASK = 0x7FFFFE
SHARE_PRESET_MASKS = {
    "all": ALL_AREAS_MASK,
    "lab": (1 << 7) | (1 << 12) | (1 << 15) | (1 << 14) | (1 << 13) | (1 << 16) | (1 << 20),
    "visuals": (
        (1 << 3) | (1 << 4) | (1 << 5) | (1 << 6) | (1 << 9)
        | (1 << 10) | (1 << 11) | (1 << 17) | (1 << 18) | (1 << 19) | (1 << 22)
    ),
    "cpu_all": (1 << 7) | (1 << 12),
    "combo": (1 << 15),
}

_FMT_SIZE = {"B": 1, "b": 1, "H": 2, "I": 4}


def parse_area_mask(spec):
    """Parse comma-separated area names, preset names, or numeric IDs into a bitmask."""
    if spec is None or spec.strip() == "":
        return ALL_AREAS_MASK
    mask = 0
    for raw_tok in spec.split(","):
        tok = raw_tok.strip().lower().replace("-", "_")
        if not tok:
            continue
        if tok in SHARE_PRESET_MASKS:
            mask |= SHARE_PRESET_MASKS[tok]
            continue
        if tok in AREA_BY_NAME:
            mask |= (1 << AREA_BY_NAME[tok]["id"])
            continue
        try:
            aid = int(tok, 0)
        except ValueError:
            raise CliError("unknown area or preset: %r" % raw_tok.strip())
        if aid < 1 or aid > 31:
            raise CliError("area id out of range (1..31): %d" % aid)
        mask |= (1 << aid)
    if mask == 0:
        raise CliError("area selection produced an empty mask")
    return mask


def mask_to_area_names(mask):
    names = []
    for aid in range(1, 32):
        if mask & (1 << aid):
            names.append(AREA_BY_ID[aid]["name"] if aid in AREA_BY_ID else "area_%d" % aid)
    return names


def decode_area_fields(area_id, payload):
    """Decode known big-endian Settings area payload into a field dictionary."""
    defn = AREA_BY_ID.get(area_id)
    if defn is None:
        return {}
    out = {}
    n = len(payload)
    for fname, off, fmt, count in defn["fields"]:
        esz = _FMT_SIZE[fmt]
        need = off + esz * count
        if need > n:
            continue
        if count == 1:
            val = struct.unpack_from(">" + fmt, payload, off)[0]
            out[fname] = val
        else:
            vals = list(struct.unpack_from(">%d%s" % (count, fmt), payload, off))
            out[fname] = vals
    # Provide ergonomic structured views for cpu_tables and drill_osds
    if area_id == 12 and "hitsRaw" in out:
        raw_hits = out["hitsRaw"]
        hits = []
        for idx in range(10):
            base = idx * 7
            hits.append({
                "logic": raw_hits[base],
                "action": raw_hits[base + 1:base + 4],
                "delay": raw_hits[base + 4:base + 7],
            })
        out["hits"] = hits
        del out["hitsRaw"]
    if area_id == 18 and "slotsFlat" in out:
        flat = out["slotsFlat"]
        slots = []
        for idx in range(28):
            slots.append({"addedMask": flat[idx * 2], "mutedMask": flat[idx * 2 + 1]})
        out["slots"] = slots
        del out["slotsFlat"]
    return out


def encode_area_fields(area_id, fields, base_bytes=None):
    """Encode a field dictionary into big-endian bytes for a known Settings area."""
    defn = AREA_BY_ID.get(area_id)
    if defn is None:
        raise CliError("cannot encode fields for unknown area id %d" % area_id)
    buf = bytearray(defn["used"])
    if base_bytes is not None:
        take = min(len(base_bytes), defn["used"])
        buf[:take] = base_bytes[:take]
    work = dict(fields)
    if area_id == 12 and "hits" in work and "hitsRaw" not in work:
        raw_hits = []
        hits = work["hits"]
        for idx in range(10):
            h = hits[idx] if idx < len(hits) else {}
            logic = int(h.get("logic", 0)) & 0xFF
            act = list(h.get("action", [0, 0, 0]))
            dly = list(h.get("delay", [0, 0, 0]))
            act = [(int(act[k]) if k < len(act) else 0) & 0xFF for k in range(3)]
            dly = [(int(dly[k]) if k < len(dly) else 0) & 0xFF for k in range(3)]
            raw_hits.append(logic)
            raw_hits.extend(act)
            raw_hits.extend(dly)
        work["hitsRaw"] = raw_hits
    if area_id == 18 and "slots" in work and "slotsFlat" not in work:
        flat = []
        slots = work["slots"]
        for idx in range(28):
            sl = slots[idx] if idx < len(slots) else {}
            flat.append(int(sl.get("addedMask", 0)) & 0xFFFFFFFF)
            flat.append(int(sl.get("mutedMask", 0)) & 0xFFFFFFFF)
        work["slotsFlat"] = flat

    for fname, off, fmt, count in defn["fields"]:
        if fname not in work:
            continue
        val = work[fname]
        if count == 1:
            struct.pack_into(">" + fmt, buf, off, int(val))
        else:
            if not isinstance(val, (list, tuple)) or len(val) != count:
                raise CliError("area %s field %s expects %d items" % (defn["name"], fname, count))
            struct.pack_into(">%d%s" % (count, fmt), buf, off, *[int(x) for x in val])
    return bytes(buf)


# =============================================================================
# Common Storage File Header & Settings Binary Codec (TMSF)
# =============================================================================

FILE_HEADER_STRUCT = struct.Struct(">IHHIII12s")
AREA_ENTRY_STRUCT = struct.Struct(">BBHI")
SETTINGS_HEAD_STRUCT = struct.Struct(">HHI")


def parse_file_header(data, expected_magic):
    if len(data) < FILE_HEADER_SIZE:
        raise CliError("file truncated (%d B < 32 B header)" % len(data))
    magic, fmt, header_size, size, stored_sum, seq, reserved = FILE_HEADER_STRUCT.unpack_from(data, 0)
    if magic != expected_magic:
        raise CliError(
            "bad magic: expected 0x%08X (%s), got 0x%08X"
            % (expected_magic, expected_magic.to_bytes(4, "big").decode("ascii", "replace"), magic)
        )
    if header_size < FILE_HEADER_SIZE or size < header_size:
        raise CliError("invalid headerSize (%d) or logical size (%d)" % (header_size, size))
    if len(data) < size:
        raise CliError("file truncated: header says %d B, file has %d B" % (size, len(data)))
    actual_sum = fnv1a_32(data[CHECKSUM_FROM:size])
    if actual_sum != stored_sum:
        raise CliError(
            "checksum mismatch (FNV-1a): header=0x%08X, actual=0x%08X" % (stored_sum, actual_sum)
        )
    return {
        "magic": magic,
        "magicText": magic.to_bytes(4, "big").decode("ascii", "replace"),
        "format": fmt,
        "headerSize": header_size,
        "size": size,
        "fileBytes": len(data),
        "checksum": stored_sum,
        "checksumOk": True,
        "sequence": seq,
        "reservedZero": all(b == 0 for b in reserved),
    }


def parse_area_table(data, size, table_offset, area_count):
    if area_count > 31:
        raise CliError("area count %d exceeds kMaxAreas (31)" % area_count)
    table_end = table_offset + area_count * AREA_ENTRY_STRUCT.size
    if table_offset > size or table_end > size:
        raise CliError("area table exceeds logical file size (%d > %d)" % (table_end, size))
    areas = []
    for i in range(area_count):
        aid, gen, used, off = AREA_ENTRY_STRUCT.unpack_from(
            data, table_offset + i * AREA_ENTRY_STRUCT.size
        )
        if off > size or used > size - off:
            raise CliError("area %d payload out of bounds (off=%d used=%d size=%d)" % (aid, off, used, size))
        payload = data[off:off + used]
        defn = AREA_BY_ID.get(aid)
        areas.append({
            "id": aid,
            "name": defn["name"] if defn else "area_%d" % aid,
            "generation": gen,
            "expectedGeneration": defn["gen"] if defn else None,
            "generationMatch": (gen == defn["gen"]) if defn else None,
            "used": used,
            "expectedUsed": defn["used"] if defn else None,
            "offset": off,
            "bytes": payload,
            "hex": payload.hex(),
            "fields": decode_area_fields(aid, payload) if (defn and gen == defn["gen"]) else {},
        })
    return areas


def parse_settings_file(data):
    hdr = parse_file_header(data, SETTINGS_MAGIC)
    if hdr["format"] > SETTINGS_FORMAT:
        raise CliError("newer settings format %d (max supported %d)" % (hdr["format"], SETTINGS_FORMAT))
    if hdr["format"] < SETTINGS_FORMAT:
        raise CliError("older settings format %d" % hdr["format"])
    head_off = FILE_HEADER_SIZE
    if hdr["size"] < head_off + SETTINGS_HEAD_STRUCT.size:
        raise CliError("settings file missing SettingsHead")
    area_count, layout, head_rsvd = SETTINGS_HEAD_STRUCT.unpack_from(data, head_off)
    table_off = head_off + SETTINGS_HEAD_STRUCT.size
    areas = parse_area_table(data, hdr["size"], table_off, area_count)
    return {
        "header": hdr,
        "areaCount": area_count,
        "layout": layout,
        "headReserved": head_rsvd,
        "areas": areas,
    }


def build_settings_file(areas_entries, sequence=1, layout=SETTINGS_LAYOUT_V2):
    """Build a valid big-endian TMSF v1 settings file from [(id, gen, bytes), ...]."""
    ordered = sorted(areas_entries, key=lambda x: x[0])
    area_count = len(ordered)
    table_off = FILE_HEADER_SIZE + SETTINGS_HEAD_STRUCT.size
    data_off = table_off + area_count * AREA_ENTRY_STRUCT.size
    table_buf = bytearray()
    body_buf = bytearray()
    cur = data_off
    for aid, gen, payload in ordered:
        raw = bytes(payload)
        room = padded4(len(raw))
        table_buf.extend(AREA_ENTRY_STRUCT.pack(aid, gen, len(raw), cur))
        body_buf.extend(raw)
        if room > len(raw):
            body_buf.extend(b"\x00" * (room - len(raw)))
        cur += room
    logical_size = cur
    if logical_size > SETTINGS_FILE_CAP:
        raise CliError("settings file logical size %d exceeds cap %d" % (logical_size, SETTINGS_FILE_CAP))
    buf = bytearray(padded32(logical_size))
    SETTINGS_HEAD_STRUCT.pack_into(buf, FILE_HEADER_SIZE, area_count, layout, 0)
    buf[table_off:table_off + len(table_buf)] = table_buf
    buf[data_off:data_off + len(body_buf)] = body_buf
    FILE_HEADER_STRUCT.pack_into(
        buf, 0, SETTINGS_MAGIC, SETTINGS_FORMAT, FILE_HEADER_SIZE, logical_size, 0, sequence & 0xFFFFFFFF, b"\x00" * 12
    )
    csum = fnv1a_32(buf[CHECKSUM_FROM:logical_size])
    struct.pack_into(">I", buf, 12, csum)
    return bytes(buf)


# =============================================================================
# Subcommand 1: Share Code Codec (src/main/storage/share_code.h)
# =============================================================================

def decode_share_code(code):
    """Validate and decode a Crockford Base32 Share Code matching share_code.h."""
    wire = crockford_b32_decode(code, max_out=SHARE_MAX_WIRE)
    wire_len = len(wire)
    if wire_len < SHARE_HEADER_BYTES + SHARE_TRAILER_BYTES:
        raise CliError("share code truncated (%d wire bytes)" % wire_len)
    if wire[0] != SHARE_MAGIC:
        raise CliError("bad share code magic: expected 0x%02X, got 0x%02X" % (SHARE_MAGIC, wire[0]))
    ver_flags = wire[1]
    version = ver_flags & SHARE_VER_MASK
    if version != SHARE_VERSION:
        raise CliError("unsupported share code version: %d" % version)
    if (ver_flags & ~(SHARE_VER_MASK | SHARE_FLAG_RLE)) != 0:
        raise CliError("unsupported share code flags: 0x%02X" % ver_flags)
    stored_crc = struct.unpack_from(">H", wire, wire_len - SHARE_TRAILER_BYTES)[0]
    actual_crc = crc16_ccitt_false(wire[:-SHARE_TRAILER_BYTES])
    if stored_crc != actual_crc:
        raise CliError("share code CRC-16 mismatch: expected 0x%04X, got 0x%04X" % (stored_crc, actual_crc))

    header_mask = struct.unpack_from(">I", wire, 2)[0]
    if header_mask == 0 or (header_mask & 1) != 0:
        raise CliError("invalid share code area mask: 0x%08X" % header_mask)

    compressed = bool(ver_flags & SHARE_FLAG_RLE)
    pay = wire[SHARE_HEADER_BYTES:wire_len - SHARE_TRAILER_BYTES]
    if compressed:
        raw = share_zero_rle_decode(pay, max_out=SHARE_MAX_RAW)
    else:
        if len(pay) > SHARE_MAX_RAW:
            raise CliError("raw share code payload exceeds %d B" % SHARE_MAX_RAW)
        raw = pay

    raw_len = len(raw)
    at = 0
    seen_mask = 0
    prev_id = 0
    areas = []
    while at < raw_len:
        if raw_len - at < SHARE_AREA_HEADER_BYTES:
            raise CliError("truncated area header at raw offset %d" % at)
        aid = raw[at]
        gen = raw[at + 1]
        alen = raw[at + 2]
        at += SHARE_AREA_HEADER_BYTES
        if aid < 1 or aid > 31 or aid <= prev_id or gen == 0 or alen == 0 or alen > raw_len - at:
            raise CliError(
                "invalid area frame (id=%d gen=%d len=%d prev=%d rem=%d)"
                % (aid, gen, alen, prev_id, raw_len - at)
            )
        payload = raw[at:at + alen]
        at += alen
        prev_id = aid
        seen_mask |= (1 << aid)
        defn = AREA_BY_ID.get(aid)
        areas.append({
            "id": aid,
            "name": defn["name"] if defn else "area_%d" % aid,
            "generation": gen,
            "expectedGeneration": defn["gen"] if defn else None,
            "generationMatch": (gen == defn["gen"]) if defn else None,
            "length": alen,
            "expectedUsed": defn["used"] if defn else None,
            "bytes": payload,
            "hex": payload.hex(),
            "fields": decode_area_fields(aid, payload) if (defn and gen == defn["gen"]) else {},
        })
    if at != raw_len or seen_mask != header_mask or not areas:
        raise CliError(
            "area mask mismatch: header=0x%08X seen=0x%08X" % (header_mask, seen_mask)
        )
    return {
        "version": version,
        "compressed": compressed,
        "areaMask": header_mask,
        "areaCount": len(areas),
        "wireBytes": wire_len,
        "rawBytes": raw_len,
        "crc16": stored_crc,
        "areas": areas,
        "wire": wire,
        "raw": raw,
    }


def encode_share_code_areas(areas_entries, hyphen_groups=True):
    """Encode [(id, gen, payload_bytes), ...] into a bit-exact Share Code."""
    if not areas_entries:
        raise CliError("cannot encode share code with zero areas")
    ordered = sorted(areas_entries, key=lambda x: x[0])
    raw = bytearray()
    encoded_mask = 0
    prev_id = 0
    for aid, gen, payload in ordered:
        raw_p = bytes(payload)
        if aid < 1 or aid > 31 or aid <= prev_id:
            raise CliError("invalid or duplicate area id %d" % aid)
        if gen < 1 or gen > 255:
            raise CliError("invalid area generation %d for area %d" % (gen, aid))
        if len(raw_p) == 0 or len(raw_p) > 255:
            raise CliError("invalid area length %d for area %d" % (len(raw_p), aid))
        if SHARE_MAX_RAW - len(raw) < SHARE_AREA_HEADER_BYTES + len(raw_p):
            raise CliError("raw share payload exceeds %d B" % SHARE_MAX_RAW)
        raw.append(aid)
        raw.append(gen)
        raw.append(len(raw_p))
        raw.extend(raw_p)
        encoded_mask |= (1 << aid)
        prev_id = aid

    raw_bytes = bytes(raw)
    rle = share_zero_rle_encode(raw_bytes, max_out=SHARE_MAX_RAW)
    use_rle = (rle is not None and len(rle) > 0 and len(rle) < len(raw_bytes))
    pay = rle if use_rle else raw_bytes
    wire_len = SHARE_HEADER_BYTES + len(pay) + SHARE_TRAILER_BYTES
    if wire_len > SHARE_MAX_WIRE:
        raise CliError("wire share payload exceeds %d B" % SHARE_MAX_WIRE)

    wire = bytearray()
    wire.append(SHARE_MAGIC)
    wire.append(SHARE_VERSION | (SHARE_FLAG_RLE if use_rle else 0))
    wire.extend(struct.pack(">I", encoded_mask))
    wire.extend(pay)
    crc = crc16_ccitt_false(wire)
    wire.extend(struct.pack(">H", crc))
    code = crockford_b32_encode(bytes(wire), hyphen_groups=hyphen_groups)
    return {
        "code": code,
        "version": SHARE_VERSION,
        "compressed": use_rle,
        "areaMask": encoded_mask,
        "areaCount": len(ordered),
        "wireBytes": wire_len,
        "rawBytes": len(raw_bytes),
        "crc16": crc,
        "wire": bytes(wire),
        "raw": raw_bytes,
    }


def load_areas_from_source(path, area_mask):
    """Load area tuples [(id, gen, bytes)] from settings-*.bin or JSON."""
    with open(path, "rb") as f:
        raw = f.read()
    is_json = path.lower().endswith(".json") or raw.lstrip().startswith(b"{")
    entries = []
    if not is_json:
        parsed = parse_settings_file(raw)
        by_id = {a["id"]: a for a in parsed["areas"]}
        for aid in range(1, 32):
            if not (area_mask & (1 << aid)):
                continue
            if aid in by_id:
                a = by_id[aid]
                defn = AREA_BY_ID.get(aid)
                if defn is not None and a["generation"] == defn["gen"]:
                    data = bytearray(defn["used"])
                    take = min(len(a["bytes"]), defn["used"])
                    data[:take] = a["bytes"][:take]
                    entries.append((aid, defn["gen"], bytes(data)))
                else:
                    entries.append((aid, a["generation"], a["bytes"]))
        if not entries:
            raise CliError("none of the requested areas exist in %s" % path)
        return entries

    try:
        doc = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, ValueError) as exc:
        raise CliError("invalid JSON in %s: %s" % (path, exc))
    if not isinstance(doc, dict):
        raise CliError("JSON root must be an object")

    area_container = doc.get("areas", doc)
    # Support both list-of-area-dicts (from share inspect/decode) and mapping {name: ...}
    if isinstance(area_container, list):
        for item in area_container:
            if not isinstance(item, dict):
                continue
            aid = item.get("id")
            if aid is None and "name" in item and item["name"] in AREA_BY_NAME:
                aid = AREA_BY_NAME[item["name"]]["id"]
            if aid is None or not (area_mask & (1 << int(aid))):
                continue
            aid = int(aid)
            defn = AREA_BY_ID.get(aid)
            gen = int(item.get("generation", defn["gen"] if defn else 1))
            base = bytes.fromhex(item["hex"]) if "hex" in item and item["hex"] else None
            if "fields" in item and isinstance(item["fields"], dict) and defn and gen == defn["gen"]:
                payload = encode_area_fields(aid, item["fields"], base_bytes=base)
            elif base is not None:
                payload = base
            elif defn:
                payload = bytes(defn["used"])
            else:
                raise CliError("unknown area %d in JSON missing 'hex'" % aid)
            entries.append((aid, gen, payload))
    elif isinstance(area_container, dict):
        for key, val in area_container.items():
            norm = key.strip().lower().replace("-", "_")
            if norm in AREA_BY_NAME:
                aid = AREA_BY_NAME[norm]["id"]
            elif norm.startswith("area_") and norm[5:].isdigit():
                aid = int(norm[5:])
            elif norm.isdigit():
                aid = int(norm)
            else:
                continue
            if not (area_mask & (1 << aid)):
                continue
            defn = AREA_BY_ID.get(aid)
            if not isinstance(val, dict):
                raise CliError("area %r in JSON must be an object" % key)
            gen = int(val.get("generation", val.get("gen", defn["gen"] if defn else 1)))
            base = bytes.fromhex(val["hex"]) if "hex" in val and val["hex"] else None
            if "fields" in val and isinstance(val["fields"], dict) and defn and gen == defn["gen"]:
                payload = encode_area_fields(aid, val["fields"], base_bytes=base)
            elif base is not None and not any(k in val for k in (f[0] for f in (defn["fields"] if defn else []))):
                payload = base
            elif defn and gen == defn["gen"]:
                payload = encode_area_fields(aid, val, base_bytes=base)
            elif base is not None:
                payload = base
            else:
                raise CliError("area %r missing fields or hex data" % key)
            entries.append((aid, gen, payload))
    else:
        raise CliError("JSON 'areas' must be a list or object")

    if not entries:
        raise CliError("no matching areas found in JSON %s" % path)
    return entries


def patch_settings_bytes(settings_bytes, share_info, allowed_mask=None):
    """Apply decoded share code areas into an existing TMSF settings binary."""
    parsed = parse_settings_file(settings_bytes)
    existing = {a["id"]: [a["generation"], bytearray(a["bytes"])] for a in parsed["areas"]}
    if allowed_mask is None:
        allowed_mask = ALL_AREAS_MASK
    applied = []
    skipped = []
    gen_mismatch = []

    for area in share_info["areas"]:
        aid = area["id"]
        bit = 1 << aid
        if (allowed_mask & bit) == 0:
            skipped.append(area["name"])
            continue
        defn = AREA_BY_ID.get(aid)
        if defn is None:
            skipped.append(area["name"])
            continue
        if area["generation"] != defn["gen"]:
            gen_mismatch.append(area["name"])
            continue
        cur_used = defn["used"]
        if aid in existing and existing[aid][0] == defn["gen"]:
            dst = bytearray(cur_used)
            old = existing[aid][1]
            dst[:min(len(old), cur_used)] = old[:min(len(old), cur_used)]
        else:
            dst = bytearray(cur_used)
        src = area["bytes"]
        copy_len = min(len(src), cur_used)
        dst[:copy_len] = src[:copy_len]
        if len(src) < cur_used:
            # Grown area: trailing bytes zeroed (matches share_code.h fallback)
            for k in range(len(src), cur_used):
                dst[k] = 0
        existing[aid] = [defn["gen"], dst]
        applied.append(area["name"])

    entries = [(aid, pair[0], bytes(pair[1])) for aid, pair in existing.items()]
    new_seq = next_sequence(parsed["header"]["sequence"])
    new_bytes = build_settings_file(entries, sequence=new_seq, layout=parsed["layout"])
    return {
        "bytes": new_bytes,
        "oldSequence": parsed["header"]["sequence"],
        "newSequence": new_seq,
        "applied": applied,
        "skipped": skipped,
        "genMismatch": gen_mismatch,
    }


def diff_share_codes(code_a, code_b):
    """Compute area-by-area and field-by-field diff between two Share Codes."""
    da = decode_share_code(code_a)
    db = decode_share_code(code_b)
    map_a = {a["id"]: a for a in da["areas"]}
    map_b = {a["id"]: a for a in db["areas"]}
    all_ids = sorted(set(map_a.keys()) | set(map_b.keys()))
    diffs = []
    for aid in all_ids:
        a = map_a.get(aid)
        b = map_b.get(aid)
        name = (a or b)["name"]
        if a is None:
            diffs.append({"id": aid, "name": name, "status": "only_in_b", "fields": b["fields"]})
            continue
        if b is None:
            diffs.append({"id": aid, "name": name, "status": "only_in_a", "fields": a["fields"]})
            continue
        if a["generation"] == b["generation"] and a["bytes"] == b["bytes"]:
            continue
        entry = {
            "id": aid,
            "name": name,
            "status": "changed",
            "generationA": a["generation"],
            "generationB": b["generation"],
            "lengthA": a["length"],
            "lengthB": b["length"],
            "fieldChanges": [],
            "byteChanges": [],
        }
        if a["fields"] and b["fields"] and a["generation"] == b["generation"]:
            keys = sorted(set(a["fields"].keys()) | set(b["fields"].keys()))
            for k in keys:
                va = a["fields"].get(k)
                vb = b["fields"].get(k)
                if va != vb:
                    entry["fieldChanges"].append({"field": k, "a": va, "b": vb})
        max_len = max(len(a["bytes"]), len(b["bytes"]))
        for idx in range(max_len):
            ba = a["bytes"][idx] if idx < len(a["bytes"]) else None
            bb = b["bytes"][idx] if idx < len(b["bytes"]) else None
            if ba != bb:
                entry["byteChanges"].append({"offset": idx, "a": ba, "b": bb})
        diffs.append(entry)
    return {
        "equal": len(diffs) == 0,
        "maskA": da["areaMask"],
        "maskB": db["areaMask"],
        "differences": diffs,
    }


def merge_share_codes(code_a, code_b, prefer="b", hyphen_groups=True):
    """Merge two Share Codes into a single canonical Share Code."""
    if prefer not in ("a", "b"):
        raise CliError("--prefer must be 'a' or 'b'")
    da = decode_share_code(code_a)
    db = decode_share_code(code_b)
    merged = {}
    first, second = (da, db) if prefer == "b" else (db, da)
    for area in first["areas"]:
        merged[area["id"]] = (area["id"], area["generation"], area["bytes"])
    for area in second["areas"]:
        merged[area["id"]] = (area["id"], area["generation"], area["bytes"])
    res = encode_share_code_areas(list(merged.values()), hyphen_groups=hyphen_groups)
    res["prefer"] = prefer
    res["areas"] = mask_to_area_names(res["areaMask"])
    return res


def format_discord_share_card(code, info):
    names = ", ".join(mask_to_area_names(info["areaMask"]))
    lines = [
        "**P+ Training Mode Share Code**",
        "- Areas (%d): `%s`" % (info["areaCount"], names),
        "- Payload: `%d B` wire (`%d B` raw, RLE: `%s`)"
        % (info["wireBytes"], info["rawBytes"], "yes" if info["compressed"] else "no"),
        "```",
        code,
        "```",
    ]
    return "\n".join(lines)


# =============================================================================
# Zero-Dependency ISO/IEC 18004 QR Code Generator (Versions 1-20, ECC L/M)
# =============================================================================

_QR_ALIGN = {
    1: [],
    2: [6, 18],
    3: [6, 22],
    4: [6, 26],
    5: [6, 30],
    6: [6, 34],
    7: [6, 22, 38],
    8: [6, 24, 42],
    9: [6, 26, 46],
    10: [6, 28, 50],
    11: [6, 30, 54],
    12: [6, 32, 58],
    13: [6, 34, 62],
    14: [6, 26, 46, 66],
    15: [6, 26, 48, 70],
    16: [6, 26, 50, 74],
    17: [6, 30, 54, 78],
    18: [6, 30, 56, 82],
    19: [6, 30, 58, 86],
    20: [6, 34, 62, 90],
}

# (ec_per_block, g1_blocks, g1_data, g2_blocks, g2_data)
_QR_EC_TABLES = {
    "L": {
        1: (7, 1, 19, 0, 0),
        2: (10, 1, 34, 0, 0),
        3: (15, 1, 55, 0, 0),
        4: (20, 1, 80, 0, 0),
        5: (26, 1, 108, 0, 0),
        6: (18, 2, 68, 0, 0),
        7: (20, 2, 78, 0, 0),
        8: (24, 2, 97, 0, 0),
        9: (30, 2, 116, 0, 0),
        10: (18, 2, 68, 2, 69),
        11: (20, 4, 81, 0, 0),
        12: (24, 2, 92, 2, 93),
        13: (26, 4, 107, 0, 0),
        14: (30, 3, 115, 1, 116),
        15: (22, 5, 87, 1, 88),
        16: (24, 5, 98, 1, 99),
        17: (28, 1, 107, 5, 108),
        18: (30, 5, 120, 1, 121),
        19: (28, 3, 113, 4, 114),
        20: (28, 3, 107, 5, 108),
    },
    "M": {
        1: (10, 1, 16, 0, 0),
        2: (16, 1, 28, 0, 0),
        3: (26, 1, 44, 0, 0),
        4: (18, 2, 32, 0, 0),
        5: (24, 2, 43, 0, 0),
        6: (16, 4, 27, 0, 0),
        7: (18, 4, 31, 0, 0),
        8: (22, 2, 38, 2, 39),
        9: (22, 3, 36, 2, 37),
        10: (26, 4, 43, 1, 44),
        11: (30, 1, 50, 4, 51),
        12: (22, 6, 36, 2, 37),
        13: (22, 8, 37, 1, 38),
        14: (24, 4, 40, 5, 41),
        15: (24, 5, 41, 5, 42),
        16: (28, 7, 45, 3, 46),
        17: (28, 10, 46, 1, 47),
        18: (26, 9, 43, 4, 44),
        19: (26, 3, 44, 11, 45),
        20: (26, 3, 41, 13, 42),
    },
}

_QR_ECC_FORMAT_BITS = {"L": 0b01, "M": 0b00}


def _build_gf256():
    exp_tbl = [0] * 512
    log_tbl = [0] * 256
    x = 1
    for i in range(255):
        exp_tbl[i] = x
        log_tbl[x] = i
        x <<= 1
        if x & 0x100:
            x ^= 0x11D
    for i in range(255, 512):
        exp_tbl[i] = exp_tbl[i - 255]
    return exp_tbl, log_tbl


_GF_EXP, _GF_LOG = _build_gf256()


def _gf_mul(a, b):
    if a == 0 or b == 0:
        return 0
    return _GF_EXP[_GF_LOG[a] + _GF_LOG[b]]


def _rs_generator(degree):
    poly = [1]
    for i in range(degree):
        factor = [1, _GF_EXP[i]]
        nxt = [0] * (len(poly) + 1)
        for j, pv in enumerate(poly):
            nxt[j] ^= _gf_mul(pv, factor[0])
            nxt[j + 1] ^= _gf_mul(pv, factor[1])
        poly = nxt
    return poly


def _rs_remainder(data, ec_len):
    gen = _rs_generator(ec_len)
    rem = list(data) + [0] * ec_len
    for i in range(len(data)):
        coef = rem[i]
        if coef != 0:
            for j in range(1, len(gen)):
                rem[i + j] ^= _gf_mul(gen[j], coef)
    return rem[len(data):]


def _qr_format_bits(ecc, mask):
    data = (_QR_ECC_FORMAT_BITS[ecc] << 3) | mask
    rem = data << 10
    for shift in range(4, -1, -1):
        if rem & (1 << (shift + 10)):
            rem ^= (0x537 << shift)
    return ((data << 10) | rem) ^ 0x5412


def _qr_version_bits(version):
    rem = version << 12
    for shift in range(5, -1, -1):
        if rem & (1 << (shift + 12)):
            rem ^= (0x1F25 << shift)
    return (version << 12) | rem


def _qr_mask_cond(mask, r, c):
    if mask == 0:
        return (r + c) % 2 == 0
    if mask == 1:
        return r % 2 == 0
    if mask == 2:
        return c % 3 == 0
    if mask == 3:
        return (r + c) % 3 == 0
    if mask == 4:
        return ((r // 2) + (c // 3)) % 2 == 0
    if mask == 5:
        return ((r * c) % 2) + ((r * c) % 3) == 0
    if mask == 6:
        return (((r * c) % 2) + ((r * c) % 3)) % 2 == 0
    return (((r + c) % 2) + ((r * c) % 3)) % 2 == 0


def _qr_penalty(mat):
    n = len(mat)
    score = 0
    # Rule 1: adjacent modules in row/col with same color
    for r in range(n):
        row = mat[r]
        run_color = row[0]
        run_len = 1
        for c in range(1, n):
            if row[c] == run_color:
                run_len += 1
            else:
                if run_len >= 5:
                    score += 3 + (run_len - 5)
                run_color = row[c]
                run_len = 1
        if run_len >= 5:
            score += 3 + (run_len - 5)
    for c in range(n):
        run_color = mat[0][c]
        run_len = 1
        for r in range(1, n):
            v = mat[r][c]
            if v == run_color:
                run_len += 1
            else:
                if run_len >= 5:
                    score += 3 + (run_len - 5)
                run_color = v
                run_len = 1
        if run_len >= 5:
            score += 3 + (run_len - 5)
    # Rule 2: 2x2 blocks of same color
    for r in range(n - 1):
        row0 = mat[r]
        row1 = mat[r + 1]
        for c in range(n - 1):
            v = row0[c]
            if v == row0[c + 1] == row1[c] == row1[c + 1]:
                score += 3
    # Rule 3: finder-like 1:1:3:1:1 patterns with 4 light modules on either side
    pat_a = [1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0]
    pat_b = [0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1]
    for r in range(n):
        row = mat[r]
        for c in range(n - 10):
            sl = row[c:c + 11]
            if sl == pat_a or sl == pat_b:
                score += 40
    for c in range(n):
        col = [mat[r][c] for r in range(n)]
        for r in range(n - 10):
            sl = col[r:r + 11]
            if sl == pat_a or sl == pat_b:
                score += 40
    # Rule 4: balance of dark modules
    dark = sum(sum(row) for row in mat)
    total = n * n
    k = abs(dark * 20 - total * 10) // total
    score += k * 10
    return score


def qr_encode(data, ecc="M", min_version=1):
    """Encode bytes or ASCII string into an ISO/IEC 18004 QR Code matrix."""
    if isinstance(data, str):
        payload = data.encode("utf-8")
    else:
        payload = bytes(data)
    ecc = ecc.upper()
    if ecc not in _QR_EC_TABLES:
        raise CliError("QR ECC level must be 'L' or 'M', got %r" % ecc)

    table = _QR_EC_TABLES[ecc]
    version = None
    for v in range(max(1, int(min_version)), 21):
        ec_len, b1, d1, b2, d2 = table[v]
        total_data_cw = b1 * d1 + b2 * d2
        count_bits = 8 if v <= 9 else 16
        cap_bytes = (total_data_cw * 8 - 4 - count_bits) // 8
        if len(payload) <= cap_bytes:
            version = v
            break
    if version is None:
        raise CliError("data too large (%d B) for QR Version 1-20 ECC %s" % (len(payload), ecc))

    ec_len, b1, d1, b2, d2 = table[version]
    total_data_cw = b1 * d1 + b2 * d2
    count_bits = 8 if version <= 9 else 16

    # Bit stream: Byte mode (0100) + length + payload + terminator + pad
    bits = []

    def push_bits(val, width):
        for sh in range(width - 1, -1, -1):
            bits.append((val >> sh) & 1)

    push_bits(0b0100, 4)
    push_bits(len(payload), count_bits)
    for b in payload:
        push_bits(b, 8)
    cap_bits = total_data_cw * 8
    term = min(4, cap_bits - len(bits))
    push_bits(0, term)
    while len(bits) % 8 != 0:
        bits.append(0)
    data_cw = []
    for i in range(0, len(bits), 8):
        byte_val = 0
        for b in bits[i:i + 8]:
            byte_val = (byte_val << 1) | b
        data_cw.append(byte_val)
    pad_toggle = 0
    while len(data_cw) < total_data_cw:
        data_cw.append(0xEC if pad_toggle == 0 else 0x11)
        pad_toggle ^= 1

    # Split into RS blocks and interleave
    data_blocks = []
    ec_blocks = []
    pos = 0
    for _ in range(b1):
        blk = data_cw[pos:pos + d1]
        pos += d1
        data_blocks.append(blk)
        ec_blocks.append(_rs_remainder(blk, ec_len))
    for _ in range(b2):
        blk = data_cw[pos:pos + d2]
        pos += d2
        data_blocks.append(blk)
        ec_blocks.append(_rs_remainder(blk, ec_len))

    final_cw = []
    max_d = max(d1, d2) if b2 > 0 else d1
    for i in range(max_d):
        for blk in data_blocks:
            if i < len(blk):
                final_cw.append(blk[i])
    for i in range(ec_len):
        for eblk in ec_blocks:
            final_cw.append(eblk[i])

    code_bits = []
    for cw in final_cw:
        for sh in range(7, -1, -1):
            code_bits.append((cw >> sh) & 1)

    # Build base matrix and function-module mask
    size = 17 + 4 * version
    base = [[0] * size for _ in range(size)]
    is_func = [[False] * size for _ in range(size)]

    def set_func(r, c, dark):
        if 0 <= r < size and 0 <= c < size:
            base[r][c] = 1 if dark else 0
            is_func[r][c] = True

    def place_finder(top, left):
        for dr in range(-1, 8):
            for dc in range(-1, 8):
                r, c = top + dr, left + dc
                if not (0 <= r < size and 0 <= c < size):
                    continue
                if 0 <= dr <= 6 and 0 <= dc <= 6:
                    dark = (
                        dr in (0, 6) or dc in (0, 6) or (2 <= dr <= 4 and 2 <= dc <= 4)
                    )
                else:
                    dark = False
                set_func(r, c, dark)

    place_finder(0, 0)
    place_finder(0, size - 7)
    place_finder(size - 7, 0)

    # Timing patterns
    for i in range(8, size - 8):
        set_func(6, i, (i % 2) == 0)
        set_func(i, 6, (i % 2) == 0)

    # Alignment patterns
    coords = _QR_ALIGN[version]
    for cy in coords:
        for cx in coords:
            if (cy <= 8 and cx <= 8) or (cy <= 8 and cx >= size - 9) or (cy >= size - 9 and cx <= 8):
                continue
            for dr in range(-2, 3):
                for dc in range(-2, 3):
                    dark = max(abs(dr), abs(dc)) != 1
                    set_func(cy + dr, cx + dc, dark)

    # Reserve format areas + fixed dark module
    for i in range(9):
        if i != 6:
            set_func(8, i, False)
            set_func(i, 8, False)
    for i in range(8):
        set_func(8, size - 1 - i, False)
    for i in range(7):
        set_func(size - 1 - i, 8, False)
    set_func(size - 8, 8, True)

    # Version info (version >= 7)
    if version >= 7:
        vbits = _qr_version_bits(version)
        for i in range(18):
            bit = (vbits >> i) & 1
            a = size - 11 + (i % 3)
            b = i // 3
            set_func(a, b, bit)
            set_func(b, a, bit)

    # Place data bits in vertical 2-column zigzag from right to left
    bit_idx = 0
    col = size - 1
    upward = True
    while col > 0:
        if col == 6:
            col -= 1
        rows = range(size - 1, -1, -1) if upward else range(size)
        for r in rows:
            for dc in (0, -1):
                c = col + dc
                if not is_func[r][c]:
                    b = code_bits[bit_idx] if bit_idx < len(code_bits) else 0
                    bit_idx += 1
                    base[r][c] = b
        upward = not upward
        col -= 2

    def apply_format(mat, fmt_bits):
        # Copy 1 around top-left finder (bit 14 -> bit 0)
        coords1 = [
            (8, 0), (8, 1), (8, 2), (8, 3), (8, 4), (8, 5), (8, 7), (8, 8),
            (7, 8), (5, 8), (4, 8), (3, 8), (2, 8), (1, 8), (0, 8),
        ]
        # Copy 2 across bottom-left and top-right (bit 14 -> bit 0)
        coords2 = [
            (size - 1, 8), (size - 2, 8), (size - 3, 8), (size - 4, 8),
            (size - 5, 8), (size - 6, 8), (size - 7, 8),
            (8, size - 8), (8, size - 7), (8, size - 6), (8, size - 5),
            (8, size - 4), (8, size - 3), (8, size - 2), (8, size - 1),
        ]
        for idx in range(15):
            bit = (fmt_bits >> (14 - idx)) & 1
            r1, c1 = coords1[idx]
            r2, c2 = coords2[idx]
            mat[r1][c1] = bit
            mat[r2][c2] = bit

    best_mask = 0
    best_score = None
    best_mat = None
    for mask in range(8):
        cand = [row[:] for row in base]
        for r in range(size):
            for c in range(size):
                if not is_func[r][c] and _qr_mask_cond(mask, r, c):
                    cand[r][c] ^= 1
        apply_format(cand, _qr_format_bits(ecc, mask))
        sc = _qr_penalty(cand)
        if best_score is None or sc < best_score:
            best_score = sc
            best_mask = mask
            best_mat = cand

    return {
        "version": version,
        "ecc": ecc,
        "mask": best_mask,
        "size": size,
        "matrix": best_mat,
    }


def qr_render_ascii(qr, border=4, dark="##", light="  "):
    """Render a QR matrix as pure ASCII art with quiet zone."""
    mat = qr["matrix"]
    size = qr["size"]
    full = size + 2 * border
    lines = []
    blank = light * full
    for _ in range(border):
        lines.append(blank)
    pad = light * border
    for row in mat:
        lines.append(pad + "".join(dark if m else light for m in row) + pad)
    for _ in range(border):
        lines.append(blank)
    return "\n".join(lines)


def qr_render_svg(qr, border=4, scale=8):
    """Render a QR matrix as a clean standalone SVG document."""
    mat = qr["matrix"]
    size = qr["size"]
    dim = size + 2 * border
    px = dim * scale
    cmds = []
    for r, row in enumerate(mat):
        for c, m in enumerate(row):
            if m:
                cmds.append("M%d,%dh1v1h-1z" % (c + border, r + border))
    path_d = "".join(cmds)
    return (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<svg xmlns="http://www.w3.org/2000/svg" version="1.1" '
        'width="%d" height="%d" viewBox="0 0 %d %d" shape-rendering="crispEdges">\n'
        '  <rect width="100%%" height="100%%" fill="#ffffff"/>\n'
        '  <path d="%s" fill="#000000"/>\n'
        '</svg>\n'
        % (px, px, dim, dim, path_d)
    )


# =============================================================================
# Subcommand 2: Recording (.tmr v1/v2 RLE) Codec, Editors, TAS Compiler & DTM
# =============================================================================

RECORDING_INFO_STRUCT = struct.Struct(">32s8B3H2BH5BB2B2B4B")
RECORDING_HEAD_STRUCT = struct.Struct(">HHI")
PLACEMENT_STRUCT = struct.Struct(">ffffffB7s")
SLOT_HEAD_STRUCT = struct.Struct(">BBHHHHHHHI")
PACKED_FRAME_STRUCT = struct.Struct(">HBBBBBB")
RLE_RUN_STRUCT = struct.Struct(">HHBBBBBB")


def _f32_bits(val):
    return struct.unpack(">I", struct.pack(">f", float(val)))[0]


def _bits_f32(bits):
    return struct.unpack(">f", struct.pack(">I", bits & 0xFFFFFFFF))[0]


def _finite_in(val, lo, hi):
    return math.isfinite(val) and lo <= val <= hi


def _f32_zero_pos(val):
    """Keep +0.0 canonical (mirrors record.cpp:870)."""
    f = float(val)
    return 0.0 if f == 0.0 else f


def _press_state(prev_l, prev_r, cur_l, cur_r):
    """P+ analog L/R press state matching src/extra/lab_tools.cpp:pressState()."""
    thresh = 0.3
    l_on = cur_l >= thresh
    r_on = cur_r >= thresh
    if not l_on and not r_on:
        return 0
    if l_on and prev_l < thresh:
        return 1
    if r_on and prev_r < thresh:
        return 1
    return 2


def parse_tmr(data):
    """Parse and strictly validate a .tmr v1 or v2 file."""
    hdr = parse_file_header(data, RECORDING_MAGIC)
    fmt = hdr["format"]
    if fmt < RECORDING_FORMAT_V1 or fmt > RECORDING_FORMAT_V2:
        raise CliError("unsupported .tmr format version %d (supported: 1, 2)" % fmt)
    size = hdr["size"]
    min_bytes = FILE_HEADER_SIZE + RECORDING_INFO_STRUCT.size + RECORDING_HEAD_STRUCT.size + 2 * PLACEMENT_STRUCT.size
    if size < min_bytes:
        raise CliError(".tmr logical size %d < minimum %d" % (size, min_bytes))

    info_raw = RECORDING_INFO_STRUCT.unpack_from(data, FILE_HEADER_SIZE)
    name_bytes = info_raw[0].split(b"\x00", 1)[0]
    info = {
        "name": name_bytes.decode("latin-1", "replace"),
        "hmnKind": info_raw[1],
        "hmnColorFile": info_raw[2],
        "hmnColor": info_raw[3],
        "hmnIcon": info_raw[4],
        "cpuKind": info_raw[5],
        "cpuColorFile": info_raw[6],
        "cpuColor": info_raw[7],
        "cpuIcon": info_raw[8],
        "stage": info_raw[9],
        "altStage": info_raw[10],
        "frames": info_raw[11],
        "hmnSlots": info_raw[12],
        "cpuSlots": info_raw[13],
        "year": info_raw[14],
        "month": info_raw[15],
        "day": info_raw[16],
        "hour": info_raw[17],
        "minute": info_raw[18],
        "second": info_raw[19],
        "hasSelect": info_raw[20],
        "hmnSelect": [info_raw[21], info_raw[22]],
        "cpuSelect": [info_raw[23], info_raw[24]],
        "hazardOff": info_raw[25],
        "hmnSlotsHi": info_raw[26],
        "cpuSlotsHi": info_raw[27],
        "flags": info_raw[28],
        "fromMatchReplay": bool(info_raw[28] & RECORDING_INFO_FLAG_REPLAY_MOMENT),
        "reserved": info_raw[28],
    }

    head_off = FILE_HEADER_SIZE + RECORDING_INFO_STRUCT.size
    area_count, slot_count, placements_off = RECORDING_HEAD_STRUCT.unpack_from(data, head_off)
    table_off = head_off + RECORDING_HEAD_STRUCT.size
    areas = parse_area_table(data, size, table_off, area_count)

    min_placements = table_off + area_count * AREA_ENTRY_STRUCT.size
    if (placements_off & 3) != 0 or placements_off < min_placements or placements_off > size or size - placements_off < 64:
        raise CliError("invalid placements offset %d (min=%d, size=%d)" % (placements_off, min_placements, size))

    placements = []
    for p_idx in range(2):
        px, py, pz, plr, pdmg, pshld, phave, _ = PLACEMENT_STRUCT.unpack_from(
            data, placements_off + p_idx * PLACEMENT_STRUCT.size
        )
        if not (
            _finite_in(px, -10000.0, 10000.0)
            and _finite_in(py, -10000.0, 10000.0)
            and _finite_in(pz, -10000.0, 10000.0)
            and _finite_in(plr, -1.0, 1.0)
            and _finite_in(pdmg, 0.0, 999.0)
            and (phave == 0 or _finite_in(pshld, -200.0, 200.0))
        ):
            raise CliError("placement %d contains out-of-range or non-finite values" % p_idx)
        placements.append({
            "x": px,
            "y": py,
            "z": pz,
            "lr": plr,
            "damage": pdmg,
            "shield": pshld,
            "haveShield": phave,
        })

    at = placements_off + 2 * PLACEMENT_STRUCT.size
    slots = []
    seen_keys = set()
    for s_ord in range(slot_count):
        if size - at < SLOT_HEAD_STRUCT.size:
            raise CliError("slot %d header truncated at offset %d" % (s_ord, at))
        s_start_off = at
        side_byte, s_idx, f_start, f_end, c0, c1, c2, c3, lr_count, lossy = SLOT_HEAD_STRUCT.unpack_from(data, at)
        at += SLOT_HEAD_STRUCT.size
        is_rle = bool(side_byte & RECORDING_SLOT_SIDE_RLE)
        side = side_byte & ~RECORDING_SLOT_SIDE_RLE
        if fmt < RECORDING_FORMAT_V2 and (is_rle or s_idx >= RECORDING_V1_SLOT_COUNT):
            raise CliError("v1 .tmr forbids RLE or slot index >= 6 (side=0x%02X idx=%d)" % (side_byte, s_idx))
        if side >= 2 or s_idx >= RECORDING_SLOT_COUNT:
            raise CliError("slot %d has invalid side=%d or index=%d" % (s_ord, side, s_idx))
        if (side, s_idx) in seen_keys:
            raise CliError("duplicate slot entry for side=%d index=%d" % (side, s_idx))
        seen_keys.add((side, s_idx))
        if f_end > RECORDING_MAX_FRAMES or f_end <= f_start:
            raise CliError("slot (%d,%d) invalid frame range %d..%d" % (side, s_idx, f_start, f_end))
        counts = (c0, c1, c2, c3)
        if any(c > RECORDING_PALETTE_SIZE for c in counts) or lr_count > RECORDING_PALETTE_SIZE:
            raise CliError("slot (%d,%d) palette count exceeds 256" % (side, s_idx))
        table_bytes = 4 * sum(counts) + 8 * lr_count
        if size - at < table_bytes:
            raise CliError("slot (%d,%d) palette tables truncated" % (side, s_idx))

        tables = []
        for t_i in range(4):
            cnt = counts[t_i]
            vals = list(struct.unpack_from(">%dI" % cnt, data, at)) if cnt else []
            at += 4 * cnt
            for bits in vals:
                fv = _bits_f32(bits)
                if not _finite_in(fv, -2.0, 2.0):
                    raise CliError("slot (%d,%d) table %d float out of [-2,2]: %r" % (side, s_idx, t_i, fv))
            tables.append(vals)

        lr_table = []
        for _ in range(lr_count):
            lb, rb = struct.unpack_from(">II", data, at)
            at += 8
            lf, rf = _bits_f32(lb), _bits_f32(rb)
            if not (_finite_in(lf, -2.0, 2.0) and _finite_in(rf, -2.0, 2.0)):
                raise CliError("slot (%d,%d) LR float out of [-2,2]" % (side, s_idx))
            lr_table.append((lb, rb))

        n_frames = f_end - f_start
        raw_payload_bytes = 8 * n_frames
        frames_decoded = []
        run_count = 0

        if not is_rle:
            if size - at < raw_payload_bytes:
                raise CliError("slot (%d,%d) raw frame payload truncated" % (side, s_idx))
            stored_payload_bytes = raw_payload_bytes
            for _ in range(n_frames):
                btns, ix, iy, icx, icy, ilr, press = PACKED_FRAME_STRUCT.unpack_from(data, at)
                at += 8
                if ix >= c0 or iy >= c1 or icx >= c2 or icy >= c3 or ilr >= lr_count:
                    raise CliError("slot (%d,%d) palette index out of range" % (side, s_idx))
                frames_decoded.append((
                    btns,
                    _bits_f32(tables[0][ix]),
                    _bits_f32(tables[1][iy]),
                    _bits_f32(tables[2][icx]),
                    _bits_f32(tables[3][icy]),
                    _bits_f32(lr_table[ilr][0]),
                    _bits_f32(lr_table[ilr][1]),
                    press,
                ))
        else:
            if size - at < 4:
                raise CliError("slot (%d,%d) RLE run count truncated" % (side, s_idx))
            run_count = struct.unpack_from(">I", data, at)[0]
            if run_count == 0 or run_count > n_frames:
                raise CliError("slot (%d,%d) invalid RLE run count %d (frames=%d)" % (side, s_idx, run_count, n_frames))
            pad = 2 if (run_count & 1) else 0
            stored_payload_bytes = 4 + 10 * run_count + pad
            if size - at < stored_payload_bytes:
                raise CliError("slot (%d,%d) RLE payload truncated" % (side, s_idx))
            cur_rle = at + 4
            total = 0
            for _ in range(run_count):
                rlen, btns, ix, iy, icx, icy, ilr, press = RLE_RUN_STRUCT.unpack_from(data, cur_rle)
                cur_rle += 10
                if rlen == 0 or rlen > n_frames - total:
                    raise CliError("slot (%d,%d) invalid RLE run length %d" % (side, s_idx, rlen))
                if ix >= c0 or iy >= c1 or icx >= c2 or icy >= c3 or ilr >= lr_count:
                    raise CliError("slot (%d,%d) RLE palette index out of range" % (side, s_idx))
                frame_tup = (
                    btns,
                    _bits_f32(tables[0][ix]),
                    _bits_f32(tables[1][iy]),
                    _bits_f32(tables[2][icx]),
                    _bits_f32(tables[3][icy]),
                    _bits_f32(lr_table[ilr][0]),
                    _bits_f32(lr_table[ilr][1]),
                    press,
                )
                frames_decoded.extend([frame_tup] * rlen)
                total += rlen
            if total != n_frames:
                raise CliError("slot (%d,%d) RLE decoded %d frames != %d" % (side, s_idx, total, n_frames))
            if pad == 2 and data[at + stored_payload_bytes - 2:at + stored_payload_bytes] != b"\x00\x00":
                raise CliError("slot (%d,%d) non-zero RLE alignment padding" % (side, s_idx))
            at += stored_payload_bytes

        slots.append({
            "side": side,
            "sideName": "hmn" if side == 0 else "cpu",
            "index": s_idx,
            "slot": s_idx + 1,
            "start": f_start,
            "end": f_end,
            "frameCount": n_frames,
            "rle": is_rle,
            "runCount": run_count,
            "paletteCounts": list(counts),
            "lrCount": lr_count,
            "lossy": lossy,
            "rawPayloadBytes": raw_payload_bytes,
            "storedPayloadBytes": stored_payload_bytes,
            "totalSlotBytes": at - s_start_off,
            "frames": frames_decoded,
        })

    return {
        "header": hdr,
        "info": info,
        "areaCount": area_count,
        "slotCount": slot_count,
        "placementsOffset": placements_off,
        "areas": areas,
        "placements": placements,
        "slots": slots,
        "endOffset": at,
    }


def validate_tmr(data):
    """Strict .tmr integrity and bounds validation."""
    errors = []
    warnings = []
    parsed = None
    try:
        parsed = parse_tmr(data)
    except CliError as exc:
        errors.append(str(exc))
        return {"valid": False, "errors": errors, "warnings": warnings, "recording": None}

    hdr = parsed["header"]
    info = parsed["info"]
    if hdr["size"] > RECORDING_TEMP_MAX:
        errors.append("logical size %d exceeds Wii export/import cap %d" % (hdr["size"], RECORDING_TEMP_MAX))
    if parsed["endOffset"] != hdr["size"]:
        warnings.append(
            "trailing bytes inside logical size: parsed end %d != header size %d"
            % (parsed["endOffset"], hdr["size"])
        )
    # Verify slot masks in RecordingInfo match populated slots
    hmn_lo = hmn_hi = cpu_lo = cpu_hi = 0
    longest = 0
    for sl in parsed["slots"]:
        longest = max(longest, sl["end"])
        idx = sl["index"]
        if sl["side"] == 0:
            if idx < 8:
                hmn_lo |= (1 << idx)
            else:
                hmn_hi |= (1 << (idx - 8))
        else:
            if idx < 8:
                cpu_lo |= (1 << idx)
            else:
                cpu_hi |= (1 << (idx - 8))
    if (hmn_lo, hmn_hi, cpu_lo, cpu_hi) != (
        info["hmnSlots"], info["hmnSlotsHi"], info["cpuSlots"], info["cpuSlotsHi"]
    ):
        errors.append("RecordingInfo slot bitmasks do not match encoded slots")
    if info["frames"] != longest:
        warnings.append("RecordingInfo.frames (%d) != longest slot end (%d)" % (info["frames"], longest))
    return {"valid": len(errors) == 0, "errors": errors, "warnings": warnings, "recording": parsed}


def _pack_tmr_slot_v2(slot):
    """Intern float palettes and encode a slot matching slots.cpp + recording_file.cpp."""
    frames = slot["frames"]
    f_start = int(slot["start"])
    f_end = f_start + len(frames)
    if f_end > RECORDING_MAX_FRAMES or f_end <= f_start:
        raise CliError("slot (%d,%d) invalid frame span %d..%d" % (slot["side"], slot["index"], f_start, f_end))

    tables = [[], [], [], []]
    table_maps = [{}, {}, {}, {}]
    lr_table = []
    lr_map = {}
    lossy = 0

    def intern_scalar(t_i, fval):
        nonlocal lossy
        bits = _f32_bits(fval)
        m = table_maps[t_i]
        if bits in m:
            return m[bits], False
        tbl = tables[t_i]
        if len(tbl) < RECORDING_PALETTE_SIZE:
            idx = len(tbl)
            tbl.append(bits)
            m[bits] = idx
            return idx, False
        # Nearest value fallback (exact match to slots.cpp:intern)
        want = _bits_f32(bits)
        best = 0
        best_diff = 1e30
        for i, tb in enumerate(tbl):
            d = abs(_bits_f32(tb) - want)
            if d < best_diff:
                best_diff = d
                best = i
        return best, True

    def intern_lr(lval, rval):
        lb = _f32_bits(lval)
        rb = _f32_bits(rval)
        key = (lb, rb)
        if key in lr_map:
            return lr_map[key], False
        if len(lr_table) < RECORDING_PALETTE_SIZE:
            idx = len(lr_table)
            lr_table.append(key)
            lr_map[key] = idx
            return idx, False
        wl, wr = _bits_f32(lb), _bits_f32(rb)
        best = 0
        best_diff = 1e30
        for i, (tlb, trb) in enumerate(lr_table):
            dl = _bits_f32(tlb) - wl
            dr = _bits_f32(trb) - wr
            d = dl * dl + dr * dr
            if d < best_diff:
                best_diff = d
                best = i
        return best, True

    packed = []
    for fr in frames:
        btns, fx, fy, fcx, fcy, fl, fr_v, press = fr
        fr_lossy = (int(btns) & 0xFFFF0000) != 0
        ix, lx = intern_scalar(0, fx)
        iy, ly = intern_scalar(1, fy)
        icx, lcx = intern_scalar(2, fcx)
        icy, lcy = intern_scalar(3, fcy)
        ilr, llr = intern_lr(fl, fr_v)
        if fr_lossy or lx or ly or lcx or lcy or llr:
            lossy += 1
        packed.append((int(btns) & 0xFFFF, ix, iy, icx, icy, ilr, int(press) & 0xFF))

    # Build RLE runs and compare size with raw (recording_file.cpp:slotBytesV2)
    runs = []
    i = 0
    n = len(packed)
    while i < n:
        pf = packed[i]
        rlen = 1
        while i + rlen < n and packed[i + rlen] == pf and rlen < 0xFFFF:
            rlen += 1
        runs.append((rlen, pf))
        i += rlen

    raw_pay_len = 8 * n
    rle_pay_len = padded4(4 + 10 * len(runs))
    use_rle = len(runs) > 0 and rle_pay_len < raw_pay_len

    out = bytearray()
    side_byte = (slot["side"] & 1) | (RECORDING_SLOT_SIDE_RLE if use_rle else 0)
    out.extend(SLOT_HEAD_STRUCT.pack(
        side_byte,
        slot["index"],
        f_start,
        f_end,
        len(tables[0]),
        len(tables[1]),
        len(tables[2]),
        len(tables[3]),
        len(lr_table),
        lossy,
    ))
    for t_i in range(4):
        for bits in tables[t_i]:
            out.extend(struct.pack(">I", bits))
    for lb, rb in lr_table:
        out.extend(struct.pack(">II", lb, rb))

    if use_rle:
        out.extend(struct.pack(">I", len(runs)))
        for rlen, pf in runs:
            out.extend(RLE_RUN_STRUCT.pack(rlen, pf[0], pf[1], pf[2], pf[3], pf[4], pf[5], pf[6]))
        if len(runs) & 1:
            out.extend(b"\x00\x00")
    else:
        for pf in packed:
            out.extend(PACKED_FRAME_STRUCT.pack(pf[0], pf[1], pf[2], pf[3], pf[4], pf[5], pf[6]))
    return bytes(out)


def default_recording_areas():
    """Return the 3 standard recording areas (cpu, recording, cpu_tables)."""
    out = []
    for aid in (7, 8, 12):
        defn = AREA_BY_ID[aid]
        buf = bytearray(defn["used"])
        if aid == 8 and len(buf) > 27:
            buf[27] = 1  # startOnFirstInput default = On (src/main/ui/pages/recording.cpp)
        out.append({"id": aid, "generation": defn["gen"], "bytes": bytes(buf)})
    return out


def encode_tmr_v2(recording):
    """Serialize a recording dict into a valid big-endian .tmr v2 file."""
    info = dict(recording["info"])
    areas = recording.get("areas") or default_recording_areas()
    placements = recording.get("placements") or [
        {"x": -20.0, "y": 0.0, "z": 0.0, "lr": 1.0, "damage": 0.0, "shield": 60.0, "haveShield": 1},
        {"x": 20.0, "y": 0.0, "z": 0.0, "lr": -1.0, "damage": 0.0, "shield": 60.0, "haveShield": 1},
    ]
    slots = [s for s in recording.get("slots", []) if s.get("frames")]
    slots.sort(key=lambda s: (s["side"], s["index"]))

    hmn_lo = hmn_hi = cpu_lo = cpu_hi = 0
    longest = 0
    for s in slots:
        end_f = int(s["start"]) + len(s["frames"])
        longest = max(longest, end_f)
        idx = int(s["index"])
        if s["side"] == 0:
            if idx < 8:
                hmn_lo |= (1 << idx)
            else:
                hmn_hi |= (1 << (idx - 8))
        else:
            if idx < 8:
                cpu_lo |= (1 << idx)
            else:
                cpu_hi |= (1 << (idx - 8))

    info["frames"] = longest
    info["hmnSlots"] = hmn_lo
    info["cpuSlots"] = cpu_lo
    info["hmnSlotsHi"] = hmn_hi
    info["cpuSlotsHi"] = cpu_hi

    # Assemble area table and 4-byte padded area payloads
    head_off = FILE_HEADER_SIZE + RECORDING_INFO_STRUCT.size
    table_off = head_off + RECORDING_HEAD_STRUCT.size
    area_count = len(areas)
    area_data_off = table_off + area_count * AREA_ENTRY_STRUCT.size
    area_table_buf = bytearray()
    area_body_buf = bytearray()
    cur = area_data_off
    for a in areas:
        raw = bytes(a["bytes"])
        room = padded4(len(raw))
        area_table_buf.extend(AREA_ENTRY_STRUCT.pack(a["id"], a["generation"], len(raw), cur))
        area_body_buf.extend(raw)
        if room > len(raw):
            area_body_buf.extend(b"\x00" * (room - len(raw)))
        cur += room

    placements_off = cur
    place_buf = bytearray()
    for p in placements[:2]:
        place_buf.extend(PLACEMENT_STRUCT.pack(
            float(p["x"]),
            float(p["y"]),
            float(p["z"]),
            float(p["lr"]),
            float(p["damage"]),
            float(p["shield"]) if p.get("haveShield", 0) else 0.0,
            1 if p.get("haveShield", 0) else 0,
            b"\x00" * 7,
        ))

    slots_buf = bytearray()
    for s in slots:
        slots_buf.extend(_pack_tmr_slot_v2(s))

    logical_size = placements_off + len(place_buf) + len(slots_buf)
    if logical_size > RECORDING_TEMP_MAX:
        raise CliError("encoded .tmr size %d exceeds Wii cap %d" % (logical_size, RECORDING_TEMP_MAX))

    name_enc = info.get("name", "recording").encode("latin-1", "replace")[:31]
    name_padded = name_enc + b"\x00" * (32 - len(name_enc))
    hmn_sel = info.get("hmnSelect", [0, 0])
    cpu_sel = info.get("cpuSelect", [0, 0])

    buf = bytearray(padded32(logical_size))
    RECORDING_INFO_STRUCT.pack_into(
        buf,
        FILE_HEADER_SIZE,
        name_padded,
        int(info.get("hmnKind", 0)) & 0xFF,
        int(info.get("hmnColorFile", 0)) & 0xFF,
        int(info.get("hmnColor", 0)) & 0xFF,
        int(info.get("hmnIcon", info.get("hmnKind", 0))) & 0xFF,
        int(info.get("cpuKind", 7)) & 0xFF,
        int(info.get("cpuColorFile", 0)) & 0xFF,
        int(info.get("cpuColor", 0)) & 0xFF,
        int(info.get("cpuIcon", info.get("cpuKind", 7))) & 0xFF,
        int(info.get("stage", 2)) & 0xFFFF,
        int(info.get("altStage", 0)) & 0xFFFF,
        int(info["frames"]) & 0xFFFF,
        int(info["hmnSlots"]) & 0xFF,
        int(info["cpuSlots"]) & 0xFF,
        int(info.get("year", 2026)) & 0xFFFF,
        int(info.get("month", 1)) & 0xFF,
        int(info.get("day", 1)) & 0xFF,
        int(info.get("hour", 0)) & 0xFF,
        int(info.get("minute", 0)) & 0xFF,
        int(info.get("second", 0)) & 0xFF,
        int(info.get("hasSelect", 0)) & 0xFF,
        int(hmn_sel[0]) & 0xFF,
        int(hmn_sel[1]) & 0xFF,
        int(cpu_sel[0]) & 0xFF,
        int(cpu_sel[1]) & 0xFF,
        int(info.get("hazardOff", 0)) & 0xFF,
        int(info["hmnSlotsHi"]) & 0xFF,
        int(info["cpuSlotsHi"]) & 0xFF,
        int(info.get("flags", info.get("reserved", 0))) & 0xFF,
    )
    RECORDING_HEAD_STRUCT.pack_into(buf, head_off, area_count, len(slots), placements_off)
    buf[table_off:table_off + len(area_table_buf)] = area_table_buf
    buf[area_data_off:area_data_off + len(area_body_buf)] = area_body_buf
    buf[placements_off:placements_off + len(place_buf)] = place_buf
    slots_off = placements_off + len(place_buf)
    buf[slots_off:slots_off + len(slots_buf)] = slots_buf

    FILE_HEADER_STRUCT.pack_into(
        buf, 0, RECORDING_MAGIC, RECORDING_FORMAT_V2, FILE_HEADER_SIZE, logical_size, 0, 0, b"\x00" * 12
    )
    csum = fnv1a_32(buf[CHECKSUM_FROM:logical_size])
    struct.pack_into(">I", buf, 12, csum)
    return bytes(buf)


def tmr_trim(rec, start, end, side="both", slot=None):
    """Trim frame range [start, end) on matching slots, rebasing trimmed slots to 0."""
    if start < 0 or end <= start:
        raise CliError("invalid trim range: --start=%d --end=%d" % (start, end))
    side_filter = {"hmn": {0}, "cpu": {1}, "both": {0, 1}}.get(side)
    if side_filter is None:
        raise CliError("invalid --side %r (expected hmn, cpu, or both)" % side)
    if slot is not None and not (1 <= slot <= RECORDING_SLOT_COUNT):
        raise CliError("--slot must be in 1..12, got %d" % slot)

    new_slots = []
    for sl in rec["slots"]:
        matches = (sl["side"] in side_filter) and (slot is None or sl["slot"] == slot)
        if not matches:
            new_slots.append(dict(sl))
            continue
        s0 = sl["start"]
        s1 = sl["end"]
        lo = max(s0, start)
        hi = min(s1, end)
        if lo >= hi:
            continue
        sliced = sl["frames"][lo - s0:hi - s0]
        ns = dict(sl)
        ns["start"] = lo - start
        ns["end"] = hi - start
        ns["frames"] = sliced
        ns["frameCount"] = len(sliced)
        new_slots.append(ns)

    out = dict(rec)
    out["slots"] = new_slots
    return out


def tmr_mirror(rec):
    """Horizontally mirror stick X, C-stick X, and fighter placements."""
    new_slots = []
    for sl in rec["slots"]:
        mirrored_frames = []
        for btns, fx, fy, fcx, fcy, fl, fr, press in sl["frames"]:
            # Also swap left/right side-taunt direction bits if present
            b = btns
            has_l = bool(b & 0x2000)
            has_r = bool(b & 0x4000)
            if has_l != has_r:
                b ^= 0x6000
            mirrored_frames.append((
                b,
                _f32_zero_pos(-fx),
                fy,
                _f32_zero_pos(-fcx),
                fcy,
                fl,
                fr,
                press,
            ))
        ns = dict(sl)
        ns["frames"] = mirrored_frames
        new_slots.append(ns)

    new_places = []
    for p in rec["placements"]:
        np = dict(p)
        np["x"] = _f32_zero_pos(-p["x"])
        np["lr"] = _f32_zero_pos(-p["lr"])
        new_places.append(np)

    out = dict(rec)
    out["slots"] = new_slots
    out["placements"] = new_places
    return out


def _parse_slot_spec(spec, default_side):
    s = str(spec).strip().lower()
    if ":" in s:
        side_s, num_s = s.split(":", 1)
        if side_s not in ("hmn", "cpu"):
            raise CliError("invalid side prefix in slot spec %r" % spec)
        side_val = 0 if side_s == "hmn" else 1
    else:
        num_s = s
        side_val = default_side
    try:
        slot_num = int(num_s)
    except ValueError:
        raise CliError("invalid slot number in %r" % spec)
    if not (1 <= slot_num <= RECORDING_SLOT_COUNT):
        raise CliError("slot number must be in 1..12, got %d" % slot_num)
    return side_val, slot_num - 1


def tmr_remap(rec, swap_sides=False, move_slot=None, side="both"):
    """Swap HMN/CPU sides and/or move a slot to a new side/index."""
    out = {
        "info": dict(rec["info"]),
        "areas": [dict(a) for a in rec["areas"]],
        "placements": [dict(p) for p in rec["placements"]],
        "slots": [dict(s) for s in rec["slots"]],
    }
    if swap_sides:
        info = out["info"]
        for k1, k2 in (
            ("hmnKind", "cpuKind"),
            ("hmnColorFile", "cpuColorFile"),
            ("hmnColor", "cpuColor"),
            ("hmnIcon", "cpuIcon"),
            ("hmnSelect", "cpuSelect"),
        ):
            info[k1], info[k2] = info[k2], info[k1]
        out["placements"][0], out["placements"][1] = out["placements"][1], out["placements"][0]
        for s in out["slots"]:
            s["side"] ^= 1
            s["sideName"] = "hmn" if s["side"] == 0 else "cpu"

    if move_slot is not None:
        src_spec, dst_spec = move_slot
        if ":" in str(src_spec) or ":" in str(dst_spec):
            def_s = 0 if side == "hmn" else 1
            s_side, s_idx = _parse_slot_spec(src_spec, def_s)
            d_side, d_idx = _parse_slot_spec(dst_spec, s_side)
            moves = [((s_side, s_idx), (d_side, d_idx))]
        else:
            sides = [0] if side == "hmn" else ([1] if side == "cpu" else [0, 1])
            _, s_idx = _parse_slot_spec(src_spec, 0)
            _, d_idx = _parse_slot_spec(dst_spec, 0)
            moves = [((sd, s_idx), (sd, d_idx)) for sd in sides]

        by_key = {(s["side"], s["index"]): s for s in out["slots"]}
        moved_any = False
        for src_k, dst_k in moves:
            if src_k in by_key:
                sl = dict(by_key.pop(src_k))
                sl["side"] = dst_k[0]
                sl["sideName"] = "hmn" if dst_k[0] == 0 else "cpu"
                sl["index"] = dst_k[1]
                sl["slot"] = dst_k[1] + 1
                by_key[dst_k] = sl
                moved_any = True
        if not moved_any:
            raise CliError("source slot %r not populated" % src_spec)
        out["slots"] = list(by_key.values())
    return out


def tmr_merge(rec_a, rec_b, prefer="b"):
    """Merge populated slots from two recordings."""
    if prefer not in ("a", "b"):
        raise CliError("--prefer must be 'a' or 'b'")
    by_key = {}
    first, second = (rec_a, rec_b) if prefer == "b" else (rec_b, rec_a)
    for sl in first["slots"]:
        by_key[(sl["side"], sl["index"])] = dict(sl)
    for sl in second["slots"]:
        by_key[(sl["side"], sl["index"])] = dict(sl)
    out = {
        "info": dict(rec_a["info"]),
        "areas": [dict(a) for a in rec_a["areas"]],
        "placements": [dict(p) for p in rec_a["placements"]],
        "slots": list(by_key.values()),
    }
    return out


# ---- TAS / Lab Script Compiler ----

_TAS_BUTTON_MAP = {
    "A": 0x0001,
    "ATTACK": 0x0001,
    "B": 0x0002,
    "SPECIAL": 0x0002,
    "X": 0x0004,
    "Y": 0x0004,
    "JUMP": 0x0004,
    "SHIELD": 0x0008,
    "GUARD": 0x0008,
    "Z": 0x0009,
    "GRAB": 0x0009,
    "SMASH": 0x0020,
    "CSTICK": 0x0100,
    "DUP": 0x0400,
    "TAUNT_UP": 0x0400,
    "DLEFT": 0x2800,
    "TAUNT_LEFT": 0x2800,
    "DRIGHT": 0x4800,
    "TAUNT_RIGHT": 0x4800,
    "DDOWN": 0x1000,
    "TAUNT_DOWN": 0x1000,
    "TAPJUMP": 0x8000,
    "FLICK": 0x8000,
}


def _strip_tas_comments(text):
    out_lines = []
    for line in text.splitlines():
        for marker in ("#", "//"):
            pos = line.find(marker)
            if pos >= 0:
                line = line[:pos]
        out_lines.append(line)
    return "\n".join(out_lines)


def _tokenize_tas_script(text):
    """Tokenize into statements and block braces '{' / '}'."""
    cleaned = _strip_tas_comments(text)
    tokens = []
    i = 0
    n = len(cleaned)
    while i < n:
        ch = cleaned[i]
        if ch in " \t\r\n;":
            i += 1
            continue
        if ch in "{}":
            tokens.append(ch)
            i += 1
            continue
        # Read a statement up to newline, ';', '{', or '}'
        start = i
        paren_depth = 0
        while i < n:
            c = cleaned[i]
            if c == "(":
                paren_depth += 1
            elif c == ")":
                paren_depth = max(0, paren_depth - 1)
            elif paren_depth == 0 and c in "\r\n;{}":
                break
            i += 1
        stmt = cleaned[start:i].strip()
        if stmt:
            tokens.append(stmt)
    return tokens


def _parse_tas_expr(expr):
    """Parse a frame input expression like 'LSTICK(1.0, 0.0) + X + L(0.5)'."""
    btns = 0
    x = y = cx = cy = l_val = r_val = 0.0

    # Split on '+' outside parentheses
    parts = []
    cur = []
    depth = 0
    for ch in expr:
        if ch == "(":
            depth += 1
            cur.append(ch)
        elif ch == ")":
            depth -= 1
            cur.append(ch)
        elif ch == "+" and depth == 0:
            tok = "".join(cur).strip()
            if tok:
                parts.append(tok)
            cur = []
        else:
            cur.append(ch)
    tail = "".join(cur).strip()
    if tail:
        parts.append(tail)

    func_re = re.compile(r"^([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)$")
    for part in parts:
        m = func_re.match(part)
        if m:
            fn = m.group(1).upper()
            args = [a.strip() for a in m.group(2).split(",") if a.strip()]
            if fn in ("LSTICK", "STICK"):
                if len(args) != 2:
                    raise CliError("%s expects 2 arguments (x, y)" % fn)
                x = float(args[0])
                y = float(args[1])
                if not (_finite_in(x, -1.0, 1.0) and _finite_in(y, -1.0, 1.0)):
                    raise CliError("%s values must be in [-1.0, 1.0]" % fn)
            elif fn in ("CSTICK", "C"):
                if len(args) != 2:
                    raise CliError("%s expects 2 arguments (cx, cy)" % fn)
                cx = float(args[0])
                cy = float(args[1])
                if not (_finite_in(cx, -1.0, 1.0) and _finite_in(cy, -1.0, 1.0)):
                    raise CliError("%s values must be in [-1.0, 1.0]" % fn)
                if cx != 0.0 or cy != 0.0:
                    btns |= 0x0100
            elif fn in ("L", "R"):
                if len(args) != 1:
                    raise CliError("%s expects 1 argument (0.0..1.0)" % fn)
                v = float(args[0])
                if not _finite_in(v, 0.0, 1.0):
                    raise CliError("%s trigger value must be in [0.0, 1.0]" % fn)
                if fn == "L":
                    l_val = v
                else:
                    r_val = v
                if v > 0.0:
                    btns |= 0x0008
            else:
                raise CliError("unknown input function %r in script" % fn)
            continue

        for sub in part.split():
            u = sub.upper()
            if u in ("NEUTRAL", "NONE", "_"):
                continue
            elif u == "L":
                btns |= 0x0008
                l_val = 1.0
            elif u == "R":
                btns |= 0x0008
                r_val = 1.0
            elif u == "LEFT":
                x = -1.0
            elif u == "RIGHT":
                x = 1.0
            elif u == "UP":
                y = 1.0
            elif u == "DOWN":
                y = -1.0
            elif u == "CLEFT":
                cx = -1.0
                btns |= 0x0100
            elif u == "CRIGHT":
                cx = 1.0
                btns |= 0x0100
            elif u == "CUP":
                cy = 1.0
                btns |= 0x0100
            elif u == "CDOWN":
                cy = -1.0
                btns |= 0x0100
            elif u in _TAS_BUTTON_MAP:
                btns |= _TAS_BUTTON_MAP[u]
            elif u.startswith("0X"):
                try:
                    btns |= int(u, 16) & 0xFFFF
                except ValueError:
                    raise CliError("invalid hex button mask %r" % sub)
            else:
                raise CliError("unknown input token %r in script" % sub)

    return (btns, _f32_zero_pos(x), _f32_zero_pos(y), _f32_zero_pos(cx), _f32_zero_pos(cy),
            _f32_zero_pos(l_val), _f32_zero_pos(r_val))


def compile_tas_script(text, hmn=None, cpu=None, stage=None, slot=None, side=None, name=None):
    """Compile a TAS/Lab text script into a recording dict ready for encode_tmr_v2()."""
    tokens = _tokenize_tas_script(text)
    meta = {
        "hmn": 0,
        "cpu": 7,
        "stage": 2,
        "slot": 1,
        "side": "cpu",
        "name": "script",
    }
    raw_frames = []

    wait_re = re.compile(r"^wait\s+(\d+)f?$", re.IGNORECASE)
    repeat_re = re.compile(r"^repeat\s+(\d+)$", re.IGNORECASE)
    frame_re = re.compile(r"^(\d+)f?\s*:\s*(.*)$", re.IGNORECASE)
    dir_re = re.compile(r"^@([A-Za-z_]+)\s+(.+)$")

    def exec_block(idx, top_level):
        out_f = []
        while idx < len(tokens):
            tok = tokens[idx]
            if tok == "}":
                if top_level:
                    raise CliError("unexpected '}' in script")
                return out_f, idx + 1
            if tok == "{":
                raise CliError("unexpected '{' without repeat")
            md = dir_re.match(tok)
            if md:
                key = md.group(1).lower()
                val = md.group(2).strip()
                if key == "hmn":
                    meta["hmn"] = resolve_character_id(val)
                elif key == "cpu":
                    meta["cpu"] = resolve_character_id(val)
                elif key == "stage":
                    meta["stage"] = resolve_stage_id(val)
                elif key == "slot":
                    meta["slot"] = int(val)
                elif key == "side":
                    meta["side"] = val.lower()
                elif key == "name":
                    meta["name"] = val[:31]
                else:
                    raise CliError("unknown directive @%s" % key)
                idx += 1
                continue
            mr = repeat_re.match(tok)
            if mr:
                count = int(mr.group(1))
                if idx + 1 >= len(tokens) or tokens[idx + 1] != "{":
                    raise CliError("'repeat %d' must be followed by '{'" % count)
                body, idx = exec_block(idx + 2, False)
                if len(out_f) + len(body) * count > RECORDING_MAX_FRAMES:
                    raise CliError("script exceeds maximum %d frames" % RECORDING_MAX_FRAMES)
                for _ in range(count):
                    out_f.extend(body)
                continue
            mw = wait_re.match(tok)
            if mw:
                cnt = int(mw.group(1))
                if len(out_f) + cnt > RECORDING_MAX_FRAMES:
                    raise CliError("script exceeds maximum %d frames" % RECORDING_MAX_FRAMES)
                out_f.extend([(0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0)] * cnt)
                idx += 1
                continue
            mf = frame_re.match(tok)
            if mf:
                cnt = int(mf.group(1))
                expr = mf.group(2).strip()
                if cnt <= 0:
                    raise CliError("frame count must be >= 1, got %d" % cnt)
                if len(out_f) + cnt > RECORDING_MAX_FRAMES:
                    raise CliError("script exceeds maximum %d frames" % RECORDING_MAX_FRAMES)
                inp = _parse_tas_expr(expr)
                out_f.extend([inp] * cnt)
                idx += 1
                continue
            raise CliError("cannot parse script statement: %r" % tok)
        if not top_level:
            raise CliError("unclosed '{' in repeat block")
        return out_f, idx

    raw_frames, _ = exec_block(0, True)
    if not raw_frames:
        raise CliError("script produced 0 frames")

    # Apply explicit CLI overrides over script directives
    if hmn is not None:
        meta["hmn"] = resolve_character_id(hmn)
    if cpu is not None:
        meta["cpu"] = resolve_character_id(cpu)
    if stage is not None:
        meta["stage"] = resolve_stage_id(stage)
    if slot is not None:
        meta["slot"] = int(slot)
    if side is not None:
        meta["side"] = side.lower()
    if name is not None:
        meta["name"] = name[:31]

    if meta["side"] not in ("hmn", "cpu"):
        raise CliError("--side must be 'hmn' or 'cpu', got %r" % meta["side"])
    if not (1 <= meta["slot"] <= RECORDING_SLOT_COUNT):
        raise CliError("--slot must be in 1..12, got %d" % meta["slot"])

    # Compute P+ L/R press transition state across frames
    final_frames = []
    prev_l = prev_r = 0.0
    for btns, fx, fy, fcx, fcy, fl, fr in raw_frames:
        press = _press_state(prev_l, prev_r, fl, fr)
        final_frames.append((btns, fx, fy, fcx, fcy, fl, fr, press))
        prev_l, prev_r = fl, fr

    now = datetime.datetime.now(datetime.timezone.utc)
    side_id = 0 if meta["side"] == "hmn" else 1
    return {
        "info": {
            "name": meta["name"],
            "hmnKind": meta["hmn"],
            "hmnColorFile": 0,
            "hmnColor": 0,
            "hmnIcon": meta["hmn"],
            "cpuKind": meta["cpu"],
            "cpuColorFile": 0,
            "cpuColor": 0,
            "cpuIcon": meta["cpu"],
            "stage": meta["stage"],
            "altStage": 0,
            "frames": len(final_frames),
            "hmnSlots": 0,
            "cpuSlots": 0,
            "year": now.year,
            "month": now.month,
            "day": now.day,
            "hour": now.hour,
            "minute": now.minute,
            "second": now.second,
            "hasSelect": 0,
            "hmnSelect": [0, 0],
            "cpuSelect": [0, 0],
            "hazardOff": 0,
            "hmnSlotsHi": 0,
            "cpuSlotsHi": 0,
            "flags": 0,
            "fromMatchReplay": False,
            "reserved": 0,
        },
        "areas": default_recording_areas(),
        "placements": [
            {"x": -20.0, "y": 0.0, "z": 0.0, "lr": 1.0, "damage": 0.0, "shield": 60.0, "haveShield": 1},
            {"x": 20.0, "y": 0.0, "z": 0.0, "lr": -1.0, "damage": 0.0, "shield": 60.0, "haveShield": 1},
        ],
        "slots": [{
            "side": side_id,
            "sideName": meta["side"],
            "index": meta["slot"] - 1,
            "slot": meta["slot"],
            "start": 0,
            "end": len(final_frames),
            "frameCount": len(final_frames),
            "frames": final_frames,
        }],
    }


# ---- Dolphin .dtm Importer ----

DTM_MAGIC = b"DTM\x1a"
DTM_HEADER_BYTES = 256


def _dtm_stick_norm(raw_byte):
    v = (raw_byte - 128) / 80.0
    if v > 1.0:
        v = 1.0
    elif v < -1.0:
        v = -1.0
    return _f32_zero_pos(v)


def _dtm_trigger_norm(raw_byte, digital):
    if raw_byte > 0:
        return min(1.0, raw_byte / 150.0)
    return 1.0 if digital else 0.0


def _convert_dtm_port_stream(raw_states):
    """Convert list of 8-byte Dolphin GC ControllerStates into P+ recording frames."""
    frames = []
    prev_l = prev_r = 0.0
    prev_c_active = False
    for st in raw_states:
        b0, b1, trig_l, trig_r, ax, ay, cx_b, cy_b = st
        btns = 0
        if b0 & 0x02:  # A
            btns |= 0x0001
        if b0 & 0x04:  # B
            btns |= 0x0002
        if b0 & 0x18:  # X or Y
            btns |= 0x0004
        if b0 & 0x20:  # Z -> Attack | Guard
            btns |= 0x0009
        if b0 & 0x40:  # D-Up
            btns |= 0x0400
        if b0 & 0x80:  # D-Down
            btns |= 0x1000
        if b1 & 0x01:  # D-Left
            btns |= 0x2800
        if b1 & 0x02:  # D-Right
            btns |= 0x4800
        dig_l = bool(b1 & 0x04)
        dig_r = bool(b1 & 0x08)

        fx = _dtm_stick_norm(ax)
        fy = _dtm_stick_norm(ay)
        fcx = _dtm_stick_norm(cx_b)
        fcy = _dtm_stick_norm(cy_b)
        fl = _dtm_trigger_norm(trig_l, dig_l)
        fr = _dtm_trigger_norm(trig_r, dig_r)
        if dig_l or dig_r or fl > 0.0 or fr > 0.0:
            btns |= 0x0008

        c_active = (abs(fcx) >= 0.35) or (abs(fcy) >= 0.35)
        if c_active:
            btns |= 0x0100
            if not prev_c_active:
                btns |= 0x0021  # kAttack | kSmash rising edge
        prev_c_active = c_active

        press = _press_state(prev_l, prev_r, fl, fr)
        frames.append((btns, fx, fy, fcx, fcy, fl, fr, press))
        prev_l, prev_r = fl, fr
    return frames


def import_dtm(
    dtm_bytes,
    start_frame=0,
    frames=None,
    p1_port=0,
    p2_port=1,
    hmn=0,
    cpu=7,
    stage=2,
    slot=1,
    name="dtm-import",
):
    """Parse a Dolphin .dtm movie slice and return a recording dict for encode_tmr_v2()."""
    if len(dtm_bytes) < DTM_HEADER_BYTES:
        raise CliError(".dtm file truncated (%d B < 256 B header)" % len(dtm_bytes))
    if dtm_bytes[:4] != DTM_MAGIC:
        raise CliError("invalid .dtm magic: expected DTM\\x1a")
    if not (0 <= p1_port <= 3) or not (0 <= p2_port <= 3):
        raise CliError("GC controller ports must be in 0..3")
    if not (1 <= slot <= RECORDING_SLOT_COUNT):
        raise CliError("--slot must be in 1..12, got %d" % slot)

    game_id = dtm_bytes[4:10].split(b"\x00", 1)[0].decode("ascii", "replace")
    num_ctrl = dtm_bytes[11]
    if (num_ctrl & 0xF0) != 0:
        raise CliError(
            ".dtm header enables Wiimote ports (byte 0x0B = 0x%02X); variable-stride Wiimote .dtm files are not supported"
            % num_ctrl
        )
    gc_ports = [p for p in range(4) if (num_ctrl & (1 << p))]
    if not gc_ports:
        raise CliError(".dtm header indicates 0 connected GameCube controllers (byte 0x0B = 0x%02X)" % num_ctrl)

    stride = 8 * len(gc_ports)
    payload = dtm_bytes[DTM_HEADER_BYTES:]
    total_avail = len(payload) // stride
    if start_frame < 0 or start_frame >= total_avail:
        raise CliError("start frame %d out of bounds (available %d frames)" % (start_frame, total_avail))
    if frames is None:
        count = min(total_avail - start_frame, RECORDING_MAX_FRAMES)
    else:
        count = int(frames)
        if count <= 0:
            raise CliError("--frames must be >= 1")
        if start_frame + count > total_avail:
            raise CliError(
                "requested slice [%d..%d) exceeds available %d frames"
                % (start_frame, start_frame + count, total_avail)
            )
        if count > RECORDING_MAX_FRAMES:
            raise CliError("slice length %d exceeds max .tmr length %d" % (count, RECORDING_MAX_FRAMES))

    port_to_ord = {p: idx for idx, p in enumerate(gc_ports)}
    slots = []
    for side_id, port_num in ((0, p1_port), (1, p2_port)):
        if port_num not in port_to_ord:
            continue
        p_ord = port_to_ord[port_num]
        raw_states = []
        for fi in range(start_frame, start_frame + count):
            off = fi * stride + p_ord * 8
            raw_states.append(struct.unpack_from("<8B", payload, off))
        converted = _convert_dtm_port_stream(raw_states)
        slots.append({
            "side": side_id,
            "sideName": "hmn" if side_id == 0 else "cpu",
            "index": slot - 1,
            "slot": slot,
            "start": 0,
            "end": len(converted),
            "frameCount": len(converted),
            "frames": converted,
        })
    if not slots:
        raise CliError(
            "neither p1-port (%d) nor p2-port (%d) is active in .dtm (active GC ports: %s)"
            % (p1_port, p2_port, gc_ports)
        )

    now = datetime.datetime.now(datetime.timezone.utc)
    return {
        "dtmMeta": {
            "gameId": game_id,
            "activeGcPorts": gc_ports,
            "totalFrames": total_avail,
            "sliceStart": start_frame,
            "sliceFrames": count,
        },
        "info": {
            "name": name[:31],
            "hmnKind": resolve_character_id(hmn),
            "hmnColorFile": 0,
            "hmnColor": 0,
            "hmnIcon": resolve_character_id(hmn),
            "cpuKind": resolve_character_id(cpu),
            "cpuColorFile": 0,
            "cpuColor": 0,
            "cpuIcon": resolve_character_id(cpu),
            "stage": resolve_stage_id(stage),
            "altStage": 0,
            "frames": count,
            "hmnSlots": 0,
            "cpuSlots": 0,
            "year": now.year,
            "month": now.month,
            "day": now.day,
            "hour": now.hour,
            "minute": now.minute,
            "second": now.second,
            "hasSelect": 0,
            "hmnSelect": [0, 0],
            "cpuSelect": [0, 0],
            "hazardOff": 0,
            "hmnSlotsHi": 0,
            "cpuSlotsHi": 0,
            "flags": 0,
            "fromMatchReplay": False,
            "reserved": 0,
        },
        "areas": default_recording_areas(),
        "placements": [
            {"x": -20.0, "y": 0.0, "z": 0.0, "lr": 1.0, "damage": 0.0, "shield": 60.0, "haveShield": 1},
            {"x": 20.0, "y": 0.0, "z": 0.0, "lr": -1.0, "damage": 0.0, "shield": 60.0, "haveShield": 1},
        ],
        "slots": slots,
    }


# ---- Brawl Online .brep Replay Parser & .tmr v2 Moment Extractor ----

BREP_MAGIC = b"\x89BRP\r\n\x1a\n"
BREP_HEADER_SIZE = 32
BREP_CHUNK_HEADER_SIZE = 20
BREP_TRAILER_SIZE = 16
BREP_TRAILER_MAGIC = b"BRPT"
BREP_FLAG_DEFLATE = 1
BREP_FLAG_CRITICAL = 2
BREP_PAD_SIZE = 0x40
BREP_MAX_CHUNK_RAW = 8 << 20
BREP_KNOWN_CHUNKS = {b"INFO", b"SETP", b"FTSP", b"FRMS", b"FTRM", b"EVNT", b"ENDG"}


def _brep_stick_norm(signed_val):
    v = float(signed_val) / 80.0
    if v > 1.0:
        v = 1.0
    elif v < -1.0:
        v = -1.0
    return _f32_zero_pos(v)


def _convert_gf_pad_stream(pad_blobs):
    """Convert big-endian 64-byte gfPadStatus records into P+ recording frames."""
    frames = []
    prev_l = prev_r = 0.0
    prev_c_active = False
    for pad in pad_blobs:
        if len(pad) < BREP_PAD_SIZE:
            raise CliError("gfPadStatus frame shorter than %d bytes" % BREP_PAD_SIZE)
        raw_btns = struct.unpack_from(">I", pad, 0)[0]
        sx, sy, cx, cy = struct.unpack_from("4b", pad, 0x30)
        la, ra = pad[0x34], pad[0x35]

        btns = 0
        if raw_btns & 0x0100:  # A
            btns |= 0x0001
        if raw_btns & 0x0200:  # B
            btns |= 0x0002
        if raw_btns & 0x0C00:  # X or Y
            btns |= 0x0004
        if raw_btns & 0x0010:  # Z -> Attack | Guard
            btns |= 0x0009
        if raw_btns & 0x0008:  # D-Up
            btns |= 0x0400
        if raw_btns & 0x0004:  # D-Down
            btns |= 0x1000
        if raw_btns & 0x0001:  # D-Left
            btns |= 0x2800
        if raw_btns & 0x0002:  # D-Right
            btns |= 0x4800
        dig_l = bool(raw_btns & 0x0040)
        dig_r = bool(raw_btns & 0x0020)

        fx = _brep_stick_norm(sx)
        fy = _brep_stick_norm(sy)
        fcx = _brep_stick_norm(cx)
        fcy = _brep_stick_norm(cy)
        fl = _dtm_trigger_norm(la, dig_l)
        fr = _dtm_trigger_norm(ra, dig_r)
        if dig_l or dig_r or fl > 0.0 or fr > 0.0:
            btns |= 0x0008

        c_active = (abs(fcx) >= 0.35) or (abs(fcy) >= 0.35)
        if c_active:
            btns |= 0x0100
            if not prev_c_active:
                btns |= 0x0021
        prev_c_active = c_active

        press = _press_state(prev_l, prev_r, fl, fr)
        frames.append((btns, fx, fy, fcx, fcy, fl, fr, press))
        prev_l, prev_r = fl, fr
    return frames


def parse_brep(data, decode_frames=True, decode_fighters=True):
    """Parse and validate a Brawl Online .brep replay container."""
    if len(data) < BREP_HEADER_SIZE:
        raise CliError(".brep file too short (%d B < %d B header)" % (len(data), BREP_HEADER_SIZE))
    if data[:8] != BREP_MAGIC:
        raise CliError("invalid .brep magic")
    major, minor, hdr_size = struct.unpack_from("<HHI", data, 8)
    if major != 1:
        raise CliError("unsupported .brep major version %d (expected 1)" % major)
    if hdr_size < BREP_HEADER_SIZE or hdr_size > len(data):
        raise CliError("invalid .brep header size %d" % hdr_size)
    game_uid = data[16:32].hex()

    # Check optional 16-byte BRPT trailer at EOF.
    end_off = len(data)
    trailer_ok = False
    trailer_endg_off = None
    trailer_last_frame = None
    if len(data) >= hdr_size + BREP_TRAILER_SIZE and data[-BREP_TRAILER_SIZE:-BREP_TRAILER_SIZE + 4] == BREP_TRAILER_MAGIC:
        tr_bytes = data[-BREP_TRAILER_SIZE:]
        _, endg_off, last_f, tr_crc = struct.unpack_from("<4sIII", tr_bytes, 0)
        if (zlib.crc32(tr_bytes[:12]) & 0xFFFFFFFF) == tr_crc:
            trailer_ok = True
            trailer_endg_off = endg_off
            trailer_last_frame = last_f
            end_off = len(data) - BREP_TRAILER_SIZE

    info_json = None
    setup_json = None
    ftsp_json = None
    endg_json = None
    events = []
    first_frame = 0
    ports_mask = 0
    port_pads = {}  # port_idx (0..3) -> list[bytes(64)]
    fighter_block = 0
    fighter_ports = []
    fighter_frames = {}  # port_idx (0..3) -> bytearray
    fighter_count = 0
    truncated = False
    truncated_why = ""
    chunk_count = 0
    endg_at = None

    off = hdr_size
    while off + BREP_CHUNK_HEADER_SIZE <= end_off:
        at = off
        ctype, flags, stored_len, raw_len, crc_exp = struct.unpack_from("<4sIIII", data, off)
        off += BREP_CHUNK_HEADER_SIZE
        if off + stored_len > end_off:
            truncated = True
            truncated_why = "truncated chunk %r at %d" % (ctype, at)
            break
        stored = data[off:off + stored_len]
        off += stored_len
        chunk_count += 1
        crc_got = zlib.crc32(stored) & 0xFFFFFFFF
        if crc_got != crc_exp:
            if flags & BREP_FLAG_CRITICAL or ctype in (b"INFO", b"SETP"):
                raise CliError("CRC mismatch in %s chunk at offset %d" % (ctype.decode("ascii", "replace"), at))
            truncated = True
            truncated_why = "CRC mismatch in %s at %d" % (ctype.decode("ascii", "replace"), at)
            break
        if (flags & BREP_FLAG_CRITICAL) and ctype not in BREP_KNOWN_CHUNKS:
            raise CliError("unknown critical .brep chunk %r" % ctype)
        if raw_len > BREP_MAX_CHUNK_RAW:
            raise CliError("chunk %r raw length %d exceeds safety cap" % (ctype, raw_len))

        if flags & BREP_FLAG_DEFLATE:
            try:
                raw = zlib.decompress(stored)
            except zlib.error as exc:
                if ctype in (b"INFO", b"SETP"):
                    raise CliError("failed to inflate %s chunk: %s" % (ctype.decode("ascii", "replace"), exc))
                truncated = True
                truncated_why = "inflate failed for %s at %d" % (ctype.decode("ascii", "replace"), at)
                break
            if len(raw) != raw_len:
                raise CliError("inflated size mismatch for %s (%d != %d)" % (ctype.decode("ascii", "replace"), len(raw), raw_len))
        else:
            raw = stored

        if ctype == b"INFO":
            info_json = json.loads(raw.decode("utf-8"))
        elif ctype == b"SETP":
            setup_json = json.loads(raw.decode("utf-8"))
        elif ctype == b"FTSP":
            ftsp_json = json.loads(raw.decode("utf-8"))
        elif ctype == b"ENDG":
            endg_json = json.loads(raw.decode("utf-8"))
            endg_at = at
        elif ctype == b"EVNT":
            ev_doc = json.loads(raw.decode("utf-8"))
            if isinstance(ev_doc, dict) and isinstance(ev_doc.get("events"), list):
                events.extend(ev_doc["events"])
        elif ctype == b"FRMS" and decode_frames:
            if len(raw) < 8:
                truncated = True
                truncated_why = "FRMS chunk too short at %d" % at
                break
            ff, cnt, pmask, zero = struct.unpack_from("<IHBB", raw, 0)
            active_ports = [p for p in range(4) if (pmask >> p) & 1]
            if cnt == 0 or not active_ports or zero != 0:
                truncated = True
                truncated_why = "bad FRMS header at %d" % at
                break
            if not port_pads:
                first_frame = ff
                ports_mask = pmask
                for p in active_ports:
                    port_pads[p] = []
            elif pmask != ports_mask:
                raise CliError("FRMS ports bitmask changed mid-replay")
            pos = 8
            need = len(active_ports) * cnt * BREP_PAD_SIZE + cnt * 4 + 2
            if len(raw) < pos + need:
                truncated = True
                truncated_why = "FRMS payload truncated at %d" % at
                break
            for p in active_ports:
                prev = bytearray(BREP_PAD_SIZE)
                dst = port_pads[p]
                for fi in range(cnt):
                    chunk_pad = raw[pos:pos + BREP_PAD_SIZE]
                    pos += BREP_PAD_SIZE
                    if fi == 0:
                        cur = bytearray(chunk_pad)
                    else:
                        cur = bytearray(a ^ b for a, b in zip(chunk_pad, prev))
                    prev = cur
                    dst.append(bytes(cur))
        elif ctype == b"FTRM" and decode_fighters:
            if len(raw) < 16:
                continue
            ff, cnt, pmask, z0, z1, z2, blk = struct.unpack_from("<IIBBBBI", raw, 0)
            ap = [p for p in range(4) if (pmask >> p) & 1]
            if cnt == 0 or not ap or z0 or z1 or z2 or blk == 0:
                continue
            if len(raw) != 16 + len(ap) * cnt * blk:
                continue
            if fighter_block == 0:
                fighter_block = blk
                fighter_ports = ap
                for p in ap:
                    fighter_frames[p] = bytearray()
            if blk != fighter_block or ap != fighter_ports:
                continue
            pos = 16
            for p in ap:
                span = cnt * blk
                dec = bytearray(span)
                for k in range(span):
                    dec[k] = raw[pos + k] ^ dec[k - blk] if k >= blk else raw[pos + k]
                pos += span
                fighter_frames[p].extend(dec)
            fighter_count += cnt

    if info_json is None:
        raise CliError(".brep missing required INFO metadata chunk")

    active_ports = sorted(port_pads.keys())
    total_frames = len(port_pads[active_ports[0]]) if active_ports else 0

    # Auto-detect stock losses and heavy hits (>= 12%) from FTRM if available.
    moments = []
    if ftsp_json and fighter_count > 0 and fighter_block > 0:
        blks = {b["name"]: int(b["offset"]) for b in ftsp_json.get("blocks", []) if "name" in b and "offset" in b}
        if "owner" in blks and "status" in blks:
            ow_off = blks["owner"] + 0x24
            st_off = blks["status"] + 0x34
            prev_dead = {p: False for p in fighter_ports}
            prev_dmg = {p: 0.0 for p in fighter_ports}
            last_heavy = {p: -100 for p in fighter_ports}
            for fi in range(fighter_count):
                for p in fighter_ports:
                    base = fi * fighter_block
                    buf = fighter_frames[p]
                    if base + max(ow_off + 4, st_off + 4) > len(buf):
                        continue
                    dmg = struct.unpack_from(">f", buf, base + ow_off)[0]
                    status = struct.unpack_from(">i", buf, base + st_off)[0]
                    if not math.isfinite(dmg) or dmg < 0.0 or dmg > 999.9:
                        dmg = prev_dmg[p]
                    is_dead = (status == 0xBD)  # kStatusDead
                    if is_dead and not prev_dead[p]:
                        moments.append({"frame": first_frame + fi, "kind": "stock", "port": p + 1})
                    elif dmg >= prev_dmg[p] + 12.0 and (fi - last_heavy[p]) >= 20:
                        moments.append({
                            "frame": first_frame + fi,
                            "kind": "heavy_hit",
                            "port": p + 1,
                            "delta": round(dmg - prev_dmg[p], 1),
                        })
                        last_heavy[p] = fi
                    prev_dead[p] = is_dead
                    prev_dmg[p] = dmg

    stage_id = 0x02
    if isinstance(setup_json, dict) and isinstance(setup_json.get("match_setup"), dict):
        stage_id = int(setup_json["match_setup"].get("stage", 0x02))
    elif isinstance(info_json, dict) and "stageId" in info_json:
        stage_id = int(info_json["stageId"])

    return {
        "major": major,
        "minor": minor,
        "gameUid": game_uid,
        "chunks": chunk_count,
        "trailerValid": trailer_ok and (trailer_endg_off is None or endg_at == trailer_endg_off),
        "trailerLastFrame": trailer_last_frame,
        "truncated": truncated,
        "truncatedWhy": truncated_why,
        "firstFrame": first_frame,
        "totalFrames": total_frames,
        "durationSec": round(total_frames / 60.0, 2),
        "activePorts": active_ports,
        "stageId": stage_id,
        "stageName": stage_name(stage_id),
        "info": info_json,
        "setup": setup_json,
        "endg": endg_json,
        "events": events,
        "moments": moments,
        "hasFighterMemory": fighter_count > 0,
        "fighterFrames": fighter_count,
        "fighterBlock": fighter_block,
        "ftsp": ftsp_json,
        "_portPads": port_pads,
        "_fighterFrames": fighter_frames,
        "_fighterPorts": fighter_ports,
    }


def _brep_placement_at(parsed, port, rel_frame, fallback_x, fallback_lr):
    """Extract exact (x, y, z, lr, damage) from FTRM at rel_frame if present."""
    default = {"x": fallback_x, "y": 0.0, "z": 0.0, "lr": fallback_lr, "damage": 0.0, "shield": 60.0, "haveShield": 1}
    ftsp = parsed.get("ftsp")
    ff = parsed.get("_fighterFrames", {})
    blk = parsed.get("fighterBlock", 0)
    if not ftsp or port not in ff or blk <= 0 or rel_frame < 0 or rel_frame >= parsed.get("fighterFrames", 0):
        return default
    blks = {b["name"]: int(b["offset"]) for b in ftsp.get("blocks", []) if "name" in b and "offset" in b}
    if "posture" not in blks or "owner" not in blks:
        return default
    buf = ff[port]
    base = rel_frame * blk
    po = base + blks["posture"]
    ow = base + blks["owner"]
    if max(po + 0x44, ow + 0x28) > len(buf):
        return default
    x, y, z = struct.unpack_from(">3f", buf, po + 0x0C)
    lr = struct.unpack_from(">f", buf, po + 0x40)[0]
    dmg = struct.unpack_from(">f", buf, ow + 0x24)[0]
    if not (math.isfinite(x) and math.isfinite(y) and math.isfinite(z)):
        return default
    if not math.isfinite(dmg) or dmg < 0.0 or dmg > 999.0:
        dmg = 0.0
    lr_norm = -1.0 if lr < 0.0 else 1.0
    return {"x": x, "y": y, "z": z, "lr": lr_norm, "damage": dmg, "shield": 60.0, "haveShield": 1}


def extract_brep_moment(
    brep_bytes,
    start_frame=0,
    frames=300,
    hmn_port=None,
    cpu_port=None,
    slot=1,
    name=None,
):
    """Extract a [start_frame, start_frame+frames) moment from .brep into a .tmr v2 recording dict."""
    parsed = parse_brep(brep_bytes, decode_frames=True, decode_fighters=True)
    active = parsed["activePorts"]
    if not active:
        raise CliError(".brep contains no decoded FRMS controller frames")
    if not (1 <= slot <= RECORDING_SLOT_COUNT):
        raise CliError("--slot must be in 1..12, got %d" % slot)

    if hmn_port is None:
        hmn_port = active[0]
    if cpu_port is None:
        cpu_port = active[1] if len(active) > 1 else active[0]
    if hmn_port not in parsed["_portPads"] and cpu_port not in parsed["_portPads"]:
        raise CliError("selected ports (%d, %d) not in .brep active ports %s" % (hmn_port, cpu_port, active))

    total = parsed["totalFrames"]
    rel_start = start_frame - parsed["firstFrame"] if start_frame >= parsed["firstFrame"] else start_frame
    if rel_start < 0 or rel_start >= total:
        raise CliError("start frame %d out of bounds (available %d..%d)" % (start_frame, parsed["firstFrame"], parsed["firstFrame"] + total - 1))
    count = min(int(frames), total - rel_start, RECORDING_MAX_FRAMES)
    if count <= 0:
        raise CliError("--frames must be >= 1")

    players_info = {}
    for pl in parsed["info"].get("players", []):
        p0 = int(pl.get("port", 1)) - 1
        players_info[p0] = pl

    def char_for(port, fallback):
        pl = players_info.get(port, {})
        cid = pl.get("characterId")
        if isinstance(cid, int) and 0 <= cid <= 0xFF:
            return cid, int(pl.get("costume", 0)) & 0xFF
        return fallback, 0

    hmn_kind, hmn_costume = char_for(hmn_port, 0)
    cpu_kind, cpu_costume = char_for(cpu_port, 7)

    slots = []
    for side_id, port_num in ((0, hmn_port), (1, cpu_port)):
        if port_num not in parsed["_portPads"]:
            continue
        pad_slice = parsed["_portPads"][port_num][rel_start:rel_start + count]
        converted = _convert_gf_pad_stream(pad_slice)
        slots.append({
            "side": side_id,
            "sideName": "hmn" if side_id == 0 else "cpu",
            "index": slot - 1,
            "slot": slot,
            "start": 0,
            "end": len(converted),
            "frameCount": len(converted),
            "frames": converted,
        })

    placements = [
        _brep_placement_at(parsed, hmn_port, rel_start, -20.0, 1.0),
        _brep_placement_at(parsed, cpu_port, rel_start, 20.0, -1.0),
    ]
    now = datetime.datetime.now(datetime.timezone.utc)
    if name:
        rec_name = name
    else:
        def _short_tag(label, max_len):
            s = re.sub(r"[^A-Za-z0-9]", "", label)
            return s[:max_len] if s else "UNK"
        rec_name = "%s-%s-%s-%02d%02d-%02d%02d" % (
            _short_tag(character_name(hmn_kind), 5),
            _short_tag(character_name(cpu_kind), 5),
            _short_tag(stage_name(parsed["stageId"]), 4),
            now.month, now.day, now.hour, now.minute,
        )
    return {
        "brepMeta": {
            "stageId": parsed["stageId"],
            "stageName": parsed["stageName"],
            "hmnPort": hmn_port + 1,
            "cpuPort": cpu_port + 1,
            "startFrame": parsed["firstFrame"] + rel_start,
            "frames": count,
            "usedFighterMemory": parsed["hasFighterMemory"],
        },
        "info": {
            "name": rec_name[:31],
            "hmnKind": hmn_kind,
            "hmnColorFile": hmn_costume,
            "hmnColor": hmn_costume,
            "hmnIcon": hmn_kind,
            "cpuKind": cpu_kind,
            "cpuColorFile": cpu_costume,
            "cpuColor": cpu_costume,
            "cpuIcon": cpu_kind,
            "stage": parsed["stageId"],
            "altStage": 0,
            "frames": count,
            "hmnSlots": 0,
            "cpuSlots": 0,
            "year": now.year,
            "month": now.month,
            "day": now.day,
            "hour": now.hour,
            "minute": now.minute,
            "second": now.second,
            "hasSelect": 0,
            "hmnSelect": [0, 0],
            "cpuSelect": [0, 0],
            "hazardOff": 0,
            "hmnSlotsHi": 0,
            "cpuSlotsHi": 0,
            "flags": RECORDING_INFO_FLAG_REPLAY_MOMENT,
            "fromMatchReplay": True,
            "reserved": RECORDING_INFO_FLAG_REPLAY_MOMENT,
        },
        "areas": default_recording_areas(),
        "placements": placements,
        "slots": slots,
    }


# =============================================================================
# Subcommand 3: SD Card (Folder / File / FAT16-FAT32 sd.raw) Bests & Settings
# =============================================================================

BESTS_HEAD_V1_STRUCT = struct.Struct(">HH")
BESTS_HEAD_V2_STRUCT = struct.Struct(">HHHH")


class FatImage:
    """Minimal read-only FAT16/FAT32 SD card image reader (MBR + VFAT LFN)."""

    def __init__(self, path):
        self.f = open(path, "rb")
        try:
            self.base = 0
            bs = self._read(0, 512)
            if len(bs) < 512:
                raise CliError("FAT image smaller than 512 bytes")
            if bs[0x52:0x57] != b"FAT32" and bs[0x36:0x39] != b"FAT":
                # Check MBR partition table (entries 0..3)
                found_lba = 0
                for idx in range(4):
                    entry_off = 0x1BE + idx * 16
                    ptype = bs[entry_off + 4]
                    lba = struct.unpack_from("<I", bs, entry_off + 8)[0]
                    if ptype != 0 and lba > 0:
                        found_lba = lba
                        break
                if found_lba == 0:
                    raise CliError("not a recognized FAT16/FAT32 image")
                self.base = found_lba * 512
                bs = self._read(0, 512)
                if len(bs) < 512:
                    raise CliError("FAT partition boot sector truncated")
            self.f.seek(0, 2)
            file_size = self.f.tell()
            self.bps, self.spc, self.rsvd, self.nfats, self.rootent = struct.unpack_from("<HBHBH", bs, 11)
            if self.bps not in (512, 1024, 2048, 4096) or self.spc == 0:
                raise CliError("invalid FAT BPB geometry")
            fatsz16 = struct.unpack_from("<H", bs, 22)[0]
            fatsz32 = struct.unpack_from("<I", bs, 36)[0]
            self.fat32 = (fatsz16 == 0)
            self.fatsz = fatsz32 if self.fat32 else fatsz16
            self.rootclus = struct.unpack_from("<I", bs, 44)[0] if self.fat32 else 0
            self.rootsecs = (self.rootent * 32 + self.bps - 1) // self.bps
            self.fatstart = self.rsvd * self.bps
            self.rootstart = (self.rsvd + self.nfats * self.fatsz) * self.bps
            self.datastart = self.rootstart + self.rootsecs * self.bps
            self.csize = self.spc * self.bps
            fat_bytes = self.fatsz * self.bps
            if fat_bytes == 0 or fat_bytes > 64 * 1024 * 1024 or self.base + self.fatstart + fat_bytes > file_size:
                raise CliError("FAT table bounds exceed image size")
            self.fat = self._read(self.fatstart, fat_bytes)
        except Exception:
            self.f.close()
            raise

    def close(self):
        self.f.close()

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc_val, exc_tb):
        self.close()

    def _read(self, off, n):
        self.f.seek(self.base + off)
        return self.f.read(n)

    def _next(self, c):
        if self.fat32:
            if c * 4 + 4 > len(self.fat):
                return 0x0FFFFFFF
            return struct.unpack_from("<I", self.fat, c * 4)[0] & 0x0FFFFFFF
        if c * 2 + 2 > len(self.fat):
            return 0xFFFF
        return struct.unpack_from("<H", self.fat, c * 2)[0]

    def _chain(self, c):
        end = 0x0FFFFFF8 if self.fat32 else 0xFFF8
        visited = set()
        while 2 <= c < end and len(visited) < 1000000:
            if c in visited:
                raise CliError("corrupt FAT cluster chain loop at cluster %d" % c)
            visited.add(c)
            yield c
            c = self._next(c)

    def _clusters(self, c, size=None):
        out = bytearray()
        left = size
        for cl in self._chain(c):
            n = self.csize if left is None else min(self.csize, left)
            out.extend(self._read(self.datastart + (cl - 2) * self.csize, n))
            if left is not None:
                left -= n
                if left <= 0:
                    break
        return bytes(out)

    def _dirbytes(self, clus):
        if clus == 0 and not self.fat32:
            return self._read(self.rootstart, self.rootsecs * self.bps)
        return self._clusters(clus if clus else self.rootclus)

    def listdir(self, clus):
        data = self._dirbytes(clus)
        lfn = []
        for i in range(0, len(data), 32):
            e = data[i:i + 32]
            if len(e) < 32 or e[0] == 0:
                break
            if e[0] == 0xE5:
                lfn = []
                continue
            attr = e[11]
            if attr == 0x0F:
                lfn.insert(0, e[1:11] + e[14:26] + e[28:32])
                continue
            if attr & 0x08:
                lfn = []
                continue
            if lfn:
                name = b"".join(lfn).decode("utf-16-le", "replace").split("\x00", 1)[0]
            else:
                base = e[0:8].decode("latin-1").rstrip()
                ext = e[8:11].decode("latin-1").rstrip()
                name = base + ("." + ext if ext else "")
            lfn = []
            if name in (".", ".."):
                continue
            hi = struct.unpack_from("<H", e, 20)[0]
            lo = struct.unpack_from("<H", e, 26)[0]
            size = struct.unpack_from("<I", e, 28)[0]
            yield name, bool(attr & 0x10), (hi << 16) | lo, size

    def find(self, path):
        clus, isdir, size = 0, True, 0
        for part in [p for p in path.replace("\\", "/").split("/") if p]:
            for name, d, c, s in self.listdir(clus):
                if name.lower() == part.lower():
                    clus, isdir, size = c, d, s
                    break
            else:
                raise FileNotFoundError(path)
        return clus, isdir, size

    def get(self, path):
        clus, isdir, size = self.find(path)
        if isdir:
            raise IsADirectoryError(path)
        return self._clusters(clus, size) if size else b""


def _looks_like_fat_image(path):
    if not os.path.isfile(path):
        return False
    low = path.lower()
    if low.endswith(".raw") or low.endswith(".img"):
        return True
    try:
        sz = os.path.getsize(path)
        if sz < 512:
            return False
        with open(path, "rb") as f:
            head = f.read(512)
        if head[:4] in (b"TMSF", b"TMBF", b"TMRF", b"TMSV"):
            return False
        return head[510:512] == b"\x55\xaa" and (head[0x52:0x57] == b"FAT32" or head[0x36:0x39] == b"FAT" or sz >= 65536)
    except OSError:
        return False


def load_sd_dual_slot(target, prefix, parser_fn, sd_subpath=None):
    """Load either a single file, a folder (A/B pair), or a FAT16/FAT32 image (A/B pair)."""
    if not os.path.exists(target):
        raise CliError("path not found: %s" % target)

    if os.path.isfile(target) and not _looks_like_fat_image(target):
        with open(target, "rb") as f:
            raw = f.read()
        parsed = parser_fn(raw)
        return {
            "source": target,
            "mode": "file",
            "selected": os.path.basename(target),
            "slots": {
                os.path.basename(target): {
                    "status": "ok",
                    "sequence": parsed["header"]["sequence"],
                }
            },
            "data": parsed,
        }

    names = ("%s-a.bin" % prefix, "%s-b.bin" % prefix)
    raw_slots = {}

    if os.path.isdir(target):
        candidate_dirs = [
            target,
            os.path.join(target, "tm"),
            os.path.join(target, "Project+", "tm"),
        ]
        chosen_dir = target
        for d in candidate_dirs:
            if any(os.path.isfile(os.path.join(d, n)) for n in names):
                chosen_dir = d
                break
        for n in names:
            p = os.path.join(chosen_dir, n)
            if os.path.isfile(p):
                with open(p, "rb") as f:
                    raw_slots[n] = f.read()
        mode = "directory"
    else:
        sub_candidates = [sd_subpath] if sd_subpath else ["Project+/tm", "tm", ""]
        with FatImage(target) as fat:
            for base_dir in sub_candidates:
                found_any = False
                for n in names:
                    rel = (base_dir.strip("/") + "/" + n) if base_dir.strip("/") else n
                    try:
                        raw_slots[n] = fat.get(rel)
                        found_any = True
                    except (FileNotFoundError, IsADirectoryError):
                        pass
                if found_any:
                    break
        mode = "fat_image"

    slot_reports = {}
    best_name = None
    best_seq = None
    best_parsed = None
    for n in names:
        if n not in raw_slots:
            slot_reports[n] = {"status": "missing"}
            continue
        try:
            parsed = parser_fn(raw_slots[n])
            seq = parsed["header"]["sequence"]
            slot_reports[n] = {"status": "ok", "sequence": seq}
            if best_parsed is None or sequence_newer(seq, best_seq):
                best_name = n
                best_seq = seq
                best_parsed = parsed
        except CliError as exc:
            slot_reports[n] = {"status": "corrupt", "error": str(exc)}

    if best_parsed is None:
        raise CliError("no valid %s-{a,b}.bin found in %s" % (prefix, target))

    return {
        "source": target,
        "mode": mode,
        "selected": best_name,
        "slots": slot_reports,
        "data": best_parsed,
    }


def parse_bests_file(data):
    """Parse and validate a bests-{a,b}.bin (TMBF v1 or v2) file."""
    hdr = parse_file_header(data, BESTS_MAGIC)
    fmt = hdr["format"]
    size = hdr["size"]
    if fmt not in (BESTS_FORMAT_V1, BESTS_FORMAT_V2):
        raise CliError("unsupported bests format %d (supported: 1, 2)" % fmt)

    if fmt == BESTS_FORMAT_V1:
        head_end = FILE_HEADER_SIZE + BESTS_HEAD_V1_STRUCT.size
        if size < head_end:
            raise CliError("bests v1 file missing HeadV1")
        slot_count, revision = BESTS_HEAD_V1_STRUCT.unpack_from(data, FILE_HEADER_SIZE)
        fighter_count = 0
        if head_end + slot_count * 2 > size:
            raise CliError("bests v1 slot array exceeds logical size")
        overall = list(struct.unpack_from(">%dH" % slot_count, data, head_end)) if slot_count else []
        per_char = []
    else:
        head_end = FILE_HEADER_SIZE + BESTS_HEAD_V2_STRUCT.size
        if size < head_end:
            raise CliError("bests v2 file missing HeadV2")
        slot_count, revision, fighter_count, _ = BESTS_HEAD_V2_STRUCT.unpack_from(data, FILE_HEADER_SIZE)
        need = head_end + (slot_count + slot_count * fighter_count) * 2
        if slot_count > BESTS_CAP // 2 or fighter_count > BESTS_CAP // 2 or need > size:
            raise CliError(
                "bests v2 matrix exceeds logical size (slots=%d fighters=%d need=%d size=%d)"
                % (slot_count, fighter_count, need, size)
            )
        overall = list(struct.unpack_from(">%dH" % slot_count, data, head_end)) if slot_count else []
        pc_off = head_end + slot_count * 2
        per_char = []
        for sl in range(slot_count):
            row_off = pc_off + sl * fighter_count * 2
            row = list(struct.unpack_from(">%dH" % fighter_count, data, row_off)) if fighter_count else []
            per_char.append(row)

    entries = []
    for sl in range(1, slot_count):
        mname = BEST_SLOT_NAMES.get(sl, "Slot %d" % sl)
        ov = overall[sl]
        if ov > 0:
            disp_ov = unpack_best_score(sl, ov)
            entries.append({
                "slot": sl,
                "mode": mname,
                "scope": "overall",
                "fighterId": -1,
                "fighter": "All Characters",
                "rawScore": ov,
                "score": disp_ov,
                "medal": best_medal(sl, disp_ov),
            })
        if sl < len(per_char):
            for fi, sc in enumerate(per_char[sl]):
                if sc > 0:
                    disp_sc = unpack_best_score(sl, sc)
                    entries.append({
                        "slot": sl,
                        "mode": mname,
                        "scope": "fighter",
                        "fighterId": fi,
                        "fighter": character_name(fi),
                        "rawScore": sc,
                        "score": disp_sc,
                        "medal": best_medal(sl, disp_sc),
                    })

    return {
        "header": hdr,
        "slotCount": slot_count,
        "revision": revision,
        "fighterCount": fighter_count,
        "overall": overall,
        "entries": entries,
    }


def build_bests_v2_file(overall_by_slot, per_char_by_slot_fighter=None, sequence=1):
    """Build a valid big-endian TMBF v2 file (helper for tooling & tests)."""
    head_end = FILE_HEADER_SIZE + BESTS_HEAD_V2_STRUCT.size
    logical_size = head_end + BESTS_SLOTS * 2 + BESTS_SLOTS * BESTS_FIGHTERS * 2
    buf = bytearray(padded32(logical_size))
    BESTS_HEAD_V2_STRUCT.pack_into(buf, FILE_HEADER_SIZE, BESTS_SLOTS, 2, BESTS_FIGHTERS, 0)
    overall = [0] * BESTS_SLOTS
    for sl, val in (overall_by_slot or {}).items():
        if 0 <= sl < BESTS_SLOTS:
            overall[sl] = int(val) & 0xFFFF
    pc = [[0] * BESTS_FIGHTERS for _ in range(BESTS_SLOTS)]
    for (sl, fi), val in (per_char_by_slot_fighter or {}).items():
        if 0 <= sl < BESTS_SLOTS and 0 <= fi < BESTS_FIGHTERS:
            v = int(val) & 0xFFFF
            pc[sl][fi] = v
            if v > overall[sl]:
                overall[sl] = v
    struct.pack_into(">%dH" % BESTS_SLOTS, buf, head_end, *overall)
    pc_off = head_end + BESTS_SLOTS * 2
    for sl in range(BESTS_SLOTS):
        struct.pack_into(">%dH" % BESTS_FIGHTERS, buf, pc_off + sl * BESTS_FIGHTERS * 2, *pc[sl])
    FILE_HEADER_STRUCT.pack_into(
        buf, 0, BESTS_MAGIC, BESTS_FORMAT_V2, FILE_HEADER_SIZE, logical_size, 0, sequence & 0xFFFFFFFF, b"\x00" * 12
    )
    csum = fnv1a_32(buf[CHECKSUM_FROM:logical_size])
    struct.pack_into(">I", buf, 12, csum)
    return bytes(buf)


# =============================================================================
# Subcommand 4: .tmpack Training Pack Bundler / Validator / Safe Extractor
# =============================================================================

def _sanitize_archive_filename(name):
    base = os.path.basename(name.replace("\\", "/"))
    safe = re.sub(r"[^A-Za-z0-9._-]", "_", base).strip(".")
    return safe or "recording.tmr"


def validate_archive_member_path(member_name):
    """Reject path traversal, absolute paths, drive letters, and NUL bytes."""
    if not member_name or "\x00" in member_name:
        raise CliError("unsafe archive member name: %r" % member_name)
    norm = member_name.replace("\\", "/")
    if norm.startswith("/") or ":" in norm:
        raise CliError("archive member uses absolute or drive-prefixed path: %r" % member_name)
    parts = norm.split("/")
    for part in parts:
        if part == "..":
            raise CliError("archive member contains path traversal '..': %r" % member_name)
    return "/".join(p for p in parts if p and p != ".")


def _is_zip_symlink(info):
    mode = (info.external_attr >> 16) & 0o170000
    return mode == 0o120000


def pack_create(out_path, name="Training Pack", author="", shares=None, tmr_paths=None, notes=""):
    shares = list(shares or [])
    tmr_paths = list(tmr_paths or [])
    share_records = []
    for idx, code in enumerate(shares, 1):
        dec = decode_share_code(code)
        share_records.append({
            "label": "share-%d" % idx,
            "code": crockford_b32_encode(dec["wire"], hyphen_groups=True),
            "areaCount": dec["areaCount"],
            "areas": mask_to_area_names(dec["areaMask"]),
            "wireBytes": dec["wireBytes"],
        })

    tmr_blobs = []
    used_names = set()
    for p in tmr_paths:
        if not os.path.isfile(p):
            raise CliError("recording file not found: %s" % p)
        with open(p, "rb") as f:
            blob = f.read()
        vr = validate_tmr(blob)
        if not vr["valid"]:
            raise CliError("refusing invalid .tmr %s: %s" % (p, "; ".join(vr["errors"])))
        base = _sanitize_archive_filename(p)
        if not base.lower().endswith(".tmr"):
            base += ".tmr"
        cand = base
        stem, ext = os.path.splitext(base)
        n = 2
        while cand.lower() in used_names:
            cand = "%s-%d%s" % (stem, n, ext)
            n += 1
        used_names.add(cand.lower())
        rec = vr["recording"]
        arc_path = "recordings/" + cand
        tmr_blobs.append((arc_path, blob, {
            "path": arc_path,
            "name": rec["info"]["name"],
            "format": rec["header"]["format"],
            "slots": rec["slotCount"],
            "frames": rec["info"]["frames"],
            "hmn": character_name(rec["info"]["hmnKind"]),
            "cpu": character_name(rec["info"]["cpuKind"]),
            "stage": stage_name(rec["info"]["stage"]),
            "bytes": len(blob),
            "sha256": hashlib.sha256(blob).hexdigest(),
        }))

    manifest = {
        "format": "tmpack",
        "version": 1,
        "name": name,
        "author": author,
        "notes": notes,
        "createdUtc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "shareCodes": share_records,
        "recordings": [meta for _, _, meta in tmr_blobs],
    }

    with zipfile.ZipFile(out_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        zf.writestr("manifest.json", json.dumps(manifest, indent=2) + "\n")
        if notes:
            zf.writestr("notes.txt", notes + ("\n" if not notes.endswith("\n") else ""))
        for arc_path, blob, _ in tmr_blobs:
            zf.writestr(arc_path, blob)
    return manifest


def pack_inspect(pack_path):
    if not os.path.isfile(pack_path):
        raise CliError("pack file not found: %s" % pack_path)
    errors = []
    members = []
    try:
        zf_ctx = zipfile.ZipFile(pack_path, "r")
    except zipfile.BadZipFile as exc:
        raise CliError("corrupt .tmpack archive: %s" % exc)
    with zf_ctx as zf:
        infos = zf.infolist()
        for info in infos:
            if _is_zip_symlink(info):
                errors.append("archive contains symlink: %r" % info.filename)
            try:
                validate_archive_member_path(info.filename)
            except CliError as exc:
                errors.append(str(exc))
            members.append(info.filename)

        if "manifest.json" not in members:
            raise CliError(".tmpack missing manifest.json")
        try:
            manifest = json.loads(zf.read("manifest.json").decode("utf-8"))
        except (UnicodeDecodeError, ValueError) as exc:
            raise CliError("invalid manifest.json: %s" % exc)
        if manifest.get("format") != "tmpack":
            errors.append("unexpected manifest format: %r" % manifest.get("format"))

        share_checks = []
        for idx, item in enumerate(manifest.get("shareCodes", [])):
            code = item["code"] if isinstance(item, dict) else str(item)
            try:
                dec = decode_share_code(code)
                share_checks.append({
                    "index": idx,
                    "valid": True,
                    "areaCount": dec["areaCount"],
                    "areas": mask_to_area_names(dec["areaMask"]),
                })
            except CliError as exc:
                errors.append("share code #%d invalid: %s" % (idx + 1, exc))
                share_checks.append({"index": idx, "valid": False, "error": str(exc)})

        rec_checks = []
        seen_tmr = set()
        for item in manifest.get("recordings", []):
            rpath = item.get("path", "")
            seen_tmr.add(rpath)
            if rpath not in members:
                errors.append("manifest recording missing from archive: %s" % rpath)
                rec_checks.append({"path": rpath, "valid": False, "error": "missing"})
                continue
            blob = zf.read(rpath)
            sha = hashlib.sha256(blob).hexdigest()
            exp_sha = item.get("sha256")
            if exp_sha and sha != exp_sha:
                errors.append("SHA-256 mismatch for %s" % rpath)
            vr = validate_tmr(blob)
            if not vr["valid"]:
                errors.append("invalid .tmr %s: %s" % (rpath, "; ".join(vr["errors"])))
            rec_checks.append({
                "path": rpath,
                "valid": vr["valid"] and (not exp_sha or sha == exp_sha),
                "bytes": len(blob),
                "sha256": sha,
                "errors": vr["errors"],
            })

        # Also validate any unlisted .tmr files present in the archive
        for m in members:
            if m.lower().endswith(".tmr") and m not in seen_tmr:
                blob = zf.read(m)
                vr = validate_tmr(blob)
                if not vr["valid"]:
                    errors.append("invalid unlisted .tmr %s: %s" % (m, "; ".join(vr["errors"])))
                rec_checks.append({
                    "path": m,
                    "valid": vr["valid"],
                    "bytes": len(blob),
                    "unlisted": True,
                    "errors": vr["errors"],
                })

    return {
        "valid": len(errors) == 0,
        "errors": errors,
        "manifest": manifest,
        "members": members,
        "shareChecks": share_checks,
        "recordingChecks": rec_checks,
    }


def pack_extract(pack_path, out_dir):
    """Safely extract .tmpack after validating every archive member against path traversal."""
    if not os.path.isfile(pack_path):
        raise CliError("pack file not found: %s" % pack_path)
    real_out = os.path.realpath(out_dir)
    planned = []
    try:
        zf_ctx = zipfile.ZipFile(pack_path, "r")
    except zipfile.BadZipFile as exc:
        raise CliError("corrupt .tmpack archive: %s" % exc)
    with zf_ctx as zf:
        for info in zf.infolist():
            if _is_zip_symlink(info):
                raise CliError("refusing to extract symlink: %r" % info.filename)
            rel = validate_archive_member_path(info.filename)
            if not rel:
                continue
            target = os.path.realpath(os.path.join(real_out, *rel.split("/")))
            if os.path.commonpath([real_out, target]) != real_out:
                raise CliError("path traversal blocked: %r" % info.filename)
            planned.append((info, rel, target))

        os.makedirs(real_out, exist_ok=True)
        extracted = []
        for info, rel, target in planned:
            if info.is_dir():
                os.makedirs(target, exist_ok=True)
                continue
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with zf.open(info, "r") as src, open(target, "wb") as dst:
                dst.write(src.read())
            extracted.append(rel)
    return {"outDir": out_dir, "extracted": extracted, "count": len(extracted)}


# =============================================================================
# Subcommand 5: Attack Editor [ATKDIFF] Formatter (attack_editor_core.h)
# =============================================================================

_ATK_FIELD_META = {
    "bone": ("Bone", "arg0[31:16]"),
    "grp": ("Hitbox Group", "arg0[15:8]"),
    "id": ("Hitbox ID", "arg0[7:0]"),
    "dmg": ("Damage", "arg1"),
    "ang": ("Trajectory / Angle", "arg2"),
    "kbg": ("Knockback Growth (KBG)", "arg3[15:0]"),
    "wbkb": ("Weight-Dependent Set KB (WBKB)", "arg3[31:16]"),
    "bkb": ("Base Knockback (BKB)", "arg4[15:0]"),
    "shld": ("Shield Damage", "arg4[31:16]"),
    "size": ("Size", "arg5"),
    "offX": ("X Offset", "arg6"),
    "offY": ("Y Offset", "arg7"),
    "offZ": ("Z Offset", "arg8"),
    "trip": ("Trip Rate", "arg9"),
    "hitlag": ("Hitlag Multiplier", "arg10"),
    "sdi": ("SDI Multiplier", "arg11"),
    "flags": ("Flags", "arg12"),
    "rehit": ("Rehit Rate", "arg13[15:0]"),
    "sflags": ("Special Flags", "arg14"),
}

_ATKDIFF_LINE_RE = re.compile(
    r"\[ATKDIFF\]\s+(?P<fighter>.+?)\s+sub=(?P<sub>0x[0-9A-Fa-f]+)"
    r"(?:\((?P<subname>[^)]+)\))?\s+hb=(?P<hb>\d+)\s+(?P<changes>.+?)\s*$"
)
_ATKDIFF_CHANGE_RE = re.compile(r"^(?P<field>[A-Za-z0-9_]+)\s*:\s*(?P<old>.+?)\s*->\s*(?P<new>.+?)$")


def _compute_atk_delta(field, old_s, new_s):
    notes = []
    if old_s.startswith("VAR("):
        notes.append("overrides PSA variable")
    if field in ("flags", "sflags"):
        try:
            ov = int(old_s, 16)
            nv = int(new_s, 16)
            xor = ov ^ nv
            if field == "flags" and (xor & 0x10000000):
                notes.append("Rebound=%s" % ("ON" if (nv & 0x10000000) else "OFF"))
            if field == "sflags" and (xor & 0x00200000):
                notes.append("Front-Only=%s" % ("ON" if (nv & 0x00200000) else "OFF"))
            return ("xor 0x%08X" % xor) + ((" (%s)" % ", ".join(notes)) if notes else "")
        except ValueError:
            return ", ".join(notes)
    try:
        ov = float(old_s)
        nv = float(new_s)
        d = nv - ov
        if "." not in old_s and "." not in new_s:
            return "%+d" % int(round(d))
        return "%+.2f" % d
    except ValueError:
        return ", ".join(notes)


def parse_atkdiff_text(text):
    """Parse [ATKDIFF] lines from a log or diff text file."""
    entries = []
    for line_no, line in enumerate(text.splitlines(), 1):
        m = _ATKDIFF_LINE_RE.search(line)
        if not m:
            continue
        fighter = m.group("fighter").strip()
        sub_hex = m.group("sub")
        sub_id = int(sub_hex, 16)
        sub_name = (m.group("subname") or "").strip()
        hb_idx = int(m.group("hb"))
        raw_changes = m.group("changes")
        changes = []
        for seg in raw_changes.split(","):
            seg = seg.strip()
            if not seg:
                continue
            cm = _ATKDIFF_CHANGE_RE.match(seg)
            if not cm:
                raise CliError("malformed [ATKDIFF] change at line %d: %r" % (line_no, seg))
            fld = cm.group("field")
            old_v = cm.group("old").strip()
            new_v = cm.group("new").strip()
            bc_name, arg_slot = _ATK_FIELD_META.get(fld, (fld, "unknown"))
            changes.append({
                "field": fld,
                "brawlCrateName": bc_name,
                "arg": arg_slot,
                "old": old_v,
                "new": new_v,
                "delta": _compute_atk_delta(fld, old_v, new_v),
                "varOverride": old_v.startswith("VAR("),
            })
        entries.append({
            "line": line_no,
            "fighter": fighter,
            "subId": sub_id,
            "subIdHex": "0x%03X" % sub_id,
            "subName": sub_name,
            "hitbox": hb_idx,
            "changes": changes,
        })
    return entries


def format_atkdiff_markdown(entries):
    if not entries:
        return "No `[ATKDIFF]` entries found."
    lines = [
        "| Fighter | Subaction | Hitbox | Parameter | Old | New | Delta |",
        "| --- | --- | --- | --- | --- | --- | --- |",
    ]
    for e in entries:
        sub_disp = "%s (%s)" % (e["subIdHex"], e["subName"]) if e["subName"] else e["subIdHex"]
        for c in e["changes"]:
            lines.append(
                "| %s | `%s` | #%d | %s (`%s`) | `%s` | `%s` | %s |"
                % (
                    e["fighter"],
                    sub_disp,
                    e["hitbox"],
                    c["brawlCrateName"],
                    c["field"],
                    c["old"],
                    c["new"],
                    c["delta"] or "-",
                )
            )
    return "\n".join(lines)


def format_atkdiff_brawlcrate(entries):
    if not entries:
        return "No [ATKDIFF] entries found."
    grouped = {}
    for e in entries:
        sub_key = (e["subId"], e["subIdHex"], e["subName"])
        grouped.setdefault(e["fighter"], {}).setdefault(sub_key, {}).setdefault(e["hitbox"], []).extend(e["changes"])

    lines = ["# BrawlCrate PSA Edit Checklist", ""]
    for fighter, subs in grouped.items():
        lines.append("## %s" % fighter)
        for (_, sub_hex, sub_name), hbs in sorted(subs.items()):
            title = "%s (%s)" % (sub_hex, sub_name) if sub_name else sub_hex
            lines.append("### SubAction %s (Main)" % title)
            for hb_idx, chlist in sorted(hbs.items()):
                is_spec = any(c["field"] in ("rehit", "sflags") for c in chlist)
                cmd_label = "Special Offensive Collision" if is_spec else "Offensive Collision"
                lines.append("#### %s #%d" % (cmd_label, hb_idx))
                for c in chlist:
                    extra = " [WARNING: overrides %s]" % c["old"] if c["varOverride"] else ""
                    delta = " (%s)" % c["delta"] if c["delta"] and not c["varOverride"] else ""
                    lines.append(
                        "- [ ] Set **%s** (%s): `%s` -> `%s`%s%s"
                        % (c["brawlCrateName"], c["arg"], c["old"], c["new"], delta, extra)
                    )
            lines.append("")
    return "\n".join(lines).rstrip()


# =============================================================================
# Subcommand 6: Persistent Savestate (.tms TMSV v1) Inspector & Validator
# =============================================================================

TMS_HEADER_STRUCT = struct.Struct(">IHHIIIII14IHBB4B4BIIIIIIII")


def parse_tms(data):
    """Parse and validate a 128-byte big-endian TMSV v1 savestate file."""
    errors = []
    warnings = []
    if len(data) < TMS_HEADER_BYTES:
        return {
            "valid": False,
            "errors": ["file truncated (%d B < 128 B TMSV header)" % len(data)],
            "warnings": [],
            "header": None,
        }

    unpacked = TMS_HEADER_STRUCT.unpack_from(data, 0)
    magic = unpacked[0]
    version = unpacked[1]
    header_bytes = unpacked[2]
    flags = unpacked[3]
    layout_hash = unpacked[4]
    archives_hash = unpacked[5]
    snd_arcs_hash = unpacked[6]
    codeset_sig = unpacked[7]
    setup = list(unpacked[8:22])
    stage_id = unpacked[22]
    fighter_count = unpacked[23]
    slot_encoding = unpacked[24]
    fighter_kinds = list(unpacked[25:29])
    costumes = list(unpacked[29:33])
    segment_count = unpacked[33]
    raw_bytes = unpacked[34]
    stored_bytes = unpacked[35]
    chunk_count = unpacked[36]
    max_chunk_bytes = unpacked[37]
    frame_number = unpacked[38]
    payload_crc = unpacked[39]
    header_crc = unpacked[40]

    actual_hdr_crc = crc32_ieee(data[:124])
    hdr_crc_ok = (actual_hdr_crc == header_crc)

    if magic != TMS_MAGIC:
        errors.append("bad magic: expected 0x%08X (TMSV), got 0x%08X" % (TMS_MAGIC, magic))
    if version != TMS_VERSION:
        errors.append("unsupported TMSV version %d (expected %d)" % (version, TMS_VERSION))
    if header_bytes != TMS_HEADER_BYTES:
        errors.append("unexpected headerBytes %d (expected %d)" % (header_bytes, TMS_HEADER_BYTES))
    if not hdr_crc_ok:
        errors.append("header CRC-32 mismatch: stored=0x%08X actual=0x%08X" % (header_crc, actual_hdr_crc))
    if fighter_count < 2 or fighter_count > 4:
        errors.append("fighterCount %d out of range (expected 2..4)" % fighter_count)
    if stored_bytes == 0 or stored_bytes > TMS_MAX_PAYLOAD_BYTES:
        errors.append("storedBytes %d out of range (1..%d)" % (stored_bytes, TMS_MAX_PAYLOAD_BYTES))
    if (stored_bytes & 7) != 0:
        errors.append("storedBytes %d is not 8-byte aligned" % stored_bytes)
    if raw_bytes == 0:
        errors.append("rawBytes must be > 0")
    if segment_count == 0:
        errors.append("segmentCount must be > 0")
    if chunk_count == 0 or chunk_count > TMS_MAX_CHUNKS:
        errors.append("chunkCount %d out of range (1..%d)" % (chunk_count, TMS_MAX_CHUNKS))

    payload_end = TMS_HEADER_BYTES + stored_bytes
    actual_pay_crc = None
    pay_crc_ok = False
    if len(data) < payload_end:
        errors.append("payload truncated: need %d B (128 + %d), file has %d B" % (payload_end, stored_bytes, len(data)))
    else:
        actual_pay_crc = crc32_ieee(data[TMS_HEADER_BYTES:payload_end])
        pay_crc_ok = (actual_pay_crc == payload_crc)
        if not pay_crc_ok:
            errors.append("payload CRC-32 mismatch: stored=0x%08X actual=0x%08X" % (payload_crc, actual_pay_crc))
        trailing = data[payload_end:]
        if trailing:
            pad_end = padded32(payload_end)
            if len(data) > pad_end or any(b != 0 for b in trailing):
                warnings.append("unexpected trailing bytes after payload (%d B)" % len(trailing))

    fighters = []
    for i in range(min(fighter_count, 4)):
        fighters.append({
            "port": i + 1,
            "kind": fighter_kinds[i],
            "name": character_name(fighter_kinds[i]),
            "costume": costumes[i],
        })

    flag_names = [name for bit, name in TMS_FLAG_NAMES if (flags & bit)]
    ratio = (float(stored_bytes) / float(raw_bytes)) if raw_bytes > 0 else 0.0
    hdr_dict = {
        "magic": "0x%08X" % magic,
        "magicText": magic.to_bytes(4, "big").decode("ascii", "replace"),
        "version": version,
        "headerBytes": header_bytes,
        "flags": "0x%08X" % flags,
        "flagNames": flag_names,
        "layoutHash": "0x%08X" % layout_hash,
        "archivesHash": "0x%08X" % archives_hash,
        "sndArcsHash": "0x%08X" % snd_arcs_hash,
        "codesetSig": "0x%08X" % codeset_sig,
        "setup": setup,
        "stageId": stage_id,
        "stageName": stage_name(stage_id),
        "fighterCount": fighter_count,
        "slotEncoding": slot_encoding,
        "slotEncodingName": TMS_ENCODING_NAMES.get(slot_encoding, "Unknown(%d)" % slot_encoding),
        "fighterKinds": fighter_kinds,
        "costumes": costumes,
        "fighters": fighters,
        "segmentCount": segment_count,
        "rawBytes": raw_bytes,
        "storedBytes": stored_bytes,
        "compressionRatio": round(ratio, 4),
        "chunkCount": chunk_count,
        "maxChunkBytes": max_chunk_bytes,
        "frameNumber": frame_number,
        "payloadCrc": "0x%08X" % payload_crc,
        "actualPayloadCrc": ("0x%08X" % actual_pay_crc) if actual_pay_crc is not None else None,
        "payloadCrcOk": pay_crc_ok,
        "headerCrc": "0x%08X" % header_crc,
        "actualHeaderCrc": "0x%08X" % actual_hdr_crc,
        "headerCrcOk": hdr_crc_ok,
        "fileBytes": len(data),
    }
    return {
        "valid": len(errors) == 0,
        "errors": errors,
        "warnings": warnings,
        "header": hdr_dict,
    }


def build_tms_v1(
    payload,
    stage_id=2,
    fighter_kinds=(0, 7, 0, 0),
    costumes=(0, 0, 0, 0),
    fighter_count=2,
    slot_encoding=1,
    flags=0,
    layout_hash=0,
    archives_hash=0,
    snd_arcs_hash=0,
    codeset_sig=0,
    setup=None,
    segment_count=1,
    raw_bytes=None,
    chunk_count=1,
    max_chunk_bytes=65536,
    frame_number=0,
    pad32=False,
):
    """Build a valid 128-byte big-endian TMSV v1 savestate file."""
    pay = bytes(payload)
    raw_len = len(pay) if raw_bytes is None else int(raw_bytes)
    setup_words = list(setup) if setup is not None else [0] * 14
    if len(setup_words) != 14:
        raise CliError("TMS setup must contain exactly 14 u32 words")
    fk = list(fighter_kinds) + [0] * 4
    cs = list(costumes) + [0] * 4
    pay_crc = crc32_ieee(pay)
    hdr = bytearray(TMS_HEADER_BYTES)
    TMS_HEADER_STRUCT.pack_into(
        hdr,
        0,
        TMS_MAGIC,
        TMS_VERSION,
        TMS_HEADER_BYTES,
        flags & 0xFFFFFFFF,
        layout_hash & 0xFFFFFFFF,
        archives_hash & 0xFFFFFFFF,
        snd_arcs_hash & 0xFFFFFFFF,
        codeset_sig & 0xFFFFFFFF,
        *(w & 0xFFFFFFFF for w in setup_words),
        stage_id & 0xFFFF,
        fighter_count & 0xFF,
        slot_encoding & 0xFF,
        fk[0] & 0xFF,
        fk[1] & 0xFF,
        fk[2] & 0xFF,
        fk[3] & 0xFF,
        cs[0] & 0xFF,
        cs[1] & 0xFF,
        cs[2] & 0xFF,
        cs[3] & 0xFF,
        segment_count & 0xFFFFFFFF,
        raw_len & 0xFFFFFFFF,
        len(pay) & 0xFFFFFFFF,
        chunk_count & 0xFFFFFFFF,
        max_chunk_bytes & 0xFFFFFFFF,
        frame_number & 0xFFFFFFFF,
        pay_crc,
        0,
    )
    hdr_crc = crc32_ieee(hdr[:124])
    struct.pack_into(">I", hdr, 124, hdr_crc)
    out = bytes(hdr) + pay
    if pad32:
        rem = padded32(len(out)) - len(out)
        if rem:
            out += b"\x00" * rem
    return out


# =============================================================================
# Formatting Helpers & CLI Handlers
# =============================================================================

def _json_safe(obj):
    if isinstance(obj, bytes):
        return obj.hex()
    if isinstance(obj, dict):
        return {k: _json_safe(v) for k, v in obj.items() if k not in ("bytes", "wire", "raw")}
    if isinstance(obj, list):
        return [_json_safe(v) for v in obj]
    return obj


def _print_json(data):
    print(json.dumps(_json_safe(data), indent=2))


def _ascii_table(headers, rows):
    widths = [len(h) for h in headers]
    str_rows = []
    for row in rows:
        srow = [str(c) for c in row]
        for i, c in enumerate(srow):
            if len(c) > widths[i]:
                widths[i] = len(c)
        str_rows.append(srow)
    fmt = "  ".join("{:<%d}" % w for w in widths)
    lines = [fmt.format(*headers), "  ".join("-" * w for w in widths)]
    for srow in str_rows:
        lines.append(fmt.format(*srow))
    return "\n".join(lines)


def _cmd_share_inspect(args):
    info = decode_share_code(args.code)
    if args.json:
        _print_json(info)
        return 0
    print("Share Code v%d (CRC-16 0x%04X OK)" % (info["version"], info["crc16"]))
    print(
        "  Wire: %d B | Raw: %d B | Zero-RLE: %s | Area Mask: 0x%08X (%d areas)"
        % (info["wireBytes"], info["rawBytes"], "yes" if info["compressed"] else "no",
           info["areaMask"], info["areaCount"])
    )
    rows = []
    for a in info["areas"]:
        gen_s = "%d" % a["generation"]
        if a["expectedGeneration"] is not None and a["generation"] != a["expectedGeneration"]:
            gen_s += " (expected %d)" % a["expectedGeneration"]
        rows.append([a["id"], a["name"], gen_s, "%d B" % a["length"]])
    print(_ascii_table(["ID", "Area", "Gen", "Size"], rows))
    return 0


def _cmd_share_encode(args):
    mask = parse_area_mask(args.areas)
    entries = load_areas_from_source(args.source, mask)
    res = encode_share_code_areas(entries, hyphen_groups=not args.no_hyphens)
    code = res["code"]
    qr_obj = None
    if args.qr_ascii or args.qr_svg:
        qr_obj = qr_encode(code, ecc=args.qr_ecc)
    if args.qr_svg:
        svg = qr_render_svg(qr_obj)
        with open(args.qr_svg, "w", encoding="utf-8", newline="\n") as f:
            f.write(svg)
    if args.json:
        payload = dict(res)
        payload["areas"] = mask_to_area_names(res["areaMask"])
        if args.discord:
            payload["discord"] = format_discord_share_card(code, res)
        if args.qr_ascii:
            payload["qrAscii"] = qr_render_ascii(qr_obj)
            payload["qrVersion"] = qr_obj["version"]
        if args.qr_svg:
            payload["qrSvgPath"] = args.qr_svg
            payload["qrVersion"] = qr_obj["version"]
        _print_json(payload)
        return 0
    if args.discord:
        print(format_discord_share_card(code, res))
    else:
        print(code)
    if args.qr_ascii:
        print()
        print(qr_render_ascii(qr_obj))
    if args.qr_svg:
        print("Wrote QR SVG (v%d ECC-%s): %s" % (qr_obj["version"], qr_obj["ecc"], args.qr_svg))
    return 0


def _cmd_share_decode(args):
    info = decode_share_code(args.code)
    allowed = parse_area_mask(args.areas) if args.areas else 0xFFFFFFFE
    filtered_areas = [a for a in info["areas"] if (allowed & (1 << a["id"]))]
    out_doc = {
        "version": info["version"],
        "compressed": info["compressed"],
        "areaMask": info["areaMask"],
        "areas": {
            a["name"]: {
                "id": a["id"],
                "generation": a["generation"],
                "length": a["length"],
                "hex": a["hex"],
                "fields": a["fields"],
            }
            for a in filtered_areas
        },
    }
    if args.to:
        with open(args.to, "w", encoding="utf-8", newline="\n") as f:
            json.dump(out_doc, f, indent=2)
            f.write("\n")

    patch_res = None
    if args.patch_settings:
        with open(args.patch_settings, "rb") as f:
            orig_bytes = f.read()
        patch_res = patch_settings_bytes(orig_bytes, info, allowed_mask=allowed)
        with open(args.patch_settings, "wb") as f:
            f.write(patch_res["bytes"])

    if args.json:
        res = dict(out_doc)
        if args.to:
            res["writtenJson"] = args.to
        if patch_res:
            res["patchedSettings"] = {
                "path": args.patch_settings,
                "oldSequence": patch_res["oldSequence"],
                "newSequence": patch_res["newSequence"],
                "applied": patch_res["applied"],
                "skipped": patch_res["skipped"],
                "genMismatch": patch_res["genMismatch"],
            }
        _print_json(res)
        return 0

    print("Decoded %d area(s): %s" % (len(filtered_areas), ", ".join(a["name"] for a in filtered_areas)))
    if args.to:
        print("Wrote JSON: %s" % args.to)
    if patch_res:
        print(
            "Patched %s (seq %d -> %d; applied=%d, skipped=%d, genMismatch=%d)"
            % (args.patch_settings, patch_res["oldSequence"], patch_res["newSequence"],
               len(patch_res["applied"]), len(patch_res["skipped"]), len(patch_res["genMismatch"]))
        )
    return 0


def _cmd_share_diff(args):
    res = diff_share_codes(args.code_a, args.code_b)
    if args.json:
        _print_json(res)
        return 0
    if res["equal"]:
        print("Share codes are identical.")
        return 0
    for d in res["differences"]:
        st = d["status"]
        if st == "only_in_a":
            print("- [%d] %s: only in A" % (d["id"], d["name"]))
        elif st == "only_in_b":
            print("+ [%d] %s: only in B" % (d["id"], d["name"]))
        else:
            print("~ [%d] %s (gen %d vs %d, len %d vs %d):" % (
                d["id"], d["name"], d["generationA"], d["generationB"], d["lengthA"], d["lengthB"]
            ))
            if d["fieldChanges"]:
                for fc in d["fieldChanges"]:
                    print("    %s: %r -> %r" % (fc["field"], fc["a"], fc["b"]))
            else:
                for bc in d["byteChanges"]:
                    print("    byte+%d: %r -> %r" % (bc["offset"], bc["a"], bc["b"]))
    return 0


def _cmd_share_merge(args):
    res = merge_share_codes(args.code_a, args.code_b, prefer=args.prefer, hyphen_groups=not args.no_hyphens)
    if args.json:
        _print_json(res)
        return 0
    print(res["code"])
    return 0


def _cmd_tmr_inspect(args):
    with open(args.file, "rb") as f:
        raw = f.read()
    rec = parse_tmr(raw)
    total_raw_pay = sum(s["rawPayloadBytes"] for s in rec["slots"])
    total_stored_pay = sum(s["storedPayloadBytes"] for s in rec["slots"])
    rle_ratio = (float(total_stored_pay) / float(total_raw_pay)) if total_raw_pay > 0 else 1.0

    summary = {
        "header": rec["header"],
        "info": dict(rec["info"], hmnName=character_name(rec["info"]["hmnKind"]),
                     cpuName=character_name(rec["info"]["cpuKind"]),
                     stageName=stage_name(rec["info"]["stage"])),
        "areaCount": rec["areaCount"],
        "areas": [a["name"] for a in rec["areas"]],
        "placements": rec["placements"],
        "slotCount": rec["slotCount"],
        "rawFramePayloadBytes": total_raw_pay,
        "storedFramePayloadBytes": total_stored_pay,
        "rleRatio": round(rle_ratio, 4),
        "slots": [
            {k: v for k, v in s.items() if k != "frames"}
            for s in rec["slots"]
        ],
    }
    if args.json:
        _print_json(summary)
        return 0

    info = rec["info"]
    hdr = rec["header"]
    print("Recording: %s (TMRF v%d, %d B logical / %d B on disk, FNV-1a 0x%08X OK)"
          % (info["name"], hdr["format"], hdr["size"], hdr["fileBytes"], hdr["checksum"]))
    print("  Match: %s (Player) vs %s (CPU) on %s (stage=0x%02X alt=0x%04X hazardOff=%d)"
          % (character_name(info["hmnKind"]), character_name(info["cpuKind"]),
             stage_name(info["stage"]), info["stage"], info["altStage"], info["hazardOff"]))
    if info.get("fromMatchReplay"):
        print("  Source: From Match Replay")
    rec_area = next((a for a in rec.get("areas", []) if a.get("id") == 8), None)
    if rec_area and rec_area.get("fields"):
        rf = rec_area["fields"]
        cancel_labels = {0: "Off", 1: "Player", 2: "CPU"}
        cancel_s = cancel_labels.get(rf.get("takeover", 0), str(rf.get("takeover", 0)))
        first_in_s = "On" if rf.get("startOnFirstInput", 0) else "Off"
        print("  Recording Setup: Cancel on Input=%s | Record on First Input=%s" % (cancel_s, first_in_s))
    print("  Timestamp: %04d-%02d-%02d %02d:%02d:%02d | Longest: %d f | Payload RLE ratio: %.2f%%"
          % (info["year"], info["month"], info["day"], info["hour"], info["minute"], info["second"],
             info["frames"], rle_ratio * 100.0))
    rows = []
    for s in rec["slots"]:
        ratio_s = "%.1f%%" % (100.0 * s["storedPayloadBytes"] / s["rawPayloadBytes"]) if s["rawPayloadBytes"] else "-"
        rows.append([
            s["sideName"].upper(),
            s["slot"],
            "%d..%d" % (s["start"], s["end"]),
            s["frameCount"],
            "RLE(%d)" % s["runCount"] if s["rle"] else "RAW",
            "%d / %d B (%s)" % (s["storedPayloadBytes"], s["rawPayloadBytes"], ratio_s),
            s["lossy"],
        ])
    if rows:
        print(_ascii_table(["Side", "Slot", "Range", "Frames", "Codec", "Stored / Raw", "Lossy"], rows))
    else:
        print("  (no populated slots)")
    return 0


def _cmd_tmr_validate(args):
    with open(args.file, "rb") as f:
        raw = f.read()
    res = validate_tmr(raw)
    out = {
        "file": args.file,
        "valid": res["valid"],
        "errors": res["errors"],
        "warnings": res["warnings"],
    }
    if res["recording"] is not None:
        out["format"] = res["recording"]["header"]["format"]
        out["slots"] = res["recording"]["slotCount"]
        out["frames"] = res["recording"]["info"]["frames"]
    if args.json:
        _print_json(out)
    else:
        if res["valid"]:
            print("VALID: %s (v%d, %d slots, %d frames)" % (args.file, out["format"], out["slots"], out["frames"]))
        else:
            print("INVALID: %s" % args.file)
            for err in res["errors"]:
                print("  ERROR: %s" % err)
        for warn in res["warnings"]:
            print("  WARN: %s" % warn)
    return 0 if res["valid"] else 1


def _write_tmr_and_report(out_path, rec, args, extra=None):
    blob = encode_tmr_v2(rec)
    with open(out_path, "wb") as f:
        f.write(blob)
    rep = {
        "output": out_path,
        "bytes": len(blob),
        "format": RECORDING_FORMAT_V2,
        "slots": len([s for s in rec["slots"] if s.get("frames")]),
        "frames": max((int(s["start"]) + len(s["frames"]) for s in rec["slots"] if s.get("frames")), default=0),
    }
    if extra:
        rep.update(extra)
    if args.json:
        _print_json(rep)
    else:
        print("Wrote %s (v2, %d slots, %d frames, %d B)" % (out_path, rep["slots"], rep["frames"], rep["bytes"]))
    return 0


def _cmd_tmr_trim(args):
    with open(args.input, "rb") as f:
        rec = parse_tmr(f.read())
    trimmed = tmr_trim(rec, args.start, args.end, side=args.side, slot=args.slot)
    return _write_tmr_and_report(args.output, trimmed, args)


def _cmd_tmr_mirror(args):
    with open(args.input, "rb") as f:
        rec = parse_tmr(f.read())
    mirrored = tmr_mirror(rec)
    return _write_tmr_and_report(args.output, mirrored, args)


def _cmd_tmr_remap(args):
    if not args.swap_sides and not args.move_slot:
        raise CliError("tmr remap requires --swap-sides and/or --move-slot SRC DST")
    with open(args.input, "rb") as f:
        rec = parse_tmr(f.read())
    remapped = tmr_remap(rec, swap_sides=args.swap_sides, move_slot=args.move_slot, side=args.side)
    return _write_tmr_and_report(args.output, remapped, args)


def _cmd_tmr_merge(args):
    with open(args.input_a, "rb") as f:
        rec_a = parse_tmr(f.read())
    with open(args.input_b, "rb") as f:
        rec_b = parse_tmr(f.read())
    merged = tmr_merge(rec_a, rec_b, prefer=args.prefer)
    return _write_tmr_and_report(args.output, merged, args)


def _cmd_tmr_compile(args):
    with open(args.script, "r", encoding="utf-8") as f:
        text = f.read()
    default_name = args.name or os.path.splitext(os.path.basename(args.output))[0][:31]
    rec = compile_tas_script(
        text,
        hmn=args.hmn,
        cpu=args.cpu,
        stage=args.stage,
        slot=args.slot,
        side=args.side,
        name=default_name,
    )
    return _write_tmr_and_report(args.output, rec, args)


def _cmd_tmr_import_dtm(args):
    with open(args.movie, "rb") as f:
        dtm_bytes = f.read()
    default_name = args.name or os.path.splitext(os.path.basename(args.output))[0][:31]
    rec = import_dtm(
        dtm_bytes,
        start_frame=args.start_frame,
        frames=args.frames,
        p1_port=args.p1_port,
        p2_port=args.p2_port,
        hmn=args.hmn,
        cpu=args.cpu,
        stage=args.stage,
        slot=args.slot,
        name=default_name,
    )
    return _write_tmr_and_report(args.output, rec, args, extra={"dtm": rec["dtmMeta"]})


def _cmd_sd_bests(args):
    loaded = load_sd_dual_slot(args.target, "bests", parse_bests_file, sd_subpath=args.sd_path)
    data = loaded["data"]
    fmt = "json" if args.json else args.format
    if fmt == "json":
        _print_json(loaded)
        return 0
    if fmt == "csv":
        buf = io.StringIO()
        w = csv.writer(buf, lineterminator="\n")
        w.writerow(["slot", "mode", "scope", "fighter_id", "fighter", "score", "medal"])
        for e in data["entries"]:
            w.writerow([e["slot"], e["mode"], e["scope"], e["fighterId"], e["fighter"], e["score"], e["medal"]])
        sys.stdout.write(buf.getvalue())
        return 0

    hdr = data["header"]
    print("Bests (%s, selected=%s, TMBF v%d rev=%d seq=%d, FNV-1a 0x%08X OK)"
          % (loaded["mode"], loaded["selected"], hdr["format"], data["revision"], hdr["sequence"], hdr["checksum"]))
    if not data["entries"]:
        print("  (no personal bests recorded)")
        return 0
    rows = [
        [e["slot"], e["mode"], e["scope"], e["fighter"], e["score"], e["medal"]]
        for e in data["entries"]
    ]
    print(_ascii_table(["Slot", "Mode", "Scope", "Fighter", "Score", "Medal"], rows))
    return 0


def _cmd_sd_settings(args):
    loaded = load_sd_dual_slot(args.target, "settings", parse_settings_file, sd_subpath=args.sd_path)
    if args.json:
        _print_json(loaded)
        return 0
    data = loaded["data"]
    hdr = data["header"]
    print("Settings (%s, selected=%s, TMSF v%d layout=%d seq=%d, %d B, FNV-1a 0x%08X OK)"
          % (loaded["mode"], loaded["selected"], hdr["format"], data["layout"], hdr["sequence"],
             hdr["size"], hdr["checksum"]))
    for sname, srep in loaded["slots"].items():
        if srep["status"] == "ok":
            print("  Slot %s: ok (seq %d)" % (sname, srep["sequence"]))
        elif srep["status"] == "missing":
            print("  Slot %s: missing" % sname)
        else:
            print("  Slot %s: corrupt (%s)" % (sname, srep.get("error", "")))
    rows = []
    for a in data["areas"]:
        rows.append([a["id"], a["name"], a["generation"], "%d B" % a["used"], "0x%03X" % a["offset"]])
    print(_ascii_table(["ID", "Area", "Gen", "Used", "Offset"], rows))
    return 0


def _cmd_pack_create(args):
    manifest = pack_create(
        args.output,
        name=args.name,
        author=args.author,
        shares=args.share,
        tmr_paths=args.tmr,
        notes=args.notes,
    )
    if args.json:
        _print_json({"output": args.output, "manifest": manifest})
    else:
        print("Created %s (%d share codes, %d recordings)"
              % (args.output, len(manifest["shareCodes"]), len(manifest["recordings"])))
    return 0


def _cmd_pack_inspect(args):
    res = pack_inspect(args.file)
    if args.json:
        _print_json(res)
    else:
        m = res["manifest"]
        print("Pack: %s (format=%s v%s, author=%s)"
              % (m.get("name", ""), m.get("format", ""), m.get("version", ""), m.get("author", "") or "-"))
        print("  Share codes: %d | Recordings: %d | Status: %s"
              % (len(res["shareChecks"]), len(res["recordingChecks"]), "VALID" if res["valid"] else "INVALID"))
        for err in res["errors"]:
            print("  ERROR: %s" % err)
    return 0 if res["valid"] else 1


def _cmd_pack_extract(args):
    res = pack_extract(args.file, args.out_dir)
    if args.json:
        _print_json(res)
    else:
        print("Extracted %d file(s) to %s" % (res["count"], res["outDir"]))
    return 0


def _cmd_atk_format(args):
    with open(args.input, "r", encoding="utf-8", errors="replace") as f:
        text = f.read()
    entries = parse_atkdiff_text(text)
    fmt = "json" if args.json else args.format
    if fmt == "json":
        _print_json({"count": len(entries), "entries": entries})
    elif fmt == "brawlcrate":
        print(format_atkdiff_brawlcrate(entries))
    else:
        print(format_atkdiff_markdown(entries))
    return 0


def _cmd_tms_inspect(args):
    with open(args.file, "rb") as f:
        res = parse_tms(f.read())
    if args.json:
        _print_json(res)
        return 0 if res["valid"] else 1
    if res["header"] is None:
        for err in res["errors"]:
            print("ERROR: %s" % err)
        return 1
    h = res["header"]
    print("Savestate: %s (TMSV v%d, %d B header, frame=%d, status=%s)"
          % (args.file, h["version"], h["headerBytes"], h["frameNumber"], "VALID" if res["valid"] else "INVALID"))
    print("  Stage: %s (0x%02X) | Fighters (%d): %s"
          % (h["stageName"], h["stageId"], h["fighterCount"],
             ", ".join("%s(c%d)" % (f["name"], f["costume"]) for f in h["fighters"])))
    print("  Encoding: %s | Segments: %d | Chunks: %d (max %d B)"
          % (h["slotEncodingName"], h["segmentCount"], h["chunkCount"], h["maxChunkBytes"]))
    print("  Payload: %d B stored / %d B raw (%.2f%%)"
          % (h["storedBytes"], h["rawBytes"], h["compressionRatio"] * 100.0))
    print("  Hashes: layout=%s archives=%s sndArcs=%s codeset=%s"
          % (h["layoutHash"], h["archivesHash"], h["sndArcsHash"], h["codesetSig"]))
    print("  CRC-32: header=%s (%s) | payload=%s (%s)"
          % (h["headerCrc"], "OK" if h["headerCrcOk"] else "MISMATCH",
             h["payloadCrc"], "OK" if h["payloadCrcOk"] else "MISMATCH"))
    for err in res["errors"]:
        print("  ERROR: %s" % err)
    for warn in res["warnings"]:
        print("  WARN: %s" % warn)
    return 0 if res["valid"] else 1


def _cmd_tms_validate(args):
    with open(args.file, "rb") as f:
        res = parse_tms(f.read())
    if args.json:
        _print_json(res)
    else:
        if res["valid"]:
            h = res["header"]
            print("VALID: %s (TMSV v%d, %s, %d B stored, header+payload CRC-32 OK)"
                  % (args.file, h["version"], h["stageName"], h["storedBytes"]))
        else:
            print("INVALID: %s" % args.file)
            for err in res["errors"]:
                print("  ERROR: %s" % err)
        for warn in res["warnings"]:
            print("  WARN: %s" % warn)
    return 0 if res["valid"] else 1


def _cmd_brep_inspect(args):
    with open(args.file, "rb") as f:
        res = parse_brep(f.read(), decode_frames=True, decode_fighters=True)
    pub = {k: v for k, v in res.items() if not k.startswith("_")}
    if args.json:
        _print_json(pub)
        return 0
    info = res["info"]
    build = info.get("build", {})
    print("Brawl Online Replay: %s (v%d.%d, %d frames / %.2fs, trailer=%s)"
          % (args.file, res["major"], res["minor"], res["totalFrames"], res["durationSec"],
             "OK" if res["trailerValid"] else "incomplete"))
    print("  Stage: %s (0x%02X) | Build: %s P+ %s | Mode: %s"
          % (res["stageName"], res["stageId"], build.get("game", "?"), build.get("pplus", "?"),
             info.get("mode", "?")))
    for pl in info.get("players", []):
        print("  P%s: %s (%s, c%s)"
              % (pl.get("port", "?"), pl.get("displayName", "?"), pl.get("character", "?"), pl.get("costume", 0)))
    if res["moments"]:
        stocks = [m for m in res["moments"] if m["kind"] == "stock"]
        heavies = [m for m in res["moments"] if m["kind"] == "heavy_hit"]
        print("  Auto-detected moments: %d stock loss(es), %d heavy hit(s)" % (len(stocks), len(heavies)))
        for m in res["moments"][:10]:
            extra = " (+%.1f%%)" % m["delta"] if "delta" in m else ""
            print("    f=%d  %s  P%d%s" % (m["frame"], m["kind"], m["port"], extra))
    if res["truncated"]:
        print("  WARN: truncated (%s)" % res["truncatedWhy"])
    return 0


def _cmd_brep_extract(args):
    with open(args.file, "rb") as f:
        rec = extract_brep_moment(
            f.read(),
            start_frame=args.start_frame,
            frames=args.frames,
            hmn_port=(args.hmn_port - 1) if args.hmn_port is not None else None,
            cpu_port=(args.cpu_port - 1) if args.cpu_port is not None else None,
            slot=args.slot,
            name=args.name,
        )
    blob = encode_tmr_v2(rec)
    val = validate_tmr(blob)
    if not val["valid"]:
        raise CliError("generated .tmr failed self-validation: %s" % "; ".join(val["errors"]))
    with open(args.output, "wb") as out_f:
        out_f.write(blob)
    meta = rec["brepMeta"]
    out_doc = {
        "output": args.output,
        "bytes": len(blob),
        "stage": meta["stageName"],
        "hmn": character_name(rec["info"]["hmnKind"]),
        "cpu": character_name(rec["info"]["cpuKind"]),
        "startFrame": meta["startFrame"],
        "frames": meta["frames"],
        "usedFighterMemory": meta["usedFighterMemory"],
        "placements": rec["placements"],
    }
    if args.json:
        _print_json(out_doc)
    else:
        print("Extracted %s -> %s (%d B .tmr v2, %s vs %s on %s, %d frames from f=%d, FTRM=%s)"
              % (args.file, args.output, len(blob), out_doc["hmn"], out_doc["cpu"], out_doc["stage"],
                 out_doc["frames"], out_doc["startFrame"], "yes" if out_doc["usedFighterMemory"] else "no"))
    return 0


# =============================================================================
# Argument Parser
# =============================================================================

def _add_json_flag(parser):
    parser.add_argument("--json", action="store_true", default=argparse.SUPPRESS, help="output machine-readable JSON")


def build_parser():
    root = argparse.ArgumentParser(
        prog="tm_cli.py",
        description="Project+ Training Mode Mod offline CLI toolkit",
    )
    root.add_argument("--json", action="store_true", default=False, help="output machine-readable JSON")
    sub = root.add_subparsers(dest="command", required=True)

    # ---- share ----
    p_share = sub.add_parser("share", help="Share Code inspect/encode/decode/diff/merge + QR")
    _add_json_flag(p_share)
    s_share = p_share.add_subparsers(dest="subcommand", required=True)

    p = s_share.add_parser("inspect", help="validate and inspect a Share Code")
    p.add_argument("code", help="Crockford Base32 Share Code")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_share_inspect)

    p = s_share.add_parser("encode", help="encode settings-*.bin or JSON into a Share Code")
    p.add_argument("--from", dest="source", required=True, help="input settings-a.bin or JSON file")
    p.add_argument("--areas", default="all", help="comma-separated area names, IDs, or presets (all, lab, visuals)")
    p.add_argument("--qr-ascii", action="store_true", help="print plain ASCII QR code")
    p.add_argument("--qr-svg", help="write standalone SVG QR code to file")
    p.add_argument("--qr-ecc", default="M", choices=["L", "M"], help="QR error correction level (default: M)")
    p.add_argument("--discord", action="store_true", help="format Discord-ready share card")
    p.add_argument("--no-hyphens", action="store_true", help="omit XXXX-XXXX hyphen grouping")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_share_encode)

    p = s_share.add_parser("decode", help="decode a Share Code to JSON and/or patch settings-*.bin")
    p.add_argument("code", help="Crockford Base32 Share Code")
    p.add_argument("--to", help="write decoded JSON to file")
    p.add_argument("--patch-settings", help="patch an existing settings-{a,b}.bin in place")
    p.add_argument("--areas", default=None, help="optional area filter mask")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_share_decode)

    p = s_share.add_parser("diff", help="diff two Share Codes area-by-area and field-by-field")
    p.add_argument("code_a", help="first Share Code")
    p.add_argument("code_b", help="second Share Code")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_share_diff)

    p = s_share.add_parser("merge", help="compose two Share Codes into one")
    p.add_argument("code_a", help="first Share Code")
    p.add_argument("code_b", help="second Share Code")
    p.add_argument("--prefer", default="b", choices=["a", "b"], help="which code wins overlapping areas (default: b)")
    p.add_argument("--no-hyphens", action="store_true", help="omit XXXX-XXXX hyphen grouping")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_share_merge)

    # ---- tmr ----
    p_tmr = sub.add_parser("tmr", help="Recording (.tmr v1/v2) inspect/validate/edit/compile/import-dtm")
    _add_json_flag(p_tmr)
    s_tmr = p_tmr.add_subparsers(dest="subcommand", required=True)

    p = s_tmr.add_parser("inspect", help="inspect a .tmr v1/v2 recording")
    p.add_argument("file", help="path to .tmr file")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_tmr_inspect)

    p = s_tmr.add_parser("validate", help="strictly validate a .tmr file")
    p.add_argument("file", help="path to .tmr file")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_tmr_validate)

    p = s_tmr.add_parser("trim", help="trim frame window [start, end) and re-encode as .tmr v2")
    p.add_argument("input", help="input .tmr file")
    p.add_argument("output", help="output .tmr file")
    p.add_argument("--start", type=int, required=True, help="inclusive start frame")
    p.add_argument("--end", type=int, required=True, help="exclusive end frame")
    p.add_argument("--side", default="both", choices=["hmn", "cpu", "both"], help="target side (default: both)")
    p.add_argument("--slot", type=int, default=None, help="optional 1-based slot (1..12)")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_tmr_trim)

    p = s_tmr.add_parser("mirror", help="horizontally mirror stick X and placements into .tmr v2")
    p.add_argument("input", help="input .tmr file")
    p.add_argument("output", help="output .tmr file")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_tmr_mirror)

    p = s_tmr.add_parser("remap", help="swap sides or move recording slots into .tmr v2")
    p.add_argument("input", help="input .tmr file")
    p.add_argument("output", help="output .tmr file")
    p.add_argument("--swap-sides", action="store_true", help="swap HMN and CPU slots and placements")
    p.add_argument("--move-slot", nargs=2, metavar=("SRC", "DST"), help="move slot SRC to DST (1..12 or side:1..12)")
    p.add_argument("--side", default="both", choices=["hmn", "cpu", "both"], help="side for numeric --move-slot")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_tmr_remap)

    p = s_tmr.add_parser("merge", help="merge populated slots from two .tmr files")
    p.add_argument("input_a", help="base .tmr file")
    p.add_argument("input_b", help="overlay .tmr file")
    p.add_argument("output", help="output .tmr file")
    p.add_argument("--prefer", default="b", choices=["a", "b"], help="winner on slot collision (default: b)")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_tmr_merge)

    p = s_tmr.add_parser("compile", help="compile a TAS/Lab text script into .tmr v2")
    p.add_argument("script", help="input TAS/Lab text script")
    p.add_argument("output", help="output .tmr file")
    p.add_argument("--hmn", default=None, help="HMN fighter id or name")
    p.add_argument("--cpu", default=None, help="CPU fighter id or name")
    p.add_argument("--stage", default=None, help="stage id or name")
    p.add_argument("--slot", type=int, default=None, help="target slot 1..12 (default: 1)")
    p.add_argument("--side", default=None, choices=["hmn", "cpu"], help="target side (default: cpu)")
    p.add_argument("--name", default=None, help="recording name metadata")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_tmr_compile)

    p = s_tmr.add_parser("import-dtm", help="import a Dolphin .dtm movie slice into .tmr v2")
    p.add_argument("movie", help="input Dolphin .dtm file")
    p.add_argument("output", help="output .tmr file")
    p.add_argument("--start-frame", type=int, default=0, help="starting frame in .dtm (default: 0)")
    p.add_argument("--frames", type=int, default=None, help="number of frames to export")
    p.add_argument("--p1-port", type=int, default=0, help="GC port mapped to HMN (0..3, default: 0)")
    p.add_argument("--p2-port", type=int, default=1, help="GC port mapped to CPU (0..3, default: 1)")
    p.add_argument("--hmn", default="0", help="HMN fighter id or name")
    p.add_argument("--cpu", default="7", help="CPU fighter id or name")
    p.add_argument("--stage", default="2", help="stage id or name")
    p.add_argument("--slot", type=int, default=1, help="target slot 1..12 (default: 1)")
    p.add_argument("--name", default=None, help="recording name metadata")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_tmr_import_dtm)

    # ---- sd ----
    p_sd = sub.add_parser("sd", help="Inspect SD card bests and settings (file, folder, or FAT sd.raw)")
    _add_json_flag(p_sd)
    s_sd = p_sd.add_subparsers(dest="subcommand", required=True)

    p = s_sd.add_parser("bests", help="parse bests-{a,b}.bin into table, CSV, or JSON")
    p.add_argument("target", help="bests-{a,b}.bin file, directory, or FAT16/FAT32 sd.raw image")
    p.add_argument("--format", default="table", choices=["csv", "json", "table"], help="output format")
    p.add_argument("--sd-path", default=None, help="folder inside FAT sd.raw (default: Project+/tm)")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_sd_bests)

    p = s_sd.add_parser("settings", help="inspect settings-{a,b}.bin from file, folder, or FAT sd.raw")
    p.add_argument("target", help="settings-{a,b}.bin file, directory, or FAT16/FAT32 sd.raw image")
    p.add_argument("--sd-path", default=None, help="folder inside FAT sd.raw (default: Project+/tm)")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_sd_settings)

    # ---- pack ----
    p_pack = sub.add_parser("pack", help="Create, inspect, and safely extract .tmpack bundles")
    _add_json_flag(p_pack)
    s_pack = p_pack.add_subparsers(dest="subcommand", required=True)

    p = s_pack.add_parser("create", help="bundle Share Codes and .tmr recordings into a .tmpack zip")
    p.add_argument("output", help="output .tmpack path")
    p.add_argument("--name", default="Training Pack", help="pack display name")
    p.add_argument("--author", default="", help="pack author")
    p.add_argument("--share", action="append", default=[], help="Share Code to bundle (repeatable)")
    p.add_argument("--tmr", action="append", default=[], help=".tmr file to bundle (repeatable)")
    p.add_argument("--notes", default="", help="pack notes text")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_pack_create)

    p = s_pack.add_parser("inspect", help="list manifest and validate embedded codes and recordings")
    p.add_argument("file", help="input .tmpack path")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_pack_inspect)

    p = s_pack.add_parser("extract", help="safely extract a .tmpack bundle")
    p.add_argument("file", help="input .tmpack path")
    p.add_argument("out_dir", help="destination directory")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_pack_extract)

    # ---- atk ----
    p_atk = sub.add_parser("atk", help="Format Attack Editor [ATKDIFF] logs")
    _add_json_flag(p_atk)
    s_atk = p_atk.add_subparsers(dest="subcommand", required=True)

    p = s_atk.add_parser("format", help="parse [ATKDIFF] lines into Markdown, BrawlCrate checklist, or JSON")
    p.add_argument("input", help="input log or diff text file")
    p.add_argument("--format", default="md", choices=["md", "brawlcrate", "json"], help="output format (default: md)")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_atk_format)

    # ---- tms ----
    p_tms = sub.add_parser("tms", help="Inspect and validate persistent .tms (TMSV v1) savestates")
    _add_json_flag(p_tms)
    s_tms = p_tms.add_subparsers(dest="subcommand", required=True)

    p = s_tms.add_parser("inspect", help="inspect a .tms TMSV v1 savestate")
    p.add_argument("file", help="input .tms file")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_tms_inspect)

    p = s_tms.add_parser("validate", help="validate .tms header and payload IEEE CRC-32")
    p.add_argument("file", help="input .tms file")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_tms_validate)

    # ---- brep ----
    p_brep = sub.add_parser("brep", help="Inspect Brawl Online .brep replays & extract .tmr v2 training moments")
    _add_json_flag(p_brep)
    s_brep = p_brep.add_subparsers(dest="subcommand", required=True)

    p = s_brep.add_parser("inspect", help="inspect a Brawl Online .brep replay and auto-detect key moments")
    p.add_argument("file", help="input .brep file")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_brep_inspect)

    p = s_brep.add_parser("extract", help="extract a .brep frame window + exact FTRM placements into a .tmr v2 file")
    p.add_argument("file", help="input .brep file")
    p.add_argument("output", help="output .tmr file")
    p.add_argument("--start-frame", type=int, default=0, help="starting frame in replay (default: 0)")
    p.add_argument("--frames", type=int, default=300, help="number of frames to extract (default: 300)")
    p.add_argument("--hmn-port", type=int, default=None, help="1-based replay port mapped to HMN (default: first active)")
    p.add_argument("--cpu-port", type=int, default=None, help="1-based replay port mapped to CPU (default: second active)")
    p.add_argument("--slot", type=int, default=1, help="target recording slot 1..12 (default: 1)")
    p.add_argument("--name", default=None, help="recording name metadata")
    _add_json_flag(p)
    p.set_defaults(func=_cmd_brep_extract)

    return root


def main(argv=None):
    parser = build_parser()
    try:
        args = parser.parse_args(argv)
        return int(args.func(args))
    except (CliError, OSError) as exc:
        sys.stderr.write("error: %s\n" % exc)
        return 1


if __name__ == "__main__":
    sys.exit(main())
