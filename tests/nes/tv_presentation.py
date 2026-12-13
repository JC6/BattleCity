"""Read Android SurfaceView display timestamps from a Perfetto trace."""
import re
from collections import defaultdict


def varint(raw, position):
    value = 0
    for shift in range(0, 70, 7):
        if position >= len(raw):
            raise ValueError('truncated protobuf varint')
        byte = raw[position]
        position += 1
        value |= (byte & 127) << shift
        if byte < 128:
            return value, position
    raise ValueError('invalid protobuf varint')


def fields(raw):
    position = 0
    while position < len(raw):
        tag, position = varint(raw, position)
        number, wire = tag >> 3, tag & 7
        if number == 0:
            raise ValueError('invalid protobuf field number')
        if wire == 0:
            value, position = varint(raw, position)
        else:
            if wire == 2:
                size, position = varint(raw, position)
            elif wire in (1, 5):
                size = 8 if wire == 1 else 4
            else:
                raise ValueError('unexpected protobuf wire type')
            end = position + size
            if end > len(raw):
                raise ValueError('truncated protobuf field')
            value = raw[position:end]
            position = end
        yield number, value


def is_game_surface(name, package):
    # A second installation such as <package>.runtime can own a different buffer.
    return ('SurfaceView' in name and 'Background for SurfaceView' not in name
            and re.search(r'(?<![\w.])' + re.escape(package) + r'(?![\w.])', name) is not None)


def surface_receipts(raw, package):
    # TracePacket.graphics_frame_event (57), BufferEvent.PRESENT_FENCE (8).
    layers = defaultdict(dict)
    clocks = []
    for number, packet in fields(memoryview(raw)):
        if number != 1:
            continue
        packet = dict(fields(packet))
        if 6 in packet:
            snapshot = {clock[1]: clock[2] for n, value in fields(packet[6]) if n == 1
                        for clock in [dict(fields(value))]}
            if 3 in snapshot and 6 in snapshot:
                clocks.append((snapshot[6], snapshot[3]))  # BOOTTIME and MONOTONIC
        if 57 not in packet or 8 not in packet:
            continue
        event = dict(fields(packet[57]))
        buffer = dict(fields(event.get(1, b'')))
        name = bytes(buffer.get(3, b'')).decode(errors='replace')
        if buffer.get(2) != 8 or 1 not in buffer or not is_game_surface(name, package):
            continue
        observed = layers[name]
        frame = buffer[1]
        # For a duration event the fence signals at its end. Duplicate observations
        # cannot identify a unique presentation of this buffer frame.
        stamp = packet[8] + buffer.get(4, 0)
        observed[frame] = (stamp, packet.get(58, 6)) if frame not in observed else None
    stamps = set()
    for frames in layers.values():
        for receipt in frames.values():
            if receipt is None:
                continue
            stamp, clock = receipt
            if clock == 6:
                stamp = monotonic_ns(stamp, clocks)
            elif clock != 3:
                raise ValueError(f'Unsupported SurfaceFlinger clock {clock}')
            stamps.add(stamp)
    return sorted(stamps), clocks


def monotonic_ns(boot_ns, clocks):
    if not clocks:
        raise ValueError('Trace lacks a BOOTTIME/MONOTONIC clock snapshot')
    boot, mono = min(clocks, key=lambda pair: abs(pair[0]-boot_ns))
    return boot_ns + mono - boot
