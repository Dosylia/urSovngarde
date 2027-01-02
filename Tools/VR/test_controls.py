"""What a key does on the controllers (controls.py)."""
import unittest

import controls


def seen():
    """A frame as DevBench observes it with the controllers switched off."""
    return {'seq': 7, 'tMs': 0, 'hmd': {'matrix': [0] * 12}, 'left': {'matrix': [0] * 12}, 'right': {'matrix': [0] * 12, 'controller': {'packetNumber': 40, 'axes': [[0.0, 0.0]] * 5}}}


def hold(x, until, pressed=0):
    """A path that holds the right hand at x with these buttons for that long, a frame each 20 ms."""
    frames = []
    for time in range(0, until + 1, controls.STEP):
        frame = dict(controls.resting_frame(seen()), tMs=time)
        frame['right']['matrix'][3] = x
        frame['right']['controller']['pressed'] = pressed
        frames.append(frame)
    return frames


class PathWithControl(unittest.TestCase):
    def test_walks_for_that_long_with_the_hands_at_rest(self):
        frames = controls.path_with_control(seen(), [], 0, 'w', 100)
        pushed = [frame['tMs'] for frame in frames if frame['left']['controller']['axes'][0] == [0.0, 1.0]]
        self.assertEqual(pushed, [0, 20, 40, 60, 80])
        self.assertTrue(all(frame['right']['matrix'] == controls.AT_REST['right'] for frame in frames))
        self.assertEqual(frames[-1]['tMs'], 100 + controls.HANDS_STAY)
        self.assertEqual(frames[-1]['left']['controller']['touched'], 0)

    def test_hands_go_on_with_the_path_they_are_on(self):
        running = hold(0.7, 400, pressed=4)
        frames = controls.path_with_control(seen(), running, 100, 'w', 100)
        self.assertTrue(all(frame['right']['matrix'][3] == 0.7 and frame['right']['controller']['pressed'] == 4 for frame in frames))
        self.assertEqual(frames[-1]['tMs'], 300)

    def test_a_moving_hand_keeps_moving(self):
        running = hold(0.0, 200)
        for number, frame in enumerate(running):
            frame['right']['matrix'][3] = number
        frames = controls.path_with_control(seen(), running, 40, 'w', 60)
        self.assertEqual([frame['right']['matrix'][3] for frame in frames], [2, 3, 4, 5, 6, 7, 8, 9, 10])
        self.assertEqual([frame['tMs'] for frame in frames], [0, 20, 40, 60, 80, 100, 120, 140, 160])

    def test_a_path_that_ended_leaves_the_hands_at_rest(self):
        frames = controls.path_with_control(seen(), hold(0.7, 100), 500, 'e', 40)
        self.assertEqual(frames[0]['right']['matrix'], controls.AT_REST['right'])

    def test_trigger_is_pulled_then_let_go(self):
        frames = controls.path_with_control(seen(), [], 0, 'e', 40)
        self.assertEqual([frame['right']['controller']['pressed'] for frame in frames], [controls.TRIGGER_BIT, controls.TRIGGER_BIT, 0, 0])

    def test_every_packet_is_newer_than_the_last(self):
        frames = controls.path_with_control(seen(), hold(0.7, 400), 100, 'w', 100)
        packets = [frame['right']['controller']['packetNumber'] for frame in frames]
        self.assertEqual(packets, sorted(set(packets)))
        self.assertGreater(packets[0], 40)


if __name__ == '__main__':
    unittest.main()
