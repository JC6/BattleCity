const buttons = {
    KeyJ: [1, 0], KeyK: [2, 0], KeyN: [0, 1], KeyM: [0, 2],
    ShiftRight: [4, 4], Enter: [8, 8],
    KeyW: [16, 0], KeyS: [32, 0], KeyA: [64, 0], KeyD: [128, 0],
    ArrowUp: [0, 16], ArrowDown: [0, 32], ArrowLeft: [0, 64], ArrowRight: [0, 128]
};

export class Game {
    constructor(context) {
        this.sound = new Sound(context);
        this.slots = new Slots();
        this.canvas = document.querySelector('canvas');
        this.display = this.canvas.parentElement;
        this.ctx = this.canvas.getContext('2d', {alpha:false, desynchronized:true});
        this.held = new Set();
        this.pressed = [0, 0];
        this.hostHold = false;
        this.menu = new Menu(this);
        this.reset(true);
    }

    reset(firstLaunch = false) {
        this.machine = new Machine(this.sound);
        // The static title covers the silent, non-interactive power-on fields.
        // Run them before starting the wall clock only on initial page entry.
        if (firstLaunch) {
            while (this.machine.frame < 21) this.machine.api.game_step(0, 0);
        }
        this.image = new ImageData(this.machine.video.subarray(8*256*4,232*256*4),256,224);
        this.resume();
    }

    syncClock() {
        this.origin = performance.now() - this.machine.frame * 1000 / FPS;
    }

    resume() {
        this.sound.clear();
        this.syncClock();
        this.pressed.fill(0);
        this.held.clear();
        this.display.dataset.menu = '0';
        this.canvas.width = 256;
        this.canvas.height = 224;
        this.canvas.style.imageRendering = this.preference('picture') & 1 ? 'auto' : 'pixelated';
    }

    preference(key, value) {
        const node = key === 'display' ? this.display : key === 'picture' ? this.canvas : document.querySelector('main');
        const attr = key === 'display' ? 'mode' : key;
        if (value !== undefined) {
            node.dataset[attr] = value;
            try { localStorage.setItem('battlecity-' + key, String(value)); } catch {}
            if (key === 'picture') this.canvas.style.imageRendering = value & 1 ? 'auto' : 'pixelated';
            if (key === 'wallpaper' && (value === 1 || value === 2)) {
                const name = value === 1 ? 'battle_stars.jpg' : 'battle_symbols.jpg';
                try { caches.open(cacheName).then(cache => cache.add(name)).catch(() => {}); } catch {}
            }
        }
        return Number(node.dataset[attr] || 0);
    }

    interrupt() {
        this.held.clear();
        this.pressed.fill(0);
        this.sound.clear();
        if (!this.machine.api.game_active()) return;
        this.hostHold = true;
        this.sound.context?.suspend().catch(console.warn);
    }

    key(event, down) {
        const code = event.code;
        if (event.metaKey || event.ctrlKey || event.altKey) {
            this.held.delete(code);
            return;
        }
        if (!Object.hasOwn(buttons, code) && !['KeyR','Escape','Home','End','Delete','Backspace'].includes(code)) return;
        event.preventDefault();
        if (!down) { this.held.delete(code); return; }
        if (this.hostHold) {
            if (code === 'Enter' && !event.repeat && !this.held.size && !document.hidden && document.hasFocus()) {
                this.hostHold = false;
                this.syncClock();
                this.sound.context?.resume().catch(console.warn);
            } else if (code !== 'Enter') this.held.add(code);
            return;
        }
        if (event.repeat) return;
        const context = this.sound.context;
        if (context?.state === 'suspended' || context?.state === 'interrupted')
            context.resume().catch(console.warn);
        if (this.menu.page || code === 'Escape') {
            this.menu.input(code);
            if (this.menu.page) this.held.add(code);
            return;
        }
        if (code === 'KeyR') {
            if (this.machine.api.game_rewind()) {
                this.resume();
                this.paint();
            }
        } else if (buttons[code]) {
            this.held.add(code);
            this.pressed[0] |= buttons[code][0];
            this.pressed[1] |= buttons[code][1];
        }
    }

    restore(saved) {
        if (!this.machine.restore(saved)) return false;
        this.resume();
        this.paint();
        return true;
    }

    step() {
        let [one, two] = this.pressed;
        this.pressed.fill(0);
        for (const code of this.held) {
            const button = buttons[code];
            if (button) { one |= button[0]; two |= button[1]; }
        }
        this.machine.step(one, two);
    }

    paint() {
        this.machine.api.game_framebuffer(this.preference('picture') & 2);
        this.ctx.putImageData(this.image, 0, 0);
        if (this.canvas.hidden && this.machine.frame >= 28) {
            this.canvas.hidden = false;
            document.querySelector('#title').hidden = true;
            this.canvas.focus();
        }
    }

    run = (timestamp) => {
        requestAnimationFrame(this.run);
        if (this.hostHold || document.hidden) return;
        if (this.menu.page) return this.menu.draw();
        // The display timestamp is stable even when the callback starts late.
        const now = timestamp ?? performance.now();
        const due = Math.floor((now - this.origin) * FPS / 1000) - this.machine.frame;
        if (due < 1) return;
        // Bound catch-up work after a long background suspension.
        if (due > FPS) this.origin += (due - 1) * 1000 / FPS;
        const steps = due > FPS ? 1 : Math.min(due, 15);
        for (let i = 0; i < steps; i++) this.step();
        this.paint();
    };
}
