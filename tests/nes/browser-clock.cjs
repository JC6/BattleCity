// Measure the emulated screen and produced PCM through a served release ZIP.
const assert = require('node:assert/strict');
const path = require('node:path');
const {createRequire} = require('node:module');
const engines = createRequire(path.resolve(__dirname, '../../web/package.json'))('@playwright/test');
const [url, engine, cadence = 'native', duration = '30', repeats = '3'] = process.argv.slice(2);
const inputs = require('node:fs').readFileSync(path.join(__dirname,'clock-input.lua'),'utf8');
const observer = inputs + `\nlocal m=manager.machine
local tick=0
clock_observer=emu.add_machine_frame_notifier(function()
    tick=tick+1
    if tick%6~=0 then return end
    print(string.format("CLOCK %.8f %d",m.time:as_double(),m.screens[":screen"]:frame_number()))
end)`;

async function checkMenuViewport(page, scale) {
    async function toggleMenu(visible) {
        await page.keyboard.down('Escape');
        try {
            await page.waitForFunction(show => document.querySelector('#display').dataset.menu === (show ? '1' : '0'), visible);
        } finally {
            await page.keyboard.up('Escape');
        }
    }
    async function waitForSurface(width, height) {
        await page.waitForFunction(([w,h]) => Module.SDL3.image.width === w && Module.SDL3.image.height === h &&
            Module.canvas.width === w && Module.canvas.height === h, [width,height]);
    }
    await toggleMenu(true);
    await waitForSurface(1920,1080);
    // The extra viewport height should stay outside the 16:9 menu.
    await page.setViewportSize({width:1280/scale, height:800/scale});
    await waitForSurface(1280,720);
    const paused = await page.evaluate(() => clockSample.emu);
    await page.waitForTimeout(750);
    assert.ok(Math.abs(await page.evaluate(() => clockSample.emu)-paused)<.12, 'system menu advanced game time');
    await toggleMenu(false);
    await waitForSurface(320,240);
    await page.setViewportSize({width:1920/scale, height:1080/scale});
    await page.waitForFunction(t => clockSample.emu>t+.15, paused);
    await waitForSurface(320,240);
}

async function measure() {
    const browser = engine === 'msedge'
        ? await engines.chromium.launch({channel: 'msedge', headless: false})
        : await engines[engine].launch();
    try {
        // Keep the output at 1080p. Exercise high-DPI scaling at both synthetic refresh rates.
        const scale = cadence === 'native' ? 1 : 2;
        const page = await browser.newPage({
            viewport: {width: 1920 / scale, height: 1080 / scale}, deviceScaleFactor: scale
        });
        page.on('pageerror', error => console.error(error));
        page.on('console', m => { if (m.type() === 'error') console.error(m.text()); });
        await page.goto(url);
        await page.evaluate(require('./browser-presentation.cjs'));
        await page.evaluate(({observer, cadence}) => {
            if (cadence !== 'native') {
                const period = 1000 / Number(cadence);
                const origin = performance.now();
                window.requestAnimationFrame = callback => {
                    const now = performance.now();
                    const deadline = origin + (1 + Math.floor((now-origin)/period))*period;
                    return setTimeout(() => callback(performance.now()), Math.max(1, Math.ceil(deadline-now)));
                };
                window.cancelAnimationFrame = clearTimeout;
            }
            // Record real callback gaps and time spent in the browser callback
            // so host stalls remain visible alongside the wall-clock samples.
            const requestFrame = window.requestAnimationFrame.bind(window);
            let lastFrame;
            window.clockCallbacks = [];
            window.requestAnimationFrame = callback => requestFrame(timestamp => {
                const begin = performance.now();
                const gap = lastFrame === undefined ? 0 : begin - lastFrame;
                lastFrame = begin;
                try { return callback(timestamp); }
                finally { window.clockCallbacks.push([begin/1000, gap, performance.now()-begin]); }
            });
            Module.arguments.push('-autoboot_delay','0','-autoboot_script','/clock.lua');
            Module.preRun = [() => FS.writeFile('/clock.lua', observer)];
            let sink, pcm = 0, dropped = 0;
            Object.defineProperty(window, 'jsmame_stream_sink_update', {
                set(fn) { sink = fn; },
                get() { return (address, frames) => {
                    pcm += frames;
                    const before = playingAudio.size;
                    sink(address, frames);
                    if (frames && playingAudio.size === before) dropped += frames;
                }; }
            });
            Module.print = line => {
                if (!String(line).startsWith('CLOCK ')) { if (/error/i.test(line)) console.error(line); return; }
                const [,emu,frame] = line.split(' ');
                const context = Module.gameAudioContext;
                window.clockSample = {wall: performance.now()/1000, emu: Number(emu), frame: Number(frame),
                    pcm, dropped, rate: context.sampleRate, context: context.state,
                    underruns: context.playbackStats?.underrunEvents ?? null};
            };
        }, {observer, cadence});
        await page.keyboard.press('Enter');
        await page.waitForFunction(() => window.clockSample?.emu >= 9, null, {timeout:90000});
        let start = await page.evaluate(() => clockSample);
        let passed = true;
        for (let run=1; run<=Number(repeats); run++) {
            await page.waitForTimeout(Number(duration)*1000);
            const end = await page.evaluate(() => clockSample);
            assert.equal(end.context, 'running');
            const wall = end.wall-start.wall;
            const emu = end.emu-start.emu;
            const pcm = (end.pcm-start.pcm)/end.rate;
            const callbackStats = await page.evaluate(([begin, finish]) => {
                const frames = window.clockCallbacks.filter(([time]) => time >= begin && time < finish);
                return {
                    ...window.readPresentation(begin, finish),
                    callbackCount: frames.length,
                    maxGapMs: frames.reduce((max, f) => Math.max(max, f[1]), 0),
                    maxWorkMs: frames.reduce((max, f) => Math.max(max, f[2]), 0),
                    gapsOverOneSecond: frames.filter(f => f[1] > 1000).length,
                    callbackWorkSeconds: frames.reduce((sum, f) => sum + f[2], 0) / 1000
                };
            }, [start.wall,end.wall]);
            const row = {engine, cadence, run, wall, emu, frames:end.frame-start.frame, pcm,
                unscheduledFrames:end.dropped-start.dropped,
                outputUnderruns:end.underruns === null ? null : end.underruns-start.underruns,
                sampleRate:end.rate, speed:emu/wall, audioSpeed:pcm/wall, ...callbackStats};
            console.log(JSON.stringify(row));
            assert.deepEqual(row.sizes, ['320x240']);
            assert.ok(row.scheduledBlocks > 0 && row.maxLeadMs <= 161, 'bounded Web Audio scheduling');
            if (cadence === 'native')
                passed &&= row.presentedFps >= 55 && row.frameP95Ms <= 33.4 && row.audioGaps === 0 &&
                    !row.outputUnderruns && Math.abs(row.scheduledSeconds / wall - 1) <= .01;
            passed &&= wall >= Number(duration)*.95 && Math.abs(row.speed-1)<=.01 && Math.abs(row.audioSpeed-1)<=.01;
            start = end;
        }
        if (cadence === 'native') {
            // A long foreground task drops display callbacks. Once rendering
            // resumes, both the cartridge and its sound must repay that interval.
            const beforeStall = await page.evaluate(() => {
                const sample = clockSample;
                const until = performance.now() + 650;
                while (performance.now() < until) { /* simulate a blocked main thread */ }
                return sample;
            });
            await page.waitForFunction(t => clockSample.emu >= t + 2, beforeStall.emu);
            const afterStall = await page.evaluate(() => clockSample);
            const wall = afterStall.wall - beforeStall.wall;
            const gameLag = wall - (afterStall.emu - beforeStall.emu);
            const audioLag = wall - (afterStall.pcm - beforeStall.pcm) / afterStall.rate;
            console.log(JSON.stringify({engine, lifecycle:'foreground stall', gameLag, audioLag}));
            assert.ok(Math.abs(gameLag) < .2 && Math.abs(audioLag) < .2, 'foreground stall permanently lost game or audio time');
        }
        await checkMenuViewport(page, scale);
        if (cadence === 'native') {
            // Desktop headless engines do not expose tab suspension uniformly.
            // Deliver the same DOM visibility transition to the packaged runtime.
            const hidden = await page.evaluate(() => {
                Object.defineProperty(document,'hidden',{configurable:true,value:true});
                document.dispatchEvent(new Event('visibilitychange'));
                return clockSample.emu;
            });
            await page.waitForTimeout(1500);
            assert.equal(await page.evaluate(() => clockSample.emu), hidden);
            await page.evaluate(() => {
                delete document.hidden;
                document.dispatchEvent(new Event('visibilitychange'));
            });
            if (await page.evaluate(() => Module.hostHold)) {
                await page.waitForTimeout(300);
                assert.equal(await page.evaluate(() => clockSample.emu), hidden);
                await page.keyboard.press('Enter');
            }
            await page.waitForFunction(t => clockSample.emu>t, hidden);
            const resumed = await page.evaluate(() => clockSample.emu);
            assert.ok(resumed-hidden<.35, 'background time was replayed');
            console.log(JSON.stringify({engine, lifecycle:'menu and simulated visibility resume', resumeAdvance:resumed-hidden}));
        }
        assert.ok(passed, 'game clock, frame delivery or audio continuity missed the target (see measured windows above)');
    } finally {
        await browser.close();
    }
}
measure().catch(error => {console.error(error); process.exitCode=1;});
