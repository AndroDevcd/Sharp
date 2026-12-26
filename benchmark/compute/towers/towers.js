// towers (Are We Fast Yet): the Towers of Hanoi with 13 disks. The disks are objects linked into three piles;
// a tower is built on the first pile and moved to the second, 8000 times a round.
// The result is the number of moves made, added up over the runs (8191 a run).
'use strict';
const RUNS = 8000;
const DISKS = 13;

class TowersDisk {
    constructor(size) {
        this.size = size;
        this.next = null;
    }
}

class Towers {
    constructor() {
        this.piles = [null, null, null];
        this.movesDone = 0;
    }

    pushDisk(disk, pile) {
        const top = this.piles[pile];
        if (top !== null && disk.size >= top.size) {
            throw new Error('Cannot put a big disk on a smaller one');
        }
        disk.next = top;
        this.piles[pile] = disk;
    }

    popDiskFrom(pile) {
        const top = this.piles[pile];
        if (top === null) {
            throw new Error('Attempting to remove a disk from an empty pile');
        }
        this.piles[pile] = top.next;
        top.next = null;
        return top;
    }

    moveTopDisk(fromPile, toPile) {
        this.pushDisk(this.popDiskFrom(fromPile), toPile);
        this.movesDone++;
    }

    buildTowerAt(pile, disks) {
        for (let i = disks; i >= 0; i--) this.pushDisk(new TowersDisk(i), pile);
    }

    moveDisks(disks, fromPile, toPile) {
        if (disks === 1) {
            this.moveTopDisk(fromPile, toPile);
        } else {
            const otherPile = (3 - fromPile) - toPile;
            this.moveDisks(disks - 1, fromPile, otherPile);
            this.moveTopDisk(fromPile, toPile);
            this.moveDisks(disks - 1, otherPile, toPile);
        }
    }
}

function oneRound() {
    let total = 0;
    for (let n = 0; n < RUNS; n++) {
        const t = new Towers();
        t.buildTowerAt(0, DISKS);
        t.movesDone = 0;
        t.moveDisks(DISKS, 0, 1);
        total += t.movesDone;
    }
    return total;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
