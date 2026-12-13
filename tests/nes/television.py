"""Run the installed SDL/MAME TV app with two Android kernel gamepads (dedicated test device)."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import time
import wave
from zipfile import ZipFile

PACKAGE = 'org.jiangc.bc.runtime'
ADB = os.environ.get('ADB', 'adb')
SOUTH, EAST, WEST, MENU, REWIND, SELECT, START = 304, 305, 307, 310, 311, 314, 315
TIMEOUT = int(os.environ.get('BATTLECITY_DEVICE_TIMEOUT', '90'))


def adb(*args, data=None, check=True):
    return subprocess.run([ADB, *args], input=data, capture_output=True, check=check, timeout=max(35, TIMEOUT)).stdout


def private(*args, **kwargs):
    return adb('exec-out', 'run-as', PACKAGE, *args, **kwargs)


def wait(read, predicate, description, interval=.15):
    deadline = time.monotonic() + TIMEOUT
    last = None
    while time.monotonic() < deadline:
        last = read()
        if predicate(last):
            return last
        time.sleep(interval)
    observed = f'{len(last)} bytes' if isinstance(last, bytes) else str(last)[:220]
    raise RuntimeError(f'{description}: timed out, last observation {observed}')


class Pad:
    def __init__(self, number, events, *, name=None, vid=0x045e, pid=0x028e, bus='usb',
                 keys=(304,305,307,308,310,311,314,315), axes=((0,32767),(1,32767),(16,1),(17,1))):
        self.number = number
        self.events = events
        self.proc = subprocess.Popen([ADB, 'shell', '-T', 'uinput', '-'], stdin=subprocess.PIPE)
        name = name or f'Battle City Test Pad {number}'
        self.send({'command': 'register', 'name': name, 'vid': vid, 'pid': pid,
                   'bus': bus, 'port': f'{bus}/battlecity/{number}',
                   'configuration': [{'type': 100, 'data': [1, 3]},
                                     {'type': 101, 'data': list(keys)},
                                     {'type': 103, 'data': [code for code, _ in axes]}],
                   'abs_info': [{'code': n, 'info': {'minimum': -v, 'maximum': v}}
                                for n,v in axes]})
        wait(lambda: adb('shell','dumpsys','input').decode(errors='replace'),
             lambda s: name in s, name)

    def send(self, event):
        event['id'] = self.number
        self.events.write(json.dumps(event)+'\n')
        self.events.flush()
        self.proc.stdin.write((json.dumps(event)+'\n').encode())
        self.proc.stdin.flush()

    def event(self, kind, code, value):
        self.send({'command':'inject', 'events':[kind, code, value, 0, 0, 0]})

    def tap(self, code):
        self.event(1, code, 1)
        try:
            presented(3)
        finally:
            self.event(1, code, 0)
        presented(4)

    def direction(self, y):
        self.event(3, 17, y)

    def tap_hat(self, axis, value):
        # Give the 1080p software menu time to sample the hat, below its 300 ms initial repeat.
        self.event(3, axis, value)
        self.send({'command':'delay','duration':200})
        self.event(3, axis, 0)
        presented(5)

    def down(self):
        self.tap_hat(17, 1)

    def close(self):
        if self.proc.stdin and not self.proc.stdin.closed:
            self.proc.stdin.close()
            self.proc.wait(timeout=10)


def observer(labels, directory):
    addresses = {name: int(value, 16) for value, name in
                 re.findall(r'^al (\w+) \._(\w+)$', labels.read_text(), re.M)}
    fields = [('mode',0),('players',0),('selection',0),('stage',0),('title_scroll',0),
              ('tanks',1),('tanks',14),('shots',3),('shots',7),('battle_ticks',1)]
    reads = ','.join(f'ram:read_u8({addresses[key]+offset})' for key,offset in fields)
    # Observe the game through its CPU bus. Publishing between rendered frames
    # also works while the emulated CPU is paused in the native player menu.
    rewind = Path(__file__).with_name('rewind-state.lua').read_text()
    return f"""
local function checkpoint_report(kind,stamp,matched)
    local f=assert(io.open("{directory}/rewind.csv","a"))
    f:write(string.format("%s,%.8f,%d\\n",kind,stamp,matched))
    f:close()
end
{rewind}
local ram=manager.machine.devices[":maincpu"].spaces.program
local tick,p1,p2=0,0,0
local stage_key,stage_down,stage_up,stage_changes=0,0,0,0
local previous_key,previous_stage=0,nil
-- A shot can hit a nearby brick before the next displayed frame.
p1_launch=ram:install_write_tap({addresses['shots']+3},{addresses['shots']+3},"P1 launch",function(_,value)
  if value==1 then p1=tick+1 end
end)
p2_launch=ram:install_write_tap({addresses['shots']+7},{addresses['shots']+7},"P2 launch",function(_,value)
  if value==1 then p2=tick+1 end
end)
emu.register_frame_done(function()
  tick=tick+1
  if ram:read_u8({addresses['mode']})==6 then
    local key=ram:read_u8({addresses['pads']}) & 0xc0
    local stage=ram:read_u8({addresses['stage']})
    if key~=previous_key then
      if key==0 then stage_up=tick else stage_key,stage_down=key,tick end
    end
    if previous_stage and stage~=previous_stage then stage_changes=stage_changes+1 end
    previous_key,previous_stage=key,stage
  else
    previous_key,previous_stage=0,nil
  end
  if tick%3~=0 then return end
  local p2_ready=ram:read_u8({addresses['tanks']+16})==1 and
      ram:read_u8({addresses['shots']+7})==0 and ram:read_u8({addresses['shot_blast']+1})==0
  local file=assert(io.open("{directory}/tv-observation.tmp","w"))
  file:write(table.concat({{{reads},manager.ui.menu_active and 1 or 0,p1,p2,tick,math.floor(manager.machine.time:as_double()*1000000),p2_ready and 1 or 0,stage_key,stage_down,stage_up,stage_changes}},','))
  file:close()
  assert(os.rename("{directory}/tv-observation.tmp","{directory}/tv-observation"))
end)
"""


def state():
    raw = private('cat','files/tv-observation',check=False).strip()
    keys = ('mode players selection stage scroll y1 y2 shot1 shot2 ready menu fire1 fire2 frame emu_us '
            'p2_ready stage_key stage_down stage_up stage_changes').split()
    fields = raw.split(b',')
    if len(fields) != len(keys) or not all(field.isdigit() for field in fields):
        return {}
    return dict(zip(keys,map(int,fields)))


def check(predicate, description):
    return wait(state, lambda row: row and predicate(row), description)


def open_system_menu(pad):
    deadline = time.monotonic() + TIMEOUT
    while time.monotonic() < deadline:
        if state().get('menu'): return
        pad.event(1, MENU, 1)
        try:
            until = time.monotonic() + 1.5
            while time.monotonic() < until:
                if state().get('menu'): return
                time.sleep(.08)
        finally:
            pad.event(1, MENU, 0)
            presented(4)
    raise RuntimeError('left shoulder failed to open the system menu')


def presented(count):
    first = check(lambda s: True, 'display frame')['frame']
    check(lambda s: s['frame'] >= first + count, 'controller sampling')


def wall_per_game_second(duration_us, description):
    first = check(lambda s: True, description)['emu_us']
    started = time.monotonic()
    last = check(lambda s: s['emu_us'] >= first + duration_us, description)['emu_us']
    return (time.monotonic() - started) / ((last - first) / 1_000_000)


def wait_gamepad_change(pid, action):
    # Wait until the player slot sees the device. On earlier APKs the same
    # transition is reported by MAME's SDL joystick backend.
    pattern = re.compile(rb'(?:Game Controller: [^\n]+\]|BattleCityPad\s*: Player 2) ' + action + rb'\s*$', re.M)
    wait(lambda: adb('logcat', '-d', '--pid', pid, '-s', 'MAME:V', 'BattleCityPad:I'),
         lambda log: pattern.search(log), 'SDL gamepad ' + action.decode())


def capture_audio(results):
    # The core writes signed 16-bit PCM. A live WAV can still have
    # placeholder chunk sizes until the emulator closes the stream.
    header = private('head', '-c', '44', 'files/tv-audio.wav')
    if (header[:4], header[8:12], header[36:40]) != (b'RIFF', b'WAVE', b'data'):
        raise ValueError('Missing PCM WAV header from the installed core')
    fmt, channels, rate = struct.unpack_from('<HHI', header, 20)
    bits, = struct.unpack_from('<H', header, 34)
    assert fmt == 1 and channels in (1, 2) and bits == 16 and rate > 0
    size = rate * channels * 2
    # The producer keeps appending while adb reads. Capture a fixed endpoint
    # and align it to the last complete sample before selecting the clip.
    path = 'files/tv-audio.wav'
    end = int(private('stat', '-c', '%s', path))
    end -= (end - len(header)) % (channels * 2)
    assert end >= len(header) + size, f'only {end-len(header)} PCM bytes, need {size}'
    recording = private('head', '-c', str(end), path)
    assert len(recording) == end, f'read {len(recording)} of {end} bytes from the live WAV'
    audio = recording[-size:]
    samples = [value for value, in struct.iter_unpack('<h', audio)]
    assert max(samples) - min(samples) > 128, 'silent game audio'
    with wave.open(str(results/'game.wav'), 'wb') as output:
        output.setparams((channels, bits//8, rate, 0, 'NONE', 'not compressed'))
        output.writeframes(audio)


def screen_rgb(image, size):
    return subprocess.run(['ffmpeg', '-loglevel', 'error', '-i', 'pipe:0',
                           '-vf', f'scale={size}', '-frames:v', '1', '-threads', '1',
                           '-f', 'rawvideo', '-pix_fmt', 'rgb24', 'pipe:1'],
                          input=image, capture_output=True, check=True).stdout


def credits_title_y(image):
    # Only the collection title has saturated cyan lettering on a black page.
    rgb = screen_rgb(image, '320:180')
    corner = (320 * 8 + 25) * 3
    if max(rgb[corner:corner+3]) > 12:
        return None
    rows = []
    for y in range(23, 158):
        for x in range(70, 250):
            offset = (320*y+x)*3
            r, g, b = rgb[offset:offset+3]
            if g > 62 and r*4 < g < b < 2*g:
                rows.append(y)
    return sum(rows) / len(rows) if len(rows) >= 30 else None


def shows_brick(image, bounds):
    # Sample the composited TV screen, including the thumbnail in the first slot.
    rgb = screen_rgb(image, '160:90')
    assert len(rgb) == 160 * 90 * 3
    left, top, right, bottom = bounds
    count = 0
    for y in range(top, bottom):
        for x in range(left, right):
            i = (160 * y + x) * 3
            r, g, b = rgb[i:i+3]
            count += r > 85 and r > 1.3 * g and g > 1.3 * b
    return count >= 12


def measure_clock(results):
    path = 'files/tv-audio.wav'
    header = private('head', '-c', '44', path)
    channels, rate = struct.unpack_from('<HI', header, 22)
    assert channels in (1, 2) and rate > 0

    def sample():
        before = time.monotonic()
        snapshot = check(lambda row: not row['menu'], 'active TV clock')
        size = int(private('stat', '-c', '%s', path))
        return (before + time.monotonic()) / 2, snapshot, size

    rows = []
    wall, state_before, size = sample()
    for run in range(1, 4):
        time.sleep(30)
        now, current, end_size = sample()
        interval = now-wall
        elapsed = (current['emu_us']-state_before['emu_us']) / 1e6
        pcm = (end_size-size)/(2*channels*rate)
        rows.append(dict(run=run, wall=interval, emu=elapsed, frames=current['frame']-state_before['frame'],
                         pcm=pcm, sampleRate=rate, speed=elapsed/interval, audioSpeed=pcm/interval))
        wall, state_before, size = now, current, end_size
    (results/'clock.jsonl').write_text(''.join(json.dumps(row)+'\n' for row in rows))
    assert all(row['emu'] > 0 and abs(row['pcm']-row['emu']) < .2 for row in rows)


def ending_wav_size():
    size = private('stat', '-c', '%s', 'files/ending.wav', check=False).strip()
    return int(size) if size.isdigit() else 0


def ending_trace(route):
    # ending.lua writes the CSV on completion and has its own 3,900-frame
    # limit. Slow AVDs can take longer than the host timeout to reach it.
    last_size = 0
    byte_rate = 0
    last_progress = time.monotonic()
    while time.monotonic() - last_progress < TIMEOUT:
        trace = private('cat', 'files/ending.csv', check=False)
        if trace.startswith(b'frame,emu_s,event,value') and b',title,' in trace:
            return trace
        size = ending_wav_size()
        if size > last_size:
            if not byte_rate:
                header = private('head', '-c', '44', 'files/ending.wav', check=False)
                if len(header) == 44 and header[:4] == b'RIFF':
                    byte_rate, = struct.unpack_from('<I', header, 28)
            if byte_rate and size - 44 > byte_rate * 66:
                raise RuntimeError(f'TV ending {route} passed the cartridge fixture frame limit without a trace')
            last_size = size
            last_progress = time.monotonic()
        time.sleep(.5)
    raise RuntimeError(f'TV ending {route} stalled at {last_size} WAV bytes, {device_focus()}')


def record_endings(labels, directory, results, write_private, routes=('neutral','record','skip-over','coop-stage42','coop-stage18')):
    script = Path(__file__).with_name('ending.lua').read_text()
    write_private('ending.lbl', labels.read_text())
    for route in routes:
        adb('shell','am','force-stop',PACKAGE)
        private('rm','-f','files/ending.csv','files/ending.wav')
        values = {'BATTLECITY_LABELS':directory+'/ending.lbl','BATTLECITY_SCENARIO':'base',
                  'BATTLECITY_END_INPUT':route,'BATTLECITY_AV_TRACE':directory+'/ending.csv'}
        entries = ','.join('['+json.dumps(k)+']='+json.dumps(v) for k,v in values.items())
        # SDL has no process environment arguments for Lua in the Leanback launcher.
        shim = 'local getenv=os.getenv; local env={'+entries+'}; os.getenv=function(k) return env[k] or getenv(k) end\n'
        write_private('tv-observer.lua', shim + script)
        write_private('nes.ini',f'autoboot_delay 0\nautoboot_script {directory}/tv-observer.lua\nwavwrite {directory}/ending.wav\n')
        try:
            launch_until(lambda: ending_wav_size() > 44 or
                         private('cat','files/ending.csv',check=False).startswith(b'frame,emu_s,event,value'),
                         f'TV ending {route} recording')
        except RuntimeError as error:
            raise RuntimeError(f'{error}, WAV bytes={ending_wav_size()}') from error
        trace = ending_trace(route)
        if route=='coop-stage42':
            assert b',two-player-title,15000/68100/45800' in trace
            assert [int(line.split(b',')[3]) for line in trace.splitlines() if b',mode,' in line]==[1,4,7,0]
        if route=='coop-stage18':
            assert b',two-player-title,40400/68100/68100' in trace
            assert [int(line.split(b',')[3]) for line in trace.splitlines() if b',mode,' in line]==[1,4,7,8,0]
        out = results/('tv-'+route)
        out.mkdir(exist_ok=True)
        (out/'events.csv').write_bytes(trace)
        def finished_wav():
            raw = private('cat','files/ending.wav',check=False)
            return raw if len(raw)>44 and raw[:4]==b'RIFF' and struct.unpack_from('<I',raw,4)[0]==len(raw)-8 else None
        (out/'game.wav').write_bytes(wait(finished_wav, bool, 'closed TV WAV '+route))


def full_component(component):
    package, _, activity = component.partition('/')
    return f'{package}/{package}{activity}' if activity.startswith('.') else component


def focused_window():
    displays = adb('shell', 'dumpsys', 'window', 'displays').decode(errors='replace')
    window = next((line.split('mCurrentFocus=', 1)[1].strip()
                   for line in displays.splitlines() if 'mCurrentFocus=' in line), 'unknown')
    match = re.fullmatch(r'Window\{\S+ u\d+ ([\w.$]+/[\w.$]+)\}', window)
    return full_component(match[1]) if match else window


def device_focus():
    pid = adb('shell','pidof','-s',PACKAGE,check=False).decode().strip()
    return f'focus={focused_window()}, PID={pid or "none"}'


def launch_until(read, description):
    next_focus = time.monotonic() + 3
    dismissed = False

    def progress():
        nonlocal next_focus, dismissed
        result = read()
        if not result and not dismissed and time.monotonic() >= next_focus:
            next_focus = time.monotonic() + 3
            if focused_window() == full_component('com.google.android.tvlauncher/.dialog.ShowDialogsActivity'):
                adb('shell','input','keyevent','KEYCODE_BACK')
                start_fixture()
                dismissed = True
        return result

    try:
        start_fixture()
        return wait(progress, bool, description)
    except (RuntimeError, subprocess.SubprocessError) as error:
        raise RuntimeError(f'{error}, {device_focus()}') from error


def launch():
    private('rm','-f','files/tv-observation')
    launch_until(state, 'cold start')
    check(lambda s:s['mode']==0 and not s['scroll'] and s['ready'],'cold title')


def start_fixture():
    # Each caller waits for game output or focus. Waiting here for the first
    # Android draw would prevent that caller from handling a launcher dialog.
    adb('shell', 'am', 'start', '-a', 'android.intent.action.MAIN',
        '-c', 'android.intent.category.LEANBACK_LAUNCHER', '-n', PACKAGE+'/.GameActivity')


def return_from_home():
    def game_pid():
        return adb('shell', 'pidof', '-s', PACKAGE, check=False).decode().strip()

    home = adb('shell', 'cmd', 'package', 'resolve-activity', '--brief', '-a',
               'android.intent.action.MAIN', '-c', 'android.intent.category.HOME').decode().splitlines()
    if not home or not re.fullmatch(r'[\w.]+/[\w.$]+', home[-1].strip()):
        raise RuntimeError(f'Could not resolve the TV Home activity: {home}')
    launcher = full_component(home[-1].strip())
    game = full_component(PACKAGE+'/.GameActivity')
    pid = game_pid()
    if not pid:
        raise RuntimeError(f'Game is not running before Home, focus={focused_window()}')

    # HOME injection can return before the launcher takes the foreground.
    try:
        adb('shell', 'input', 'keyevent', 'KEYCODE_HOME')
        wait(focused_window, lambda current: current == launcher, 'TV Home gaining focus')
        start_fixture()
        wait(focused_window, lambda current: current == game, 'GameActivity regaining focus')
        if game_pid() != pid:
            raise RuntimeError('foreground return restarted SDL')
        presented(6)
    except (RuntimeError, subprocess.SubprocessError) as error:
        raise RuntimeError(f'Home round trip: {error}; focus={focused_window()}, '
                           f'original PID={pid}, current PID={game_pid()}') from error


def verify_install(apk, results):
    details = adb('shell', 'dumpsys', 'package', PACKAGE).decode()
    primary = re.search(r'^\s*primaryCpuAbi=(\S+)', details, re.M)
    if not primary or primary[1] != 'armeabi-v7a':
        raise ValueError('Expected Android to install the ARMv7 APK')
    paths = adb('shell', 'pm', 'path', PACKAGE).decode().splitlines()
    base, = [path.removeprefix('package:') for path in paths if path.endswith('/base.apk')]
    digest = adb('shell', 'sha256sum', base).decode().split()[0]
    with apk.open('rb') as stream:
        assert digest == hashlib.file_digest(stream, 'sha256').hexdigest(), 'installed APK differs from test input'
    (results / 'installed-package.json').write_text(json.dumps({'abi': primary[1], 'sha256': digest}, indent=2))


def run(apk, labels, results, suite):
    results.mkdir(parents=True,exist_ok=True)
    verify_install(apk, results)
    directory = private('pwd').decode().strip()+'/files'
    private('mkdir','-p','files')
    with ZipFile(apk) as package:
        digest = package.read('assets/cartridge.id').decode('ascii')
    if not re.fullmatch(r'[a-f0-9]{64}', digest):
        raise ValueError('Invalid bundled cartridge identity')
    slot = f'files/states/{digest}/nes/1.sta'
    # Leave existing player files intact. A completed run removes its own slot.
    test_files = ['files/'+name for name in ('nes.ini','tv-observer.lua','tv-observation',
                                               'tv-observation.tmp','tv-audio.wav','ending.csv','ending.lbl','ending.wav','rewind.csv')]
    test_files.extend((slot,slot+'.png',slot+'.lock'))
    for name in test_files:
        if private('ls','-d',name,check=False).strip()==name.encode():
            raise RuntimeError('Use a clean TV test profile: found '+name)
    def write_private(name, content):
        data = content.encode()
        adb('shell','-T','run-as',PACKAGE,'sh','-c',f"'cat > files/{name}'",data=data)
        if private('cat', 'files/'+name) != data:
            raise RuntimeError('Failed to stage '+name)
    pads=[]
    def capture(name, bounds=None):
        def screen(): return adb('exec-out','screencap','-p')
        image = screen() if bounds is None else wait(
            screen, lambda data: shows_brick(data, bounds), 'visible game pixels in '+name)
        assert image.startswith(b'\x89PNG') and len(image)>1000
        (results/(name+'.png')).write_bytes(image)
    try:
        write_private('tv-observer.lua',observer(labels,directory))
        ini=f'autoboot_delay 0\nautoboot_script {directory}/tv-observer.lua\nwavwrite {directory}/tv-audio.wav\n'
        write_private('nes.ini',ini)
        (results/'device.txt').write_bytes(adb('shell','getprop'))
        if suite == 'timing':
            adb('shell','am','force-stop',PACKAGE)
            clock_input = Path(__file__).with_name('clock-input.lua').read_text()
            write_private('tv-observer.lua', clock_input+'\n'+observer(labels,directory))
            launch()
            check(lambda s:s['emu_us']>=9_000_000 and s['mode']==1,'clock entry into solo battle')
            measure_clock(results)
            record_endings(labels, directory, results, write_private)
            return
        if suite == 'nintendo':
            from nintendo import exercise
            exercise(results)
            return
        with (results/'gamepads.jsonl').open('w') as events:
            for n in (1,2):
                pads.append(Pad(n,events))
            one,two=pads
            launch()
            capture('title')
            open_system_menu(one)
            # A presented SDL frame does not guarantee the next menu has opened.
            # Wait for its cyan cursor before sending another directional edge.
            check(lambda s:s['menu'],'system menu opened')
            save_button=(.389,.164,.222,.061)
            load_button=(.389,.253,.222,.061)
            settings_button=(.262,.702,.221,.061)
            screen_card=(.106,.350,.180,.215)
            staff_card=(.106+.203*3,.350,.180,.215)
            def focused(rect):
                rgb=screen_rgb(adb('exec-out','screencap','-p'),'320:180')
                x,y,w,h=rect
                corners=0
                for a in (x-.004,x+w+.004):
                    for b in (y-.008,y+h+.008):
                        cx,cy=round(a*320),round(b*180)
                        count=0
                        for yy in range(cy-4,cy+5):
                            for xx in range(cx-5,cx+6):
                                r,g,blue=rgb[3*(320*yy+xx):3*(320*yy+xx)+3]
                                count+=g>95 and blue>120 and blue-r>70 and g-r>35
                        corners+=count>=2
                return corners>=3
            def reach(rect,action,label):
                for _ in range(12):
                    if focused(rect): return
                    action()
                raise RuntimeError('gamepad did not reach '+label)
            wait(lambda:focused(save_button),bool,'initial Save cursor')
            capture('system-menu')
            time.sleep(.2)
            capture('system-menu-repeat')
            def capture_pair(name):
                capture(name)
                time.sleep(.2)
                capture(name+'-repeat')
            if suite=='menu-samples':
                one.tap(SOUTH)
                wait(lambda:focused((.125,.366,.166,.285)),bool,'first save slot')
                capture_pair('slot-focus')
                one.tap(SOUTH)
                capture_pair('confirm-focus')
                one.tap(EAST)
                one.tap(EAST)
                reach((.389,.253,.222,.061),one.down,'Load')
                capture_pair('load-focus')
            reach(settings_button,one.down,'Settings')
            if suite=='menu-samples':
                capture_pair('settings-focus')
            reach(screen_card,lambda:one.tap(SOUTH),'Screen Settings card')
            one.tap(SOUTH)
            def shooter_width():
                image=adb('exec-out','screencap','-p')
                rgb=screen_rgb(image,'320:180')
                xs=[x for y in range(33,78) for x in range(122,198)
                    if (lambda r,g,b: (r>60 and g>115 and b<65) or (35<r<90 and g<95 and b>150))(
                        *rgb[(320*y+x)*3:(320*y+x)*3+3])]
                return max(xs)-min(xs)+1 if xs else 0
            def select_width(width):
                for _ in range(8):
                    if abs(shooter_width()-width)<=3: return
                    one.tap_hat(16,1)
                    one.tap(SOUTH)
                raise RuntimeError('screen sample did not reach width '+str(width))
            wait(shooter_width,lambda w:abs(w-36)<=3,'default screen sample')
            for width in (41,31,64): select_width(width)
            capture('screen-settings')
            time.sleep(.2)
            capture('screen-settings-repeat')
            if suite=='menu-samples':
                select_width(36)
                return
            select_width(36)
            one.tap(EAST)
            reach((.106+.203*2,.350,.180,.215),lambda:one.tap_hat(16,1),'Controller Settings card')
            one.tap(SOUTH)
            confirm=(.40,.704,.20,.061)
            wait(lambda:focused(confirm),bool,'controller registration')
            def second_registered():
                rgb=screen_rgb(adb('exec-out','screencap','-p'),'320:180')
                return sum(g>95 and b>120 and b-r>70 and g-r>35
                           for y in range(83,97) for x in range(190,222)
                           for r,g,b in [rgb[3*(y*320+x):3*(y*320+x)+3]])>100
            assert not second_registered(), 'idle pad claimed player two'
            one.event(1,MENU,1)
            two.event(1,REWIND,1)
            try:
                presented(5)
                assert focused(confirm) and not second_registered(), 'split L+R left registration or joined P2'
                two.event(1,MENU,1)
                wait(second_registered,bool,'P2 shoulder chord')
                capture('controller-settings')
                one.tap(SOUTH)
            finally:
                one.event(1,MENU,0)
                two.event(1,MENU,0)
                two.event(1,REWIND,0)
            wait(lambda:focused((.106+.203*2,.350,.180,.215)),bool,'return from registration')
            reach(staff_card,lambda:one.tap_hat(16,1),'Staff Credits card')
            one.tap(SOUTH)
            def read_credits():
                image=adb('exec-out','screencap','-p')
                return credits_title_y(image), image
            y, _ = wait(read_credits, lambda frame: frame[0] is not None and frame[0] > 70,
                        'cyan collection title above the bottom border')
            _, credit_image = wait(read_credits, lambda frame: frame[0] is not None and frame[0] < y-12,
                                   'collection title visibly moved upward')
            (results/'staff-credits.png').write_bytes(credit_image)
            one.direction(1)
            try:
                time.sleep(21)
                capture('staff-credits-middle')
                time.sleep(37.5)
                def final_card():
                    image=adb('exec-out','screencap','-p')
                    rgb=screen_rgb(image,'320:180')
                    points=[(x,y) for y in range(180) for x in range(320)
                            if min(rgb[(320*y+x)*3:(320*y+x)*3+3])>95]
                    return image if (points and 86<=min(y for x,y in points)<=91
                            and max(y for x,y in points)<=95 and min(x for x,y in points)<100
                            and max(x for x,y in points)>220) else None
                final=wait(final_card, bool, 'centered final producer card')
                (results/'staff-credits-final.png').write_bytes(final)
            finally:
                one.direction(0)
            time.sleep(4.5)
            for _ in range(2):
                one.tap(EAST)
            check(lambda s:not s['menu'],'return from staff credits to the title')
            one.tap(SELECT)
            one.tap(SELECT)
            one.tap(START)
            check(lambda s:s['mode']==2,'Construction editor')
            return_from_home()
            frozen=state()
            one.tap(SOUTH)
            assert state()['emu_us']==frozen['emu_us'], 'paint resumed the editor'
            one.tap(START)
            check(lambda s:s['mode']==2 and s['emu_us']>frozen['emu_us'],'fresh Start resumed the editor')
            adb('shell','am','force-stop',PACKAGE)
            launch()
            one.tap(START)
            check(lambda s:s['mode']==6,'solo stage selection')
            one.tap(START)
            check(lambda s:s['mode']==1 and s['players']==1,'solo battlefield')
            check(lambda s:s['y1']==192,'solo spawn')
            two.tap(SOUTH)
            pid=adb('shell','pidof','-s',PACKAGE).decode().strip()
            two.close()
            wait_gamepad_change(pid,b'disconnected')
            after=state()['emu_us']
            check(lambda s:s['emu_us']>after+100000,'unused P2 disconnect left solo play running')
            pads[1]=two=Pad(2,events)
            pulse_ms = max(90, round(150 * wall_per_game_second(2_500_000, 'rewind history')))
            one.direction(-1)
            advanced=check(lambda s:s['y1']<=152,'travel before rewind')
            one.direction(0)
            # Queue both taps on the device, allowing about 150 ms of game time
            # for each edge even when ARM translation slows input sampling.
            for _ in range(2):
                one.event(1,REWIND,1)
                one.send({'command':'delay','duration':pulse_ms})
                one.event(1,REWIND,0)
                one.send({'command':'delay','duration':pulse_ms})
            check(lambda s:s['y1']>advanced['y1'] and not s['menu'],'direct shoulder rewind')
            def restored_twice():
                trace=private('cat','files/rewind.csv',check=False).decode()
                loads=[row.split(',') for row in trace.splitlines() if row.startswith('load,')]
                if len(loads)<2: return None
                assert all(row[2]=='1' for row in loads[-2:]), 'restored work RAM differs'
                assert float(loads[-1][1])<float(loads[-2][1]), 'second shoulder rewind did not go back'
                return trace
            trace=wait(restored_twice,bool,'two direct shoulder rewinds')
            (results/'rewind.csv').write_text(trace)
            adb('shell','am','force-stop',PACKAGE)
            launch()
            one.tap(SELECT)
            check(lambda s:s['selection']==1,'two players selected')
            one.tap(START)
            check(lambda s:s['mode']==6,'co-op stage selection')
            one.tap(START)
            check(lambda s:s['mode']==1 and s['players']==2,'co-op field')
            one.direction(-1)
            two.direction(-1)
            check(lambda s:s['y1']<188 and s['y2']<188,'independent movement')
            one.direction(0)
            two.direction(0)
            start=state()['frame']
            one.tap(SOUTH)
            two.tap(SOUTH)
            check(lambda s:min(s['fire1'],s['fire2'])>=start,'both tanks fired')
            capture_audio(results)
            capture('battle', (40,21,116,72))
            one.tap(START)
            saved=check(lambda s:s['mode']==5,'paused battle')
            open_system_menu(one)
            check(lambda s:s['menu'],'save menu')
            one.tap(SOUTH)
            one.tap(SOUTH)
            check(lambda s:s['menu'],'pending save confirmation')
            capture('save-confirmation')
            one.tap(SOUTH)
            check(lambda s:not s['menu'],'saved and resumed')
            wait(lambda: private('ls',slot,check=False).strip(),
                 lambda name: name==slot.encode(), 'first slot on disk')
            preview = private('cat',slot+'.png')
            assert preview.startswith(b'\x89PNG\r\n\x1a\n'), 'missing game frame preview'
            (results/'slot-1.png').write_bytes(preview)
            open_system_menu(one)
            one.tap(SOUTH)
            one.tap(WEST)
            wait(lambda: private('ls',slot+'.lock',check=False).strip(),
                 lambda name: name==(slot+'.lock').encode(), 'slot overwrite protection')
            one.tap(SOUTH)
            check(lambda s:s['menu'],'protected slot keeps the picker open')
            capture('protected-slot', (22,37,44,58))
            adb('shell','am','force-stop',PACKAGE)
            launch()
            open_system_menu(one)
            check(lambda s:s['menu'],'load menu')
            reach(load_button,one.down,'Load')
            one.tap(SOUTH)
            one.tap(SOUTH)
            restored=check(lambda s:not s['menu'] and s['mode']==5,'restored paused game')
            for key in ('players','stage','y1','y2'):
                assert saved[key]==restored[key],key
            one.tap(START)
            two.direction(1)
            check(lambda s:s['y2']>saved['y2'],'changed P2 input after load')
            two.direction(0)
            pid=adb('shell','pidof','-s',PACKAGE).decode().strip()
            two.close()
            wait_gamepad_change(pid, b'disconnected')
            pads[1]=two=Pad(2,events)
            wait_gamepad_change(pid, b'reconnected')
            frozen=state()
            two.direction(-1)
            presented(6)
            assert state()['emu_us']==frozen['emu_us'], 'held stick resumed the disconnected match'
            two.tap(START)
            assert state()['emu_us']==frozen['emu_us'], 'Start while moving resumed the match'
            two.direction(0)
            two.tap(START)
            old=check(lambda s:s['emu_us']>frozen['emu_us'],'fresh P2 Start resumed play')['y2']
            two.direction(-1)
            check(lambda s:s['y2']<old-3,'reconnected player 2')
            two.direction(0)
            # Switch away from a paused field so the exact positions must survive.
            one.tap(START)
            background=check(lambda s:s['mode']==5 and s['players']==2,'pause before Home')
            return_from_home()
            frozen=state()
            presented(8)
            assert state()['emu_us']==frozen['emu_us'], 'foreground return advanced native pause'
            one.tap(START)
            resumed=check(lambda s:s['emu_us']>frozen['emu_us'] and s['mode']==5 and s['players']==2,
                          'foreground resume')
            for key in ('stage','y1','y2'):
                assert resumed[key]==background[key], key
            (results/'audio.txt').write_bytes(adb('shell','dumpsys','media.audio_flinger'))
            capture('restored', (40,21,116,72))
            (results/'result.json').write_text(json.dumps(
                {'saved':saved,'restored':restored,'background':background,'resumed':resumed,'result':'passed'},indent=2))
    except Exception:
        # The system log identifies early SDL, linker and Java failures even
        # when the game never reaches the cartridge observer.
        diagnostic = adb('logcat', '-d', '-s', 'SDL:V', 'SDL/APP:V', 'MAME:V', 'BattleCityPad:D', 'ControllerInput:D', 'AndroidRuntime:E',
                         'linker:E', 'libc:F', 'DEBUG:F', check=False)
        (results/'application.log').write_bytes(diagnostic)
        (results/'app-files.txt').write_bytes(private('ls','-lR','files',check=False))
        (results/'observation.txt').write_bytes(private('cat','files/tv-observation',check=False))
        capture('failure')
        lines = diagnostic.decode(errors='replace').splitlines()
        for line in lines[-30:]:
            print('Device diagnostic:', line[:500], flush=True)
        raise
    finally:
        for pad in pads: pad.close()
        (results/'logcat.txt').write_bytes(adb('logcat','-d','-t','2500'))
        adb('shell','am','force-stop',PACKAGE)
        private('rm','-f',*test_files)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('apk','labels','results'): parser.add_argument(name,type=Path)
    suites = ('controls', 'nintendo', 'timing', 'menu-samples', 'fluency')
    parser.add_argument('--suite', action='append', choices=suites)
    args=parser.parse_args()
    adb('install','-r',str(args.apk))
    errors=[]
    for suite in args.suite or suites:
        folder=args.results if suite=='controls' else args.results/suite
        try:
            if suite=='fluency':
                from tv_fluency import exercise as measure_fluency
                measure_fluency(args.apk, args.labels, folder)
                continue
            if suite=='menu-samples':
                size=adb('shell','wm','size').decode()
                prior_size=re.search(r'Override size: (\d+x\d+)',size)
                try:
                    for width,height in [(1280,720),(1920,1080)]:
                        adb('shell','wm','size',f'{width}x{height}')
                        run(args.apk,args.labels,folder/str(height)/'current',suite)
                finally:
                    adb('shell','wm','size',prior_size[1] if prior_size else 'reset')
                continue
            run(args.apk,args.labels,folder,suite)
        except Exception as error:
            errors.append(error)
    if errors:
        raise ExceptionGroup('Android TV acceptance',errors)
