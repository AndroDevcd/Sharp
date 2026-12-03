/*
 * File I/O - written the way fileio.sharp is: a large text is written to the
 * file `fileio.txt` whole, then read back whole into a new buffer, `rounds`
 * times; each read is checked for its size, and the last one must equal the
 * text written.
 *
 *      fileio [megabytes] [rounds]        (default 16 and 10)
 *
 * Measured: the writing and reading. The last line is `time: <seconds>`.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static void write_text(const char *path, const char *text, size_t size) {
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(text, 1, size, f) != size) { printf("could not write %s\n", path); exit(1); }
    fclose(f);
}

/* the whole file in a new buffer; *size: its length */
static char *read_text(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) { printf("could not read %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = malloc(length + 1);
    *size = fread(text, 1, length, f);
    text[*size] = 0;
    fclose(f);
    return text;
}

int main(int argc, char **argv) {
    long megabytes = argc > 1 ? atol(argv[1]) : 16;
    long rounds = argc > 2 ? atol(argv[2]) : 10;

    /* a block is 32768 lines of 32 characters: 1 MB */
    char block[32768 * 32 + 1];
    for (int i = 0; i < 32768; i++) sprintf(block + i * 32, "%08d,abcdefghijklmnopqrstuv\n", i);
    size_t size = (size_t) megabytes * 32768 * 32;
    char *text = malloc(size + 1);
    for (long i = 0; i < megabytes; i++) memcpy(text + i * 32768 * 32, block, 32768 * 32);
    text[size] = 0;

    char *back = NULL;
    size_t back_size = 0;
    double total = 0;

    double start = now();
    for (long r = 0; r < rounds; r++) {
        free(back);
        write_text("fileio.txt", text, size);
        back = read_text("fileio.txt", &back_size);
        if (back_size != size) { printf("round %ld: read %zu characters, wrote %zu\n", r, back_size, size); return 1; }
        total += back_size;
    }
    double seconds = now() - start;

    if (memcmp(back, text, size) != 0) { printf("the text read back is not the text written\n"); return 1; }
    remove("fileio.txt");

    printf("rounds: %ld, bytes read: %.0f\n", rounds, total);
    printf("time: %.3f\n", seconds);
    return 0;
}
