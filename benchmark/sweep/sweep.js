// SWEEP in JavaScript: the same benchmarks as sweep.sharp, line for line as far
// as the two languages allow.   node sweep.js
//
// Every benchmark runs for at least five seconds (its work again and again),
// and what is printed is the time of ONE round:
//
//      <name> <milliseconds per round> <rounds> <the number>
'use strict';
const fs = require('fs');
const { Worker, isMainThread, parentPort, workerData } = require('worker_threads');

function isPrime(n) {
    if (n < 2) { return false; }
    for (let d = 2; d * d <= n; d++) {
        if (n % d === 0) { return false; }
    }
    return true;
}

// a worker of benchmark 19: counts the primes of its own range, and says how many
if (!isMainThread) {
    const part = workerData.part;
    let count = 0;
    for (let n = part * 60000; n < (part + 1) * 60000; n++) {
        if (isPrime(n)) { count++; }
    }
    parentPort.postMessage(count);
    return;
}

// ---------------------------------------------------------------- 1. calls
function fib(n) {
    if (n < 2) { return n; }
    return fib(n - 1) + fib(n - 2);
}

function benchCalls() {
    return fib(32);
}

// ---------------------------------------------------------------- 2. whole numbers: shifts, xor, remainder
function benchIntMix() {
    let state = 88172645;
    let total = 0;
    for (let i = 0; i < 30000000; i++) {
        state = (state ^ (state << 13)) >>> 0;
        state = state ^ (state >>> 17);
        state = (state ^ (state << 5)) >>> 0;
        total = total + (state % 1000);
    }
    return total;
}

// ---------------------------------------------------------------- 3. sine and cosine together
function benchTrig() {
    let total = 0;
    for (let i = 0; i < 5000000; i++) {
        total = total + Math.sin(i * 0.001) * Math.cos(i * 0.002);
    }
    return total;
}

// ---------------------------------------------------------------- 4. making small objects
class Point {
    constructor(x, y) { this.x = x; this.y = y; }
}

function benchObjects() {
    let total = 0;
    for (let i = 0; i < 5000000; i++) {
        const made = new Point(i, i + 1);
        total = total + made.x + made.y;
    }
    return total;
}

// ---------------------------------------------------------------- 5. a matrix multiplied
function benchMatrix() {
    const size = 120;
    const a = new Float64Array(size * size);
    const b = new Float64Array(size * size);
    const c = new Float64Array(size * size);
    for (let i = 0; i < size * size; i++) {
        a[i] = (i % 17) * 0.5;
        b[i] = (i % 13) * 0.25;
    }
    for (let row = 0; row < size; row++) {
        for (let column = 0; column < size; column++) {
            let sum = 0;
            for (let k = 0; k < size; k++) {
                sum = sum + a[row * size + k] * b[k * size + column];
            }
            c[row * size + column] = sum;
        }
    }
    return c[0] + c[size * size / 2] + c[size * size - 1];
}

// ---------------------------------------------------------------- 6. the sieve of primes
function benchSieve() {
    const limit = 3000000;
    const crossed = new Uint8Array(limit + 1);
    let count = 0;
    for (let i = 2; i <= limit; i++) {
        if (crossed[i] === 0) {
            count++;
            for (let j = i * 2; j <= limit; j = j + i) { crossed[j] = 1; }
        }
    }
    return count;
}

// ---------------------------------------------------------------- 7. a list through blocks
function benchPipeline() {
    const items = [];
    for (let i = 0; i < 1000000; i++) { items.push(i % 1000); }
    const even = items.filter((it) => it % 2 === 0);
    const tripled = even.map((it) => it * 3);
    return tripled.reduce((total, it) => total + it, 0);
}

// ---------------------------------------------------------------- 8. a map from text to a number
function benchMap() {
    const counts = new Map();
    for (let i = 0; i < 200000; i++) { counts.set('key' + i, i); }
    let total = 0;
    for (let i = 0; i < 200000; i++) { total = total + counts.get('key' + i); }
    return total + counts.size;
}

// ---------------------------------------------------------------- 9. text: lines of values
function benchCsv() {
    const pieces = [];
    for (let i = 0; i < 60000; i++) {
        pieces.push('' + i, ',', '' + (i * 2), ',', 'name', '\n');
    }
    const lines = pieces.join('').split('\n');
    if (lines[lines.length - 1] === '') { lines.pop(); }
    let total = 0;
    for (let i = 0; i < lines.length; i++) {
        const parts = lines[i].split(',');
        total = total + parseInt(parts[0], 10) + parseInt(parts[1], 10) + parts[2].length;
    }
    return total;
}

// ---------------------------------------------------------------- 10. json
function benchJson() {
    const records = [];
    for (let i = 0; i < 20000; i++) {
        records.push({ id: i, name: 'record ' + i, score: i * 0.5, active: i % 2 === 0 });
    }
    const text = JSON.stringify(records);
    const back = JSON.parse(text);
    let total = 0;
    for (let i = 0; i < back.length; i++) { total = total + back[i].id + back[i].score; }
    return total + back.length;
}

// ---------------------------------------------------------------- 11. sorting numbers
function benchSort() {
    const items = [];
    let seed = 42;
    for (let i = 0; i < 300000; i++) {
        seed = (seed * 16807) % 2147483647;
        items.push(seed % 1000000);
    }
    items.sort((a, b) => a - b);
    return items[0] + items[150000] + items[299999];
}

// ---------------------------------------------------------------- 12. calls through an interface
class Square {
    constructor(side) { this.side = side; }
    area() { return this.side * this.side; }
}

class Rectangle {
    constructor(width, height) { this.width = width; this.height = height; }
    area() { return this.width * this.height; }
}

class Triangle {
    constructor(baseSide, height) { this.baseSide = baseSide; this.height = height; }
    area() { return this.baseSide * this.height / 2; }
}

function benchDispatch() {
    const shapes = [new Square(2), new Rectangle(2, 3), new Triangle(4, 5)];
    let total = 0;
    for (let i = 0; i < 20000000; i++) {
        total = total + shapes[i % 3].area();
    }
    return total;
}

// ---------------------------------------------------------------- 13. a closure
function benchClosure() {
    const step = 3;
    const add = (value) => value + step;
    let total = 0;
    for (let i = 0; i < 20000000; i++) {
        total = add(total) - (i & 1);
    }
    return total;
}

// ---------------------------------------------------------------- 14. exceptions
function risky(i) {
    if (i % 3 === 0) { throw new Error('a third'); }
    return i;
}

function benchExceptions() {
    let total = 0;
    let caught = 0;
    for (let i = 0; i < 300000; i++) {
        try {
            total = total + risky(i);
        } catch (problem) {
            caught++;
        }
    }
    return total + caught;
}

// ---------------------------------------------------------------- 15. a chain of objects
class Link {
    constructor(value, next) { this.value = value; this.next = next; }
}

function benchChain() {
    let first = null;
    for (let i = 0; i < 1000000; i++) { first = new Link(i % 10, first); }
    let total = 0;
    for (let round = 0; round < 5; round++) {
        let at = first;
        while (at !== null) {
            total = total + at.value;
            at = at.next;
        }
    }
    return total;
}

// ---------------------------------------------------------------- 16. the characters of a text
function benchCharacters() {
    const pieces = [];
    for (let i = 0; i < 100000; i++) { pieces.push('the quick brown fox '); }
    const text = pieces.join('');
    let hash = 2166136261;
    for (let i = 0; i < text.length; i++) {
        hash = Math.imul(hash ^ text.charCodeAt(i), 16777619) >>> 0;
    }
    return hash;
}

// ---------------------------------------------------------------- 17. a file, whole
function benchFile() {
    const place = 'sweep_bench_js.tmp';
    const parts = [];
    for (let i = 0; i < 100000; i++) { parts.push('line number ', '' + i, '\n'); }
    fs.writeFileSync(place, parts.join(''));
    const read = fs.readFileSync(place, 'utf8');
    const lines = read.split('\n');
    if (lines[lines.length - 1] === '') { lines.pop(); }
    let total = 0;
    for (let i = 0; i < lines.length; i++) { total = total + lines[i].length; }
    fs.unlinkSync(place);
    return total + lines.length;
}

// ---------------------------------------------------------------- 18. a file as a stream: many small writes, then line by line
// (Node has no buffered stream that is written and read without `await`: the writes are kept in a
// buffer of 64 KB by hand, which is what a stream of the C library does, and the lines are cut
// out of blocks of 64 KB read one after the other.)
function benchStream() {
    const place = 'sweep_stream_js.tmp';
    const out = fs.openSync(place, 'w');
    let held = [];
    let heldSize = 0;
    for (let i = 0; i < 100000; i++) {
        const piece = 'entry ' + i + '\n';
        held.push(piece);
        heldSize += piece.length;
        if (heldSize >= 65536) { fs.writeSync(out, held.join('')); held = []; heldSize = 0; }
    }
    if (heldSize > 0) { fs.writeSync(out, held.join('')); }
    fs.closeSync(out);

    const back = fs.openSync(place, 'r');
    const block = Buffer.alloc(65536);
    let rest = '';
    let total = 0;
    let lines = 0;
    while (true) {
        const got = fs.readSync(back, block, 0, block.length, null);
        if (got === 0) { break; }
        rest += block.toString('utf8', 0, got);
        let from = 0;
        while (true) {
            const end = rest.indexOf('\n', from);
            if (end < 0) { break; }
            total = total + (end - from);
            lines++;
            from = end + 1;
        }
        rest = rest.substring(from);
    }
    if (rest.length > 0) { total = total + rest.length; lines++; }
    fs.closeSync(back);
    fs.unlinkSync(place);
    return total + lines;
}

// ---------------------------------------------------------------- 19. four threads
function benchThreads() {
    return new Promise((resolve) => {
        let total = 0;
        let left = 4;
        for (let i = 0; i < 4; i++) {
            const worker = new Worker(__filename, { workerData: { part: i } });
            worker.on('message', (count) => {
                total += count;
                left--;
                if (left === 0) { resolve(total); }
            });
        }
    });
}

// ---------------------------------------------------------------- 20. many small tasks started and waited for
async function benchTasks() {
    const waiting = [];
    for (let i = 0; i < 20000; i++) {
        const number = i;
        waiting.push((async () => number % 7)());
    }
    let total = 0;
    for (let i = 0; i < waiting.length; i++) { total = total + await waiting[i]; }
    return total;
}

// ---------------------------------------------------------------- the math functions, one each
const mathCalls = 3000000;

function benchMathSqrt()  { let total = 0; for (let i = 1; i <= mathCalls; i++) { total = total + Math.sqrt(i * 0.5); } return total; }
function benchMathSin()   { let total = 0; for (let i = 1; i <= mathCalls; i++) { total = total + Math.sin(i * 0.001); } return total; }
function benchMathCos()   { let total = 0; for (let i = 1; i <= mathCalls; i++) { total = total + Math.cos(i * 0.001); } return total; }
function benchMathTan()   { let total = 0; for (let i = 1; i <= mathCalls; i++) { total = total + Math.tan(i * 0.0000001); } return total; }
function benchMathAtan2() { let total = 0; for (let i = 1; i <= mathCalls; i++) { total = total + Math.atan2(i * 0.5, 1000.0); } return total; }
function benchMathExp()   { let total = 0; for (let i = 1; i <= mathCalls; i++) { total = total + Math.exp(i * 0.000001); } return total; }
function benchMathLog()   { let total = 0; for (let i = 1; i <= mathCalls; i++) { total = total + Math.log(i * 0.5); } return total; }
function benchMathPow()   { let total = 0; for (let i = 1; i <= mathCalls; i++) { total = total + Math.pow(i * 0.001, 1.5); } return total; }
function benchMathFloor() { let total = 0; for (let i = 1; i <= mathCalls; i++) { total = total + Math.floor(i * 0.37); } return total; }
function benchMathAbs()   { let total = 0; for (let i = 1; i <= mathCalls; i++) { total = total + Math.abs(500000.5 - i); } return total; }
function benchMathMin()   { let total = 0; for (let i = 1; i <= mathCalls; i++) { total = total + Math.min(i * 0.5, 700000.0); } return total; }

// ---------------------------------------------------------------- the runs
const leastTime = 5000;

async function timed(name, work) {
    const started = process.hrtime.bigint();
    let rounds = 0;
    let result = 0;
    let took = 0;
    while (took < leastTime) {
        result = await work();
        rounds++;
        took = Number(process.hrtime.bigint() - started) / 1000000;
    }
    console.log(name + ' ' + (took / rounds) + ' ' + rounds + ' ' + result);
}

async function main() {
    await timed('calls', benchCalls);
    await timed('int_mix', benchIntMix);
    await timed('trig', benchTrig);
    await timed('objects', benchObjects);
    await timed('matrix', benchMatrix);
    await timed('sieve', benchSieve);
    await timed('pipeline', benchPipeline);
    await timed('map', benchMap);
    await timed('csv', benchCsv);
    await timed('json', benchJson);
    await timed('sort', benchSort);
    await timed('dispatch', benchDispatch);
    await timed('closure', benchClosure);
    await timed('exceptions', benchExceptions);
    await timed('chain', benchChain);
    await timed('characters', benchCharacters);
    await timed('file', benchFile);
    await timed('stream', benchStream);
    await timed('threads', benchThreads);
    await timed('tasks', benchTasks);

    await timed('math_sqrt', benchMathSqrt);
    await timed('math_sin', benchMathSin);
    await timed('math_cos', benchMathCos);
    await timed('math_tan', benchMathTan);
    await timed('math_atan2', benchMathAtan2);
    await timed('math_exp', benchMathExp);
    await timed('math_log', benchMathLog);
    await timed('math_pow', benchMathPow);
    await timed('math_floor', benchMathFloor);
    await timed('math_abs', benchMathAbs);
    await timed('math_min', benchMathMin);
    process.exit(0);
}

main();
