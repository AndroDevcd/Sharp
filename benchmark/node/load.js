// The load of benchmark/node: connections that stay open and ask one batch of requests after the
// other for `seconds` seconds. A reply is counted only when it was read whole (by its
// Content-Length, or to the last piece of a reply sent in pieces) and said 200; a batch is sent
// only when the batch before it was answered whole. So what is printed is what the server did.
//
//      node load.js <port> <connections> <seconds> <path> [pipeline=N] [idle=N] [headers=browser]
//
//      pipeline=N       N requests in one write (default 1: ask, wait for the answer, ask)
//      idle=N           N more connections that are opened and never say anything
//      headers=browser  the headers a browser sends (about 800 bytes) instead of two
//
// Prints one line: requests a second, the middle and the 99th-of-100 time of a batch in
// milliseconds, the connections that never got an answer ("starved"), and the errors.
const net = require('net');
const port = +process.argv[2], connections = +process.argv[3], seconds = +process.argv[4];
const path = process.argv[5] || '/hello';
const options = {};
for (const word of process.argv.slice(6)) { const [name, value] = word.split('='); options[name] = value; }
const depth = +(options.pipeline || 1), idle = +(options.idle || 0);

const browser =
    'User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36\r\n' +
    'Accept: text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,image/apng,*/*;q=0.8,application/signed-exchange;v=b3;q=0.7\r\n' +
    'Accept-Encoding: gzip, deflate, br, zstd\r\n' +
    'Accept-Language: en-US,en;q=0.9,de;q=0.8\r\n' +
    'Cache-Control: max-age=0\r\n' +
    'Cookie: session=4f5a9c1e7b2d4a6f8c0e1b3d5f7a9c2e; theme=dark; consent=yes; _ga=GA1.1.1234567890.1700000000; _gid=GA1.1.987654321.1700000000\r\n' +
    'Referer: http://localhost/the/page/before/this/one?with=a&few=parameters\r\n' +
    'Sec-Ch-Ua: "Google Chrome";v="131", "Chromium";v="131", "Not_A Brand";v="24"\r\n' +
    'Sec-Ch-Ua-Mobile: ?0\r\n' +
    'Sec-Ch-Ua-Platform: "Windows"\r\n' +
    'Sec-Fetch-Dest: document\r\n' +
    'Sec-Fetch-Mode: navigate\r\n' +
    'Sec-Fetch-Site: same-origin\r\n' +
    'Sec-Fetch-User: ?1\r\n' +
    'Upgrade-Insecure-Requests: 1\r\n';
const one = `GET ${path} HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n${options.headers === 'browser' ? browser : ''}\r\n`;
const request = Buffer.from(one.repeat(depth));
const until = Date.now() + seconds * 1000;
let done = 0, errors = 0, open = connections, finished = false;
const times = [], answered = new Array(connections).fill(0), quiet = [];

function finish() {
    if (finished) return;
    finished = true;
    times.sort((a, b) => a - b);
    const at = q => times.length ? times[Math.min(times.length - 1, Math.floor(times.length * q))].toFixed(2) : '-';
    const starved = answered.filter(n => n === 0).length;
    console.log(`${Math.round(done / seconds)} req/s  p50 ${at(0.5)} ms  p99 ${at(0.99)} ms  starved ${starved}  errors ${errors}`);
    process.exit(0);
}

function begin() {
    for (let c = 0; c < connections; c++) {
        const socket = net.connect(port, '127.0.0.1');
        let held = Buffer.alloc(0), sent = 0, waiting = 0, closed = false;
        const send = () => { if (Date.now() >= until) { socket.destroy(); return; } sent = performance.now(); waiting = depth; socket.write(request); };
        socket.on('connect', send);
        socket.on('data', chunk => {
            held = held.length ? Buffer.concat([held, chunk]) : chunk;
            for (;;) {
                const head = held.indexOf('\r\n\r\n');
                if (head < 0) return;
                const lines = held.subarray(0, head).toString('latin1');
                let whole;
                if (/transfer-encoding: *chunked/i.test(lines)) {
                    const last = held.indexOf('0\r\n\r\n', head + 4);
                    if (last < 0) return;
                    whole = last + 5;
                } else {
                    const length = /content-length: *(\d+)/i.exec(lines);
                    whole = head + 4 + (length ? +length[1] : 0);
                }
                if (held.length < whole) return;
                if (!lines.startsWith('HTTP/1.1 200')) errors++;
                held = held.subarray(whole);
                done++; answered[c]++;
                if (--waiting === 0) { times.push(performance.now() - sent); send(); }
            }
        });
        socket.on('error', () => { errors++; });
        socket.on('close', () => { if (!closed) { closed = true; if (--open === 0) finish(); } });
    }
    setTimeout(finish, seconds * 1000 + 3000);
}

// the quiet connections first, all of them open before the clock starts
let waitingFor = idle;
if (idle === 0) begin();
for (let i = 0; i < idle; i++) {
    const socket = net.connect(port, '127.0.0.1');
    quiet.push(socket);
    socket.on('connect', () => { if (--waitingFor === 0) begin(); });
    socket.on('error', () => { errors++; if (--waitingFor === 0) begin(); });
}
