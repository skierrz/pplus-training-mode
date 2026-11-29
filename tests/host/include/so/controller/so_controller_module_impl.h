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
    soController* m_controller;
    float m_clatterTime;
};
