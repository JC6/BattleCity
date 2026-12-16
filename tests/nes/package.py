"""Check the cartridge and its persistent-state identity in a deliverable."""
import argparse
import json
import re
import gzip
from base64 import b64encode
from hashlib import sha256
from pathlib import Path
from struct import unpack_from
from zipfile import ZipFile


def web_core(package, html, contents):
    identity = re.search(r'const digest = "([a-f0-9]{64})"', html)[1]
    name = f'core/{identity}.js'
    assert [entry for entry in package.namelist() if entry.startswith('core/')] == [name]
    bundle = package.read(name)
    assert sha256(bundle).hexdigest() == identity
    assets = json.loads(re.search(r'^const assets = (.+);$', bundle.decode(), re.M)[1])
    assert assets['rom'] == b64encode(contents).decode(), 'Web cartridge differs'
    assert assets['identity'] == sha256(contents).hexdigest(), 'Web save identity differs'
    assert package.read('licenses/jsnes/LICENSE')
    worker = package.read('offline.js').decode()
    for key in (name, 'index.html', 'battle_surround.jpg'):
        assert sha256(package.read(key)).hexdigest() in worker, key
    initial = [package.read(key) for key in (name, 'index.html', 'offline.js')]
    jpg = len(package.read('battle_surround.jpg'))
    raw = jpg + sum(map(len, initial))
    wire = jpg + sum(len(gzip.compress(data, 6)) for data in initial)
    assert raw < 1_000_000, raw
    print(f'Initial resources {raw} bytes, gzip estimate {wire} bytes')


def verify(archive, cartridge):
    contents = cartridge.read_bytes()
    identity = sha256(contents).hexdigest()
    images = Path(__file__).resolve().parents[2] / 'runtime/android/src/main/res/drawable-nodpi'
    with ZipFile(archive) as package:
        for name in ('battle_surround.jpg','battle_stars.jpg','battle_symbols.jpg'):
            entries = [entry for entry in package.namelist() if entry.rsplit('/',1)[-1] == name]
            assert len(entries) == 1 and package.read(entries[0]) == (images/name).read_bytes(), name
        icon = images.parent/'drawable-xhdpi/game_icon.png'
        if archive.suffix == '.apk':
            for name, size in (('game_icon.png', (160,160)), ('game_banner.png', (320,180))):
                entries = [p for p in package.namelist() if p.startswith('res/') and p.endswith('/'+name)]
                assert len(entries) == 1 and entries[0].startswith('res/drawable-xhdpi-'), (name, entries)
                data = package.read(entries[0])
                assert unpack_from('>II', data, 16) == size, entries[0]
                assert data == (icon.parent / name).read_bytes(), f'Unexpected APK artwork: {name}'
            assert package.read('assets/game.nes') == contents, 'APK cartridge differs'
            assert package.read('assets/cartridge.id').decode() == identity, 'APK save identity differs'
            names = set(package.namelist())
            packaged_abis = {name.split('/')[1] for name in names if name.startswith('lib/') and name.endswith('.so')}
            assert packaged_abis == {'armeabi-v7a'}, f'expected armeabi-v7a, got {packaged_abis}'
            for library in ['libmain.so', 'libSDL3.so', 'libc++_shared.so']:
                with package.open(f'lib/armeabi-v7a/{library}') as stream:
                    header = stream.read(20)
                assert len(header) == 20 and header[:4] == b'\x7fELF' and header[5] == 1, library
                kind, machine = unpack_from('<HH', header, 16)
                assert kind == 3 and (header[4], machine) == (1, 40), f'{library} is not a 32-bit ARM shared library'
        else:
            html = package.read('index.html').decode()
            title = Path(__file__).resolve().parents[2] / 'runtime/browser/title.png'
            for attr, png in (('href', icon), ('src', title)):
                data = b64encode(png.read_bytes()).decode('ascii')
                assert f'{attr}="data:image/png;base64,{data}"' in html
                assert png.name not in package.namelist()
            assert '<title>Battle City</title>' in html and '坦克大战' in html
            web_core(package, html, contents)
    print(f'{archive.name} contains {identity}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('cartridge', type=Path)
    args = parser.parse_args()
    verify(args.archive, args.cartridge)
