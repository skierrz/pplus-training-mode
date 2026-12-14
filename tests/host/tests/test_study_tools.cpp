#include "host/test.h"

#include <string.h>

#include "extra/study_tools_core.h"
#include "main/extra.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/pages/pages.h"

namespace {
using namespace tm;
using namespace tm::extra;

static u32 s_lastStudyOp = 0u;
static int s_syncPctHmn = 0;
static int s_syncPctCpu = 0;
static int s_syncOsd = 0;
static int s_syncCtrlBy = 0;
static int s_syncStage = 0;
static int s_syncCharLab = 0;
static int s_syncCodeMenu = 0;

static void fakeSyncPercent(int side)
{
    if (side == main::kSideHuman) s_syncPctHmn++;
    else if (side == main::kSideCpu) s_syncPctCpu++;
}
static void fakeSyncOsd() { s_syncOsd++; }
static void fakeSyncCtrlBy() { s_syncCtrlBy++; }
static void fakeSyncStage() { s_syncStage++; }
static void fakeSyncCharLab() { s_syncCharLab++; }
static void fakeSyncCodeMenu() { s_syncCodeMenu++; }

static u32 fakeLabCreditsHook(u32 op, const main::MenuPad*)
{
    s_lastStudyOp = op;
    u32 cmd = op & 0xFFu;
    if (cmd == main::kCreditsAvailable)
    {
        return 1u;
    }
    return 1u;
}

TEST(study_tools, reference_victims_and_kb_solver_bridge)
{
    const StudyRefVictim& fox = studyRefVictim(0);
    const StudyRefVictim& puff = studyRefVictim(4);
    CHECK(strcmp(fox.name, "Fox") == 0);
    CHECK(strcmp(puff.name, "Jigglypuff") == 0);
    CHECK(fox.weight > puff.weight);
    CHECK(studyRefVictim(-5).weight == fox.weight);
    CHECK(studyRefVictim(99).weight == fox.weight);

    MoveHitboxInfo hb;
    memset(&hb, 0, sizeof(hb));
    hb.id = 0u;
    hb.damage = 14;
    hb.angle = 361;
    hb.kbg = 100u;
    hb.bkb = 30u;
    hb.hitlagMult = 1.0f;
    hb.sdiMult = 1.0f;

    KbHitboxParams hp = studyHitboxFromMoveInfo(hb, 1.0f, true);
    KbDefenderParams def = kbDefaultDefender();
    def.weight = fox.weight;
    def.gravity = fox.gravity;
    def.maxFallSpeed = fox.maxFall;
    def.airFriction = fox.airFriction;
    def.startX = 0.0f;
    def.startY = 0.0f;
    def.facingRight = true;

    KbBlastZones bz = kbMakeBlastZones(-220.0f, 220.0f, 180.0f, -140.0f);
    KbKillPercentResult kr;
    KbCutoffResult cr;
    studySolveMoveKillAndCutoff(hp, def, bz, kr, cr);
    CHECK(kr.killsNoDi);
    CHECK(kr.killsOptimalSurvival);
    CHECK(kr.optimalSurvivalDiPct >= kr.noDiPct);
    CHECK(kr.worstComboDiPct <= kr.noDiPct);
    CHECK(cr.hasCcTumble);
    CHECK(cr.hasAsdiDownTumble);

    char buf[40];
    studyFormatPct(kr.noDiPct, kr.killsNoDi, kr.noDiZone, buf, sizeof(buf));
    CHECK(strstr(buf, "%") != NULL);
    studyFormatPct(-1.0f, false, kKbZoneNone, buf, sizeof(buf));
    CHECK(strcmp(buf, "Never") == 0);
    studyFormatCutoff(0.0f, true, buf, sizeof(buf));
    CHECK(strcmp(buf, "0% (Always)") == 0);
    studyFormatCutoff(42.2f, true, buf, sizeof(buf));
    CHECK(strcmp(buf, "42%") == 0);
}

TEST(study_tools, move_profile_formatters)
{
    MoveProfile p;
    memset(&p, 0, sizeof(p));
    p.activeSpanCount = 2u;
    p.activeSpans[0].startFrame = 4u;
    p.activeSpans[0].endFrame = 6u;
    p.activeSpans[1].startFrame = 12u;
    p.activeSpans[1].endFrame = 12u;
    p.earlyAutoCancelEnd = 3u;
    p.lateAutoCancelStart = 28u;
    p.intangibleCount = 1u;
    p.intangibleKind[0] = kMoveBodyIntangible;
    p.intangibleWindows[0].startFrame = 1u;
    p.intangibleWindows[0].endFrame = 5u;

    char buf[48];
    studyFormatActiveSpans(p, buf, sizeof(buf));
    CHECK(strcmp(buf, "4-6, 12") == 0);
    studyFormatAutoCancel(p, buf, sizeof(buf));
    CHECK(strcmp(buf, "1-3, 28+") == 0);
    studyFormatBodyArmor(p, buf, sizeof(buf));
    CHECK(strcmp(buf, "Intang 1-5") == 0);

    p.intangibleCount = 0u;
    p.armorType = kMoveArmorSuper;
    p.armorStart = 7u;
    p.armorEnd = 16u;
    studyFormatBodyArmor(p, buf, sizeof(buf));
    CHECK(strcmp(buf, "Super 7-16") == 0);
}

TEST(study_tools, attack_editor_steppers_and_reset_all_confirmation)
{
    HitboxStats hb;
    memset(&hb, 0, sizeof(hb));
    hb.damage = 12;
    hb.angle = 361;
    hb.kbg = 100u;
    hb.bkb = 30u;
    hb.size = 4.5f;
    hb.hitlagMult = 1.0f;
    hb.sdiMult = 1.0f;
    hb.isSpecial = 1u;

    CHECK_EQ(13, studyAtkStepInt(kAtkRowDamage, hb, 1, false));
    CHECK_EQ(22, studyAtkStepInt(kAtkRowDamage, hb, 1, true));
    CHECK_EQ(0, studyAtkStepInt(kAtkRowDamage, hb, -10, true));
    CHECK_EQ(366, studyAtkStepInt(kAtkRowAngle, hb, 1, true));
    CHECK_NEAR(5.0, studyAtkStepFloat(kAtkRowSize, hb, 1, false), 0.01);
    CHECK_NEAR(7.0, studyAtkStepFloat(kAtkRowSize, hb, 1, true), 0.01);
    CHECK_NEAR(1.5, studyAtkStepFloat(kAtkRowHitlag, hb, 1, true), 0.01);

    // Flags toggle cleanly without clobbering unrelated bits.
    s32 toggledReb = studyAtkStepInt(kAtkRowRebound, hb, 1, false);
    CHECK((static_cast<u32>(toggledReb) & kAtkFlagRebound) != 0u);
    s32 toggledFront = studyAtkStepInt(kAtkRowFrontOnly, hb, 1, false);
    CHECK((static_cast<u32>(toggledFront) & kAtkSpecFlagFrontOnly) != 0u);

    // VAR-protected argument formats as "VAR".
    hb.varMask = static_cast<u16>(1u << atkFieldArgIdx(kFieldDamage));
    char buf[32];
    studyAtkFormatValue(kAtkRowDamage, hb, true, false, false, false, 0u, buf, sizeof(buf));
    CHECK(strcmp(buf, "VAR") == 0);
    studyAtkFormatValue(kAtkRowAngle, hb, true, false, false, false, 0u, buf, sizeof(buf));
    CHECK(strcmp(buf, "361 (Sakurai)") == 0);

    // 2-tap Reset Move & Reset All formatting (GCC A vs Sideways Wiimote 2).
    studyAtkFormatValue(kAtkRowResetMove, hb, true, false, false, false, 3u, buf, sizeof(buf));
    CHECK(strcmp(buf, "") == 0);
    studyAtkFormatValue(kAtkRowResetMove, hb, true, true, false, false, 3u, buf, sizeof(buf));
    CHECK(strcmp(buf, "A: Confirm") == 0);
    studyAtkFormatValue(kAtkRowResetMove, hb, true, true, false, true, 3u, buf, sizeof(buf));
    CHECK(strcmp(buf, "2: Confirm") == 0);

    studyAtkFormatValue(kAtkRowResetAll, hb, true, false, false, false, 0u, buf, sizeof(buf));
    CHECK(strcmp(buf, "Clean") == 0);
    studyAtkFormatValue(kAtkRowResetAll, hb, true, false, false, false, 3u, buf, sizeof(buf));
    CHECK(strcmp(buf, "3 Edited") == 0);
    studyAtkFormatValue(kAtkRowResetAll, hb, true, false, true, false, 3u, buf, sizeof(buf));
    CHECK(strcmp(buf, "A: Confirm") == 0);
    studyAtkFormatValue(kAtkRowResetAll, hb, true, false, true, true, 3u, buf, sizeof(buf));
    CHECK(strcmp(buf, "2: Confirm") == 0);

    // Plain Smash move names + fallback.
    CHECK(strcmp(studyFriendlyMoveName("Attack13"), "Jab 3") == 0);
    CHECK(strcmp(studyFriendlyMoveName("AttackAirF"), "F-Air") == 0);
    CHECK(strcmp(studyFriendlyMoveName("SpecialHi"), "Up B") == 0);
    CHECK(strcmp(studyFriendlyMoveName("SpecialNLoop"), "SpecialNLoop") == 0);
    CHECK(strcmp(studyFriendlyMoveName(NULL), "Move") == 0);
}

TEST(study_tools, share_code_keypad_and_roundtrip)
{
    // Verify Crockford alphabet omits I, L, O, U and has 32 unique symbols.
    for (int i = 0; i < 32; i++)
    {
        char c = studyShareKeypadChar(i);
        CHECK(c != '\0');
        CHECK(c != 'I' && c != 'L' && c != 'O' && c != 'U');
    }

    // Auto-hyphen insertion every 4 symbols + clean backspace.
    char inp[64];
    inp[0] = '\0';
    CHECK(studyShareAppendChar(inp, sizeof(inp), 'P'));
    CHECK(studyShareAppendChar(inp, sizeof(inp), 'T'));
    CHECK(studyShareAppendChar(inp, sizeof(inp), 'M'));
    CHECK(studyShareAppendChar(inp, sizeof(inp), '1'));
    CHECK(strcmp(inp, "PTM1") == 0);
    CHECK(studyShareAppendChar(inp, sizeof(inp), 'A'));
    CHECK(strcmp(inp, "PTM1-A") == 0);
    CHECK(studyShareBackspace(inp));
    CHECK(strcmp(inp, "PTM1") == 0);
    CHECK(studyShareBackspace(inp));
    CHECK(strcmp(inp, "PTM") == 0);

    // Keypad buffer can hold full generated share codes (including Full Setup).
    CHECK_EQ(static_cast<int>(storage::kShareMaxCodeChars), static_cast<int>(kShareInputCap));

    // Tail window shows full short text and "...XXXX" on long input without squeezing.
    char tail[24];
    studyFormatTailWindow("ABCD-1234", 12, tail, sizeof(tail));
    CHECK(strcmp(tail, "ABCD-1234") == 0);
    studyFormatTailWindow("AAAA-BBBB-CCCC-DDDD", 12, tail, sizeof(tail));
    CHECK(strcmp(tail, "...CCCC-DDDD") == 0);

    // Extract code from padded SD text file with comments and multi-line wrapping.
    const char* sdText = "# P+TMM share code\n  ABCD-1234  \nEFGH-5678 # trailing\n";
    char extracted[64];
    int n = studyExtractShareCodeText(sdText, static_cast<int>(strlen(sdText)), extracted, sizeof(extracted));
    CHECK_EQ(18, n);
    CHECK(strcmp(extracted, "ABCD-1234EFGH-5678") == 0);

    // Line wrapping splits cleanly on hyphens and reports overflow chars past maxLines.
    char lines[6][52];
    int hidden = 0;
    int lc = studyWrapCodeLines("AAAA-BBBB-CCCC-DDDD-EEEE-FFFF-GGGG-HHHH", 20, lines, 1, &hidden);
    CHECK_EQ(1, lc);
    CHECK(strcmp(lines[0], "AAAA-BBBB-CCCC-DDDD") == 0);
    CHECK_EQ(16, hidden);

    // Security policy: Full Setup scope & allowed mask never touch user-local Controls or Recording.
    CHECK((studyShareScopeMask(kStudyShareAll) & (1u << storage::kAreaControls)) == 0u);
    CHECK((studyShareScopeMask(kStudyShareAll) & (1u << storage::kAreaRecording)) == 0u);
    CHECK((kStudyShareAllowedMask & (1u << storage::kAreaControls)) == 0u);
    CHECK((kStudyShareAllowedMask & (1u << storage::kAreaRecording)) == 0u);

    // Live encode -> inspect -> apply round-trip for Lab & CPU scope, including To Center / To Ledge.
    main::resetSettings();
    main::Settings src = main::settings();
    src.general.playerPercent = 47u;
    src.cpu.percent = 83u;
    src.general.moveStaling = 0u;
    src.cpu.options.tech = cpu::kTechToLedge;
    src.cpu.options.getup = cpu::kGetupToCenter;
    storage::ShareCodeScratch scratch;
    char code[storage::kShareMaxCodeChars];
    storage::ShareCodeStats encSt;
    CHECK_EQ(storage::kShareOk,
             storage::encodeShareCode(src, studyShareScopeMask(kStudyShareLab), code, sizeof(code), scratch, &encSt));
    CHECK(strlen(code) > 10);

    storage::ShareCodeInfo info;
    CHECK_EQ(storage::kShareOk, storage::inspectShareCode(code, info, scratch));
    CHECK(info.areaCount > 0u);

    main::Settings dst = main::settings();
    main::Settings backup = dst;
    storage::ShareCodeStats appSt;
    CHECK_EQ(storage::kShareOk,
             storage::applyShareCode(code, dst, kStudyShareAllowedMask, scratch, &appSt, &backup));
    CHECK_EQ(47, static_cast<int>(dst.general.playerPercent));
    CHECK_EQ(83, static_cast<int>(dst.cpu.percent));
    CHECK_EQ(0, static_cast<int>(dst.general.moveStaling));
    CHECK_EQ(static_cast<int>(cpu::kTechToLedge), static_cast<int>(dst.cpu.options.tech));
    CHECK_EQ(static_cast<int>(cpu::kGetupToCenter), static_cast<int>(dst.cpu.options.getup));

    // Share code import sync invokes all 6 live runtime sync hooks and preserves
    // user-local offlineVersus / frameAdvance toggles; invalid codes invoke none.
    StudyShareApplyHooks syncHooks;
    syncHooks.applyPercent = fakeSyncPercent;
    syncHooks.osdSettingsChanged = fakeSyncOsd;
    syncHooks.controlledByChanged = fakeSyncCtrlBy;
    syncHooks.stageOptionsChanged = fakeSyncStage;
    syncHooks.characterLabChanged = fakeSyncCharLab;
    syncHooks.codeMenuSync = fakeSyncCodeMenu;

    s_syncPctHmn = s_syncPctCpu = s_syncOsd = s_syncCtrlBy = s_syncStage = s_syncCharLab = s_syncCodeMenu = 0;
    main::resetSettings();
    main::Settings live = main::settings();
    live.general.offlineVersus = 1u;
    live.general.frameAdvance = 1u;
    CHECK_EQ(storage::kShareOk, studyApplyShareCodeWithSync(code, live, backup, scratch, appSt, syncHooks));
    CHECK_EQ(1u, live.general.offlineVersus);
    CHECK_EQ(1u, live.general.frameAdvance);
    CHECK_EQ(1, s_syncPctHmn);
    CHECK_EQ(1, s_syncPctCpu);
    CHECK_EQ(1, s_syncOsd);
    CHECK_EQ(1, s_syncCtrlBy);
    CHECK_EQ(1, s_syncStage);
    CHECK_EQ(1, s_syncCharLab);
    CHECK_EQ(1, s_syncCodeMenu);

    CHECK(studyApplyShareCodeWithSync("INVALID-CODE", live, backup, scratch, appSt, syncHooks) != storage::kShareOk);
    CHECK_EQ(1, s_syncCtrlBy);
    CHECK_EQ(1, s_syncStage);
    CHECK_EQ(1, s_syncCharLab);
    CHECK_EQ(1, s_syncCodeMenu);
}

TEST(study_tools, menu_doors_hidden_outside_lab_and_route_modal_kinds)
{
    main::setExtraHooks(NULL);
    CHECK(!lab::studyModalAvailable());

    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.creditsHook = fakeLabCreditsHook;
    main::setExtraHooks(&hooks);
    CHECK(lab::studyModalAvailable());

    s_lastStudyOp = 0u;
    lab::openMoveKbModal();
    CHECK_EQ(main::kCreditsOpen | (1u << 16), s_lastStudyOp);

    lab::openAttackEditorModal();
    CHECK_EQ(main::kCreditsOpen | (2u << 16), s_lastStudyOp);

    lab::openShareCodeModal();
    CHECK_EQ(main::kCreditsOpen | (3u << 16), s_lastStudyOp);

    lab::openTechGuideModal();
    CHECK_EQ(main::kCreditsOpen | (4u << 16), s_lastStudyOp);

    lab::openWarmupModal();
    CHECK_EQ(main::kCreditsOpen | (5u << 16), s_lastStudyOp);

    // Confirm menu doors live at expected indices with kFlagHideWhenDisabled.
    CHECK(strcmp(ui::pages::kGeneral.options[9].name, "Share Setup Code") == 0);
    CHECK((ui::pages::kGeneral.options[9].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK(strcmp(ui::pages::kGeneral.options[10].name, "Warm-Up Playlist") == 0);
    CHECK((ui::pages::kGeneral.options[10].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK(strcmp(ui::pages::kGeneral.options[11].name, "Tech Guide") == 0);
    CHECK((ui::pages::kGeneral.options[11].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK(strcmp(ui::pages::kDebug.options[12].name, "Move & Kill % Lab") == 0);
    CHECK(strcmp(ui::pages::kDebug.options[13].name, "Attack Stat Editor") == 0);
    CHECK((ui::pages::kDebug.options[12].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK((ui::pages::kDebug.options[13].flags & ui::kFlagHideWhenDisabled) != 0);

    main::setExtraHooks(NULL);
}
}
