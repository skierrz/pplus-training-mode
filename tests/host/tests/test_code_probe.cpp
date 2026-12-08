#include "shared/game/code_menu.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "stub/inline_stub.h"

#include "host/mem.h"
#include "host/test.h"

using namespace tm;

namespace {
    u32 makeBranch(u32 from, u32 to)
    {
        s32 diff = static_cast<s32>(to) - static_cast<s32>(from);
        return 0x48000000u | (static_cast<u32>(diff) & 0x03FFFFFCu);
    }

    u32 makeBl(u32 from, u32 to)
    {
        return makeBranch(from, to) | 1u;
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
    host::mem::setWord(0x800B9E98u, makeBranch(0x800B9E98u, 0x80570100u));
    CHECK_EQ(0x80570100u, game::code_probe::followC2(0x800B9E98u));

    host::mem::setWord(0x807824CCu, makeBranch(0x807824CCu, 0x80571200u));
    CHECK_EQ(0x80571200u, game::code_probe::followC2(0x807824CCu));

    host::mem::setWord(0x800B9E98u, makeBranch(0x800B9E98u, 0x80570100u) | 1u);
    CHECK_EQ(0u, game::code_probe::followC2(0x800B9E98u));
    host::mem::setWord(0x800B9E98u, makeBranch(0x800B9E98u, 0x80570100u) | 2u);
    CHECK_EQ(0u, game::code_probe::followC2(0x800B9E98u));
    host::mem::setWord(0x800B9E98u, 0x60000000u);
    CHECK_EQ(0u, game::code_probe::followC2(0x800B9E98u));

    CHECK_EQ(0u, game::code_probe::followC2(0x800B9E9Au));
    CHECK_EQ(0u, game::code_probe::followC2(0x7FFFFFFCu));
    CHECK_EQ(0u, game::code_probe::followC2(0x90000000u));
}

TEST(code_probe, decode_lis_low16_handles_ori_and_signed_load_store_pairs)
{
    u32 addr = 0u;
    // lis r11, 0x8058; ori r11, r11, 0x4080 -> 0x80584080
    CHECK(game::code_probe::decodeLisLow16(0x3D608058u, 0x616B4080u, addr));
    CHECK_EQ(0x80584080u, addr);

    // lis r3, 0x8054; lwz r3, -0x1140(r3) -> 0x8053EEC0 (signed low16!)
    CHECK(game::code_probe::decodeLisLow16(0x3C608054u, 0x8063EEC0u, addr));
    CHECK_EQ(0x8053EEC0u, addr);

    // lis r27, 0x8078; stw r4, 0x24D4(r27) -> 0x807824D4
    CHECK(game::code_probe::decodeLisLow16(0x3F608078u, 0x909B24D4u, addr));
    CHECK_EQ(0x807824D4u, addr);

    // Register mismatch rejected.
    CHECK(!game::code_probe::decodeLisLow16(0x3D608058u, 0x618C4080u, addr));
    // Non-lis first word rejected.
    CHECK(!game::code_probe::decodeLisLow16(0x39608058u, 0x616B4080u, addr));
}

TEST(code_probe, asl_music_triss_fpc_ais_fail_closed_and_split_core_vs_optional)
{
    host::mem::clear();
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
    CHECK(!game::code_probe::hasSavestateCorePrereqs());
    CHECK(!game::code_probe::hasSavestatePrereqs());

    static const u32 kAsl[5] = {0x907E0008u, 0x909E0014u, 0x901E0020u, 0x3D80800Bu, 0x618C9EA4u};
    static const u32 kFpc[4] = {0x2C030001u, 0x408200E8u, 0x9421FF00u, 0x7C0802A6u};
    static const u32 kRsbe[4] = {0x38C00200u, 0x9421FF80u, 0xBC610008u, 0x3C60805Au};
    static const u32 kTriss[4] = {0x900104F8u, 0x3F608078u, 0x909B24D4u, 0x7CBB2B78u};
    static const u32 kAis1[5] = {0x2C1A2329u, 0x40A200A8u, 0x7D9E6378u, 0x3D80935Fu, 0x618C0000u};
    static const u32 kAis2[4] = {0x819E0060u, 0x818C0070u, 0x818C0020u, 0x818C000Cu};
    static const u32 kHoldStart[4] = {0x3D608058u, 0x616B4080u, 0x818B0004u, 0x2C0C0002u};

    installC2(addrs::pplus::kAslHelperHook, 0x80570200u, kAsl, 5u);
    CHECK_EQ(addrs::pplus::kAslButtons, game::code_probe::resolveAslButtons());

    installC2(addrs::pplus::kFpcHook, 0x80570300u, kFpc, 4u);
    CHECK(!game::code_probe::hasFpcRsbe());
    installC2(addrs::pplus::kRsbeHook, 0x80570340u, kRsbe, 4u);
    CHECK(game::code_probe::hasFpcRsbe());

    installC2(addrs::pplus::kAisAllocHook, 0x805703C0u, kAis1, 5u);
    installC2(addrs::pplus::kAisAccessorHook, 0x80570400u, kAis2, 4u);
    CHECK_EQ(addrs::pplus::kLaRegion, game::code_probe::resolveLaRegion());
    // Core savestate prereqs pass even when optional TRISS & HoldStart are omitted!
    CHECK(game::code_probe::hasSavestateCorePrereqs());
    CHECK(!game::code_probe::hasSavestatePrereqs());

    installC2(addrs::pplus::kTrissHook, 0x80570380u, kTriss, 4u);
    CHECK_EQ(0u, game::code_probe::resolveTrissCodeWord()); // missing b +0x8 skip
    host::mem::setWord(addrs::pplus::kTrissSkipBranch, 0x48000008u);
    CHECK_EQ(addrs::pplus::kTrissCodeWord, game::code_probe::resolveTrissCodeWord());

    installC2(addrs::pplus::kHoldStartHook, 0x80570440u, kHoldStart, 4u);
    CHECK_EQ(addrs::pplus::kHoldStartScratch, game::code_probe::resolveHoldStartScratch());
    CHECK(game::code_probe::hasSavestatePrereqs());

    // Tampering RSBE fails both core and full savestate prereqs.
    host::mem::setWord(0x8057034Cu, 0x3C60805Bu);
    CHECK(!game::code_probe::hasFpcRsbe());
    CHECK(!game::code_probe::hasSavestateCorePrereqs());
    CHECK(!game::code_probe::hasSavestatePrereqs());
}

TEST(code_probe, dynamic_relocation_and_os_module_info_rel_bases)
{
    host::mem::clear();
    // Relocated HoldStart -> 0x80584200, 50CC -> 0x8053EF00, LA_region -> 0x935E4000.
    static const u32 kHoldReloc[4] = {0x3D608058u, 0x616B4200u, 0x818B0004u, 0x2C0C0002u};
    static const u32 k50ccReloc[3] = {0x3C608054u, 0x8063EF00u, 0x8063000Cu};
    static const u32 kAis1Reloc[5] = {0x2C1A2329u, 0x40A200A8u, 0x7D9E6378u, 0x3D80935Eu, 0x618C4000u};
    static const u32 kAis2[4] = {0x819E0060u, 0x818C0070u, 0x818C0020u, 0x818C000Cu};
    installC2(addrs::pplus::kHoldStartHook, 0x80570100u, kHoldReloc, 4u);
    installC2(addrs::pplus::kStock50ccHook, 0x80570140u, k50ccReloc, 3u);
    CHECK_EQ(0x80584200u, game::code_probe::resolveHoldStartScratch());
    CHECK_EQ(0x8053EF00u, game::code_probe::resolve50ccStockHandle());

    // Synthetic OSModuleInfo list shifting mod 1 (sora_scene) +0x400 and mod 27 (sora_melee) +0x1000.
    const u32 mod27Info = 0x817C9000u;
    const u32 mod27Sec = 0x817C9040u;
    const u32 mod1Info = 0x817C9100u;
    const u32 mod1Sec = 0x817C9140u;
    const u32 soraMeleeNew = addrs::rel::kSoraMeleeText + 0x1000u;
    const u32 soraSceneNew = addrs::rel::kSoraSceneText + 0x400u;
    host::mem::setWord(addrs::os::kModuleHead, mod27Info);
    host::mem::setWord(mod27Info + 0x0u, 27u);
    host::mem::setWord(mod27Info + 0x4u, mod1Info);
    host::mem::setWord(mod27Info + 0xCu, 8u);
    host::mem::setWord(mod27Info + 0x10u, mod27Sec);
    host::mem::setWord(mod27Sec + 0x8u, soraMeleeNew | 1u);

    host::mem::setWord(mod1Info + 0x0u, 1u);
    host::mem::setWord(mod1Info + 0x4u, 0u);
    host::mem::setWord(mod1Info + 0xCu, 8u);
    host::mem::setWord(mod1Info + 0x10u, mod1Sec);
    host::mem::setWord(mod1Sec + 0x8u, soraSceneNew | 1u);

    CHECK_EQ(soraMeleeNew, game::code_probe::moduleTextBase(27u, addrs::rel::kSoraMeleeText));
    CHECK_EQ(soraSceneNew, game::code_probe::moduleTextBase(1u, addrs::rel::kSoraSceneText));

    // Install AIS accessor & MusicSelect at their shifted REL offsets.
    installC2(addrs::pplus::kAisAllocHook, 0x80570180u, kAis1Reloc, 5u);
    installC2(addrs::pplus::kAisAccessorHook + 0x1000u, 0x805701C0u, kAis2, 4u);
    CHECK_EQ(0x935E4000u, game::code_probe::resolveLaRegion());

    static const u32 kMusicReloc[4] = {0x3CA08000u, 0x60A52840u, 0x81450000u, 0x2C0A0005u};
    installC2(addrs::pplus::kMusicSelectHook + 0x400u, 0x80570200u, kMusicReloc, 4u);
    CHECK_EQ(0x80002840u, game::code_probe::resolveMusicSelectStep());
}

TEST(code_probe, code_menu_requires_hook_and_survives_shifted_cmnu)
{
    host::mem::clear();
    host::mem::setWord(addrs::pplus::kCodeMenuBase + 4u, addrs::pplus::kCodeMenuRootDefault);
    CHECK(!game::codeMenuLoaded()); // Hook absent -> fail closed

    static const u32 kCmBody[4] = {0x9421FF00u, 0x9001007Cu, 0x7C0902A6u, 0x90010080u};
    installC2(addrs::pplus::kCodeMenuHook, 0x80568200u, kCmBody, 4u);
    CHECK(game::codeMenuLoaded());

    host::mem::setWord(addrs::pplus::kCodeMenuBase + 4u, 0x804E003Cu); // below min
    CHECK(!game::codeMenuLoaded());
    host::mem::setWord(addrs::pplus::kCodeMenuBase + 4u, 0x804E07D9u); // unaligned
    CHECK(!game::codeMenuLoaded());
    host::mem::setWord(addrs::pplus::kCodeMenuBase + 4u, 0x804E1000u); // at max
    CHECK(!game::codeMenuLoaded());
    host::mem::setWord(addrs::pplus::kCodeMenuBase + 4u, 0x804E0900u); // shifted custom build
    CHECK(game::codeMenuLoaded());
}

TEST(code_probe, inline_stub_accepts_structural_future_sycore_trampoline)
{
    // Simulate a future sy_core (> 0.6.0) 15-word inline trampoline with -0xA0 stack frame.
    u32 stub[20];
    memset(stub, 0, sizeof(stub));
    const u32 stubAddr = reinterpret_cast<u32>(&stub[0]);
    const u32 site = stubAddr - 0x200u;
    const u32 hookFn = stubAddr + 0x400u;
    const u32 orig = 0x819C0004u;
    stub[0] = orig;
    stub[1] = 0x9421FF60u; // stwu r1, -0xA0(r1)
    stub[2] = 0x90010008u;
    stub[3] = 0xBC610010u;
    stub[4] = 0x7C0802A6u;
    stub[5] = 0x900100A4u;
    stub[6] = 0x60000000u; // extra alignment/nop word
    stub[7] = makeBl(stubAddr + 7u * 4u, hookFn);
    stub[8] = 0x800100A4u; // lwz r0, 0xA4(r1) (LR first)
    stub[9] = 0x7C0803A6u; // mtlr r0
    stub[10] = 0x80010008u;
    stub[11] = 0xB8610010u;
    stub[12] = 0x382100A0u; // addi r1, r1, +0xA0
    stub[13] = makeBranch(stubAddr + 13u * 4u, site + 4u);
    stub[14] = 0u;
    stub[15] = 0u;

    CHECK(inline_stub::belongsTo(stub, site, orig));
    CHECK_EQ(static_cast<int>(inline_stub::kCorrect), static_cast<int>(inline_stub::checkAndFix(stub, site)));

    // Mismatched epilogue frame size rejected as kUnknown.
    stub[12] = 0x38210090u;
    CHECK(!inline_stub::belongsTo(stub, site, orig));
    CHECK_EQ(static_cast<int>(inline_stub::kUnknown), static_cast<int>(inline_stub::checkAndFix(stub, site)));

    // validDataRam & isRamSpan guard against unsigned underflow and Starlet/IOS MEM2 (>= 0x93600000).
    CHECK(game::code_probe::validDataRam(0x80000000u, 0x01800000u));
    CHECK(!game::code_probe::validDataRam(0x80000000u, 0x01800001u));
    CHECK(!game::code_probe::validDataRam(0x80000000u, 0xFFFFFFFFu));
    CHECK(game::code_probe::validDataRam(0x90000000u, 0x03600000u));
    CHECK(!game::code_probe::validDataRam(0x90000000u, 0x03600001u));
    CHECK(!game::code_probe::validDataRam(0x93600000u, 4u));
    CHECK(!game::code_probe::validDataRam(0x937FFFFCu, 4u));
    CHECK(!game::isRamSpan(0x80000000u, 0u));
    CHECK(!game::isRamSpan(0xCC000000u, 4u));
    CHECK(!game::isRamSpan(0x7FFFFFFCu, 8u));
    CHECK(!game::isRamSpan(0x817FFFFCu, 8u));
    CHECK(game::isRamSpan(0x817FFFFCu, 4u));
    CHECK(!game::isRamSpan(0x935FFFFCu, 8u));
    CHECK(game::isRamSpan(0x935FFFFCu, 4u));
    CHECK(!game::isRamSpan(0x93600000u, 4u));
    CHECK(!game::isRamSpan(0xFFFFFFFCu, 8u));
    CHECK(!game::isRamSpan(0x90000000u, 0x80000000u));
}

TEST(code_probe, section_reloc_and_fpc_replays_probes)
{
    // Synthetic OSModuleInfo for sora_melee (mod 27) with shifted .data (5) and .bss (6).
    const u32 modNode = 0x81051000u;
    const u32 secTab = 0x81051100u;
    host::mem::setWord(addrs::os::kModuleHead, modNode);
    host::mem::setWord(modNode + 0x0u, 27u);
    host::mem::setWord(modNode + 0x4u, 0u);
    host::mem::setWord(modNode + 0xCu, 7u);
    host::mem::setWord(modNode + 0x10u, secTab);
    host::mem::setWord(secTab + 1u * 8u, 0x80710001u); // .text + EXEC bit
    host::mem::setWord(secTab + 5u * 8u, 0x80AF0000u); // shifted .data
    host::mem::setWord(secTab + 6u * 8u, 0x80B90000u); // shifted .bss

    CHECK_EQ(0x80710000u, game::code_probe::moduleSectionBase(27u, 1u, 0u));
    CHECK_EQ(0x80AF0000u, game::code_probe::moduleSectionBase(27u, 5u, 0u));
    CHECK_EQ(0x80B90000u, game::code_probe::moduleSectionBase(27u, 6u, 0u));
    CHECK_EQ(0x80AF0000u + (addrs::rel::kClCapsuleVtable - addrs::rel::kSoraMeleeData),
             game::code_probe::relSectionAddr(27u, 5u, addrs::rel::kSoraMeleeData, addrs::rel::kClCapsuleVtable));
    CHECK_EQ(0x80B90000u + 0x100u,
             game::code_probe::relSectionAddr(27u, 6u, addrs::rel::kSoraMeleeBss, addrs::rel::kSoraMeleeBss + 0x100u));

    // FPC SD read hooks + Replays hook C2 verification.
    CHECK(!game::code_probe::hasFpcSdReadHooks());
    CHECK(!game::code_probe::hasReplaysHook());

    const u32 lenBody = 0x80570100u;
    const u32 dstBody = 0x80570140u;
    const u32 repBody = 0x80570180u;
    host::mem::setWord(addrs::pplus::kFpcSdReadLenHook, makeBranch(addrs::pplus::kFpcSdReadLenHook, lenBody));
    host::mem::setWord(addrs::pplus::kFpcSdReadDstHook, makeBranch(addrs::pplus::kFpcSdReadDstHook, dstBody));
    host::mem::setWord(addrs::pplus::kReplaysHook, makeBranch(addrs::pplus::kReplaysHook, repBody));
    static const u32 kLen[4] = {0x80180008u, 0x2C000000u, 0x41820008u, 0x7C1E0378u};
    static const u32 kDst[4] = {0x2C030000u, 0x4082000Cu, 0x8078000Cu, 0x48000014u};
    static const u32 kRep[4] = {0x38600000u, 0x3D80805Cu, 0x906C8A08u, 0x7C030378u};
    for (u32 i = 0; i < 4; i++)
    {
        host::mem::setWord(lenBody + i * 4u, kLen[i]);
        host::mem::setWord(dstBody + i * 4u, kDst[i]);
        host::mem::setWord(repBody + i * 4u, kRep[i]);
    }
    CHECK(game::code_probe::hasFpcSdReadHooks());
    CHECK(game::code_probe::hasReplaysHook());

    host::mem::setWord(dstBody + 4u, 0x60000000u);
    CHECK(!game::code_probe::hasFpcSdReadHooks());
}

TEST_DUMP(code_probe, live_pplus_321_mem1_matches_all_signatures)
{
    CHECK_EQ(addrs::rel::kSoraSceneText, game::code_probe::moduleTextBase(1u, 0u));
    CHECK_EQ(addrs::rel::kSoraMeleeText, game::code_probe::moduleTextBase(27u, 0u));
    CHECK_EQ(addrs::rel::kSoraMeleeData, game::code_probe::moduleSectionBase(27u, 5u, 0u));
    CHECK_EQ(addrs::rel::kSoraMeleeBss, game::code_probe::moduleSectionBase(27u, 6u, 0u));
    CHECK(game::code_probe::hasMultiGct());
    CHECK(game::code_probe::hasCodeMenu());
    CHECK(game::code_probe::hasFpcSdReadHooks());
    CHECK(game::code_probe::hasReplaysHook());
    CHECK_EQ(addrs::pplus::kStock50ccHandle, game::code_probe::resolve50ccStockHandle());
    CHECK(game::code_probe::hasFpcRsbe());
    CHECK_EQ(addrs::pplus::kHoldStartScratch, game::code_probe::resolveHoldStartScratch());
    CHECK_EQ(addrs::pplus::kAslButtons, game::code_probe::resolveAslButtons());
    CHECK_EQ(addrs::pplus::kMusicSelectStep, game::code_probe::resolveMusicSelectStep());
    CHECK_EQ(addrs::pplus::kMatchedAltStage, game::code_probe::resolveMatchedAltStage());
    CHECK_EQ(addrs::pplus::kTrissCodeWord, game::code_probe::resolveTrissCodeWord());
    CHECK_EQ(addrs::pplus::kLaRegion, game::code_probe::resolveLaRegion());
    CHECK(game::code_probe::hasSavestateCorePrereqs());
    CHECK(game::code_probe::hasSavestatePrereqs());
}
