import unittest
from unittest.mock import call, patch

import television as tv


class HomeRoundTrip(unittest.TestCase):
    home = 'com.google.android.tvlauncher/.MainActivity'
    game = tv.PACKAGE + '/.GameActivity'
    pid = call('shell', 'pidof', '-s', tv.PACKAGE, check=False)
    window = call('shell', 'dumpsys', 'window', 'displays')
    start = call('shell', 'am', 'start', '-W', '-a', 'android.intent.action.MAIN',
                 '-c', 'android.intent.category.LEANBACK_LAUNCHER', '-n', game)

    @staticmethod
    def display(activity):
        return f'  mCurrentFocus=Window{{abc u0 {activity}}}\n'.encode()

    def test_waits_for_home_and_game_before_sampling_input(self):
        # CI acknowledged HOME with the game still focused, then briefly had no focus.
        replies = [self.home.encode(), b'3267', b'', self.display(self.game), b'mCurrentFocus=null',
                   self.display('com.google.android.tvlauncher/com.google.android.tvlauncher.MainActivity'),
                   b'Status: ok', self.display(self.home), self.display(tv.PACKAGE+'/.OtherActivity'),
                   self.display(self.game), b'3267']
        with patch.object(tv, 'adb', side_effect=replies) as adb, patch.object(tv.time, 'sleep'), \
                patch.object(tv, 'presented') as presented:
            presented.side_effect = lambda count: self.assertEqual(adb.call_count, len(replies))
            tv.return_from_home()
        self.assertEqual(adb.call_args_list, [
            call('shell', 'cmd', 'package', 'resolve-activity', '--brief', '-a',
                 'android.intent.action.MAIN', '-c', 'android.intent.category.HOME'),
            self.pid, call('shell', 'input', 'keyevent', 'KEYCODE_HOME'),
            self.window, self.window, self.window, self.start,
            self.window, self.window, self.window, self.pid])
        presented.assert_called_once_with(6)

    def test_home_timeout_reports_focus_without_relaunching(self):
        replies = [self.home.encode(), b'3267', b'', self.display(self.game), self.display(self.game), b'3267']
        with patch.object(tv, 'adb', side_effect=replies) as adb, patch.object(tv.time, 'sleep'), \
                patch.object(tv.time, 'monotonic', side_effect=[0, 0, tv.TIMEOUT + 1]):
            with self.assertRaisesRegex(RuntimeError, r'Home gaining focus.*GameActivity.*PID=3267'):
                tv.return_from_home()
        self.assertNotIn(self.start, adb.call_args_list)

    def test_restarted_game_cannot_pass_as_a_resume(self):
        replies = [self.home.encode(), b'3267', b'', self.display(self.home), b'Status: ok',
                   self.display(self.game), b'4000', self.display(self.game), b'4000']
        with patch.object(tv, 'adb', side_effect=replies), patch.object(tv, 'presented') as presented:
            with self.assertRaisesRegex(RuntimeError, r'restarted SDL.*GameActivity.*PID=3267, current PID=4000'):
                tv.return_from_home()
        presented.assert_not_called()


class InputCadence(unittest.TestCase):
    def test_pulse_uses_elapsed_game_time_even_when_observations_skip_frames(self):
        samples = iter([(100.0, 5_000_000), (100.3, 5_100_000), (101.0, 5_400_000)])
        wall = 100.0

        def state():
            nonlocal wall
            wall, game_us = next(samples)
            return {'emu_us': game_us}

        with patch.object(tv, 'state', state), patch.object(tv.time, 'monotonic', lambda: wall), \
                patch.object(tv.time, 'sleep'):
            self.assertAlmostEqual(tv.wall_per_game_second(300_000, 'sample'), 2.5)


if __name__ == '__main__':
    unittest.main()
