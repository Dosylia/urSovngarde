#include "RecordingChunks.h"

#include <cstdio>

namespace RecordingChunks
{
/**
 * The name of the piece that started at a local time, without its folder or the per-character suffix.
 *
 * @param acStart The local time the piece started.
 * @return "session-YYYY-MM-DD-HHMMSS".
 */
std::string ChunkName(const std::tm& acStart)
{
    char name[40]{};
    std::snprintf(name, sizeof(name), "session-%04d-%02d-%02d-%02d%02d%02d", acStart.tm_year + 1900, acStart.tm_mon + 1, acStart.tm_mday, acStart.tm_hour, acStart.tm_min,
                  acStart.tm_sec);
    return name;
}
} // namespace RecordingChunks
