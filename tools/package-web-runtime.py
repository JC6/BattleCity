"""Package the compiled Web runtime and its matching cartridge identity for static hosting."""
import argparse
import json
from base64 import b64encode
from compression import zstd
from hashlib import sha256
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile


def build(tree, cartridge, output):
    repo = Path(__file__).resolve().parents[1]
    browser = repo / 'runtime/browser'
    images = repo / 'runtime/android/src/main/res'
    wasm = (tree / 'battlecity.wasm').read_bytes()
    part_size = 2 * 1024 * 1024
    with ZipFile(output, 'w', compression=ZIP_DEFLATED) as archive:
        def asset(data, suffix):
            digest = sha256(data).hexdigest()
            name = f'core/{digest}.{suffix}'
            if name not in archive.namelist():
                archive.writestr(name, data, compress_type=ZIP_STORED if suffix == 'bin' else ZIP_DEFLATED)
            return dict(hash=digest, size=len(data))

        # Each frame can be verified, decoded and compiled before the next arrives.
        parts = [asset(zstd.compress(wasm[start:start+part_size], level=18), 'bin')
                 for start in range(0, len(wasm), part_size)]
        shell = (browser / 'index.html').read_bytes()
        for token, png in ((b'@TITLE_PNG@', browser / 'title.png'),
                           (b'@ICON_PNG@', images / 'drawable-xhdpi/game_icon.png')):
            shell = shell.replace(token, b'data:image/png;base64,' + b64encode(png.read_bytes()))
        manifest = dict(shell=sha256(shell).hexdigest(), parts=parts, partSize=part_size,
                        size=len(wasm), sha256=sha256(wasm).hexdigest(),
                        decoder=asset((tree / 'decoder.wasm').read_bytes(), 'wasm'),
                        cartridge=asset(cartridge.read_bytes(), 'nes'),
                        script=asset((tree / 'battlecity.js').read_bytes(), 'js'))
        html = shell.decode().replace('@CORE_MANIFEST@', json.dumps(manifest, separators=(',', ':')))
        html = html.replace('@CARTRIDGE_SHA256@', manifest['cartridge']['hash'])
        archive.writestr('index.html', html)
        for file in (browser / 'offline.js',
                     *(images / f'drawable-nodpi/battle_{name}.jpg' for name in ('surround', 'stars', 'symbols'))):
            archive.write(file, file.name)
        for license in (repo / 'LICENSE', repo / 'runtime/cartridge/NOTICE', repo / 'runtime/Menu-Font-LICENSE.txt'):
            archive.write(license, 'licenses/' + license.name)
        for license in (tree / 'COPYING', *sorted((tree / 'docs/legal').iterdir())):
            archive.write(license, 'licenses/MAME/' + license.name)
        archive.write(tree / '3rdparty/zstd/LICENSE', 'licenses/zstd/LICENSE')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ('tree', 'cartridge', 'output'):
        parser.add_argument(argument, type=Path)
    args = parser.parse_args()
    build(args.tree, args.cartridge, args.output)
