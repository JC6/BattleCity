"""Exercise Nintendo's physical control layouts through Android Bluetooth uinput devices."""
from contextlib import ExitStack
import json
import time

import television as tv


def field_border(image):
    # The default 4:3 battlefield has a stationary grey border at 20% of the TV width.
    rgb = tv.screen_rgb(image, '160:90')
    offset = 3 * (45 * 160 + 32)
    return tuple(rgb[offset:offset + 3])


def pad(stack, events, number, kind, numbered=False):
    # Linux event codes from the native Nintendo and simple numbered HID reports.
    product, name = {'pro': (0x2009, 'Pro Controller'), 'left': (0x2006, 'Joy-Con (L)'),
                     'right': (0x2007, 'Joy-Con (R)')}[kind]
    keys = list(range(0x130, 0x13f)) + list(range(0x220, 0x224))
    axes = ((0, 32767), (1, 32767))
    if kind == 'pro':
        axes += ((3, 32767), (4, 32767), (16, 1), (17, 1))
    if numbered:
        keys = list(range(0x120, 0x130))
    device = tv.Pad(number, events, name=name, vid=0x057e, pid=product, bus='bluetooth',
                    keys=keys, axes=axes)
    stack.callback(device.close)
    return device


def select_stage(pad, button, mask, stage, tap_ms, case):
    before = tv.check(lambda s: s['mode'] == 6, case + ' before stage input')
    pad.event(1, button, 1)
    try:
        pad.send({'command': 'delay', 'duration': tap_ms})
    finally:
        pad.event(1, button, 0)
    # A queued release may arrive after the host has already observed the new stage.
    after = tv.check(lambda s: s['stage_up'] > s['stage_down'] > before['frame'],
                     case + ' cartridge sampled stage button and release ' + hex(mask))
    assert (after['stage_key'], after['stage'], after['stage_changes'] - before['stage_changes']) == (
        mask, stage, 1), (case, before, after)
    return {k: after[k] for k in ('stage','stage_key','stage_down','stage_up')}


def exercise(results):
    observed = {}
    for case in ('pro', 'joycons', 'mixed', 'port-order', 'late-pro'):
        tv.adb('shell', 'am', 'force-stop', tv.PACKAGE)
        with ExitStack() as stack, (results / (case + '.jsonl')).open('w') as events:
            if case == 'late-pro':
                tv.launch()
            if case == 'port-order':
                # Some TVs enumerate another gamepad-class input before the Bluetooth pad.
                generic = tv.Pad(4, events)
                stack.callback(generic.close)
            if case != 'joycons':
                pro = pad(stack, events, 1, 'pro')
            if case == 'mixed':
                # Attach a second logical player after cold start.
                tv.launch()
                tv.open_system_menu(pro)
            if case in ('joycons', 'mixed'):
                left = pad(stack, events, 2, 'left', numbered=case == 'mixed')
                right = pad(stack, events, 3, 'right', numbered=case == 'mixed')
            if case not in ('mixed', 'late-pro'):
                tv.launch()
            primary = right if case == 'joycons' else pro
            directions = left if case == 'joycons' else pro
            if case == 'mixed':
                pro.tap(0x130)
                tv.check(lambda s: not s['menu'], 'back to title after hotplug')
            if case in ('port-order', 'late-pro'):
                pro.tap(tv.SELECT)
                tv.check(lambda s: s['selection'] == 1, case + ' minus selected two players')
                pro.tap(tv.START)
                observed[case] = tv.check(lambda s: s['mode'] == 6, case + ' plus started')
                tv.open_system_menu(pro)
                observed[case]['shoulderMenu'] = tv.state()['menu']
                pro.tap(0x130)
                tv.check(lambda s: not s['menu'], case + ' B closed the system menu')
                continue
            if case == 'mixed':
                pro.tap(tv.SELECT)
                tv.check(lambda s: s['selection'] == 1, 'minus selected two players')
            primary.tap(tv.START)
            tv.check(lambda s: s['mode'] == 6, case + ' plus entered stage selection')
            # Allow four game frames for Android to deliver the edge under ARM translation.
            # Release on the device before the cartridge's eight-frame repeat.
            tap_ms = max(35, round(1000 * (4 / 60) * tv.wall_per_game_second(300_000, 'stage input cadence')))
            stage_inputs = [select_stage(primary, button, mask, stage, tap_ms, case)
                            for button, mask, stage in ((0x131, 0x80, 1), (0x130, 0x40, 0))]
            primary.tap(tv.START)
            players = 2 if case == 'mixed' else 1
            tv.check(lambda s: s['mode'] == 1 and s['players'] == players and s['y1'] == 192,
                     case + ' entered battle')
            directions.event(3, 1, -32767)
            try:
                # A spawning tank has its final coordinates but cannot accept a fire edge yet.
                start = tv.check(lambda s: s['y1'] < 188, case + ' P1 moving')['frame']
                primary.tap(0x131)
                moved = tv.check(lambda s: s['y1'] < 188 and s['fire1'] >= start,
                                 case + ' P1 moved and fired')
            finally:
                directions.event(3, 1, 0)
            if case == 'mixed':
                left.event(1, 0x123, 1)  # numbered up
                try:
                    start = tv.check(lambda s: s['y2'] < 188, 'P2 moving')['frame']
                    right.tap(0x121)    # numbered A
                    moved = tv.check(lambda s: s['y2'] < 188 and s['fire2'] >= start,
                                     'both Joy-Con halves control P2')
                finally:
                    left.event(1, 0x123, 0)
                pid = tv.adb('shell', 'pidof', '-s', tv.PACKAGE).decode().strip()
                tv.check(lambda s: s['p2_ready'], 'P2 ready before disconnect')
                before = field_border(tv.adb('exec-out', 'screencap', '-p'))
                right.close()
                tv.wait_gamepad_change(pid, b'disconnected')
                time.sleep(.35)
                frozen = tv.state()
                paused_image = tv.adb('exec-out', 'screencap', '-p')
                (results/'p2-disconnected.png').write_bytes(paused_image)
                dimmed = field_border(paused_image)
                assert min(before) > 55 and max(before) - min(before) <= 10, before
                assert all(0.5 * old <= new <= 0.8 * old for old, new in zip(before, dimmed)), (before, dimmed)
                moved['borderRGB'] = {'playing': before, 'paused': dimmed}
                right = pad(stack, events, 3, 'right', numbered=True)
                tv.wait_gamepad_change(pid, b'reconnected')
                right.tap(0x121)
                assert tv.state()['emu_us'] == frozen['emu_us'], 'reconnect or fire resumed play'
                (results/'p2-reconnected.png').write_bytes(tv.adb('exec-out','screencap','-p'))
                right.tap(0x129)  # numbered Joy-Con + (BUTTON_10)
                marker = tv.check(lambda s: s['mode'] == 1 and s['p2_ready'] and s['emu_us'] > frozen['emu_us'],
                                  'P2 ready after the previous shot and impact')['frame']
                right.tap(0x121)
                fired = tv.check(lambda s: s['fire2'] > marker, 'reconnected Joy-Con fired a new shot')
                moved['reconnectedInputFrame'] = marker
                moved['reconnectedFire2'] = fired['fire2']
            primary.tap(tv.START)
            tv.check(lambda s: s['mode'] == 5, case + ' paused')
            tv.open_system_menu(directions)
            primary.tap(0x131)
            primary.tap(0x130)
            tv.check(lambda s: s['menu'], case + ' B returned to the system menu')
            primary.tap(0x130)
            tv.check(lambda s: not s['menu'], case + ' B closed the system menu')
            if case == 'pro':
                primary.tap(tv.REWIND)
                def restored_checkpoint():
                    return tv.private('cat', 'files/rewind.csv', check=False).decode().splitlines()
                rows = tv.wait(restored_checkpoint, lambda rows: any(
                    row.startswith('load,') and row.endswith(',1') for row in rows),
                    'printed R restored a verified NES checkpoint')
                (results / 'pro-rewind.csv').write_text('\n'.join(rows) + '\n')
            moved['stageInputs'] = stage_inputs
            observed[case] = moved
    (results/'result.json').write_text(json.dumps({'result': 'passed', 'cases': observed}, indent=2))
