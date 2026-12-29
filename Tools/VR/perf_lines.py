"""Reads the client's "Perf last 30 s" lines (World::ReportPerformance)."""
import re

_PERF = re.compile(r'Perf last \d+ s: \d+ frames, avg [\d.]+ ms \((?P<fps>\d+) fps\), p95 (?P<p95>[\d.]+) ms, p99 [\d.]+ ms, (?P<slow>\d+) frames over 50 ms; '
                   r'mod update avg (?P<update>[\d.]+) ms, max [\d.]+ ms, longest frame (?P<longest>[\d.]+) ms')
_BODIES = re.compile(r', VR pose ([\d.]+) ms/frame')


def read_perf(lines):
    """
    What each half minute of a client log was like.

    @param lines The log's lines.
    @return A list of dicts, one per half minute: 'fps', 'p95' and 'longest' (a frame, in ms), 'slow' (frames over 50 ms),
            and 'mod', what the mod took of a frame in ms: its update, and the other players' bodies, which it places after it.
    """
    found = []
    for line in lines:
        match = _PERF.search(line)
        if match:
            bodies = _BODIES.search(line)
            found.append({'fps': int(match['fps']), 'p95': float(match['p95']), 'longest': float(match['longest']), 'slow': int(match['slow']),
                          'mod': round(float(match['update']) + (float(bodies.group(1)) if bodies else 0.0), 2)})
    return found
