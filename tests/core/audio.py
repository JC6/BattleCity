"""Independent, test-only reader of the pinned FC sound commands."""
import csv


def notes(track, periods):
    channel, control, sweep, length = track[:4]
    # One tick to install the command, then EA7E writes the first note.
    pos, tick, duration = (5 if channel == 4 else 4), 2, 0
    loops = {}
    while tick < 640:
        op = track[pos]
        pos += 1
        if op <= 0x60:
            if not duration:
                raise ValueError('Missing note duration')
            if op != 0x60:
                pitch, octave = divmod(op, 8)
                high, low = divmod(periods[pitch] >> octave, 256)
                yield tick, (channel-1, control, sweep, low, (length & 0xf8) | high)
            tick += duration
        elif op < 0xe8:
            duration = op-0x60
        elif op == 0xe8:
            # The driver reads stop one tick before it would write the next note.
            return tick-1
        elif op in (0xea, 0xee):
            control = (control & (0xc0 if op == 0xea else 0)) | track[pos]
            pos += 1
        elif op == 0xef:
            loops.clear()
        elif 0xf0 <= op <= 0xf2:
            count, target = track[pos:pos+2]
            loops[op] = (loops.get(op, 0) + 1) % count
            pos = target if loops[op] else pos+2
        elif op == 0xf9:
            pos = track[pos]
        else:
            raise ValueError(f'Unverified opcode {op:#x}')


def duration(music, slot):
    stream = notes(music['tracks'][slot], music['periods'])
    try:
        while True:
            next(stream)
    except StopIteration as end:
        return end.value


def check_sound(check, music):
    expected = [(slot, tick, *note) for slot, track in enumerate(music['tracks']) if track
                for tick, note in notes(track, music['periods'])]
    actual = csv.reader(check('sound').decode().splitlines())
    peak = drift = 0
    last = {}
    for event, row in zip(expected, actual, strict=True):
        values = list(map(int, row))
        if tuple(values[:3] + values[3::2]) != event:
            raise ValueError(f'Audio {values} expected {event}')
        slot = event[0]
        # Relative to entry into the project's audio update, with no PPU transfer.
        # Four writes per retrigger. The idle slot and register costs are a
        # platform timing contract, independent of the absolute CPU clock.
        for reg, (at, delta) in enumerate(zip(values[4::2], (0, 9, 19, 28), strict=True)):
            offset = at - (23 * slot + 86 + delta)
            peak = max(peak, abs(offset))
            drift = max(drift, abs(offset - last.get((slot, reg), offset)))
            last[slot, reg] = offset
    if peak > 128 or drift > 6:
        raise ValueError(f'Audio offsets {peak}, {drift} cycles')
    return len(expected), peak, drift
