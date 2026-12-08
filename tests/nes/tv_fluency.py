"""Measure the packaged game and audio on a dedicated Android 14 TV."""
import argparse
import gzip
import json
import math
import re
import statistics
import time
from pathlib import Path

import television as tv
from tv_presentation import surface_receipts


SCENES = ('opening', 'battle', 'explosions')
FILES = ('nes.ini', 'tv-fluency.lua', 'tv-fixed', 'tv-stress', 'tv-warm',
         'tv-fluency-clock.jsonl', 'tv-fluency.wav')
TRACE = '/data/misc/perfetto-traces/battlecity-fluency.pftrace'


def write(name, data):
    tv.adb('shell', '-T', 'run-as', tv.PACKAGE, 'sh', '-c', f"'cat > files/{name}'", data=data.encode())


def fixture(labels, directory, scene):
    # Use the regular Start edges and record the same battlefield RAM at frame 560.
    addr = {key: int(value, 16) for value, key in re.findall(r'^al (\w+) \._(\w+)$', labels.read_text(), re.M)}
    lua = Path(__file__).with_name('clock-input.lua').read_text() + f"""
local ram = manager.machine.devices[":maincpu"].spaces.program
local frame = 0
fluency_marker = emu.add_machine_frame_notifier(function()
    frame = frame + 1
    if frame ~= 560 then return end
    local hash = 0
    for address=0,2047 do hash = (hash * 33 + ram:read_u8(address)) & 0xffffffff end
    local file = assert(io.open("{directory}/tv-fixed", "w"))
    file:write(string.format("560,%d,%08x", ram:read_u8({addr['mode']}), hash))
    file:close()
end)
"""
    if scene == 'explosions':
        lua += f'\nlocal mode_address={addr["mode"]}\nlocal tank_address={addr["tanks"]}\n'
        lua += f'local stress_path="{directory}/tv-stress"\n' + Path(__file__).with_name('tv-blast-load.lua').read_text()
    # Keep a single battle running for three wall-clock windows. Replenish lives
    # and intercept only shots entering the headquarters. The game draws each frame.
    lua += f"""
local elapsed=0
fluency_scene=emu.add_machine_frame_notifier(function()
    elapsed=elapsed+1
    if elapsed<=600 and elapsed%60==0 then
        local f=assert(io.open("{directory}/tv-warm","w"))
        f:write(elapsed,",",ram:read_u8({addr['mode']}));f:close()
    end
    if elapsed<561 or ram:read_u8({addr['mode']})~=1 then return end
    if elapsed%4==0 then
        ram:write_u8({addr['lives']},3)
        for i=0,9 do
            local s={addr['shots']}+4*i
            local x,y=ram:read_u8(s),ram:read_u8(s+1)
            if x>=85 and x<=121 and y>=178 then ram:write_u8(s+3,0) end
        end
    end
"""
    if scene == 'opening':
        # Repeat the cartridge's three stage-start channels in the measured windows.
        lua += f"""
    if elapsed%360==0 then
        for cue=1,3 do ram:write_u8({addr['audio_commands']}+cue,1) end
    end
"""
    return lua + 'end)\n'


def underruns(pid, path):
    raw = tv.adb('shell', 'dumpsys', 'media.audio_flinger').decode(errors='replace')
    path.write_text(raw)
    tracks = {}
    for line in raw.splitlines():
        track = re.match(r'^\s*(?:\S+\s+)?(\d+)\s+yes\s+' + re.escape(pid) + r'\s+', line)
        counter = re.search(r'\s(\d+)\s+\d+\s+(?:false|true)\s+\S+', line)
        if track and counter:
            tracks[track[1]] = int(counter[1])
    return tracks


def battlefield_marker():
    last_focus_check = time.monotonic()
    def read():
        nonlocal last_focus_check
        marker = tv.private('cat','files/tv-fixed',check=False).decode().strip()
        if not re.fullmatch(r'560,1,[0-9a-f]{8}', marker):
            if time.monotonic()-last_focus_check >= 30:
                focus = tv.adb('shell','dumpsys','window','displays').decode(errors='replace')
                if any('mCurrentFocus=' in line and 'ShowDialogsActivity' in line for line in focus.splitlines()):
                    tv.adb('shell','input','keyevent','KEYCODE_BACK')
                    tv.start_fixture()
                last_focus_check = time.monotonic()
            return None
        return marker
    return tv.wait(read, bool, 'stage 1 warm-up', interval=4)


def game_buffer():
    dump = tv.adb('shell', 'dumpsys', 'SurfaceFlinger').decode(errors='replace')
    for layer in dump.split('* Layer ')[1:]:
        name = layer.splitlines()[0]
        if tv.PACKAGE in name and 'SurfaceView' in name and '(BLAST)' in name:
            bounds = re.search(r'geomBufferSize=\[0 0 (\d+) (\d+)\]', layer)
            if bounds:
                return tuple(map(int, bounds.groups()))
    raise RuntimeError('No active game SurfaceView buffer')


def measure(scene, labels, directory, out):
    tv.adb('shell', 'am', 'force-stop', tv.PACKAGE)
    config = f'autoboot_delay 0\nautoboot_script {directory}/tv-fluency.lua\nwavwrite {directory}/tv-fluency.wav\n'
    profile = 'tv-fluency-clock.jsonl'
    lua = fixture(labels, directory, scene)
    lua += f'\nlocal directory="{directory}"\n' + Path(__file__).with_name('tv-fluency-clock.lua').read_text()
    write('nes.ini', config)
    write('tv-fluency.lua', lua)
    write(profile, '')
    tv.start_fixture()
    marker = battlefield_marker()
    pid = tv.adb('shell', 'pidof', '-s', tv.PACKAGE).decode().strip()
    config = (b'buffers { size_kb: 16384 } write_into_file: true file_write_period_ms: 500 '
              b'data_sources { config { name: "android.surfaceflinger.frame" } } duration_ms: 180000')
    tv.adb('shell', '-T', 'perfetto', '--txt', '-c', '-', '--detach=bc_fluency', '-o', TRACE, data=config)
    try:
        start_ns = round(float(tv.adb('shell', 'cat', '/proc/uptime').split()[0]) * 1e9)
        size = game_buffer()
        assert size == (256, 240), size
        previous = underruns(pid, out/'audio-start.txt')
        windows = []
        for i in range(1, 4):
            def read():
                lines = tv.private('cat', 'files/'+profile).splitlines(keepends=True)
                return [json.loads(s) for s in lines if s.endswith(b'\n')]
            rows = tv.wait(read, lambda rows: len(rows) >= i, f'{scene} window {i}', interval=3)
            row = rows[i-1]
            assert row['run'] == i and row['wall'] >= 30 and row['samples'] and row['frames'], row
            row['bufferWidth'], row['bufferHeight'] = size
            tracks = underruns(pid, out/f'audio-{i}.txt')
            delta = (sum(tracks.values())-sum(previous.values())
                     if tracks and tracks.keys() == previous.keys() else None)
            previous = tracks
            row.update(gameSpeed=row['emu']/row['wall'], pcmSpeed=row['samples']/row['sampleRate']/row['wall'],
                       trackUnderrunDelta=delta)
            print(scene, i, round(row['gameSpeed'], 4), round(row['pcmSpeed'], 4), delta, flush=True)
            windows.append(row)
    finally:
        tv.adb('shell', 'perfetto', '--attach=bc_fluency', '--stop', check=False)
    trace = tv.adb('exec-out', 'cat', TRACE)
    (out/'display.pftrace.gz').write_bytes(gzip.compress(trace, mtime=0))
    layers = surface_receipts(trace, tv.PACKAGE)
    stamps = sorted({t for frames in layers.values() for t in frames.values() if t > 0})
    for i, row in enumerate(windows):
        # Sample the display independently from warm-up, using its boot clock.
        begin = start_ns + i*30_000_000_000
        times = [t for t in stamps if begin <= t < begin + 30_000_000_000]
        gaps = sorted((b-a)/1e6 for a,b in zip(times,times[1:]))
        row['displayFrames'] = len(times)
        row['medianFrameMs'] = statistics.median(gaps) if gaps else None
        row['p95FrameMs'] = gaps[math.ceil(.95*len(gaps))-1] if gaps else None
        row['longestFrameMs'] = max(gaps, default=None)
        if not gaps:
            raise RuntimeError(f'No usable display receipts in {scene} window {i+1}')
        row['realtime'] = 0.99 <= row['gameSpeed'] <= 1.01 and 0.99 <= row['pcmSpeed'] <= 1.01
    if scene == 'explosions':
        assert int(tv.private('cat','files/tv-stress')) >= 720
    return {'scene': scene, 'battle': marker, 'audioSource': 'cartridge WAV', 'windows': windows}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('apk', 'labels', 'results'):
        parser.add_argument(arg, type=Path)
    parser.add_argument('--scene', nargs='+', choices=SCENES, default=SCENES)
    args = parser.parse_args()
    markers = set()
    tv.adb('install','-r',str(args.apk))
    args.results.mkdir(parents=True, exist_ok=True)
    tv.verify_install(args.apk, args.results)
    tv.private('mkdir','-p','files')
    directory = tv.private('pwd').decode().strip() + '/files'
    for name in FILES:
        if tv.private('ls','-d','files/'+name,check=False).strip() == ('files/'+name).encode():
            raise RuntimeError('Use a clean TV test profile: found '+name)
    for scene in args.scene:
        out = args.results/scene
        out.mkdir(exist_ok=True)
        (out/'result.json').unlink(missing_ok=True)
        try:
            result = measure(scene, args.labels, directory, out)
            markers.add(result['battle'])
            assert len(markers) == 1, markers
            (out/'result.json').write_text(json.dumps(result, indent=2)+'\n')
        except Exception:
            for name in ('tv-fixed', 'tv-warm', 'tv-fluency-clock.jsonl'):
                (out/(name+'.last')).write_bytes(tv.private('cat','files/'+name,check=False))
            raise
        finally:
            tv.adb('shell','am','force-stop',tv.PACKAGE)
            tv.private('rm','-f',*['files/'+name for name in FILES])
            tv.adb('shell','rm','-f',TRACE)


if __name__ == '__main__':
    main()
