// sieve (Are We Fast Yet): the primes below 5000 with the sieve of Eratosthenes, 3000 times a round.
// The result is the number of primes the last sieve found, times the number of sieves.
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <time.h>

#define SIZE 5000
#define SIEVES 3000

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static long long sieve(bool *flags, long long size) {
    long long count = 0;
    for (long long i = 0; i < size; i++) flags[i] = true;
    for (long long i = 2; i <= size; i++) {
        if (flags[i - 1]) {
            count++;
            for (long long k = i + i; k <= size; k += i) flags[k - 1] = false;
        }
    }
    return count;
}

static long long one_round(void) {
    long long total = 0;
    for (int n = 0; n < SIEVES; n++) {
        bool *flags = malloc(SIZE);
        total += sieve(flags, SIZE);
        free(flags);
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
