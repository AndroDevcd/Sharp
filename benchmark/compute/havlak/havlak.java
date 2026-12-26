// havlak (Are We Fast Yet; Hundt, "Loop Recognition in C++/Java/Go/Scala"): the loops of a control flow graph,
// found with Havlak's algorithm (numbering by a depth-first walk, back edges told from the others, union-find).
// A round builds the usual synthetic graph (a small one whose loops are found DUMMY_LOOPS times, then PAR_LOOPS
// branches of PPAR_LOOPS loops that each hold PPPAR_LOOPS base loops) and finds its loops 1 + FIND_ITERATIONS times.
// The result is the number of loops found * 1000000 + the number of basic blocks.
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

public class havlak {
    static final int DUMMY_LOOPS = 100;
    static final int FIND_ITERATIONS = 150;
    static final int PAR_LOOPS = 10;
    static final int PPAR_LOOPS = 10;
    static final int PPPAR_LOOPS = 5;

    static final int UNVISITED = -1;
    static final int MAX_NON_BACK_PREDS = 32 * 1024;

    static final int BB_NONHEADER = 0;
    static final int BB_REDUCIBLE = 1;
    static final int BB_SELF = 2;
    static final int BB_IRREDUCIBLE = 3;
    static final int BB_DEAD = 4;

    // ---------------------------------------------------------------- the control flow graph
    static final class BasicBlock {
        final List<BasicBlock> inEdges = new ArrayList<>();
        final List<BasicBlock> outEdges = new ArrayList<>();
        final int name;

        BasicBlock(int name) { this.name = name; }

        int getNumPred() { return inEdges.size(); }

        void addOutEdge(BasicBlock to) { outEdges.add(to); }

        void addInEdge(BasicBlock from) { inEdges.add(from); }

        @Override
        public int hashCode() { return name; }
    }

    static final class BasicBlockEdge {
        final BasicBlock from;
        final BasicBlock to;

        BasicBlockEdge(ControlFlowGraph cfg, int fromName, int toName) {
            from = cfg.createNode(fromName);
            to = cfg.createNode(toName);
            from.addOutEdge(to);
            to.addInEdge(from);
            cfg.addEdge(this);
        }
    }

    static final class ControlFlowGraph {
        final Map<Integer, BasicBlock> basicBlockMap = new HashMap<>();
        BasicBlock startNode = null;
        final List<BasicBlockEdge> edgeList = new ArrayList<>();

        BasicBlock createNode(int name) {
            BasicBlock node = basicBlockMap.get(name);
            if (node != null) return node;
            node = new BasicBlock(name);
            basicBlockMap.put(name, node);
            if (getNumNodes() == 1) startNode = node;
            return node;
        }

        void addEdge(BasicBlockEdge edge) { edgeList.add(edge); }

        int getNumNodes() { return basicBlockMap.size(); }
    }

    // ---------------------------------------------------------------- loops
    static final class SimpleLoop {
        final Set<BasicBlock> basicBlocks = new HashSet<>();
        final Set<SimpleLoop> children = new HashSet<>();
        SimpleLoop parent = null;
        final BasicBlock header;
        boolean isRoot = false;
        final boolean isReducible;
        int counter = 0;
        int nestingLevel = 0;
        int depthLevel = 0;

        SimpleLoop(BasicBlock bb, boolean isReducible) {
            this.isReducible = isReducible;
            if (bb != null) basicBlocks.add(bb);
            header = bb;
        }

        void addNode(BasicBlock bb) { basicBlocks.add(bb); }

        void addChildLoop(SimpleLoop loop) { children.add(loop); }

        void setParent(SimpleLoop parent) {
            this.parent = parent;
            parent.addChildLoop(this);
        }

        void setNestingLevel(int level) {
            nestingLevel = level;
            if (level == 0) isRoot = true;
        }

        @Override
        public int hashCode() { return counter; }
    }

    static final class LoopStructureGraph {
        final SimpleLoop root;
        final List<SimpleLoop> loops = new ArrayList<>();
        int loopCounter = 0;

        LoopStructureGraph() {
            root = new SimpleLoop(null, true);
            root.setNestingLevel(0);
            root.counter = loopCounter;
            loopCounter++;
            loops.add(root);
        }

        SimpleLoop createNewLoop(BasicBlock bb, boolean isReducible) {
            SimpleLoop loop = new SimpleLoop(bb, isReducible);
            loop.counter = loopCounter;
            loopCounter++;
            loops.add(loop);
            return loop;
        }

        int getNumLoops() { return loops.size(); }
    }

    // ---------------------------------------------------------------- union-find
    static final class UnionFindNode {
        UnionFindNode parent = null;
        BasicBlock bb = null;
        SimpleLoop loop = null;
        int dfsNumber = 0;

        void initNode(BasicBlock bb, int dfsNumber) {
            this.parent = this;
            this.bb = bb;
            this.dfsNumber = dfsNumber;
            this.loop = null;
        }

        // the head of the set, with the path to it made short
        UnionFindNode findSet() {
            List<UnionFindNode> nodeList = new ArrayList<>();
            UnionFindNode node = this;
            while (node != node.parent) {
                if (node.parent != node.parent.parent) nodeList.add(node);
                node = node.parent;
            }
            for (UnionFindNode iter : nodeList) iter.union(parent);
            return node;
        }

        void union(UnionFindNode other) { parent = other; }
    }

    // ---------------------------------------------------------------- Havlak's loop finder
    static final class HavlakLoopFinder {
        final ControlFlowGraph cfg;
        final LoopStructureGraph lsg;
        final List<Set<Integer>> nonBackPreds = new ArrayList<>();
        final List<List<Integer>> backPreds = new ArrayList<>();
        final Map<BasicBlock, Integer> number = new HashMap<>();
        int[] header;
        int[] type;
        int[] last;
        UnionFindNode[] nodes;

        HavlakLoopFinder(ControlFlowGraph cfg, LoopStructureGraph lsg) {
            this.cfg = cfg;
            this.lsg = lsg;
        }

        // is w an ancestor of v in the tree of the depth-first walk?
        boolean isAncestor(int w, int v) {
            return w <= v && v <= last[w];
        }

        int doDFS(BasicBlock currentNode, int current) {
            nodes[current].initNode(currentNode, current);
            number.put(currentNode, current);

            int lastId = current;
            List<BasicBlock> outerBlocks = currentNode.outEdges;
            for (int i = 0; i < outerBlocks.size(); i++) {
                BasicBlock target = outerBlocks.get(i);
                if (number.get(target) == UNVISITED) {
                    lastId = doDFS(target, lastId + 1);
                }
            }
            last[current] = lastId;
            return lastId;
        }

        void initAllNodes() {
            for (BasicBlock bb : cfg.basicBlockMap.values()) number.put(bb, UNVISITED);
            doDFS(cfg.startNode, 0);
        }

        void processEdges(BasicBlock nodeW, int w) {
            if (nodeW.getNumPred() > 0) {
                for (BasicBlock nodeV : nodeW.inEdges) {
                    int v = number.get(nodeV);
                    if (v != UNVISITED) {
                        if (isAncestor(w, v)) {
                            backPreds.get(w).add(v);
                        } else {
                            nonBackPreds.get(w).add(v);
                        }
                    }
                }
            }
        }

        void identifyEdges(int size) {
            for (int w = 0; w < size; w++) {
                header[w] = 0;
                type[w] = BB_NONHEADER;

                BasicBlock nodeW = nodes[w].bb;
                if (nodeW == null) {
                    type[w] = BB_DEAD;
                } else {
                    processEdges(nodeW, w);
                }
            }
        }

        void stepD(int w, List<UnionFindNode> nodePool) {
            for (int v : backPreds.get(w)) {
                if (v != w) {
                    nodePool.add(nodes[v].findSet());
                } else {
                    type[w] = BB_SELF;
                }
            }
        }

        void stepEProcessNonBackPreds(int w, List<UnionFindNode> nodePool, List<UnionFindNode> workList,
                                      UnionFindNode x) {
            for (int iter : nonBackPreds.get(x.dfsNumber)) {
                UnionFindNode y = nodes[iter];
                UnionFindNode ydash = y.findSet();

                if (!isAncestor(w, ydash.dfsNumber)) {
                    type[w] = BB_IRREDUCIBLE;
                    nonBackPreds.get(w).add(ydash.dfsNumber);
                } else if (ydash.dfsNumber != w) {
                    if (!nodePool.contains(ydash)) {
                        workList.add(ydash);
                        nodePool.add(ydash);
                    }
                }
            }
        }

        void setLoopAttributes(int w, List<UnionFindNode> nodePool, SimpleLoop loop) {
            nodes[w].loop = loop;
            for (UnionFindNode node : nodePool) {
                header[node.dfsNumber] = w;
                node.union(nodes[w]);

                if (node.loop != null) {
                    node.loop.setParent(loop);
                } else {
                    loop.addNode(node.bb);
                }
            }
        }

        void findLoops() {
            if (cfg.startNode == null) return;

            int size = cfg.getNumNodes();
            header = new int[size];
            type = new int[size];
            last = new int[size];
            nodes = new UnionFindNode[size];

            for (int i = 0; i < size; i++) {
                nonBackPreds.add(new HashSet<>());
                backPreds.add(new ArrayList<>());
                nodes[i] = new UnionFindNode();
            }

            initAllNodes();
            identifyEdges(size);

            // the start node is the root of every loop
            header[0] = 0;

            for (int w = size - 1; w >= 0; w--) {
                // the pool of nodes for this loop header
                List<UnionFindNode> nodePool = new ArrayList<>();
                BasicBlock nodeW = nodes[w].bb;

                if (nodeW != null) {
                    stepD(w, nodePool);

                    // the work list starts as a copy of the pool
                    List<UnionFindNode> workList = new ArrayList<>();
                    for (UnionFindNode niter : nodePool) workList.add(niter);

                    if (nodePool.size() != 0) type[w] = BB_REDUCIBLE;

                    // walk the work list
                    while (!workList.isEmpty()) {
                        UnionFindNode x = workList.remove(0);

                        // a node with a very large number of non-back predecessors: give up
                        int nonBackSize = nonBackPreds.get(x.dfsNumber).size();
                        if (nonBackSize > MAX_NON_BACK_PREDS) return;
                        stepEProcessNonBackPreds(w, nodePool, workList, x);
                    }

                    // collapse/unionize the nodes of the loop into its header
                    if (nodePool.size() > 0 || type[w] == BB_SELF) {
                        SimpleLoop loop = lsg.createNewLoop(nodeW, type[w] != BB_IRREDUCIBLE);
                        setLoopAttributes(w, nodePool, loop);
                    }
                }
            }
        }
    }

    // ---------------------------------------------------------------- the graph that is searched
    static final class LoopTesterApp {
        final ControlFlowGraph cfg = new ControlFlowGraph();
        final LoopStructureGraph lsg = new LoopStructureGraph();

        int buildConnect(int start, int end) {
            new BasicBlockEdge(cfg, start, end);
            return end;
        }

        int buildStraight(int start, int n) {
            for (int i = 0; i < n; i++) buildConnect(start + i, start + i + 1);
            return start + n;
        }

        int buildDiamond(int start) {
            int bb0 = start;
            buildConnect(bb0, bb0 + 1);
            buildConnect(bb0, bb0 + 2);
            buildConnect(bb0 + 1, bb0 + 3);
            buildConnect(bb0 + 2, bb0 + 3);
            return bb0 + 3;
        }

        int buildBaseLoop(int from) {
            int header = buildStraight(from, 1);
            int diamond1 = buildDiamond(header);
            int d11 = buildStraight(diamond1, 1);
            int diamond2 = buildDiamond(d11);
            int footer = buildStraight(diamond2, 1);
            buildConnect(diamond2, d11);
            buildConnect(diamond1, header);
            buildConnect(footer, from);
            footer = buildStraight(footer, 1);
            return footer;
        }

        void findLoops(LoopStructureGraph loopStructure) {
            HavlakLoopFinder finder = new HavlakLoopFinder(cfg, loopStructure);
            finder.findLoops();
        }

        void constructSimpleCFG() {
            cfg.createNode(0);
            buildBaseLoop(0);
            cfg.createNode(1);
            buildConnect(0, 2);
        }

        void addDummyLoops(int numDummyLoops) {
            for (int i = 0; i < numDummyLoops; i++) findLoops(lsg);
        }

        void constructCFG(int parLoops, int pparLoops, int ppparLoops) {
            int n = 2;
            for (int parLoop = 0; parLoop < parLoops; parLoop++) {
                cfg.createNode(n + 1);
                buildConnect(2, n + 1);
                n += 1;

                for (int i = 0; i < pparLoops; i++) {
                    int top = n;
                    n = buildStraight(n, 1);
                    for (int j = 0; j < ppparLoops; j++) n = buildBaseLoop(n);
                    int bottom = buildStraight(n, 1);
                    buildConnect(n, top);
                    n = bottom;
                }
                buildConnect(n, 1);
            }
        }
    }

    static long oneRound() {
        LoopTesterApp app = new LoopTesterApp();

        app.constructSimpleCFG();
        app.addDummyLoops(DUMMY_LOOPS);
        app.constructCFG(PAR_LOOPS, PPAR_LOOPS, PPPAR_LOOPS);

        app.findLoops(app.lsg);
        for (int i = 0; i < FIND_ITERATIONS; i++) {
            app.findLoops(new LoopStructureGraph());
        }

        return (long) app.lsg.getNumLoops() * 1000000 + app.cfg.getNumNodes();
    }

    public static void main(String[] args) {
        int rounds = args.length > 0 ? Integer.parseInt(args[0]) : 1;
        long result = 0;
        for (int r = 1; r <= rounds; r++) {
            long started = System.nanoTime();
            result = oneRound();
            System.out.println("round " + r + ": " + (System.nanoTime() - started) / 1000);
        }
        System.out.println("result: " + result);
    }
}
