// NODE'S WORLD, the part without a server: work.sharp in JavaScript, piece for piece (its top says
// what the pieces are). Prints the same lines:  <name> <milliseconds per round> <rounds> <the number>
const crypto = require('crypto');
const zlib = require('zlib');

// ---------------------------------------------------------------- what the pieces work on, made once
let bigDocument = '', logText = '', blob = null;

function prepare() {
    const made = ['['];
    for (let i = 0; i < 10000; i++) {
        if (i > 0) made.push(',');
        made.push('{"id":', '' + i, ',"name":"item ', '' + i, '","tags":["red","green","blue"],"price":', '' + (i * 3),
            ',"active":', i % 2 === 0 ? 'true' : 'false', ',"note":"a line of text that says nothing"}');
    }
    made.push(']');
    bigDocument = made.join('');

    const lines = [];
    for (let i = 0; i < 20000; i++) {
        lines.push('user' + i + '@mail' + (i % 7) + '.example.com wrote 12' + i + ' words on 2026-12-0' + (i % 9 + 1) + '\n');
    }
    logText = lines.join('');

    blob = Buffer.alloc(16000000);
    for (let i = 0; i < blob.length; i++) blob[i] = (i * 31 + (i >> 8)) % 251;
}

// ---------------------------------------------------------------- 1. one large JSON document read, gone through, written
function benchJsonLarge() {
    const document = JSON.parse(bigDocument);
    let total = 0;
    for (let i = 0; i < document.length; i++) total += document[i].id + document[i].price;
    const written = JSON.stringify(document);
    return total + document.length + (written.length > 900000 ? 1 : 0);
}

// ---------------------------------------------------------------- 2. many small JSON documents read and written
function benchJsonSmall() {
    let total = 0;
    for (let i = 0; i < 200000; i++) {
        const one = JSON.parse('{"id":' + i + ',"name":"user","score":' + (i * 2) + '}');
        total += one.id + one.score + JSON.stringify(one).length;
    }
    return total;
}

// ---------------------------------------------------------------- 3. regular expressions over a large text
const address = /[a-z]+[0-9]+@[a-z0-9]+\.example\.com/g;
const day = /[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]/g;
const digits = /[0-9]+/g;

function benchRegex() {
    return logText.match(address).length + logText.match(day).length + logText.replace(digits, '#').length;
}

// ---------------------------------------------------------------- 4. text: cut apart, changed, put together
function benchText() {
    const lines = logText.split('\n');
    const changed = [];
    let total = 0;
    for (let i = 0; i < lines.length; i++) {
        const line = lines[i];
        if (line.length === 0) continue;
        const loud = line.toUpperCase();
        const said = loud.replace('WROTE', 'SAID');
        total += said.indexOf('WORDS');
        changed.push(said.slice(0, 12) + '|' + i);
    }
    return total + changed.join(',').length;
}

// ---------------------------------------------------------------- 5. 50,000 tasks that each wait a thousandth of a second
async function benchTimers() {
    const waiting = [];
    for (let i = 0; i < 50000; i++) {
        waiting.push(new Promise(done => setTimeout(() => done(i % 7), 1)));
    }
    let total = 0;
    for (let i = 0; i < waiting.length; i++) total += await waiting[i];
    return total;
}

// ---------------------------------------------------------------- 6. a map of 300,000 names, and a million small objects
class Point {
    constructor(x, y) { this.x = x; this.y = y; }
}

function benchMaps() {
    const counts = new Map();
    for (let i = 0; i < 300000; i++) counts.set('key' + i, i);
    let total = 0;
    for (let i = 0; i < 300000; i++) total += counts.get('key' + i);
    for (let i = 0; i < 1000000; i++) {
        const made = new Point(i, i + 1);
        total += made.y - made.x;
    }
    return total + counts.size;
}

// ---------------------------------------------------------------- 7. the SHA-256 of 16 million bytes
function benchSha256() {
    const hex = crypto.createHash('sha256').update(blob).digest('hex');
    let total = 0;
    for (let i = 0; i < hex.length; i++) total += hex.charCodeAt(i);
    return total;
}

// ---------------------------------------------------------------- 8. gzip: a million characters packed and unpacked
function benchGzip() {
    const packed = zlib.gzipSync(Buffer.from(logText, 'latin1'));
    const back = zlib.gunzipSync(packed);
    return back.length + (packed.length < back.length / 2 ? 1 : 0);
}

const leastTime = 2000;

async function timed(name, work) {
    const started = process.hrtime.bigint();
    let rounds = 0, result = 0, took = 0;
    while (took < leastTime) {
        result = await work();
        rounds++;
        took = Number(process.hrtime.bigint() - started) / 1e6;
    }
    console.log(name + ' ' + (took / rounds) + ' ' + rounds + ' ' + result);
}

(async () => {
    prepare();
    await timed('json_large', benchJsonLarge);
    await timed('json_small', benchJsonSmall);
    await timed('regex', benchRegex);
    await timed('text', benchText);
    await timed('timers', benchTimers);
    await timed('maps', benchMaps);
    await timed('sha256', benchSha256);
    await timed('gzip', benchGzip);
})();
