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
#include "extra/break_targets_core.h"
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
#include "main/ui/lab_menu.h"
#include "main/ui/menu.h"
#include "main/ui/suggested_osds.h"
#include "shared/per_char_bests.h"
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
        kIsoUpdateAllow = 2,
        kIsoEditTier1 = 3,
        kIsoEditTier2 = 4,
        kIsoEditTier3 = 5,
        kIsoEditStageSpeed = 6,
        kIsoSaveAndCheck = 7,
        kIsoOpCount
    };

    struct IsoCoverage {
        int hitFirstResetL2;
        int hitReEnterActive;
        int hitUpdateAllow;
        int hitProjectActive;
        int hitExitActive;
    };

    struct IsoRunner {
        IsoCoverage* cov;
        explicit IsoRunner(IsoCoverage* c) : cov(c) {}

        bool operator()(const IsoOp* ops, int len) const
        {
            extra::CuratedIsolationState iso;
            extra::curatedIsolationReset(iso);

            main::Settings live;
            bootCleanSettings(live);
            // Seed distinctive Home Lab baseline across all 3 layers.
            live.osd.menuAccent = main::kMenuAccentCrimson;
            live.osd.preset = 2;
            live.comboTrainer.meterNumbers = main::kStudyFrameAdv;
            live.controls.menuStyle = main::kMenuStyleRail;
            live.controls.skipReadyGo = 1;
            live.controls.replayTakeover = 1;
            live.controls.dpadUp = 2;
            live.inputViewerOpts.labels = 1;
            live.display.hitboxColorMode = 1;
            live.display.hitboxes = display::kWhoBoth;
            live.display.inputViewer = display::kWhoBoth;
            live.display.diVectorMode = 2;
            live.general.frameMeter = main::kFrameMeterOn;
            live.general.gameSpeed = 2;
            live.general.playerPercent = 66;
            live.general.moveStaling = 0;
            live.general.offlineVersus = 1;
            live.stageOptions.hazards = 2;
            live.characterRng.peachTurnip = main::kTurnipStitchFace;
            live.fighterMechanics.peachFloat = 1;
            live.comboTrainer.enabled = 1;
            live.recording.hmnMode = 2;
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
                    if (!wasActive && (flags & extra::kCuratedResetLayer2) != 0u)
                    {
                        if (cov != NULL) cov->hitFirstResetL2++;
                        if (live.display.diVectorMode != 0
                            || (live.display.inputViewer & display::kWhoCpu) != 0)
                        {
                            return false;
                        }
                    }
                    if (wasActive && cov != NULL)
                    {
                        cov->hitReEnterActive++;
                    }
                    if (live.general.playerPercent != 0 || live.general.moveStaling != 1)
                    {
                        return false;
                    }
                    if ((flags & extra::kCuratedAllowCpuOptions) == 0u && live.cpuTables.hits[0].action[0] != 0)
                    {
                        return false;
                    }
                    if ((flags & extra::kCuratedAllowComboTrainer) == 0u && live.comboTrainer.enabled != 0)
                    {
                        return false;
                    }
                    if ((flags & extra::kCuratedAllowRecording) == 0u && live.recording.hmnMode != 0)
                    {
                        return false;
                    }
                    break;
                }
                case kIsoUpdateAllow:
                {
                    u32 flags = static_cast<u32>(op.a) & ~static_cast<u32>(extra::kCuratedResetLayer2);
                    u8 prevHitboxes = live.display.hitboxes;
                    extra::curatedIsolationUpdateAllow(iso, live, flags);
                    if (iso.active != 0u)
                    {
                        if (cov != NULL) cov->hitUpdateAllow++;
                        // Updating allowFlags must NOT wipe session Layer-2 inspection goggles.
                        if (live.display.hitboxes != prevHitboxes)
                        {
                            return false;
                        }
                        if ((flags & extra::kCuratedAllowGameSpeed) == 0u && live.general.gameSpeed != 0)
                        {
                            return false;
                        }
                        if ((flags & extra::kCuratedAllowFighterMech) == 0u && live.fighterMechanics.peachFloat != 0)
                        {
                            return false;
                        }
                    }
                    break;
                }
                case kIsoExit:
                {
                    bool wasActive = (iso.active != 0u);
                    extra::curatedIsolationExit(iso, live);
                    if (iso.active)
                    {
                        return false;
                    }
                    if (wasActive && cov != NULL)
                    {
                        cov->hitExitActive++;
                    }
                    // Full-struct bit-for-bit Home Lab parity across ALL 19 areas!
                    if (memcmp(&live, &expectedHome, sizeof(main::Settings)) != 0)
                    {
                        return false;
                    }
                    break;
                }
                case kIsoEditTier1:
                {
                    // Mutate every Tier-1 global preference (including all 7 fixed prefs & P1 inputViewer bit).
                    u8 accent = static_cast<u8>(op.a % main::kMenuAccentCount);
                    u8 style = static_cast<u8>(op.b % main::kMenuStyleCount);
                    u8 labels = static_cast<u8>(op.c & 1u);
                    u8 skipRg = static_cast<u8>((op.c >> 1) & 1u);
                    u8 repTk = static_cast<u8>((op.c >> 2) & 1u);
                    u8 offVs = static_cast<u8>((op.c >> 3) & 1u);
                    u8 hbCol = static_cast<u8>((op.c >> 4) & 3u);
                    u8 p1Iv = static_cast<u8>((op.c >> 6) & 1u) ? static_cast<u8>(display::kWhoHuman) : 0u;
                    u8 osdPre = static_cast<u8>(op.a % 5u);
                    u8 meterNum = static_cast<u8>(op.b % main::kStudyModeCount);
                    u8 dpadUp = static_cast<u8>(op.a % 5u);

                    live.osd.menuAccent = accent;
                    live.osd.preset = osdPre;
                    live.comboTrainer.meterNumbers = meterNum;
                    live.controls.menuStyle = style;
                    live.controls.skipReadyGo = skipRg;
                    live.controls.replayTakeover = repTk;
                    live.controls.dpadUp = dpadUp;
                    live.inputViewerOpts.labels = labels;
                    live.display.hitboxColorMode = hbCol;
                    live.general.offlineVersus = offVs;
                    live.display.inputViewer = static_cast<u8>((live.display.inputViewer & ~display::kWhoHuman) | p1Iv);

                    expectedHome.osd.menuAccent = accent;
                    expectedHome.osd.preset = osdPre;
                    expectedHome.comboTrainer.meterNumbers = meterNum;
                    expectedHome.controls.menuStyle = style;
                    expectedHome.controls.skipReadyGo = skipRg;
                    expectedHome.controls.replayTakeover = repTk;
                    expectedHome.controls.dpadUp = dpadUp;
                    expectedHome.inputViewerOpts.labels = labels;
                    expectedHome.display.hitboxColorMode = hbCol;
                    expectedHome.general.offlineVersus = offVs;
                    expectedHome.display.inputViewer =
                        static_cast<u8>((expectedHome.display.inputViewer & ~display::kWhoHuman) | p1Iv);
                    break;
                }
                case kIsoEditTier2:
                {
                    live.display.hitboxes = static_cast<u8>(op.a & 3u);
                    live.display.diVectorMode = static_cast<u8>(op.b % 4u);
                    live.general.frameMeter = static_cast<u8>(op.c % 3u);
                    // CPU bit of inputViewer is Layer-2 session-local; P1 bit stays Tier-1!
                    u8 cpuIv = (op.a & 4u) ? static_cast<u8>(display::kWhoCpu) : 0u;
                    live.display.inputViewer = static_cast<u8>((live.display.inputViewer & ~display::kWhoCpu) | cpuIv);
                    if (!iso.active)
                    {
                        expectedHome.display.hitboxes = live.display.hitboxes;
                        expectedHome.display.diVectorMode = live.display.diVectorMode;
                        expectedHome.general.frameMeter = live.general.frameMeter;
                        expectedHome.display.inputViewer = live.display.inputViewer;
                    }
                    break;
                }
                case kIsoEditTier3:
                {
                    live.general.playerPercent = static_cast<u8>(op.a % 150u);
                    live.characterRng.peachTurnip = static_cast<u8>(op.b % 9u);
                    live.fighterMechanics.peachFloat = static_cast<u8>(op.c & 1u);
                    live.cpu.options.tdi = static_cast<u8>(op.c % cpu::kTdiCount);
                    live.cpuTables.hits[0].action[0] = static_cast<u8>(op.a % 8u);
                    live.comboTrainer.enabled = static_cast<u8>(op.b & 1u);
                    live.recording.hmnMode = static_cast<u8>(op.b % 3u);
                    if (!iso.active)
                    {
                        expectedHome.general.playerPercent = live.general.playerPercent;
                        expectedHome.characterRng.peachTurnip = live.characterRng.peachTurnip;
                        expectedHome.fighterMechanics.peachFloat = live.fighterMechanics.peachFloat;
                        expectedHome.cpu.options.tdi = live.cpu.options.tdi;
                        expectedHome.cpuTables.hits[0].action[0] = live.cpuTables.hits[0].action[0];
                        expectedHome.comboTrainer.enabled = live.comboTrainer.enabled;
                        expectedHome.recording.hmnMode = live.recording.hmnMode;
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
                    if (iso.active != 0u && cov != NULL)
                    {
                        cov->hitProjectActive++;
                    }
                    // Full-struct projection must match expectedHome bit-for-bit!
                    if (memcmp(&projected, &expectedHome, sizeof(main::Settings)) != 0)
                    {
                        return false;
                    }
                    break;
                }
                default:
                    break;
                }
            }
            extra::curatedIsolationExit(iso, live);
            return !iso.active && memcmp(&live, &expectedHome, sizeof(main::Settings)) == 0;
        }
    };

    // ---- 3. Dual-slot settings torn-write power-loss FSM -------------------

    struct SdOp {
        u8 kind;
        u8 slot; // 0=A, 1=B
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

    enum SlotState {
        kSlotEmpty = 0,
        kSlotValid = 1,
        kSlotKnownCorrupt = 2,
        kSlotKnownTrunc = 3
    };

    struct SdCoverage {
        int hitBothValid;
        int hitFallbackFromCorrupt;
        int hitFallbackFromTrunc;
        int hitBothDamaged;
    };

    static const char kPropFileA[] = "settings-a.bin";
    static const char kPropFileB[] = "settings-b.bin";

    struct SdRunner {
        SdCoverage* cov;
        explicit SdRunner(SdCoverage* c) : cov(c) {}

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

            struct SlotSnap {
                SlotState state;
                u32 seq;
                u8 ledgeMax;
                u8 accent;
            };
            SlotSnap snap[2];
            memset(snap, 0, sizeof(snap));

            for (int i = 0; i < len; i++)
            {
                const SdOp& op = ops[i];
                const char* fname = (op.slot & 1u) == 0u ? kPropFileA : kPropFileB;
                switch (op.kind)
                {
                case kSdWriteClean:
                {
                    int writesBefore = host::card::writes();
                    u32 prevSz[2] = {0u, 0u};
                    u8 prevBuf[2][storage::kSettingsFileCap];
                    for (int s = 0; s < 2; s++)
                    {
                        const char* fn = s == 0 ? kPropFileA : kPropFileB;
                        if (host::card::has(fn))
                        {
                            prevSz[s] = host::card::size(fn);
                            if (prevSz[s] <= sizeof(prevBuf[s]))
                            {
                                memcpy(prevBuf[s], host::card::data(fn), prevSz[s]);
                            }
                        }
                    }
                    u8 lmax = static_cast<u8>(30u + (op.val % 35u));
                    u8 acc = static_cast<u8>(op.param % main::kMenuAccentCount);
                    main::settings().general.playerPercent = 77; // session-only: must reset to 0 on reboot
                    main::settings().general.ledgeMaxFrames = lmax;
                    main::settings().osd.menuAccent = acc;
                    storage::settingsMenuClosed();
                    pump(6);
                    if (host::card::writes() > writesBefore)
                    {
                        for (int s = 0; s < 2; s++)
                        {
                            const char* fn = s == 0 ? kPropFileA : kPropFileB;
                            if (host::card::has(fn) && host::card::size(fn) >= sizeof(storage::FileHeader))
                            {
                                u32 nowSz = host::card::size(fn);
                                bool changed = (nowSz != prevSz[s])
                                               || (nowSz <= sizeof(prevBuf[s])
                                                   && memcmp(prevBuf[s], host::card::data(fn), nowSz) != 0);
                                const storage::FileHeader* h =
                                    reinterpret_cast<const storage::FileHeader*>(host::card::data(fn));
                                if (changed && h->magic == storage::kSettingsMagic && h->sequence != 0u)
                                {
                                    snap[s].state = kSlotValid;
                                    snap[s].seq = h->sequence;
                                    snap[s].ledgeMax = lmax;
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
                    // Only corrupt currently-valid slots so two identical XORs can never self-cancel.
                    if (snap[s].state == kSlotValid && host::card::has(fname)
                        && host::card::size(fname) >= sizeof(storage::FileHeader))
                    {
                        u32 sz = host::card::size(fname);
                        const storage::FileHeader* h =
                            reinterpret_cast<const storage::FileHeader*>(host::card::data(fname));
                        u32 bodyLen = (h->size > 16u && h->size <= sz) ? h->size : sz;
                        // Flip a byte inside [12, bodyLen) (checksum + checksummed payload) or magic [0..3],
                        // guaranteed to invalidate CRC/magic without accidentally forging format > 1 (kNewer).
                        u32 span = bodyLen - 12u;
                        u32 idx = ((op.param & 7u) == 0u) ? (op.param & 3u) : (12u + (op.param % span));
                        u8* d = host::card::data(fname);
                        u8 mask = static_cast<u8>((op.val == 0u) ? 0x5Au : op.val);
                        d[idx] ^= mask;
                        snap[s].state = kSlotKnownCorrupt;
                    }
                    break;
                }
                case kSdTruncate:
                {
                    int s = op.slot & 1;
                    if (host::card::has(fname))
                    {
                        u32 sz = host::card::size(fname);
                        u32 lim = sz;
                        if (sz >= sizeof(storage::FileHeader))
                        {
                            const storage::FileHeader* h =
                                reinterpret_cast<const storage::FileHeader*>(host::card::data(fname));
                            if (h->size > 0u && h->size < lim)
                            {
                                lim = h->size;
                            }
                        }
                        u32 newSz = lim > 0u ? (op.param % lim) : 0u;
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
                        snap[s].state = kSlotKnownTrunc;
                    }
                    break;
                }
                case kSdRemove:
                {
                    int s = op.slot & 1;
                    host::card::remove(fname);
                    snap[s].state = kSlotEmpty;
                    break;
                }
                case kSdReboot:
                {
                    reboot();
                    // Session-only fields must always be zeroed and enums in bounds after reboot.
                    if (main::settings().general.playerPercent != 0
                        || main::settings().osd.menuAccent >= main::kMenuAccentCount)
                    {
                        return false;
                    }
                    bool v0 = (snap[0].state == kSlotValid);
                    bool v1 = (snap[1].state == kSlotValid);
                    if (v0 && v1)
                    {
                        if (cov != NULL) cov->hitBothValid++;
                        const SlotSnap& win =
                            storage::sequenceNewer(snap[0].seq, snap[1].seq) ? snap[0] : snap[1];
                        if (main::settings().general.ledgeMaxFrames != win.ledgeMax
                            || main::settings().osd.menuAccent != win.accent)
                        {
                            return false;
                        }
                    }
                    else if (v0 || v1)
                    {
                        const SlotSnap& good = v0 ? snap[0] : snap[1];
                        const SlotSnap& other = v0 ? snap[1] : snap[0];
                        if (other.state == kSlotKnownCorrupt && cov != NULL) cov->hitFallbackFromCorrupt++;
                        if (other.state == kSlotKnownTrunc && cov != NULL) cov->hitFallbackFromTrunc++;
                        if (main::settings().general.ledgeMaxFrames != good.ledgeMax
                            || main::settings().osd.menuAccent != good.accent)
                        {
                            return false;
                        }
                    }
                    else if ((snap[0].state == kSlotKnownCorrupt || snap[0].state == kSlotKnownTrunc)
                             && (snap[1].state == kSlotKnownCorrupt || snap[1].state == kSlotKnownTrunc))
                    {
                        if (cov != NULL) cov->hitBothDamaged++;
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

    // ---- 4. Valid-by-default synthetic REL builder -------------------------

    struct RelSpec {
        u32 moduleId;
        u32 size;
        u32 fixSize;
        u32 bssSize;
        u32 align;
        u32 bssAlign;
        u8 prologSec;
        u8 epilogSec;
    };

    // Builds a valid version-3 REL inside `buf[0..size)` with 4 sections (null,
    // .text, .data, .bss) and 2 imports (1 kept < fixSize, 1 dropped >= fixSize).
    void buildValidRel(u8* buf, const RelSpec& sp)
    {
        memset(buf, 0, sp.size);
        OSModuleHeader* h = reinterpret_cast<OSModuleHeader*>(buf);
        const u32 secOff = sizeof(OSModuleHeader); // 0x4C (4-aligned)
        const u32 numSec = 4u;
        const u32 textOff = 0x80u;
        const u32 textSz = 0x20u;
        const u32 dataOff = 0xA0u;
        const u32 dataSz = 0x10u;
        const u32 impOff = 0xB0u;
        const u32 impSz = 2u * static_cast<u32>(sizeof(OSImportInfo)); // 16 B -> [0xB0..0xC0)
        const u32 keptRelOff = 0xC0u;
        const u32 dropRelOff = sp.fixSize;

        h->info.id = sp.moduleId;
        h->info.numSections = numSec;
        h->info.sectionInfoOffset = secOff;
        h->info.version = 3u;
        h->bssSize = sp.bssSize;
        h->relOffset = keptRelOff;
        h->impOffset = impOff;
        h->impSize = impSz;
        h->prologSection = sp.prologSec;
        h->epilogSection = sp.epilogSec;
        h->align = sp.align;
        h->bssAlign = sp.bssAlign;
        h->fixSize = sp.fixSize;

        OSSectionInfo* secs = reinterpret_cast<OSSectionInfo*>(buf + secOff);
        secs[0].offset = 0u;
        secs[0].size = 0u;
        secs[1].offset = textOff | OS_SECTIONINFO_EXEC;
        secs[1].size = textSz;
        secs[2].offset = dataOff;
        secs[2].size = dataSz;
        secs[3].offset = 0u;
        secs[3].size = sp.bssSize;

        OSImportInfo* imps = reinterpret_cast<OSImportInfo*>(buf + impOff);
        imps[0].id = 21582u; // kept external module import (< fixSize)
        imps[0].offset = keptRelOff;
        imps[1].id = 0u;     // dropped DOL import (>= fixSize)
        imps[1].offset = dropRelOff;
    }

    // ---- 6. Record Slot stateful sequence fuzzer ---------------------------

    struct RecOp {
        u8 kind; // 0=write, 1=dropFront, 2=edit, 3=corruptEndAndRead
        u16 t;
        u16 buttons;
        s8 sx;
        s8 sy;
        u8 lt;
        u8 rt;
    };

    struct RecCoverage {
        int hitWrite;
        int hitDrop;
        int hitEdit;
        int hitCorruptEnd;
    };

    static record::Slot s_fuzzSlot;
    static record::Input s_oracle[record::kMaxFrames];

    struct RecRunner {
        RecCoverage* cov;
        explicit RecRunner(RecCoverage* c) : cov(c) {}

        static record::Input makeInput(const RecOp& op)
        {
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
            return in;
        }

        bool operator()(const RecOp* ops, int len) const
        {
            memset(&s_fuzzSlot, 0, sizeof(s_fuzzSlot));
            s_fuzzSlot.start = record::kNoFrame;
            memset(s_oracle, 0, sizeof(s_oracle));
            int oracleStart = record::kNoFrame;
            int oracleEnd = 0;

            for (int i = 0; i < len; i++)
            {
                const RecOp& op = ops[i];
                if (op.kind == 0u)
                {
                    if (cov != NULL) cov->hitWrite++;
                    int t = static_cast<int>(op.t % 256u);
                    record::Input in = makeInput(op);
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
                        }
                    }
                    s_oracle[t] = in;
                    oracleEnd = t + 1;
                    if (s_fuzzSlot.end != oracleEnd || s_fuzzSlot.start != oracleStart)
                    {
                        return false;
                    }
                }
                else if (op.kind == 1u)
                {
                    if (cov != NULL) cov->hitDrop++;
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
                else if (op.kind == 2u)
                {
                    if (oracleStart != record::kNoFrame && oracleEnd > oracleStart)
                    {
                        if (cov != NULL) cov->hitEdit++;
                        int t = oracleStart + static_cast<int>(op.t % static_cast<u16>(oracleEnd - oracleStart));
                        record::Input in = makeInput(op);
                        if (!record::slotEdit(s_fuzzSlot, t, in))
                        {
                            return false;
                        }
                        s_oracle[t] = in;
                    }
                }
                else
                {
                    if (cov != NULL) cov->hitCorruptEnd++;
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
    IsoCoverage cov;
    memset(&cov, 0, sizeof(cov));
    IsoRunner run(&cov);
    for (int it = 0; it < iters; it++)
    {
        IsoOp ops[24];
        int len = 6 + static_cast<int>(rng.below(18u));
        for (int i = 0; i < len; i++)
        {
            ops[i].kind = static_cast<u8>(rng.below(kIsoOpCount));
            ops[i].a = rng.byte();
            ops[i].b = rng.byte();
            ops[i].c = rng.byte();
        }
        if (!run(ops, len))
        {
            IsoRunner silent(NULL);
            int shrunk = shrinkOps(ops, len, silent);
            host::test::fail(__FILE__, __LINE__,
                             "curated_isolation_fsm failed on iter %d (shrunk %d -> %d ops, first op kind=%u a=%u)",
                             it, len, shrunk, ops[0].kind, ops[0].a);
            return;
        }
    }
    CHECK(cov.hitFirstResetL2 > 0);
    CHECK(cov.hitReEnterActive > 0);
    CHECK(cov.hitUpdateAllow > 0);
    CHECK(cov.hitProjectActive > 0);
    CHECK(cov.hitExitActive > 0);
    NOTE("%d sequences (resetL2=%d reenter=%d updAllow=%d proj=%d exit=%d)",
         iters, cov.hitFirstResetL2, cov.hitReEnterActive, cov.hitUpdateAllow, cov.hitProjectActive, cov.hitExitActive);
}

// 2. Settings + ShareCode wire/clamp idempotence, RLE/raw parity, and valid-CRC hostile rejection
TEST(prop_shrink, settings_share_code_roundtrip_and_idempotence)
{
    PropRng rng(propBaseSeed(0x22222222u));
    const int iters = propIters(200);
    const u32 allAreasMask = storage::kAllAreas;
    int rleHits = 0;
    int rawHits = 0;
    int skippedAreaHits = 0;
    int badRleHits = 0;
    int badPayloadHits = 0;

    for (int it = 0; it < iters; it++)
    {
        main::Settings raw;
        bootCleanSettings(raw);
        u8* bytes = reinterpret_cast<u8*>(&raw);
        // Alternate dense random profiles (raw wire) and sparse mostly-zero profiles (zero-run RLE wire).
        bool sparse = ((it & 1) != 0);
        for (u32 b = 8u; b < sizeof(main::Settings); b++)
        {
            bytes[b] = sparse ? ((rng.below(12u) == 0u) ? rng.byte() : 0u) : rng.byte();
        }
        storage::shareClampMenuSettings(raw);
        main::sanitizeSettings(raw);
        main::Settings twice = raw;
        storage::shareClampMenuSettings(twice);
        main::sanitizeSettings(twice);
        if (memcmp(&raw, &twice, sizeof(main::Settings)) != 0)
        {
            host::test::fail(__FILE__, __LINE__, "shareClampMenuSettings+sanitize not idempotent on iter %d", it);
            return;
        }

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
        if (enc.compressed) rleHits++; else rawHits++;

        // Fuzz selective allowedMask subset (including partial exclusions).
        u32 allowed = (rng.next() & allAreasMask);
        if ((mask & allowed) == 0u)
        {
            allowed = mask;
        }
        main::Settings dst;
        bootCleanSettings(dst);
        dst.general.playerPercent = 111;
        dst.osd.menuAccent = main::kMenuAccentCrimson;
        main::Settings dstOrig = dst;

        storage::ShareCodeStats dec;
        rc = storage::applyShareCode(code, dst, allowed, s_propShareScratch, &dec);
        u32 wantApplied = mask & allowed;
        u32 wantSkipped = mask & ~allowed;
        if (rc != storage::kShareOk || dec.appliedMask != wantApplied || dec.skippedMask != wantSkipped)
        {
            host::test::fail(__FILE__, __LINE__,
                             "applyShareCode mismatch rc=%d applied=0x%x (want 0x%x) skipped=0x%x (want 0x%x) iter=%d",
                             rc, dec.appliedMask, wantApplied, dec.skippedMask, wantSkipped, it);
            return;
        }
        if (wantSkipped != 0u)
        {
            skippedAreaHits++;
        }

        // Verify BOTH: applied areas match raw over all `used` bytes AND excluded areas stay untouched!
        for (int a = 1; a <= storage::kAreaLast; a++)
        {
            u16 off = 0u, sz = 0u, used = 0u;
            u8 gen = 0u;
            if (!storage::areaBounds(a, off, sz) || !storage::areaMeta(a, gen, used))
            {
                continue;
            }
            const u8* dNow = reinterpret_cast<const u8*>(&dst) + off;
            const u8* dOld = reinterpret_cast<const u8*>(&dstOrig) + off;
            const u8* rNow = reinterpret_cast<const u8*>(&raw) + off;
            if ((wantApplied & storage::areaBit(a)) != 0u)
            {
                if (a == storage::kAreaOsd)
                {
                    // osd.preset (>= Custom1) is a derived cache over Area 6 (osd), Area 7
                    // (cpu.options.techTrackerOsd), and Area 17 (osdPresets). Every other byte
                    // of Area 6 must roundtrip bit-for-bit, and osd.preset must match either
                    // raw.osd.preset (when all 3 areas applied or preset < Custom1) or the
                    // exact sanitized preset for the combined dst state on partial applies.
                    const u32 kOsdDepMask = storage::areaBit(storage::kAreaOsd)
                                            | storage::areaBit(storage::kAreaCpu)
                                            | storage::areaBit(storage::kAreaOsdPresets);
                    const u16 presetOff = static_cast<u16>(offsetof(main::OsdSettings, preset));
                    for (u16 bi = 0u; bi < used; bi++)
                    {
                        if (bi == presetOff)
                        {
                            u8 wantPreset = raw.osd.preset;
                            if ((wantApplied & kOsdDepMask) != kOsdDepMask
                                && raw.osd.preset >= main::kOsdPresetCustom1)
                            {
                                bool validSlot = false;
                                u32 slotMask = ui::osdPresetMask(raw.osd.preset, dst.osdPresets, &validSlot);
                                u32 curMask = ui::homeLabOsdMask(dst);
                                if (!validSlot || slotMask != curMask)
                                {
                                    wantPreset = ui::matchOsdPresetForMask(curMask, dst.osdPresets);
                                }
                            }
                            if (dNow[bi] != wantPreset)
                            {
                                host::test::fail(__FILE__, __LINE__,
                                                 "applied area 6 osd.preset mismatch got=%u want=%u on iter %d",
                                                 static_cast<unsigned>(dNow[bi]),
                                                 static_cast<unsigned>(wantPreset), it);
                                return;
                            }
                        }
                        else if (dNow[bi] != rNow[bi])
                        {
                            host::test::fail(__FILE__, __LINE__,
                                             "applied area 6 byte %u did not roundtrip (got=%u want=%u) on iter %d",
                                             static_cast<unsigned>(bi), static_cast<unsigned>(dNow[bi]),
                                             static_cast<unsigned>(rNow[bi]), it);
                            return;
                        }
                    }
                }
                else if (memcmp(dNow, rNow, used) != 0)
                {
                    host::test::fail(__FILE__, __LINE__, "applied area %d did not roundtrip bit-for-bit on iter %d",
                                     a, it);
                    return;
                }
            }
            else if (memcmp(dNow, dOld, sz) != 0)
            {
                host::test::fail(__FILE__, __LINE__, "excluded area %d mutated on iter %d", a, it);
                return;
            }
        }

        // Mutate a random non-hyphen char in the code: must be rejected without touching dst.
        size_t clen = strlen(code);
        if (clen > 6u)
        {
            size_t pos = rng.below(static_cast<u32>(clen));
            if (code[pos] == '-') pos = (pos + 1u) % clen;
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

        // Craft valid-CRC hostile wire payloads to exercise RLE decoder & area-frame parser errors!
        u8 wire[32];
        u32 payLen = 0u;
        wire[0] = storage::kShareMagic;
        u32 hostileMode = static_cast<u32>(it) % 4u;
        if (hostileMode == 0u)
        {
            // RLE flag set with zero-length run {0x00, 0x00} -> kShareErrBadRle.
            wire[1] = static_cast<u8>(storage::kShareVersion | storage::kShareFlagRle);
            storage::shareWriteBe32(wire + 2u, storage::areaBit(storage::kAreaGeneral));
            wire[6] = 0x00u;
            wire[7] = 0x00u;
            payLen = 2u;
        }
        else if (hostileMode == 1u)
        {
            // RLE flag set with dangling 0x00 at EOF -> kShareErrBadRle.
            wire[1] = static_cast<u8>(storage::kShareVersion | storage::kShareFlagRle);
            storage::shareWriteBe32(wire + 2u, storage::areaBit(storage::kAreaGeneral));
            wire[6] = 0x01u;
            wire[7] = 0x00u;
            payLen = 2u;
        }
        else if (hostileMode == 2u)
        {
            // Raw area frame whose declared length exceeds remaining bytes -> kShareErrBadPayload.
            wire[1] = static_cast<u8>(storage::kShareVersion);
            storage::shareWriteBe32(wire + 2u, storage::areaBit(storage::kAreaGeneral));
            wire[6] = static_cast<u8>(storage::kAreaGeneral);
            wire[7] = 1u;
            wire[8] = 40u; // claims 40 bytes, only 2 follow
            wire[9] = 0u;
            wire[10] = 0u;
            payLen = 5u;
        }
        else
        {
            // Truncated 2-byte area header -> kShareErrBadPayload.
            wire[1] = static_cast<u8>(storage::kShareVersion);
            storage::shareWriteBe32(wire + 2u, storage::areaBit(storage::kAreaGeneral));
            wire[6] = static_cast<u8>(storage::kAreaGeneral);
            wire[7] = 1u;
            payLen = 2u;
        }
        u32 wireLen = storage::kShareHeaderBytes + payLen + storage::kShareTrailerBytes;
        u16 crc = storage::shareCrc16(wire, wireLen - storage::kShareTrailerBytes);
        storage::shareWriteBe16(wire + wireLen - storage::kShareTrailerBytes, crc);
        char badCode[128];
        CHECK(storage::shareBase32Encode(wire, wireLen, badCode, sizeof(badCode), true) > 0u);
        main::Settings beforeHostile = dst;
        int hrc = storage::applyShareCode(badCode, dst, storage::kShareMaskAll, s_propShareScratch, &dec);
        CHECK(memcmp(&beforeHostile, &dst, sizeof(main::Settings)) == 0);
        if (hostileMode < 2u)
        {
            CHECK_EQ(static_cast<int>(storage::kShareErrBadRle), hrc);
            badRleHits++;
        }
        else
        {
            CHECK_EQ(static_cast<int>(storage::kShareErrBadPayload), hrc);
            badPayloadHits++;
        }
    }
    CHECK(rleHits > 0);
    CHECK(rawHits > 0);
    CHECK(skippedAreaHits > 0);
    CHECK(badRleHits > 0);
    CHECK(badPayloadHits > 0);
    NOTE("%d roundtrips (rle=%d raw=%d skipped=%d badRle=%d badPay=%d)",
         iters, rleHits, rawHits, skippedAreaHits, badRleHits, badPayloadHits);
}

// 3. Dual-slot SD settings torn-write power-loss recovery
TEST(prop_shrink, dual_slot_torn_write_power_loss)
{
    PropRng rng(propBaseSeed(0x33333333u));
    const int iters = propIters(150);
    SdCoverage cov;
    memset(&cov, 0, sizeof(cov));
    SdRunner run(&cov);
    for (int it = 0; it < iters; it++)
    {
        SdOp ops[16];
        int len = 6 + static_cast<int>(rng.below(10u));
        for (int i = 0; i < len; i++)
        {
            ops[i].kind = static_cast<u8>(rng.below(kSdOpCount));
            ops[i].slot = static_cast<u8>(rng.below(2u));
            ops[i].param = static_cast<u16>(rng.next() & 0xFFFFu);
            ops[i].val = rng.byte();
        }
        // Bias first two ops toward clean writes so both slots populate frequently.
        if ((it % 3) != 0)
        {
            ops[0].kind = kSdWriteClean;
            ops[1].kind = kSdWriteClean;
        }
        ops[len - 1].kind = kSdReboot;
        if (!run(ops, len))
        {
            SdRunner silent(NULL);
            int shrunk = shrinkOps(ops, len, silent);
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
    CHECK(cov.hitBothValid > 0);
    CHECK(cov.hitFallbackFromCorrupt > 0);
    CHECK(cov.hitFallbackFromTrunc > 0);
    CHECK(cov.hitBothDamaged > 0);
    NOTE("%d torn-write sequences (bothValid=%d fbCorrupt=%d fbTrunc=%d bothDmg=%d)",
         iters, cov.hitBothValid, cov.hitFallbackFromCorrupt, cov.hitFallbackFromTrunc, cov.hitBothDamaged);
}

// 4. Packed TMPK v2 / REL header hostile & valid-by-default fuzzer
TEST(prop_shrink, packed_rel_and_split_stream_fuzzer)
{
    PropRng rng(propBaseSeed(0x44444444u));
    const int iters = propIters(400);
    u8 buf[1024];

    int inspectAccepted = 0;
    int inspectBadCsum = 0;
    int hdrAccepted = 0;
    int hdrBadFix = 0;
    int hdrBadSec = 0;
    int hdrBadTables = 0;
    int hdrBadAlign = 0;
    int hdrBadBss = 0;
    int hdrBadProlog = 0;

    for (int it = 0; it < iters; it++)
    {
        u32 mode = static_cast<u32>(it) % 10u;
        if (mode < 8u)
        {
            // Valid-by-default TMPK v2 container holding 1 valid REL + targeted 0/1 mutation.
            const u32 modSz = 0x100u;
            const u32 fileSz = modSz + packed::kEntrySize + packed::kTrailerSize; // 0x140 (32-aligned)
            memset(buf, 0, fileSz);
            RelSpec sp = {21584u, modSz, 0xD0u, 0x400u, 32u, 32u, 1u, 1u};
            buildValidRel(buf, sp);
            OSModuleHeader* h = reinterpret_cast<OSModuleHeader*>(buf);

            if (mode == 1u)
            {
                h->fixSize = rng.below(static_cast<u32>(sizeof(OSModuleHeader))); // bad fixSize (< 0x4C)
            }
            else if (mode == 2u)
            {
                h->info.numSections = (rng.next() & 1u) ? 0u : 65u; // bad section table
            }
            else if (mode == 3u)
            {
                // Kept import offset past fixSize -> bad tables
                OSImportInfo* imps = reinterpret_cast<OSImportInfo*>(buf + h->impOffset);
                imps[0].offset = h->fixSize + 4u;
            }
            else if (mode == 4u)
            {
                h->align = (rng.next() & 1u) ? 64u : 6u; // alignment above 32 / non-pow2
            }
            else if (mode == 5u)
            {
                h->bssSize = 0x100001u + rng.below(0x10000u); // bss too big
            }
            else if (mode == 6u)
            {
                if (rng.next() & 1u) h->prologSection = 0u; else h->epilogSection = 4u; // no prolog/epilog
            }

            // Test checkHeader directly.
            const char* herr = packed::checkHeader(h, modSz, 21584u);
            if (herr == NULL)
            {
                hdrAccepted++;
                CHECK(h->fixSize >= sizeof(OSModuleHeader));
                CHECK(h->fixSize <= modSz);
                CHECK(h->info.numSections > 0u && h->info.numSections <= 64u);
                CHECK(h->align <= 32u && h->bssAlign <= 32u);
                CHECK(h->bssSize <= 0x100000u);
                CHECK(h->prologSection > 0u && h->prologSection < h->info.numSections);
                CHECK(h->epilogSection > 0u && h->epilogSection < h->info.numSections);
            }
            else if (strcmp(herr, "bad fixSize") == 0) hdrBadFix++;
            else if (strcmp(herr, "bad section table") == 0) hdrBadSec++;
            else if (strcmp(herr, "bad tables") == 0) hdrBadTables++;
            else if (strcmp(herr, "alignment above 32") == 0) hdrBadAlign++;
            else if (strcmp(herr, "bss too big") == 0) hdrBadBss++;
            else if (strcmp(herr, "no prolog or epilog") == 0) hdrBadProlog++;

            // Wrap in TMPK v2 entry + trailer and test packed::inspect().
            packed::Entry* ent = reinterpret_cast<packed::Entry*>(buf + modSz);
            ent->id = 21584u;
            ent->kind = iface::kKindExtra;
            ent->offset = 0u;
            ent->size = modSz;
            u32 csum = packed::checksum(buf, modSz);
            ent->checksum = (mode == 7u) ? (csum ^ 1u) : csum;

            packed::Trailer* tr = reinterpret_cast<packed::Trailer*>(buf + modSz + packed::kEntrySize);
            tr->magic = packed::kTrailerMagic;
            tr->format = packed::kFormatVersion;
            tr->count = 1u;
            tr->tableOffset = modSz;

            packed::Image imgs[packed::kMaxModules];
            u32 cnt = 0xDEADBEEFu;
            const char* ierr = packed::inspect(buf, fileSz, imgs, cnt);
            CHECK(ierr == NULL);
            CHECK_EQ(1u, cnt);
            if (mode == 0u)
            {
                CHECK(imgs[0].rejected == NULL);
                CHECK_EQ(sp.fixSize, imgs[0].fixSize);
                CHECK_EQ(sp.bssSize, imgs[0].bssSize);
                inspectAccepted++;
            }
            else if (mode == 7u)
            {
                CHECK(imgs[0].rejected != NULL && strcmp(imgs[0].rejected, "checksum mismatch") == 0);
                inspectBadCsum++;
            }
            else
            {
                CHECK(imgs[0].rejected != NULL);
            }
        }
        else
        {
            // Pure unstructured adversarial random bytes.
            u32 sz = rng.below(sizeof(buf));
            for (u32 i = 0u; i < sz; i++)
            {
                buf[i] = rng.byte();
            }
            packed::Image imgs[packed::kMaxModules];
            u32 cnt = 0xDEADBEEFu;
            (void)packed::inspect(buf, sz, imgs, cnt);
            CHECK(cnt <= packed::kMaxModules);
            if (sz >= sizeof(OSModuleHeader))
            {
                const OSModuleHeader* h = reinterpret_cast<const OSModuleHeader*>(buf);
                const char* herr = packed::checkHeader(h, sz, 21582u);
                if (herr == NULL)
                {
                    CHECK(h->fixSize >= sizeof(OSModuleHeader) && h->fixSize <= sz);
                }
            }
        }
    }
    CHECK(inspectAccepted > 0);
    CHECK(inspectBadCsum > 0);
    CHECK(hdrAccepted > 0);
    CHECK(hdrBadFix > 0);
    CHECK(hdrBadSec > 0);
    CHECK(hdrBadTables > 0);
    CHECK(hdrBadAlign > 0);
    CHECK(hdrBadBss > 0);
    CHECK(hdrBadProlog > 0);

    // Chained FNV-1a parity across random split points.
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
    NOTE("%d REL/TMPK inputs (acc=%d csum=%d fix=%d sec=%d tbl=%d align=%d bss=%d prolog=%d)",
         iters, inspectAccepted, inspectBadCsum, hdrBadFix, hdrBadSec, hdrBadTables, hdrBadAlign, hdrBadBss,
         hdrBadProlog);
}

// 5. Brain pure predicates, NaN/subnormal DI math, 4P team & hit attribution invariants
TEST(prop_shrink, brain_pure_predicates_and_di_math)
{
    PropRng rng(propBaseSeed(0x55555555u));
    const int iters = propIters(500);
    union { u32 u; float f; } uf;

    int hitFloorClamp = 0;
    int hitAttrDamageInfo = 0;
    int hitAttrInflict = 0;
    int hitAttrShieldProj = 0;
    int hitRecentAttackerPick = 0;
    int hitNewHitTrue = 0;
    int hitNewHitFalse = 0;

    for (int it = 0; it < iters; it++)
    {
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
        // For well-conditioned finite non-zero (kx, ky), direction must align with (kx, ky).
        if (isFiniteF(kx) && isFiniteF(ky) && fabsf(kx) < 1e4f && fabsf(ky) < 1e4f
            && (kx * kx + ky * ky) > 0.01f)
        {
            if (kx * ux + ky * uy <= 0.0f)
            {
                host::test::fail(__FILE__, __LINE__, "safeNormalizeKb inverted vector direction iter=%d", it);
                return;
            }
        }

        // Every TDI mode must return finite stick outputs within bounds.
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

        // Hitlag ground-slide clamp: test BOTH airborne (never clamps) AND grounded (clamps downward vy cleanly).
        bool onFloor = ((it & 1) != 0);
        float vy = (static_cast<float>(static_cast<int>(rng.below(400u)) - 200)) * 0.1f;
        float grav = 0.1f;
        float beforeVy = vy;
        float floorY = 0.0f;
        float outY = onFloor ? 0.05f : 5.0f;
        bool clamped = extra::applyHitlagGroundSlideClamp(onFloor, floorY, outY, grav, vy, outY);
        if (!isFiniteF(vy) || !isFiniteF(outY))
        {
            host::test::fail(__FILE__, __LINE__, "applyHitlagGroundSlideClamp produced non-finite output iter=%d", it);
            return;
        }
        if (!onFloor && (clamped || vy != beforeVy))
        {
            host::test::fail(__FILE__, __LINE__, "airborne hitlag slide clamp mutated vy iter=%d", it);
            return;
        }
        if (onFloor && clamped)
        {
            hitFloorClamp++;
            if (vy < 0.0f || outY < floorY)
            {
                host::test::fail(__FILE__, __LINE__, "grounded hitlag slide clamp failed vy=%.3f outY=%.3f", vy, outY);
                return;
            }
        }

        // cpuRecordSlotWeight: exact values for 0..11, and strictly 0 outside.
        u8 baseW[6] = {10, 20, 30, 40, 50, 60};
        u8 extW[6] = {11, 21, 31, 41, 51, 61};
        int slot = static_cast<int>(rng.below(65u)) - 32;
        u8 w = cpu::cpuRecordSlotWeight(baseW, extW, slot);
        u8 wantW = (slot >= 0 && slot < 6) ? baseW[slot] : ((slot >= 6 && slot < 12) ? extW[slot - 6] : 0u);
        if (w != wantW)
        {
            host::test::fail(__FILE__, __LINE__, "cpuRecordSlotWeight slot=%d got=%u want=%u", slot, w, wantW);
            return;
        }

        // Fuzz all 15 inputs of cpuNewHitTriggered (including guardReentry).
        bool inHit = (rng.next() & 1u) != 0u;
        bool inSh = !inHit && ((rng.next() & 1u) != 0u);
        bool inGr = !inHit && !inSh && ((rng.next() & 1u) != 0u);
        int curStun = static_cast<int>(rng.below(20u));
        int prevStun = static_cast<int>(rng.below(20u));
        bool wasHit = (rng.next() & 1u) != 0u;
        bool wasSh = (rng.next() & 1u) != 0u;
        int curSt = (rng.below(3u) == 0u) ? static_cast<int>(game::kStatusGuardDamage) : static_cast<int>(rng.below(80u));
        int curLag = static_cast<int>(rng.below(15u));
        int prevLag = static_cast<int>(rng.below(15u));
        int prevSt = (rng.below(3u) == 0u) ? static_cast<int>(game::kStatusGuardDamage) : static_cast<int>(rng.below(80u));
        int curShield = static_cast<int>(rng.below(20u));
        int prevShield = static_cast<int>(rng.below(20u));
        bool wasGr = (rng.next() & 1u) != 0u;
        bool guardRe = (rng.next() & 1u) != 0u;
        bool trig = cpu::cpuNewHitTriggered(inHit, inSh, inGr, curStun, prevStun, wasHit, wasSh,
                                            curSt, curLag, prevLag, prevSt, curShield, prevShield, wasGr, guardRe);
        if (trig) hitNewHitTrue++; else hitNewHitFalse++;
        // Mandatory guardReentry invariant: shield damage reentry must ALWAYS trigger!
        CHECK(cpu::cpuNewHitTriggered(false, true, false, 6, 6, false, false,
                                      game::kStatusGuardDamage, 10, 10, game::kStatusGuardDamage,
                                      0, 0, false, true));

        // 4P selectOpponentX invariant: fuzz selfEntryId + recentAttackerEntryId too!
        cpu::OpponentCandidate cands[4];
        int selfId = static_cast<int>(rng.below(4u));
        bool hasInPlayEnemy = false;
        int validRecent = -1;
        for (int p = 0; p < 4; p++)
        {
            cands[p].entryId = p;
            cands[p].playerNo = p;
            cands[p].human = (rng.next() & 1u) != 0u;
            cands[p].outOfPlay = (rng.below(4u) == 0u);
            cands[p].sameTeam = (p == selfId) || (rng.below(3u) == 0u);
            cands[p].x = static_cast<float>(p * 30 - 45);
            if (p != selfId && !cands[p].outOfPlay && !cands[p].sameTeam)
            {
                hasInPlayEnemy = true;
                validRecent = p;
            }
        }
        int recentId = ((it & 1) != 0 && validRecent >= 0) ? validRecent : -1;
        float pickedX = cpu::selectOpponentX(cands, 4, selfId, recentId, 0.0f, 999.0f);
        if (recentId >= 0)
        {
            if (pickedX != cands[recentId].x)
            {
                host::test::fail(__FILE__, __LINE__, "selectOpponentX ignored valid recentAttackerEntryId=%d iter=%d",
                                 recentId, it);
                return;
            }
            hitRecentAttackerPick++;
        }
        else if (hasInPlayEnemy)
        {
            bool matchedEnemy = false;
            for (int p = 0; p < 4; p++)
            {
                if (p != selfId && !cands[p].outOfPlay && !cands[p].sameTeam && pickedX == cands[p].x)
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

        // 4P + Ice Climbers + shield-projectile hit attribution (`resolveHitAttacker`).
        game::AttrCandidate slots[6];
        memset(slots, 0, sizeof(slots));
        for (int a = 0; a < 4; a++)
        {
            slots[a].used = true;
            slots[a].partner = false;
            slots[a].attackActive = (rng.below(3u) == 0u);
            slots[a].hasPos = true;
            slots[a].entryId = a;
            slots[a].taskId = 0x100u + static_cast<u32>(a);
            slots[a].x = static_cast<float>(a * 25 - 30);
            slots[a].y = 0.0f;
        }
        // Add an Ice Climbers partner on entry 0 (same entryId as slot 0, distinct taskId).
        slots[4].used = true;
        slots[4].partner = true;
        slots[4].attackActive = (rng.below(2u) == 0u);
        slots[4].hasPos = true;
        slots[4].entryId = 0;
        slots[4].taskId = 0x104u;
        slots[4].x = slots[0].x + 3.0f;
        slots[4].y = 0.0f;

        int defIdx = static_cast<int>(rng.below(5u));
        bool shieldHit = (rng.below(3u) == 0u);
        game::AttrDamageHint hint;
        game::attrHintClear(hint);
        if ((it % 4) == 0)
        {
            // Direct taskId hit by a non-self fighter.
            int src = (defIdx == 0 || defIdx == 4) ? 2 : 0;
            hint.valid = true;
            hint.directTaskId = static_cast<int>(slots[src].taskId);
        }
        else if ((it % 4) == 1)
        {
            // Indirect entryId projectile/item hit.
            int src = (defIdx == 0 || defIdx == 4) ? 3 : 0;
            hint.valid = true;
            hint.indirectEntryId = slots[src].entryId;
        }
        u8 how = 0u;
        int atk = game::resolveHitAttacker(slots, 5, defIdx, shieldHit, hint, how);
        if (atk >= 0)
        {
            // Attacker must ALWAYS be in-bounds, used, not self, and not defender's IC partner!
            CHECK(atk < 5 && slots[atk].used);
            CHECK(atk != defIdx);
            CHECK(slots[atk].entryId != slots[defIdx].entryId);
            if (how == game::kByDamageInfo) hitAttrDamageInfo++;
            if (how == game::kByInflict) hitAttrInflict++;
            if (shieldHit && how == game::kByDamageInfo) hitAttrShieldProj++;
        }
    }
    CHECK(hitFloorClamp > 0);
    CHECK(hitAttrDamageInfo > 0);
    CHECK(hitAttrInflict > 0);
    CHECK(hitAttrShieldProj > 0);
    CHECK(hitRecentAttackerPick > 0);
    CHECK(hitNewHitTrue > 0 && hitNewHitFalse > 0);
    NOTE("%d fuzz vectors (floorClamp=%d attrDmg=%d attrInf=%d shProj=%d recent=%d)",
         iters, hitFloorClamp, hitAttrDamageInfo, hitAttrInflict, hitAttrShieldProj, hitRecentAttackerPick);
}

// 6. Record Slot packed run-log oracle parity + palette overflow + .tms roundtrip/stream CRC
TEST(prop_shrink, record_slot_and_tms_format_roundtrip)
{
    PropRng rng(propBaseSeed(0x66666666u));
    const int iters = propIters(200);
    RecCoverage cov;
    memset(&cov, 0, sizeof(cov));
    RecRunner run(&cov);

    for (int it = 0; it < iters; it++)
    {
        RecOp ops[24];
        int len = 6 + static_cast<int>(rng.below(18u));
        for (int i = 0; i < len; i++)
        {
            u32 r = rng.below(12u);
            ops[i].kind = (r < 6u) ? 0u : ((r < 8u) ? 1u : ((r < 11u) ? 2u : 3u));
            ops[i].t = static_cast<u16>(rng.below(256u));
            ops[i].buttons = static_cast<u16>(rng.next() & 0xFFFFu);
            ops[i].sx = static_cast<s8>(static_cast<int>(rng.below(255u)) - 127);
            ops[i].sy = static_cast<s8>(static_cast<int>(rng.below(255u)) - 127);
            ops[i].lt = rng.byte();
            ops[i].rt = rng.byte();
        }
        if (!run(ops, len))
        {
            RecRunner silent(NULL);
            int shrunk = shrinkOps(ops, len, silent);
            host::test::fail(__FILE__, __LINE__,
                             "record_slot oracle mismatch on iter %d (shrunk %d -> %d ops)",
                             it, len, shrunk);
            return;
        }
    }
    CHECK(cov.hitWrite > 0);
    CHECK(cov.hitDrop > 0);
    CHECK(cov.hitEdit > 0);
    CHECK(cov.hitCorruptEnd > 0);

    // Palette overflow (> 256 distinct float values) must degrade cleanly to lossy without OOB.
    memset(&s_fuzzSlot, 0, sizeof(s_fuzzSlot));
    s_fuzzSlot.start = record::kNoFrame;
    for (int k = 0; k < 270; k++)
    {
        record::Input in;
        memset(&in, 0, sizeof(in));
        in.x = -1.0f + static_cast<float>(k) * (2.0f / 269.0f);
        record::slotWrite(s_fuzzSlot, k, in);
    }
    CHECK(s_fuzzSlot.lossy > 0u);
    CHECK_EQ(static_cast<u16>(record::kPaletteSize), s_fuzzSlot.count[record::kTableX]);
    record::Input extraIn;
    memset(&extraIn, 0, sizeof(extraIn));
    extraIn.x = 0.1234567f;
    CHECK(!record::slotEdit(s_fuzzSlot, 10, extraIn));

    // Structured .tms header roundtrip, targeted error paths, compatibility matrix, and stream CRC parity.
    int tmsOk = 0;
    int tmsBadCrc = 0;
    int tmsTooBig = 0;
    int tmsCompatOk = 0;
    int tmsCompatMismatch = 0;
    int tmsStreamChecks = 0;

    for (int it = 0; it < iters; it++)
    {
        savestate::TmsHeader hdr;
        memset(&hdr, 0, sizeof(hdr));
        hdr.flags = savestate::kTmsFlagRle;
        hdr.layoutHash = rng.next();
        hdr.archivesHash = rng.next();
        hdr.sndArcsHash = rng.next();
        hdr.codesetSig = rng.next();
        for (u32 w = 0u; w < savestate::kTmsSetupWords; w++)
        {
            hdr.setup[w] = rng.next();
        }
        hdr.stageId = static_cast<u16>(1u + rng.below(50u));
        hdr.fighterCount = static_cast<u8>(2u + rng.below(3u));
        hdr.segmentCount = 1u + rng.below(4u);
        hdr.rawBytes = 1024u + (rng.below(4096u) & ~7u);
        hdr.storedBytes = 512u + (rng.below(2048u) & ~7u);
        hdr.chunkCount = 1u + rng.below(savestate::kTmsMaxChunks);
        hdr.maxChunkBytes = savestate::kTmsIoChunkBytes;
        hdr.frameNumber = rng.next();
        hdr.payloadCrc = rng.next();

        u8 wire[savestate::kTmsHeaderBytes];
        u32 mode = static_cast<u32>(it) % 6u;
        if (mode == 2u)
        {
            // Force invalid storedBytes (> cap or unaligned) before packing so header CRC stays valid -> kTmsErrTooBig.
            hdr.storedBytes = (rng.next() & 1u) ? (savestate::kTmsMaxPayloadBytes + 8u) : 13u;
        }
        CHECK(savestate::tmsPackHeader(hdr, wire));

        if (mode == 1u)
        {
            // Flip a byte inside [8..123] -> guaranteed kTmsErrBadHeaderCrc.
            u32 pos = 8u + rng.below(savestate::kTmsHeaderBytes - 12u);
            wire[pos] ^= 0x5Au;
        }

        savestate::TmsHeader unpacked;
        savestate::TmsResult rc = savestate::tmsUnpackAndValidateHeader(wire, sizeof(wire), unpacked);
        if (mode == 1u)
        {
            CHECK_EQ(static_cast<int>(savestate::kTmsErrBadHeaderCrc), static_cast<int>(rc));
            tmsBadCrc++;
        }
        else if (mode == 2u)
        {
            CHECK_EQ(static_cast<int>(savestate::kTmsErrTooBig), static_cast<int>(rc));
            tmsTooBig++;
        }
        else
        {
            CHECK_EQ(static_cast<int>(savestate::kTmsOk), static_cast<int>(rc));
            CHECK_EQ(hdr.layoutHash, unpacked.layoutHash);
            CHECK_EQ(hdr.storedBytes, unpacked.storedBytes);
            CHECK_EQ(hdr.payloadCrc, unpacked.payloadCrc);
            tmsOk++;

            savestate::TmsCompatContext ctx;
            ctx.layoutHash = hdr.layoutHash;
            ctx.archivesHash = hdr.archivesHash;
            ctx.sndArcsHash = hdr.sndArcsHash;
            ctx.codesetSig = hdr.codesetSig;
            memcpy(ctx.setup, hdr.setup, sizeof(ctx.setup));
            ctx.maxBankBytes = hdr.storedBytes + 64u;
            CHECK_EQ(static_cast<int>(savestate::kTmsOk),
                     static_cast<int>(savestate::tmsCheckCompatibility(unpacked, ctx)));
            tmsCompatOk++;

            // Mutate one compatibility field and verify exact mismatch detection.
            u32 cm = rng.below(6u);
            savestate::TmsResult wantErr = savestate::kTmsOk;
            if (cm == 0u) { ctx.codesetSig ^= 1u; wantErr = savestate::kTmsErrMismatchCodeset; }
            else if (cm == 1u) { ctx.layoutHash ^= 1u; wantErr = savestate::kTmsErrMismatchLayout; }
            else if (cm == 2u) { ctx.archivesHash ^= 1u; wantErr = savestate::kTmsErrMismatchArchives; }
            else if (cm == 3u) { ctx.sndArcsHash ^= 1u; wantErr = savestate::kTmsErrMismatchSndArcs; }
            else if (cm == 4u) { ctx.setup[rng.below(savestate::kTmsSetupWords)] ^= 1u; wantErr = savestate::kTmsErrMismatchSetup; }
            else { ctx.maxBankBytes = hdr.storedBytes - 1u; wantErr = savestate::kTmsErrTooBig; }
            CHECK_EQ(static_cast<int>(wantErr), static_cast<int>(savestate::tmsCheckCompatibility(unpacked, ctx)));
            tmsCompatMismatch++;
        }

        // Verify multi-span streaming CRC parity against single-shot tmsCrc32().
        if (mode == 0u)
        {
            u8 flat[384];
            u32 s0 = 16u + rng.below(112u);
            u32 s1 = 16u + rng.below(112u);
            u32 s2 = 16u + rng.below(112u);
            u32 total = s0 + s1 + s2;
            for (u32 b = 0u; b < total; b++) flat[b] = rng.byte();
            savestate::TmsSpan spans[3] = {
                {flat, s0},
                {flat + s0, s1},
                {flat + s0 + s1, s2}
            };
            savestate::TmsStreamPlan plan;
            CHECK(savestate::tmsStreamInit(plan, spans, 3u, total));
            u32 stepCap = 7u + rng.below(64u);
            u8* ptr = NULL;
            u32 bytes = 0u;
            while (savestate::tmsStreamNextStep(plan, spans, 3u, stepCap, ptr, bytes))
            {
                savestate::tmsStreamCommitStep(plan, ptr, bytes);
            }
            CHECK_EQ(total, plan.doneBytes);
            CHECK_EQ(savestate::tmsCrc32(flat, total), savestate::tmsStreamFinishCrc(plan));
            tmsStreamChecks++;
        }

        CHECK(!savestate::tmsValidFileName("../evil.tms"));
        CHECK(!savestate::tmsValidFileName("sub/file.tms"));
        CHECK(!savestate::tmsValidFileName("bad\\file.tms"));
        CHECK(!savestate::tmsValidFileName(""));
        CHECK(savestate::tmsValidFileName("slot_01-ok.tms"));
    }
    CHECK(tmsOk > 0);
    CHECK(tmsBadCrc > 0);
    CHECK(tmsTooBig > 0);
    CHECK(tmsCompatOk > 0);
    CHECK(tmsCompatMismatch > 0);
    CHECK(tmsStreamChecks > 0);
    NOTE("%d rec seqs (edit=%d) + .tms (ok=%d crc=%d big=%d compat=%d stream=%d)",
         iters, cov.hitEdit, tmsOk, tmsBadCrc, tmsTooBig, tmsCompatMismatch, tmsStreamChecks);
}

// =========================================================================
// 7. Master-Detail Pause Menu Focus/Reopen + BTT Multi-Mode/Swap PB FSM
// =========================================================================
namespace {
    struct MenuBttOp {
        u8 kind; // 0..9 menu ops, 10..13 BTT mode/score/swap ops
        u8 arg;
    };

    struct MenuBttCov {
        int railCommits;
        int railReverts;
        int reopenChecks;
        int styleFlips;
        int bttModeSwitches;
        int bttSwaps;
    };

    bool checkMenuAndBttSequence(const MenuBttOp* ops, int n, MenuBttCov* cov)
    {
        ui::g_menuQuiet = true;
        ui::setMenuScope(NULL);
        ui::resetLabMenuLayout();
        main::Settings tmp;
        bootCleanSettings(tmp);
        main::Settings& cfg = main::settings();
        cfg.controls.menuStyle = main::kMenuStyleRail;

        const ui::MenuDef& def = ui::labMenu();
        ui::MenuState ms;
        ui::menuReset(def, ms);
        if (!ms.railFocus || ms.committedCategory != 0u || ms.category != 0u)
        {
            return false;
        }

        // BTT per-character PB & mode isolation oracle (3 fighters x 2 timed slots: 60s, 30s).
        static const int kFighters[3] = {7 /* Fox */, 27 /* Lucas */, 21 /* Falco */};
        drills::Session sess;
        memset(&sess, 0, sizeof(sess));
        drills::PerCharBests pcb;
        drills::initPerCharBests(pcb);
        drills::setPerCharBests(sess, &pcb);
        int curCharIdx = 0;
        u8 curMode = static_cast<u8>(extra::kRushTimed60);
        u32 oracleBest[3][2];
        memset(oracleBest, 0, sizeof(oracleBest));

        extra::ComboBreakState rush;
        extra::rushInit(rush, curMode, 0u, 0x13579BDFu);

        for (int i = 0; i < n; i++)
        {
            const MenuBttOp& op = ops[i];
            if (op.kind < 10u)
            {
                ui::MenuInput in;
                memset(&in, 0, sizeof(in));
                if (op.kind == 0u)
                {
                    // Close & reopen: Sidebar always lands cleanly on Left Rail at committedCategory
                    // (Top Tabs always lands in pane); never stranded on an uncommitted preview or utility row.
                    u8 wantCommit = ms.committedCategory < def.categoryCount ? ms.committedCategory : 0u;
                    bool wantRail = (cfg.controls.menuStyle == main::kMenuStyleRail && def.categoryCount > 0);
                    ui::menuEnsurePaneFocus(def, ms);
                    ui::menuEnsurePaneFocus(def, ms);
                    if (ms.railFocus != wantRail || ms.category != wantCommit || ms.committedCategory != wantCommit
                        || ms.railCursor != wantCommit)
                    {
                        return false;
                    }
                    if (cov) cov->reopenChecks++;
                    continue;
                }
                else if (op.kind == 1u)
                {
                    // Toggle Left Rail <-> Top Tabs and verify focus invariant.
                    cfg.controls.menuStyle =
                        (cfg.controls.menuStyle == main::kMenuStyleRail) ? main::kMenuStyleTabs : main::kMenuStyleRail;
                    bool wantRail = (cfg.controls.menuStyle == main::kMenuStyleRail && def.categoryCount > 0);
                    ui::menuEnsurePaneFocus(def, ms);
                    if (ms.railFocus != wantRail)
                    {
                        return false;
                    }
                    if (cov) cov->styleFlips++;
                    continue;
                }
                else if (op.kind == 2u) { in.b = true; }
                else if (op.kind == 3u) { in.down = 1; }
                else if (op.kind == 4u) { in.up = 1; }
                else if (op.kind == 5u) { in.right = 1; }
                else if (op.kind == 6u) { in.a = true; }
                else if (op.kind == 7u) { in.nextCat = 1; }
                else if (op.kind == 8u) { in.prevCat = 1; }
                else { ui::menuReset(def, ms); continue; }

                bool wasRail = ms.railFocus;
                u8 preCommit = ms.committedCategory;
                u8 preRailCur = ms.railCursor;
                bool keepOpen = ui::menuStep(def, ms, in);

                if (wasRail && in.b && cfg.controls.menuStyle == main::kMenuStyleRail && def.categoryCount > 0)
                {
                    u8 cCat = preCommit < def.categoryCount ? preCommit : 0u;
                    if (preRailCur != cCat)
                    {
                        // B on uncommitted rail item must revert to committed category and stay open.
                        if (!keepOpen || !ms.railFocus || ms.railCursor != cCat || ms.committedCategory != cCat)
                        {
                            return false;
                        }
                        if (cov) cov->railReverts++;
                    }
                    else
                    {
                        // B on committed rail item closes menu and keeps Left Rail ready for next open.
                        if (keepOpen || !ms.railFocus)
                        {
                            return false;
                        }
                    }
                }
                if (wasRail && in.right > 0 && !in.a && cfg.controls.menuStyle == main::kMenuStyleRail)
                {
                    // Right on Left Rail is strictly blocked (A-only rail entry).
                    if (!ms.railFocus)
                    {
                        return false;
                    }
                }
                if (wasRail && in.a && preRailCur < def.categoryCount
                    && cfg.controls.menuStyle == main::kMenuStyleRail)
                {
                    if (ms.railFocus || ms.committedCategory != preRailCur || ms.category != preRailCur)
                    {
                        return false;
                    }
                    if (cov) cov->railCommits++;
                }
                if (ms.committedCategory >= def.categoryCount && def.categoryCount > 0)
                {
                    return false;
                }
                if (!keepOpen)
                {
                    bool wantRail = (cfg.controls.menuStyle == main::kMenuStyleRail && def.categoryCount > 0);
                    ui::menuEnsurePaneFocus(def, ms);
                    if (ms.railFocus != wantRail)
                    {
                        return false;
                    }
                }
            }
            else if (op.kind == 10u)
            {
                // Switch BTT mode (Timed 30s / Timed 60s / Infinite) saving current fighter's PB first.
                int oldSlot = extra::rushBestSlotForMode(curMode);
                if (oldSlot >= 0 && rush.bestScore > 0u)
                {
                    u16 pk = drills::packBreakTargetsBest(rush.bestScore);
                    drills::recordPerCharBest(&sess, oldSlot, kFighters[curCharIdx], pk);
                    int oi = (oldSlot == extra::kRushBestSlot) ? 0 : 1;
                    u32 un = drills::unpackBestDisplayValue(oldSlot, pk);
                    if (un > oracleBest[curCharIdx][oi]) oracleBest[curCharIdx][oi] = un;
                }
                curMode = static_cast<u8>(1u + (op.arg % 3u)); // 1=30s, 2=60s, 3=Free
                int newSlot = extra::rushBestSlotForMode(curMode);
                u32 loadedBest = 0u;
                if (newSlot >= 0)
                {
                    loadedBest = drills::unpackBestDisplayValue(
                        newSlot, drills::getPerCharBest(&sess, newSlot, kFighters[curCharIdx]));
                    int ni = (newSlot == extra::kRushBestSlot) ? 0 : 1;
                    if (loadedBest != oracleBest[curCharIdx][ni])
                    {
                        return false;
                    }
                }
                extra::rushInit(rush, curMode, loadedBest, 0x9E3779B9u ^ static_cast<u32>(i));
                if (curMode == extra::kRushFree && rush.bestScore != 0u)
                {
                    return false;
                }
                if (cov) cov->bttModeSwitches++;
            }
            else if (op.kind == 11u)
            {
                // Score a valid BTT target break (multiples of 100 up to 6,553,500) and verify live PB update.
                u32 gain = (1u + static_cast<u32>(op.arg % 8u)) * 100u;
                rush.score += gain;
                rush.breaks++;
                if (curMode != extra::kRushFree && rush.score > rush.bestScore)
                {
                    rush.bestScore = rush.score;
                    rush.newBest = 1u;
                    int slot = extra::rushBestSlotForMode(curMode);
                    u16 pk = drills::packBreakTargetsBest(rush.bestScore);
                    u32 un = drills::unpackBestDisplayValue(slot, pk);
                    if (un != rush.bestScore && rush.bestScore <= 6553500u)
                    {
                        return false;
                    }
                    drills::recordPerCharBest(&sess, slot, kFighters[curCharIdx], pk);
                    int oi = (slot == extra::kRushBestSlot) ? 0 : 1;
                    if (un > oracleBest[curCharIdx][oi]) oracleBest[curCharIdx][oi] = un;
                }
                if (curMode == extra::kRushFree && rush.bestScore != 0u)
                {
                    return false;
                }
            }
            else
            {
                // Mid-match Fighter Swap: save old fighter's PB BEFORE switching, then load new fighter's PB!
                int slot = extra::rushBestSlotForMode(curMode);
                if (slot >= 0 && rush.bestScore > 0u)
                {
                    u16 pk = drills::packBreakTargetsBest(rush.bestScore);
                    drills::recordPerCharBest(&sess, slot, kFighters[curCharIdx], pk);
                    int oi = (slot == extra::kRushBestSlot) ? 0 : 1;
                    u32 un = drills::unpackBestDisplayValue(slot, pk);
                    if (un > oracleBest[curCharIdx][oi]) oracleBest[curCharIdx][oi] = un;
                }
                curCharIdx = static_cast<int>(op.arg % 3u);
                u32 loadedBest = 0u;
                if (slot >= 0)
                {
                    loadedBest = drills::unpackBestDisplayValue(
                        slot, drills::getPerCharBest(&sess, slot, kFighters[curCharIdx]));
                    int ni = (slot == extra::kRushBestSlot) ? 0 : 1;
                    if (loadedBest != oracleBest[curCharIdx][ni])
                    {
                        return false;
                    }
                }
                extra::rushInit(rush, curMode, loadedBest, 0xA5A5A5A5u ^ static_cast<u32>(i));
                if (cov) cov->bttSwaps++;
            }
        }
        drills::setPerCharBests(sess, NULL);
        ui::g_menuQuiet = false;
        return true;
    }

    bool predMenuBtt(const MenuBttOp* ops, int n)
    {
        return checkMenuAndBttSequence(ops, n, NULL);
    }
}

TEST(prop_shrink, master_detail_menu_and_btt_pb_fsm)
{
    int iters = propIters(200);
    PropRng rng(propBaseSeed(0xB77F5001u));
    MenuBttCov cov;
    memset(&cov, 0, sizeof(cov));
    for (int it = 0; it < iters; it++)
    {
        MenuBttOp ops[32];
        int n = 10 + static_cast<int>(rng.below(23u));
        for (int i = 0; i < n; i++)
        {
            ops[i].kind = static_cast<u8>(rng.below(13u));
            ops[i].arg = rng.byte();
        }
        if (!checkMenuAndBttSequence(ops, n, &cov))
        {
            int minN = shrinkOps(ops, n, predMenuBtt);
            host::test::fail(
                __FILE__, __LINE__,
                "master_detail_menu_and_btt_pb_fsm failed at iter %d (shrunk %d -> %d ops, first kind=%u)",
                it, n, minN, static_cast<unsigned>(ops[0].kind));
            return;
        }
    }
    CHECK(cov.railCommits > 0);
    CHECK(cov.railReverts > 0);
    CHECK(cov.reopenChecks > 0);
    CHECK(cov.styleFlips > 0);
    CHECK(cov.bttModeSwitches > 0);
    CHECK(cov.bttSwaps > 0);
    NOTE("%d seqs (commits=%d reverts=%d reopens=%d style=%d bttModes=%d bttSwaps=%d)",
         iters, cov.railCommits, cov.railReverts, cov.reopenChecks, cov.styleFlips,
         cov.bttModeSwitches, cov.bttSwaps);
}
