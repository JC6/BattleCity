"""Pack the supplied tile, map and audio data as read-only native arrays."""
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def catalogue():
    data = json.loads((HERE / 'stages.json').read_text())
    maps, queues = data['maps'], data['queues']
    assert len(maps) == len(queues) == 35
    out = bytearray()
    for board in [*maps, data['demo']]:
        assert len(board) == 13 and all(len(row) == 13 for row in board)
        assert all(0 <= value <= 13 for row in board for value in row)
        cells = [value for row in board for value in row] + [0]
        out.extend(a | (b << 4) for a, b in zip(cells[::2], cells[1::2]))
    for queue in queues:
        assert len(queue) == 20 and all(0 <= value <= 3 for value in queue)
        for i in range(0, len(queue), 4):
            out.append(sum(kind << (2 * lane) for lane, kind in enumerate(queue[i:i + 4])))
    # Each stage advances through four slots, including empty waves. Their
    # remaining counts also participate in the cartridge's random sequence.
    groups = [
        (18,2,0,0), (2,4,0,14), (14,4,0,2), (10,5,2,3), (5,2,8,5),
        (7,2,9,2), (3,4,6,7), (7,2,4,7), (6,4,7,3), (12,2,4,2),
        (5,6,4,5), (8,6,0,6), (8,8,0,4), (10,4,0,6), (2,0,10,8),
        (16,0,2,2), (2,2,8,8), (4,2,6,8), (4,8,4,4), (8,2,2,8),
        (8,2,6,4), (8,6,2,4), (6,0,4,10), (4,2,4,10), (2,8,0,10),
        (6,6,4,4), (2,8,8,2), (2,1,15,2), (10,4,0,6), (4,8,4,4),
        (3,8,6,3), (8,6,2,4), (4,8,4,4), (4,10,0,6), (4,6,0,10),
    ]
    for queue, counts in zip(queues, groups, strict=True):
        offset = 0
        for count in counts:
            assert len(set(queue[offset:offset + count])) <= 1
            offset += count
        assert offset == len(queue)
        out.extend(counts)
    return out


def _expand(track, periods):
    channel, control, sweep, length = track[:4]
    offset = 5 if channel == 4 else 4
    regs = [control, sweep, 0, length]
    duration = 0
    counters = [0, 0, 0]
    positions = {}
    notes = []
    while offset < len(track):
        # A recurring decoder state identifies the beginning of an engine loop.
        state = (offset, duration, tuple(counters), tuple(regs))
        if state in positions:
            return notes, positions[state]
        positions[state] = len(notes)
        op = track[offset]
        offset += 1
        if op < 0x60:
            timer = periods[op >> 3] >> (op & 7)
            regs[2] = timer & 255
            regs[3] = (regs[3] & 0xf8) | (timer >> 8)
            assert 0 < duration < 256
            notes.append([duration, *regs, 1])
        elif op == 0x60:
            notes.append([duration, *regs, 0])
        elif op < 0xe8:
            duration = op - 0x60
        elif op == 0xe8:
            return notes, None
        elif op == 0xef:
            counters = [0, 0, 0]
            notes.append([120])
        elif 0xf0 <= op <= 0xf2:
            counter = op - 0xf0
            repeat, target = track[offset:offset + 2]
            offset += 2
            counters[counter] += 1
            if counters[counter] == repeat:
                counters[counter] = 0
                notes.append([124 + counter])
            else:
                notes.append([121 + counter])
                offset = target
        elif op == 0xf9:
            offset = track[offset]
        elif op in (0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee):
            value = track[offset]
            offset += 1
            if op == 0xec:
                regs[1] = value
            elif op == 0xed:
                regs[3] = value
            else:
                mask = {0xe9: 0x3f, 0xea: 0xc0, 0xeb: 0xf0, 0xee: 0}[op]
                regs[0] = (regs[0] & mask) | value
        else:
            raise ValueError(f'unknown audio opcode {op:#x}')
    raise ValueError('unterminated audio track')


def generate(out):
    def array(name, items, width=0):
        if width:
            rows = ['{' + ','.join(map(str,items[i:i+width])) + '}' for i in range(0,len(items),width)]
            name += f'[][{width}]'
        else:
            rows = [','.join(map(str,items[i:i+24])) for i in range(0,len(items),24)]
            name += '[]'
        print('constexpr u8 ' + name + ' = {', ',\n'.join(rows), '};', file=out)

    # The upper pattern table is also used for background characters.
    tiles = (HERE / 'patterns.chr').read_bytes()
    assert len(tiles) == 512 * 16
    array('tiles', tiles, 16)
    levels = catalogue()
    boundary = 36 * 85
    array('maps', levels[:boundary], 85)
    array('enemies', levels[boundary:boundary+175], 5)
    array('enemy_groups', levels[boundary+175:], 4)
    music = json.loads((HERE/'audio-cues.json').read_text())
    offsets, stream = [], [[0]*6]
    for track in music['tracks']:
        offsets.append(len(stream) if track else 0)
        if track:
            notes, loop = _expand(track, music['periods'])
            for note in notes:
                stream.append(note+[0]*(6-len(note)))
            target = 0 if loop is None else offsets[-1]+loop
            stream.append([0, target & 255, target >> 8, 0, 0, 0])
    array('channels', [track[0]-1 if track else 0 for track in music['tracks']])
    print('constexpr u16 offsets[] = {', ','.join(map(str,offsets)), '};', file=out)
    array('notes', sum(stream, []), 6)


if __name__ == '__main__':
    with Path(sys.argv[1]).open('w') as output:
        generate(output)
