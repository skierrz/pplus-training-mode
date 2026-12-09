#pragma once

// Stand-in (PC build) for Brawl's gfSceneManager.
class gfScene;

class gfSequence {
public:
    const char* m_sequenceName;
};

class gfSceneManager {
public:
    gfScene* m_nextScene;
    void* m_currentSequence;
    gfSequence* m_nextSequence;
    gfSequence* m_sequences[50];
    int m_sequenceCount;
    int processStep;
    int unk1;

    static gfSceneManager* getInstance();
};
