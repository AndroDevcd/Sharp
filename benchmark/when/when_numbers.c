/* Choices between many ways (written by make_sources.py - change that, not this). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

struct shape { int64_t tag; };

__attribute__((noinline)) static int64_t dense_40(const int64_t *items, int64_t rounds) {
    int64_t total = 0;
    for(int64_t round = 0; round < rounds; round++) {
        for(int64_t x = 0; x < 1048576; x++) {
            switch(items[x]) {
                case 0: { total = (total + x + 3) & 16777215; break; }
                case 1: { total = (total ^ (x + 5)) & 16777215; break; }
                case 2: { total = (total + (x >> 1) + 7) & 16777215; break; }
                case 3: { total = (total * 3 + 9) & 16777215; break; }
                case 4: { total = (total + x + 11) & 16777215; break; }
                case 5: { total = (total ^ (x + 13)) & 16777215; break; }
                case 6: { total = (total + (x >> 1) + 15) & 16777215; break; }
                case 7: { total = (total * 3 + 17) & 16777215; break; }
                case 8: { total = (total + x + 19) & 16777215; break; }
                case 9: { total = (total ^ (x + 21)) & 16777215; break; }
                case 10: { total = (total + (x >> 1) + 23) & 16777215; break; }
                case 11: { total = (total * 3 + 25) & 16777215; break; }
                case 12: { total = (total + x + 27) & 16777215; break; }
                case 13: { total = (total ^ (x + 29)) & 16777215; break; }
                case 14: { total = (total + (x >> 1) + 31) & 16777215; break; }
                case 15: { total = (total * 3 + 33) & 16777215; break; }
                case 16: { total = (total + x + 35) & 16777215; break; }
                case 17: { total = (total ^ (x + 37)) & 16777215; break; }
                case 18: { total = (total + (x >> 1) + 39) & 16777215; break; }
                case 19: { total = (total * 3 + 41) & 16777215; break; }
                case 20: { total = (total + x + 43) & 16777215; break; }
                case 21: { total = (total ^ (x + 45)) & 16777215; break; }
                case 22: { total = (total + (x >> 1) + 47) & 16777215; break; }
                case 23: { total = (total * 3 + 49) & 16777215; break; }
                case 24: { total = (total + x + 51) & 16777215; break; }
                case 25: { total = (total ^ (x + 53)) & 16777215; break; }
                case 26: { total = (total + (x >> 1) + 55) & 16777215; break; }
                case 27: { total = (total * 3 + 57) & 16777215; break; }
                case 28: { total = (total + x + 59) & 16777215; break; }
                case 29: { total = (total ^ (x + 61)) & 16777215; break; }
                case 30: { total = (total + (x >> 1) + 63) & 16777215; break; }
                case 31: { total = (total * 3 + 65) & 16777215; break; }
                case 32: { total = (total + x + 67) & 16777215; break; }
                case 33: { total = (total ^ (x + 69)) & 16777215; break; }
                case 34: { total = (total + (x >> 1) + 71) & 16777215; break; }
                case 35: { total = (total * 3 + 73) & 16777215; break; }
                case 36: { total = (total + x + 75) & 16777215; break; }
                case 37: { total = (total ^ (x + 77)) & 16777215; break; }
                case 38: { total = (total + (x >> 1) + 79) & 16777215; break; }
                case 39: { total = (total * 3 + 81) & 16777215; break; }
                default: { total = (total + 1) & 16777215; }
            }
        }
    }
    return total;
}

__attribute__((noinline)) static int64_t dense_8(const int64_t *items, int64_t rounds) {
    int64_t total = 0;
    for(int64_t round = 0; round < rounds; round++) {
        for(int64_t x = 0; x < 1048576; x++) {
            switch(items[x]) {
                case 0: { total = (total + x + 3) & 16777215; break; }
                case 1: { total = (total ^ (x + 5)) & 16777215; break; }
                case 2: { total = (total + (x >> 1) + 7) & 16777215; break; }
                case 3: { total = (total * 3 + 9) & 16777215; break; }
                case 4: { total = (total + x + 11) & 16777215; break; }
                case 5: { total = (total ^ (x + 13)) & 16777215; break; }
                case 6: { total = (total + (x >> 1) + 15) & 16777215; break; }
                case 7: { total = (total * 3 + 17) & 16777215; break; }
                default: { total = (total + 1) & 16777215; }
            }
        }
    }
    return total;
}

__attribute__((noinline)) static int64_t sparse_32(const int64_t *items, int64_t rounds) {
    int64_t total = 0;
    for(int64_t round = 0; round < rounds; round++) {
        for(int64_t x = 0; x < 1048576; x++) {
            switch(items[x]) {
                case 3: { total = (total + x + 3) & 16777215; break; }
                case 17: { total = (total ^ (x + 5)) & 16777215; break; }
                case 64: { total = (total + (x >> 1) + 7) & 16777215; break; }
                case 101: { total = (total * 3 + 9) & 16777215; break; }
                case 200: { total = (total + x + 11) & 16777215; break; }
                case 404: { total = (total ^ (x + 13)) & 16777215; break; }
                case 500: { total = (total + (x >> 1) + 15) & 16777215; break; }
                case 777: { total = (total * 3 + 17) & 16777215; break; }
                case 1000: { total = (total + x + 19) & 16777215; break; }
                case 1024: { total = (total ^ (x + 21)) & 16777215; break; }
                case 2048: { total = (total + (x >> 1) + 23) & 16777215; break; }
                case 3000: { total = (total * 3 + 25) & 16777215; break; }
                case 4096: { total = (total + x + 27) & 16777215; break; }
                case 5000: { total = (total ^ (x + 29)) & 16777215; break; }
                case 6500: { total = (total + (x >> 1) + 31) & 16777215; break; }
                case 8080: { total = (total * 3 + 33) & 16777215; break; }
                case 9999: { total = (total + x + 35) & 16777215; break; }
                case 12000: { total = (total ^ (x + 37)) & 16777215; break; }
                case 15000: { total = (total + (x >> 1) + 39) & 16777215; break; }
                case 20000: { total = (total * 3 + 41) & 16777215; break; }
                case 25000: { total = (total + x + 43) & 16777215; break; }
                case 32768: { total = (total ^ (x + 45)) & 16777215; break; }
                case 40000: { total = (total + (x >> 1) + 47) & 16777215; break; }
                case 50000: { total = (total * 3 + 49) & 16777215; break; }
                case 65535: { total = (total + x + 51) & 16777215; break; }
                case 70000: { total = (total ^ (x + 53)) & 16777215; break; }
                case 80000: { total = (total + (x >> 1) + 55) & 16777215; break; }
                case 90000: { total = (total * 3 + 57) & 16777215; break; }
                case 100000: { total = (total + x + 59) & 16777215; break; }
                case 250000: { total = (total ^ (x + 61)) & 16777215; break; }
                case 500000: { total = (total + (x >> 1) + 63) & 16777215; break; }
                case 1000000: { total = (total * 3 + 65) & 16777215; break; }
                default: { total = (total + 1) & 16777215; }
            }
        }
    }
    return total;
}

__attribute__((noinline)) static int64_t groups_24(const int64_t *items, int64_t rounds) {
    int64_t total = 0;
    for(int64_t round = 0; round < rounds; round++) {
        for(int64_t x = 0; x < 1048576; x++) {
            switch(items[x]) {
                case 0: case 1: case 2: { total = (total + x + 3) & 16777215; break; }
                case 3: case 4: case 5: { total = (total ^ (x + 5)) & 16777215; break; }
                case 6: case 7: case 8: { total = (total + (x >> 1) + 7) & 16777215; break; }
                case 9: case 10: case 11: { total = (total * 3 + 9) & 16777215; break; }
                case 12: case 13: case 14: { total = (total + x + 11) & 16777215; break; }
                case 15: case 16: case 17: { total = (total ^ (x + 13)) & 16777215; break; }
                case 18: case 19: case 20: { total = (total + (x >> 1) + 15) & 16777215; break; }
                case 21: case 22: case 23: { total = (total * 3 + 17) & 16777215; break; }
                default: { total = (total + 1) & 16777215; }
            }
        }
    }
    return total;
}

__attribute__((noinline)) static int64_t values_24(const int64_t *items, int64_t rounds) {
    int64_t total = 0;
    for(int64_t round = 0; round < rounds; round++) {
        for(int64_t x = 0; x < 1048576; x++) {
            int64_t n = 0;
            switch(items[x]) {
                case 0: { n = 17; break; }
                case 1: { n = 4; break; }
                case 2: { n = 99; break; }
                case 3: { n = 250; break; }
                case 4: { n = 31; break; }
                case 5: { n = 8; break; }
                case 6: { n = 1000; break; }
                case 7: { n = 77; break; }
                case 8: { n = 5; break; }
                case 9: { n = 640; break; }
                case 10: { n = 12; break; }
                case 11: { n = 3; break; }
                case 12: { n = 81; break; }
                case 13: { n = 444; break; }
                case 14: { n = 29; break; }
                case 15: { n = 60; break; }
                case 16: { n = 7; break; }
                case 17: { n = 512; break; }
                case 18: { n = 93; break; }
                case 19: { n = 2; break; }
                case 20: { n = 38; break; }
                case 21: { n = 150; break; }
                case 22: { n = 11; break; }
                case 23: { n = 86; break; }
                default: { n = 1; }
            }
            total = (total + n + x) & 16777215;
        }
    }
    return total;
}

__attribute__((noinline)) static int64_t if_24(const int64_t *items, int64_t rounds) {
    int64_t total = 0;
    for(int64_t round = 0; round < rounds; round++) {
        for(int64_t x = 0; x < 1048576; x++) {
            int64_t n = items[x];
            if(n == 0) { total = (total + x + 3) & 16777215; }
            else if(n == 1) { total = (total ^ (x + 5)) & 16777215; }
            else if(n == 2) { total = (total + (x >> 1) + 7) & 16777215; }
            else if(n == 3) { total = (total * 3 + 9) & 16777215; }
            else if(n == 4) { total = (total + x + 11) & 16777215; }
            else if(n == 5) { total = (total ^ (x + 13)) & 16777215; }
            else if(n == 6) { total = (total + (x >> 1) + 15) & 16777215; }
            else if(n == 7) { total = (total * 3 + 17) & 16777215; }
            else if(n == 8) { total = (total + x + 19) & 16777215; }
            else if(n == 9) { total = (total ^ (x + 21)) & 16777215; }
            else if(n == 10) { total = (total + (x >> 1) + 23) & 16777215; }
            else if(n == 11) { total = (total * 3 + 25) & 16777215; }
            else if(n == 12) { total = (total + x + 27) & 16777215; }
            else if(n == 13) { total = (total ^ (x + 29)) & 16777215; }
            else if(n == 14) { total = (total + (x >> 1) + 31) & 16777215; }
            else if(n == 15) { total = (total * 3 + 33) & 16777215; }
            else if(n == 16) { total = (total + x + 35) & 16777215; }
            else if(n == 17) { total = (total ^ (x + 37)) & 16777215; }
            else if(n == 18) { total = (total + (x >> 1) + 39) & 16777215; }
            else if(n == 19) { total = (total * 3 + 41) & 16777215; }
            else if(n == 20) { total = (total + x + 43) & 16777215; }
            else if(n == 21) { total = (total ^ (x + 45)) & 16777215; }
            else if(n == 22) { total = (total + (x >> 1) + 47) & 16777215; }
            else if(n == 23) { total = (total * 3 + 49) & 16777215; }
            else { total = (total + 1) & 16777215; }
        }
    }
    return total;
}

__attribute__((noinline)) static int64_t enum_16(const int64_t *items, int64_t rounds) {
    int64_t total = 0;
    for(int64_t round = 0; round < rounds; round++) {
        for(int64_t x = 0; x < 1048576; x++) {
            switch(items[x]) {
                case 0: { total = (total + x + 3) & 16777215; break; }
                case 1: { total = (total ^ (x + 5)) & 16777215; break; }
                case 2: { total = (total + (x >> 1) + 7) & 16777215; break; }
                case 3: { total = (total * 3 + 9) & 16777215; break; }
                case 4: { total = (total + x + 11) & 16777215; break; }
                case 5: { total = (total ^ (x + 13)) & 16777215; break; }
                case 6: { total = (total + (x >> 1) + 15) & 16777215; break; }
                case 7: { total = (total * 3 + 17) & 16777215; break; }
                case 8: { total = (total + x + 19) & 16777215; break; }
                case 9: { total = (total ^ (x + 21)) & 16777215; break; }
                case 10: { total = (total + (x >> 1) + 23) & 16777215; break; }
                case 11: { total = (total * 3 + 25) & 16777215; break; }
                case 12: { total = (total + x + 27) & 16777215; break; }
                case 13: { total = (total ^ (x + 29)) & 16777215; break; }
                case 14: { total = (total + (x >> 1) + 31) & 16777215; break; }
                case 15: { total = (total * 3 + 33) & 16777215; break; }
                default: { total = (total + 1) & 16777215; }
            }
        }
    }
    return total;
}

__attribute__((noinline)) static int64_t text_16(const char **items, int64_t rounds) {
    int64_t total = 0;
    for(int64_t round = 0; round < rounds; round++) {
        for(int64_t x = 0; x < 1048576; x++) {
            const char *w = items[x];
            if(strcmp(w, "get") == 0) { total = (total + x + 3) & 16777215; }
            else if(strcmp(w, "put") == 0) { total = (total ^ (x + 5)) & 16777215; }
            else if(strcmp(w, "post") == 0) { total = (total + (x >> 1) + 7) & 16777215; }
            else if(strcmp(w, "delete") == 0) { total = (total * 3 + 9) & 16777215; }
            else if(strcmp(w, "head") == 0) { total = (total + x + 11) & 16777215; }
            else if(strcmp(w, "options") == 0) { total = (total ^ (x + 13)) & 16777215; }
            else if(strcmp(w, "patch") == 0) { total = (total + (x >> 1) + 15) & 16777215; }
            else if(strcmp(w, "trace") == 0) { total = (total * 3 + 17) & 16777215; }
            else if(strcmp(w, "connect") == 0) { total = (total + x + 19) & 16777215; }
            else if(strcmp(w, "accept") == 0) { total = (total ^ (x + 21)) & 16777215; }
            else if(strcmp(w, "content") == 0) { total = (total + (x >> 1) + 23) & 16777215; }
            else if(strcmp(w, "length") == 0) { total = (total * 3 + 25) & 16777215; }
            else if(strcmp(w, "encoding") == 0) { total = (total + x + 27) & 16777215; }
            else if(strcmp(w, "language") == 0) { total = (total ^ (x + 29)) & 16777215; }
            else if(strcmp(w, "location") == 0) { total = (total + (x >> 1) + 31) & 16777215; }
            else if(strcmp(w, "cookie") == 0) { total = (total * 3 + 33) & 16777215; }
            else { total = (total + 1) & 16777215; }
        }
    }
    return total;
}

__attribute__((noinline)) static int64_t types_12(struct shape **items, int64_t rounds) {
    int64_t total = 0;
    for(int64_t round = 0; round < rounds; round++) {
        for(int64_t x = 0; x < 1048576; x++) {
            switch(items[x]->tag) {
                case 0: { total = (total + x + 3) & 16777215; break; }
                case 1: { total = (total ^ (x + 5)) & 16777215; break; }
                case 2: { total = (total + (x >> 1) + 7) & 16777215; break; }
                case 3: { total = (total * 3 + 9) & 16777215; break; }
                case 4: { total = (total + x + 11) & 16777215; break; }
                case 5: { total = (total ^ (x + 13)) & 16777215; break; }
                case 6: { total = (total + (x >> 1) + 15) & 16777215; break; }
                case 7: { total = (total * 3 + 17) & 16777215; break; }
                case 8: { total = (total + x + 19) & 16777215; break; }
                case 9: { total = (total ^ (x + 21)) & 16777215; break; }
                case 10: { total = (total + (x >> 1) + 23) & 16777215; break; }
                case 11: { total = (total * 3 + 25) & 16777215; break; }
                default: { total = (total + 1) & 16777215; }
            }
        }
    }
    return total;
}

static const int64_t sparse[32] = { 3, 17, 64, 101, 200, 404, 500, 777, 1000, 1024, 2048, 3000, 4096, 5000, 6500, 8080, 9999, 12000, 15000, 20000, 25000, 32768, 40000, 50000, 65535, 70000, 80000, 90000, 100000, 250000, 500000, 1000000 };
static int64_t made[1048576];
static const char *words[1048576];
static struct shape *shapes[1048576];
static char pool_words[18][16];
static struct shape pool_shapes[12];
static const char *all_words[18] = { "get", "put", "post", "delete", "head", "options", "patch", "trace", "connect", "accept", "content", "length", "encoding", "language", "location", "cookie", "nothing", "unknown" };
static void numbers_for(int64_t count, int64_t run) {
    int64_t seed = 12345;
    int64_t pick = 0;
    for(int64_t i = 0; i < 1048576; i++) {
        if(i % run == 0) {
            seed = (seed * 1103515245 + 12345) & 2147483647;
            pick = seed >> 16;
        }
        if(count > 0) { made[i] = pick % count; }
        else if(pick % 8 == 0) { made[i] = 7; }
        else { made[i] = sparse[(pick >> 3) % 32]; }
    }
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }

int main(void) {
    int64_t rounds = 24;
    for(int i = 0; i < 18; i++) { strcpy(pool_words[i], all_words[i]); }
    for(int i = 0; i < 12; i++) { pool_shapes[i].tag = i; }
    {
        numbers_for(40, 1);
        dense_40(made, 1);
        double started = now();
        int64_t check = dense_40(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("dense_40 mixed %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(40, 256);
        dense_40(made, 1);
        double started = now();
        int64_t check = dense_40(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("dense_40 steady %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(8, 1);
        dense_8(made, 1);
        double started = now();
        int64_t check = dense_8(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("dense_8 mixed %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(8, 256);
        dense_8(made, 1);
        double started = now();
        int64_t check = dense_8(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("dense_8 steady %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(0, 1);
        sparse_32(made, 1);
        double started = now();
        int64_t check = sparse_32(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("sparse_32 mixed %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(0, 256);
        sparse_32(made, 1);
        double started = now();
        int64_t check = sparse_32(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("sparse_32 steady %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(24, 1);
        groups_24(made, 1);
        double started = now();
        int64_t check = groups_24(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("groups_24 mixed %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(24, 256);
        groups_24(made, 1);
        double started = now();
        int64_t check = groups_24(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("groups_24 steady %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(24, 1);
        values_24(made, 1);
        double started = now();
        int64_t check = values_24(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("values_24 mixed %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(24, 256);
        values_24(made, 1);
        double started = now();
        int64_t check = values_24(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("values_24 steady %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(24, 1);
        if_24(made, 1);
        double started = now();
        int64_t check = if_24(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("if_24 mixed %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(24, 256);
        if_24(made, 1);
        double started = now();
        int64_t check = if_24(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("if_24 steady %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(16, 1);
        enum_16(made, 1);
        double started = now();
        int64_t check = enum_16(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("enum_16 mixed %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(16, 256);
        enum_16(made, 1);
        double started = now();
        int64_t check = enum_16(made, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("enum_16 steady %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(18, 1);
        for(int64_t i = 0; i < 1048576; i++) { words[i] = pool_words[made[i]]; }
        text_16(words, 1);
        double started = now();
        int64_t check = text_16(words, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("text_16 mixed %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(18, 256);
        for(int64_t i = 0; i < 1048576; i++) { words[i] = pool_words[made[i]]; }
        text_16(words, 1);
        double started = now();
        int64_t check = text_16(words, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("text_16 steady %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(12, 1);
        for(int64_t i = 0; i < 1048576; i++) { shapes[i] = &pool_shapes[made[i]]; }
        types_12(shapes, 1);
        double started = now();
        int64_t check = types_12(shapes, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("types_12 mixed %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    {
        numbers_for(12, 256);
        for(int64_t i = 0; i < 1048576; i++) { shapes[i] = &pool_shapes[made[i]]; }
        types_12(shapes, 1);
        double started = now();
        int64_t check = types_12(shapes, rounds);
        double one = (now() - started) / (rounds * 1048576.0);
        printf("types_12 steady %lld /100 ns %lld\n", (long long)(one * 100), (long long)check);
    }
    return 0;
}
