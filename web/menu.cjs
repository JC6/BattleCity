const {chromium}=require('@playwright/test');
const fs=require('node:fs');
const path=require('node:path');
const dir=path.join(process.argv[3],'web-clock-and-endings/screens');
fs.mkdirSync(dir,{recursive:true});

(async()=>{
    const browser=await chromium.launch();
    try {
        const page=await browser.newPage();
        await page.goto(process.argv[2]);
        await page.keyboard.press('Enter');
        await page.waitForFunction(()=>!!game);
        async function scene(name,...buttons) {
            for (const code of buttons) {
                await page.keyboard.press(code);
                await page.waitForFunction(()=>!game.menu.busy);
            }
            for (const height of [720,1080]) {
                await page.setViewportSize({width:height*16/9,height});
                await page.waitForFunction(h=>game.canvas.height===h && game.menu.sheet?.naturalWidth &&
                    !game.menu.dirty,height);
                for (const suffix of ['','-repeat']) {
                    await page.screenshot({path:path.join(dir,name+'-'+height+suffix+'.png')});
                }
            }
        }
        await scene('system-menu','Escape');
        await scene('slot-focus','Enter');
        await scene('confirm-focus','Enter');
        await scene('load-focus','Backspace','Backspace','ArrowDown');
        await scene('settings-focus','ArrowDown');
        await scene('screen-settings','Enter','Enter','ArrowRight','ArrowRight','Enter');
    } finally { await browser.close(); }
})().catch(e=>{console.error(e);process.exit(1);});
