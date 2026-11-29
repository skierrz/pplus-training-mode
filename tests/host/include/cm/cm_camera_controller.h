#pragma once

#include <types.h>

class CameraController {
public:
    static CameraController* getInstance();
    u8 raw[0x180];
};
