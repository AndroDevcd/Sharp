// levenshtein: the edit distance between pairs of texts, with the classic table kept as two rows.
// 200 texts of 100-400 lowercase letters; a round takes the distance of 1200 pairs. The result is the sum of the distances.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TEXTS 200
#define PAIRS_EACH 6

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

static char *make_text(void) {
    int length = 100 + next_random() % 301;
    char *text = malloc(length + 1);
    for (int i = 0; i < length; i++) text[i] = (char) ('a' + next_random() % 26);
    text[length] = 0;
    return text;
}

static int distance(const char *a, const char *b) {
    int n = (int) strlen(a);
    int m = (int) strlen(b);
    int *previous = malloc((m + 1) * sizeof(int));
    int *current = malloc((m + 1) * sizeof(int));
    for (int j = 0; j <= m; j++) previous[j] = j;
    for (int i = 1; i <= n; i++) {
        char ca = a[i - 1];
        current[0] = i;
        for (int j = 1; j <= m; j++) {
            int cost = ca == b[j - 1] ? 0 : 1;
            int best = previous[j - 1] + cost;
            int up = previous[j] + 1;
            int left = current[j - 1] + 1;
            if (up < best) best = up;
            if (left < best) best = left;
            current[j] = best;
        }
        int *swap = previous;
        previous = current;
        current = swap;
    }
    int result = previous[m];
    free(previous);
    free(current);
    return result;
}

static long long one_round(void) {
    seed = 74755;
    char **texts = malloc(TEXTS * sizeof(char *));
    for (int i = 0; i < TEXTS; i++) texts[i] = make_text();
    long long total = 0;
    for (int i = 0; i < TEXTS; i++) {
        for (int k = 1; k <= PAIRS_EACH; k++) {
            total += distance(texts[i], texts[(i + k * 31) % TEXTS]);
        }
    }
    for (int i = 0; i < TEXTS; i++) free(texts[i]);
    free(texts);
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
