// Replay the same immutable controller tapes and update records as campaign.lua.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {gunzipSync} from 'node:zlib';
import {NES} from '../../web/node_modules/jsnes/src/index.js';
import {Machine} from '../../runtime/browser/machine.mjs';

const rom = readFileSync(process.argv[2]);
const symbols = readFileSync(process.argv[3], 'utf8');
const a = Object.fromEntries([...symbols.matchAll(/^al (\w+) \._(\w+)$/gm)].map(([,hex,name]) => [name, parseInt(hex,16)]));
const hex = n => n.toString(16).padStart(2, '0');

function terrain(mem) {
    let hash = 2166136261;
    for (let y = 0; y < 26; y++) for (let x = 0; x < 26; x++) {
        const offset = (y >> 1) * 13 + (x >> 1);
        const cell = mem[a.board + offset], type = cell >> 4;
        let tile = 0;
        if (cell & (1 << ((y & 1) * 2 + (x & 1)))) {
            const damage = mem[a.missing_bricks + y * 13 + (x >> 1)];
            tile = type === 1 ? 15 ^ ((damage >> ((x & 1) * 4)) & 15) : [0,15,16,18,34,33,48][type] || 0;
        }
        hash = Math.imul(hash ^ tile, 16777619) >>> 0;
    }
    return hash.toString(16).padStart(8, '0');
}

function sample(mem, players, frame, tick) {
    function slots(base, count, stride) {
        const live = [];
        for (let i = 0; i < count; i++) {
            const p = base + i * stride;
            if (mem[p+3] === 1) live.push(i + hex(mem[p]) + hex(mem[p+1]) + mem[p+2]);
        }
        return live.join('.');
    }
    const stats = Array.from({length: players}, (_,i) => {
        const k = a.tanks + i*13, s = a.scores + i*4;
        const stars = mem[k+3] > 1 && mem[k+3] <= 29 ? 0 : mem[k+7];
        return [mem[a.lives+i], stars, (mem[k+11]+256*mem[k+12]+63)>>6,
            mem[s]+256*mem[s+1]+65536*mem[s+2]+16777216*mem[s+3]].join('/');
    });
    return [frame, tick, slots(a.tanks,8,13), slots(a.shots,10,4), stats.join('.'),
        mem.subarray(a.kills, a.kills + players*4).join('.'), 20 - mem[a.defeated], +!!mem[a.ruined], terrain(mem)].join(',');
}

function replay(name) {
    const loop = name === 'loop';
    function fixture(ext) {
        const base = loop ? 'stages/loop.' + ext + '.gz' : 'campaign/' + name + '.' + ext;
        const file = readFileSync(new URL('fixtures/' + base, import.meta.url));
        return (loop ? gunzipSync(file) : file).toString().trim();
    }
    const tape = Buffer.from(fixture('pads').replace(/\s/g,''), 'hex');
    const expected = fixture('csv').split(/\r?\n/);
    const machine = new Machine(NES, rom);
    const {cpu} = machine.nes, mem = cpu.mem, fetch = cpu._fetch;
    let tick = 0, lastStage = 1, transitions = 0, follow = 0, end, tally = false;
    cpu._fetch = function() {
        const pc = this.REG_PC;
        if (!end && pc === a.play && machine.frame > 470) {
            const stage = mem[a.stage] + 1;
            if (stage !== lastStage) {
                assert.equal(stage, lastStage % 70 + 1);
                transitions++;
                lastStage = stage;
                if (loop) console.log('Stage', stage, 'frame', machine.frame);
            }
            if (loop ? transitions === 70 && follow++ >= 90 : stage === 2) {
                end = loop ? 'loop' : 'stage-2';
            } else {
                const row = sample(mem, name === 'coop' ? 2 : 1, machine.frame, ++tick);
                assert.equal(row + (loop ? ',' + stage : ''), expected[tick-1]);
            }
        }
        if (pc === a.finish_loss_tally) tally = true;
        if (pc === a.title && tick) end = 'title';
        return fetch.call(this);
    };
    while (!end && machine.frame < tape.length / 2 + 1500) {
        const at = (machine.frame - 1) * 2;
        machine.step(tape[at], tape[at+1]);
    }
    // The terminal tally adds three frames to the original title transition.
    assert.equal(tick, expected.length - 1);
    assert.equal([machine.frame-1-(tally ? 3 : 0),'end',end].join(','),expected[tick]);
    console.log(name, tick, 'matched updates, end', end);
}

for (const name of process.argv.slice(4)) replay(name);
