// Observe successful IndexedDB flushes, including the trailing write of a busy queue.
module.exports = function observeStorage() {
    const sync = FS.syncfs;
    window.storageWrites = 0;
    FS.syncfs = (populate, done) => sync.call(FS, populate, error => {
        if (!populate && !error) ++window.storageWrites;
        done(error);
    });
};
