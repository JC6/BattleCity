// Compare 120 frames of CPU RAM, rendered video and stereo PCM across restores.
const assert = require('node:assert/strict');
const {createRequire} = require('node:module');
const path = require('node:path');
const {chromium} = createRequire(path.resolve(__dirname, '../../web/package.json'))('@playwright/test');

async function compareReplay(url) {
    const browser = await chromium.launch();
    try {
        const page = await browser.newPage();
        let original;
        for (const cold of [false,true]) {
            await page.goto(url);
            const [before,after] = await page.evaluate(async cold => {
                const {Game} = await pending;
                const app = new Game({sampleRate:48000});
                const {machine,slots,sound} = app;
                let hash;
                const mix = word => { hash = Math.imul(hash ^ word,16777619) >>> 0; };
                sound.sample = (l,r) => { mix(Math.round(l*32768)); mix(Math.round(r*32768)); };
                machine.nes.opts.onAudioSample = sound.sample;
                function trace() {
                    return Array.from({length:120}, (_,i) => {
                        hash = 2166136261;
                        machine.step(i%30<15?1:0,i%40<20?1:0);
                        machine.nes.cpu.mem.subarray(0,2048).forEach(mix);
                        machine.video.forEach(mix);
                        return hash;
                    });
                }
                await slots.ready;
                let first;
                if (!cold) {
                    for (let i=0;i<181;i++) machine.step(1,0);
                    await slots.write(0,{saved:machine.snapshot(),date:Date.now(),locked:false});
                    first = trace();
                }
                machine.restore(slots.cards[0].saved);
                return [first,trace()];
            },cold);
            if (!cold) original = before;
            assert.equal(original.length,120);
            assert.ok(new Set(original).size > 1);
            assert.deepEqual(after,original);
            console.log(cold ? 'Cold replay verified' : 'Warm replay verified');
        }
    } finally { await browser.close(); }
}
compareReplay(process.argv[2]).catch(error => { console.error(error); process.exitCode = 1; });
