// Deterministic shrinking stateful property fuzzers (suite `prop_shrink`).
//
// Run quickly in `make check-host` (default 200 iterations/property) and deeply
// under ASan + MSVC /RTCsu via `make fuzz-host` (TM_FUZZ_ITERS=1000).
// Any failing sequence is delta-minimized (ddmin) before reporting so failures
// surface as the shortest reproducible counterexample.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TM_CPU_BRAIN_PURE_ONLY
#include "extra/curated_isolation_core.h"
#include "extra/di_cstick_core.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/cpu/brain.h"
#include "main/cpu/di_logic.h"
#include "main/extra.h"
#include "main/game/tracker_attribution.h"
#include "main/record/slots.h"
#include "main/savestate/tms_format.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/format.h"
#include "main/storage/settings_file.h"
#include "main/storage/share_code.h"
#include "main/storage/storage.h"
#include "stub/packed_file.h"

using namespace tm;

namespace {
    struct PropRng {
        u32 s;
        explicit PropRng(u32 seed) : s(seed != 0u ? seed : 0x544D5031u) {}
        u32 next()
        {
            s ^= s << 13;
            s ^= s >> 17;
            s ^= s << 5;
            return s;
        }
        u32 below(u32 n) { return n != 0u ? (next() % n) : 0u; }
        u8 byte() { return static_cast<u8>(next() & 0xFFu); }
    };

    int propIters(int defaultIters)
    {
        const char* env = getenv("TM_FUZZ_ITERS");
        if (env != NULL && env[0] != '\0')
        {
            int v = atoi(env);
            if (v > 0)
            {
                return v;
            }
        }
        return defaultIters;
    }

    u32 propBaseSeed(u32 salt)
    {
        u32 base = 0x544D5031u;
        const char* env = getenv("TM_FUZZ_SEED");
        if (env != NULL && env[0] != '\0')
        {
            base = static_cast<u32>(strtoul(env, NULL, 0));
        }
        return base ^ salt;
    }

    // Generic deterministic delta-debugging (ddmin) sequence minimizer.
    // `pred(ops, len)` returns true if the invariant HOLDS, false on violation.
    // Shrinks `ops[0..len)` in place to a 1-minimal failing subsequence.
    template <typename Op, typename Pred>
    int shrinkOps(Op* ops, int len, Pred pred)
    {
        if (len <= 1 || pred(ops, len))
        {
            return len;
        }
        Op scratch[64];
        if (len > 64)
        {
            return len;
        }
        // Pass 1: binary chunk removal (halves, quarters, ...).
        int chunk = len / 2;
        while (chunk >= 1 && len > 1)
        {
            bool progress = false;
            for (int start = 0; start < len; start += chunk)
            {
                int end = start + chunk;
                if (end > len)
                {
                    end = len;
                }
                int newLen = 0;
                for (int i = 0; i < len; i++)
                {
                    if (i < start || i >= end)
                    {
                        scratch[newLen++] = ops[i];
                    }
                }
                if (newLen > 0 && !pred(scratch, newLen))
                {
                    memcpy(ops, scratch, static_cast<size_t>(newLen) * sizeof(Op));
                    len = newLen;
                    progress = true;
                    break;
                }
            }
            if (!progress)
            {
                chunk /= 2;
            }
            else if (chunk > len / 2)
            {
                chunk = len / 2;
            }
        }
        return len;
    }

    bool isFiniteF(float x)
    {
        return (x == x) && (x <= 3.4e38f) && (x >= -3.4e38f);
    }

    void bootCleanSettings(main::Settings& out)
    {
        u8* blk = host::fakes::block();
        memset(blk, 0, iface::kSettingsBlockSize);
        main::loadSettings(blk);
        out = main::settings();
    }

    // ---- 1. Curated Isolation FSM shrinking stateful fuzzer ----------------

    struct IsoOp {
        u8 kind;
        u8 a;
        u8 b;
        u8 c;
    };

    enum IsoOpKind {
        kIsoEnter = 0,
        kIsoExit = 1,
        kIsoEditTier1 = 2,
        kIsoEditTier2 = 3,
        kIsoEditTier3 = 4,
        kIsoEditStageSpeed = 5,
        kIsoSaveAndCheck = 6,
        kIsoOpCount
    };

    struct IsoRunner {
        bool operator()(const IsoOp* ops, int len) const
        {
            extra::CuratedIsolationState iso;
            extra::curatedIsolationReset(iso);

            main::Settings live;
            bootCleanSettings(live);
            // Seed distinctive Home Lab baseline across all 3 layers.
            live.osd.menuAccent = main::kMenuAccentCrimson;
            live.controls.menuStyle = main::kMenuStyleRail;
            live.inputViewerOpts.labels = 1;
            live.display.hitboxes = display::kWhoBoth;
            live.display.inputViewer = display::kWhoBoth;
            live.display.diVectorMode = 2;
            live.general.actionLog = main::kActionLogP1;
            live.general.gameSpeed = 2;
            live.general.playerPercent = 66;
            live.general.moveStaling = 0;
            live.stageOptions.hazards = 2;
            live.characterRng.peachTurnip = main::kTurnipStitchFace;
            live.fighterMechanics.peachFloat = 1;
            live.cpu.options.tdi = cpu::kTdiOutwards;
            live.cpuTables.hits[0].action[0] = 3;

            main::Settings expectedHome = live;
            for (int i = 0; i < len; i++)
            {
                const IsoOp& op = ops[i];
                switch (op.kind)
                {
                case kIsoEnter:
                {
                    bool wasActive = (iso.active != 0u);
                    u32 flags = static_cast<u32>(op.a);
                    extra::curatedIsolationEnter(iso, live, flags);
                    if (!iso.active)
                    {
                        return false;
                    }
                    // Tier-3 gameplay must be neutralized when not allowed.
                    if (live.general.playerPercent != 0 || live.general.moveStaling != 1)
                    {
                        return false;
                    }
                    if ((flags & extra::kCuratedAllowCpuOptions) == 0u && live.cpuTables.hits[0].action[0] != 0)
                    {
                        return false;
                    }
                    if (!wasActive && (flags & extra::kCuratedResetLayer2) != 0u && live.display.diVectorMode != 0)
                    {
                        return false;
                    }
                    break;
                }
                case kIsoExit:
                {
                    extra::curatedIsolationExit(iso, live);
                    if (iso.active)
                    {
                        return false;
                    }
                    // Home Lab Layer-2/3 state must match expectedHome bit-for-bit.
                    if (live.display.hitboxes != expectedHome.display.hitboxes
                        || live.display.diVectorMode != expectedHome.display.diVectorMode
                        || live.general.actionLog != expectedHome.general.actionLog
                        || live.general.gameSpeed != expectedHome.general.gameSpeed
                        || live.general.playerPercent != expectedHome.general.playerPercent
                        || live.general.moveStaling != expectedHome.general.moveStaling
                        || live.stageOptions.hazards != expectedHome.stageOptions.hazards
                        || live.characterRng.peachTurnip != expectedHome.characterRng.peachTurnip
                        || live.fighterMechanics.peachFloat != expectedHome.fighterMechanics.peachFloat
                        || live.cpu.options.tdi != expectedHome.cpu.options.tdi
                        || live.cpuTables.hits[0].action[0] != expectedHome.cpuTables.hits[0].action[0]
                        || live.osd.menuAccent != expectedHome.osd.menuAccent
                        || live.controls.menuStyle != expectedHome.controls.menuStyle
                        || live.inputViewerOpts.labels != expectedHome.inputViewerOpts.labels)
                    {
                        return false;
                    }
                    // P1 bit of inputViewer tracks Tier-1 edits, CPU bit stays Home Lab's.
                    if ((live.display.inputViewer & display::kWhoCpu)
                        != (expectedHome.display.inputViewer & display::kWhoCpu))
                    {
                        return false;
                    }
                    break;
                }
                case kIsoEditTier1:
                {
                    u8 accent = static_cast<u8>(op.a % main::kMenuAccentCount);
                    u8 style = static_cast<u8>(op.b % main::kMenuStyleCount);
                    u8 labels = static_cast<u8>(op.c & 1u);
                    live.osd.menuAccent = accent;
                    live.controls.menuStyle = style;
                    live.inputViewerOpts.labels = labels;
                    expectedHome.osd.menuAccent = accent;
                    expectedHome.controls.menuStyle = style;
                    expectedHome.inputViewerOpts.labels = labels;
                    break;
                }
                case kIsoEditTier2:
                {
                    live.display.hitboxes = static_cast<u8>(op.a & 3u);
                    live.display.diVectorMode = static_cast<u8>(op.b % 4u);
                    live.general.actionLog = static_cast<u8>(op.c % 3u);
                    if (!iso.active)
                    {
                        expectedHome.display.hitboxes = live.display.hitboxes;
                        expectedHome.display.diVectorMode = live.display.diVectorMode;
                        expectedHome.general.actionLog = live.general.actionLog;
                    }
                    break;
                }
                case kIsoEditTier3:
                {
                    live.general.playerPercent = static_cast<u8>(op.a % 150u);
                    live.characterRng.peachTurnip = static_cast<u8>(op.b % 9u);
                    live.cpu.options.tdi = static_cast<u8>(op.c % cpu::kTdiCount);
                    if (!iso.active)
                    {
                        expectedHome.general.playerPercent = live.general.playerPercent;
                        expectedHome.characterRng.peachTurnip = live.characterRng.peachTurnip;
                        expectedHome.cpu.options.tdi = live.cpu.options.tdi;
                    }
                    break;
                }
                case kIsoEditStageSpeed:
                {
                    live.stageOptions.hazards = static_cast<u8>(op.a % 3u);
                    live.general.gameSpeed = static_cast<u8>(op.b % 5u);
                    if (!iso.active)
                    {
                        expectedHome.stageOptions.hazards = live.stageOptions.hazards;
                        expectedHome.general.gameSpeed = live.general.gameSpeed;
                    }
                    break;
                }
                case kIsoSaveAndCheck:
                {
                    main::Settings projected = live;
                    extra::curatedIsolationProjectSavedView(iso, projected);
                    // Projected save must ALWAYS preserve Home Lab Layer-2/3 and reflect latest Tier-1!
                    if (projected.osd.menuAccent != expectedHome.osd.menuAccent
                        || projected.controls.menuStyle != expectedHome.controls.menuStyle
                        || projected.inputViewerOpts.labels != expectedHome.inputViewerOpts.labels
                        || projected.display.hitboxes != expectedHome.display.hitboxes
                        || projected.display.diVectorMode != expectedHome.display.diVectorMode
                        || projected.general.playerPercent != expectedHome.general.playerPercent
                        || projected.stageOptions.hazards != expectedHome.stageOptions.hazards
                        || projected.characterRng.peachTurnip != expectedHome.characterRng.peachTurnip
                        || projected.cpu.options.tdi != expectedHome.cpu.options.tdi)
                    {
                        return false;
                    }
                    break;
                }
                default:
                    break;
                }
            }
            // Final exit invariant.
            extra::curatedIsolationExit(iso, live);
            return !iso.active && live.display.hitboxes == expectedHome.display.hitboxes
                   && live.general.playerPercent == expectedHome.general.playerPercent
                   && live.osd.menuAccent == expectedHome.osd.menuAccent;
        }
    };

    // ---- 3. Dual-slot settings torn-write power-loss FSM -------------------

    struct SdOp {
        u8 kind;
        u8 slot;     // 0=A, 1=B
        u16 param;
        u8 val;
    };

    enum SdOpKind {
        kSdWriteClean = 0,
        kSdCorruptByte = 1,
        kSdTruncate = 2,
        kSdRemove = 3,
        kSdReboot = 4,
        kSdOpCount
    };

    static const char kPropFileA[] = "settings-a.bin";
    static const char kPropFileB[] = "settings-b.bin";

    struct SdRunner {
        static void pump(int n)
        {
            for (int i = 0; i < n; i++)
            {
                storage::onRender(host::fakes::match());
            }
        }
        static void reboot()
        {
            storage::detach();
            host::log::clear();
            u8* blk = host::fakes::block();
            memset(blk, 0, iface::kSettingsBlockSize);
            main::loadSettings(blk);
            storage::attach(blk);
            pump(6);
        }
        bool operator()(const SdOp* ops, int len) const
        {
            storage::detach();
            host::mem::clearArena();
            host::fakes::reset();
            host::card::reset();
            reboot();

            // Oracle tracks the last known intact content + sequence for slots A and B.
            struct SlotSnap {
                bool valid;
                u32 seq;
                u8 playerPct;
                u8 accent;
            };
            SlotSnap snap[2];
            memset(snap, 0, sizeof(snap));
            u32 lastSeenSeq[2] = {0u, 0u};

            for (int i = 0; i < len; i++)
            {
                const SdOp& op = ops[i];
                const char* fname = (op.slot & 1u) == 0u ? kPropFileA : kPropFileB;
                switch (op.kind)
                {
                case kSdWriteClean:
                {
                    int writesBefore = host::card::writes();
                    u8 lmax = static_cast<u8>(30u + (op.val % 35u));
                    u8 acc = static_cast<u8>(op.param % main::kMenuAccentCount);
                    main::settings().general.ledgeMaxFrames = lmax;
                    main::settings().osd.menuAccent = acc;
                    storage::settingsMenuClosed();
                    pump(6);
                    if (host::card::writes() > writesBefore)
                    {
                        // Refresh ONLY the slot whose sequence actually advanced from this write.
                        for (int s = 0; s < 2; s++)
                        {
                            const char* fn = s == 0 ? kPropFileA : kPropFileB;
                            if (host::card::has(fn) && host::card::size(fn) >= sizeof(storage::FileHeader))
                            {
                                u32 seq = reinterpret_cast<const storage::FileHeader*>(host::card::data(fn))->sequence;
                                if (seq > lastSeenSeq[s] && seq != 0u)
                                {
                                    lastSeenSeq[s] = seq;
                                    snap[s].valid = true;
                                    snap[s].seq = seq;
                                    snap[s].playerPct = lmax;
                                    snap[s].accent = acc;
                                }
                            }
                        }
                    }
                    break;
                }
                case kSdCorruptByte:
                {
                    int s = op.slot & 1;
                    if (host::card::has(fname) && host::card::size(fname) > 0u)
                    {
                        u32 sz = host::card::size(fname);
                        u32 idx = op.param % sz;
                        u8* d = host::card::data(fname);
                        u8 mask = static_cast<u8>((op.val == 0u) ? 0x5Au : op.val);
                        d[idx] ^= mask;
                        // Only bytes inside [0, FileHeader + payload) invalidate checksum;
                        // corrupting trailing unused bytes might still pass checksum if size > body,
                        // so mark oracle uncertain when we corrupt a slot directly.
                        snap[s].valid = false;
                    }
                    break;
                }
                case kSdTruncate:
                {
                    int s = op.slot & 1;
                    if (host::card::has(fname))
                    {
                        u32 sz = host::card::size(fname);
                        u32 newSz = sz > 0u ? (op.param % sz) : 0u;
                        u8 copy[8192];
                        if (newSz > sizeof(copy))
                        {
                            newSz = sizeof(copy);
                        }
                        if (newSz > 0u)
                        {
                            memcpy(copy, host::card::data(fname), newSz);
                        }
                        host::card::put(fname, copy, newSz);
                        snap[s].valid = false;
                    }
                    break;
                }
                case kSdRemove:
                {
                    int s = op.slot & 1;
                    host::card::remove(fname);
                    snap[s].valid = false;
                    break;
                }
                case kSdReboot:
                {
                    reboot();
                    // Every field must be within sanitized bounds after reboot.
                    if (main::settings().osd.menuAccent >= main::kMenuAccentCount)
                    {
                        return false;
                    }
                    // If at least one untouched valid slot remains, verify we never lost both
                    // or loaded corrupt out-of-range values. When BOTH slots are known intact,
                    // the higher sequence must win!
                    if (snap[0].valid && snap[1].valid)
                    {
                        const SlotSnap& win = (snap[0].seq >= snap[1].seq) ? snap[0] : snap[1];
                        if (main::settings().general.ledgeMaxFrames != win.playerPct
                            || main::settings().osd.menuAccent != win.accent)
                        {
                            return false;
                        }
                    }
                    else if (snap[0].valid && !host::card::has(kPropFileB))
                    {
                        if (main::settings().general.ledgeMaxFrames != snap[0].playerPct
                            || main::settings().osd.menuAccent != snap[0].accent)
                        {
                            return false;
                        }
                    }
                    else if (snap[1].valid && !host::card::has(kPropFileA))
                    {
                        if (main::settings().general.ledgeMaxFrames != snap[1].playerPct
                            || main::settings().osd.menuAccent != snap[1].accent)
                        {
                            return false;
                        }
                    }
                    break;
                }
                default:
                    break;
                }
            }
            storage::detach();
            host::card::reset();
            return true;
        }
    };

    // ---- 6. Record Slot stateful sequence fuzzer ---------------------------

    struct RecOp {
        u8 kind; // 0=write, 1=dropFront, 2=corruptEndAndRead
        u16 t;
        u16 buttons;
        s8 sx;
        s8 sy;
        u8 lt;
        u8 rt;
    };

    static record::Slot s_fuzzSlot;
    static record::Input s_oracle[record::kMaxFrames];
    static bool s_oracleSet[record::kMaxFrames];

    struct RecRunner {
        bool operator()(const RecOp* ops, int len) const
        {
            memset(&s_fuzzSlot, 0, sizeof(s_fuzzSlot));
            s_fuzzSlot.start = record::kNoFrame;
            memset(s_oracle, 0, sizeof(s_oracle));
            memset(s_oracleSet, 0, sizeof(s_oracleSet));
            int oracleStart = record::kNoFrame;
            int oracleEnd = 0;

            for (int i = 0; i < len; i++)
            {
                const RecOp& op = ops[i];
                if (op.kind == 0u)
                {
                    int t = static_cast<int>(op.t % 256u);
                    // Discrete 1/8 float steps keep palette strictly lossless across all 256 frames.
                    record::Input in;
                    memset(&in, 0, sizeof(in));
                    in.buttons = static_cast<u32>(op.buttons);
                    in.x = static_cast<float>((static_cast<int>(op.sx) % 9)) * 0.125f;
                    in.y = static_cast<float>((static_cast<int>(op.sy) % 9)) * 0.125f;
                    in.cx = -in.x;
                    in.cy = -in.y;
                    in.l = static_cast<float>(op.lt & 7u) * 0.125f;
                    in.r = static_cast<float>(op.rt & 7u) * 0.125f;
                    in.press = static_cast<u8>(op.lt & 3u);
                    record::slotWrite(s_fuzzSlot, t, in);
                    if (oracleStart == record::kNoFrame || t < oracleStart)
                    {
                        oracleStart = t;
                    }
                    if (t > oracleEnd)
                    {
                        record::Input zero;
                        memset(&zero, 0, sizeof(zero));
                        for (int k = oracleEnd; k < t; k++)
                        {
                            s_oracle[k] = zero;
                            s_oracleSet[k] = (k >= oracleStart);
                        }
                    }
                    s_oracle[t] = in;
                    s_oracleSet[t] = true;
                    for (int k = t + 1; k < oracleEnd; k++)
                    {
                        s_oracleSet[k] = false;
                    }
                    oracleEnd = t + 1;
                    if (s_fuzzSlot.end != oracleEnd || s_fuzzSlot.start != oracleStart)
                    {
                        return false;
                    }
                }
                else if (op.kind == 1u)
                {
                    int drop = static_cast<int>(op.t % 64u);
                    record::slotDropFront(s_fuzzSlot, drop);
                    if (drop > 0 && oracleEnd > 0)
                    {
                        if (drop >= oracleEnd)
                        {
                            oracleStart = record::kNoFrame;
                            oracleEnd = 0;
                        }
                        else
                        {
                            for (int k = 0; k < oracleEnd - drop; k++)
                            {
                                s_oracle[k] = s_oracle[k + drop];
                                s_oracleSet[k] = s_oracleSet[k + drop];
                            }
                            oracleEnd -= drop;
                            oracleStart = (oracleStart > drop) ? (oracleStart - drop) : 0;
                        }
                    }
                    if (s_fuzzSlot.end != oracleEnd || s_fuzzSlot.start != oracleStart)
                    {
                        return false;
                    }
                }
                else
                {
                    // Hostile corrupted s.end > kMaxFrames must never crash/OOB on read!
                    u16 savedEnd = s_fuzzSlot.end;
                    s_fuzzSlot.end = static_cast<u16>(record::kMaxFrames + 123u);
                    record::Input tmp;
                    if (record::slotRead(s_fuzzSlot, record::kMaxFrames, tmp))
                    {
                        return false;
                    }
                    if (record::slotRead(s_fuzzSlot, -1, tmp))
                    {
                        return false;
                    }
                    s_fuzzSlot.end = savedEnd;
                }

                // Bit-exact verification across entire live range [oracleStart, oracleEnd).
                if (oracleStart != record::kNoFrame)
                {
                    for (int k = oracleStart; k < oracleEnd; k++)
                    {
                        record::Input got;
                        if (!record::slotRead(s_fuzzSlot, k, got))
                        {
                            return false;
                        }
                        if (got.buttons != s_oracle[k].buttons || got.x != s_oracle[k].x || got.y != s_oracle[k].y
                            || got.cx != s_oracle[k].cx || got.cy != s_oracle[k].cy || got.l != s_oracle[k].l
                            || got.r != s_oracle[k].r || got.press != s_oracle[k].press)
                        {
                            return false;
                        }
                    }
                }
                record::Input oob;
                if (record::slotRead(s_fuzzSlot, oracleEnd, oob))
                {
                    return false;
                }
            }
            return true;
        }
    };

    static storage::ShareCodeScratch s_propShareScratch;
}

// 1. Curated Isolation FSM (3-layer bidirectional snapshot/projection/exit)
TEST(prop_shrink, curated_isolation_fsm)
{
    PropRng rng(propBaseSeed(0x11111111u));
    const int iters = propIters(200);
    IsoRunner run;
    for (int it = 0; it < iters; it++)
    {
        IsoOp ops[24];
        int len = 4 + static_cast<int>(rng.below(20u));
        for (int i = 0; i < len; i++)
        {
            ops[i].kind = static_cast<u8>(rng.below(kIsoOpCount));
            ops[i].a = rng.byte();
            ops[i].b = rng.byte();
            ops[i].c = rng.byte();
        }
        if (!run(ops, len))
        {
            int shrunk = shrinkOps(ops, len, run);
            host::test::fail(__FILE__, __LINE__,
                             "curated_isolation_fsm failed on iter %d (shrunk %d -> %d ops, first op kind=%u a=%u)",
                             it, len, shrunk, ops[0].kind, ops[0].a);
            return;
        }
    }
    NOTE("%d sequences", iters);
}

// 2. Settings + ShareCode wire/clamp idempotence & corruption rejection
TEST(prop_shrink, settings_share_code_roundtrip_and_idempotence)
{
    PropRng rng(propBaseSeed(0x22222222u));
    const int iters = propIters(200);
    const u32 allAreasMask = storage::kAllAreas;

    for (int it = 0; it < iters; it++)
    {
        main::Settings raw;
        bootCleanSettings(raw);
        // Fuzz raw bytes across persisted settings payload, preserving header size/version.
        u8* bytes = reinterpret_cast<u8*>(&raw);
        for (u32 b = 8u; b < sizeof(main::Settings); b++)
        {
            bytes[b] = rng.byte();
        }
        storage::shareClampMenuSettings(raw);
        main::Settings twice = raw;
        storage::shareClampMenuSettings(twice);
        if (memcmp(&raw, &twice, sizeof(main::Settings)) != 0)
        {
            host::test::fail(__FILE__, __LINE__, "shareClampMenuSettings not idempotent on iter %d", it);
            return;
        }

        // Encode random non-empty area subset; verify selective apply & exclusion preservation.
        u32 mask = (rng.next() & allAreasMask);
        if (mask == 0u)
        {
            mask = storage::kShareMaskCpu;
        }
        char code[storage::kShareMaxCodeChars];
        storage::ShareCodeStats enc;
        int rc = storage::encodeShareCode(raw, mask, code, sizeof(code), s_propShareScratch, &enc);
        if (rc != storage::kShareOk)
        {
            host::test::fail(__FILE__, __LINE__, "encodeShareCode failed rc=%d mask=0x%x iter=%d", rc, mask, it);
            return;
        }

        main::Settings dst;
        bootCleanSettings(dst);
        dst.general.playerPercent = 111;
        dst.osd.menuAccent = main::kMenuAccentCrimson;
        main::Settings dstOrig = dst;

        storage::ShareCodeStats dec;
        rc = storage::applyShareCode(code, dst, storage::kShareMaskAll, s_propShareScratch, &dec);
        if (rc != storage::kShareOk || dec.appliedMask != mask)
        {
            host::test::fail(__FILE__, __LINE__, "applyShareCode mismatch rc=%d applied=0x%x want=0x%x iter=%d",
                             rc, dec.appliedMask, mask, it);
            return;
        }
        // Excluded areas must remain bit-for-bit untouched.
        for (int a = 1; a <= storage::kAreaLast; a++)
        {
            u16 off = 0u, sz = 0u;
            if (!storage::areaBounds(a, off, sz))
            {
                continue;
            }
            const u8* dNow = reinterpret_cast<const u8*>(&dst) + off;
            const u8* dOld = reinterpret_cast<const u8*>(&dstOrig) + off;
            if ((mask & storage::areaBit(a)) == 0u)
            {
                if (memcmp(dNow, dOld, sz) != 0)
                {
                    host::test::fail(__FILE__, __LINE__, "excluded area %d mutated on iter %d", a, it);
                    return;
                }
            }
        }

        // Mutate a random non-hyphen character in the code: must be rejected without touching dst.
        size_t clen = strlen(code);
        if (clen > 6u)
        {
            size_t pos = rng.below(static_cast<u32>(clen));
            if (code[pos] == '-')
            {
                pos = (pos + 1u) % clen;
            }
            char saved = code[pos];
            code[pos] = (saved == 'Z') ? 'A' : 'Z';
            main::Settings beforeBad = dst;
            int badRc = storage::applyShareCode(code, dst, storage::kShareMaskAll, s_propShareScratch, &dec);
            if (badRc == storage::kShareOk || memcmp(&beforeBad, &dst, sizeof(main::Settings)) != 0)
            {
                host::test::fail(__FILE__, __LINE__, "corrupted share code accepted or mutated dst at pos %u iter %d",
                                 static_cast<unsigned>(pos), it);
                return;
            }
            code[pos] = saved;
        }
    }
    NOTE("%d share-code roundtrips + corruptions", iters);
}

// 3. Dual-slot SD settings torn-write power-loss recovery
TEST(prop_shrink, dual_slot_torn_write_power_loss)
{
    PropRng rng(propBaseSeed(0x33333333u));
    const int iters = propIters(150);
    SdRunner run;
    for (int it = 0; it < iters; it++)
    {
        SdOp ops[16];
        int len = 4 + static_cast<int>(rng.below(12u));
        for (int i = 0; i < len; i++)
        {
            ops[i].kind = static_cast<u8>(rng.below(kSdOpCount));
            ops[i].slot = static_cast<u8>(rng.below(2u));
            ops[i].param = static_cast<u16>(rng.next() & 0xFFFFu);
            ops[i].val = rng.byte();
        }
        ops[len - 1].kind = kSdReboot;
        if (!run(ops, len))
        {
            int shrunk = shrinkOps(ops, len, run);
            char detail[256];
            int p = snprintf(detail, sizeof(detail), "shrunk %d -> %d ops:", len, shrunk);
            for (int k = 0; k < shrunk && p < 220; k++)
            {
                p += snprintf(detail + p, sizeof(detail) - p, " [k=%u s=%u p=%u v=%u]",
                              ops[k].kind, ops[k].slot, ops[k].param, ops[k].val);
            }
            host::test::fail(__FILE__, __LINE__,
                             "dual_slot_torn_write_power_loss failed on iter %d (%s)", it, detail);
            return;
        }
    }
    NOTE("%d torn-write sequences", iters);
}

// 4. Packed TMPK v2 / REL header hostile fuzzer
TEST(prop_shrink, packed_rel_and_split_stream_fuzzer)
{
    PropRng rng(propBaseSeed(0x44444444u));
    const int iters = propIters(400);
    u8 buf[1024];
    int reachedPastTrailer = 0;
    int reachedPastModuleId = 0;

    for (int it = 0; it < iters; it++)
    {
        u32 sz = ((it & 1) != 0)
                     ? (64u + (rng.below(sizeof(buf) - 64u) & ~31u))
                     : rng.below(sizeof(buf));
        for (u32 i = 0u; i < sz; i++)
        {
            buf[i] = rng.byte();
        }
        // Half the iterations inject a host-native TMPK v2 trailer + entry table with
        // fuzzed offsets/sizes/headers so we exercise deep validation, not just magic checks.
        if ((it & 1) != 0 && sz >= packed::kTrailerSize + packed::kEntrySize)
        {
            u32 tOff = sz - packed::kTrailerSize;
            u32 count = 1u + rng.below(packed::kMaxModules);
            u32 tblBytes = count * packed::kEntrySize;
            if (tblBytes <= tOff)
            {
                u32 tblOff = tOff - tblBytes;
                packed::Trailer* tr = reinterpret_cast<packed::Trailer*>(buf + tOff);
                memset(tr, 0, sizeof(*tr));
                tr->magic = packed::kTrailerMagic;
                tr->format = packed::kFormatVersion;
                tr->count = count;
                tr->tableOffset = tblOff;
                packed::Entry* entries = reinterpret_cast<packed::Entry*>(buf + tblOff);
                for (u32 e = 0u; e < count; e++)
                {
                    memset(&entries[e], 0, sizeof(entries[e]));
                    u32 mOff = (rng.below(tblOff + 1u)) & ~31u;
                    u32 mSz = (rng.below(tblOff - mOff + 1u)) & ~31u;
                    entries[e].id = 21582u + e;
                    entries[e].kind = (e == 0u) ? iface::kKindMatch : iface::kKindExtra;
                    entries[e].offset = mOff;
                    entries[e].size = mSz;
                    entries[e].checksum = (mSz > 0u) ? packed::checksum(buf + mOff, mSz) : 0u;
                }
            }
        }
        packed::Image imgs[packed::kMaxModules];
        u32 cnt = 0xDEADBEEFu;
        const char* err = packed::inspect(buf, sz, imgs, cnt);
        if (err == NULL || strcmp(err, "no trailer") != 0)
        {
            reachedPastTrailer++;
        }
        CHECK(cnt <= packed::kMaxModules);

        // Also fuzz checkHeader directly with structured valid ID/version and hostile
        // fixSize (including < sizeof(OSModuleHeader)), section/import offsets, and sizes.
        if (sz >= sizeof(OSModuleHeader))
        {
            OSModuleHeader* h = reinterpret_cast<OSModuleHeader*>(buf);
            if ((it & 1) != 0)
            {
                h->info.id = 21582u;
                h->info.version = 3u;
                u32 mode = rng.below(5u);
                if (mode == 0u)
                {
                    // Explicitly probe fixSize < sizeof(OSModuleHeader) with zeroed tables.
                    h->fixSize = rng.below(static_cast<u32>(sizeof(OSModuleHeader)));
                    h->relOffset = 0u;
                    h->impOffset = 0u;
                    h->impSize = 0u;
                    h->info.sectionInfoOffset = 0u;
                    h->info.numSections = 1u + rng.below(3u);
                }
                else if (mode == 1u)
                {
                    h->fixSize = sizeof(OSModuleHeader) + rng.below(sz - sizeof(OSModuleHeader) + 1u);
                    h->relOffset = rng.below(sz + 1u);
                    h->impOffset = (rng.below(h->fixSize + 1u)) & ~3u;
                    h->impSize = rng.below(4u) * static_cast<u32>(sizeof(OSImportInfo));
                    h->info.sectionInfoOffset = (rng.below(h->fixSize + 1u)) & ~3u;
                    h->info.numSections = 1u + rng.below(8u);
                }
            }
            const char* herr = packed::checkHeader(h, sz, 21582u);
            if (herr == NULL || strcmp(herr, "wrong module id") != 0)
            {
                reachedPastModuleId++;
            }
            if (herr == NULL)
            {
                // Postconditions required by split-stream loader::loadOne().
                CHECK(h->fixSize >= sizeof(OSModuleHeader));
                CHECK(h->fixSize <= sz);
                CHECK(h->info.numSections > 0u && h->info.numSections <= 64u);
            }
        }
    }
    CHECK(reachedPastTrailer > 0);
    CHECK(reachedPastModuleId > 0);

    // Verify chained FNV-1a parity across random chunk splits.
    for (int it = 0; it < iters; it++)
    {
        u32 sz = 1u + rng.below(sizeof(buf));
        for (u32 i = 0u; i < sz; i++)
        {
            buf[i] = rng.byte();
        }
        u32 whole = packed::checksum(buf, sz);
        u32 split = rng.below(sz + 1u);
        u32 h1 = packed::checksum(buf, split, packed::kFnvOffset);
        u32 h2 = packed::checksum(buf + split, sz - split, h1);
        if (whole != h2)
        {
            host::test::fail(__FILE__, __LINE__, "chained FNV-1a mismatch whole=0x%08x chained=0x%08x", whole, h2);
            return;
        }
    }
    NOTE("%d hostile REL/TMPK inputs + chained checksum checks", iters);
}

// 5. Brain pure predicates, NaN/subnormal DI math, 4P team/attribution invariants
TEST(prop_shrink, brain_pure_predicates_and_di_math)
{
    PropRng rng(propBaseSeed(0x55555555u));
    const int iters = propIters(500);
    union { u32 u; float f; } uf;

    for (int it = 0; it < iters; it++)
    {
        // Include hostile float patterns: NaN, +/-Inf, subnormals, huge magnitudes, normal values.
        auto randFloat = [&]() -> float {
            u32 mode = rng.below(12u);
            if (mode == 0u) { uf.u = 0x7FC00000u; return uf.f; } // qNaN
            if (mode == 1u) { uf.u = 0x7F800000u; return uf.f; } // +Inf
            if (mode == 2u) { uf.u = 0xFF800000u; return uf.f; } // -Inf
            if (mode == 3u) { uf.u = 0x00000001u; return uf.f; } // min subnormal
            if (mode == 4u) { uf.u = 0x00000000u; return uf.f; } // +0
            if (mode == 5u) { uf.u = 0x80000000u; return uf.f; } // -0
            if (mode == 6u) { return 1e8f; }
            if (mode == 7u) { return -1e9f; }
            if (mode == 8u) { return 1e20f; }
            if (mode == 9u) { return 5e5f; }
            return (static_cast<float>(static_cast<int>(rng.next() % 20001u) - 10000)) * 0.01f;
        };

        float kx = randFloat(), ky = randFloat(), fx = randFloat(), fy = randFloat();
        float ux = 0.0f, uy = 0.0f, len = 0.0f;
        cpu::safeNormalizeKb(kx, ky, fx, fy, ux, uy, len);
        if (!isFiniteF(ux) || !isFiniteF(uy) || !isFiniteF(len) || len <= 0.0f)
        {
            host::test::fail(__FILE__, __LINE__, "safeNormalizeKb produced non-finite output iter=%d", it);
            return;
        }
        float magSq = ux * ux + uy * uy;
        if (!(magSq > 0.98f && magSq < 1.02f))
        {
            host::test::fail(__FILE__, __LINE__, "safeNormalizeKb non-unit vector magSq=%.4f iter=%d", magSq, it);
            return;
        }

        // Every TDI mode must return finite stick outputs within reasonable bounds.
        float toward = (rng.next() & 1u) ? 1.0f : -1.0f;
        float sturn = (rng.next() & 1u) ? 1.0f : -1.0f;
        float cx = (static_cast<float>(static_cast<int>(rng.below(201u)) - 100)) * 0.01f;
        float cy = (static_cast<float>(static_cast<int>(rng.below(201u)) - 100)) * 0.01f;
        for (int k = 0; k < cpu::kTdiCount; k++)
        {
            float ox = 0.0f, oy = 0.0f;
            cpu::computeTdiStick(k, ux, uy, toward, sturn, rng.next(), cx, cy, ox, oy);
            if (!isFiniteF(ox) || !isFiniteF(oy) || ox < -1.05f || ox > 1.05f || oy < -1.05f || oy > 1.05f)
            {
                host::test::fail(__FILE__, __LINE__, "computeTdiStick OOB kind=%d (%.3f, %.3f) iter=%d", k, ox, oy, it);
                return;
            }
        }

        // Hitlag ground-slide clamp must always output finite velocity and never clamp when airborne.
        float vy = (static_cast<float>(static_cast<int>(rng.below(400u)) - 200)) * 0.1f;
        float grav = 0.1f;
        float beforeVy = vy;
        float outY = 5.0f;
        bool clamped = extra::applyHitlagGroundSlideClamp(false, 0.0f, 5.0f, grav, vy, outY);
        if (clamped || vy != beforeVy)
        {
            host::test::fail(__FILE__, __LINE__, "airborne hitlag slide clamp mutated vy iter=%d", it);
            return;
        }

        // cpuRecordSlotWeight must never OOB for any slot index in [-32..32].
        u8 baseW[6] = {10, 20, 30, 40, 50, 60};
        u8 extW[6] = {11, 21, 31, 41, 51, 61};
        int slot = static_cast<int>(rng.below(65u)) - 32;
        u8 w = cpu::cpuRecordSlotWeight(baseW, extW, slot);
        if ((slot < 0 || slot >= 12) && w != 0u)
        {
            host::test::fail(__FILE__, __LINE__, "cpuRecordSlotWeight OOB slot=%d returned %u", slot, w);
            return;
        }

        // Multi-hit shield guardReentry invariant.
        bool trig = cpu::cpuNewHitTriggered(false, true, false, 6, 6, false, false,
                                            game::kStatusGuardDamage, 10, 10, game::kStatusGuardDamage,
                                            0, 0, false, true);
        if (!trig)
        {
            host::test::fail(__FILE__, __LINE__, "guardReentry failed to trigger cpuNewHitTriggered");
            return;
        }

        // 4P selectOpponentX invariant: never picks self or teammate when an in-play enemy exists.
        cpu::OpponentCandidate cands[4];
        bool hasInPlayEnemy = false;
        for (int p = 0; p < 4; p++)
        {
            cands[p].entryId = p;
            cands[p].playerNo = p;
            cands[p].human = (rng.next() & 1u) != 0u;
            cands[p].outOfPlay = (rng.below(4u) == 0u);
            cands[p].sameTeam = (p == 0) || (rng.below(3u) == 0u);
            cands[p].x = static_cast<float>(p * 30 - 45);
            if (p != 0 && !cands[p].outOfPlay && !cands[p].sameTeam)
            {
                hasInPlayEnemy = true;
            }
        }
        float pickedX = cpu::selectOpponentX(cands, 4, 0, -1, 0.0f, 999.0f);
        if (hasInPlayEnemy)
        {
            bool matchedEnemy = false;
            for (int p = 1; p < 4; p++)
            {
                if (!cands[p].outOfPlay && !cands[p].sameTeam && pickedX == cands[p].x)
                {
                    matchedEnemy = true;
                }
            }
            if (!matchedEnemy)
            {
                host::test::fail(__FILE__, __LINE__, "selectOpponentX skipped in-play enemy iter=%d", it);
                return;
            }
        }
    }
    NOTE("%d fuzz vectors across DI, hitlag, weight, shield-reentry, and 4P target selection", iters);
}

// 6. Record Slot packed run-log oracle parity + hostile .tms header fuzzer
TEST(prop_shrink, record_slot_and_tms_format_roundtrip)
{
    PropRng rng(propBaseSeed(0x66666666u));
    const int iters = propIters(200);
    RecRunner run;

    for (int it = 0; it < iters; it++)
    {
        RecOp ops[24];
        int len = 4 + static_cast<int>(rng.below(20u));
        for (int i = 0; i < len; i++)
        {
            u32 r = rng.below(10u);
            ops[i].kind = (r < 7u) ? 0u : ((r < 9u) ? 1u : 2u);
            ops[i].t = static_cast<u16>(rng.below(256u));
            ops[i].buttons = static_cast<u16>(rng.next() & 0xFFFFu);
            ops[i].sx = static_cast<s8>(static_cast<int>(rng.below(255u)) - 127);
            ops[i].sy = static_cast<s8>(static_cast<int>(rng.below(255u)) - 127);
            ops[i].lt = rng.byte();
            ops[i].rt = rng.byte();
        }
        if (!run(ops, len))
        {
            int shrunk = shrinkOps(ops, len, run);
            host::test::fail(__FILE__, __LINE__,
                             "record_slot oracle mismatch on iter %d (shrunk %d -> %d ops)",
                             it, len, shrunk);
            return;
        }
    }

    // Hostile .tms header wire & filename fuzzer.
    for (int it = 0; it < iters; it++)
    {
        u8 wire[savestate::kTmsHeaderBytes];
        for (u32 b = 0u; b < sizeof(wire); b++)
        {
            wire[b] = rng.byte();
        }
        if ((it & 1) != 0)
        {
            wire[0] = 'T'; wire[1] = 'M'; wire[2] = 'S'; wire[3] = 'V';
            wire[4] = 0; wire[5] = 1; wire[6] = 0; wire[7] = 128;
        }
        savestate::TmsHeader hdr;
        u32 len = rng.below(savestate::kTmsHeaderBytes + 1u);
        (void)savestate::tmsUnpackAndValidateHeader(wire, len, hdr);

        // Path-traversal filenames must always be rejected.
        CHECK(!savestate::tmsValidFileName("../evil.tms"));
        CHECK(!savestate::tmsValidFileName("sub/file.tms"));
        CHECK(!savestate::tmsValidFileName("bad\\file.tms"));
        CHECK(!savestate::tmsValidFileName(""));
    }
    NOTE("%d record-slot oracle sequences + hostile .tms headers", iters);
}
