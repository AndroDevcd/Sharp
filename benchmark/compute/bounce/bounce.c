// bounce (Are We Fast Yet): 100 balls with a place and a speed from the pseudo-random generator, moved 50 steps in
// a box, counting how often a ball hits a wall (1331 a run), 20000 runs a round. The result is the count of the
// last run, times the number of runs.
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <time.h>

#define BALLS 100
#define STEPS 50
#define RUNS 20000

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

typedef struct {
    long long seed;
} Random;

static long long random_next(Random *r) {
    r->seed = ((r->seed * 1309) + 13849) & 65535;
    return r->seed;
}

typedef struct {
    long long x, y, x_vel, y_vel;
} Ball;

static Ball *ball_new(Random *random) {
    Ball *b = malloc(sizeof(Ball));
    b->x = random_next(random) % 500;
    b->y = random_next(random) % 500;
    b->x_vel = (random_next(random) % 300) - 150;
    b->y_vel = (random_next(random) % 300) - 150;
    return b;
}

static bool ball_bounce(Ball *b) {
    long long x_limit = 500;
    long long y_limit = 500;
    bool bounced = false;

    b->x += b->x_vel;
    b->y += b->y_vel;
    if (b->x > x_limit) {
        b->x = x_limit;
        b->x_vel = 0 - llabs(b->x_vel);
        bounced = true;
    }
    if (b->x < 0) {
        b->x = 0;
        b->x_vel = llabs(b->x_vel);
        bounced = true;
    }
    if (b->y > y_limit) {
        b->y = y_limit;
        b->y_vel = 0 - llabs(b->y_vel);
        bounced = true;
    }
    if (b->y < 0) {
        b->y = 0;
        b->y_vel = llabs(b->y_vel);
        bounced = true;
    }
    return bounced;
}

static long long run(void) {
    Random random;
    random.seed = 74755;
    Ball **balls = malloc(BALLS * sizeof(Ball *));
    for (int i = 0; i < BALLS; i++) balls[i] = ball_new(&random);

    long long bounces = 0;
    for (int step = 0; step < STEPS; step++) {
        for (int i = 0; i < BALLS; i++) {
            if (ball_bounce(balls[i])) bounces++;
        }
    }
    for (int i = 0; i < BALLS; i++) free(balls[i]);
    free(balls);
    return bounces;
}

static long long one_round(void) {
    long long bounces = 0;
    for (int n = 0; n < RUNS; n++) bounces = run();
    return bounces * RUNS;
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
