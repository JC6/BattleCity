"""Run against the frozen controller, state, pixel and cue records, without a ROM."""
import csv
import gzip
import io
import itertools
import subprocess
import sys
from hashlib import sha256
from pathlib import Path

fixtures = Path(__file__).resolve().parents[1] / 'fixtures'
build = Path(sys.argv[1]).resolve()


def check(*args, data=b''):
    return subprocess.check_output([build/'checks', *args], input=data)


def compare(actual, expected, name):
    for line, (a, b) in enumerate(itertools.zip_longest(actual, expected), 1):
        if a != b:
            raise ValueError(f'{name}, line {line}: {a!r} expected {b!r}')


def catalogue():
    data = io.BytesIO(check('catalogue'))
    lines = [f'{i},{sha256(data.read(169)).hexdigest()},{sha256(data.read(20)).hexdigest()},{data.read(4).hex()}'
             for i in range(1,36)]
    compare(lines, (fixtures/'catalogue.csv').read_text().splitlines(), 'maps')
    assert not data.read()
    poses = io.BytesIO(check('poses'))
    with (fixtures/'switch-shells/tank-poses.csv').open() as source:
        rows = list(csv.DictReader(source))
    assert len(rows) == 384
    for row in rows:
        columns = 4 if row['scene']=='forest' and row['slot']!='2' else 2
        assert sha256(poses.read(131*columns)).hexdigest() == row['sha256'], row
    assert not poses.read()
    print('35 maps, 140 groups, 700 spawns, 384 poses passed')


def sound():
    audio = (fixtures/'audio.csv').read_bytes().split(b'\n',1)[1]
    assert len(audio.splitlines()) == 27
    check('sound', data=audio)
    with (fixtures/'ending/platform-events.csv').open() as source:
        rows = list(csv.DictReader(source))
    assert len(rows) == 830
    absolute = interval = 0
    for route in dict.fromkeys(row['route'] for row in rows):
        expected = [row for row in rows if row['route']==route]
        events = list(csv.reader(check(route).decode().splitlines()))
        compare([e[:3] for e in events], [[r[k] for k in ('frame','event','value')] for r in expected], route)
        last = {}
        for (frame,name,_,cycle),ref in zip(events,expected):
            if not name.startswith('apu-'):
                continue
            clock = 19687500/11
            t, u = float(ref['emu_s'])*clock, int(frame)*29780.5+int(cycle)
            absolute = max(absolute, abs(round(u-t)))
            if name in last:
                a,b = last[name]
                interval=max(interval,abs(round(u-b)-round(t-a)))
            last[name]=t,u
    print(f'27 cues, 6 mixes, 830 events. Peak offset {absolute} cycles, same-register interval drift {interval}.')
    assert absolute <= 128 and interval <= 6


def campaign(name):
    def record(ext):
        if name=='loop':
            return gzip.decompress((fixtures/f'stages/loop.{ext}.gz').read_bytes())
        return (fixtures/f'campaign/{name}.{ext}').read_bytes()
    data = record('pads')
    result = subprocess.check_output([build/'replay',name],input=data)
    expected = record('csv')
    if result != expected:
        compare(result.splitlines(),expected.splitlines(),name)
    print(name, result.count(b'\n')-1, 'updates matched')


def frames(name):
    tape = (fixtures/f'campaign/{name}.pads').read_bytes() if name!='demo' else b''
    reference = gzip.decompress((fixtures/f'frames/{name}.fnv.gz').read_bytes()).splitlines()
    result = subprocess.check_output([build/'replay','video'],input=tape).splitlines()
    assert len(result) >= len(reference)
    # The old captures have stationary treads. On the alternate four frames
    # require the exact full-frame hash for that same 1P or 2P cursor position.
    rolling = {b'884856112': b'3008066934', b'3352387064': b'933671350'}
    differences = []
    for i, original in enumerate(reference):
        expected = rolling.get(original, original) if i % 8 < 4 else original
        if result[i] != expected:
            differences.append(i)
    print(name, len(reference), 'video frames, differing indices:', differences[:32], 'total', len(differences))
    return len(differences)


check()
catalogue()
sound()
for name in ('solo','coop','loop'):
    campaign(name)
mismatches = sum(frames(name) for name in ('solo','coop','demo'))
tape = bytes.fromhex((fixtures/'campaign/coop.pads').read_text())
subprocess.run(['node', Path(__file__).with_name('wasm.cjs'),build],input=check('snapshots',data=tape),check=True)
if mismatches:
    raise ValueError(f'{mismatches} video frames differ')
