#pragma once

#include "shared/interface.h"
#include "shared/version.h"

// The stub's settings block: iface::kSettingsBlockSize bytes the resident
// part keeps from boot (all zero) until the game is switched off. The match
// module and the menu module are loaded and unloaded many times in between;
// what they must remember lives here. This is the one map of who owns which
// bytes; each owner's header takes its offset from here and checks that it
// fits in its range.
//
//   0   .. 768  the lab's settings        main::Settings      (main/settings.h)
//   768 .. 784  the settings file's state storage::State      (main/storage/block.h)
//   784 .. 832  a recording to import     storage::Handoff    (main/storage/block.h)
//   832 .. 960  the menu session          drills::Session     (shared/drill_session.h)
//   960 .. 1024 external replay mailbox   replay::ExternalReplayBridge (shared/replay_bridge.h)
namespace tm {
namespace block {
    enum {
        kSize = iface::kSettingsBlockSize,
        kSettings = 0,
        kSettingsEnd = 768,
        kStorageState = 768,
        kStorageStateEnd = 784,
        kStorageHandoff = 784,
        kStorageHandoffEnd = 832,
        kDrillSession = 832,
        kDrillSessionEnd = 960,
        kReplayBridge = 960,
        kReplayBridgeEnd = kSize,
        // Mirrored from main::Settings so the stub can read opt-in toggles
        // from its resident settings block without depending on main/settings.h.
        kSettingsMagic = 0x544D5354, // "TMST"
        kSettingsVersion = 2,
        kSettingsSize = 712,
        kOfflineVersusOffset = 21,   // offsetof(main::Settings, general.offlineVersus)
        kReplayTakeoverOffset = 35,  // offsetof(main::Settings, controls.replayTakeover)
        kHideShortReplaysOffset = 38 // offsetof(main::Settings, controls.hideShortReplays)
    };
    TM_STATIC_ASSERT(kSettings == 0 && kSettingsEnd == kStorageState && kStorageStateEnd == kStorageHandoff
                         && kStorageHandoffEnd == kDrillSession && kDrillSessionEnd == kReplayBridge
                         && kReplayBridgeEnd == kSize,
                     tm_block_partition_exact);
}
}
