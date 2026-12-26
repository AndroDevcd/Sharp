// storage (Are We Fast Yet): a tree of arrays built recursively, 7 levels deep: a leaf is an array of 2 to 11
// empty places (the generator decides), every other node an array of 4 subtrees. RUNS trees a round, each counting
// the arrays it made (5461). The result is the count of the last tree, times the number of runs.
'use strict';
const RUNS = 1000;
const DEPTH = 7;

class Random {
    constructor() {
        this.seed = 74755;
    }

    next() {
        this.seed = ((this.seed * 1309) + 13849) & 65535;
        return this.seed;
    }
}

let count = 0;

function buildTreeDepth(depth, random) {
    count++;
    if (depth === 1) {
        return new Array(random.next() % 10 + 2);
    }
    const arr = new Array(4);
    for (let i = 0; i < 4; i++) arr[i] = buildTreeDepth(depth - 1, random);
    return arr;
}

function oneRun() {
    const random = new Random();
    count = 0;
    buildTreeDepth(DEPTH, random);
    return count;
}

function oneRound() {
    let total = 0;
    for (let n = 0; n < RUNS; n++) total += oneRun();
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
