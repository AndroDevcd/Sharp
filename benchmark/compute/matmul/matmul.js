// matmul: the product of two 600 x 600 matrices of doubles, each an array of rows. The second matrix is
// transposed first, so that the inner loop walks two rows. Every element is a whole number of 1024ths, so
// every sum is exact. The result is the middle element plus the diagonal of the product, in 1048576ths.
'use strict';
const N = 600;

function newMatrix(n) {
    const m = new Array(n);
    for (let i = 0; i < n; i++) m[i] = new Float64Array(n);
    return m;
}

function filled(n, byRow, byColumn) {
    const m = newMatrix(n);
    for (let i = 0; i < n; i++) {
        const row = m[i];
        for (let j = 0; j < n; j++) row[j] = ((i * byRow + j * byColumn) % 1000 - 300) / 1024.0;
    }
    return m;
}

function transposed(m, n) {
    const t = newMatrix(n);
    for (let i = 0; i < n; i++) {
        const row = m[i];
        for (let j = 0; j < n; j++) t[j][i] = row[j];
    }
    return t;
}

function multiplied(a, b, n) {
    const bt = transposed(b, n);
    const c = newMatrix(n);
    for (let i = 0; i < n; i++) {
        const ai = a[i];
        const ci = c[i];
        for (let j = 0; j < n; j++) {
            const bj = bt[j];
            let sum = 0.0;
            for (let k = 0; k < n; k++) sum += ai[k] * bj[k];
            ci[j] = sum;
        }
    }
    return c;
}

function oneRound() {
    const a = filled(N, 31, 17);
    const b = filled(N, 13, 29);
    const c = multiplied(a, b, N);
    let total = c[N >> 1][N >> 1];
    for (let i = 0; i < N; i++) total += c[i][i];
    return Math.floor(total * 1048576.0);
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
