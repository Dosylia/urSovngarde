#pragma once

#include <EncodingPch.h>

#include <Structs/ActionEvent.h>
#include <Structs/ReferenceUpdate.h>

#include <cstdint>
#include <string>
#include <vector>

//! One piece of a captured movement stream, as the server relayed it, and when it arrived.
//! A movement update and a batch of actions (NotifyActionEvents) are separate entries, each at the time it arrived.
struct CapturedUpdate
{
    uint32_t AtMs{};
    bool HasUpdate{false};
    ReferenceUpdate Update{};
    TiltedPhoques::Vector<ActionEvent> Actions{};
    //! The captured actor died at that time; "replay npc" kills the NPC it plays on at the same moment.
    bool Died{false};
};

/**
 * A captured stream kept in a file, so a real player's movements recorded once can be replayed by any later script.
 * Action names are written as text: on the wire they are numbers from a string table that lasts one session only.
 */
namespace CaptureFile
{
/**
 * Write a captured stream to a file, replacing any file of that name.
 *
 * @param acPath Where to write it.
 * @param acCapture The stream, in the order it arrived.
 * @return True when the whole stream was written.
 */
bool Save(const std::string& acPath, const std::vector<CapturedUpdate>& acCapture) noexcept;

/**
 * Read a captured stream written by Save.
 *
 * @param acPath The file.
 * @param aOut Filled with the stream; left empty when the file is missing or not a capture.
 * @return True when the whole file was read.
 */
bool Load(const std::string& acPath, std::vector<CapturedUpdate>& aOut) noexcept;
} // namespace CaptureFile
