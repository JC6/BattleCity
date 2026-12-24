// Compare keyboard delivery and canvas cropping with direct controller input.
// Run the checks synchronously so the display refresh rate cannot skip a key.
const fs = require('node:fs');
const path = require('node:path');
function tape(name, frames) {
    const data = fs.readFileSync(path.join(__dirname,'../tests/inputs',name+'.pads'), 'utf8');
    return {name, frames, input:[...Buffer.from(data.replace(/\s/g,''),'hex').subarray(0,frames.at(-1)*2)]};
}

async function battle(page) {
    const tapes = [tape('solo',[568,735]), tape('coop',[568,598,735,1614,1679,1740])];
    await page.evaluate(tapes => {
        const keys = ['KeyJ','KeyK','ShiftRight','Enter','KeyW','KeyS','KeyA','KeyD',
                      'KeyN','KeyM',null,null,'ArrowUp','ArrowDown','ArrowLeft','ArrowRight'];
        const key = (code,down) => window.dispatchEvent(new KeyboardEvent(down?'keydown':'keyup',{code}));
        const tap = code => {key(code,true); key(code,false);};
        const tick = n => {for(let i=0;i<n;i++)game.step();};
        // Read back a separate test surface to keep the live canvas on its
        // normal drawing path during performance measurements.
        const probe = document.createElement('canvas');
        probe.width=256;
        probe.height=224;
        const ctx=probe.getContext('2d',{willReadFrequently:true});
        function hash(height=224) {
            game.paint();
            ctx.drawImage(game.canvas,0,0);
            const image = ctx.getImageData(0,0,256,height);
            let h = 2166136261;
            for (const p of new Uint32Array(image.data.buffer))
                h = Math.imul(h ^ (p & 0xffffff),16777619);
            return h >>> 0;
        }
        // Do not flood the audio output while fast-forwarding. The live run
        // below plays sound at normal speed from the verified battle snapshot.
        const push = game.sound.push;
        game.sound.push = () => {};
        try {
            // Fill the entire cell east of the eagle with steel. The default
            // wall fills only its left half. Check the actual canvas after Start.
            game.reset();
            const enter = (code,n=5) => {tap(code);tick(n);};
            const east = () => {
                game.paint();
                ctx.drawImage(game.canvas,0,0);
                return ctx.getImageData(128,200,16,16).data;
            };
            // Exit attract mode, then enter and leave Construction with one pad.
            // The demo uses two tanks but must not add a second score to the title.
            tick(1100);
            enter('Enter',45);
            const heading = hash(24);
            enter('ShiftRight');
            enter('ShiftRight');
            for (let visit=0;visit<7;visit++) {
                enter('Enter',35);
                enter('Enter',20);
                if (heading!==hash(24)) throw Error('Title changed after Construction');
            }
            enter('ShiftRight');
            const chord = (direction,fire) => {
                key(direction,true);
                enter(fire,3);
                key(direction,false);
                tick(2);
            };
            for (let i=0;i<8;i++) chord('KeyS','KeyN');
            for (let i=0;i<12;i++) chord('KeyD','KeyM');
            enter('Enter',145);
            hash();
            if (!ctx.getImageData(64,56,128,8).data.some((v,i)=>i%4===0 && v===255))
                throw Error('Credit line missing');
            tick(775);
            hash();
            const curtain=ctx.getImageData(0,0,256,224).data;
            for (let i=0;i<curtain.length;i+=4) {
                const y=i>>10, x=(i>>2)&255;
                if (y>=104 && y<112 && x>=96 && x<160) continue;
                if (curtain[i]!==98 || curtain[i+1]!==98 || curtain[i+2]!==98)
                    throw Error('Stage curtain background mismatch');
            }
            game.reset();
            tick(300);
            enter('KeyS');
            enter('ShiftRight');
            enter('ShiftRight');
            enter('Enter',35);
            const original = east();
            for(let i=0;i<7;i++) enter('KeyD');
            for(let i=0;i<12;i++) enter('KeyS');
            for(let i=0;i<10;i++) enter('KeyJ');
            enter('KeyW');
            const painted = east();
            if (original.every((v,i)=>v===painted[i])) throw Error('Construction did not paint');
            enter('Enter',15);
            enter('ShiftRight');
            enter('Enter',45);
            enter('Enter',95);
            const started = east();
            if (game.machine.api.game_active()!==1 || !painted.every((v,i)=>v===started[i]))
                throw Error('Construction terrain changed on start');
            let checkpoint;
            for (const {name,input,frames} of tapes) {
                const direct = new game.machine.constructor(game.sound);
                game.reset();
                let held = 0;
                for (let i=0;i<=input.length/2;i++) {
                    const mask = input[2*i-2] | (input[2*i-1]<<8);
                    for (let j=0;j<keys.length;j++) {
                        const bit=1<<j;
                        if ((held^mask)&bit) key(keys[j],!!(mask&bit));
                    }
                    held = mask;
                    game.step();
                    direct.api.game_step(mask & 255,mask >> 8);
                    if (frames.includes(i)) {
                        if (direct.api.game_active() !== (name==='coop' ? 2 : 1))
                            throw Error(name+' battle did not start');
                        direct.api.game_framebuffer(0);
                        const canvas = hash();
                        const image = ctx.getImageData(0,0,256,224).data;
                        if (!image.every((v,j)=>v===direct.video[8*256*4+j]))
                            throw Error(name+' keyboard or canvas mismatch at frame '+i);
                        if (i===1679) checkpoint=canvas;
                    }
                    if (name==='coop' && i===598) window.battleStart=game.machine.snapshot();
                }
            }
            tap('KeyR');
            if (game.machine.frame!==1680 || hash()!==checkpoint)
                throw Error('Rewind missed checkpoint');
            tap('Enter'); tick(8);
            const paused = hash();
            tick(16);
            if (hash()===paused) throw Error('Pause animation stopped');
            tick(48); // Realign the label, palette and sprite priority phases.
            if (hash()!==paused) throw Error('Battle continued during pause');
            tap('Enter'); tick(40);
            if (hash()===paused) throw Error('Battle did not resume');
        } finally {
            game.sound.push = push;
        }
    },tapes);
}

async function measure(page,seconds) {
    await page.evaluate(() => {
        if (window.battleStart.data[2]!==3) throw Error('Unexpected save format');
        if (!game.machine.restore(window.battleStart)) throw Error('Cannot restore battle');
        game.resume();
        game.paint();
        if (!game.machine.video.every((byte,i)=>byte===window.battleStart.video[i]))
            throw Error('Battle snapshot changed');
    });
    await page.keyboard.down('KeyW');
    await page.keyboard.down('ArrowUp');
    await page.keyboard.press('KeyJ');
    await page.keyboard.press('KeyM');
    const stats=await page.evaluate(async seconds=>{
        const paint=game.paint, delta=[];
        const rate=39375000/655171;
        let begin, frames, last, underruns;
        try {
            await new Promise((resolve,reject)=>{
                const timer=setTimeout(()=>reject(Error('Battle rendering stalled')),seconds*1000+5000);
                game.paint=function() {
                    paint.call(this);
                    const now=performance.now();
                    if (!begin) {
                        begin=last=now;
                        frames=game.machine.frame;
                        underruns=game.sound.underruns;
                        return;
                    }
                    delta.push(now-last);
                    last=now;
                    if (now-begin>=seconds*1000) {clearTimeout(timer); resolve();}
                };
            });
        } finally {
            game.paint=paint;
        }
        delta.sort((a,b)=>a-b);
        const fps=delta.length*1000/(last-begin), p95=delta[Math.floor(.95*delta.length)];
        const speed=(game.machine.frame-frames)*1000/(last-begin)/rate;
        const audio=game.sound.context?.state, worklet=!!game.sound.node;
        underruns=game.sound.underruns-underruns;
        const passed=fps>=55 && p95<=33.4 && Math.abs(speed-1)<=.01 && audio==='running' && underruns===0;
        return {fps,p95,speed,audio,worklet,underruns,passed};
    },seconds);
    await page.keyboard.up('KeyW');
    await page.keyboard.up('ArrowUp');
    return stats;
}
module.exports={battle,measure};
