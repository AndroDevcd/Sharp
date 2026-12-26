// matmul: the product of two 600 x 600 matrices of doubles, each an array of rows. The second matrix is
// transposed first, so that the inner loop walks two rows. Every element is a whole number of 1024ths, so
// every sum is exact. The result is the middle element plus the diagonal of the product, in 1048576ths.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>

#define N 600

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static double **new_matrix(long long n) {
    double **m = malloc(n * sizeof(double *));
    for (long long i = 0; i < n; i++) m[i] = calloc(n, sizeof(double));
    return m;
}

static void free_matrix(double **m, long long n) {
    for (long long i = 0; i < n; i++) free(m[i]);
    free(m);
}

static double **filled(long long n, long long by_row, long long by_column) {
    double **m = new_matrix(n);
    for (long long i = 0; i < n; i++) {
        double *row = m[i];
        for (long long j = 0; j < n; j++) row[j] = (double) ((i * by_row + j * by_column) % 1000 - 300) / 1024.0;
    }
    return m;
}

static double **transposed(double **m, long long n) {
    double **t = new_matrix(n);
    for (long long i = 0; i < n; i++) {
        double *row = m[i];
        for (long long j = 0; j < n; j++) t[j][i] = row[j];
    }
    return t;
}

static double **multiplied(double **a, double **b, long long n) {
    double **bt = transposed(b, n);
    double **c = new_matrix(n);
    for (long long i = 0; i < n; i++) {
        double *ai = a[i];
        double *ci = c[i];
        for (long long j = 0; j < n; j++) {
            double *bj = bt[j];
            double sum = 0.0;
            for (long long k = 0; k < n; k++) sum += ai[k] * bj[k];
            ci[j] = sum;
        }
    }
    free_matrix(bt, n);
    return c;
}

static long long one_round(void) {
    double **a = filled(N, 31, 17);
    double **b = filled(N, 13, 29);
    double **c = multiplied(a, b, N);
    double total = c[N / 2][N / 2];
    for (long long i = 0; i < N; i++) total += c[i][i];
    long long result = (long long) floor(total * 1048576.0);
    free_matrix(a, N);
    free_matrix(b, N);
    free_matrix(c, N);
    return result;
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
