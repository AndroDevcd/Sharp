// wordfreq: a text of 300,000 words (5,000 different made-up words, some far more frequent than others) is split
// at its spaces and the words are counted in a map from text to number, 20 times a round with a new map each time;
// then every word of the vocabulary is looked up. C has no map: an open-addressing table with FNV-1a hashing.
// The result adds up, per count, the sum of count * (index mod 97 + 1) over the vocabulary and the number of
// different words * 1000003.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define VOCABULARY 5000
#define WORDS 300000
#define COUNTS 20
#define SLOTS 16384             // a power of two, more than twice the vocabulary

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static long long seed = 74755;

static long long next_random(void) {
    seed = ((seed * 1309) + 13849) & 65535;
    return seed;
}

typedef struct {
    const char *key;            // NULL: the slot is free
    long long length;
    long long count;
} slot;

typedef struct {
    slot *slots;
    long long size;
} word_map;

static unsigned int hash_of(const char *key, long long length) {
    unsigned int h = 2166136261u;
    for (long long i = 0; i < length; i++) {
        h ^= (unsigned char) key[i];
        h *= 16777619u;
    }
    return h;
}

// the slot of this key, or the free slot where it belongs
static slot *find_slot(word_map *map, const char *key, long long length) {
    unsigned int at = hash_of(key, length) & (SLOTS - 1);
    for (;;) {
        slot *s = &map->slots[at];
        if (s->key == NULL) return s;
        if (s->length == length && memcmp(s->key, key, (size_t) length) == 0) return s;
        at = (at + 1) & (SLOTS - 1);
    }
}

static void add_one(word_map *map, const char *key, long long length) {
    slot *s = find_slot(map, key, length);
    if (s->key == NULL) {
        s->key = key;
        s->length = length;
        s->count = 0;
        map->size++;
    }
    s->count++;
}

static long long count_of(word_map *map, const char *key, long long length) {
    slot *s = find_slot(map, key, length);
    return s->key == NULL ? 0 : s->count;
}

static long long count_words(const char *text, long long length, char **vocabulary) {
    word_map map;
    map.slots = calloc(SLOTS, sizeof(slot));
    map.size = 0;
    long long start = 0;
    for (long long i = 0; i <= length; i++) {
        if (i == length || text[i] == ' ') {
            add_one(&map, text + start, i - start);
            start = i + 1;
        }
    }
    long long total = 0;
    for (long long i = 0; i < VOCABULARY; i++) {
        total += count_of(&map, vocabulary[i], (long long) strlen(vocabulary[i])) * (i % 97 + 1);
    }
    total += map.size * 1000003;
    free(map.slots);
    return total;
}

static long long one_round(const char *text, long long length, char **vocabulary) {
    long long total = 0;
    for (int n = 0; n < COUNTS; n++) total += count_words(text, length, vocabulary);
    return total;
}

static char **make_vocabulary(void) {
    char **vocabulary = malloc(VOCABULARY * sizeof(char *));
    for (int i = 0; i < VOCABULARY; i++) {
        long long letters = 3 + (next_random() >> 8) % 8;
        char *word = malloc((size_t) letters + 1);
        for (long long k = 0; k < letters; k++) word[k] = (char) ('a' + next_random() % 26);
        word[letters] = 0;
        vocabulary[i] = word;
    }
    return vocabulary;
}

static char *make_text(char **vocabulary) {
    char *text = malloc((size_t) WORDS * 11 + 1);
    long long length = 0;
    for (int i = 0; i < WORDS; i++) {
        long long r = next_random();
        const char *word = vocabulary[(r * r) / 65536 % VOCABULARY];
        if (i > 0) text[length++] = ' ';
        size_t letters = strlen(word);
        memcpy(text + length, word, letters);
        length += (long long) letters;
    }
    text[length] = 0;
    return text;
}

int main(int argc, char **argv) {
    int rounds = argc > 1 ? atoi(argv[1]) : 1;
    char **vocabulary = make_vocabulary();
    char *text = make_text(vocabulary);
    long long length = (long long) strlen(text);
    long long result = 0;
    for (int r = 1; r <= rounds; r++) {
        long long started = now_micros();
        result = one_round(text, length, vocabulary);
        printf("round %d: %lld\n", r, now_micros() - started);
    }
    printf("result: %lld\n", result);
    return 0;
}
