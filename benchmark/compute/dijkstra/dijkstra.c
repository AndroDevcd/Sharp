// dijkstra: shortest paths from one node to all others on a grid of 300 x 300 nodes with 8 neighbours each and
// weights of 1-100, kept as adjacency arrays; the queue is a binary heap of (distance, node) pairs written out
// here, and entries that became stale are skipped when they come out. A round builds the graph and runs from 8
// sources. The result is the sum of all shortest distances mod 1000000007, plus the number of entries taken out.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define WIDTH 300
#define HEIGHT 300
#define SOURCES 8
#define MODULUS 1000000007
#define FAR 1000000000000LL

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static int seed;

static int next_random(void) {
    seed = ((seed * 1309) + 13849) & 65535;
    return seed;
}

// the edges of node n are first[n] .. first[n + 1] - 1 of target and weight
typedef struct {
    int nodes;
    int *first;
    int *target;
    long long *weight;
} graph;

static const int STEP_X[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
static const int STEP_Y[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };

static graph *make_graph(void) {
    graph *g = malloc(sizeof(graph));
    g->nodes = WIDTH * HEIGHT;
    g->first = malloc((g->nodes + 1) * sizeof(int));
    g->target = malloc(g->nodes * 8 * sizeof(int));
    g->weight = malloc(g->nodes * 8 * sizeof(long long));
    int edges = 0;
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            g->first[y * WIDTH + x] = edges;
            for (int d = 0; d < 8; d++) {
                int nx = x + STEP_X[d];
                int ny = y + STEP_Y[d];
                if (nx >= 0 && nx < WIDTH && ny >= 0 && ny < HEIGHT) {
                    g->target[edges] = ny * WIDTH + nx;
                    g->weight[edges] = next_random() % 100 + 1;
                    edges++;
                }
            }
        }
    }
    g->first[g->nodes] = edges;
    return g;
}

static void free_graph(graph *g) {
    free(g->first);
    free(g->target);
    free(g->weight);
    free(g);
}

// a binary heap: the smallest distance is at position 0
typedef struct {
    long long *distances;
    int *nodes;
    int count;
} heap;

static heap *make_heap(int capacity) {
    heap *h = malloc(sizeof(heap));
    h->distances = malloc(capacity * sizeof(long long));
    h->nodes = malloc(capacity * sizeof(int));
    h->count = 0;
    return h;
}

static void free_heap(heap *h) {
    free(h->distances);
    free(h->nodes);
    free(h);
}

static void heap_push(heap *h, long long distance, int node) {
    int at = h->count;
    h->count++;
    while (at > 0) {
        int parent = (at - 1) / 2;
        if (h->distances[parent] <= distance) break;
        h->distances[at] = h->distances[parent];
        h->nodes[at] = h->nodes[parent];
        at = parent;
    }
    h->distances[at] = distance;
    h->nodes[at] = node;
}

static void heap_remove_first(heap *h) {
    h->count--;
    long long distance = h->distances[h->count];
    int node = h->nodes[h->count];
    int at = 0;
    while (2 * at + 1 < h->count) {
        int child = 2 * at + 1;
        if (child + 1 < h->count && h->distances[child + 1] < h->distances[child]) child++;
        if (distance <= h->distances[child]) break;
        h->distances[at] = h->distances[child];
        h->nodes[at] = h->nodes[child];
        at = child;
    }
    h->distances[at] = distance;
    h->nodes[at] = node;
}

static long long taken;

// the shortest distance from source to every node, in found
static void shortest_paths(graph *g, int source, long long *found) {
    for (int i = 0; i < g->nodes; i++) found[i] = FAR;
    heap *queue = make_heap(g->first[g->nodes] + 1);
    found[source] = 0;
    heap_push(queue, 0, source);
    while (queue->count > 0) {
        long long distance = queue->distances[0];
        int node = queue->nodes[0];
        heap_remove_first(queue);
        taken++;
        if (distance > found[node]) continue;
        int end = g->first[node + 1];
        for (int e = g->first[node]; e < end; e++) {
            int next = g->target[e];
            long long reached = distance + g->weight[e];
            if (reached < found[next]) {
                found[next] = reached;
                heap_push(queue, reached, next);
            }
        }
    }
    free_heap(queue);
}

static long long one_round(void) {
    seed = 74755;
    taken = 0;
    graph *g = make_graph();
    long long *found = malloc(g->nodes * sizeof(long long));
    long long sum = 0;
    for (int s = 0; s < SOURCES; s++) {
        shortest_paths(g, (s * 11251 + 7) % g->nodes, found);
        for (int i = 0; i < g->nodes; i++) sum = (sum + found[i]) % MODULUS;
    }
    free(found);
    free_graph(g);
    return sum + taken;
}

int main(int argc, char **argv) {
    int rounds = argc > 1 ? atoi(argv[1]) : 1;
    long long result = 0;
    for (int r = 1; r <= rounds; r++) {
        long long started = now_micros();
        result = one_round();
        printf("round %d: %lld\n", r, now_micros() - started);
    }
    printf("result: %lld\n", result);
    return 0;
}
