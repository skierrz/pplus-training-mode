#pragma once

#include <so/controller/so_controller_impl.h>
#include <types.h>

class soControllerModule {
public:
    soController* getController() const
    {
        return m_controller;
    }
    float getClatterTime(u32) const
    {
        return m_clatterTime;
    }
    u8 getFlickX() const { return m_flickX; }
    u8 getFlickY() const { return m_flickY; }
    u8 getFlickNoResetX() const { return m_flickNoResetX; }
    u8 getFlickNoResetY() const { return m_flickNoResetY; }
    soController* m_controller;
    float m_clatterTime;
    u8 m_flickX;
    u8 m_flickY;
    u8 m_flickNoResetX;
    u8 m_flickNoResetY;
};
