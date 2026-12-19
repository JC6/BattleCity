class Sound {
    constructor(context) {
        this.context = context;
        this.active = false;
        this.playing = new Set();
        this.underruns = 0;
        this.clear();
    }
    activate() {
        const ctx = this.context;
        if (!ctx) return;
        if (ctx.state !== 'running') ctx.resume().catch(console.warn);
        if (this.active) return;
        this.active = true;
        if (ctx.audioWorklet) this.open();
    }
    async open() {
        const url = URL.createObjectURL(new Blob([assets.processor],{type:'text/javascript'}));
        try {
            await this.context.audioWorklet.addModule(url);
            const node = new AudioWorkletNode(this.context,'battlecity',{numberOfInputs:0,outputChannelCount:[1]});
            node.port.onmessage = () => this.underruns++;
            node.connect(this.context.destination);
            this.node = node;
        } catch(error) { console.warn('AudioWorklet unavailable', error); }
        finally { URL.revokeObjectURL(url); }
    }
    clear() {
        this.node?.port.postMessage(null);
        for (const source of this.playing) { source.stop(); source.disconnect(); }
        this.playing.clear();
        this.next = 0;
    }
    push(data, count) {
        const ctx = this.context;
        if (!this.active || ctx.state !== 'running') return;
        if (this.node) {
            const samples = data.slice(0,count);
            this.node.port.postMessage(samples,[samples.buffer]);
            return;
        }
        // Local HTTP without AudioWorklet still supports Web Audio.
        if (this.next - ctx.currentTime > .16) return;
        const buffer = ctx.createBuffer(1,count,ctx.sampleRate);
        buffer.getChannelData(0).set(data.subarray(0,count));
        const source = ctx.createBufferSource();
        source.buffer = buffer;
        source.connect(ctx.destination);
        if (this.next < ctx.currentTime || !this.next) this.next = ctx.currentTime + .075;
        source.start(this.next);
        this.next += buffer.duration;
        this.playing.add(source);
        source.onended = () => { this.playing.delete(source); source.disconnect(); };
    }
}
