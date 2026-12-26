// lzw: 500,000 bytes of made-up words are compressed with LZW (codes up to 16 bits, the dictionary thrown away
// and started again when it is full), decompressed and compared with the original, 20 times a round.
// The compressor's dictionary is a hand-written hash table (open addressing over number arrays) from
// prefix code * 256 + next byte to a code; the decompressor's is two arrays (prefix code, last byte) and a stack.
// The result adds up, per pass, the number of codes * 1000003 + a checksum of the decompressed bytes.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define SIZE 500000
#define WORDS 2000
#define PASSES 20
#define MAX_CODES 65536
#define SLOTS 131072            // a power of two, twice the number of codes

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

static unsigned char *make_data(void) {
    unsigned char *letters = malloc(WORDS * 10);
    long long *lengths = malloc(WORDS * sizeof(long long));
    for (long long k = 0; k < WORDS; k++) {
        lengths[k] = 2 + (next_random() >> 8) % 4;
        for (long long j = 0; j < lengths[k]; j++) letters[k * 10 + j] = (unsigned char) (97 + next_random() % 26);
    }
    unsigned char *data = malloc(SIZE);
    long long n = 0;
    long long pick = 0;
    while (n < SIZE) {
        long long r = next_random();
        pick = (pick + (r * r) / 65536) % WORDS;
        long long k = pick;
        for (long long j = 0; j < lengths[k] && n < SIZE; j++) {
            data[n] = letters[k * 10 + j];
            n++;
        }
        if (n < SIZE) {
            data[n] = 32;
            n++;
        }
    }
    free(letters);
    free(lengths);
    return data;
}

// compresses data[0 .. size) into codes; says how many codes there are
static long long compress(const unsigned char *data, long long size, long long *codes) {
    long long *keys = malloc(SLOTS * sizeof(long long));
    long long *values = malloc(SLOTS * sizeof(long long));
    for (long long i = 0; i < SLOTS; i++) keys[i] = -1;
    long long next = 256;
    long long count = 0;
    long long w = data[0];
    for (long long i = 1; i < size; i++) {
        long long c = data[i];
        long long key = w * 256 + c;
        long long at = (w * 1031 + c * 40503) & (SLOTS - 1);
        while (keys[at] != -1 && keys[at] != key) at = (at + 1) & (SLOTS - 1);
        if (keys[at] == key) {
            w = values[at];
        } else {
            codes[count] = w;
            count++;
            if (next < MAX_CODES) {
                keys[at] = key;
                values[at] = next;
                next++;
            } else {
                for (long long k = 0; k < SLOTS; k++) keys[k] = -1;
                next = 256;
            }
            w = c;
        }
    }
    codes[count] = w;
    count++;
    free(keys);
    free(values);
    return count;
}

// rebuilds the bytes from the codes into out; says how many bytes there are
static long long decompress(const long long *codes, long long count, unsigned char *out) {
    long long *prefix = malloc(MAX_CODES * sizeof(long long));
    unsigned char *last = malloc(MAX_CODES);
    unsigned char *stack = malloc(MAX_CODES);
    long long next = 256;
    long long previous = codes[0];
    long long first = previous;
    long long n = 0;
    out[n] = (unsigned char) previous;
    n++;
    for (long long j = 1; j < count; j++) {
        long long code = codes[j];
        if (next == MAX_CODES) {
            // the compressor threw its dictionary away here: this code is a byte
            next = 256;
            first = code;
            out[n] = (unsigned char) code;
            n++;
        } else {
            long long depth = 0;
            long long c = code;
            if (code == next) {
                // the code that is only being made: the previous text and its first byte again
                stack[depth] = (unsigned char) first;
                depth++;
                c = previous;
            }
            while (c >= 256) {
                stack[depth] = last[c];
                depth++;
                c = prefix[c];
            }
            first = c;
            out[n] = (unsigned char) c;
            n++;
            while (depth > 0) {
                depth--;
                out[n] = stack[depth];
                n++;
            }
            prefix[next] = previous;
            last[next] = (unsigned char) first;
            next++;
        }
        previous = code;
    }
    free(prefix);
    free(last);
    free(stack);
    return n;
}

static long long one_pass(const unsigned char *data, long long size) {
    long long *codes = malloc((size_t) size * sizeof(long long));
    unsigned char *out = malloc((size_t) size);
    long long count = compress(data, size, codes);
    long long length = decompress(codes, count, out);
    long long result = -1;
    if (length == size) {
        long long sum = 0;
        long long same = 1;
        for (long long i = 0; i < size; i++) {
            if (out[i] != data[i]) same = 0;
            sum = (sum + out[i] * (i % 251 + 1)) % 1000000007;
        }
        if (same) result = count * 1000003 + sum;
    }
    free(codes);
    free(out);
    return result;
}

static long long one_round(const unsigned char *data, long long size) {
    long long total = 0;
    for (int n = 0; n < PASSES; n++) total += one_pass(data, size);
    return total;
}

int main(int argc, char **argv) {
    int rounds = argc > 1 ? atoi(argv[1]) : 1;
    unsigned char *data = make_data();
    long long result = 0;
    for (int r = 1; r <= rounds; r++) {
        long long started = now_micros();
        result = one_round(data, SIZE);
        printf("round %d: %lld\n", r, now_micros() - started);
    }
    printf("result: %lld\n", result);
    return 0;
}
