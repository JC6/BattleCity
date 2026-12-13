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
from tv_presentation import is_game_surface, monotonic_ns, surface_receipts


SCENES = ('opening', 'battle', 'explosions')
FILES = ('nes.ini', 'tv-fluency.lua', 'tv-fixed', 'tv-stress', 'tv-warm',
         'tv-fluency-clock.jsonl', 'tv-fluency.wav', 'tv-fluency-ready')
TRACE = '/data/misc/perfetto-traces/battlecity-fluency.pftrace'


def write(name, data):
    tv.adb('shell', '-T', 'run-as', tv.PACKAGE, 'sh', '-c', f"'cat > files/{name}'", data=data.encode())


def fixture(labels, directory, scene):
    # Use the regular Start edges and record the same battlefield RAM at frame 560.
    addr = {key: int(value, 16) for value, key in re.findall(r'^al (\w+) \._(\w+)$', labels.read_text(), re.M)}
    lua = Path(__file__).with_name('clock-input.lua').read_text() + f"""
fluency_events, fluency_battle_frames = 0, 0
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
    fluency_battle_frames = fluency_battle_frames + 1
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
        fluency_events = fluency_events + 1
        for cue=1,3 do ram:write_u8({addr['audio_commands']}+cue,1) end
    end
"""
    return lua + 'end)\n'


def audio_sample(pid):
    # Both reads run on the device. /proc/uptime truncates to 10 ms.
    dump = tv.adb('shell', 'cat /proc/uptime; dumpsys media.audio_flinger; cat /proc/uptime').decode(errors='replace')
    first, *lines, last = dump.splitlines()
    tracks = {}
    for line in lines:
        track = re.match(r'^\s*(?:\S+\s+)?(\d+)\s+yes\s+' + re.escape(pid) + r'\s+', line)
        counter = re.search(r'\s(\d+)\s+\d+\s+(?:false|true)\s+\S+', line)
        if track and counter:
            tracks[track[1]] = int(counter[1])
    return dict(beforeBootNs=round(float(first.split()[0])*1e9),
                afterBootNs=round(float(last.split()[0])*1e9)+10_000_000, tracks=tracks)


def underrun_delta(samples, begin, end):
    # Stable readings bracketing each boundary establish its exact counter.
    # A track change, reset or ambiguous boundary leaves the result unknown.
    before = [i for i,s in enumerate(samples) if s['after'] <= begin]
    after = [i for i,s in enumerate(samples) if s['before'] >= end]
    if not before or not after:
        return None
    span = samples[before[-1]:after[0]+1]
    first = next((s for s in span if s['before'] >= begin), None)
    last = next((s for s in reversed(span) if s['after'] <= end), None)
    if not first or not last or first['after']>end or last['before']<begin or not span[0]['tracks']:
        return None
    if first['tracks'] != span[0]['tracks'] or last['tracks'] != span[-1]['tracks']:
        return None
    for a,b in zip(span,span[1:]):
        if a['tracks'].keys() != b['tracks'].keys() or any(b['tracks'][k]<v for k,v in a['tracks'].items()):
            return None
    return sum(last['tracks'].values()) - sum(first['tracks'].values())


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
        if '(BLAST)' in name and is_game_surface(name, tv.PACKAGE):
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
    if not pid.isdecimal():
        raise ValueError('Missing game process')
    size = game_buffer()
    if size != (256, 240):
        raise ValueError(f'Unexpected game buffer {size}')
    config = (b'buffers { size_kb: 16384 } write_into_file: true file_write_period_ms: 500 '
              b'data_sources { config { name: "android.surfaceflinger.frame" } } duration_ms: 180000')
    tv.adb('shell', '-T', 'perfetto', '--txt', '-c', '-', '--detach=bc_fluency', '-o', TRACE, data=config)
    try:
        audio = [audio_sample(pid)]
        write('tv-fluency-ready', '1')
        def read():
            lines = tv.private('cat', 'files/'+profile).splitlines(keepends=True)
            audio.append(audio_sample(pid))
            return [json.loads(line) for line in lines if line.endswith(b'\n')]
        for count in (1, 2, 3):
            windows = tv.wait(read, lambda rows: len(rows)>=count, f'{scene} window {count}', interval=2)
        audio.append(audio_sample(pid))
    finally:
        tv.adb('shell', 'perfetto', '--attach=bc_fluency', '--stop', check=False)
    trace = tv.adb('exec-out', 'cat', TRACE)
    (out/'display.pftrace.gz').write_bytes(gzip.compress(trace, mtime=0))
    (out/'audio-counters.json').write_text(json.dumps(audio)+'\n')
    for row in windows:
        row['bufferWidth'], row['bufferHeight'] = size
    result = dict(scene=scene, battle=marker, audioSource='cartridge WAV', windows=windows)
    summarize(result, scene, trace, audio)
    return result


def summarize(result, scene, trace, audio):
    if (result['scene'] != scene or not re.fullmatch(r'560,1,[0-9a-f]{8}', result['battle'])
            or result['audioSource'] != 'cartridge WAV' or len(result['windows']) != 3):
        raise ValueError(f'Incomplete {scene} measurement')
    stamps, clocks = surface_receipts(trace, tv.PACKAGE)
    # A monotonic display trace is usable even when the OS omits clock pairs for audio.
    samples = [dict(before=monotonic_ns(s['beforeBootNs'], clocks), after=monotonic_ns(s['afterBootNs'], clocks),
                    tracks=s['tracks']) for s in audio] if clocks else []
    prior_end = None
    prior_sample = None
    for i, row in enumerate(result['windows'], 1):
        begin, end = row['startNs'], row['endNs']
        wall, emu = row['wall'], row['emu']
        if not (row['run']==i and 0<begin<end and (prior_end is None or prior_end==begin)
                and 30<=wall and abs((end-begin)/1e9-wall)<.001 and emu>0
                and 0<=row['startSample']<row['endSample'] and row['endSample']-row['startSample']==row['samples']
                and (prior_sample is None or prior_sample==row['startSample']) and row['sampleRate']>0 and 0<row['battleFrames']<=row['frames']
                and (row['sceneEvents']==0 if scene=='battle' else row['sceneEvents']>0)
                and (row['bufferWidth'],row['bufferHeight'])==(256,240)):
            raise ValueError(f'Invalid {scene} window {i}')
        prior_end, prior_sample = end, row['endSample']
        pcm = row['samples']/row['sampleRate']
        if not abs(pcm-emu)<.2:
            raise ValueError(f'{scene} window {i}: PCM and game clock disagree')
        times = [t for t in stamps if begin<=t<end]
        gaps = sorted((b-a)/1e6 for a,b in zip(times,times[1:]))
        if not gaps:
            raise ValueError(f'No display intervals in {scene} window {i}')
        row.update(gameSpeed=emu/wall, pcmSpeed=pcm/wall, displayFrames=len(times),
                   medianFrameMs=statistics.median(gaps), p95FrameMs=gaps[math.ceil(.95*len(gaps))-1],
                   longestFrameMs=gaps[-1], trackUnderrunDelta=underrun_delta(samples, begin, end))
        row['realtime'] = .99<=row['gameSpeed']<=1.01 and .99<=row['pcmSpeed']<=1.01
    return result['windows']


def exercise(apk, labels, results, scenes=SCENES):
    markers = set()
    results.mkdir(parents=True, exist_ok=True)
    tv.verify_install(apk, results)
    def prop(name):
        return tv.adb('shell', 'getprop', name).decode().strip()
    device = dict(api=int(prop('ro.build.version.sdk')), cpuAbi=prop('ro.product.cpu.abi'),
                  emulator='1' in (prop('ro.boot.qemu'), prop('ro.kernel.qemu')))
    if device['api'] != 34 or not device['cpuAbi']:
        raise ValueError(f'Expected Android 14 TV, got {device}')
    (results/'device.json').write_text(json.dumps(device)+'\n')
    tv.private('mkdir','-p','files')
    directory = tv.private('pwd').decode().strip() + '/files'
    for name in FILES:
        if tv.private('ls','-d','files/'+name,check=False).strip() == ('files/'+name).encode():
            raise RuntimeError('Use a clean TV test profile: found '+name)
    for scene in scenes:
        out = results/scene
        out.mkdir(exist_ok=True)
        (out/'result.json').unlink(missing_ok=True)
        try:
            result = measure(scene, labels, directory, out)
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
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('apk', 'labels', 'results'):
        parser.add_argument(arg, type=Path)
    parser.add_argument('--scene', nargs='+', choices=SCENES, default=SCENES)
    args = parser.parse_args()
    tv.adb('install', '-r', str(args.apk))
    exercise(args.apk, args.labels, args.results, args.scene)
