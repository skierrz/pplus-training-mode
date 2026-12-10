#pragma once

#include "stub/hook.h"

namespace tm {
namespace stub {
    // gfSceneManager::process start()/exit() and changeNextScene() hooks.
    extern const hook::Site kExitSite;
    extern const hook::Site kSeqChangeSite;
    extern const hook::Site kStartSite;
    void sceneExitEntry();
    void seqChangeEntry();
    void sceneStartEntry();
}
}
