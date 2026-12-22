const {chromium}=require('@playwright/test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const dir=process.argv[3];
fs.mkdirSync(dir,{recursive:true});
const checks=[];

(async()=>{
    const browser=await chromium.launch();
    try {
        const page=await browser.newPage();
        await page.goto(process.argv[2]);
        await page.waitForFunction(()=>!!game && game.machine.frame>=270);
        async function scene(name,...buttons) {
            for (const code of buttons) {
                await page.keyboard.press(code);
                await page.waitForFunction(()=>!game.menu.busy);
            }
            for (const height of [720,1080]) {
                await page.setViewportSize({width:height*16/9,height});
                await page.waitForFunction(h=>game.canvas.height===h && game.menu.sheet?.naturalWidth &&
                    !game.menu.dirty,height);
                if (name==='screen-settings') {
                    await page.evaluate(()=>{
                        const {ctx,canvas,image,menu}=game, s=canvas.height/720;
                        const frame=menu.preview.getContext('2d').getImageData(0,0,256,224);
                        if (!frame.data.every((v,i)=>v===image.data[i])) throw Error('Wrong preview frame');
                        // Only Dot-by-Dot is focused. Check the rendered corners, including the atlas.
                        for (let i=0;i<4;i++) {
                            const corner=ctx.getImageData((202+i*221.44)*s,342*s,18*s,18*s).data;
                            const cyan=corner.some((v,j)=>j%4===2 && v>200 && corner[j-1]>130);
                            if (cyan!==(i===2)) throw Error('Unexpected display focus '+i);
                        }
                    });
                }
                const [expectedPage,focus,x,y,w,h]={
                    'system-menu':[1,0,470,98,340,82],
                    'slot-focus':[2,0,133,245,259,47],
                    'confirm-focus':[4,0,530,390,190,40],
                    'load-focus':[1,1,470,166,340,80],
                    'settings-focus':[1,2,310,480,336,90],
                    'screen-settings':[6,2,654,340,200,132]
                }[name];
                const actual=await page.evaluate(([x,y,w,h])=>{
                    const s=game.canvas.height/720;
                    const data=game.ctx.getImageData(x*s,y*s,w*s,h*s).data;
                    let light=0, blue=0;
                    for(let i=0;i<data.length;i+=4){
                        if(data[i+2]>140 && data[i+1]>100) light++;
                        if(data[i+2]>145 && data[i+2]-data[i]>55) blue++;
                    }
                    return [game.menu.page,game.menu.index,light>20,blue>20];
                },[x,y,w,h]);
                assert.deepEqual(actual,[expectedPage,focus,true,true],name+' '+height);
                checks.push(name+'-'+height);
            }
        }
        await scene('system-menu','Escape');
        const frozen=await page.evaluate(()=>game.machine.frame);
        await scene('slot-focus','Enter');
        await scene('confirm-focus','Enter');
        await scene('load-focus','Backspace','Backspace','ArrowDown');
        await scene('settings-focus','ArrowDown');
        await scene('screen-settings','Enter','Enter','ArrowRight','ArrowRight','Enter');
        assert.equal(await page.evaluate(()=>game.machine.frame),frozen);
        // Make the hidden scanlines unmistakable in all four test cards.
        await page.setViewportSize({width:1280,height:720});
        await page.keyboard.press('Backspace');
        await page.keyboard.press('Backspace');
        await page.waitForFunction(()=>game.menu.page===1 && game.canvas.height===720);
        await page.evaluate(()=>{
            const saved=game.machine.snapshot(), rows=new Uint32Array(saved.video.buffer);
            rows.fill(0xffff00ff);
            rows.fill(0xff00ff00,8*256,232*256);
            game.slots.cards=Array.from({length:4},(_,i)=>({date:Date.now(),locked:i%2,saved}));
            game.menu.dirty=true;
            game.menu.draw();
            for (const x of [266,516,765,1015])
                for (const y of [295,377,458])
                    if (game.ctx.getImageData(x,y,1,1).data[1]!==255)
                        throw Error('Wrong save crop '+x+','+y);
        });
        fs.writeFileSync(path.join(dir,'checks.json'),JSON.stringify(checks));
    } finally { await browser.close(); }
})().catch(e=>{console.error(e);process.exit(1);});
