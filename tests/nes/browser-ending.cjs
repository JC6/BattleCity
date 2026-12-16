// Record the actual release core mixer while the cartridge plays each base-loss path.
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const {createRequire} = require('node:module');
const {chromium} = createRequire(path.resolve(__dirname, '../../web/package.json'))('@playwright/test');
const [url, labelsPath, directory] = process.argv.slice(2);
const labels = fs.readFileSync(labelsPath, 'utf8');

(async () => {
    const browser = await chromium.launch();
    try {
        const routes = ['neutral', 'record', 'skip-over', 'coop-stage42', 'coop-stage18'];
        const selected = process.argv[5];
        if (selected) assert.ok(routes.includes(selected), 'Unknown ending');
        for (const route of selected ? [selected] : routes) {
            const page = await browser.newPage({viewport: {width: 640, height: 480}});
            await page.goto(url);
            const capture = await page.evaluate(
                async ({labels, route}) => {
                    const runtime = await pending;
                    const rate = 48000;
                    const app = new runtime.Game({sampleRate: rate});
                    const sound = app.sound,
                        machine = app.machine,
                        nes = machine.nes,
                        pixels = machine.video;
                    const samples = new Int16Array(2 * rate * 42);
                    let length = 0;
                    const sample = (value) => Math.min(32767, Math.max(-32768, Math.round(value * 32768)));
                    sound.schedule = () => {
                        for (let i = 0; i < sound.count; i++) {
                            samples[length++] = sample(sound.left[i]);
                            samples[length++] = sample(sound.right[i]);
                        }
                    };
                    const pair = route.startsWith('coop');
                    const a = Object.fromEntries(
                        Array.from(labels.matchAll(/^al (\w+) \._(\w+)$/gm), (m) => [m[2], parseInt(m[1], 16)])
                    );
                    const cpu = nes.cpu,
                        mem = cpu.mem,
                        ev = [];
                    let frame = 0,
                        origin,
                        over,
                        tally,
                        title,
                        prevMode,
                        prevScore,
                        prevInk;
                    const score = (key, decimal, v) => {
                        mem[key] = v & 255;
                        mem[key + 1] = (v >>> 8) & 255;
                        mem[key + 2] = v >>> 16;
                        mem[key + 3] = 0;
                        mem.set([...String(v).padStart(7, '0')].map(Number), decimal);
                    };
                    function setup() {
                        for (let i = 0; i < 8; i++) {
                            mem[a.tanks + i * 13 + 3] = 0;
                            mem[a.kills + i] = 0;
                        }
                        for (let i = 0; i < 10; i++) mem[a.shots + i * 4 + 3] = mem[a.shot_blast + i] = 0;
                        if (route === 'record') score(a.scores, a.score_digits, 185900);
                        mem.set([8, 3, 2, 6], a.kills);
                        if (pair) {
                            if (mem[a.players] !== 2) throw Error('missing p2');
                            let second = route === 'coop-stage18';
                            mem[a.stage] = second ? 17 : 41;
                            mem.set(second ? [1, 1, 4, 3, 1, 2, 2, 1] : Array(8).fill(0), a.kills);
                            score(a.scores, a.score_digits, second ? 40400 : 15000);
                            score(a.scores + 4, a.score_digits + 7, second ? 68100 : 45800);
                            score(a.high_score, a.high_digits, second ? 20000 : 68100);
                        }
                        mem[a.spawned] = 20;
                        mem[a.defeated] = 0;
                        mem[a.freeze] = 0;
                        mem[a.freeze + 1] = 16;
                        mem[a.lives] = 3;
                        mem[a.lives + 1] = pair ? 3 : 0;
                        mem[a.tanks] = 64;
                        mem[a.tanks + 1] = 144;
                        mem[a.tanks + 3] = 1;
                        mem[a.tanks + 11] = mem[a.tanks + 12] = 0;
                        mem.set([102, 198, 2, 1], a.shots);
                        mem[a.shot_fast] = 0;
                    }
                    const record = (k, v = '') => ev.push([frame, cpu.cycles, k, String(v)]);
                    const fetch = cpu._fetch,
                        write = cpu.write;
                    cpu._fetch = function () {
                        const pc = this.REG_PC;
                        if (pc === a.play && frame >= 710 && !origin) {
                            origin = frame;
                            record('shot');
                            setup();
                        }
                        if (origin) {
                            if (pc === a.result) {
                                tally = frame;
                                record('tally');
                            }
                            if (pc === a.game_over_page && tally) record('game-over');
                            if (pc === a.title && !title) {
                                record('title');
                                title = frame;
                            }
                        }
                        return fetch.call(this);
                    };
                    const regs = [0x4000, 0x4002, 0x4003, 0x4004, 0x4006, 0x4007, 0x4008, 0x400a, 0x400b];
                    cpu.write = function (addr, v) {
                        if (origin) {
                            if (v === 1 && addr >= a.audio_commands && addr <= a.audio_commands + 27) {
                                let k = addr - a.audio_commands;
                                if (k >= 24 && k <= 26 && !over) over = frame;
                                if ([7, 10, 11, 19, 24, 25, 26, 27].includes(k)) record('cue-' + k);
                            }
                            if (over && frame <= over + 125 && regs.includes(addr))
                                record('apu-' + addr.toString(16), v);
                        }
                        return write.call(this, addr, v);
                    };
                    while (frame < 2400) {
                        const skip = route === 'skip-over' && over && frame === over + 35;
                        if (skip) record('start');
                        const start = skip || (frame >= 330 && frame < 335) || (frame >= 420 && frame < 425);
                        machine.step(start ? 8 : pair && frame >= 300 && frame < 305 ? 4 : 0);
                        frame++;
                        if (!origin) continue;
                        const mode = mem[a.mode];
                        if (mode !== prevMode) {
                            record('mode', mode);
                            prevMode = mode;
                        }
                        if (mode === 4 && tally && frame > tally + 20) {
                            let bright = 0;
                            for (let y = 184; y <= 191; y++)
                                for (let x = 104; x <= 111; x++) {
                                    let p = pixels[y * 256 + x];
                                    if (Math.min(p & 255, (p >>> 8) & 255, (p >>> 16) & 255) > 90) bright++;
                                }
                            if (bright !== prevScore) {
                                record('score-total-ink', bright);
                                prevScore = bright;
                            }
                        }
                        if (over && frame <= over + 125) {
                            let ink = 0;
                            for (let y = 72; y <= 151; y += 2)
                                for (let x = 60; x <= 195; x += 2) {
                                    let p = pixels[y * 256 + x],
                                        r = p & 255,
                                        g = (p >>> 8) & 255,
                                        b = (p >>> 16) & 255;
                                    if (r > 40 && r > g * 1.16 && r > b * 1.35) ink++;
                                }
                            if (prevInk !== ink) {
                                record('word-ink', ink);
                                prevInk = ink;
                            }
                        }
                        if (title && frame === title + 20) {
                            if (pair) {
                                const num = (addr) => mem[addr] + 256 * mem[addr + 1] + 65536 * mem[addr + 2];
                                record(
                                    'two-player-title',
                                    [num(a.scores), num(a.high_score), num(a.scores + 4)].join('/')
                                );
                            }
                            break;
                        }
                    }
                    sound.schedule();
                    const bytes = new Uint8Array(samples.buffer, 0, length * 2);
                    let binary = '';
                    for (let i = 0; i < bytes.length; i += 16384)
                        binary += String.fromCharCode(...bytes.subarray(i, i + 16384));
                    const trace =
                        'frame,emu_s,event,value\n' +
                        ev
                            .map(([fr, cycles, k, v]) =>
                                [fr, (cycles / runtime.CPU_HZ).toFixed(8), k, v].join(',')
                            )
                            .join('\n') +
                        '\n';
                    return {trace, pcm: btoa(binary), rate};
                },
                {labels, route}
            );
            assert.ok(capture.trace.includes(',cue-24,') && capture.trace.includes(',title,'));
            if (route === 'coop-stage42') {
                assert.ok(capture.trace.includes(',two-player-title,15000/68100/45800'));
                assert.deepEqual(
                    capture.trace
                        .split('\n')
                        .filter((line) => line.includes(',mode,'))
                        .map((line) => Number(line.split(',')[3])),
                    [1, 4, 7, 0]
                );
            }
            if (route === 'coop-stage18') {
                assert.ok(capture.trace.includes(',two-player-title,40400/68100/68100'));
                assert.deepEqual(
                    capture.trace
                        .split('\n')
                        .filter((line) => line.includes(',mode,'))
                        .map((line) => Number(line.split(',')[3])),
                    [1, 4, 7, 8, 0]
                );
            }
            const out = path.join(directory, 'web-' + route);
            fs.mkdirSync(out, {recursive: true});
            fs.writeFileSync(path.join(out, 'events.csv'), capture.trace);
            const pcm = Buffer.from(capture.pcm, 'base64');
            assert.ok(pcm.length > 20 * 4 * capture.rate && pcm.length % 4 === 0);
            const header = Buffer.alloc(44);
            header.write('RIFF');
            header.writeUInt32LE(pcm.length + 36, 4);
            header.write('WAVEfmt ', 8);
            header.writeUInt32LE(16, 16);
            header.writeUInt16LE(1, 20);
            header.writeUInt16LE(2, 22);
            header.writeUInt32LE(capture.rate, 24);
            header.writeUInt32LE(capture.rate * 4, 28);
            header.writeUInt16LE(4, 32);
            header.writeUInt16LE(16, 34);
            header.write('data', 36);
            header.writeUInt32LE(pcm.length, 40);
            fs.writeFileSync(path.join(out, 'game.wav'), Buffer.concat([header, pcm]));
            await page.close();
            console.log('Web ending recorded', route);
        }
    } finally {
        await browser.close();
    }
})().catch((error) => {
    console.error(error);
    process.exitCode = 1;
});
