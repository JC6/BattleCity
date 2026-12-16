// Schedule contiguous stereo blocks on the device clock. Keep the correction
// bounded so short display stalls do not change pitch or cancel queued sound.
class Sound {
    constructor(context) {
        this.context = context;
        this.playing = new Set();
        const size = Math.ceil((context?.sampleRate || 48000) / 50);
        this.left = new Float32Array(size);
        this.right = new Float32Array(size);
        this.clear();
    }

    clear() {
        for (const source of this.playing) {
            source.onended = null;
            source.stop();
            source.disconnect();
        }
        this.playing.clear();
        this.next = 0;
        this.averageLead = .08;
        this.count = 0;
    }

    sample = (left, right) => {
        this.left[this.count] = left;
        this.right[this.count++] = right;
        if (this.count === this.left.length) {
            this.schedule();
            this.count = 0;
        }
    };

    schedule() {
        const context = this.context;
        if (context.state !== 'running') return;
        const now = context.currentTime;
        if (this.next - now > .16) return;
        const buffer = context.createBuffer(2, this.count, context.sampleRate);
        if (!this.next || now - this.next > buffer.duration) {
            this.averageLead = .08;
            this.next = now + this.averageLead;
        } else this.next = Math.max(now, this.next);
        buffer.getChannelData(0).set(this.left);
        buffer.getChannelData(1).set(this.right);
        const source = context.createBufferSource();
        source.buffer = buffer;
        source.connect(context.destination);
        this.playing.add(source);
        source.onended = () => { this.playing.delete(source); source.disconnect(); };
        this.averageLead += (this.next - now - this.averageLead) / 32;
        const excess = this.averageLead - Math.max(.05, Math.min(.11, this.averageLead));
        source.playbackRate.value = 1 + Math.max(-.01, Math.min(.01, excess / 2));
        source.start(this.next);
        this.next += buffer.duration / source.playbackRate.value;
    }
}
