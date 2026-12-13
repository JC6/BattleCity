// Drive the actual sink with independent device and emulation clocks. Use tiny
// stereo blocks so 90 seconds of simulated playback takes no real-time waits.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const sink = fs.readFileSync(path.join(__dirname, '../../runtime/browser/audio.js'), 'utf8');
for (const drift of [0, -.005, .005, -.008, .008]) {
    let end = 0, blocks = 0;
    const context = {
        state: 'running', sampleRate: 100, currentTime: 0,
        createBuffer: (_, frames, rate) => ({duration: frames / rate, getChannelData: () => new Float32Array(frames)}),
        createBufferSource: () => ({
            playbackRate: {value: 1}, connect() {}, disconnect() {},
            start(at) {
                const rate = this.playbackRate.value;
                if (!drift) assert.equal(rate, 1);
                assert.ok(rate >= .99 && rate <= 1.01);
                assert.ok(at >= context.currentTime && at <= context.currentTime + .161);
                if (blocks++) assert.equal(at, end, 'non-contiguous audio at block ' + blocks);
                end = at + this.buffer.duration / rate;
                this.onended();
            }
        })
    };
    const window = {};
    vm.runInNewContext(sink, {window, Module:{gameAudioContext:context}, HEAP16:new Int16Array(4),
        document:{getElementById: () => ({dataset:{}})}});
    for (let i=0; i<4500; i++) {
        context.currentTime = i * .02 * (1 + drift);
        window.jsmame_stream_sink_update(0, 2);
    }
    assert.equal(blocks, 4500, 'skipped audio at drift ' + drift);
}
console.log('Web audio passed five 90-second clock drift scenarios');
