#pragma once

struct Actor;
struct TESForm;

/**
 * One line an NPC says: its record, and the response being spoken.
 * A save stores it with the NPC, and the load looks the records up by id.
 * Layout read from the VR game's constructor (0x140572fd0) and its load function (0x1405736e0).
 */
struct DialogueItem
{
    volatile long refCount;
    int32_t pad4;
    void* responses[2];
    void* currentResponse; // Points into the list of responses; null once the line is over.
    TESForm* topicInfo;    // TESTopicInfo, the record of the line.
    TESForm* topic;
    TESForm* quest;
    Actor* speaker;
    void* unk40;
};

static_assert(offsetof(DialogueItem, currentResponse) == 0x18);
static_assert(offsetof(DialogueItem, topicInfo) == 0x20);
static_assert(offsetof(DialogueItem, speaker) == 0x38);
static_assert(sizeof(DialogueItem) == 0x48);
