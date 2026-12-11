// Node on every processor: `node cluster.js <port> [processes]` runs benchmark/http/server.js in
// that many processes (default: as many as the machine has processors) that share the port.
const cluster = require('cluster');
const os = require('os');
if (cluster.isPrimary) {
    const processes = +process.argv[3] || os.cpus().length;
    for (let i = 0; i < processes; i++) cluster.fork();
    process.on('SIGTERM', () => { for (const id in cluster.workers) cluster.workers[id].kill(); process.exit(0); });
} else {
    require('../http/server.js');
}
