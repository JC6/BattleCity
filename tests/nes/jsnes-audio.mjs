// Verify register writes at the APU, before the browser's audio clock and mixer.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {NES} from '../../web/node_modules/jsnes/src/index.js';
import {Machine} from '../../runtime/browser/machine.mjs';

const machine = new Machine(NES,readFileSync(process.argv[2]));
const labels = readFileSync(process.argv[3],'utf8');
const a = Object.fromEntries([...labels.matchAll(/^al (\w+) \._(\w+)$/gm)].map(([,hex,name])=>[name,parseInt(hex,16)]));
const {cpu,papu} = machine.nes;
for (let i=0; i<90; i++) machine.step();
cpu.mem[a.custom] = 1;

let frame, hash, writes, notes;
const note = [];
const forward = papu.writeReg.bind(papu);
papu.writeReg = (address,value,...args) => {
    if (address>=0x4000 && address<0x4010 && frame) {
        const channel = (address-0x4000)>>2, reg = address & 3;
        for (const byte of [frame&255, frame>>8, channel, reg, value])
            hash = Math.imul(hash^byte,16777619)>>>0;
        note[reg] = value;
        if (reg===3) {
            writes++;
            notes[frame*4+channel] = note.join(',');
        }
    }
    return forward(address,value,...args);
};

function play(slots, frames, pause=false) {
    for (const slot of slots) cpu.mem[a.audio_commands+slot]=1;
    hash=2166136261; writes=0; notes=[];
    for (frame=1;frame<=frames;frame++) {
        if (pause && frame===6) cpu.mem[a.audio_paused]=cpu.mem[a.audio_commands]=1;
        if (pause && frame===16) cpu.mem[a.audio_paused]=0;
        machine.step();
    }
    frame=0;
    cpu.mem[a.audio_clear]=1;
    machine.step();
    return notes;
}

const isolated = {};
const cases = readFileSync(new URL('fixtures/audio.csv',import.meta.url),'utf8').trim().split(/\r?\n/).slice(1);
assert.equal(cases.length,27);
for (const line of cases) {
    const [slot,frames,expected,count] = line.split(',').map(Number);
    isolated[slot] = play([slot],frames);
    assert.deepEqual([hash,writes],[expected,count], 'cue '+slot);
}
for (const [frames,channels,pause] of [
    [16,[15,17]], [15,[15,,,10]], [16,[15,17,,10]], [3,[,19,,20]], [108,[24,25,26]], [36,[15,17],true]
]) {
    const slots = channels.filter(Number.isInteger);
    if (slots.includes(17) && slots.includes(10)) slots.push(18);
    const mix = play(slots,frames,pause);
    for (let f=1;f<=frames;f++) for (let c=0;c<4;c++) {
        const got = mix[f*4+c];
        if (pause && f===16) assert.equal(!!got,c<2);
        else {
            const frozen = pause && f>=6 && f<16;
            const tick = frozen ? f-5 : pause && f>16 ? f-10 : f;
            const slot = frozen ? (c===1 ? 0 : undefined) : channels[c];
            assert.equal(got,isolated[slot]?.[tick*4+c], 'tick '+f+' channel '+c);
        }
    }
}
console.log('JSNES passed 27 full APU register traces and 6 mixes');
