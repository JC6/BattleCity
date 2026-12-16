// A transaction replaces the snapshot, preview and lock flag together.
class Slots {
    constructor(identity) {
        this.cards = Array(4).fill(null);
        this.ready = new Promise((resolve, reject) => {
            const open = indexedDB.open('battlecity-jsnes-' + identity, 1);
            open.onupgradeneeded = () => open.result.createObjectStore('slots');
            open.onerror = () => reject(open.error);
            open.onsuccess = () => {
                this.db = open.result;
                const read = this.db.transaction('slots').objectStore('slots').openCursor();
                read.onerror = () => reject(read.error);
                read.onsuccess = () => {
                    const cursor = read.result;
                    if (!cursor) return resolve();
                    this.cards[cursor.key] = cursor.value;
                    cursor.continue();
                };
            };
        }).catch(error => console.warn('Saves unavailable', error));
    }

    async write(index, card) {
        await this.ready;
        if (!this.db) throw Error('Saves unavailable');
        return new Promise((resolve, reject) => {
            const tx = this.db.transaction('slots', 'readwrite');
            const store = tx.objectStore('slots');
            const read = store.get(index);
            let saved;
            read.onsuccess = () => {
                const prior = read.result;
                if (card && !prior?.locked) saved = card;
                if (!card && prior) saved = {...prior, locked: !prior.locked};
                if (saved) store.put(saved, index);
            };
            tx.onabort = () => reject(tx.error || Error('Save interrupted'));
            tx.oncomplete = () => {
                this.cards[index] = saved || read.result || null;
                resolve(!!saved);
            };
        });
    }
}
