// Observe the software frames delivered to the canvas and the PCM scheduled on
// the audio clock. Cartridge silence is still a valid, contiguous audio block.
function observePresentation() {
    const frames = [];
    const blocks = [];
    let lastFrame, lastPaint, audioEnd;
    const draw = CanvasRenderingContext2D.prototype.putImageData;
    CanvasRenderingContext2D.prototype.putImageData = function (image, ...args) {
        const result = draw.call(this, image, ...args);
        if (this.canvas === Module.canvas) {
            const now = performance.now();
            // Multiple blits in one display refresh produce one visible picture.
            const paint = document.timeline.currentTime ?? now;
            if (paint === lastPaint) return result;
            lastPaint = paint;
            frames.push([now / 1000, now - (lastFrame ?? now), image.width, image.height]);
            lastFrame = now;
        }
        return result;
    };
    const start = AudioBufferSourceNode.prototype.start;
    AudioBufferSourceNode.prototype.start = function (when, ...args) {
        const result = start.call(this, when, ...args);
        if (this.context === Module.gameAudioContext && this.buffer) {
            blocks.push([performance.now() / 1000, Math.abs(when - (audioEnd ?? when)),
                when - this.context.currentTime, this.buffer.duration]);
            audioEnd = when + this.buffer.duration / this.playbackRate.value;
        }
        return result;
    };
    window.readPresentation = (begin, end) => {
        const inWindow = samples => samples.filter(([time]) => time >= begin && time < end);
        const shown = inWindow(frames);
        const audio = inWindow(blocks);
        const gaps = shown.map(row => row[1]).sort((a,b) => a-b);
        return {
            presentedFps: shown.length / (end - begin),
            frameP95Ms: gaps[Math.ceil(gaps.length * .95) - 1] ?? null,
            sizes: [...new Set(shown.map(row => row[2] + 'x' + row[3]))],
            scheduledBlocks: audio.length,
            scheduledSeconds: audio.reduce((sum, row) => sum + row[3], 0),
            audioGaps: audio.filter(row => row[1] > .001).length,
            maxLeadMs: audio.reduce((max, row) => Math.max(max, row[2] * 1000), 0)
        };
    };
}
module.exports = observePresentation;
