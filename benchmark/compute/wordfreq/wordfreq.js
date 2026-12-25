// wordfreq: a text of 300,000 words (5,000 different made-up words, some far more frequent than others) is split
// at its spaces and the words are counted in a map from text to number, 20 times a round with a new map each time;
// then every word of the vocabulary is looked up.
// The result adds up, per count, the sum of count * (index mod 97 + 1) over the vocabulary and the number of
// different words * 1000003.
'use strict';
const VOCABULARY = 5000;
const WORDS = 300000;
const COUNTS = 20;

let seed = 74755;

function nextRandom() {
    seed = ((seed * 1309) + 13849) & 65535;
    return seed;
}

function countWords(text, vocabulary) {
    const counts = new Map();
    const length = text.length;
    let start = 0;
    for (let i = 0; i <= length; i++) {
        if (i === length || text.charCodeAt(i) === 32) {
            const word = text.substring(start, i);
            counts.set(word, (counts.get(word) || 0) + 1);
            start = i + 1;
        }
    }
    let total = 0;
    for (let i = 0; i < VOCABULARY; i++) {
        total += (counts.get(vocabulary[i]) || 0) * (i % 97 + 1);
    }
    total += counts.size * 1000003;
    return total;
}

function oneRound(text, vocabulary) {
    let total = 0;
    for (let n = 0; n < COUNTS; n++) total += countWords(text, vocabulary);
    return total;
}

function makeVocabulary() {
    const vocabulary = new Array(VOCABULARY);
    for (let i = 0; i < VOCABULARY; i++) {
        const letters = 3 + (nextRandom() >> 8) % 8;
        let word = '';
        for (let k = 0; k < letters; k++) word += String.fromCharCode(97 + nextRandom() % 26);
        vocabulary[i] = word;
    }
    return vocabulary;
}

function makeText(vocabulary) {
    let text = '';
    for (let i = 0; i < WORDS; i++) {
        const r = nextRandom();
        const word = vocabulary[Math.floor((r * r) / 65536) % VOCABULARY];
        if (i > 0) text += ' ';
        text += word;
    }
    return text;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
const vocabulary = makeVocabulary();
const text = makeText(vocabulary);
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound(text, vocabulary);
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
