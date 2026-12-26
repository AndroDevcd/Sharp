// brainfuck: an interpreter for Brainfuck. A round reads the program text into instructions (runs of + - and
// of < > become one instruction with a count, every bracket knows where its partner is) and runs them on a tape
// of 30000 byte cells. The program keeps a number x in a cell, makes it 3x + 1 (cells wrap at 256) by copying
// loops 20 times, "prints" it, and does so 255 times for each of 12 outer turns. What it prints is not written
// out but folded into a checksum. The result is the checksum together with the number of instructions run.
'use strict';
const TAPE = 30000;

const ADD = 1;       // add the argument to the cell
const MOVE = 2;      // move the pointer by the argument
const PRINT = 3;     // the cell goes into the checksum
const OPEN = 4;      // cell is 0: go on after the matching CLOSE (the argument says where it is)
const CLOSE = 5;     // cell is not 0: go back to after the matching OPEN

const PROGRAM =
    '>>>>>+<<<<<'                       // cell 5: x = 1
    + '++++++++++++'                    // cell 0: 12 outer turns
    + '['
    + '>-'                              // cell 1: 255 turns (0 minus 1 wraps)
    + '['
    + '>++++++++++++++++++++'           // cell 2: 20 turns
    + '['
    + '>>>[<+<++>>-]'                   // x is moved out: cell 4 gets x, cell 3 gets 2x
    + '<[>+<-]'                         // cell 4 back into x
    + '<[>>+<<-]'                       // cell 3 added to x: now 3x
    + '>>+'                             // 3x + 1
    + '<<<-'
    + ']'
    + '>>>.<<<'                         // print x
    + '<-'
    + ']'
    + '<-'
    + ']';

// The text becomes instructions in ops and args; the result is how many there are.
function parse(text, ops, args) {
    const length = text.length;
    const open = new Int32Array(length);
    let depth = 0;
    let count = 0;
    for (let i = 0; i < length; i++) {
        let op = 0;
        let arg = 0;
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
        if (op === 0) continue;
        if ((op === ADD || op === MOVE) && count > 0 && ops[count - 1] === op) {
            args[count - 1] += arg;
            continue;
        }
        if (op === OPEN) {
            open[depth] = count;
            depth++;
        } else if (op === CLOSE) {
            depth--;
            const partner = open[depth];
            args[partner] = count;
            arg = partner;
        }
        ops[count] = op;
        args[count] = arg;
        count++;
    }
    return count;
}

function run(ops, args, count) {
    const tape = new Uint8Array(TAPE);
    let pointer = 0;
    let pc = 0;
    let steps = 0;
    let checksum = 0;
    while (pc < count) {
        switch (ops[pc]) {
            case ADD:
                tape[pointer] = tape[pointer] + args[pc];
                break;
            case MOVE:
                pointer += args[pc];
                break;
            case PRINT:
                checksum = (checksum * 31 + tape[pointer]) % 1000000007;
                break;
            case OPEN:
                if (tape[pointer] === 0) pc = args[pc];
                break;
            case CLOSE:
                if (tape[pointer] !== 0) pc = args[pc];
                break;
        }
        pc++;
        steps++;
    }
    return (steps % 1000000) * 1000000007 + checksum;
}

function oneRound() {
    const length = PROGRAM.length;
    const ops = new Int32Array(length);
    const args = new Int32Array(length);
    const count = parse(PROGRAM, ops, args);
    return run(ops, args, count);
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
