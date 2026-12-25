// queens (Are We Fast Yet): the eight queens problem solved by trying row after row for each column and going
// back when a column has no free row, 200000 times a round. Each run starts from new, empty arrays.
// The result is, added up over the runs that found a solution, the rows the queens stand on (row r counts
// (r + 1) * column).
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <time.h>

#define RUNS 200000

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

typedef struct {
    bool *free_rows;
    bool *free_maxs;
    bool *free_mins;
    int *queen_rows;
} Board;

static Board *board_new(void) {
    Board *b = malloc(sizeof(Board));
    b->free_rows = malloc(8 * sizeof(bool));
    b->free_maxs = malloc(16 * sizeof(bool));
    b->free_mins = malloc(16 * sizeof(bool));
    b->queen_rows = malloc(8 * sizeof(int));
    for (int i = 0; i < 8; i++) b->free_rows[i] = true;
    for (int i = 0; i < 16; i++) b->free_maxs[i] = true;
    for (int i = 0; i < 16; i++) b->free_mins[i] = true;
    for (int i = 0; i < 8; i++) b->queen_rows[i] = -1;
    return b;
}

static void board_free(Board *b) {
    free(b->free_rows);
    free(b->free_maxs);
    free(b->free_mins);
    free(b->queen_rows);
    free(b);
}

static bool get_row_column(Board *b, int r, int c) {
    return b->free_rows[r] && b->free_maxs[c + r] && b->free_mins[c - r + 7];
}

static void set_row_column(Board *b, int r, int c, bool v) {
    b->free_rows[r] = v;
    b->free_maxs[c + r] = v;
    b->free_mins[c - r + 7] = v;
}

static bool place_queen(Board *b, int c) {
    for (int r = 0; r < 8; r++) {
        if (get_row_column(b, r, c)) {
            b->queen_rows[r] = c;
            set_row_column(b, r, c, false);
            if (c == 7) return true;
            if (place_queen(b, c + 1)) return true;
            set_row_column(b, r, c, true);
        }
    }
    return false;
}

static long long checksum(Board *b) {
    long long sum = 0;
    for (int r = 0; r < 8; r++) sum += (long long) (r + 1) * b->queen_rows[r];
    return sum;
}

static long long one_round(void) {
    long long total = 0;
    for (int n = 0; n < RUNS; n++) {
        Board *b = board_new();
        if (place_queen(b, 0)) total += checksum(b);
        board_free(b);
    }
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
