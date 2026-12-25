// dijkstra: shortest paths from one node to all others on a grid of 300 x 300 nodes with 8 neighbours each and
// weights of 1-100, kept as adjacency arrays; the queue is a binary heap of (distance, node) pairs written out
// here, and entries that became stale are skipped when they come out. A round builds the graph and runs from 8
// sources. The result is the sum of all shortest distances mod 1000000007, plus the number of entries taken out.
'use strict';
const WIDTH = 300;
const HEIGHT = 300;
const SOURCES = 8;
const MODULUS = 1000000007;
const FAR = 1000000000000;

let seed = 74755;

function nextRandom() {
    seed = ((seed * 1309) + 13849) & 65535;
    return seed;
}

const STEP_X = [1, 1, 0, -1, -1, -1, 0, 1];
const STEP_Y = [0, 1, 1, 1, 0, -1, -1, -1];

// the edges of node n are first[n] .. first[n + 1] - 1 of target and weight
class Graph {
    constructor() {
        this.nodes = WIDTH * HEIGHT;
        this.first = new Array(this.nodes + 1);
        this.target = new Array(this.nodes * 8);
        this.weight = new Array(this.nodes * 8);
        let edges = 0;
        for (let y = 0; y < HEIGHT; y++) {
            for (let x = 0; x < WIDTH; x++) {
                this.first[y * WIDTH + x] = edges;
                for (let d = 0; d < 8; d++) {
                    const nx = x + STEP_X[d];
                    const ny = y + STEP_Y[d];
                    if (nx >= 0 && nx < WIDTH && ny >= 0 && ny < HEIGHT) {
                        this.target[edges] = ny * WIDTH + nx;
                        this.weight[edges] = nextRandom() % 100 + 1;
                        edges++;
                    }
                }
            }
        }
        this.first[this.nodes] = edges;
    }
}

// a binary heap: the smallest distance is at position 0
class Heap {
    constructor(capacity) {
        this.distances = new Array(capacity);
        this.nodes = new Array(capacity);
        this.count = 0;
    }

    push(distance, node) {
        let at = this.count;
        this.count++;
        while (at > 0) {
            const parent = (at - 1) >> 1;
            if (this.distances[parent] <= distance) break;
            this.distances[at] = this.distances[parent];
            this.nodes[at] = this.nodes[parent];
            at = parent;
        }
        this.distances[at] = distance;
        this.nodes[at] = node;
    }

    removeFirst() {
        this.count--;
        const distance = this.distances[this.count];
        const node = this.nodes[this.count];
        let at = 0;
        while (2 * at + 1 < this.count) {
            let child = 2 * at + 1;
            if (child + 1 < this.count && this.distances[child + 1] < this.distances[child]) child++;
            if (distance <= this.distances[child]) break;
            this.distances[at] = this.distances[child];
            this.nodes[at] = this.nodes[child];
            at = child;
        }
        this.distances[at] = distance;
        this.nodes[at] = node;
    }
}

let taken = 0;

// the shortest distance from source to every node, in found
function shortestPaths(g, source, found) {
    for (let i = 0; i < g.nodes; i++) found[i] = FAR;
    const queue = new Heap(g.first[g.nodes] + 1);
    found[source] = 0;
    queue.push(0, source);
    while (queue.count > 0) {
        const distance = queue.distances[0];
        const node = queue.nodes[0];
        queue.removeFirst();
        taken++;
        if (distance > found[node]) continue;
        const end = g.first[node + 1];
        for (let e = g.first[node]; e < end; e++) {
            const next = g.target[e];
            const reached = distance + g.weight[e];
            if (reached < found[next]) {
                found[next] = reached;
                queue.push(reached, next);
            }
        }
    }
}

function oneRound() {
    seed = 74755;
    taken = 0;
    const g = new Graph();
    const found = new Array(g.nodes);
    let sum = 0;
    for (let s = 0; s < SOURCES; s++) {
        shortestPaths(g, (s * 11251 + 7) % g.nodes, found);
        for (let i = 0; i < g.nodes; i++) sum = (sum + found[i]) % MODULUS;
    }
    return sum + taken;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
