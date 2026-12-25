// list (Are We Fast Yet): three singly linked lists of 15, 10 and 6 elements, and the Takeuchi function written
// on lists (`tail`), RUNS times a round. The result is the length of the list the last call gave (10), times the
// number of runs.
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <time.h>

#define RUNS 20000

typedef struct Element {
    long long val;
    struct Element *next;
} Element;

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static Element *make_list(long long length) {
    if (length == 0) return NULL;
    Element *e = malloc(sizeof(Element));
    e->val = length;
    e->next = make_list(length - 1);
    return e;
}

static void free_list(Element *e) {
    while (e != NULL) {
        Element *next = e->next;
        free(e);
        e = next;
    }
}

static long long length(Element *node) {
    if (node == NULL) return 0;
    return 1 + length(node->next);
}

static bool is_shorter_than(Element *x, Element *y) {
    Element *x_tail = x;
    Element *y_tail = y;
    while (y_tail != NULL) {
        if (x_tail == NULL) return true;
        x_tail = x_tail->next;
        y_tail = y_tail->next;
    }
    return false;
}

static Element *tail(Element *x, Element *y, Element *z) {
    if (is_shorter_than(y, x)) {
        return tail(tail(x->next, y, z), tail(y->next, z, x), tail(z->next, x, y));
    }
    return z;
}

static long long one_run(void) {
    Element *x = make_list(15);
    Element *y = make_list(10);
    Element *z = make_list(6);
    long long result = length(tail(x, y, z));
    free_list(x);
    free_list(y);
    free_list(z);
    return result;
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
