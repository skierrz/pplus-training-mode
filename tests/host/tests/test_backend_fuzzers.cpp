// Deterministic seeded hostile fuzzers for backend-engine parsers, codecs,
// and state machines (attack_editor_core, code_menu, rle_codec, share_code,
// replay_takeover_core, code_probe). Designed to run under both normal host
// builds and MSVC x86 ASan / RTC (`tests/host/build.py --asan --rtc`).
#include <cstdlib>
#include <cstring>

#include "extra/attack_editor_core.h"
#include "host/fakes.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/game/code_menu.h"
#include "main/game/replay_takeover_core.h"
#include "main/savestate/rle_codec.h"
#include "main/settings.h"
#include "main/storage/share_code.h"
#include "shared/brep_core.h"
#include "shared/game/code_menu.h"
#include "shared/game/code_probe.h"

using namespace tm;

namespace {
    struct FuzzRng {
        u32 s;
        explicit FuzzRng(u32 seed) : s(seed != 0u ? seed : 0xA5A55A5Au)
        {
        }
        u32 next()
        {
            u32 x = s;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            s = x;
            return x;
        }
        u32 range(u32 n)
        {
            return n > 0u ? (next() % n) : 0u;
        }
    };

    u32 fuzzScale(u32 defaultIters)
    {
        const char* env = std::getenv("TM_FUZZ_ITERS");
        if (env != NULL && env[0] != '\0')
        {
            int v = std::atoi(env);
            if (v > 0)
            {
                return static_cast<u32>(v);
            }
        }
        return defaultIters;
    }

    u32 fuzzSeed(u32 tag)
    {
        const char* env = std::getenv("TM_FUZZ_SEED");
        u32 base = 0x13579BDFu;
        if (env != NULL && env[0] != '\0')
        {
            base = static_cast<u32>(std::strtoul(env, NULL, 0));
        }
        return base ^ tag;
    }

    struct AtkMemRange {
        u32 lo;
        u32 hi;
    };
    static AtkMemRange s_atkRange = {0u, 0u};

    bool atkValidInArena(const void* p)
    {
        u32 a = reinterpret_cast<u32>(p);
        return a >= s_atkRange.lo && a + sizeof(extra::PsaRawCmd) <= s_atkRange.hi;
    }

    struct TileCheckCtx {
        u32 tiles;
        u32 dirtyTiles;
        u32 wordsSeen;
    };

    void tileCountCb(void* ctx, u32* /*tileDst*/, u32 tileWords, bool dirty)
    {
        TileCheckCtx* c = static_cast<TileCheckCtx*>(ctx);
        c->tiles++;
        if (dirty)
        {
            c->dirtyTiles++;
        }
        c->wordsSeen += tileWords;
    }

    void nopYield(void* ctx)
    {
        u32* count = static_cast<u32*>(ctx);
        (*count)++;
    }
}

TEST(backend_fuzz, attack_editor_cyclic_subactions_oob_var_and_history)
{
    FuzzRng rng(fuzzSeed(0xA701u));
    u32 iters = fuzzScale(400u);

    // Bounded arena so scanner can never dereference outside valid memory.
    static extra::PsaRawCmd cmds[64];
    static extra::PsaRawArg args[64][15];
    s_atkRange.lo = reinterpret_cast<u32>(&cmds[0]);
    s_atkRange.hi = s_atkRange.lo + sizeof(cmds);

    // Also allow args range during hitbox decode check.
    struct DualRange {
        static bool valid(const void* p)
        {
            u32 a = reinterpret_cast<u32>(p);
            u32 cLo = reinterpret_cast<u32>(&cmds[0]);
            u32 cHi = cLo + sizeof(cmds);
            u32 aLo = reinterpret_cast<u32>(&args[0][0]);
            u32 aHi = aLo + sizeof(args);
            return (a >= cLo && a + sizeof(extra::PsaRawCmd) <= cHi)
                   || (a >= aLo && a + sizeof(extra::PsaRawArg) <= aHi);
        }
    };

    static extra::AttackEditorCore core;
    for (u32 it = 0u; it < iters; it++)
    {
        extra::atkCoreReset(core);
        for (int i = 0; i < 64; i++)
        {
            u32 pick = rng.range(8u);
            if (pick == 0u)
            {
                cmds[i].header = extra::kAtkCmdHitbox13;
                cmds[i].args = (rng.range(6u) == 0u) ? NULL : &args[i][0];
            }
            else if (pick == 1u)
            {
                cmds[i].header = extra::kAtkCmdHitbox15;
                cmds[i].args = &args[i][0];
            }
            else if (pick == 2u)
            {
                cmds[i].header = extra::kAtkCmdCall;
                cmds[i].args = &args[i][0];
                args[i][0].argType = (rng.range(4u) == 0u) ? extra::kAtkArgInt : extra::kAtkArgPtr;
                int target = static_cast<int>(rng.range(64u));
                args[i][0].data = (rng.range(5u) == 0u) ? 0xDEADBEEFu : reinterpret_cast<u32>(&cmds[target]);
            }
            else if (pick == 3u)
            {
                cmds[i].header = extra::kAtkCmdGoto;
                cmds[i].args = &args[i][0];
                args[i][0].argType = extra::kAtkArgPtr;
                // Deliberately allow self-loops and mutual cycles.
                int target = static_cast<int>(rng.range(64u));
                args[i][0].data = reinterpret_cast<u32>(&cmds[target]);
            }
            else if (pick == 4u)
            {
                cmds[i].header = extra::kAtkCmdReturn;
                cmds[i].args = NULL;
            }
            else if (pick == 5u)
            {
                cmds[i].header = extra::kAtkCmdEnd;
                cmds[i].args = NULL;
            }
            else
            {
                cmds[i].header = rng.next();
                cmds[i].args = (rng.range(2u) == 0u) ? &args[i][0] : reinterpret_cast<extra::PsaRawArg*>(rng.next());
            }

            if (pick == 0u || pick == 1u)
            {
                for (int a = 0; a < 15; a++)
                {
                    u32 kind = rng.range(5u);
                    args[i][a].argType = (kind == 0u) ? extra::kAtkArgVar : extra::atkExpectedArgType(static_cast<u8>(a));
                    args[i][a].data = rng.next();
                }
            }
        }
        cmds[63].header = extra::kAtkCmdEnd;

        extra::HitboxRef refs[extra::kAtkMaxSubHitboxes];
        int found = extra::atkScanSubaction(&cmds[0], static_cast<u16>(it & 0x3FFu), refs,
                                            extra::kAtkMaxSubHitboxes, DualRange::valid);
        CHECK(found >= 0 && found <= extra::kAtkMaxSubHitboxes);

        for (int h = 0; h < found; h++)
        {
            extra::HitboxStats st;
            bool ok = extra::atkDecodeHitbox(refs[h].cmd, st);
            CHECK(ok);

            // Attempt random int, scalar, and raw patches with and without VAR override.
            extra::AtkField f = static_cast<extra::AtkField>(rng.range(extra::kFieldCount));
            bool overrideVar = (rng.range(2u) == 0u);
            extra::atkPatchFieldInt(core, refs[h].cmd, refs[h].subId, refs[h].cmdIdx, f,
                                    static_cast<s32>(rng.next()), overrideVar);
            extra::atkPatchFieldFloat(core, refs[h].cmd, refs[h].subId, refs[h].cmdIdx, f,
                                      static_cast<float>(static_cast<s32>(rng.next()) % 10000) * 0.01f, overrideVar);
        }

        // Exercise undo, redo, diff formatting into tight buffers, and full reset.
        char tiny[48];
        int n = extra::atkFormatDiff(core, "Fox", NULL, NULL, tiny, sizeof(tiny));
        CHECK(n >= 0 && n < static_cast<int>(sizeof(tiny)));
        CHECK(tiny[n] == '\0');

        for (int u = 0; u < 8; u++)
        {
            if (rng.range(2u) == 0u)
            {
                extra::atkUndo(core);
            }
            else
            {
                extra::atkRedo(core);
            }
        }
        extra::atkResetAll(core);
        CHECK(core.patchCount == 0u);
        CHECK(core.historyCursor == 0u);
        CHECK(core.historyLen == 0u);
    }

    // Extreme scalar formatting boundary check (INT32_MIN / INT32_MAX / 0).
    char sbuf[32];
    extra::atkFormatScalar(static_cast<s32>(0x80000000u), sbuf, sizeof(sbuf));
    CHECK(sbuf[0] == '-');
    extra::atkFormatScalar(0x7FFFFFFF, sbuf, sizeof(sbuf));
    CHECK(sbuf[0] != '\0');
    extra::atkFormatScalar(0, sbuf, sizeof(sbuf));
    CHECK(std::strcmp(sbuf, "0") == 0);
}

TEST(backend_fuzz, rle_codec_roundtrip_and_hostile_streams)
{
    FuzzRng rng(fuzzSeed(0xB1E2u));
    u32 iters = fuzzScale(1000u);

    static u32 raw[256];
    static u32 base[256];
    static u32 enc[512];
    static u32 dec[256];

    for (u32 it = 0u; it < iters; it++)
    {
        u32 words = 1u + rng.range(256u);
        bool useBase = (rng.range(2u) == 0u);
        for (u32 i = 0u; i < words; i++)
        {
            base[i] = (rng.range(4u) == 0u) ? 0u : rng.next();
            u32 mode = rng.range(5u);
            if (mode == 0u)
            {
                raw[i] = useBase ? base[i] : 0u;
            }
            else if (mode == 1u && i > 0u)
            {
                raw[i] = raw[i - 1u];
            }
            else
            {
                raw[i] = rng.next();
            }
        }

        u32 yields = 0u;
        u32 since = 0u;
        u32 outCap = 1u + rng.range(words + 64u);
        savestate::RleEncodeResult res = savestate::encodeWordRleBounded(
            raw, useBase ? base : NULL, words, enc, outCap, nopYield, &yields, &since, 64u);
        CHECK(res.inWords <= words);
        CHECK(res.outWords <= outCap);

        if (res.inWords > 0u && res.outWords > 0u)
        {
            for (u32 i = 0u; i < res.inWords; i++)
            {
                dec[i] = 0x5A5A5A5Au;
            }
            TileCheckCtx tctx = {0u, 0u, 0u};
            u32 tile = 1u + rng.range(64u);
            bool ok = savestate::decodeWordRleTiled(enc, res.outWords, dec, useBase ? base : NULL,
                                                    res.inWords, tile, tileCountCb, &tctx);
            CHECK(ok);
            CHECK(tctx.wordsSeen == res.inWords);
            for (u32 i = 0u; i < res.inWords; i++)
            {
                CHECK(dec[i] == raw[i]);
            }
        }

        // Now feed hostile/corrupted compressed streams into decoder: must never crash or overrun.
        u32 junkWords = 1u + rng.range(32u);
        for (u32 i = 0u; i < junkWords; i++)
        {
            u32 r = rng.next();
            if (rng.range(4u) == 0u)
            {
                // Deliberately craft op=3 (invalid), count=0, or count overflow.
                u32 op = rng.range(4u);
                u32 cnt = (rng.range(3u) == 0u) ? 0u : (rng.range(3u) == 0u ? 0x3FFFFFFFu : (1u + rng.range(300u)));
                r = (op << savestate::kRleOpShift) | cnt;
            }
            enc[i] = r;
        }
        u32 expectWords = 1u + rng.range(64u);
        // Guard sentinel past expectWords so any out-of-bounds write trips immediately.
        dec[expectWords] = 0xCAFEBABEu;
        TileCheckCtx jctx = {0u, 0u, 0u};
        savestate::decodeWordRleTiled(enc, junkWords, dec, useBase ? base : NULL,
                                      expectWords, 16u, tileCountCb, &jctx);
        CHECK(dec[expectWords] == 0xCAFEBABEu);
    }
}

TEST(backend_fuzz, share_code_hostile_strings_and_roundtrip)
{
    FuzzRng rng(fuzzSeed(0x5C0Du));
    u32 iters = fuzzScale(800u);

    static storage::ShareCodeScratch scratch;
    static main::Settings baseSet;
    static main::Settings workSet;
    static main::Settings roundSet;
    static char codeBuf[storage::kShareMaxCodeChars];

    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);
    baseSet = main::settings();

    static const char kAlpha[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ- ilouILOU!?@#";
    const u32 alphaLen = static_cast<u32>(sizeof(kAlpha) - 1);

    for (u32 it = 0u; it < iters; it++)
    {
        // 1. Completely hostile random ASCII strings.
        u32 len = rng.range(180u);
        for (u32 i = 0u; i < len; i++)
        {
            codeBuf[i] = kAlpha[rng.range(alphaLen)];
        }
        codeBuf[len] = '\0';
        storage::ShareCodeInfo info;
        storage::ShareCodeResult r = storage::inspectShareCode(codeBuf, info, scratch);
        if (r == storage::kShareOk)
        {
            workSet = baseSet;
            storage::applyShareCode(codeBuf, workSet, 0xFFFFFFFFu, scratch, NULL, &baseSet);
        }

        // 2. Valid round-trip with random area subset + random mutation & corruption check.
        if ((it & 3u) == 0u)
        {
            workSet = baseSet;
            workSet.general.playerPercent = static_cast<u16>(rng.range(1000u));
            workSet.cpu.percent = static_cast<u16>(rng.range(1000u));
            workSet.osd.maxMessages = static_cast<u8>(1u + rng.range(6u));
            u32 mask = rng.next() & ((1u << (storage::kAreaLast + 1)) - 2u);
            if (mask == 0u)
            {
                mask = storage::areaBit(storage::kAreaGeneral);
            }
            storage::ShareCodeStats encStats;
            storage::ShareCodeResult er = storage::encodeShareCode(workSet, mask, codeBuf, sizeof(codeBuf),
                                                                   scratch, &encStats);
            CHECK(er == storage::kShareOk);

            roundSet = baseSet;
            storage::ShareCodeStats decStats;
            storage::ShareCodeResult dr = storage::applyShareCode(codeBuf, roundSet, mask, scratch, &decStats, &baseSet);
            CHECK(dr == storage::kShareOk);
            CHECK(decStats.appliedMask == encStats.codeMask);

            // Corrupt 1 character in the valid Base32 payload and confirm CRC/syntax rejects it.
            size_t clen = std::strlen(codeBuf);
            if (clen > 4u)
            {
                size_t pos = rng.range(static_cast<u32>(clen));
                if (codeBuf[pos] == '-')
                {
                    pos = (pos + 1u) % clen;
                }
                char orig = codeBuf[pos];
                codeBuf[pos] = (orig == 'A') ? 'B' : 'A';
                storage::ShareCodeResult cr = storage::inspectShareCode(codeBuf, info, scratch);
                CHECK(cr != storage::kShareOk);
            }
        }
    }
}

TEST(backend_fuzz, replay_takeover_state_machine_and_chords)
{
    FuzzRng rng(fuzzSeed(0x2E91u));
    u32 iters = fuzzScale(1200u);

    game::ReplayTakeoverCore core;
    for (u32 it = 0u; it < iters; it++)
    {
        bool inSq = (rng.range(5u) != 0u);
        game::replayCoreReset(core, inSq);
        CHECK(core.phase == (inSq ? game::kReplayWatching : game::kReplayOff));

        for (int step = 0; step < 12; step++)
        {
            u32 btns[game::kReplayMaxPorts];
            bool conn[game::kReplayMaxPorts];
            for (int p = 0; p < game::kReplayMaxPorts; p++)
            {
                conn[p] = (rng.range(2u) == 0u);
                btns[p] = rng.next() & 0xFFFFu;
                if (rng.range(6u) == 0u)
                {
                    btns[p] |= game::kReplayChordHold | ((rng.range(2u) == 0u) ? game::kReplayChordP1 : game::kReplayChordP2);
                }
            }
            int target = -1;
            int port = -1;
            bool fired = game::replayCheckTriggerChord(core, btns, conn, target, port);
            if (fired)
            {
                CHECK(core.phase == game::kReplayWatching);
                CHECK(target == 0 || target == 1);
                CHECK(port >= 0 && port < game::kReplayMaxPorts);
                CHECK(conn[port]);

                bool running = (rng.range(3u) != 0u);
                bool paused = (rng.range(4u) == 0u);
                bool loading = (rng.range(4u) == 0u);
                int fcount = static_cast<int>(rng.range(6u));
                bool can = game::replayCanTakeover(core, running, paused, loading, fcount, target, port);
                if (can)
                {
                    game::ReplayOpponentMode om = static_cast<game::ReplayOpponentMode>(rng.range(3u));
                    bool act = game::replayCoreActivate(core, target, port, om, rng.next(), fcount);
                    CHECK(act);
                    CHECK(core.phase == game::kReplayActive);
                    CHECK(game::replaySavestateAllowed(core, fcount) == (fcount == 2 || fcount == 3));

                    u8 p2port[game::kReplayMaxPlayers];
                    s32 port2p[game::kReplayMaxPorts];
                    game::replayComputePadMap(target, port, p2port, port2p);
                    CHECK(p2port[target] == static_cast<u8>(port));
                    CHECK(port2p[port] == target);
                    CHECK(game::replayRoleForPlayer(core, target) == game::kReplayRoleHuman);
                }
            }
            // Out-of-bounds arguments must always fail closed.
            CHECK(!game::replayCanTakeover(core, true, false, false, 2, -1, 0));
            CHECK(!game::replayCanTakeover(core, true, false, false, 2, 4, 0));
            CHECK(!game::replayCanTakeover(core, true, false, false, 2, 0, -1));
            CHECK(!game::replayCanTakeover(core, true, false, false, 2, 0, 8));
            CHECK(game::replayRoleForPlayer(core, -1) == game::kReplayRoleNone);
            CHECK(game::replayRoleForPlayer(core, 4) == game::kReplayRoleNone);
        }
    }
}

TEST(backend_fuzz, code_menu_and_code_probe_hostile_mem1)
{
    FuzzRng rng(fuzzSeed(0xC0DEu));
    u32 iters = fuzzScale(500u);

    for (u32 it = 0u; it < iters; it++)
    {
        host::mem::clear();

        // Install valid C2 code-menu signature half the time, junk the other half.
        if ((it & 1u) == 0u)
        {
            const u32 site = addrs::pplus::kCodeMenuHook;
            const u32 body = 0x80568100u;
            s32 diff = static_cast<s32>(body) - static_cast<s32>(site);
            host::mem::setWord(site, 0x48000000u | (static_cast<u32>(diff) & 0x03FFFFFCu));
            host::mem::setWord(body + 0u, 0x9421FF00u);
            host::mem::setWord(body + 4u, 0x9001007Cu);
            host::mem::setWord(body + 8u, 0x7C0902A6u);
            host::mem::setWord(body + 12u, 0x90010080u);
        }
        else
        {
            host::mem::setWord(addrs::pplus::kCodeMenuHook, rng.next());
        }

        // Write hostile random Code Menu header & activation lines into 0x804E0000..0x804E1000.
        host::mem::setWord(0x804E0004u, (rng.range(3u) == 0u) ? rng.next() : 0x804E07D8u);
        host::mem::setWord(0x804E0034u, rng.next());
        for (u32 off = 0u; off < 0x80u; off += 4u)
        {
            host::mem::setWord(0x804E0C00u + off, rng.next());
        }
        (void)game::codeMenuOpen();
        game::codeMenuMatchAttach();
        game::codeMenuSync();
        game::codeMenuMatchDetach();

        // Cyclic OSModuleInfo linked list: moduleTextBase must terminate within 64 steps.
        u32 n0 = 0x80600100u;
        u32 n1 = 0x80600200u;
        host::mem::setWord(addrs::os::kModuleHead, n0);
        host::mem::setWord(n0 + 0x0u, rng.next() & 0x1Fu);
        host::mem::setWord(n0 + 0x4u, n1);
        host::mem::setWord(n0 + 0xCu, rng.next() & 7u);
        host::mem::setWord(n0 + 0x10u, rng.next());
        host::mem::setWord(n1 + 0x0u, rng.next() & 0x1Fu);
        host::mem::setWord(n1 + 0x4u, n0); // 2-node cycle!
        host::mem::setWord(n1 + 0xCu, rng.next() & 7u);
        host::mem::setWord(n1 + 0x10u, rng.next());
        u32 base = game::code_probe::moduleTextBase(27u, addrs::rel::kSoraMeleeText);
        CHECK(base >= 0x80000000u && base < 0x81800000u);

        // Random instruction pairs into decodeLisLow16 / decodeLisHi16 / followC2.
        u32 out = 0u;
        (void)game::code_probe::decodeLisLow16(rng.next(), rng.next(), out);
        (void)game::code_probe::decodeLisHi16(rng.next(), out);
        u32 rsite = 0x80000000u + (rng.next() & 0x017FFFFCu);
        host::mem::setWord(rsite, rng.next());
        u32 tgt = game::code_probe::followC2(rsite);
        if (tgt != 0u)
        {
            CHECK((tgt & 3u) == 0u && tgt >= 0x80000000u && tgt < 0x81800000u);
        }
    }
    host::mem::clear();
}

TEST(backend_fuzz, brep_setp_cd_hostile_fuzz)
{
    FuzzRng rng(fuzzSeed(0xB5E5u));
    u32 iters = fuzzScale(500u);
    static brep::SetpData s_setp;
    static const char kSeedTemplate[] =
        "{\"v\":1,\"sim\":5,\"ports\":3,\"init\":\"0000000000000000000000000000000000000000000000000000000000000000\","
        "\"setup_key\":\"0000000000000000000000000000000000000000000000000000000000000000\","
        "\"cd\":{\"a\":[[0,10,2,4,0,20],[0,34],[0,34],[0,34]],\"from\":6},\"start_frame\":120}";
    const u32 baseLen = static_cast<u32>(sizeof(kSeedTemplate) - 1u);
    char buf[512];

    for (u32 it = 0u; it < iters; it++)
    {
        u32 len = baseLen;
        memcpy(buf, kSeedTemplate, baseLen);
        u32 mode = it & 3u;
        if (mode == 0u)
        {
            // Mutate 1..8 bytes inside the structured SIM_VERSION 5 SETP template.
            u32 flips = 1u + rng.range(8u);
            for (u32 k = 0u; k < flips; k++)
            {
                u32 pos = rng.range(len);
                static const char kTok[] = "0123456789-,.[]:{}\"\x00\xFF";
                buf[pos] = kTok[rng.range(static_cast<u32>(sizeof(kTok) - 1u))];
            }
        }
        else if (mode == 1u)
        {
            // Truncate at random offset.
            len = rng.range(baseLen + 1u);
        }
        else if (mode == 2u)
        {
            // Synthesize random valid/near-valid RLE run payloads for "cd".
            u32 sf = 1u + rng.range(650u);
            u32 from = rng.range(650u);
            u32 n0 = rng.range(700u);
            u32 n1 = rng.range(700u);
            u32 v0 = rng.next() & 0x1FFFFu;
            len = static_cast<u32>(sprintf(
                buf,
                "{\"v\":1,\"sim\":%u,\"ports\":%u,"
                "\"init\":\"0000000000000000000000000000000000000000000000000000000000000000\","
                "\"setup_key\":\"00000000000000000000000000000000\","
                "\"cd\":{\"from\":%u,\"a\":[[%u,%u],[0,%u],[0,%u],[0,%u]]},\"start_frame\":%u}",
                rng.range(8u), 1u + rng.range(15u), from, v0, n0, n1, n0, n0, sf));
        }
        else
        {
            // Pure random bytes.
            len = rng.range(sizeof(buf));
            for (u32 i = 0u; i < len; i++)
            {
                buf[i] = static_cast<char>(rng.next() & 0xFFu);
            }
        }

        if (brep::parseSetpJson(buf, len, s_setp))
        {
            CHECK(s_setp.ports != 0u && (s_setp.ports & ~0x0Fu) == 0u);
            if (s_setp.hasCd != 0u)
            {
                CHECK(s_setp.startFrame <= brep::kMaxStartFrame);
                CHECK(s_setp.cdFrom >= 1u && static_cast<u32>(s_setp.cdFrom) < s_setp.startFrame);
                CHECK(static_cast<u32>(s_setp.cdCount) <= s_setp.startFrame - static_cast<u32>(s_setp.cdFrom));
                u8 pads[4][brep::kPadBytes];
                brep::buildCountdownSlots(s_setp.ports, s_setp.holds, pads);
                u32 probeFrame = rng.range(s_setp.startFrame + 8u);
                brep::applyCountdownLive(s_setp.ports, s_setp.cdFrom, s_setp.cdCount,
                                         s_setp.cdButtons, probeFrame, pads);
                for (int p = 0; p < 4; p++)
                {
                    if ((s_setp.ports & (1u << p)) == 0u)
                    {
                        CHECK_EQ(0xFFu, pads[p][0x38]);
                    }
                    else
                    {
                        CHECK_EQ(0x00u, pads[p][0x38]);
                        u16 b0 = static_cast<u16>((static_cast<u16>(pads[p][0x02]) << 8) | pads[p][0x03]);
                        CHECK_EQ(0u, static_cast<u32>(b0 & ~brep::kHoldButtonsMask));
                    }
                }
            }
        }
    }
}
