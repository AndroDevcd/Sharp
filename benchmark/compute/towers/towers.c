// towers (Are We Fast Yet): the Towers of Hanoi with 13 disks. The disks are objects linked into three piles;
// a tower is built on the first pile and moved to the second, 8000 times a round.
// The result is the number of moves made, added up over the runs (8191 a run).
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define RUNS 8000
#define DISKS 13

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

typedef struct TowersDisk {
    int size;
    struct TowersDisk *next;
} TowersDisk;

typedef struct {
    TowersDisk *piles[3];
    int moves_done;
} Towers;

static TowersDisk *disk_new(int size) {
    TowersDisk *d = malloc(sizeof(TowersDisk));
    d->size = size;
    d->next = NULL;
    return d;
}

static Towers *towers_new(void) {
    Towers *t = malloc(sizeof(Towers));
    for (int i = 0; i < 3; i++) t->piles[i] = NULL;
    t->moves_done = 0;
    return t;
}

static void fail(const char *message) {
    fprintf(stderr, "%s\n", message);
    exit(1);
}

static void push_disk(Towers *t, TowersDisk *disk, int pile) {
    TowersDisk *top = t->piles[pile];
    if (top != NULL && disk->size >= top->size) fail("Cannot put a big disk on a smaller one");
    disk->next = top;
    t->piles[pile] = disk;
}

static TowersDisk *pop_disk_from(Towers *t, int pile) {
    TowersDisk *top = t->piles[pile];
    if (top == NULL) fail("Attempting to remove a disk from an empty pile");
    t->piles[pile] = top->next;
    top->next = NULL;
    return top;
}

static void move_top_disk(Towers *t, int from_pile, int to_pile) {
    push_disk(t, pop_disk_from(t, from_pile), to_pile);
    t->moves_done++;
}

static void build_tower_at(Towers *t, int pile, int disks) {
    for (int i = disks; i >= 0; i--) push_disk(t, disk_new(i), pile);
}

static void move_disks(Towers *t, int disks, int from_pile, int to_pile) {
    if (disks == 1) {
        move_top_disk(t, from_pile, to_pile);
    } else {
        int other_pile = (3 - from_pile) - to_pile;
        move_disks(t, disks - 1, from_pile, other_pile);
        move_top_disk(t, from_pile, to_pile);
        move_disks(t, disks - 1, other_pile, to_pile);
    }
}

static void towers_free(Towers *t) {
    for (int i = 0; i < 3; i++) {
        TowersDisk *d = t->piles[i];
        while (d != NULL) {
            TowersDisk *next = d->next;
            free(d);
            d = next;
        }
    }
    free(t);
}

static long long one_round(void) {
    long long total = 0;
    for (int n = 0; n < RUNS; n++) {
        Towers *t = towers_new();
        build_tower_at(t, 0, DISKS);
        t->moves_done = 0;
        move_disks(t, DISKS, 0, 1);
        total += t->moves_done;
        towers_free(t);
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
