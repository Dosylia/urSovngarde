"""What a VR player's controllers do in place of a key: the stick pushed or the trigger pulled, while the headset and hands go on as they were.

The game takes it whatever window has the keyboard, so a test needs no window in front.
Frames are DevBench's (`input vrTrackedSet`): tMs, and for each device its place in the room, and for a controller its buttons and axes.
"""
import json

# The controller and what is done on it, for the keys a player without a keyboard has there: a stick pushed (right, ahead), or the trigger.
# In a menu the stick goes up and down the list, and the trigger picks.
CONTROLS = {'w': ('left', (0.0, 1.0)), 's': ('left', (0.0, -1.0)), 'a': ('left', (-1.0, 0.0)), 'd': ('left', (1.0, 0.0)),
            'up': ('left', (0.0, 1.0)), 'down': ('left', (0.0, -1.0)), 'e': ('right', 'trigger')}
# OpenVR's numbers of the stick and the trigger, as a bit of the buttons pressed or touched, and their axes.
STICK_BIT, TRIGGER_BIT, STICK_AXIS, TRIGGER_AXIS = 1 << 32, 1 << 33, 0, 1
# How far apart the frames of a path are, in milliseconds.
STEP = 20
# How long the hands stay where they are once every path has ended, in milliseconds: another path ends it.
HANDS_STAY = 60000
# Where the headset and hands are when no path has put them anywhere: a standing player looking ahead, the hands low at the sides.
AT_REST = {'hmd': [1, 0, 0, 0, 0, 1, 0, 1.6, 0, 0, 1, 0], 'left': [1, 0, 0, -0.25, 0, 1, 0, 1.0, 0, 0, 1, -0.1], 'right': [1, 0, 0, 0.25, 0, 1, 0, 1.0, 0, 0, 1, -0.1]}
DEVICE_INDEX = {'hmd': 0, 'left': 2, 'right': 3}


def resting_frame(seen):
    """
    Make a frame of a standing player who does nothing.

    @param seen A frame DevBench observed, for what else it has.
    @return The frame, every device valid and no button pressed.
    """
    frame = json.loads(json.dumps(seen))
    frame.pop('seq', None)
    for device, matrix in AT_REST.items():
        frame[device].update({'available': True, 'connected': True, 'valid': True, 'trackingResult': 200, 'matrix': list(matrix),
                              'velocity': [0.0, 0.0, 0.0], 'angularVelocity': [0.0, 0.0, 0.0]})
        if frame[device].get('index') is None:
            frame[device]['index'] = DEVICE_INDEX[device]
        if device != 'hmd':
            packet = (frame[device].get('controller') or {}).get('packetNumber', 1)
            frame[device]['controller'] = {'axes': [[0.0, 0.0] for _ in range(5)], 'packetNumber': packet, 'pressed': 0, 'touched': 0}
    return frame


def rest_of_path(path, elapsed):
    """
    Give what is left of a path that runs: the frame it is at now, and those still to come.

    @param path The frames of the path.
    @param elapsed How long it has run, in milliseconds.
    @return The frames, their times counted from now; none when the path has ended.
    """
    if not path or elapsed > path[-1]['tMs']:
        return []
    now = max((i for i, frame in enumerate(path) if frame['tMs'] <= elapsed), default=0)
    return [dict(frame, tMs=max(0, int(frame['tMs'] - elapsed))) for frame in path[now:]]


def add_control(frame, key):
    """
    Do on a frame's controller what a key does, besides what the hand does there already.

    @param frame The frame, changed.
    @param key One of CONTROLS.
    """
    hand, what = CONTROLS[key]
    controller = frame[hand]['controller']
    bit, axis, value = (TRIGGER_BIT, TRIGGER_AXIS, [1.0, 0.0]) if what == 'trigger' else (STICK_BIT, STICK_AXIS, list(what))
    controller['axes'][axis] = value
    controller['touched'] = controller.get('touched', 0) | bit
    if what == 'trigger':
        controller['pressed'] = controller.get('pressed', 0) | bit


def path_with_control(seen, running, elapsed, key, ms):
    """
    Make the path that does what a key does, while the headset and hands go on with the path they are on.

    @param seen A frame DevBench observed.
    @param running The frames of the path queued last, or none.
    @param elapsed How long that path has run, in milliseconds.
    @param key One of CONTROLS.
    @param ms For how long the control is held.
    @return The frames of the new path.
    """
    left = rest_of_path(running, elapsed) or [dict(resting_frame(seen), tMs=0)]
    frames, at = [], 0
    # The control is let go in the frame at ms.
    for time in [*range(0, ms, STEP), ms]:
        while at + 1 < len(left) and left[at + 1]['tMs'] <= time:
            at += 1
        frame = json.loads(json.dumps(left[at]))
        frame['tMs'] = time
        if time < ms:
            add_control(frame, key)
        frames.append(frame)
    # The rest of the running path goes on; once it has ended, its last frame holds.
    frames += json.loads(json.dumps(left[at + 1:]))
    if left[-1]['tMs'] <= ms:
        frames.append(dict(json.loads(json.dumps(frames[-1])), tMs=ms + HANDS_STAY))
    # The game takes a controller's state only when its packet number is new.
    for hand in ('left', 'right'):
        first = (seen[hand].get('controller') or {}).get('packetNumber', 1)
        for number, frame in enumerate(frames):
            frame[hand]['controller']['packetNumber'] = first + number + 1
    return frames
