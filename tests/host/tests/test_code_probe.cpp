#include "shared/game/code_menu.h"
#include "shared/game/code_probe.h"
#include "shared/pplus_addrs.h"

#include "host/mem.h"
#include "host/test.h"

using namespace tm;

namespace {
    u32 makeBranch(u32 from, u32 to)
    {
        s32 diff = static_cast<s32>(to) - static_cast<s32>(from);
        return 0x48000000u | (static_cast<u32>(diff) & 0x03FFFFFCu);
    }

    void installC2(u32 site, u32 body, const u32* words, u32 count)
    {
        host::mem::setWord(site, makeBranch(site, body));
        for (u32 i = 0; i < count; i++)
        {
            host::mem::setWord(body + i * 4u, words[i]);
        }
    }
}

TEST(code_probe, follow_c2_decodes_forward_backward_and_rejects_bad_insns)
{
    host::mem::clear();
    // Forward relative branch 0x800B9E98 -> 0x80570100.
    host::mem::setWord(0x800B9E98u, makeBranch(0x800B9E98u, 0x80570100u));
    CHECK_EQ(0x80570100u, game::code_probe::followC2(0x800B9E98u));

    // Backward relative branch 0x807824CC -> 0x80571200.
    host::mem::setWord(0x807824CCu, makeBranch(0x807824CCu, 0x80571200u));
    CHECK_EQ(0x80571200u, game::code_probe::followC2(0x807824CCu));

    // bl (LK=1) and ba (AA=1) and non-branch (nop) are rejected.
    host::mem::setWord(0x800B9E98u, makeBranch(0x800B9E98u, 0x80570100u) | 1u);
    CHECK_EQ(0u, game::code_probe::followC2(0x800B9E98u));
    host::mem::setWord(0x800B9E98u, makeBranch(0x800B9E98u, 0x80570100u) | 2u);
    CHECK_EQ(0u, game::code_probe::followC2(0x800B9E98u));
    host::mem::setWord(0x800B9E98u, 0x60000000u);
    CHECK_EQ(0u, game::code_probe::followC2(0x800B9E98u));

    // Unaligned or out-of-MEM1 site rejected safely.
    CHECK_EQ(0u, game::code_probe::followC2(0x800B9E9Au));
    CHECK_EQ(0u, game::code_probe::followC2(0x7FFFFFFCu));
    CHECK_EQ(0u, game::code_probe::followC2(0x90000000u));
}

TEST(code_probe, asl_music_triss_fpc_ais_fail_closed_and_match_c2_bodies)
{
    host::mem::clear();
    // On zeroed memory (missing codeset), every probe MUST fail closed.
    CHECK(!game::code_probe::hasAslHelper());
    CHECK(!game::code_probe::hasMusicSelect());
    CHECK(!game::code_probe::hasTriss());
    CHECK(!game::code_probe::hasFpcRsbe());
    CHECK(!game::code_probe::hasAis());
    CHECK(!game::code_probe::hasHoldStart());
    CHECK(!game::code_probe::hasCodeMenu());
    CHECK(!game::code_probe::hasMultiGct());
    CHECK(!game::code_probe::has50cc());
    CHECK(!game::code_probe::hasStageFiles());
    CHECK(!game::code_probe::hasSavestatePrereqs());

    static const u32 kAsl[4] = {0x907E0008u, 0x909E0014u, 0x901E0020u, 0x3D80800Bu};
    static const u32 kFpc[4] = {0x2C030001u, 0x408200E8u, 0x9421FF00u, 0x7C0802A6u};
    static const u32 kRsbe[4] = {0x38C00200u, 0x9421FF80u, 0xBC610008u, 0x3C60805Au};
    static const u32 kTriss[4] = {0x900104F8u, 0x3F608078u, 0x909B24D4u, 0x7CBB2B78u};
    static const u32 kAis1[4] = {0x2C1A2329u, 0x40A200A8u, 0x7D9E6378u, 0x3D80935Fu};
    static const u32 kAis2[4] = {0x819E0060u, 0x818C0070u, 0x818C0020u, 0x818C000Cu};
    static const u32 kHoldStart[4] = {0x3D608058u, 0x616B4080u, 0x818B0004u, 0x2C0C0002u};

    installC2(addrs::pplus::kAslHelperHook, 0x80570200u, kAsl, 4u);
    CHECK(game::code_probe::hasAslHelper());

    installC2(addrs::pplus::kFpcHook, 0x80570300u, kFpc, 4u);
    CHECK(!game::code_probe::hasFpcRsbe()); // RSBE still absent
    installC2(addrs::pplus::kRsbeHook, 0x80570340u, kRsbe, 4u);
    CHECK(game::code_probe::hasFpcRsbe());

    installC2(addrs::pplus::kTrissHook, 0x80570380u, kTriss, 4u);
    CHECK(!game::code_probe::hasTriss()); // missing b +0x8 skip at 0x807824D0
    host::mem::setWord(addrs::pplus::kTrissSkipBranch, 0x48000008u);
    CHECK(game::code_probe::hasTriss());

    installC2(addrs::pplus::kAisAllocHook, 0x805703C0u, kAis1, 4u);
    installC2(addrs::pplus::kAisAccessorHook, 0x80570400u, kAis2, 4u);
    CHECK(game::code_probe::hasAis());
    CHECK(!game::code_probe::hasSavestatePrereqs()); // HoldStart still absent
    installC2(addrs::pplus::kHoldStartHook, 0x80570440u, kHoldStart, 4u);
    CHECK(game::code_probe::hasHoldStart());
    CHECK(game::code_probe::hasSavestatePrereqs());

    // Tampering one word of RSBE body fails hasSavestatePrereqs() closed.
    host::mem::setWord(0x8057034Cu, 0x3C60805Bu);
    CHECK(!game::code_probe::hasFpcRsbe());
    CHECK(!game::code_probe::hasSavestatePrereqs());
}

TEST(code_probe, code_menu_relaxed_root_bounds_survive_shifted_cmnu)
{
    host::mem::clear();
    CHECK(!game::codeMenuLoaded());
    host::mem::setWord(addrs::pplus::kCodeMenuBase + 4u, 0x804E003Cu); // below min
    CHECK(!game::codeMenuLoaded());
    host::mem::setWord(addrs::pplus::kCodeMenuBase + 4u, 0x804E07D9u); // unaligned
    CHECK(!game::codeMenuLoaded());
    host::mem::setWord(addrs::pplus::kCodeMenuBase + 4u, 0x804E1000u); // at max
    CHECK(!game::codeMenuLoaded());

    host::mem::setWord(addrs::pplus::kCodeMenuBase + 4u, addrs::pplus::kCodeMenuRootDefault);
    CHECK(game::codeMenuLoaded());
    host::mem::setWord(addrs::pplus::kCodeMenuBase + 4u, 0x804E0900u); // shifted custom build
    CHECK(game::codeMenuLoaded());
}

TEST_DUMP(code_probe, live_pplus_321_mem1_matches_all_signatures)
{
    CHECK(game::code_probe::hasMultiGct());
    CHECK(game::code_probe::hasCodeMenu());
    CHECK(game::code_probe::has50cc());
    CHECK(game::code_probe::hasFpcRsbe());
    CHECK(game::code_probe::hasHoldStart());
    CHECK(game::code_probe::hasAslHelper());
    CHECK(game::code_probe::hasMusicSelect());
    CHECK(game::code_probe::hasStageFiles());
    CHECK(game::code_probe::hasTriss());
    CHECK(game::code_probe::hasAis());
    CHECK(game::code_probe::hasSavestatePrereqs());
}
