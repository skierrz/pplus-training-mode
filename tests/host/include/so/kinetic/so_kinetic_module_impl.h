#pragma once

#include <types.h>

#ifndef TM_HOST_VEC2F_DEFINED
#define TM_HOST_VEC2F_DEFINED
struct Vec2f {
    float m_x;
    float m_y;
};
#endif

class soKineticEnergy {
public:
    enum AttributeFlag {
        Attribute_None = 0,
        Attribute_Self = 1,
        Attribute_Knockback = 2,
        ATTRIBUTE_MASK_GROUND = 8
    };
};

class soKineticModule {
public:
    Vec2f getSumSpeed(soKineticEnergy::AttributeFlag attr) const
    {
        if (attr == soKineticEnergy::Attribute_Knockback)
        {
            return m_kbSpeed;
        }
        if (attr == soKineticEnergy::ATTRIBUTE_MASK_GROUND)
        {
            return m_groundSpeed;
        }
        return m_selfSpeed;
    }
    Vec2f m_selfSpeed;
    Vec2f m_kbSpeed;
    Vec2f m_groundSpeed;
};
