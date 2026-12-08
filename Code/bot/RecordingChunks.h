#pragma once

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
} // namespace RecordingChunks
