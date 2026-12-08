// The same server as server.sharp, on Node's own http module: node server.js <port>
//
//      /hello          plain text
//      /json           a document that is always the same
//      /items/{id}     a document made for each request
const http = require('http');
const port = +process.argv[2] || 8080;
http.createServer((request, answer) => {
    const path = request.url;
    if (path === '/hello') {
        answer.writeHead(200, { 'Content-Type': 'text/plain; charset=utf-8' });
        answer.end('hello');
    } else if (path === '/json') {
        answer.writeHead(200, { 'Content-Type': 'application/json' });
        answer.end('{"name":"sharp","kind":"language","fast":true}');
    } else if (path.startsWith('/items/')) {
        const id = +path.slice(7);
        answer.writeHead(200, { 'Content-Type': 'application/json' });
        answer.end(JSON.stringify({ id: id, name: 'item ' + id, square: id * id }));
    } else {
        answer.writeHead(404);
        answer.end();
    }
}).listen(port, () => console.log('listening on ' + port));
