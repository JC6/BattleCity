import unittest
from unittest.mock import Mock, call, patch

import television as tv
from nintendo import select_stage


class HomeRoundTrip(unittest.TestCase):
    home = 'com.google.android.tvlauncher/.MainActivity'
    game = tv.PACKAGE + '/.GameActivity'
    pid = call('shell', 'pidof', '-s', tv.PACKAGE, check=False)
    window = call('shell', 'dumpsys', 'window', 'displays')
    start = call('shell', 'am', 'start', '-a', 'android.intent.action.MAIN',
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
    def test_selected_stage_is_not_acknowledged_until_release(self):
        initial = dict(mode=6, frame=10, stage=1, stage_key=128, stage_down=3, stage_up=7, stage_changes=1)
        held = dict(initial, stage=0, stage_key=64, stage_down=12, stage_changes=2)
        released = dict(held, stage_up=15)
        pad = Mock()
        with patch.object(tv, 'state', side_effect=[initial, initial, held, released]), patch.object(tv.time, 'sleep'):
            receipt = select_stage(pad, 304, 64, 0, 85, 'mixed')
        self.assertEqual(receipt['stage_up'], 15)
        self.assertEqual(pad.method_calls, [call.event(1,304,1), call.send({'command':'delay','duration':85}),
                                            call.event(1,304,0)])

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


class ColdStart(unittest.TestCase):
    def test_only_the_launcher_promotion_is_dismissed_before_progress(self):
        promotion = tv.full_component('com.google.android.tvlauncher/.dialog.ShowDialogsActivity')
        with patch.object(tv, 'focused_window', side_effect=['unknown', promotion]) as focus, \
                patch.object(tv.time, 'monotonic', side_effect=range(100)), patch.object(tv.time, 'sleep'), \
                patch.object(tv, 'start_fixture') as launch, patch.object(tv, 'adb') as adb:
            tv.launch_until(Mock(side_effect=[False,False,False,True]), 'new recording')
        self.assertEqual(focus.call_count, 2)
        self.assertEqual(launch.call_count, 2)
        adb.assert_called_once_with('shell','input','keyevent','KEYCODE_BACK')

    def test_an_active_recording_does_not_relaunch_on_stall(self):
        with patch.object(tv, 'private', return_value=b''), patch.object(tv, 'ending_wav_size', return_value=4096), \
                patch.object(tv, 'device_focus', return_value='focus=game, PID=42'), patch.object(tv.time, 'sleep'), \
                patch.object(tv.time, 'monotonic', side_effect=[0,0,1,tv.TIMEOUT+2]), patch.object(tv,'start_fixture') as launch:
            with self.assertRaisesRegex(RuntimeError, 'coop-stage42 stalled at 4096 WAV bytes, focus=game, PID=42'):
                tv.ending_trace('coop-stage42')
        launch.assert_not_called()


if __name__ == '__main__':
    unittest.main()
