"""Pack the supplied tile, map and audio data as read-only native arrays."""
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

# Original 5-by-7 lettering and pixel art for this cartridge.
LETTERS = {
    "A":"0e11111f111111", "B":"1e11111e11111e", "C":"0f10101010100f",
    "D":"1e11111111111e", "E":"1f10101e10101f", "F":"1f10101e101010",
    "G":"0f10101311110f", "H":"1111111f111111", "I":"0e04040404040e",
    "J":"0702020212120c", "K":"11121418141211", "L":"1010101010101f",
    "M":"111b1515111111", "N":"11191915131311", "O":"0e11111111110e",
    "P":"1e11111e101010", "Q":"0e11111115120d", "R":"1e11111e141211",
    "S":"0f10100e01011e", "T":"1f040404040404", "U":"1111111111110e",
    "V":"11111111110a04", "W":"1111111515150a", "X":"11110a040a1111",
    "Y":"11110a04040404", "Z":"1f01020408101f",
    "0":"0e11131519110e", "1":"040c040404040e", "2":"0e11010204081f",
    "3":"1e01010e01011e", "4":"02060a121f0202", "5":"1f10101e01011e",
    "6":"0e10101e11110e", "7":"1f010204080808", "8":"0e11110e11110e",
    "9":"0e11110f01010e", ">":"00080402040800", "-":"0000001f000000",
}


# OAM IDs for each grade in up/right/down/left order. Bit 3 selects the
# second tread and bit 7 selects the right column; the remaining slots hold
# effects and the single-tile title, tally and construction sprites.
POSE_TILES = (1,3,5,7, 17,19,21,23, 33,35,37,39, 49,51,65,66,
              67,81,82,83, 84,97,98,99, 100,113,114,115, 116,117,118,119)


def art(logo_map):
    bank = bytearray(8192)
    assets = json.loads((HERE / 'pixels.json').read_text())
    bitmap = assets.__getitem__

    def colors(rows, mapping):
        return [row.translate(str.maketrans(mapping)) for row in rows]

    def tile(index, rows):
        assert len(rows) == 8 and all(len(row) == 8 for row in rows)
        for plane in range(2):
            for y, row in enumerate(rows):
                bank[index * 16 + plane * 8 + y] = sum(
                    ((int(pixel) >> plane) & 1) << (7 - x) for x, pixel in enumerate(row))

    for char, glyph in LETTERS.items():
        rows = [''.join('3' if value & (1 << bit) else '0' for bit in range(6, -1, -1)) + '0'
                for value in bytes.fromhex(glyph)]
        tile(ord(char), rows + ['00000000'])
    font = assets['FONT']
    for ch, rows in font.items():
        if ord(ch) < 96 or ch == "©":
            tile(169 if ch == "©" else ord(ch), colors(rows, {'1':'3'}))
    tile(ord('<'),colors(bitmap('ARROW'),{'1':'3','.':'0'}))
    tile(ord('>'),colors(bitmap('ARROW_RIGHT'),{'1':'3','.':'0'}))
    tile(20,['00000000']*3+['33333333']*2+['00000000']*3)
    brick = ['22223222', '11113211', '11113211', '33333333', '32222222', '32111111', '32111111', '33333333']
    tile(1, brick)
    for mask in range(1,16):
        tile(224+mask, [''.join(brick[y][x] if mask & (1 << (2*(y//4)+x//4)) else '0'
                                  for x in range(8)) for y in range(8)])
    tile(2, ['22222222', '22222221', '22333311', '22333311', '22333311', '22333311', '22111111', '21111111'])
    tile(3, colors(assets['WATER'], {'B':'3','G':'2','W':'1'}))
    tile(4, assets['FOREST'])
    tile(5, colors(assets['ICE'], {'G':'1','L':'2','W':'3'}))
    tile(6, ['00000000','30000003','23022032','22333322','02233220','00233200','02300320','00000000'])
    tile(7, ['11111111'] * 8)  # Gray surround.
    tile(12, colors(assets['ENEMY_ICON'], {'B':'0','M':'3','R':'2'}))
    tile(14, ['33333333'] * 8)
    tile(22, colors(assets['LIFE_ICON'], {'B':'1','M':'3'}))
    flag = colors(assets['FLAG'], {'B':'0','M':'3','R':'1'})
    for q in range(4):
        x, y = 8*(q%2), 8*(q//2)
        tile(24+q, [row[x:x+8] for row in flag[y:y+8]])
    for first, chars in [(200,'0123456789P'),(212,'STAGE'),(240,'0123456789')]:
        for offset, char in enumerate(chars):
            rows = [''.join('0' if value & (1 << bit) else '3' for bit in range(6,-1,-1))+'3'
                    for value in bytes.fromhex(LETTERS[char])]
            tile(first+offset,rows+['33333333'])
    # All large lettering uses the same deduplicated 8px tiles.
    logo_tiles = {}
    for line in ('BATTLE','CITY','GAME','OVER','HISCORE','0123456789'):
        for tile_y in range(4):
            for tile_x in range(4*len(line)):
                char=line[tile_x//4]
                dx = 4 if line in ('CITY','GAME','OVER') else 0
                dy = 4 if line in ('OVER','HISCORE') else 0
                fill = '1' if line in ('HISCORE','0123456789') else '2'
                rows = []
                for j in range(8):
                    y = tile_y*8+j-dy
                    row = ''
                    for i in range(8):
                        x = (tile_x%4)*8+i+dx
                        col = x//4
                        ink = y>=0 and col<8 and font[char][y//4][col]=='1'
                        mortar = (x+4*(y//4))%8==4 or y%4==3
                        row += ('3' if mortar else fill) if ink else '0'
                    rows.append(row)
                key = tuple(rows)
                if key not in logo_tiles:
                    index=96+len(logo_tiles)
                    assert index<160
                    logo_tiles[key]=index
                    tile(index,rows)
                logo_map.append(logo_tiles[key])
    logo = colors(bitmap('NAMCOT'), {'.':'0', '1':'2'})
    for part in range(9):
        tile(160+part, [row[8*part:8*part+8] for row in logo])
    eagle = colors(assets['EAGLE'], {'.':'0','S':'2','W':'3'})
    for q in range(4):
        x,y=8*(q%2),8*(q//2)
        tile(8+q,[row[x:x+8] for row in eagle[y:y+8]])
    debris=colors(bitmap('DESTROYED_BASE'),{'.':'0','S':'1','W':'3'})
    for q in range(4):
        x,y=8*(q%2),8*(q//2)
        tile(16+q,[row[x:x+8] for row in debris[y:y+8]])
    def square(index, rows):
        for q in range(4):
            x,y = 8*(q&1),8*(q>>1)
            tile(index+q,[row[x:x+8] for row in rows[y:y+8]])
    # White spawn flash measured at both stage-one spawn points on Switch.
    # Each list gives the horizontal radius by distance from the middle row.
    star_radii = ((4,1,0,0,0), (5,2,1,0,0,0),
                  (6,3,1,1,0,0,0), (7,4,2,1,1,0,0,0))
    for phase, radii in enumerate(star_radii):
        rows = []
        for y in range(16):
            dy = abs(y-8)
            radius = radii[dy] if dy < len(radii) else -1
            rows.append(''.join('3' if abs(x-7) <= radius else '0' for x in range(16)))
        square(416+phase*4, rows)
    # The two white shield outlines alternate around the player sprite.
    for phase, rows in enumerate(assets['SHIELD_FRAMES']):
        square(432 + phase*4, colors(rows, {'.':'0','W':'3'}))
    # One NES sprite per shell. Left is the horizontal reflection of right.
    # Keep the uneven anchor of the original 8×16 sprite in an 8×8 cell.
    for index, shape in ((440, ('00002000','00022200','00022200','00022200')),
                         (510, ('00222000','00222200','00222000','00000000')),
                         (511, ('00022200','00022200','00022200','00002000'))):
        tile(index, ['00000000']*4 + list(shape))
    for phase, radius in enumerate((7,5,3)):
        tile(442+phase, [''.join('3' if abs(2*x-7)+abs(2*y-7)<radius else
                                 '2' if abs(2*x-7)==abs(2*y-7)<=radius else '0'
                                 for x in range(8)) for y in range(8)])
    tile(441, ['33333333','30000003','30000003','30000003','30000003','30000003','30000003','33333333'])
    for kind, name in enumerate(('star', 'helmet', 'timer', 'tank', 'grenade', 'shovel')):
        square(384 + 4*kind, colors(assets['POWER_UP_BITMAPS'][name], dict(zip('.CSW','0123'))))
    explosions=[colors(rows,{'.':'0','D':'1','R':'2','W':'3'}) for rows in bitmap('EXPLOSION_FRAMES')]
    for index,rows in zip((152,156),explosions[:2]):
        square(256+index,rows)
    for i, ch in enumerate('PAUSEGAMEOVER'):
        bits=bytes.fromhex(LETTERS[ch])
        rows=[''.join('2' if value & (1<<x) else '0' for x in range(6,-1,-1))+'0' for value in bits]
        tile(445+i,rows+['00000000'])
    for i in range(5):
        tile(445+i,colors([row.ljust(40,'.')[i*8:i*8+8] for row in (bitmap('PAUSE')+['.'*40]*8)[:8]],{'.':'0','R':'2'}))
    for phase,rows in enumerate(explosions[3:]):
        for q in range(4):
            x,y=16*(q&1),16*(q>>1)
            square(458+phase*16+q*4,[row[x:x+16] for row in rows[y:y+16]])
    for k in range(5):
        rows=bitmap('POINT_BITMAPS')[str((k+1)*100)]
        square(490+4*k,colors(rows,{'.':'0','W':'3'}))
    # Sprite columns are 8x16, background cells are 8x8.
    # Bit 0 of an OAM tile selects a pattern table. The other column of each
    # 16x16 object is 128 IDs away, so both columns have the same addressing.
    background = bytes(bank[:4096])
    effects = bytes(bank[4096:])
    bank = bytearray(8192)

    def column(raw, top, bottom):
        start = ((raw & 1)*256 + (raw & 254))*16
        bank[start:start+32] = top + bottom

    def effect_tile(index):
        return effects[16*index:16*index+16]

    for index in (*range(128,184,4), *range(202,254,4)):
        raw = index + 8 if index < 184 else index - 64
        column(raw, effect_tile(index), effect_tile(index+2))
        column(raw ^ 128, effect_tile(index+1), effect_tile(index+3))
    singles = {184:0, 254:2, 255:4, 186:6, 187:53, 188:55, 185:72}
    singles.update((189+i, 196+i) for i in range(5))
    singles.update((194+i, 85+i) for i in range(4))
    singles.update((198+i, 101+i) for i in range(4))
    for old, raw in singles.items():
        column(raw, effect_tile(old), bytes(16))

    for kind, poses in enumerate(assets['TANKS']):
        for facing, direction in enumerate(('up', 'right', 'down', 'left')):
            for tread, bitmap_rows in enumerate(poses[direction]):
                rows = colors(bitmap_rows, dict(zip('.DYHCSW', '0123123')))
                if kind < 4 and facing % 2:
                    rows = ['0'*16] + rows[:-1]  # y=8 horizontal muzzle in Switch captures
                if facing >= 2:
                    rows = [row[::-1] for row in rows[::-1]]  # OAM flips the stored pose back
                raw = POSE_TILES[4*kind + facing] + 8*tread
                for x, tile_id in ((0, raw), (8, raw ^ 128)):
                    start = (tile_id & 1)*256 + (tile_id & 254)
                    tile(start, [row[x:x+8] for row in rows[:8]])
                    tile(start+1, [row[x:x+8] for row in rows[8:]])
                # The menu cursor and tally draw four isolated 8x8 pieces.
                if (kind == 0 and facing == 1 or kind >= 4 and facing == 0) and tread == 0:
                    first = 68 if kind == 0 else 61 + 16*(kind-4)
                    for q in range(4):
                        x, y = 8*(q%2), 8*(q//2)
                        raw = first + q
                        tile((raw & 1)*256 + (raw & 254), [row[x:x+8] for row in rows[y:y+8]])
    return background + bank


def catalogue():
    data = json.loads((HERE / 'stages.json').read_text())
    maps, queues = data['maps'], data['queues']
    assert len(maps) == len(queues) == 35
    out = bytearray()
    for board in maps:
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

    logo = bytearray()
    tiles = art(logo)
    array('tiles', tiles, 16)
    array('poses', POSE_TILES)
    array('large_letters', logo)
    levels = catalogue()
    array('maps', levels[:2975], 85)
    array('enemies', levels[2975:3150], 5)
    array('enemy_groups', levels[3150:], 4)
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
