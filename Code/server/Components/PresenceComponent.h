#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/ActorPresence.h>

//! Which games have this character loaded, from each game's latest report (RequestActorPresence).
struct PresenceComponent
{
    struct Seen
    {
        uint32_t PlayerId{};
        ActorPresenceKind Kind{ActorPresenceKind::Own};
        bool Dead{};
        std::chrono::steady_clock::time_point At{};
        //! What that game shows of it, at SampleTick on the server's clock; compared only when Measured (DriftService).
        bool Measured{};
        glm::vec3 Position{};
        float Health{};
        uint64_t SampleTick{};
        //! Where that game showed it at its report before, and when: how fast it moves there.
        glm::vec3 PreviousPosition{};
        uint64_t PreviousTick{};
    };

    //! A game reports every 2 s, so a report older than this means it no longer has the character.
    static constexpr std::chrono::seconds kFresh{5};

    TiltedPhoques::Vector<Seen> SeenBy{};

    //! Whom its owner's game last reported it fighting (a server id, 0 for nobody), and when.
    //! Kept apart from SeenBy, which loses the owner's entry as soon as it lets the character go.
    uint32_t CombatTarget{};
    std::chrono::steady_clock::time_point CombatTargetAt{};
};
