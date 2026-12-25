// havlak (Are We Fast Yet; Hundt, "Loop Recognition in C++/Java/Go/Scala"): the loops of a control flow graph,
// found with Havlak's algorithm (numbering by a depth-first walk, back edges told from the others, union-find).
// A round builds the usual synthetic graph (a small one whose loops are found DUMMY_LOOPS times, then PAR_LOOPS
// branches of PPAR_LOOPS loops that each hold PPPAR_LOOPS base loops) and finds its loops 1 + FIND_ITERATIONS times.
// The result is the number of loops found * 1000000 + the number of basic blocks.
'use strict';
const DUMMY_LOOPS = 100;
const FIND_ITERATIONS = 150;
const PAR_LOOPS = 10;
const PPAR_LOOPS = 10;
const PPPAR_LOOPS = 5;

const UNVISITED = -1;
const MAX_NON_BACK_PREDS = 32 * 1024;

const BB_NONHEADER = 0;
const BB_REDUCIBLE = 1;
const BB_SELF = 2;
const BB_IRREDUCIBLE = 3;
const BB_DEAD = 4;

// ---------------------------------------------------------------- the control flow graph
class BasicBlock {
    constructor(name) {
        this.inEdges = [];
        this.outEdges = [];
        this.name = name;
    }

    getNumPred() { return this.inEdges.length; }

    addOutEdge(to) { this.outEdges.push(to); }

    addInEdge(from) { this.inEdges.push(from); }
}

class BasicBlockEdge {
    constructor(cfg, fromName, toName) {
        this.from = cfg.createNode(fromName);
        this.to = cfg.createNode(toName);
        this.from.addOutEdge(this.to);
        this.to.addInEdge(this.from);
        cfg.addEdge(this);
    }
}

class ControlFlowGraph {
    constructor() {
        this.basicBlockMap = new Map();
        this.startNode = null;
        this.edgeList = [];
    }

    createNode(name) {
        let node = this.basicBlockMap.get(name);
        if (node !== undefined) return node;
        node = new BasicBlock(name);
        this.basicBlockMap.set(name, node);
        if (this.getNumNodes() === 1) this.startNode = node;
        return node;
    }

    addEdge(edge) { this.edgeList.push(edge); }

    getNumNodes() { return this.basicBlockMap.size; }
}

// ---------------------------------------------------------------- loops
class SimpleLoop {
    constructor(bb, isReducible) {
        this.basicBlocks = new Set();
        this.children = new Set();
        this.parent = null;
        this.isRoot = false;
        this.isReducible = isReducible;
        this.counter = 0;
        this.nestingLevel = 0;
        this.depthLevel = 0;
        if (bb !== null) this.basicBlocks.add(bb);
        this.header = bb;
    }

    addNode(bb) { this.basicBlocks.add(bb); }

    addChildLoop(loop) { this.children.add(loop); }

    setParent(parent) {
        this.parent = parent;
        parent.addChildLoop(this);
    }

    setNestingLevel(level) {
        this.nestingLevel = level;
        if (level === 0) this.isRoot = true;
    }
}

class LoopStructureGraph {
    constructor() {
        this.root = new SimpleLoop(null, true);
        this.loops = [];
        this.loopCounter = 0;
        this.root.setNestingLevel(0);
        this.root.counter = this.loopCounter;
        this.loopCounter++;
        this.loops.push(this.root);
    }

    createNewLoop(bb, isReducible) {
        const loop = new SimpleLoop(bb, isReducible);
        loop.counter = this.loopCounter;
        this.loopCounter++;
        this.loops.push(loop);
        return loop;
    }

    getNumLoops() { return this.loops.length; }
}

// ---------------------------------------------------------------- union-find
class UnionFindNode {
    constructor() {
        this.parent = null;
        this.bb = null;
        this.loop = null;
        this.dfsNumber = 0;
    }

    initNode(bb, dfsNumber) {
        this.parent = this;
        this.bb = bb;
        this.dfsNumber = dfsNumber;
        this.loop = null;
    }

    // the head of the set, with the path to it made short
    findSet() {
        const nodeList = [];
        let node = this;
        while (node !== node.parent) {
            if (node.parent !== node.parent.parent) nodeList.push(node);
            node = node.parent;
        }
        for (const iter of nodeList) iter.union(this.parent);
        return node;
    }

    union(other) { this.parent = other; }
}

// ---------------------------------------------------------------- Havlak's loop finder
class HavlakLoopFinder {
    constructor(cfg, lsg) {
        this.cfg = cfg;
        this.lsg = lsg;
        this.nonBackPreds = [];
        this.backPreds = [];
        this.number = new Map();
        this.header = null;
        this.type = null;
        this.last = null;
        this.nodes = null;
    }

    // is w an ancestor of v in the tree of the depth-first walk?
    isAncestor(w, v) {
        return w <= v && v <= this.last[w];
    }

    doDFS(currentNode, current) {
        this.nodes[current].initNode(currentNode, current);
        this.number.set(currentNode, current);

        let lastId = current;
        const outerBlocks = currentNode.outEdges;
        for (let i = 0; i < outerBlocks.length; i++) {
            const target = outerBlocks[i];
            if (this.number.get(target) === UNVISITED) {
                lastId = this.doDFS(target, lastId + 1);
            }
        }
        this.last[current] = lastId;
        return lastId;
    }

    initAllNodes() {
        for (const bb of this.cfg.basicBlockMap.values()) this.number.set(bb, UNVISITED);
        this.doDFS(this.cfg.startNode, 0);
    }

    processEdges(nodeW, w) {
        if (nodeW.getNumPred() > 0) {
            for (const nodeV of nodeW.inEdges) {
                const v = this.number.get(nodeV);
                if (v !== UNVISITED) {
                    if (this.isAncestor(w, v)) {
                        this.backPreds[w].push(v);
                    } else {
                        this.nonBackPreds[w].add(v);
                    }
                }
            }
        }
    }

    identifyEdges(size) {
        for (let w = 0; w < size; w++) {
            this.header[w] = 0;
            this.type[w] = BB_NONHEADER;

            const nodeW = this.nodes[w].bb;
            if (nodeW === null) {
                this.type[w] = BB_DEAD;
            } else {
                this.processEdges(nodeW, w);
            }
        }
    }

    stepD(w, nodePool) {
        for (const v of this.backPreds[w]) {
            if (v !== w) {
                nodePool.push(this.nodes[v].findSet());
            } else {
                this.type[w] = BB_SELF;
            }
        }
    }

    stepEProcessNonBackPreds(w, nodePool, workList, x) {
        for (const iter of this.nonBackPreds[x.dfsNumber]) {
            const y = this.nodes[iter];
            const ydash = y.findSet();

            if (!this.isAncestor(w, ydash.dfsNumber)) {
                this.type[w] = BB_IRREDUCIBLE;
                this.nonBackPreds[w].add(ydash.dfsNumber);
            } else if (ydash.dfsNumber !== w) {
                if (!nodePool.includes(ydash)) {
                    workList.push(ydash);
                    nodePool.push(ydash);
                }
            }
        }
    }

    setLoopAttributes(w, nodePool, loop) {
        this.nodes[w].loop = loop;
        for (const node of nodePool) {
            this.header[node.dfsNumber] = w;
            node.union(this.nodes[w]);

            if (node.loop !== null) {
                node.loop.setParent(loop);
            } else {
                loop.addNode(node.bb);
            }
        }
    }

    findLoops() {
        if (this.cfg.startNode === null) return;

        const size = this.cfg.getNumNodes();
        this.header = new Array(size);
        this.type = new Array(size);
        this.last = new Array(size);
        this.nodes = new Array(size);

        for (let i = 0; i < size; i++) {
            this.nonBackPreds.push(new Set());
            this.backPreds.push([]);
            this.nodes[i] = new UnionFindNode();
        }

        this.initAllNodes();
        this.identifyEdges(size);

        // the start node is the root of every loop
        this.header[0] = 0;

        for (let w = size - 1; w >= 0; w--) {
            // the pool of nodes for this loop header
            const nodePool = [];
            const nodeW = this.nodes[w].bb;

            if (nodeW !== null) {
                this.stepD(w, nodePool);

                // the work list starts as a copy of the pool
                const workList = [];
                for (const niter of nodePool) workList.push(niter);

                if (nodePool.length !== 0) this.type[w] = BB_REDUCIBLE;

                // walk the work list
                while (workList.length > 0) {
                    const x = workList.shift();

                    // a node with a very large number of non-back predecessors: give up
                    const nonBackSize = this.nonBackPreds[x.dfsNumber].size;
                    if (nonBackSize > MAX_NON_BACK_PREDS) return;
                    this.stepEProcessNonBackPreds(w, nodePool, workList, x);
                }

                // collapse/unionize the nodes of the loop into its header
                if (nodePool.length > 0 || this.type[w] === BB_SELF) {
                    const loop = this.lsg.createNewLoop(nodeW, this.type[w] !== BB_IRREDUCIBLE);
                    this.setLoopAttributes(w, nodePool, loop);
                }
            }
        }
    }
}

// ---------------------------------------------------------------- the graph that is searched
class LoopTesterApp {
    constructor() {
        this.cfg = new ControlFlowGraph();
        this.lsg = new LoopStructureGraph();
    }

    buildConnect(start, end) {
        new BasicBlockEdge(this.cfg, start, end);
        return end;
    }

    buildStraight(start, n) {
        for (let i = 0; i < n; i++) this.buildConnect(start + i, start + i + 1);
        return start + n;
    }

    buildDiamond(start) {
        const bb0 = start;
        this.buildConnect(bb0, bb0 + 1);
        this.buildConnect(bb0, bb0 + 2);
        this.buildConnect(bb0 + 1, bb0 + 3);
        this.buildConnect(bb0 + 2, bb0 + 3);
        return bb0 + 3;
    }

    buildBaseLoop(from) {
        const header = this.buildStraight(from, 1);
        const diamond1 = this.buildDiamond(header);
        const d11 = this.buildStraight(diamond1, 1);
        const diamond2 = this.buildDiamond(d11);
        let footer = this.buildStraight(diamond2, 1);
        this.buildConnect(diamond2, d11);
        this.buildConnect(diamond1, header);
        this.buildConnect(footer, from);
        footer = this.buildStraight(footer, 1);
        return footer;
    }

    findLoops(loopStructure) {
        const finder = new HavlakLoopFinder(this.cfg, loopStructure);
        finder.findLoops();
    }

    constructSimpleCFG() {
        this.cfg.createNode(0);
        this.buildBaseLoop(0);
        this.cfg.createNode(1);
        this.buildConnect(0, 2);
    }

    addDummyLoops(numDummyLoops) {
        for (let i = 0; i < numDummyLoops; i++) this.findLoops(this.lsg);
    }

    constructCFG(parLoops, pparLoops, ppparLoops) {
        let n = 2;
        for (let parLoop = 0; parLoop < parLoops; parLoop++) {
            this.cfg.createNode(n + 1);
            this.buildConnect(2, n + 1);
            n += 1;

            for (let i = 0; i < pparLoops; i++) {
                const top = n;
                n = this.buildStraight(n, 1);
                for (let j = 0; j < ppparLoops; j++) n = this.buildBaseLoop(n);
                const bottom = this.buildStraight(n, 1);
                this.buildConnect(n, top);
                n = bottom;
            }
            this.buildConnect(n, 1);
        }
    }
}

function oneRound() {
    const app = new LoopTesterApp();

    app.constructSimpleCFG();
    app.addDummyLoops(DUMMY_LOOPS);
    app.constructCFG(PAR_LOOPS, PPAR_LOOPS, PPPAR_LOOPS);

    app.findLoops(app.lsg);
    for (let i = 0; i < FIND_ITERATIONS; i++) {
        app.findLoops(new LoopStructureGraph());
    }

    return app.lsg.getNumLoops() * 1000000 + app.cfg.getNumNodes();
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
