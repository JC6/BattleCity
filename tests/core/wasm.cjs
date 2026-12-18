const fs=require('node:fs');
const assert=require('node:assert/strict');
const path=require('node:path');
const dir=process.argv[2];
const moduleData=new WebAssembly.Module(fs.readFileSync(path.join(dir,'battlecity.wasm')));
assert.deepEqual(WebAssembly.Module.imports(moduleData),[]);
const api=new WebAssembly.Instance(moduleData).exports;
api.game_init(48000);
const tape=Buffer.from(fs.readFileSync(path.join(__dirname,'../fixtures/campaign/coop.pads'),'utf8').replace(/\s/g,''),'hex');
const snapshots=fs.readFileSync(0);
const samples=[];
let at=0;
for(let i=0;i<=850;i++){
    api.game_step(tape[2*i-2],tape[2*i-1]);
    if(i%50===0){
        const size=api.game_save_size();
        const bytes=Buffer.from(api.memory.buffer,api.game_save(),size);
        assert.deepEqual(bytes,snapshots.subarray(at,at+size),'Different state at '+i);
        at+=size;
    }
    if(i===730)samples.push(Buffer.from(new Uint8Array(api.memory.buffer,api.game_save(),api.game_save_size())));
}
assert.equal(at,snapshots.length);
const end=new Uint8Array(api.memory.buffer,api.game_save(),api.game_save_size()).slice();
const cold=new WebAssembly.Instance(moduleData).exports;
cold.game_init(48000);
const ptr=cold.game_save();
new Uint8Array(cold.memory.buffer,ptr,samples[0].length).set(samples[0]);
assert.equal(cold.game_load(ptr,samples[0].length),1);
for(let i=731;i<=850;i++)cold.game_step(tape[2*i-2],tape[2*i-1]);
assert.deepEqual(new Uint8Array(cold.memory.buffer,cold.game_save(),end.length),end);
console.log('WebAssembly matches native snapshots and a cold 120-frame restore.');

// Replay half an hour of game time without a wall clock. Touch presentation
// and audio on every step, including transitions to later stages.
const zlib = require('node:zlib');
const loop = zlib.gunzipSync(fs.readFileSync(path.join(__dirname,'../fixtures/stages/loop.pads.gz')));
const input = Buffer.from(loop.toString().replace(/\s/g,''), 'hex');
const frames = Math.ceil(1800 * 39375000 / 655171);
assert.ok(input.length >= 2 * frames);
api.game_init(48000);
const memory = api.memory.buffer;
let total = 0;
for (let i = 0; i < frames; i++) {
    api.game_step(input[2*i-2], input[2*i-1]);
    api.game_framebuffer(0);
    total += api.game_audio_count();
}
assert.equal(total, Math.floor(frames * 48000 * 655171 / 39375000));
assert.equal(api.game_frame(),frames);
assert.ok(api.memory.buffer === memory);
console.log('30 simulated minutes:', frames,'frames,', total,'samples,', memory.byteLength,'bytes of fixed WebAssembly memory.');
