// lzw: 500,000 bytes of made-up words are compressed with LZW (codes up to 16 bits, the dictionary thrown away
// and started again when it is full), decompressed and compared with the original, 20 times a round.
// The compressor's dictionary is a hand-written hash table (open addressing over number arrays) from
// prefix code * 256 + next byte to a code; the decompressor's is two arrays (prefix code, last byte) and a stack.
// The result adds up, per pass, the number of codes * 1000003 + a checksum of the decompressed bytes.
// Bytes are in Uint8Array (what a byte buffer is in JavaScript); the number tables are plain arrays.
'use strict';
const SIZE = 500000;
const WORDS = 2000;
const PASSES = 20;
const MAX_CODES = 65536;
const SLOTS = 131072;           // a power of two, twice the number of codes

let seed = 74755;

function nextRandom() {
    seed = ((seed * 1309) + 13849) & 65535;
    return seed;
}

function makeData() {
    const letters = new Uint8Array(WORDS * 10);
    const lengths = new Array(WORDS);
    for (let k = 0; k < WORDS; k++) {
        lengths[k] = 2 + (nextRandom() >> 8) % 4;
        for (let j = 0; j < lengths[k]; j++) letters[k * 10 + j] = 97 + nextRandom() % 26;
    }
    const data = new Uint8Array(SIZE);
    let n = 0;
    let pick = 0;
    while (n < SIZE) {
        const r = nextRandom();
        pick = (pick + Math.floor((r * r) / 65536)) % WORDS;
        const k = pick;
        for (let j = 0; j < lengths[k] && n < SIZE; j++) {
            data[n] = letters[k * 10 + j];
            n++;
        }
        if (n < SIZE) {
            data[n] = 32;
            n++;
        }
    }
    return data;
}

// compresses data[0 .. size) into codes; says how many codes there are
function compress(data, size, codes) {
    const keys = new Array(SLOTS);
    const values = new Array(SLOTS);
    for (let i = 0; i < SLOTS; i++) { keys[i] = -1; values[i] = 0; }
    let next = 256;
    let count = 0;
    let w = data[0];
    for (let i = 1; i < size; i++) {
        const c = data[i];
        const key = w * 256 + c;
        let at = (w * 1031 + c * 40503) & (SLOTS - 1);
        while (keys[at] !== -1 && keys[at] !== key) at = (at + 1) & (SLOTS - 1);
        if (keys[at] === key) {
            w = values[at];
        } else {
            codes[count] = w;
            count++;
            if (next < MAX_CODES) {
                keys[at] = key;
                values[at] = next;
                next++;
            } else {
                for (let k = 0; k < SLOTS; k++) keys[k] = -1;
                next = 256;
            }
            w = c;
        }
    }
    codes[count] = w;
    count++;
    return count;
}

// rebuilds the bytes from the codes into out; says how many bytes there are
function decompress(codes, count, out) {
    const prefix = new Array(MAX_CODES).fill(0);
    const last = new Uint8Array(MAX_CODES);
    const stack = new Uint8Array(MAX_CODES);
    let next = 256;
    let previous = codes[0];
    let first = previous;
    let n = 0;
    out[n] = previous;
    n++;
    for (let j = 1; j < count; j++) {
        const code = codes[j];
        if (next === MAX_CODES) {
            // the compressor threw its dictionary away here: this code is a byte
            next = 256;
            first = code;
            out[n] = code;
            n++;
        } else {
            let depth = 0;
            let c = code;
            if (code === next) {
                // the code that is only being made: the previous text and its first byte again
                stack[depth] = first;
                depth++;
                c = previous;
            }
            while (c >= 256) {
                stack[depth] = last[c];
                depth++;
                c = prefix[c];
            }
            first = c;
            out[n] = c;
            n++;
            while (depth > 0) {
                depth--;
                out[n] = stack[depth];
                n++;
            }
            prefix[next] = previous;
            last[next] = first;
            next++;
        }
        previous = code;
    }
    return n;
}

function onePass(data, size) {
    const codes = new Array(size).fill(0);
    const out = new Uint8Array(size);
    const count = compress(data, size, codes);
    const length = decompress(codes, count, out);
    let result = -1;
    if (length === size) {
        let sum = 0;
        let same = true;
        for (let i = 0; i < size; i++) {
            if (out[i] !== data[i]) same = false;
            sum = (sum + out[i] * (i % 251 + 1)) % 1000000007;
        }
        if (same) result = count * 1000003 + sum;
    }
    return result;
}

function oneRound(data, size) {
    let total = 0;
    for (let n = 0; n < PASSES; n++) total += onePass(data, size);
    return total;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
const data = makeData();
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound(data, SIZE);
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
