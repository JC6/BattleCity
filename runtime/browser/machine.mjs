const FPS = 39375000 / 655171;
let assets, wasm;
export async function prepare(files) {
    assets = files;
    assets.labels = JSON.parse(new TextDecoder().decode(files.labels));
    assets.staff = JSON.parse(new TextDecoder().decode(files.staff));
    wasm = await WebAssembly.compile(files.wasm);
}

class Machine {
    constructor(sound) {
        const api = this.api = new WebAssembly.Instance(wasm).exports;
        api.game_init(sound.context?.sampleRate || 48000);
        this.sound = sound;
        this.video = new Uint8ClampedArray(api.memory.buffer, api.game_framebuffer(0), 256*240*4);
        this.samples = new Float32Array(api.memory.buffer, api.game_audio_read(), 1600);
    }
    get frame() { return this.api.game_frame(); }
    step(one, two) {
        this.api.game_step(one, two);
        this.sound.push(this.samples, this.api.game_audio_count());
    }
    snapshot() {
        const api = this.api;
        const data = new Uint8Array(api.memory.buffer, api.game_save(), api.game_save_size()).slice();
        api.game_framebuffer(0);
        return {data, video:this.video.slice()};
    }
    restore({data}) {
        const api = this.api;
        if (!(data instanceof Uint8Array) || data.length !== api.game_save_size()) return false;
        const ptr = api.game_save();
        new Uint8Array(api.memory.buffer, ptr, data.length).set(data);
        return !!api.game_load(ptr, data.length);
    }
}
