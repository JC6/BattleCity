"""Source-backed acceptance, then differential native/Wasm testing."""
import csv
import gzip
import json
import struct
import subprocess
import sys
from pathlib import Path

from audio import check_sound, duration, notes
from reference import REVISION, digest

here = Path(__file__).resolve().parent
inputs = here.parent / 'inputs'
build = Path(sys.argv[1]).resolve()
source = json.loads((here / 'source.json').read_text())
music = json.loads((here.parents[1] / 'core/audio-cues.json').read_text())


def check(*args):
    return subprocess.check_output([build/'checks', *args])


def assets():
    data = check('catalogue')
    if source['revision'] != REVISION or digest(data[:8192]) != source['patterns']:
        raise ValueError('CHR or reference version mismatch')
    if data[8192:8240].hex() != source['palette']:
        raise ValueError('D555/D565 palette mismatch')
    data = data[8240:]
    if len(source['stages']) != 36 or len(data) != 35*193 + 169:
        raise ValueError('Missing level data')
    for i, expected in enumerate(source['stages']):
        if digest(data[i*193:(i+1)*193]) != expected:
            raise ValueError(f'F07A terrain or E4EC/E578 enemy data mismatch, level {i+1}')
    if digest(json.dumps([music['periods'], music['tracks']]).encode()) != source['sound']:
        raise ValueError('ECE6/ECFE soundtrack mismatch')


def pages():
    # D85E reads plane 0 from the upper CHR bank. Each four-pixel square
    # contributes one bit of the 8x8 brick tile. Compare every byte, including
    # the areas outside the letters and the attribute table.
    patterns = (here.parents[1] / 'core/patterns.chr').read_bytes()[4096:]

    def bricks(lines):
        table = bytearray(1024)
        for x, y, word in lines:
            for i, code in enumerate(word):
                for row in range(8):
                    bits = patterns[16*code+row]
                    for col in range(8):
                        if bits & (128 >> col):
                            u, v = x//4 + i*8 + col, y//4 + 1 + row
                            table[32*(v//2)+u//2] |= 1 << ((v % 2)*2 + u % 2)
        return table

    data = check('pages')
    if data[:16].hex() != source['curtain']:
        raise ValueError('D5A5 curtain palette mismatch')
    if data[16:1040] != bricks([(60, 70, b'GAME'), (60, 120, b'OVER')]):
        raise ValueError('C5D9 game over layout mismatch')
    if data[1040:2064] != bricks([(16, 50, b'HISCORE'), (16, 100, b'1234500')]):
        raise ValueError('C44B/D951 record or seven-digit score mismatch')
    if data[2064:].hex() != ''.join(source['record']):
        raise ValueError('C486 record palette sequence mismatch')


def endings():
    for route in ('solo', 'start', 'select', 'record', 'coop-stage18', 'coop-stage42'):
        rows = list(csv.reader(check(route).decode().splitlines()))
        times = {name: int(f) for f, name, _, _ in rows}
        modes = [int(value) for _, name, value, _ in rows if name == 'mode']
        record = route in ('record', 'coop-stage18')
        if modes != [1, 4, 7] + ([8] if record else []) + [0]:
            raise ValueError(f'{route} unexpected page sequence {modes}')
        # The stage loss must not award a bonus, even with two unequal kill counts.
        if 'cue-27' in times or not (times['shot'] < times['cue-11'] < times['tally'] <
                                    times['game-over'] < times['cue-24'] < times['title']):
            raise ValueError(f'{route} invalid score/sound sequence')
        start = times['cue-24']
        if times['cue-25'] != start or times['cue-26'] != start:
            raise ValueError(f'{route} staggered game over channels')
        if 'skip' in times:
            if times['title'] != times['skip']+1:
                raise ValueError(f'{route} missed Start/Select')
        elif times['record' if record else 'title'] - start != duration(music, 24):
            raise ValueError(f'{route} did not wait for the game over cue')
        if record and times['title'] - times['cue-21'] != duration(music, 21):
            raise ValueError(f'{route} record fanfare duration')
        # Only the game-over cue is playing before the next page. Check every
        # pitch change in this window against the independent byte stream.
        stop = next(int(f) for f, name, _, _ in rows if name == 'mode' and int(f) > start)
        if 'skip' in times:
            stop = times['skip'] + 2
        expected = {}
        for slot in (24, 25, 26):
            for tick, (ch, control, _, low, high) in notes(music['tracks'][slot], music['periods']):
                if start+tick < stop:
                    expected[start+tick, ch] = (control, low, high)
        actual = {}
        for f, name, value, _ in rows:
            if name.startswith('apu-') and start < int(f) < stop:
                ch, reg = divmod(int(name[4:], 16)-0x4000, 4)
                key = (int(f), ch)
                if key in expected or reg:
                    actual.setdefault(key, []).append(int(value))
        if expected != {k: tuple(v) for k, v in actual.items()}:
            raise ValueError(f'{route} game over notes differ')


def replay(name):
    if name == 'demo':
        tape = bytes(7200)
    elif name == 'loop':
        tape = bytes.fromhex(gzip.decompress((inputs/'loop.pads.gz').read_bytes()).decode())
    else:
        tape = bytes.fromhex((inputs/(name+'.pads')).read_text())
    if not tape or len(tape) % 2:
        raise ValueError(f'{name} missing controller pairs')
    frames = len(tape)//2 + 1
    native = subprocess.check_output([build/'replay', name], input=tape)
    subprocess.run(['node', here/'wasm.cjs', build, name], check=True,
                   input=struct.pack('<I', frames) + tape + native)
    print(f'PASS {name} {frames} frames, native/Wasm state' +
          (', 70 stages' if name == 'loop' else ' and RGB'), flush=True)


assets()
print('PASS source', REVISION[:8], '512 patterns, palettes, 35 stages + demo, 700 spawns', flush=True)
check()
pages()
print('PASS core 384 poses, sprite priority, HQ explosion, last shots, timers, pickups, demo, saves, editor and menus', flush=True)
print('PASS pages title, curtain, HUD, scoring, game over, record and credits', flush=True)
count, peak, drift = check_sound(check, music)
print(f'PASS audio 27 cues, 6 mixes, {count} notes, cycle offsets {peak}/{drift}', flush=True)
endings()
print('PASS endings 6 routes including both skip keys and record', flush=True)
for name in ('solo','coop','demo','loop'):
    replay(name)
