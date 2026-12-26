// brainfuck: an interpreter for Brainfuck. A round reads the program text into instructions (runs of + - and
// of < > become one instruction with a count, every bracket knows where its partner is) and runs them on a tape
// of 30000 byte cells. The program keeps a number x in a cell, makes it 3x + 1 (cells wrap at 256) by copying
// loops 20 times, "prints" it, and does so 255 times for each of 12 outer turns. What it prints is not written
// out but folded into a checksum. The result is the checksum together with the number of instructions run.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#define TAPE 30000

#define ADD 1       // add the argument to the cell
#define MOVE 2      // move the pointer by the argument
#define PRINT 3     // the cell goes into the checksum
#define OPEN 4      // cell is 0: go on after the matching CLOSE (the argument says where it is)
#define CLOSE 5     // cell is not 0: go back to after the matching OPEN

static const char *PROGRAM =
    ">>>>>+<<<<<"                       // cell 5: x = 1
    "++++++++++++"                      // cell 0: 12 outer turns
    "["
    ">-"                                // cell 1: 255 turns (0 minus 1 wraps)
    "["
    ">++++++++++++++++++++"             // cell 2: 20 turns
    "["
    ">>>[<+<++>>-]"                     // x is moved out: cell 4 gets x, cell 3 gets 2x
    "<[>+<-]"                           // cell 4 back into x
    "<[>>+<<-]"                         // cell 3 added to x: now 3x
    ">>+"                               // 3x + 1
    "<<<-"
    "]"
    ">>>.<<<"                           // print x
    "<-"
    "]"
    "<-"
    "]";

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

// The text becomes instructions in ops and args; the result is how many there are.
static long long parse(const char *text, int *ops, int *args) {
    long long length = strlen(text);
    long long *open = malloc(length * sizeof(long long));
    long long depth = 0;
    long long count = 0;
    for (long long i = 0; i < length; i++) {
        int op = 0;
        int arg = 0;
        switch (text[i]) {
            case '+': op = ADD; arg = 1; break;
            case '-': op = ADD; arg = -1; break;
            case '>': op = MOVE; arg = 1; break;
            case '<': op = MOVE; arg = -1; break;
            case '.': op = PRINT; break;
            case '[': op = OPEN; break;
            case ']': op = CLOSE; break;
            default: break;
        }
        if (op == 0) continue;
        if ((op == ADD || op == MOVE) && count > 0 && ops[count - 1] == op) {
            args[count - 1] += arg;
            continue;
        }
        if (op == OPEN) {
            open[depth] = count;
            depth++;
        } else if (op == CLOSE) {
            depth--;
            long long partner = open[depth];
            args[partner] = (int) count;
            arg = (int) partner;
        }
        ops[count] = op;
        args[count] = arg;
        count++;
    }
    free(open);
    return count;
}

static long long run(const int *ops, const int *args, long long count) {
    uint8_t *tape = calloc(TAPE, 1);
    long long pointer = 0;
    long long pc = 0;
    long long steps = 0;
    long long checksum = 0;
    while (pc < count) {
        switch (ops[pc]) {
            case ADD:
                tape[pointer] = (uint8_t) (tape[pointer] + args[pc]);
                break;
            case MOVE:
                pointer += args[pc];
                break;
            case PRINT:
                checksum = (checksum * 31 + tape[pointer]) % 1000000007;
                break;
            case OPEN:
                if (tape[pointer] == 0) pc = args[pc];
                break;
            case CLOSE:
                if (tape[pointer] != 0) pc = args[pc];
                break;
        }
        pc++;
        steps++;
    }
    free(tape);
    return (steps % 1000000) * 1000000007 + checksum;
}

static long long one_round(void) {
    long long length = strlen(PROGRAM);
    int *ops = malloc(length * sizeof(int));
    int *args = malloc(length * sizeof(int));
    long long count = parse(PROGRAM, ops, args);
    long long result = run(ops, args, count);
    free(ops);
    free(args);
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
