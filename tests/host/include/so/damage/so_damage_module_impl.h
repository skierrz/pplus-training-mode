#pragma once

#include <types.h>

// Host stand-in for Brawl's soDamageModule / soDamageLog / soDamageAttackerInfo.
struct soDamageLog {
    int m_attackerTaskId;
};

struct soDamageAttackerInfo {
    int m_directTaskId;
    int m_indirectTaskId;
    int m_indirectEntryId;
};

class soDamageModule {
public:
    soDamageLog* m_log;
    soDamageAttackerInfo* m_attackerInfo;

    soDamageModule() : m_log(NULL), m_attackerInfo(NULL)
    {
    }
    virtual ~soDamageModule()
    {
    }
    virtual soDamageLog* getDamageLog()
    {
        return m_log;
    }
    virtual soDamageAttackerInfo* getAttackerInfo()
    {
        return m_attackerInfo;
    }
};
