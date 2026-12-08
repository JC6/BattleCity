"""Package the compiled Web runtime and its matching cartridge identity for static hosting."""
import argparse
import gzip
import json
from hashlib import sha256
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile


def build(tree, cartridge, output):
    repo = Path(__file__).resolve().parents[1]
    browser = repo / 'runtime/browser'
    images = repo / 'runtime/android/src/main/res'
    wasm = (tree / 'battlecity.wasm').read_bytes()
    compressed = gzip.compress(wasm, compresslevel=9, mtime=0)
    part_size = 512 * 1024
    hashes = []
    with ZipFile(output, 'w', compression=ZIP_DEFLATED) as archive:
        for offset in range(0, len(compressed), part_size):
            part = compressed[offset:offset + part_size]
            digest = sha256(part).hexdigest()
            name = f'core/{digest}.bin'
            if digest not in hashes:
                archive.writestr(name, part, compress_type=ZIP_STORED)
            hashes.append(digest)
        manifest = dict(parts=hashes, partSize=part_size, size=len(compressed), sha256=sha256(wasm).hexdigest())
        html = (browser / 'index.html').read_text(encoding='utf-8')
        html = html.replace('@CORE_MANIFEST@', json.dumps(manifest, separators=(',', ':')))
        html = html.replace('@CARTRIDGE_SHA256@', sha256(cartridge.read_bytes()).hexdigest())
        archive.writestr('index.html', html)
        for asset in (tree / 'battlecity.js', browser / 'title.png', images / 'drawable-xhdpi/game_icon.png',
                      *(images / f'drawable-nodpi/battle_{name}.jpg' for name in ('surround', 'stars', 'symbols'))):
            archive.write(asset, asset.name)
        for license in (repo / 'LICENSE', repo / 'runtime/cartridge/NOTICE', repo / 'runtime/Menu-Font-LICENSE.txt'):
            archive.write(license, 'licenses/' + license.name)
        for license in (tree / 'COPYING', *sorted((tree / 'docs/legal').iterdir())):
            archive.write(license, 'licenses/MAME/' + license.name)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ('tree', 'cartridge', 'output'):
        parser.add_argument(argument, type=Path)
    args = parser.parse_args()
    build(args.tree, args.cartridge, args.output)
