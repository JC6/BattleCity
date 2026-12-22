// Compare the snapshot the player saw with the current record in IndexedDB.
// Date alone is not unique when two tabs save in the same millisecond.
function sameCard(a, b) {
    if (!a || !b) return !a && !b;
    const data = a.saved.data, other = b.saved.data;
    return a.date === b.date && a.locked === b.locked && data.length === other.length &&
        data.every((v,i) => v === other[i]);
}

class Slots {
    constructor() {
        this.cards = Array(4).fill(null);
        this.ready = new Promise((resolve, reject) => {
            const open = indexedDB.open('battlecity-native-v2', 1);
            open.onupgradeneeded = () => open.result.createObjectStore('slots');
            open.onerror = () => reject(open.error);
            open.onsuccess = () => resolve(open.result);
        }).catch(error => console.warn('Saves unavailable', error));
    }

    async refresh() {
        const db = await this.ready;
        if (!db) return;
        await new Promise((resolve, reject) => {
            const tx = db.transaction('slots');
            const reads = this.cards.map((_, i) => tx.objectStore('slots').get(i));
            tx.oncomplete = () => {
                this.cards = reads.map(request => request.result || null);
                resolve();
            };
            tx.onabort = () => reject(tx.error);
        });
    }

    // A stale selection only refreshes the preview. Require a new confirmation.
    async access(index, action, snapshot) {
        const db = await this.ready;
        if (!db) return false;
        return new Promise((resolve, reject) => {
            const tx = db.transaction('slots', action === 'load' ? 'readonly' : 'readwrite');
            const store = tx.objectStore('slots');
            const read = store.get(index);
            let card, success = false;
            read.onsuccess = () => {
                card = read.result;
                if (!sameCard(card, this.cards[index])) return;
                if (action === 'load') {
                    success = !!card;
                    return;
                }
                if (action === 'save' && !card?.locked)
                    card = {saved:snapshot, date:Date.now(), locked:false};
                else if (action === 'lock' && card)
                    card = {...card, locked:!card.locked};
                else return;
                store.put(card, index);
                success = true;
            };
            tx.onabort = () => reject(tx.error || Error('Save interrupted'));
            tx.oncomplete = () => {
                this.cards[index] = card || null;
                resolve(success);
            };
        });
    }
}
