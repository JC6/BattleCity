"""Regression cases for TV presentation clocks, window boundaries and audio counters."""
import copy
import unittest
from unittest.mock import patch

import television as tv
from tv_fluency import SCENES, game_buffer, summarize, underrun_delta
from tv_presentation import monotonic_ns, surface_receipts


def varint(value):
    data = bytearray()
    while value >= 128:
        data.append((value & 127) | 128)
        value >>= 7
    return bytes([*data, value])


def field(key, value):
    if isinstance(value, bytes):
        return varint(key*8+2) + varint(len(value)) + value
    return varint(key*8) + varint(value)


def window(run):
    second = 1_000_000_000
    start = second + (run-1)*30_200_000_000
    return dict(run=run, startNs=start, endNs=start+30_200_000_000, wall=30.2,
                emu=27, startSample=(run-1)*27*48000, endSample=run*27*48000,
                samples=27*48000, sampleRate=48000, frames=1620,
                bufferWidth=256, bufferHeight=240, battleFrames=1620, sceneEvents=0)


class FluencyTest(unittest.TestCase):
    def test_surface_flinger_ignores_other_installations_and_backgrounds(self):
        def layer(name, width, height):
            return f'* Layer {name}(BLAST)\n  geomBufferSize=[0 0 {width} {height}]\n'.encode()
        other = layer(f'SurfaceView[{tv.PACKAGE}.runtime/.GameActivity]', 1280, 720)
        current = f'SurfaceView[{tv.PACKAGE}/.GameActivity]'
        other += layer('Background for ' + current, 1920, 1080)
        with patch.object(tv, 'adb', return_value=other + layer(current, 256, 240)):
            self.assertEqual(game_buffer(), (256, 240))
        with patch.object(tv, 'adb', return_value=other):
            with self.assertRaisesRegex(RuntimeError, 'No active game SurfaceView'):
                game_buffer()

    def test_trace_clocks(self):
        def clock(source, stamp):
            return field(1, field(1, source)+field(2, stamp))
        def presented(frame, stamp, clock_field=b'', package=tv.PACKAGE):
            layer = f'SurfaceView[{package}/.GameActivity](BLAST)'.encode()
            event = field(1, frame)+field(2, 8)+field(3, layer)+field(4, 2)
            return field(1, field(8, stamp)+field(57, field(1, event))+clock_field)
        # Default packet clock is BOOTTIME. The second buffer uses explicit MONOTONIC.
        trace = field(1, field(6, clock(6, 250)+clock(3, 150)))
        trace += presented(1, 270) + presented(2, 210, field(58, 3))
        trace += presented(3, 280) * 2
        trace += presented(4, 290, package=tv.PACKAGE + '.runtime')
        stamps, clocks = surface_receipts(trace, tv.PACKAGE)
        self.assertEqual(stamps, [172, 212])
        self.assertEqual(monotonic_ns(310, clocks), 210)

    def test_counter_boundaries(self):
        def sample(t, tracks):
            return dict(before=t, after=t+1, tracks=tracks)
        samples = [sample(t, {'8':n}) for t,n in [(0,2),(4,2),(9,3),(15,5),(21,5)]]
        self.assertEqual(underrun_delta(samples, 3, 18), 3)
        self.assertEqual(underrun_delta([sample(t, {'8':0}) for t in (0,4,9,15,21)], 3, 18), 0)
        for value in ({}, {'8':1}, {'7':3}):
            self.assertIsNone(underrun_delta([*samples[:2],sample(9,value),*samples[3:]], 3, 18))
        self.assertIsNone(underrun_delta(samples, 3, 10))
        self.assertIsNone(underrun_delta(samples, 3, 24))

    def test_windows(self):
        windows = [window(i) for i in (1,2,3)]
        stamps = [w['startNs']+offset for w in windows for offset in (0,10_000_000,30_000_000)]
        with patch('tv_fluency.surface_receipts', return_value=(stamps, [])):
            for scene in SCENES:
                raw = copy.deepcopy(windows)
                for w in raw:
                    w['sceneEvents'] = int(scene != 'battle')
                result = dict(scene=scene, battle='560,1,12345678', audioSource='cartridge WAV', windows=raw)
                for row in summarize(result, scene, b'', []):
                    self.assertEqual((row['displayFrames'],row['p95FrameMs'],row['longestFrameMs']), (3,20,20))
                    self.assertFalse(row['realtime'])
                    self.assertIsNone(row['trackUnderrunDelta'])
            for changes in (dict(startNs=31_000_000_000),dict(samples=1),dict(startSample=36),dict(sceneEvents=0),dict(battleFrames=0)):
                damaged = copy.deepcopy(result)
                damaged['windows'][1].update(changes)
                with self.assertRaises(ValueError):
                    summarize(damaged, scene, b'', [])
            result['windows'].pop()
            with self.assertRaises(ValueError):
                summarize(result, scene, b'', [])


if __name__ == '__main__':
    unittest.main()
