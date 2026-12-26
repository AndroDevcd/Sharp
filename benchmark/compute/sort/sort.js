// sort: 400,000 whole numbers sorted twice, by a top-down merge sort (one auxiliary array) and by a heap sort,
// both written out here. The result is a checksum over the sorted array (-1 if the two sorts disagree).
'use strict';
const COUNT = 400000;
const MODULUS = 1000000007;

let seed = 74755;

function nextRandom() {
    seed = ((seed * 1309) + 13849) & 65535;
    return seed;
}

// sorts a[low .. high - 1]
function mergeSort(a, aux, low, high) {
    if (high - low < 2) return;
    const middle = low + Math.floor((high - low) / 2);
    mergeSort(a, aux, low, middle);
    mergeSort(a, aux, middle, high);
    let i = low;
    let j = middle;
    let k = low;
    while (i < middle && j < high) {
        if (a[j] < a[i]) aux[k++] = a[j++];
        else aux[k++] = a[i++];
    }
    while (i < middle) aux[k++] = a[i++];
    while (j < high) aux[k++] = a[j++];
    for (k = low; k < high; k++) a[k] = aux[k];
}

function siftDown(a, start, end) {
    let root = start;
    while (2 * root + 1 < end) {
        let child = 2 * root + 1;
        if (child + 1 < end && a[child] < a[child + 1]) child++;
        if (a[root] >= a[child]) return;
        const held = a[root];
        a[root] = a[child];
        a[child] = held;
        root = child;
    }
}

function heapSort(a, count) {
    for (let start = Math.floor(count / 2) - 1; start >= 0; start--) siftDown(a, start, count);
    for (let end = count - 1; end > 0; end--) {
        const held = a[0];
        a[0] = a[end];
        a[end] = held;
        siftDown(a, 0, end);
    }
}

function oneRound() {
    seed = 74755;
    const numbers = new Array(COUNT);
    for (let i = 0; i < COUNT; i++) {
        const high = nextRandom();
        const low = nextRandom();
        numbers[i] = (high * 65536 + low + i * 7919) % MODULUS;
    }
    const merged = new Array(COUNT);
    const heaped = new Array(COUNT);
    const aux = new Array(COUNT);
    for (let i = 0; i < COUNT; i++) {
        merged[i] = numbers[i];
        heaped[i] = numbers[i];
    }
    mergeSort(merged, aux, 0, COUNT);
    heapSort(heaped, COUNT);
    let sum = 0;
    for (let i = 0; i < COUNT; i++) {
        if (merged[i] !== heaped[i]) { sum = -1; break; }
        sum = (sum + merged[i] * (i % 1000 + 1)) % MODULUS;
    }
    return sum;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
