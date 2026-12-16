// Static UI components exported from this project's menu renderer. Both
// atlases use the same 1280 x 720 design grid. Game images stay live data.
const decode = text => Uint8Array.from(atob(text), ch => ch.charCodeAt(0));
const focusSprites = [[0,2128,340,82,470,98], [342,2128,340,80,470,166],
    [266,2210,336,90,310,480], [604,2210,336,90,646,480], [266,2300,408,90,436,552]];
const counts = {system:5, save:4, load:4, confirm:2, settings:5, screen:7, wallpaper:5, controller:1};
const blue = '#033278', cyan = '#58bfff';

// The same BDC bitmap font as the TV. Expand the packed glyphs once, on demand.
function bitmapFont() {
    const data = new DataView(decode(assets.font).buffer);
    const count = data.getUint32(20), height = data.getUint16(24);
    let at = 32 + count * 16;
    const glyphs = new Map();
    for (let i = 0; i < count; i++) {
        const p = 32 + i * 16;
        const w = data.getUint16(p+12), h = data.getUint16(p+14);
        const image = document.createElement('canvas');
        image.width = w; image.height = h;
        const ctx = image.getContext('2d');
        ctx.fillStyle = 'white';
        for (let j = 0; j < w * h; j++)
            if (data.getUint8(at + (j>>3)) & (128 >> (j&7))) ctx.fillRect(j%w, Math.floor(j/w), 1, 1);
        glyphs.set(String.fromCodePoint(data.getUint32(p)), {image, advance:data.getUint16(p+4),
            x:data.getInt16(p+8), y:height + data.getInt16(26) - data.getInt16(p+10) - h});
        at += Math.ceil(w*h/8);
    }
    // Keep the visible credit lines across frames instead of allocating and
    // tinting new canvases continuously while scrolling.
    const lines = new Map();
    function render(text, color) {
        const chars = Array.from(text, ch => glyphs.get(ch) || glyphs.get('?'));
        const width = chars.reduce((n,g) => n+g.advance, 0);
        if (!width) return;
        const strip = document.createElement('canvas');
        strip.width = width; strip.height = height;
        const c = strip.getContext('2d');
        let x = 0;
        for (const g of chars) {
            if (g.image.width && g.image.height) c.drawImage(g.image, x+g.x, g.y);
            x += g.advance;
        }
        c.globalCompositeOperation = 'source-in';
        c.fillStyle = color;
        c.fillRect(0,0,width,height);
        return strip;
    }
    return (ctx, text, cx, cy, size, color) => {
        const key = color + text;
        let strip = lines.get(key);
        if (!strip) {
            strip = render(text,color);
            if (!strip) return;
            if (lines.size === 32) lines.delete(lines.keys().next().value);
            lines.set(key, strip);
        }
        const w = strip.width * size / height;
        ctx.drawImage(strip, cx-w/2, cy-size/2, w, size);
    };
}

class Menu {
    constructor(game) {
        this.game = game;
        this.stack = [];
        this.sheets = new Map();
        this.dirty = true;
        window.addEventListener('resize', () => { this.dirty = true; });
        game.slots.ready.then(() => { this.dirty = true; });
    }

    image(type, data) {
        const image = new Image();
        image.onload = () => { this.dirty = true; };
        image.src = 'data:image/' + type + ';base64,' + data;
        return image;
    }

    get page() { return this.stack.at(-1)?.page; }
    get index() { return this.stack.at(-1).index; }
    push(page) {
        this.stack.push({page, index:0});
        if (page === 'credits') {
            this.distance = 0;
            this.previous = performance.now();
            this.hold = 0;
        }
    }

    close() {
        this.stack.length = 0;
        this.game.resume();
        this.game.paint();
    }

    input(code) {
        const g = this.game;
        this.dirty = true;
        if (!this.page) {
            g.display.dataset.menu = '1';
            g.sound.clear();
            g.held.clear();
            this.push('system');
            return;
        }
        if (this.busy) return;
        if (code === 'Escape') return this.close();
        if (code === 'Backspace') {
            this.stack.pop();
            if (!this.page) this.close();
            return;
        }
        if (this.page === 'credits') return;
        const row = this.stack.at(-1), n = counts[this.page];
        const delta = code === 'ArrowLeft' || code === 'ArrowUp' ? -1 : 1;
        if (code === 'Home') row.index = 0;
        if (code === 'End') row.index = n-1;
        if (code === 'ArrowDown' || code === 'ArrowUp') row.index = (this.index + n + delta) % n;
        if (code === 'ArrowLeft' || code === 'ArrowRight') {
            if (this.page === 'system') {
                if (this.index === 2 || this.index === 3) row.index = 5-this.index;
            } else if (this.page === 'confirm') row.index ^= 1;
            else if (this.index < 4 && n >= 4) row.index = (this.index + delta + 4) % 4;
        }
        if (code === 'Enter' || (code === 'Delete' && ['save','load'].includes(this.page))) {
            this.busy = true;
            this.choose(code).catch(console.error).finally(() => { this.busy = false; this.dirty = true; });
        }
    }

    async choose(code) {
        const g = this.game, i = this.index, page = this.page;
        if (page === 'system') return this.push(['save','load','settings','confirm','confirm'][i]);
        if (page === 'controller' || (i === counts[page]-1 && ['screen','wallpaper','settings'].includes(page)))
            return this.stack.pop();
        if (page === 'settings') return this.push(['screen','wallpaper','controller','credits'][i]);
        if (page === 'screen' || page === 'wallpaper') {
            if (i < 4) g.preference(page === 'screen' ? 'display' : 'wallpaper', i);
            else g.preference('picture', g.preference('picture') ^ (1 << (i-4)));
            return;
        }
        if (page === 'confirm') {
            if (i) return this.stack.pop();
            if (this.stack[0].index === 0) {
                const saved = g.machine.snapshot();
                if (!await g.slots.write(this.stack[1].index, {saved, date: Date.now(), locked:false})) return;
            } else g.reset();
            this.close();
            return;
        }
        await g.slots.ready;
        const card = g.slots.cards[i];
        if (code === 'Delete') return g.slots.write(i, null);
        if (page === 'save' && !card?.locked) this.push('confirm');
        if (page === 'load' && card) {
            g.restore(card.saved);
            g.history = [];
            this.stack.length = 0;
        }
    }

    draw() {
        if (!this.dirty && this.page !== 'credits') return;
        const {canvas, ctx, display} = this.game;
        const width = Math.max(1, Math.round(display.getBoundingClientRect().width * devicePixelRatio));
        const height = Math.round(width * 9 / 16);
        if (canvas.width !== width || canvas.height !== height) {
            canvas.width = width;
            canvas.height = height;
        }
        this.scale = height > 720 ? 1.5 : 1;
        if (!this.sheets.has(this.scale))
            this.sheets.set(this.scale, this.image('png', assets.menus[this.scale === 1 ? 0 : 1]));
        this.sheet = this.sheets.get(this.scale);
        if (!this.sheet.naturalWidth) return;
        this.dirty = false;
        this.ctx = ctx;
        ctx.setTransform(width/1280, 0, 0, height/720, 0, 0);
        this.box(0,0,1280,720,'#0a0a0a');
        if (this.page === 'credits') return this.credits();
        if (['save','load','system','confirm'].includes(this.page)) this.system();
        else if (this.page === 'settings') {
            this.sprite(0,606,1092,490,94,92);
            if (this.index < 4) this.focus(136+260*this.index,252,230,155);
            else this.focus(470,498,340,44);
        } else this.settings();
        if (this.page === 'controller') this.sprite(644,1760,400,58,0,662);
        else this.sprite(644,1702,530,58,0,662);
        if (['save','load'].includes(this.page) && this.game.slots.cards[this.index]) {
            this.box(510,670,164,50,'black');
            this.label('X  ' + (this.game.slots.cards[this.index].locked ? 'Unlock' : 'Lock'), 572,696,24);
        }
    }

    sprite(u,v,w,h,x,y,dw=w,dh=h) {
        const s = this.scale;
        this.ctx.drawImage(this.sheet,u*s,v*s,w*s,h*s,x,y,dw,dh);
    }

    box(x,y,w,h,color,r=0) {
        const c = this.ctx;
        c.fillStyle = color;
        if (!r) return c.fillRect(x,y,w,h);
        c.beginPath(); c.roundRect(x,y,w,h,r); c.fill();
    }

    label(text,x,y,size,color='white') {
        this.font ??= bitmapFont();
        this.font(this.ctx,text,x,y,size,color);
    }

    focus(x,y,w,h) {
        for (const i of [0,1]) for (const j of [0,1]) {
            const x1 = x-14+i*(w+4), y1 = y-14+j*(h+4);
            this.sprite(12+i*216,2218+j*209,24,24,x1,y1);
        }
    }

    system() {
        const g = this.game, selected = this.stack[0].index;
        this.sprite(0,0,1092,606,94,34);
        this.sprite(...focusSprites[selected]);
        const slot = this.stack[1]?.index;
        if (selected < 2 && slot !== undefined) this.sprite(0,2210,264,250,134+250*slot,242);
        g.slots.cards.forEach((card,i) => {
            if (!card) return;
            const x = Math.round(160 + 249.6*i);
            const d = new Date(card.date);
            const date = [d.getFullYear(),d.getMonth()+1,d.getDate()].map(v=>String(v).padStart(2,'0')).join('/');
            this.box(x+8,268,122,22,blue);
            this.label(date,x+65,279,20);
            if (card.locked) {
                this.box(x+190,268,12,13,cyan,5);
                this.box(x+193,271,6,9,'black',3);
                this.box(x+187,275,17,9,cyan);
            }
            const shot = document.createElement('canvas');
            shot.width=256; shot.height=240;
            const ctx=shot.getContext('2d'), image=ctx.createImageData(256,240);
            const rgba=new Uint32Array(image.data.buffer);
            for (let p=0;p<rgba.length;p++) rgba[p]=card.saved.video[p]|0xff000000;
            ctx.putImageData(image,0,0);
            this.ctx.drawImage(shot,x+9,292,194,170);
        });
        if (this.page !== 'confirm') return;
        this.sprite(0,1702,640,216,320,240);
        const occupied = g.slots.cards[slot];
        if (selected || slot || occupied) {
            this.box(326,252,628,62,'#03184e');
            const text = selected === 4 ? 'Do you really want to close the game and return to' :
                selected === 3 ? 'Do you really want to reset the game?' :
                occupied ? 'Overwrite Save Data ' + (slot+1) + '?' : 'Saving current play state to Save Data ' + (slot+1) + '...';
            this.label(text,640,270,22);
            if (selected === 4) this.label('the Main Menu?',640,292,22);
        }
        if (this.index) {
            this.box(530,390,190,40,'#03184e');
            this.label('Yes',570,408,25); this.label('No',688,408,25,cyan);
        }
    }

    settings() {
        const g = this.game, i = this.index;
        this.sprite(0,1096,1092,606,94,34);
        if (this.page === 'controller') {
            this.box(144,110,992,500,'#000002');
            this.sprite(644,1860,452,42,414,46);
            this.sprite(0,1918,704,210,288,234);
            this.sprite(710,1918,320,96,480,482);
            return;
        }
        const wall = this.page === 'wallpaper', mode = g.preference(wall ? 'wallpaper' : 'display');
        const picture = g.preference('picture');
        if (wall) {
            this.walls ??= assets.walls.map(data => this.image('jpeg', data));
            this.sprite(644,1818,452,42,414,46);
            this.box(796,126,280,100,'#000002');
            this.box(190,470,900,46,'#000002');
        } else for (let n=0;n<2;n++) {
            if (picture & (1<<n)) this.box(852,143+42*n,22,22,cyan,10);
            if (i===4+n) this.focus(800,145+42*n,216,30);
        }
        const preview = (id,x,y,large) => {
            if (wall) {
                const w = large ? 284 : 160, h = large ? 162 : 93;
                if (this.walls[id]?.naturalWidth) this.ctx.drawImage(this.walls[id],x-w/2,y-h/2,w,h);
            } else {
                const w=[76,86,65,134][id]*(large ? 164/86 : 1);
                const h=[56,75,56,75][id]*(large ? 144/75 : 1);
                this.ctx.imageSmoothingEnabled = !!(picture & 1);
                this.sprite(1096,2310,124,106,x-w/2,y-h/2,w,h);
                this.ctx.imageSmoothingEnabled = true;
                if (picture & 2) for(let row=1;row<h;row+=2) this.box(x-w/2,y-h/2+row,w,1,'#0004');
            }
        };
        this.box(505,142,270,153,'black');
        preview(mode,640,219,true);
        for(let n=0;n<4;n++) {
            const x=218+221.44*n;
            this.sprite(n===mode ? 690 : 898,2310,198,120,x-10,350);
            this.box(x+13,366,154,88,'black');
            preview(n,x+90,410,false);
            if (i===n) this.focus(x,357,180,106);
        }
        if (i===counts[this.page]-1) this.focus(472,554,336,44);
    }

    credits() {
        const now = performance.now(), elapsed = Math.min(.25,(now-this.previous)/1000);
        this.previous = now;
        const end = assets.staff.at(-1)[0]+360;
        this.distance = Math.min(end,this.distance+elapsed*(this.game.held.has('ArrowDown') ? 640 : 80));
        if (this.distance === end) this.hold += elapsed;
        if (this.hold >= 4) { this.stack.pop(); this.dirty=true; return; }
        this.box(0,0,1280,720,'black');
        for (const [offset,size,text] of assets.staff) {
            const y=720+offset-this.distance;
            if (y < -36) continue;
            if (y > 756) break;
            this.ctx.globalAlpha = Math.max(0,Math.min(1,y/52,(720-y)/52));
            this.label(text,640,y,size,offset===96 ? '#00b4d9' : 'white');
        }
        this.ctx.globalAlpha = 1;
    }
}
