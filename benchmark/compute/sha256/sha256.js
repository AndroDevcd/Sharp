// sha256: SHA-256 written out by hand, over a buffer of 1 MB of pseudo-random bytes. A round hashes the buffer
// 32 times; after each hash the 32 bytes of the digest are written back into the buffer, so that every hash
// depends on the one before. The result is the first 6 bytes of the last digest as one number.
'use strict';
const SIZE = 1048576;
const PASSES = 32;

const K = new Int32Array([
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
]);

function rotr(x, n) {
    return (x >>> n) | (x << (32 - n));
}

// One block of 64 bytes, starting at data[start], is worked into the state.
function compress(state, data, start, w) {
    for (let i = 0; i < 16; i++) {
        const p = start + i * 4;
        w[i] = (data[p] << 24) | (data[p + 1] << 16) | (data[p + 2] << 8) | data[p + 3];
    }
    for (let i = 16; i < 64; i++) {
        const x = w[i - 15];
        const y = w[i - 2];
        const s0 = rotr(x, 7) ^ rotr(x, 18) ^ (x >>> 3);
        const s1 = rotr(y, 17) ^ rotr(y, 19) ^ (y >>> 10);
        w[i] = (w[i - 16] + s0 + w[i - 7] + s1) | 0;
    }
    let a = state[0];
    let b = state[1];
    let c = state[2];
    let d = state[3];
    let e = state[4];
    let f = state[5];
    let g = state[6];
    let h = state[7];
    for (let i = 0; i < 64; i++) {
        const s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const choice = (e & f) ^ (~e & g);
        const t1 = (h + s1 + choice + K[i] + w[i]) | 0;
        const s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const majority = (a & b) ^ (a & c) ^ (b & c);
        const t2 = (s0 + majority) | 0;
        h = g;
        g = f;
        f = e;
        e = (d + t1) | 0;
        d = c;
        c = b;
        b = a;
        a = (t1 + t2) | 0;
    }
    state[0] = (state[0] + a) | 0;
    state[1] = (state[1] + b) | 0;
    state[2] = (state[2] + c) | 0;
    state[3] = (state[3] + d) | 0;
    state[4] = (state[4] + e) | 0;
    state[5] = (state[5] + f) | 0;
    state[6] = (state[6] + g) | 0;
    state[7] = (state[7] + h) | 0;
}

// The SHA-256 of data[0 .. length) is written into digest (32 bytes).
function sha256(data, length, digest) {
    const state = new Int32Array(8);
    const w = new Int32Array(64);
    const tail = new Uint8Array(128);
    state[0] = 0x6a09e667;
    state[1] = 0xbb67ae85;
    state[2] = 0x3c6ef372;
    state[3] = 0xa54ff53a;
    state[4] = 0x510e527f;
    state[5] = 0x9b05688c;
    state[6] = 0x1f83d9ab;
    state[7] = 0x5be0cd19;
    let start = 0;
    while (start + 64 <= length) {
        compress(state, data, start, w);
        start += 64;
    }
    // what is left, the byte 0x80, zeros, and the length in bits as 8 bytes: one block or two
    const rest = length - start;
    const tailSize = rest + 9 <= 64 ? 64 : 128;
    for (let i = 0; i < tailSize; i++) tail[i] = 0;
    for (let i = 0; i < rest; i++) tail[i] = data[start + i];
    tail[rest] = 0x80;
    let bits = length * 8;
    for (let i = 1; i <= 8; i++) {
        tail[tailSize - i] = bits % 256;
        bits = Math.floor(bits / 256);
    }
    compress(state, tail, 0, w);
    if (tailSize === 128) compress(state, tail, 64, w);
    for (let i = 0; i < 8; i++) {
        digest[i * 4] = (state[i] >>> 24) & 255;
        digest[i * 4 + 1] = (state[i] >>> 16) & 255;
        digest[i * 4 + 2] = (state[i] >>> 8) & 255;
        digest[i * 4 + 3] = state[i] & 255;
    }
}

function oneRound() {
    const buffer = new Uint8Array(SIZE);
    const digest = new Uint8Array(32);
    let seed = 74755;
    for (let i = 0; i < SIZE; i++) {
        seed = ((seed * 1309) + 13849) & 65535;
        buffer[i] = (seed >> 8) & 255;
    }
    for (let pass = 0; pass < PASSES; pass++) {
        sha256(buffer, SIZE, digest);
        for (let i = 0; i < 32; i++) buffer[pass * 64 + i] = digest[i];
    }
    let result = 0;
    for (let i = 0; i < 6; i++) result = result * 256 + digest[i];
    return result;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
