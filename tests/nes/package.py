"""Check the cartridge and its persistent-state identity in a deliverable."""
import argparse
import gzip
import json
import re
import subprocess
from hashlib import sha256
from pathlib import Path
from struct import unpack_from
from zipfile import ZipFile


def web_core(package, html):
    match = re.search(r'<script type="application/json" id="core-manifest">([^<]+)</script>', html)
    assert match, 'Web core manifest missing'
    core = json.loads(match[1])
    assert core['partSize'] == 512 * 1024 and core['size'] > 0
    names = [f'core/{digest}.bin' for digest in core['parts']]
    assert set(names) == {name for name in package.namelist() if name.startswith('core/')}
    assert not any(name.endswith('.wasm') for name in package.namelist()), 'Duplicate raw Web core'
    compressed = bytearray()
    for name, digest in zip(names, core['parts']):
        part = package.read(name)
        assert sha256(part).hexdigest() == digest, name
        assert len(part) == min(core['partSize'], core['size'] - len(compressed)) and part, name
        compressed.extend(part)
    assert len(compressed) == core['size'], 'Incomplete compressed Web core'
    wasm = gzip.decompress(compressed)
    assert sha256(wasm).hexdigest() == core['sha256'], 'Reconstructed Web core differs from compiler output'
    return wasm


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
            for folder, name, size in (('drawable-xhdpi', 'game_icon', (160,160)),
                                       ('drawable-xhdpi', 'game_banner', (320,180)),
                                       ('drawable-zh-xhdpi', 'game_banner', (320,180))):
                entries = [path for path in package.namelist()
                           if path.startswith('res/'+folder+'-') and path.endswith('/'+name+'.png')]
                assert len(entries) == 1, (folder, name, entries)
                assert unpack_from('>II', package.read(entries[0]), 16) == size, entries[0]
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
            assert identity in html, 'Web save identity differs'
            assert 'href="game_icon.png"' in html and package.read('game_icon.png') == icon.read_bytes()
            assert '<title>Battle City</title>' in html and '坦克大战' in html
            # Binaryen can omit zero-filled ranges from the module's data segments.
            # Read the initialized linear memory using the same WebAssembly semantics as the browser.
            subprocess.run(['node', str(Path(__file__).with_name('package-web.cjs')), str(cartridge)],
                           input=web_core(package, html), check=True)
    print(f'{archive.name} embeds {identity}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('cartridge', type=Path)
    args = parser.parse_args()
    verify(args.archive, args.cartridge)
