// The same BDC bitmap font as the TV. Expand the packed glyphs once, on demand.
function bitmapFont() {
    const data = new DataView(assets.font.buffer, assets.font.byteOffset, assets.font.byteLength);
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

        this.sheets = new Map();
        this.dirty = true;
        window.addEventListener('resize', () => { this.dirty = true; });
    }

    image(type, data) {
        const image = new Image();
        const url = URL.createObjectURL(new Blob([data],{type:'image/'+type}));
        image.onload = () => { this.dirty = true; URL.revokeObjectURL(url); };
        image.src = url;
        return image;
    }

    get api() { return this.game.machine.api; }
    get page() { return this.api.menu_state() & 15; }
    get index() { return this.api.menu_state() >> 4 & 15; }
    mask(locked) {
        return this.game.slots.cards.reduce((bits,c,i) => bits | (c && (!locked || c.locked) ? 1<<i : 0),0);
    }
    close() {
        this.api.game_menu(11,0,0);
        this.preview = null;
        this.game.resume();
        this.game.paint();
    }

    async input(code) {
        if (this.busy) return;
        const key = ['','Escape','Backspace','ArrowUp','ArrowDown','ArrowLeft','ArrowRight',
            'Enter','Delete','Home','End'].indexOf(code);
        if (key < 0) return;
        const g = this.game, prior = this.page;
        if (!prior) {
            g.display.dataset.menu = '1';
            g.sound.clear();
            g.held.clear();
            g.pressed.fill(0);
        }
        this.busy = true;
        try {
            const action = this.api.game_menu(key,this.mask(),this.mask(true));
            if (!this.page) return this.close();
            if (!prior || (prior === 1 && (this.page === 2 || this.page === 3)))
                await g.slots.refresh();
            if (this.page === 9 && prior !== 9) {
                this.distance = this.hold = 0;
                this.previous = performance.now();
            }
            const slot = this.api.menu_state() >> 12, i = this.index;
            if (action === 1) {
                if (await g.slots.access(slot,'save',g.machine.snapshot())) this.close();
                else this.api.game_menu(2,this.mask(),this.mask(true));
            } else if (action === 2) {
                if (await g.slots.access(i,'load') && g.machine.restore(g.slots.cards[i].saved)) this.close();
            } else if (action === 3) await g.slots.access(i,'lock');
            else if (action === 4) { g.reset(); this.close(); }
            else if (action === 5) g.preference('display',i);
            else if (action === 6) g.preference('wallpaper',i);
            else if (action === 7) g.preference('picture',g.preference('picture') ^ (1<<(i-4)));
        } catch (error) { console.error(error); }
        finally { this.busy = false; this.dirty = true; }
    }

    draw() {
        if (!this.dirty && this.page !== 9) return;
        const {canvas, ctx, display} = this.game;
        const width = Math.max(1, Math.round(display.getBoundingClientRect().width * devicePixelRatio));
        const height = Math.round(width * 9 / 16);
        if (canvas.width !== width || canvas.height !== height) {
            canvas.width = width;
            canvas.height = height;
        }
        this.scale = height > 720 ? 1.5 : 1;
        if (!this.sheets.has(this.scale))
            this.sheets.set(this.scale, this.image('png', this.scale === 1 ? assets.menu720 : assets.menu1080));
        this.sheet = this.sheets.get(this.scale);
        if (!this.sheet.naturalWidth) return;
        this.dirty = false;
        this.ctx = ctx;
        ctx.setTransform(width/1280, 0, 0, height/720, 0, 0);
        this.box(0,0,1280,720,'#0a0a0a');
        if (this.page === 9) return this.credits();
        const g=this.game, picture=g.preference('picture');
        const ptr=this.api.menu_layout(g.preference('display'),picture,g.preference('wallpaper'),
            this.mask(),this.mask(true),innerWidth/Math.max(1,innerHeight),0);
        const list=new Float32Array(this.api.memory.buffer,ptr);
        const colors=['black','#033278','#58bfff','#03184e','#000002','white','#80ade7'];
        for (let pos=1;pos<=list[0]*9;pos+=9) {
            const [kind,x,y,w,h,a,b,c,d]=list.subarray(pos,pos+9);
            if (kind===1) {
                this.sprite(a,b,c,d,x,y,w,h);
            } else if (kind===2) this.box(x,y,w,h,colors[a],b);
            else if (kind===3) {
                let text=assets.labels[a].replace('%d',b);
                if (a===0) {
                    const date=new Date(g.slots.cards[b].date);
                    text=[date.getFullYear(),date.getMonth()+1,date.getDate()].map(v=>String(v).padStart(2,'0')).join('/');
                }
                this.label(text,x,y,w,colors[c]);
            } else if (kind===4) {
                const video=g.slots.cards[a].saved.video;
                ctx.drawImage(this.frame(new ImageData(video.subarray(8*256*4,232*256*4),256,224)),x,y,w,h);
            } else if (kind===5) {
                this.walls ??= [0,1,2].map(i=>this.image('jpeg',assets['wall'+i]));
                if (this.walls[a]?.naturalWidth) ctx.drawImage(this.walls[a],x,y,w,h);
            } else if (kind===6) {
                // The game clock is stopped. All five previews share the same visible frame.
                if (!this.preview || this.scan !== (picture & 2)) {
                    this.scan = picture & 2;
                    this.api.game_framebuffer(this.scan);
                    this.preview = this.frame(g.image);
                }
                ctx.imageSmoothingEnabled=!!(picture&1);
                ctx.drawImage(this.preview,x,y,w,h);
                ctx.imageSmoothingEnabled=true;
            }
        }
    }

    frame(image) {
        const frame=document.createElement('canvas');
        frame.width=image.width;
        frame.height=image.height;
        frame.getContext('2d').putImageData(image,0,0);
        return frame;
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

    credits() {
        const now = performance.now(), elapsed = Math.min(.25,(now-this.previous)/1000);
        this.previous = now;
        const end = assets.staff.at(-1)[0]+360;
        this.distance = Math.min(end,this.distance+elapsed*(this.game.held.has('ArrowDown') ? 640 : 80));
        if (this.distance === end) this.hold += elapsed;
        if (this.hold >= 4) { this.input('Backspace'); return; }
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
