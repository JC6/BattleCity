"""Check OAM positioning, palettes, priority and visible CHR pixels for every sampled pose."""
import argparse
import csv
import hashlib
import itertools
from pathlib import Path


FIXTURE = Path(__file__).with_name('fixtures') / 'switch-shells' / 'tank-poses.csv'
SCENES = ('open', 'forest', 'edge', 'crowded')
FIELDS = ('slot', 'grade', 'direction', 'tread', 'scene', 'sha256')
CASES = tuple(itertools.product(range(3), range(4), range(4), range(2), SCENES))


def sprites(rom, data):
    result = []
    for i in range(0, len(data), 4):
        y, tile, attr, x = data[i:i+4]
        if i % 16 >= 8:
            if y != 255:
                raise ValueError('unused OAM entry is visible')
            continue
        if y == 255:
            raise ValueError('missing sprite column')
        address = 16 + 32768 + 8192 + ((tile & 1)*256 + (tile & 254))*16
        pixels = []
        for row in range(16):
            sy = 15-row if attr & 128 else row
            plane = address + (sy//8)*16 + sy%8
            for col in range(8):
                bit = col if attr & 64 else 7-col
                pixels.append(((rom[plane] >> bit) & 1) | (((rom[plane+8] >> bit) & 1) << 1))
        result.append((x, y, attr & 63, pixels))
    return result


def capture(rom, log):
    records = {}
    for line in log.read_text().splitlines():
        if not line.startswith('BATTLECITY_POSE '):
            continue
        _, slot, grade, direction, tread, scene, data = line.split()
        key = (int(slot), int(grade), int(direction), int(tread), scene)
        entries = sprites(rom, bytes.fromhex(data))
        count = 4 if scene == 'forest' and int(slot) < 2 else 2
        if len(entries) != count or key in records:
            raise ValueError(f'invalid sprite count or duplicated pose: {key}')
        records[key] = entries
    if set(records) != set(CASES):
        raise ValueError(f'incomplete pose matrix: {set(CASES) ^ set(records)}')
    return records


def signature(entries):
    h = hashlib.sha256()
    for x, y, attr, pixels in entries:
        h.update(bytes((x, y, attr, *pixels)))
    return h.hexdigest()


def verify(rom, log):
    actual = capture(rom, log)
    with FIXTURE.open(newline='') as f:
        reader = csv.reader(f)
        if next(reader) != list(FIELDS):
            raise ValueError('unexpected pose fixture header')
        for key in CASES:
            row = next(reader)
            if row[:5] != list(map(str, key)) or signature(actual[key]) != row[5]:
                raise ValueError(f'pose pixels or OAM placement/attributes differ: {key}')
        if next(reader, None) is not None:
            raise ValueError('unexpected pose fixture row')
    return len(CASES)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('rom', type=Path)
    parser.add_argument('barrels', type=Path)
    args = parser.parse_args()
    print(f'{verify(args.rom.read_bytes(), args.barrels)} matched tank poses')
