"""Score release menu captures against the registered Switch masks and a frozen build."""
import argparse
import base64
import csv
import hashlib
import json
import struct
import zlib
from functools import lru_cache
from pathlib import Path

from switch_menu_regions import REGIONS, grid, mask

FIXTURE = Path(__file__).with_name('fixtures') / 'switch-menu/reference.json'
FOCUS_FIXTURE = FIXTURE.with_name('focus.json')
BASELINE = FIXTURE.with_name('release-baseline.json')
CONTROLS = {'slot-focus': (133,246,389,293), 'confirm-focus': (335,247,945,326),
            'load-focus': (471,161,809,247), 'settings-focus': (309,482,642,574)}
REGIONS_BY_NAME = {name: (scene, rect, colour) for name, scene, rect, colour in REGIONS}
DISPLAYS = [(platform, height) for platform in ('Web', 'Android TV') for height in (720, 1080)]


def image_path(platform, height, scene, repeat):
    suffix = '-repeat' if repeat else ''
    if platform == 'Web':
        return Path('web-clock-and-endings/screens') / f'{scene}-{height}{suffix}.png'
    return Path('tv-device-results/menu-samples') / str(height) / 'current' / f'{scene}{suffix}.png'


@lru_cache(maxsize=96)
def crop(path, height, name):
    with path.open('rb') as stream:
        header = stream.read(24)
    if header[:8] != b'\x89PNG\r\n\x1a\n' or struct.unpack('>II', header[16:]) != ({720:1280, 1080:1920}[height], height):
        raise ValueError(f'Unexpected menu capture size: {path}')
    rgb = grid(path)
    if name in CONTROLS:
        x, y, X, Y = CONTROLS[name]
        return b''.join(rgb[3*(1280*i+x):3*(1280*i+X)] for i in range(y,Y))
    _, rect, colour = REGIONS_BY_NAME[name]
    x, y, X, Y = rect
    pixels = mask(rgb, rect, colour)
    return bytes((i,j) in pixels for j in range(y,Y) for i in range(x,X))


def freeze(run, artifacts, output):
    # The GitHub manifest pins the original artifact, each path pins its decoded crops.
    sources = {a['name']: a for a in json.loads(artifacts.read_text())['artifacts']
               if a['name'] in ('web-clock-and-endings', 'tv-device-results')}
    (run_id, revision), = {(a['workflow_run']['id'], a['workflow_run']['head_sha']) for a in sources.values()}
    fixture = dict(run=run_id, revision=revision, artifacts={name: a['digest'] for name,a in sources.items()},
                   images={}, blobs={})
    for platform, height in DISPLAYS:
        for name in (*REGIONS_BY_NAME, *CONTROLS):
            scene = name if name in CONTROLS else REGIONS_BY_NAME[name][0]
            for repeat in (False, True):
                path = image_path(platform, height, scene, repeat)
                if path.as_posix() not in fixture['images']:
                    fixture['images'][path.as_posix()] = dict(sha256=hashlib.sha256((run/path).read_bytes()).hexdigest(), crops={})
                data = crop(run/path, height, name)
                key = hashlib.sha256(data).hexdigest()
                fixture['images'][path.as_posix()]['crops'][name] = key
                if key not in fixture['blobs']:
                    fixture['blobs'][key] = base64.b64encode(zlib.compress(data, 9)).decode('ascii')
    output.write_text(json.dumps(fixture, indent=2, sort_keys=True)+'\n')


class Samples:
    def __init__(self, run):
        self.run = run
        source = json.loads(BASELINE.read_text())
        self.images = source['images']
        self.blobs = {}
        for key, encoded in source['blobs'].items():
            data = zlib.decompress(base64.b64decode(encoded, validate=True))
            if hashlib.sha256(data).hexdigest() != key:
                raise ValueError(f'Damaged menu baseline crop {key}')
            self.blobs[key] = data

    def read(self, platform, height, scene, name):
        paths = [image_path(platform, height, scene, repeat) for repeat in (False, True)]
        old = [self.blobs[self.images[p.as_posix()]['crops'][name]] for p in paths]
        new = [crop(self.run/p, height, name) for p in paths]
        if len({len(data) for data in old+new}) != 1:
            raise ValueError(f'Menu crop dimensions changed: {name}')
        return old + new


def write_csv(rows, destination):
    with destination.open('w', newline='') as stream:
        writer = csv.DictWriter(stream, rows[0])
        writer.writeheader()
        writer.writerows(rows)


def measure(samples, destination):
    references = json.loads(FIXTURE.read_text())
    focus = json.loads(FOCUS_FIXTURE.read_text())
    assert len(focus)==6 and len({r['video'] for r in focus if r['role']=='validation'})==2
    references.extend(focus)
    rows = []
    for platform, height in DISPLAYS:
        for ref in references:
            region = ref['region']
            captures = samples.read(platform, height, ref['scene'], region)
            target = zlib.decompress(bytes.fromhex(ref['mask']))
            assert len(target) == len(captures[0])
            # Each selected pixel is one bit in its byte, so popcounts give the exact IoU.
            target = int.from_bytes(target, 'little')
            masks = [int.from_bytes(c, 'little') for c in captures]
            old, old_repeat, new, new_repeat = [(m & target).bit_count()/(m | target).bit_count() for m in masks]
            noise = max(abs(old-old_repeat), abs(new-new_repeat))
            same_focus = region != 'save-focus' or len(set(masks)) == 1
            rows.append(dict(platform=platform, height=height, region=region, role=ref['role'],
                             video=ref['video'], seconds=ref['seconds'], previous=old, current=new,
                             previous_repeat=old_repeat, current_repeat=new_repeat, noise=noise,
                             passed=(new-old >= -noise) and same_focus))
    assert len(references) == 34 and len(rows) == len(DISPLAYS)*len(references)
    write_csv(rows, destination)
    return rows


def control_samples(samples, destination):
    rows = []
    for platform, height in DISPLAYS:
        for scene in CONTROLS:
            a, ar, b, br = samples.read(platform, height, scene, scene)
            assert len(set(a)) > 8 and len(set(b)) > 8, scene
            changed = sum(abs(v-w)>max(abs(v-vr),abs(w-wr)) for v,vr,w,wr in zip(a,ar,b,br))
            rows.append(dict(platform=platform,height=height,scene=scene,channels_above_noise=changed,passed=changed==0))
    write_csv(rows, destination)
    return rows


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description='Freeze cropped menu data from extracted, digest-verified Actions artifacts.')
    for key in ('run', 'artifacts', 'output'):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    freeze(args.run, args.artifacts, args.output)
