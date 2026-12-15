"""Check the cartridge and its persistent-state identity in a deliverable."""
import argparse
import json
import re
import subprocess
from base64 import b64encode
from hashlib import sha256
from pathlib import Path
from struct import unpack_from
from zipfile import ZipFile


def web_core(package, html, contents):
    from compression import zstd

    match = re.search(r'<script type="application/json" id="core-manifest">([^<]+)</script>', html)
    assert match, 'Web core manifest missing'
    core = json.loads(match[1])
    names = set()

    def read(asset, suffix):
        name = f"core/{asset['hash']}.{suffix}"
        data = package.read(name)
        assert len(data) == asset['size'] > 0 and sha256(data).hexdigest() == asset['hash'], name
        names.add(name)
        return data

    assert read(core['cartridge'], 'nes') == contents, 'Web cartridge differs'
    assert b'Module.cartridge' in read(core['script'], 'js')
    assert read(core['decoder'], 'wasm').startswith(b'\x00asm')
    assert package.read('offline.js') and package.read('licenses/zstd/LICENSE')
    assert 'battlecity.js' not in package.namelist() and 'battlecity.wasm' not in package.namelist()
    wasm = bytearray()
    for part in core['parts']:
        block = zstd.decompress(read(part, 'bin'))
        assert len(block) == min(core['partSize'], core['size'] - len(wasm)) and block
        wasm.extend(block)
    assert names == {name for name in package.namelist() if name.startswith('core/')}
    assert len(wasm) == core['size'] and sha256(wasm).hexdigest() == core['sha256'], 'Web core differs'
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
            assert '/local/states/' + identity in html, 'Web save identity differs'
            title = Path(__file__).resolve().parents[2] / 'runtime/browser/title.png'
            for attr, png in (('href', icon), ('src', title)):
                data = b64encode(png.read_bytes()).decode('ascii')
                assert f'{attr}="data:image/png;base64,{data}"' in html
                assert png.name not in package.namelist()
            assert '<title>Battle City</title>' in html and '坦克大战' in html
            # Binaryen can omit zero-filled ranges from the module's data segments.
            # Read the initialized linear memory using the same WebAssembly semantics as the browser.
            subprocess.run(['node', str(Path(__file__).with_name('package-web.cjs')), str(cartridge)],
                           input=web_core(package, html, contents), check=True)
    print(f'{archive.name} contains {identity}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('cartridge', type=Path)
    args = parser.parse_args()
    verify(args.archive, args.cartridge)
