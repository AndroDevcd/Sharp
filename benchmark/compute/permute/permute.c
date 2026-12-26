// permute (Are We Fast Yet): every permutation of an array of 6 elements by recursive swapping, counting the calls
// (8660 a run), 10000 runs a round. The result is the count of the last run, times the number of runs.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define SIZE 6
#define RUNS 10000

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

typedef struct {
    long long count;
    long long *v;
} Permute;

static void swap(Permute *p, long long i, long long j) {
    long long tmp = p->v[i];
    p->v[i] = p->v[j];
    p->v[j] = tmp;
}

static void permute(Permute *p, long long n) {
    p->count++;
    if (n != 0) {
        long long n1 = n - 1;
        permute(p, n1);
        for (long long i = n1; i >= 0; i--) {
            swap(p, n1, i);
            permute(p, n1);
            swap(p, n1, i);
        }
    }
}

static long long run(void) {
    Permute p;
    p.count = 0;
    p.v = calloc(SIZE, sizeof(long long));
    permute(&p, SIZE);
    free(p.v);
    return p.count;
}

static long long one_round(void) {
    long long count = 0;
    for (int n = 0; n < RUNS; n++) count = run();
    return count * RUNS;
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
