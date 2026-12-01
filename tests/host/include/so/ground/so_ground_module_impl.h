#pragma once

#include <types.h>

#ifndef TM_HOST_VEC2F_DEFINED
#define TM_HOST_VEC2F_DEFINED
struct Vec2f {
    float m_x;
    float m_y;
};
#endif

namespace grCollStatus {
    enum TouchMask {
        TOUCH_MASK_DOWN = 1 << 0,
        TOUCH_MASK_UP = 1 << 1,
        TOUCH_MASK_LEFT = 1 << 2,
        TOUCH_MASK_RIGHT = 1 << 3
    };
}

class soGroundModule {
public:
    Vec2f getDownPos(u32 = 0) const
    {
        return m_downPos;
    }
    Vec2f getDownMovementSpeed(u32 = 0) const
    {
        return m_downMovementSpeed;
    }
    bool isTouch(u32 mask, u32 = 0) const
    {
        return (m_touchMask & mask) != 0;
    }
    u32 getDownLineId(u32 = 0) const { return m_downLineId; }
    u32 getUpLineId(u32 = 0) const { return m_upLineId; }
    u32 getLeftLineId(u32 = 0) const { return m_leftLineId; }
    u32 getRightLineId(u32 = 0) const { return m_rightLineId; }

    Vec2f m_downPos;
    Vec2f m_downMovementSpeed;
    u32 m_touchMask;
    u32 m_downLineId;
    u32 m_upLineId;
    u32 m_leftLineId;
    u32 m_rightLineId;
};
