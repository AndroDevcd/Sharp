// storage (Are We Fast Yet): a tree of arrays built recursively, 7 levels deep: a leaf is an array of 2 to 11
// empty places (the generator decides), every other node an array of 4 subtrees. RUNS trees a round, each counting
// the arrays it made (5461). The result is the count of the last tree, times the number of runs.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define RUNS 1000
#define DEPTH 7

typedef struct Node {
    long long count;            // how many places the array has
    struct Node **children;     // the array: its places hold subtrees, or nothing
} Node;

static long long seed;
static long long count;

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static long long random_next(void) {
    seed = ((seed * 1309) + 13849) & 65535;
    return seed;
}

static Node *new_array(long long size) {
    Node *node = malloc(sizeof(Node));
    node->count = size;
    node->children = calloc(size, sizeof(Node *));
    return node;
}

static Node *build_tree_depth(long long depth) {
    count++;
    if (depth == 1) {
        return new_array(random_next() % 10 + 2);
    }
    Node *arr = new_array(4);
    for (long long i = 0; i < 4; i++) arr->children[i] = build_tree_depth(depth - 1);
    return arr;
}

static void free_tree(Node *node) {
    if (node == NULL) return;
    for (long long i = 0; i < node->count; i++) free_tree(node->children[i]);
    free(node->children);
    free(node);
}

static long long one_run(void) {
    seed = 74755;
    count = 0;
    Node *tree = build_tree_depth(DEPTH);
    free_tree(tree);
    return count;
}

static long long one_round(void) {
    long long total = 0;
    for (int n = 0; n < RUNS; n++) total += one_run();
    return total;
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
