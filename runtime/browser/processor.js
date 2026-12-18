// A single mono producer. Use a short prebuffer after pause and discard
// stale sound on rewind. Adjust for small device/display clock differences.
class Output extends AudioWorkletProcessor {
    constructor() {
        super();
        this.buffer = new Float32Array(32768);
        this.read = this.write = this.phase = 0;
        this.ready = false;
        this.port.onmessage = ({data}) => {
            if (!data) {
                this.ready = false;
                this.read = this.write = this.phase = 0;
                return;
            }
            for (let i=0; i<data.length; i++) this.buffer[this.write++ & 32767] = data[i];
            if (this.write - this.read > sampleRate * .20) this.read = this.write - Math.round(sampleRate * .095);
        };
    }
    process(inputs, outputs) {
        const out = outputs[0][0], queued = this.write - this.read;
        if (!this.ready && queued < sampleRate * .085) return true;
        this.ready = true;
        const rate = 1 + Math.max(-.01, Math.min(.01, (queued/sampleRate-.095)*.35));
        for (let i=0; i<out.length; i++) {
            if (this.read + 1 >= this.write) {
                this.ready = false;
                this.port.postMessage('underrun');
                break;
            }
            const a = this.buffer[this.read & 32767], b = this.buffer[(this.read+1) & 32767];
            out[i] = a + (b-a)*this.phase;
            this.phase += rate;
            this.read += this.phase | 0;
            this.phase %= 1;
        }
        return true;
    }
}
registerProcessor('battlecity', Output);
