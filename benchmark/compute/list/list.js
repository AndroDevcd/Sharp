// list (Are We Fast Yet): three singly linked lists of 15, 10 and 6 elements, and the Takeuchi function written
// on lists (`tail`), RUNS times a round. The result is the length of the list the last call gave (10), times the
// number of runs.
'use strict';
const RUNS = 20000;

class Element {
    constructor(val) {
        this.val = val;
        this.next = null;
    }
}

function makeList(length) {
    if (length === 0) return null;
    const e = new Element(length);
    e.next = makeList(length - 1);
    return e;
}

function length(node) {
    if (node === null) return 0;
    return 1 + length(node.next);
}

function isShorterThan(x, y) {
    let xTail = x;
    let yTail = y;
    while (yTail !== null) {
        if (xTail === null) return true;
        xTail = xTail.next;
        yTail = yTail.next;
    }
    return false;
}

function tail(x, y, z) {
    if (isShorterThan(y, x)) {
        return tail(tail(x.next, y, z), tail(y.next, z, x), tail(z.next, x, y));
    }
    return z;
}

function oneRun() {
    const x = makeList(15);
    const y = makeList(10);
    const z = makeList(6);
    return length(tail(x, y, z));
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
