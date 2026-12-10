#pragma once

#include <chrono>
#include <ctime>
#include <string>

/**
 * The names of a long recording's pieces: a recorder saves what it has every so often, so a session that ends
 * suddenly loses only the last piece, and each piece is named by when it started so none overwrites another.
 */
namespace RecordingChunks
{
/**
 * The name of the piece that started at a local time, without its folder or the per-character suffix.
 *
 * @param acStart The local time the piece started.
 * @return "session-YYYY-MM-DD-HHMMSS".
 */
std::string ChunkName(const std::tm& acStart);

/**
 * A moment as this PC's local calendar time, the same on Windows and Linux.
 *
 * @param aWhen The moment.
 * @return Its local date and time.
 */
std::tm ToLocalTime(std::chrono::system_clock::time_point aWhen) noexcept;
} // namespace RecordingChunks
