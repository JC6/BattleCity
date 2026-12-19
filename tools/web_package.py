"""Bundle the WebAssembly build and host assets without base64 inflation."""
import argparse
import gzip
import json
import struct
from base64 import b64encode
from hashlib import sha256
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
RUNTIME = ROOT / 'runtime'
WEB = RUNTIME / 'browser'
RES = RUNTIME / 'android/src/main/res'


def encoded(data):
    return b64encode(data).decode('ascii')


def digest(data):
    return sha256(data).hexdigest()


def transfer(files):
    # A cold worker installation can request the page and background again.
    raw = sum(map(len, files.values()))
    wire = sum(len(data) if name.endswith('.jpg') else len(gzip.compress(data, 6))
               for name, data in files.items())
    page, wall = files['index.html'], files['battle_surround.jpg']
    return raw, wire, raw + len(page) + len(wall), wire + len(gzip.compress(page, 6)) + len(wall)


def build(wasm, output):
    shell = (WEB / 'index.html').read_text()
    icon = (RES / 'drawable-xhdpi/game_icon.png').read_bytes()
    shell = shell.replace('@ICON_PNG@', 'data:image/png;base64,' + encoded(icon))
    wallpaper = (RES / 'drawable-nodpi/battle_surround.jpg').read_bytes()
    optional = {name: (RES / 'drawable-nodpi' / name).read_bytes()
                for name in ('battle_stars.jpg','battle_symbols.jpg')}
    scripts = ('machine.mjs', 'audio.js', 'storage.js', 'menu.js', 'game.js')
    # A changed shell must never reuse a live installation's cache.
    release = digest(shell.encode()+wallpaper+(WEB/'offline.js').read_bytes()+b''.join(optional.values()))
    parts = {
        'release': bytes.fromhex(release),
        'js': b'\n'.join((WEB / file).read_bytes() for file in scripts),
        'processor': (WEB / 'processor.js').read_bytes(),
        'wasm': wasm.read_bytes(),
        'staff': (RUNTIME / 'staff.json').read_bytes(),
        'labels': (RUNTIME / 'labels.json').read_bytes(),
        'font': (RUNTIME / 'menu-regular.bdc').read_bytes(),
        **{f'menu{h}': (WEB / f'menu-{h}.png').read_bytes() for h in (720,1080)},
        **{p.stem: p.read_bytes() for p in sorted(RUNTIME.glob('wall*.jpg'))},
    }
    header = json.dumps({k:len(v) for k,v in parts.items()}).encode()
    bundle = struct.pack('<I',len(header)) + header + b''.join(parts.values())
    identity = digest(bundle)
    html = shell.replace('@BUNDLE_HASH@', identity).replace('@BUNDLE_SIZE@', str(len(bundle))).encode()
    files = {'index.html':html, f'core/{identity}.bin':bundle, 'battle_surround.jpg':wallpaper}
    releases = {name:digest(data) for name,data in files.items()}
    worker = (WEB / 'offline.js').read_text().replace('@BUNDLE_HASH@', identity)
    worker = worker.replace('@RELEASE_FILES@', json.dumps(releases))
    extras = {name:digest(data) for name,data in optional.items()}
    files['offline.js'] = worker.replace('@OPTIONAL_FILES@', json.dumps(extras)).encode()
    raw, wire, total, installed = transfer(files)
    print(f'Web initial resources: {raw:,} bytes, estimated gzip transfer: {wire:,} bytes')
    print(f'With offline install: {total:,} bytes, gzip {installed:,}')
    if wire > 310_000:
        raise ValueError('Web initial transfer exceeds 310 KB gzip')
    if total >= 1_000_000:
        raise ValueError('First download must be smaller than 1 MB without HTTP compression')
    if installed > 352_000:
        raise ValueError('Web initial transfer exceeds gzip budget')
    with ZipFile(output,'w',compression=ZIP_DEFLATED,compresslevel=9) as archive:
        for name,data in files.items():
            archive.writestr(name,data)
        for name,data in optional.items():
            archive.writestr(name,data)
        for file in (ROOT / 'LICENSE', ROOT / 'core/NOTICE', RUNTIME / 'Menu-Font-LICENSE.txt'):
            archive.write(file,'licenses/' + file.name)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('wasm',type=Path)
    parser.add_argument('output',type=Path)
    args = parser.parse_args()
    build(args.wasm, args.output)
