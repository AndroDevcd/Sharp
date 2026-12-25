// permute (Are We Fast Yet): every permutation of an array of 6 elements by recursive swapping, counting the calls
// (8660 a run), 10000 runs a round. The result is the count of the last run, times the number of runs.
'use strict';
const SIZE = 6;
const RUNS = 10000;

class Permute {
    constructor() {
        this.count = 0;
        this.v = null;
    }

    swap(i, j) {
        const tmp = this.v[i];
        this.v[i] = this.v[j];
        this.v[j] = tmp;
    }

    permute(n) {
        this.count++;
        if (n !== 0) {
            const n1 = n - 1;
            this.permute(n1);
            for (let i = n1; i >= 0; i--) {
                this.swap(n1, i);
                this.permute(n1);
                this.swap(n1, i);
            }
        }
    }

    run() {
        this.count = 0;
        this.v = new Array(SIZE).fill(0);
        this.permute(SIZE);
        return this.count;
    }
}

function oneRound() {
    let count = 0;
    for (let n = 0; n < RUNS; n++) count = new Permute().run();
    return count * RUNS;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
