// Linked into the Emscripten module so the filesystem is available before main.
let storageReady = false;
Module.preRun = Module.preRun || [];
Module.preRun.push(function () {
    addRunDependency('load-states');
    FS.mkdir('/local');
    FS.mount(IDBFS, {}, '/local');
    FS.syncfs(true, function (error) {
        storageReady = !error;
        if (error) report('Browser storage is unavailable. Allow site storage to keep saves.', true);
        removeRunDependency('load-states');
    });
});

// Serialize writes so a second save made during a flush reaches IndexedDB too.
let savingState = false;
let pendingMessage = null;
Module.persistGameState = function persistGameState(message = 'Game saved.') {
    if (!storageReady) {
        report('Browser storage is unavailable. The save is only available in this tab.', true);
        return;
    }
    if (savingState) {
        pendingMessage = message;
        return;
    }
    savingState = true;
    FS.syncfs(false, function (error) {
        savingState = false;
        if (error) report('Could not persist the save. Check available site storage and save again.', true);
        if (pendingMessage !== null) {
            const next = pendingMessage;
            pendingMessage = null;
            persistGameState(next);
        } else if (!error) {
            report(message);
        }
    });
};

Module.stateLoaded = function () {
    Module.clearGameAudio();
    report('Game loaded.');
};

Module.stateRewound = function () {
    Module.clearGameAudio();
    report('Game rewound.');
};
