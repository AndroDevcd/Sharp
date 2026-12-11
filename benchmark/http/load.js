// The load of benchmark/http: `connections` connections that stay open, each sending one request
// after the other for `seconds` seconds. Only requests that were ANSWERED are counted, so a server
// that leaves connections unserved cannot hide it.
//
//      node load.js <port> <connections> <seconds> <path>
//
// Prints one line: requests a second, the middle and the 99th-of-100 time of a request in
// milliseconds, the connections that never got an answer ("starved"), and the errors.
const net = require('net');
const port = +process.argv[2], connections = +process.argv[3], seconds = +process.argv[4];
const path = process.argv[5] || '/hello';
const request = Buffer.from(`GET ${path} HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n`);
const until = Date.now() + seconds * 1000;
let done = 0, errors = 0, open = connections;
const times = [], answered = new Array(connections).fill(0);

function finish() {
    times.sort((a, b) => a - b);
    const at = q => times.length ? times[Math.min(times.length - 1, Math.floor(times.length * q))].toFixed(2) : '-';
    const starved = answered.filter(n => n === 0).length;
    console.log(`${connections} connections  ${path}  ${Math.round(done / seconds)} req/s  p50 ${at(0.5)} ms  p99 ${at(0.99)} ms  starved ${starved}  errors ${errors}`);
    process.exit(0);
}

for (let c = 0; c < connections; c++) {
    const socket = net.connect(port, '127.0.0.1');
    let held = Buffer.alloc(0), sent = 0, closed = false;
    const send = () => { if (Date.now() >= until) { socket.destroy(); return; } sent = performance.now(); socket.write(request); };
    socket.on('connect', send);
    socket.on('data', chunk => {
        held = held.length ? Buffer.concat([held, chunk]) : chunk;
        for (;;) {
            const head = held.indexOf('\r\n\r\n');
            if (head < 0) return;
            const lines = held.subarray(0, head).toString('latin1');
            let whole;
            if (/transfer-encoding: *chunked/i.test(lines)) {
                // (a reply in pieces ends with the empty piece; counting it at its head would count it twice)
                const last = held.indexOf('0\r\n\r\n', head + 4);
                if (last < 0) return;
                whole = last + 5;
            } else {
                const length = /content-length: *(\d+)/i.exec(lines);
                whole = head + 4 + (length ? +length[1] : 0);
            }
            if (held.length < whole) return;
            held = held.subarray(whole);
            done++; answered[c]++;
            times.push(performance.now() - sent);
            send();
        }
    });
    socket.on('error', () => { errors++; });
    socket.on('close', () => { if (!closed) { closed = true; if (--open === 0) finish(); } });
}
setTimeout(finish, seconds * 1000 + 3000);
