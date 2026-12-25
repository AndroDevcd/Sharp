// dijkstra: shortest paths from one node to all others on a grid of 300 x 300 nodes with 8 neighbours each and
// weights of 1-100, kept as adjacency arrays; the queue is a binary heap of (distance, node) pairs written out
// here, and entries that became stale are skipped when they come out. A round builds the graph and runs from 8
// sources. The result is the sum of all shortest distances mod 1000000007, plus the number of entries taken out.
public class dijkstra {
    static final int WIDTH = 300;
    static final int HEIGHT = 300;
    static final int SOURCES = 8;
    static final long MODULUS = 1000000007;
    static final long FAR = 1000000000000L;

    static int seed;

    static int nextRandom() {
        seed = ((seed * 1309) + 13849) & 65535;
        return seed;
    }

    static final int[] STEP_X = { 1, 1, 0, -1, -1, -1, 0, 1 };
    static final int[] STEP_Y = { 0, 1, 1, 1, 0, -1, -1, -1 };

    // the edges of node n are first[n] .. first[n + 1] - 1 of target and weight
    static class Graph {
        int nodes;
        int[] first;
        int[] target;
        long[] weight;

        Graph() {
            nodes = WIDTH * HEIGHT;
            first = new int[nodes + 1];
            target = new int[nodes * 8];
            weight = new long[nodes * 8];
            int edges = 0;
            for (int y = 0; y < HEIGHT; y++) {
                for (int x = 0; x < WIDTH; x++) {
                    first[y * WIDTH + x] = edges;
                    for (int d = 0; d < 8; d++) {
                        int nx = x + STEP_X[d];
                        int ny = y + STEP_Y[d];
                        if (nx >= 0 && nx < WIDTH && ny >= 0 && ny < HEIGHT) {
                            target[edges] = ny * WIDTH + nx;
                            weight[edges] = nextRandom() % 100 + 1;
                            edges++;
                        }
                    }
                }
            }
            first[nodes] = edges;
        }
    }

    // a binary heap: the smallest distance is at position 0
    static class Heap {
        long[] distances;
        int[] nodes;
        int count;

        Heap(int capacity) {
            distances = new long[capacity];
            nodes = new int[capacity];
            count = 0;
        }

        void push(long distance, int node) {
            int at = count;
            count++;
            while (at > 0) {
                int parent = (at - 1) / 2;
                if (distances[parent] <= distance) break;
                distances[at] = distances[parent];
                nodes[at] = nodes[parent];
                at = parent;
            }
            distances[at] = distance;
            nodes[at] = node;
        }

        void removeFirst() {
            count--;
            long distance = distances[count];
            int node = nodes[count];
            int at = 0;
            while (2 * at + 1 < count) {
                int child = 2 * at + 1;
                if (child + 1 < count && distances[child + 1] < distances[child]) child++;
                if (distance <= distances[child]) break;
                distances[at] = distances[child];
                nodes[at] = nodes[child];
                at = child;
            }
            distances[at] = distance;
            nodes[at] = node;
        }
    }

    static long taken;

    // the shortest distance from source to every node, in found
    static void shortestPaths(Graph g, int source, long[] found) {
        for (int i = 0; i < g.nodes; i++) found[i] = FAR;
        Heap queue = new Heap(g.first[g.nodes] + 1);
        found[source] = 0;
        queue.push(0, source);
        while (queue.count > 0) {
            long distance = queue.distances[0];
            int node = queue.nodes[0];
            queue.removeFirst();
            taken++;
            if (distance > found[node]) continue;
            int end = g.first[node + 1];
            for (int e = g.first[node]; e < end; e++) {
                int next = g.target[e];
                long reached = distance + g.weight[e];
                if (reached < found[next]) {
                    found[next] = reached;
                    queue.push(reached, next);
                }
            }
        }
    }

    static long oneRound() {
        seed = 74755;
        taken = 0;
        Graph g = new Graph();
        long[] found = new long[g.nodes];
        long sum = 0;
        for (int s = 0; s < SOURCES; s++) {
            shortestPaths(g, (s * 11251 + 7) % g.nodes, found);
            for (int i = 0; i < g.nodes; i++) sum = (sum + found[i]) % MODULUS;
        }
        return sum + taken;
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
