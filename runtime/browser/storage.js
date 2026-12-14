// Linked into the Emscripten module so the filesystem is available before main.
let storageReady = false;
Module.preRun = Module.preRun || [];
Module.preRun.push(function () {
    FS.writeFile('/game.nes', Module.cartridge);
    Module.cartridge = null;
    addRunDependency('load-states');
    FS.mkdir('/local');
    FS.mount(IDBFS, {}, '/local');
    FS.syncfs(true, function (error) {
        storageReady = !error;
        if (error) console.error('Cannot open game storage', error);
        removeRunDependency('load-states');
    });
});

// Serialize writes so a second save made during a flush reaches IndexedDB too.
let savingState = false;
let pendingSave = false;
Module.persistGameState = function persistGameState() {
    if (!storageReady) {
        console.error('Game storage is unavailable');
        return;
    }
    if (savingState) {
        pendingSave = true;
        return;
    }
    savingState = true;
    FS.syncfs(false, function (error) {
        savingState = false;
        if (error) console.error('Cannot persist game state', error);
        if (pendingSave) {
            pendingSave = false;
            persistGameState();
        }
    });
};
