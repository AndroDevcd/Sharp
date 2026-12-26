// sieve (Are We Fast Yet): the primes below 5000 with the sieve of Eratosthenes, 3000 times a round.
// The result is the number of primes the last sieve found, times the number of sieves.
'use strict';
const SIZE = 5000;
const SIEVES = 3000;

function sieve(flags, size) {
    let count = 0;
    for (let i = 0; i < size; i++) flags[i] = true;
    for (let i = 2; i <= size; i++) {
        if (flags[i - 1]) {
            count++;
            for (let k = i + i; k <= size; k += i) flags[k - 1] = false;
        }
    }
    return count;
}

function oneRound() {
    let total = 0;
    for (let n = 0; n < SIEVES; n++) {
        const flags = new Array(SIZE);
        total += sieve(flags, SIZE);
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
