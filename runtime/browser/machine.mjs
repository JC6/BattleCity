// The CPU clock is 1/12 of the NTSC master clock. A rendered frame averages
// 89341.5 PPU dots, with three dots per CPU cycle.
export const CPU_HZ = 19687500 / 11;
export const FPS = CPU_HZ * 3 / 89341.5;

export class Machine {
    constructor(NES, rom, options = {}) {
        this.nes = new NES(options);
        this.nes.loadROM(rom);
        this.frame = 0;
        this.pads = [0, 0];
        this.video = new Uint32Array(256 * 240);
        this.configure(true);
    }

    // JSNES rebuilds all devices on reset and restore. Keep the two fast paths
    // local to our MMC5 board (fixed 32 KiB PRG, complete 8 KiB CHR banks).
    configure(powerOn) {
        const {rom, mmap, cpu, ppu} = this.nes;
        if (rom.mapperType === 5) {
            if (powerOn) mmap.write(0x5100, 0);
            if (rom.romCount !== 2 || mmap.prgMode !== 0) throw Error('Unexpected PRG layout');
            mmap.readsPrgFromCpuMem = () => true;
            cpu._updatePrgReadPath();
            mmap.load8kVromBank = (bank, address) => {
                ppu.triggerRendering();
                ppu.vramMem.set(rom.vrom[bank], address);
                ppu.vramMem.set(rom.vrom[bank + 1], address + 4096);
            };
        }
        // Same four measured colors as the TV palette, packed as BGR.
        const palette = ppu.palTable;
        Object.assign(palette.emphTable[0], {0: 0x626262, 6: 0x00005d, 16: 0xa5a5a5, 23: 0x004093});
        if (palette.currentEmph === 0) palette.curTable.set(palette.emphTable[0]);
        ppu.updatePalettes();
        ppu.clipToTvSize = false;
    }

    step(first = 0, second = 0) {
        // Present the completed field and latch both controller ports at VBlank.
        this.video.set(this.nes.ppu.buffer);
        this.nes.frame();
        this.frame++;
        this.setPad(0, first);
        this.setPad(1, second);
    }

    setPad(port, buttons) {
        let changed = this.pads[port] ^ buttons;
        for (let bit = 0; changed; bit++, changed >>>= 1) {
            if (!(changed & 1)) continue;
            if (buttons & (1 << bit)) this.nes.buttonDown(port + 1, bit);
            else this.nes.buttonUp(port + 1, bit);
        }
        this.pads[port] = buttons;
    }

    snapshot() {
        // JSNES normally expands 160 KiB of typed RAM into boxed numbers.
        // Serialize register state through a read-only view, then clone the
        // original RAM buffers directly. The running core is never mutated.
        const view = Object.create(this.nes);
        const buffers = [['cpu','mem'], ['ppu','vramMem'], ['mmap','prgRam']];
        for (const [device,key] of buffers) {
            view[device] = Object.create(this.nes[device]);
            view[device][key] = [];
        }
        const state = view.toJSON();
        for (const [device,key] of buffers) {
            if (this.nes[device][key]) state[device][key] = this.nes[device][key];
        }
        return structuredClone({state, frame:this.frame, pads:this.pads,
            video:this.video, next:this.nes.ppu.buffer});
    }

    restore(saved) {
        this.nes.fromJSON(structuredClone(saved.state));
        this.configure(false);
        this.frame = saved.frame;
        this.pads = saved.pads.slice();
        this.video.set(saved.video);
        this.nes.ppu.buffer.set(saved.next);
    }
}
