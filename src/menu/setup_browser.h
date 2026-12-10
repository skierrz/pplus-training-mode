#pragma once

#include <types.h>

// Saved Lab Setups browser (.tmr), opened from Boot Mode Select: lists
// exported SD setups newest first, ten per page. A loads (starts the setup's
// match and hands off the file to the match module), and B returns to Mode Select.
namespace tm {
namespace menu {
namespace setupBrowser {
    struct Input {
        u32 held;
        u32 pressed;
        s8 stickX, stickY;
        u32 controllerType;
    };

    void attach();
    // Waits for a request in flight and frees what it holds.
    void detach();

    // Lists the folder (a synchronous FA listing) and starts reading headers.
    void open(int port, u32 controllerType = 0);
    void setControllerType(u32 controllerType);
    bool isOpen();
    bool pendingStart();
    // One pass of input while open, for `port`. `starting` turns true once a match was started.
    void step(int port, const Input& in, bool& starting);
    // Every rendered frame: the requests in flight.
    void update();
    // Inside a gfx::begin()/end() pass.
    void draw();
}
}
}
