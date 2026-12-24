"""Read the pinned, user-supplied disassembly. Never import or run the game here."""
import json
import re
import subprocess
import sys
from hashlib import sha256
from pathlib import Path

REVISION = 'df2c8e55e7f13e5792482527db9e7c9e4a84c6e1'


def digest(data):
    return sha256(data).hexdigest()


def reference(folder):
    # Git for Windows can check out CRLF without changing any instruction.
    files = {name: (folder / name).read_bytes().replace(b'\r\n', b'\n')
             for name in ('bank_FF.asm', 'bank_ram.inc', 'bank_val.inc')}
    lines = files['bank_FF.asm'].decode().splitlines()
    patterns = (folder / 'CHR_ROM.chr').read_bytes()
    assert len(patterns) == 8192
    memory = {}
    for line in lines:
        m = re.search(r'00:([A-F0-9]{4}): ((?:[A-F0-9]{2} )+)', line)
        if not m:
            continue
        pc = int(m[1], 16)
        if not (0xd555 <= pc < 0xd5f5 or 0xe4ec <= pc < 0xe604 or 0xece6 <= pc < 0xef75):
            continue
        # The listing prints only the first byte of multi-value .byte lines.
        raw = bytes.fromhex(m[2])
        if '.byte' in line:
            raw += bytes(int(x, 16) for x in re.findall(r',\s*\$([0-9A-F]{2})', line.split(';')[0]))
        for i, value in enumerate(raw):
            assert pc+i not in memory
            memory[pc+i] = value

    def block(start, length):
        return bytes(memory[start+i] for i in range(length))

    # F000 decodes the high nibble first and skips the 14th cell of each row.
    stages = []
    for index in range(36):
        name = f'{index+1:02}' if index < 35 else 'FF'
        level = (folder / 'incbin' / 'stages' / f'stage_{name}.bin').read_bytes()
        assert len(level) == 91
        data = bytes(int(c, 16) for j, c in enumerate(level.hex()) if j % 14 != 13)
        if index < 35:
            groups = block(0xe578 + 4*index, 4)
            kinds = block(0xe4ec + 4*index, 4)
            assert sum(groups) == 20
            data += bytes((k-128)//32 for k, n in zip(kinds, groups) for _ in range(n)) + groups
        stages.append(digest(data))

    # ECE6 stores timer periods in big endian, ECFE holds little endian pointers.
    periods = [int.from_bytes(block(i, 2), 'big') for i in range(0xece6, 0xecfe, 2)]
    starts = [int.from_bytes(block(i, 2), 'little') for i in range(0xecfe, 0xed36, 2)]
    ends = sorted(starts + [0xef75])
    tracks = [None if i == 8 else list(block(p, ends[ends.index(p)+1]-p))
              for i, p in enumerate(starts)]
    return dict(revision=REVISION, files={k: digest(v) for k, v in files.items()},
                patterns=digest(patterns), stages=stages,
                palette=(block(0xd565, 16)+block(0xd555, 16)+block(0xd595, 16)).hex(),
                curtain=block(0xd5a5, 16).hex(),
                record=[block(i, 4).hex() for i in range(0xd5b5, 0xd5f5, 16)],
                sound=digest(json.dumps([periods, tracks]).encode()))


if __name__ == '__main__':
    folder = Path(sys.argv[1]).resolve()
    if (folder.parent / '.git').exists():
        head = subprocess.check_output(['git', '-C', folder, 'rev-parse', 'HEAD'], text=True).strip()
        if head != REVISION:
            sys.exit(f'Expected {REVISION}, found {head}')
    if reference(folder) != json.loads(Path(__file__).with_name('source.json').read_text()):
        sys.exit('Source mismatch. Check the revision, local edits and input files.')
    else:
        print('Verified disassembly', REVISION)
