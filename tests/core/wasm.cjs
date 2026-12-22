const fs=require('node:fs');
const assert=require('node:assert/strict');
const path=require('node:path');
const moduleData=new WebAssembly.Module(fs.readFileSync(path.join(process.argv[2],'battlecity.wasm')));
assert.deepEqual(WebAssembly.Module.imports(moduleData),[]);
function machine(){
    const api=new WebAssembly.Instance(moduleData).exports;
    api.game_init(48000);
    return api;
}
const name=process.argv[3], loop=name==='loop';
const bytes=fs.readFileSync(0);
const frames=bytes.readUInt32LE(0);
const input=bytes.subarray(4,4+2*(frames-1));
const native=bytes.subarray(4+input.length);
const stride=loop?4:8;
assert.equal(native.length,frames*stride);
const api=machine(), memory=api.memory.buffer;
const size=api.game_save_size();
const states=new DataView(memory);
let samples=0,cold;
for(let i=0;i<frames;i++){
    const one=i?input[i*2-2]:0, two=i?input[i*2-1]:0;
    api.game_step(one,two);
    const ptr=api.game_save();
    if(states.getUint32(ptr+size-4,true)!==native.readUInt32LE(i*stride))
        throw Error(name+' native/Wasm state mismatch at '+i);
    // Exercise the renderer continuously for at least 30 simulated minutes.
    // The remaining campaign still compares the complete serialized state on every tick.
    if (loop && i<Math.ceil(1800*39375000/655171)) api.game_framebuffer(0);
    if(!loop){
        const video=api.game_framebuffer(0);
        let h=2166136261;
        const pixels=new Uint32Array(memory,video,256*240);
        for(let j=0;j<pixels.length;j++)h=Math.imul(h^pixels[j],16777619);
        if((h>>>0)!==native.readUInt32LE(i*stride+4))
            throw Error(name+' native/Wasm display mismatch at '+i);
    }
    samples+=api.game_audio_count();
    if(i===730){
        cold=machine();
        const dst=cold.game_save();
        new Uint8Array(cold.memory.buffer,dst,size).set(new Uint8Array(memory,ptr,size));
        assert.equal(cold.game_load(dst,size),1);
    }else if(i>730 && i<=850){
        cold.game_step(one,two);
        if(i===850)assert.deepEqual(new Uint8Array(cold.memory.buffer,cold.game_save(),size),
            new Uint8Array(memory,ptr,size));
    }
}
assert.equal(samples,Math.floor(frames*48000*655171/39375000));
assert.equal(api.game_frame(),frames);
assert.equal(api.memory.buffer,memory);
