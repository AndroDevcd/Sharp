// levenshtein: the edit distance between pairs of texts, with the classic table kept as two rows.
// 200 texts of 100-400 lowercase letters; a round takes the distance of 1200 pairs. The result is the sum of the distances.
'use strict';
const TEXTS = 200;
const PAIRS_EACH = 6;

let seed = 74755;

function nextRandom() {
    seed = ((seed * 1309) + 13849) & 65535;
    return seed;
}

function makeText() {
    const length = 100 + nextRandom() % 301;
    let text = '';
    for (let i = 0; i < length; i++) text += String.fromCharCode(97 + nextRandom() % 26);
    return text;
}

function distance(a, b) {
    const n = a.length;
    const m = b.length;
    let previous = new Array(m + 1);
    let current = new Array(m + 1);
    for (let j = 0; j <= m; j++) previous[j] = j;
    for (let i = 1; i <= n; i++) {
        const ca = a.charCodeAt(i - 1);
        current[0] = i;
        for (let j = 1; j <= m; j++) {
            const cost = ca === b.charCodeAt(j - 1) ? 0 : 1;
            let best = previous[j - 1] + cost;
            const up = previous[j] + 1;
            const left = current[j - 1] + 1;
            if (up < best) best = up;
            if (left < best) best = left;
            current[j] = best;
        }
        const swap = previous;
        previous = current;
        current = swap;
    }
    return previous[m];
}

function oneRound() {
    seed = 74755;
    const texts = new Array(TEXTS);
    for (let i = 0; i < TEXTS; i++) texts[i] = makeText();
    let total = 0;
    for (let i = 0; i < TEXTS; i++) {
        for (let k = 1; k <= PAIRS_EACH; k++) {
            total += distance(texts[i], texts[(i + k * 31) % TEXTS]);
        }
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
