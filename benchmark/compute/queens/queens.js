// queens (Are We Fast Yet): the eight queens problem solved by trying row after row for each column and going
// back when a column has no free row, 200000 times a round. Each run starts from new, empty arrays.
// The result is, added up over the runs that found a solution, the rows the queens stand on (row r counts
// (r + 1) * column).
'use strict';
const RUNS = 200000;

class Board {
    constructor() {
        this.freeRows = new Array(8);
        this.freeMaxs = new Array(16);
        this.freeMins = new Array(16);
        this.queenRows = new Array(8);
        for (let i = 0; i < 8; i++) this.freeRows[i] = true;
        for (let i = 0; i < 16; i++) this.freeMaxs[i] = true;
        for (let i = 0; i < 16; i++) this.freeMins[i] = true;
        for (let i = 0; i < 8; i++) this.queenRows[i] = -1;
    }

    getRowColumn(r, c) {
        return this.freeRows[r] && this.freeMaxs[c + r] && this.freeMins[c - r + 7];
    }

    setRowColumn(r, c, v) {
        this.freeRows[r] = v;
        this.freeMaxs[c + r] = v;
        this.freeMins[c - r + 7] = v;
    }

    placeQueen(c) {
        for (let r = 0; r < 8; r++) {
            if (this.getRowColumn(r, c)) {
                this.queenRows[r] = c;
                this.setRowColumn(r, c, false);
                if (c === 7) return true;
                if (this.placeQueen(c + 1)) return true;
                this.setRowColumn(r, c, true);
            }
        }
        return false;
    }

    checksum() {
        let sum = 0;
        for (let r = 0; r < 8; r++) sum += (r + 1) * this.queenRows[r];
        return sum;
    }
}

function oneRound() {
    let total = 0;
    for (let n = 0; n < RUNS; n++) {
        const b = new Board();
        if (b.placeQueen(0)) total += b.checksum();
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
