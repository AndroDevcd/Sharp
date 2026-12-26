// sort: 400,000 whole numbers sorted twice, by a top-down merge sort (one auxiliary array) and by a heap sort,
// both written out here. The result is a checksum over the sorted array (-1 if the two sorts disagree).
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define COUNT 400000
#define MODULUS 1000000007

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

// sorts a[low .. high - 1]
static void merge_sort(long long *a, long long *aux, int low, int high) {
    if (high - low < 2) return;
    int middle = low + (high - low) / 2;
    merge_sort(a, aux, low, middle);
    merge_sort(a, aux, middle, high);
    int i = low;
    int j = middle;
    int k = low;
    while (i < middle && j < high) {
        if (a[j] < a[i]) aux[k++] = a[j++];
        else aux[k++] = a[i++];
    }
    while (i < middle) aux[k++] = a[i++];
    while (j < high) aux[k++] = a[j++];
    for (k = low; k < high; k++) a[k] = aux[k];
}

static void sift_down(long long *a, int start, int end) {
    int root = start;
    while (2 * root + 1 < end) {
        int child = 2 * root + 1;
        if (child + 1 < end && a[child] < a[child + 1]) child++;
        if (a[root] >= a[child]) return;
        long long held = a[root];
        a[root] = a[child];
        a[child] = held;
        root = child;
    }
}

static void heap_sort(long long *a, int count) {
    for (int start = count / 2 - 1; start >= 0; start--) sift_down(a, start, count);
    for (int end = count - 1; end > 0; end--) {
        long long held = a[0];
        a[0] = a[end];
        a[end] = held;
        sift_down(a, 0, end);
    }
}

static long long one_round(void) {
    seed = 74755;
    long long *numbers = malloc(COUNT * sizeof(long long));
    for (int i = 0; i < COUNT; i++) {
        long long high = next_random();
        long long low = next_random();
        numbers[i] = (high * 65536 + low + (long long) i * 7919) % MODULUS;
    }
    long long *merged = malloc(COUNT * sizeof(long long));
    long long *heaped = malloc(COUNT * sizeof(long long));
    long long *aux = malloc(COUNT * sizeof(long long));
    for (int i = 0; i < COUNT; i++) {
        merged[i] = numbers[i];
        heaped[i] = numbers[i];
    }
    merge_sort(merged, aux, 0, COUNT);
    heap_sort(heaped, COUNT);
    long long sum = 0;
    for (int i = 0; i < COUNT; i++) {
        if (merged[i] != heaped[i]) { sum = -1; break; }
        sum = (sum + merged[i] * (i % 1000 + 1)) % MODULUS;
    }
    free(numbers);
    free(merged);
    free(heaped);
    free(aux);
    return sum;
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
