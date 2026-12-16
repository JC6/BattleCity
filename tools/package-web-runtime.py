"""Build a self-hosted Web game from the shared cartridge and locked JSNES."""
import argparse
import gzip
import json
import re
from base64 import b64encode
from hashlib import sha256
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
RUNTIME = ROOT / 'runtime'
WEB = RUNTIME / 'browser'
RES = RUNTIME / 'android/src/main/res'
JSNES = ROOT / 'web/node_modules/jsnes'


def encoded(data):
    return b64encode(data).decode('ascii')


def digest(data):
    return sha256(data).hexdigest()


def assets(cartridge):
    rom = cartridge.read_bytes()
    labels = cartridge.with_suffix('.lbl')
    session = None
    if labels.exists():
        addresses = {name: int(value,16) for value, name in
                     re.findall(r'^al ([0-9a-fA-F]+) \._(\w+)$', labels.read_text(), re.M)}
        session = {key: addresses[key] for key in ('mode', 'demo')}
    staff = []
    for line in (RUNTIME / 'staff-roll.inc').read_text().splitlines():
        if line.strip().startswith('{'):
            staff.append(json.loads('[' + line.split('{',1)[1].rsplit('}',1)[0] + ']'))
    thumbs = (RUNTIME / 'wallpaper-previews.h').read_text()
    walls = [encoded(bytes.fromhex(''.join(re.findall(r'0x(..)', body))))
             for body in re.findall(r'_jpeg\[\] = \{([^}]+)\}', thumbs)]
    assert len(walls) == 3 and staff
    return dict(rom=encoded(rom), identity=digest(rom), session=session, staff=staff, walls=walls,
                font=encoded((RUNTIME / 'menu-regular.bdc').read_bytes()),
                menus=[encoded((WEB / f'menu-{height}.png').read_bytes()) for height in (720,1080)])


def build(cartridge, output):
    version = json.loads((JSNES / 'package.json').read_text())['version']
    assert version == json.loads((ROOT / 'web/package.json').read_text())['dependencies']['jsnes']
    shell = (WEB / 'index.html').read_text()
    for token, png in (('@TITLE_PNG@', WEB / 'title.png'), ('@ICON_PNG@', RES / 'drawable-xhdpi/game_icon.png')):
        shell = shell.replace(token, 'data:image/png;base64,' + encoded(png.read_bytes()))
    wallpaper = (RES / 'drawable-nodpi/battle_surround.jpg').read_bytes()
    # Cover the launcher and wallpaper in the release identity, too.
    sources = ['// launcher ' + digest(shell.encode() + wallpaper),
               (JSNES / 'dist/jsnes.min.js').read_text().split('//# sourceMappingURL=')[0],
               'const assets = ' + json.dumps(assets(cartridge), separators=(',', ':')) + ';']
    sources.extend((WEB / file).read_text() for file in ('machine.mjs','audio.js','storage.js','menu.js','game.js'))
    bundle = '\n'.join(sources).encode()
    identity = digest(bundle)
    html = shell.replace('@BUNDLE_HASH@', identity).replace('@BUNDLE_SIZE@', str(len(bundle))).encode()
    files = {'index.html':html, f'core/{identity}.js':bundle, 'battle_surround.jpg':wallpaper}
    releases = {name:digest(data) for name,data in files.items()}
    worker = (WEB / 'offline.js').read_text().replace('@BUNDLE_HASH@', identity)
    files['offline.js'] = worker.replace('@RELEASE_FILES@', json.dumps(releases)).encode()
    raw = sum(map(len, files.values()))
    wire = sum(len(gzip.compress(data, 6)) if not name.endswith('.jpg') else len(data) for name,data in files.items())
    print(f'Web initial resources: {raw:,} bytes, estimated gzip transfer: {wire:,} bytes')
    if raw >= 1_000_000:
        raise ValueError('First download must be smaller than 1 MB without HTTP compression')
    if wire > 500_000:
        print('::warning::Web initial transfer exceeds 500 KB')
    with ZipFile(output,'w',compression=ZIP_DEFLATED,compresslevel=9) as archive:
        for name,data in files.items():
            archive.writestr(name,data)
        for name in ('battle_stars.jpg','battle_symbols.jpg'):
            archive.write(RES / 'drawable-nodpi' / name, name)
        for file in (ROOT / 'LICENSE', RUNTIME / 'cartridge/NOTICE', RUNTIME / 'Menu-Font-LICENSE.txt'):
            archive.write(file,'licenses/' + file.name)
        archive.write(JSNES / 'LICENSE','licenses/jsnes/LICENSE')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cartridge',type=Path)
    parser.add_argument('output',type=Path)
    args = parser.parse_args()
    build(args.cartridge, args.output)
