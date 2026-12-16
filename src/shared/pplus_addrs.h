#pragma once

#include <types.h>

// Canonical RSBE01 rev 2 and Project+ 3.2.1 memory addresses shared across
// modules or tied to Project+ codeset hooks. Compile-time constants only
// (0 B binary delta; never address-taken).
namespace tm {
namespace addrs {
    // Revolution OS globals and kernel symbols (RSBE01 rev 2).
    namespace os {
        static const u32 kBusClock = 0x800000F8u;           // OS hardware bus clock (Hz)
        static const u32 kModuleHead = 0x800030C8u;         // OSModuleInfo* linked list head
        static const u32 kOSDisableScheduler = 0x801E0760u; // OSDisableScheduler()
        static const u32 kOSEnableScheduler = 0x801E079Cu;  // OSEnableScheduler()
        static const u32 kOSSuspendThread = 0x801E15FCu;    // OSSuspendThread(OSThread*)
        // Unused zeroed OS globals padding (between SC_PRDINFO 0x80003800..38FF
        // and BI2/DOL start 0x80003F00) used strictly for verified 16 B offline
        // external replay playback opt-in token (0 in stock Wii & live netplay).
        static const u32 kExternalReplayBootToken = 0x80003EC0u;
    }

    // Stock Brawl DOL symbols and data (RSBE01 rev 2).
    namespace dol {
        static const u32 kSetLayerDispStatus = 0x8000D234u;     // gfSceneRoot::setLayerDispStatus
        static const u32 kAppLoopStepSite = 0x800172D0u;        // gfApplication::mainLoop step count
        static const u32 kAppLoopRateSite = 0x8001730Cu;        // gfApplication::mainLoop step rate
        static const u32 kScreenMgrGetInstance = 0x80019FA4u;   // gfScreenManager::getInstance
        static const u32 kScreenMgrSetAspect = 0x8001A108u;     // gfScreenManager::setAspectRatio
        static const u32 kPadUpdateGameEntry = 0x8002A4F8u;     // gfPadSystem::updateGame entry
        static const u32 kPadUpdateLowEndSite = 0x8002BA84u;    // gfPadSystem::updateLow post-poll
        static const u32 kSceneMgrSetNextSeq = 0x8002D640u;     // gfSceneManager::setNextSequence(const char*, s32)
        static const u32 kHomeMenuUnload = 0x80037BE4u;         // gfHomeMenu::unload(gfHomeMenu*)
        static const u32 kHomeMenuSetBan = 0x80037D44u;         // gfHomeMenu::setBan(gfHomeMenu*, u32 on, u32 bit)
        static const u32 kIpPadConfigSetPlayer = 0x8004A2C8u;   // ipPadConfig::setPlayer(cfg, player, pad, layout)
        static const u32 kIpPadConfigRebuild = 0x8004A5D8u;     // ipPadConfig reverse port->player rebuild
        static const u32 kIpSwitchGetInstance = 0x8004A750u;    // ipSwitch::getInstance
        static const u32 kIpSwitchAfterPads = 0x8004AB30u;      // ipSwitch::update join after 4-port getPad/convert loop
        static const u32 kIpSwitchStopPlay = 0x8004AD24u;       // ipSwitch::stopPlay()
        static const u32 kKeyRecGetModeMelee = 0x8004B0ECu;     // ipKeyRecorder::getModeMelee
        static const u32 kKeyRecGetStageEdit = 0x8004B1D0u;     // ipKeyRecorder::getStageEditData (Replays.asm hook)
        static const u32 kKeyRecLoadBuffer = 0x8004B278u;       // ipKeyRecorder::loadBuffer(keyRec, buf, size)
        static const u32 kEcEndEffect = 0x80060C54u;            // ecMgr::endEffect(u32)
        static const u32 kSndThreadIdle = 0x80073D00u;          // sndSystem sound-thread idle check
        static const u32 kSndFadeOutBgm = 0x80073F84u;          // sndSystem::fadeOutBgm(snd, frames)
        static const u32 kSndPlaySe = 0x800742B0u;              // sndSystem::playSE
        static const u32 kSndStopAll = 0x80076C78u;             // sndSystem::stopAll(snd)
        static const u32 kSndSetSeVol = 0x800770CCu;            // sndSystem::setSeVol(bool, float)
        static const u32 kCameraGetInstance = 0x8009BE74u;      // CameraController::getInstance
        static const u32 kCameraChangeInput = 0x8009C69Cu;      // CameraController::changeInput
        static const u32 kCameraRemoveQuake = 0x8009DD40u;      // cmRemoveQuake(int)
        static const u32 kMuSelchToGmKind = 0x800AF80Cu;        // muMenu::exchangeMuSelchkind2GmCharacterKind
        static const u32 kSetObjScale = 0x800B6E08u;            // MuObject::setScale
        static const u32 kMuMsgAttachMuObject = 0x800B8DECu;    // MuMsg::attachMuObject
        static const u32 kMuMsgPrintf = 0x800B9230u;            // MuMsg::printf
        static const u32 kMuMsgSetFontColor = 0x800B93A4u;      // MuMsg::setFontColor
        static const u32 kMuMsgSetAlignMode = 0x800B93C4u;      // MuMsg::setAlignMode
        static const u32 kMuMsgSetFontWidthModeProp = 0x800B940Cu; // MuMsg::setFontWidthModeProportional
        static const u32 kMuMsgSetFontType = 0x800B9488u;       // MuMsg::setFontType
        static const u32 kIfCloseTrainingMenu = 0x800DCE04u;    // IfMinigameTraining close menu
        static const u32 kCentreLoadModels = 0x800DD960u;       // IfCenter model table loader
        static const u32 kTimerSetup = 0x800DDB54u;             // IfCenter timer setup
        static const u32 kSetTime = 0x800DDCF8u;                // IfCenter setTime(centre, frames)
        static const u32 kIfCenterSetState = 0x800DE508u;       // IfCenter setState(centre, state)
        static const u32 kSetKumite = 0x800DF4ACu;              // IfCenter setKumite(centre, count)
        static const u32 kIfHudSetDamage = 0x800E14A4u;         // IfPlayer HUD damage setter
        static const u32 kIfTrainingSetCameraType = 0x8010535Cu;// IfMinigameTraining::setCameraType
        static const u32 kChanGetter = 0x801AFFDCu;             // nw4r::g3d::ResMatChan getter
        static const u32 kMatAccessCtor = 0x801B0520u;          // nw4r::g3d::ResMat accessor ctor
        static const u32 kScnMdlConstruct = 0x801B4AF4u;        // nw4r::g3d::ScnMdl::Construct
        static const u32 kSndBasicSetVolume = 0x801BD368u;      // nw4r::snd::BasicSound::SetVolume
        static const u32 kSndBasicSetPitch = 0x801BD40Cu;       // nw4r::snd::BasicSound::SetPitch
        static const u32 kSndBasicSetAutoStop = 0x801BCAD8u;    // nw4r::snd::BasicSound::SetAutoStopCounter
        static const u32 kSndBasicSetFxSend = 0x801BD4A4u;      // nw4r::snd::BasicSound::SetFxSend
        static const u32 kGxInitTexObj = 0x801F28F0u;
        static const u32 kDvdConvertPathToEntrynum = 0x801F5F08u;
        static const u32 kDvdFastOpen = 0x801F6210u;
        static const u32 kDvdClose = 0x801F6524u;
        static const u32 kDvdReadPrio = 0x801F67F0u;
        static const u32 kCxUncompressLz = 0x80206018u;         // CXUncompressLZ
        static const u32 kDefaultPadLayout = 0x80406938u;       // default 45 B ipPadConfig layout table
        static const u32 kKumiteTable = 0x80408658u;            // InfKumite0000/0001_TopN model table
        static const u32 kDisplayFont = 0x80497DA4u;            // Brawl 32px chunky display font
        static const u32 kSystemFont = 0x80497E44u;             // Brawl 24px resident system font
        static const u32 kCharWriterTexCache = 0x80497EC8u;     // ms::CharWriter loaded GXTexMapID cache
        static const u32 kShutdownMgr = 0x80495390u;            // g_gfShutdownManager (power/reset/menu flags)
        static const u32 kGrCollisionList = 0x8049E57Cu;        // g_grCollisionList
        static const u32 kNw4rEfStrategies = 0x804A3E90u;       // nw4r::ef draw strategies (savestate exclude)
        static const u32 kPadRawSiButtons = 0x804DE4B0u;        // raw SI GC status (4 x 8 B, +0 u16 < 0x2000; pre-Hold-Pause)
        static const u32 kObjSerialCounter = 0x8059C668u;       // global object serial counter
        static const u32 kLibcRandSeed = 0x8059FF58u;           // libc rand() seed
        static const u32 kSceneRootPtr = 0x8059FF80u;           // gfSceneRoot*
        static const u32 kGfAppPtr = 0x8059FFACu;               // gfApplication*
        static const u32 kPadSystemPtr = 0x805A0040u;           // gfPadSystem*
        static const u32 kTaskSchedulerPtr = 0x805A0068u;       // gfTaskScheduler*
        static const u32 kHomeMenuPtr = 0x805A0090u;            // g_gfHomeMenu*
        static const u32 kRngSeed = 0x805A00BCu;                // Brawl global RNG seed (g_mtRand)
        static const u32 kIpPadConfigPtr = 0x805A00C8u;         // ipPadConfig* singleton (-0x4358(r13))
        static const u32 kIpSwitchPtr = 0x805A00D0u;            // g_ipSwitch*
        static const u32 kGameGlobalPtr = 0x805A00E0u;          // g_GameGlobal*
        static const u32 kEcMgrPtr = 0x805A0148u;               // g_ecMgr*
        static const u32 kSndSystemPtr = 0x805A01D0u;           // g_sndSystem*
        static const u32 kIfMngrPtr = 0x805A02D0u;              // g_IfMngr*
        static const u32 kRngOtherSeed = 0x805A0424u;           // g_mtRandOther seed
        static const u32 kFbSlotBookkeeping = 0x805B5034u;      // frame buffer slot bookkeeping (savestate exclude)
        static const u32 kPadConfigAddr = 0x805B7480u;          // g_PadConfig base
        static const u32 kThreadStackBottom = 0x805B7660u;      // OSThread stack bottom (savestate exclude)
        static const u32 kPadThreadAddr = 0x805BA108u;          // Brawl pad OSThread
        static const u32 kPadGcBuffers = 0x805BAD00u;           // 4 x 64 B GC gfPadStatus slots
        static const u32 kPadWiiBuffers = 0x805BAE00u;          // 4 x 64 B Wii gfPadStatus slots
        static const u32 kPadSysBuffers = 0x805BAF04u;          // 8 x 64 B m_systemPads (read by ButtonPresses.asm:40)
        static const u32 kGxFifoTail = 0x80611F40u;             // GX FIFO ring tail (savestate exclude)
        static const u32 kFtEntryEntriesPtr = 0x80624780u;      // ftEntryManager entries array pointer
        static const u32 kFtEntryCountAddr = 0x80624784u;       // ftEntryManager entry count
        static const u32 kGameFrameBase = 0x901812A0u;          // g_GameFrame struct base (24 B)
        static const u32 kGameFrameCounter = 0x901812A4u;       // g_GameFrame + 0x4 (GameGlobal heap)
        static const u32 kGameFrameDelta = 0x901812ACu;         // g_GameFrame + 0xC (frameDelta float)
        static const u32 kGameFramePersist = 0x901812B4u;       // g_GameFrame + 0x14 (persistentFrameCounter)
    }

    // Permanent inline hook sites and reversible Training patch sites (RSBE01 rev 2).
    namespace hooks {
        static const u32 kRenderSite = 0x8001792Cu;         // end of gfApplication frame render
        static const u32 kPadsSystemSite = 0x8002A274u;     // gfPadSystem::updateSystem
        static const u32 kPadsGameSite = 0x8002A7A8u;       // gfPadSystem::updateGame
        static const u32 kSeqChangeSite = 0x8002D0A4u;      // gfSceneManager::changeNextScene sequence exit/swap
        static const u32 kSceneStartSite = 0x8002D248u;     // gfSceneManager::process start()
        static const u32 kSceneExitSite = 0x8002D288u;      // gfSceneManager::process exit()
        static const u32 kPadsFighterSite = 0x8004AA70u;    // ipSwitch::update
        static const u32 kBootTargetSite = 0x806DD600u;     // sqBoot::setNext (sora_scene)
        static const u32 kFighterInputSite = 0x80764E9Cu;   // soControllerImpl::update (sora_melee)
        static const u32 kFighterCursorSite = 0x8083ABDCu;  // Fighter::processFixCamera (sora_melee)
        static const u32 kDrillSwapGuard = 0x80946348u;     // stLoaderPlayer::processBegin (sora_melee)
        static const u32 kReadyGoSite0 = 0x8095117Cu;       // stOperatorReadyGo BGM skip
        static const u32 kReadyGoSite1 = 0x80951238u;       // stOperatorReadyGo VO/lockout skip
        static const u32 kReadyGoSite2 = 0x8095136Cu;       // stOperatorReadyGo chime/finalize skip
        static const u32 kTrainingDamageSite0 = 0x80962594u;// stOperatorInfoTraining setDamage
        static const u32 kTrainingDamageSite1 = 0x809625BCu;// stOperatorInfoTraining setStartDamage
        static const u32 kTrainingDamageHud = 0x809625ECu;  // stOperatorInfoTraining HUD damage
        static const u32 kTrainingReassign = 0x80962D0Cu;   // stOperatorInfoTraining controller reassign
    }

    // Stock Brawl REL module IDs, default bases, and symbols (RSBE01 rev 2).
    namespace rel {
        static const u32 kModSoraScene = 1u;
        static const u32 kModSoraMenuSelChar = 10u;
        static const u32 kModSoraMelee = 27u;
        static const u32 kModFtKirby = 96u;
        static const u32 kSoraMenuSelCharText = 0x806828C4u;     // mod 10 (sora_menu_sel_char) .text base
        static const u32 kSelCharRosterAt = 0x80683170u;         // sora_menu_sel_char roster copy hook
        static const u32 kSelCharRosterCtx = 0x8068317Cu;        // sora_menu_sel_char roster count store
        static const u32 kSelCharOneAreaAt = 0x806834D0u;        // sora_menu_sel_char Training area count li r0,2
        static const u32 kSelCharOneAreaCtx = 0x806834DCu;       // sora_menu_sel_char Training area count stw
        static const u32 kSelCharPadRandomCtx = 0x806892B8u;     // sora_menu_sel_char pad-leaving random guard
        static const u32 kSelCharPadRandomAt = 0x806892BCu;      // sora_menu_sel_char pad-leaving random branch
        static const u32 kSelCharHoverCtx = 0x806895E4u;         // sora_menu_sel_char moveCoin off-grid sentinel
        static const u32 kSelCharHoverAt = 0x806895E8u;          // sora_menu_sel_char moveCoin hover hook
        static const u32 kSelCharRecallCtx = 0x80689DD4u;        // sora_menu_sel_char B coin recall load
        static const u32 kSelCharRecallAt = 0x80689DD8u;         // sora_menu_sel_char B coin recall compare
        static const u32 kSelCharDropCtx = 0x8068AE18u;          // sora_menu_sel_char A coin drop icon load
        static const u32 kSelCharDropAt = 0x8068AE1Cu;           // sora_menu_sel_char A coin drop compare
        static const u32 kSelCharLockAt = 0x8068AE7Cu;           // sora_menu_sel_char A coin pickup compare
        static const u32 kSelCharLockCtx = 0x8068AE80u;          // sora_menu_sel_char A coin pickup bne
        static const u32 kSelCharDropExit = 0x8068AF48u;         // sora_menu_sel_char A coin drop epilogue
        static const u32 kSelCharKindRandomCtx = 0x8068B810u;    // sora_menu_sel_char kind-button random guard
        static const u32 kSelCharKindRandomAt = 0x8068B814u;     // sora_menu_sel_char kind-button random branch
        static const u32 kSelCharPillScoreCtx = 0x8068DC00u;     // sora_menu_sel_char pill score mr r4,r31
        static const u32 kSelCharPillScoreAt = 0x8068DC04u;      // sora_menu_sel_char bl dispHighScore
        static const u32 kSelCharPillClearCtx = 0x8068DC10u;     // sora_menu_sel_char pill clear mr r4,r31
        static const u32 kSelCharPillClearAt = 0x8068DC14u;      // sora_menu_sel_char bl clearHighScore
        static const u32 kDispHighScore = 0x806927A0u;           // sora_menu_sel_char dispHighScore
        static const u32 kClearHighScore = 0x80692C48u;          // sora_menu_sel_char clearHighScore
        static const u32 kSelCharLayoutCounts = 0x806A0AFCu;     // sora_menu_sel_char roster layout counts
        static const u32 kSoraSceneText = 0x806BB554u;           // mod 1 (sora_scene) .text base
        static const u32 kSqVsMeleeSetup = 0x806DCE94u;          // sqVsMelee match setup helper (sora_scene)
        static const u32 kSqSpMeleeSetup = 0x806DEE98u;          // sqSpMelee match setup helper (sora_scene)
        static const u32 kSqTrainingLiR30 = 0x806F1550u;         // sqTraining::setNext li r30,1
        static const u32 kSqTrainingLiR14 = 0x806F1554u;         // sqTraining::setNext li r14,7
        static const u32 kSqTrainingLiR25 = 0x806F1568u;         // sqTraining::setNext li r25,4
        static const u32 kSqTrainingState3 = 0x806F15E0u;        // sqTraining::setNext state 3 handler
        static const u32 kSqTrainingNextState4 = 0x806F1620u;    // sqTraining::setNext store next state 4
        static const u32 kSqTrainingState4 = 0x806F1628u;        // sqTraining::setNext state 4 handler
        static const u32 kSqTrainingState6 = 0x806F167Cu;        // sqTraining::setNext state 6 handler
        static const u32 kSqTrainingState6Cmp = 0x806F1680u;     // sqTraining::setNext state 6 cmpwi r0,2
        static const u32 kSqTrainingNextState1 = 0x806F16C0u;    // sqTraining::setNext store next state 1
        static const u32 kSqTrainingMrR3R15 = 0x806F16C4u;       // sqTraining::setNext mr r3,r15
        static const u32 kSqTrainingNextState7 = 0x806F16C8u;    // sqTraining::setNext store next state 7
        static const u32 kSqTrainingStbR22 = 0x806F16CCu;        // sqTraining::setNext stb r22,0x10(r15)
        static const u32 kSqTrainingBlSetup = 0x806F16D0u;       // sqTraining::setNext bl setupTraining
        static const u32 kSqTrainingJmpState3 = 0x807038C0u;     // sqTraining::setNext jump table state 3
        static const u32 kSqTrainingJmpState4 = 0x807038C4u;     // sqTraining::setNext jump table state 4
        static const u32 kSqTrainingJmpState6 = 0x807038CCu;     // sqTraining::setNext jump table state 6
        static const u32 kSoraMeleeText = 0x8070AA14u;           // mod 27 (sora_melee) .text base (sec 1)
        static const u32 kSoraMeleeData = 0x80ADEEA0u;           // mod 27 (sora_melee) .data base (sec 5)
        static const u32 kSoraMeleeBss = 0x80B84DC0u;            // mod 27 (sora_melee) .bss base (sec 6)
        static const u32 kSoraMeleeEnd = 0x80A00000u;            // sora_melee .text upper search bound
        static const u32 kStageObjectProcessAnim = 0x8070F444u;  // StageObject::processAnim
        static const u32 kSoCollisionGetShape = 0x80740A3Cu;     // soCollision::getShape
        static const u32 kCollCatchRenderDebug = 0x80756A48u;    // soCollisionCatchModuleImpl::renderDebug
        static const u32 kCollSearchRenderDebug = 0x807597DCu;   // soCollisionSearchModuleImpl::renderDebug
        static const u32 kSoAreaSetup = 0x807AE3F8u;             // soAreaModuleImpl::setup
        static const u32 kFtManagerIsReadyKirbyCopyResource = 0x80814624u; // ftManager::isReadyKirbyCopyResource
        static const u32 kFtManagerIsProcessTechnique = 0x80814D70u; // ftManager::isProcessTechnique
        static const u32 kFighterStandby = 0x8083798Cu;              // Fighter::standby(bool)
        static const u32 kFtKirbySetupCopyOff = 0x0D3E8u;            // ft_kirby.rel sec[1] ftKirby::setupCopy
        static const u32 kFtKirbyCancelCopyOff = 0x0D5C4u;           // ft_kirby.rel sec[1] ftKirby::cancelCopy
        static const u32 kClearPattern = 0x808E01E4u;                // ftLogPatternModule::clearPattern
        static const u32 kAiInputReset = 0x80905768u;            // aiInput::reset (clears aiAct/target/pos history)
        static const u32 kStMeleeCtorSite = 0x809435F0u;         // stMelee::__ct (stage creation RNG re-seed hook)
        static const u32 kOnStageFileLoadSite = 0x80949C20u;     // stLoaderStage::loadFile (substage/STEX pin hook)
        static const u32 kClCapsuleVtable = 0x80ADEEE8u;         // clCapsule vtable
        static const u32 kHitModuleVtable = 0x80AE2B60u;         // soCollisionHitModuleImpl vtable
        static const u32 kShieldModuleVtable = 0x80AE31C0u;      // soCollisionShieldModuleImpl vtable
        static const u32 kSoControllerImplVtable = 0x80AE4EF0u;  // soControllerImpl vtable
        static const u32 kTeamNullVtable = 0x80AE8DE8u;          // soTeamNull vtable
        static const u32 kFtTeamIndVtable = 0x80B09A30u;         // ftTeamIndirect vtable
        static const u32 kFtTeamVtable = 0x80B09A90u;            // ftTeam vtable
        static const u32 kOliArrayListVptr = 0x80B19960u;        // PikminManager soArrayList vptr
        static const u32 kTeamImplVtable = 0x80B25408u;          // soTeamImpl vtable (sora_melee)
        static const u32 kInfoTrainingStateWords = 0x80B32158u;  // StOperatorInfoTraining state word table
        static const u32 kInfoTrainingVtable = 0x80B321A8u;      // StOperatorInfoTraining vtable
        static const u32 kFtCommonParamBase = 0x80B851BCu;       // ftCommonParam float table base
        static const u32 kDiEnv0 = 0x80B88350u;                  // ftCommonParam DI/knockback env floats
        static const u32 kDiEnv1 = 0x80B88354u;
        static const u32 kDiEnv2 = 0x80B88358u;
        static const u32 kDiEnv3 = 0x80B88534u;
        static const u32 kDiEnv4 = 0x80B8850Cu;
        static const u32 kDiEnv5 = 0x80B88510u;
        static const u32 kDiEnv6 = 0x80B88530u;
        static const u32 kStStagePtr = 0x80B8A428u;              // active stMelee* pointer (start_pos at +0x1B4)
    }

    // Project+ 3.2.1 codeset hooks, scratch buffers, and data addresses.
    namespace pplus {
        // Code Menu (Source/CodeMenu/CodeMenu.asm + /menu3/data.cmnu).
        static const u32 kCodeMenuHook = 0x80017928u;
        static const u32 kCodeMenuBase = 0x804E0000u;
        static const u32 kCodeMenuSlotColourLines = 0x804E02F4u; // 4 u32 ptrs to Player 1..4 slot color lines
        static const u32 kCodeMenuRootDefault = 0x804E07D8u;
        static const u32 kCodeMenuRootMin = 0x804E0040u;
        static const u32 kCodeMenuRootMax = 0x804E1000u;
        static const u32 kCodeMenuActivationDefault = 0x804E0C24u;
        static const u32 kCodeMenuScanEnd = 0x804E3000u;

        // MultiGCT, Netplay, and Replay mode state.
        static const u32 kMultiGctHook = 0x8002D500u;
        static const u32 kMultiGctFilenamePtr = 0x80550000u; // "BOOST.GCT" vs "NETBOOST.GCT"
        static const u32 kNetplayVsyncAddr = 0x80023B88u;    // Extras/Netplay.asm (NOP = 0x60000000)
        static const u32 kReplaysHook = 0x8004ACC8u;         // LegacyTE/Replays.asm C2 hook
        static const u32 kReplayModeAddr = 0x805BBFC0u;      // ipKeyRecorder::m_mode (1 = viewing replay)

        // Stage ASL, MusicSelect, and 50CC StockResource.
        static const u32 kAslHelperHook = 0x800B9E98u;
        static const u32 kAslButtons = 0x800B9EA2u;          // LegacyTE/ASLHelper.asm ASL_BUTTON (in .text)
        static const u32 kMusicSelectHook = 0x806F15ACu;
        static const u32 kMusicSelectStep = 0x80002810u;     // Community/MusicSelect.asm
        static const u32 kStageFilesHook = 0x8094A0F8u;
        static const u32 kStageFilesReadyGoPatch = 0x80951408u;
        static const u32 kStageFilesFn = 0x8053E000u;        // Project+/StageFiles.asm stage ASL lookup
        static const u32 kStexStage = 0x8053EF80u;           // STEX loaded stage id (u16 BE)
        static const u32 kStexPicked = 0x8053EF82u;          // STEX selected substage byte
        static const u32 kStageFilesAltReset = 0x8053EFB8u;  // StageFiles.asm matched alt stage reset (-1)
        static const u32 kMatchedAltStage = 0x8053EFBAu;     // Project+/StageFiles.asm matched ASL copy
        static const u32 kStexMagicAddr = 0x8053F000u;       // STEX header / Replays.asm 'R' flag at +3
        static const u32 kStock50ccHook = 0x800E6998u;
        static const u32 kStock50ccHandle = 0x8053EEC0u;     // LegacyTE/50CC.ASM stockResourcePointer
        static const u32 kAllStarCharTable = 0x80588000u;    // All-Star Versus character table (4 * 0xA0)
        static const u32 kAllStarStockTable = 0x80588300u;   // All-Star Versus stock table (4 * 0x70)
        static const u32 kAltCostumeWords = 0x901C4618u;     // LegacyTE/AltCostume.asm per-port alt words (stride 0x5C)

        // Savestate P+ scratch, exclusions, TRISS, FPC/RSBE, and AIS.
        static const u32 kFpcHook = 0x8001BF38u;             // Project+/FilePatchCode.asm
        static const u32 kFpcSdReadLenHook = 0x8001CCB8u;    // FilePatchCode.asm ReadSD length fix
        static const u32 kFpcSdReadDstHook = 0x8001CD0Cu;    // FilePatchCode.asm ReadSD dest addr fix
        static const u32 kRsbeHook = 0x801C81B8u;            // ReplacementSoundbankEngine.asm
        static const u32 kHoldStartHook = 0x801E6D24u;       // RSBE01.TXT hold-to-pause
        static const u32 kHoldStartScratch = 0x80584080u;
        static const u32 kIdleAudioScratch = 0x805A7400u;    // ProjectM/IdleAudioFade.asm span
        static const u32 kFpcRsbeExclude = 0x805A7450u;      // FPC + RSBE streaming state (len 0x900)
        static const u32 kSdhcFlagExclude = 0x805A9350u;     // FPC SDHC/SDXC/SDUC flag (len 0x4)
        static const u32 kTrissHook = 0x807824CCu;           // Project+/CustomRequirements.asm
        static const u32 kTrissSkipBranch = 0x807824D0u;     // op b 0x8 (0x48000008)
        static const u32 kTrissCodeWord = 0x807824D4u;       // TRISS data word in sora_melee .text
        static const u32 kAisAllocHook = 0x80585540u;        // Project+/Memory.asm LA_region allocator
        static const u32 kAisAccessorHook = 0x808152E4u;     // Project+/Memory.asm Character ID Fix
        static const u32 kLaRegion = 0x935F0000u;            // Project+/Memory.asm LA_region
        static const u32 kAisTag = 0x0000502Bu;              // "P+" tag at extraInfo + 0x00

        // Debug draw, hitboxes, hurtboxes, shields, and ECB patches.
        static const u32 kDebugDataReady = 0x805483FFu;      // Debug/renderDebug.asm /menu3/data.debug ready
        static const u32 kDrawCollisionList = 0x80541F90u;
        static const u32 kDrawBubbleTrampoline = 0x80541FA0u;
        static const u32 kAttackRenderDebug = 0x8074BDB0u;
        static const u32 kHitRenderDebug = 0x80750F58u;
        static const u32 kShieldColorHook = 0x807513F4u;
        static const u32 kEcbPatch1 = 0x80137850u;
        static const u32 kEcbPatch2 = 0x80137860u;

        // CSS costume and AltCostume tables.
        static const u32 kAltCostumeCheck = 0x800AF8D0u;
        static const u32 kAltCostumeLoad = 0x800AF93Cu;
        static const u32 kCssCostumeTable = 0x80585B00u;
        static const u32 kFighterCostumeLoader = 0x8084CF38u;
    }
}
}
