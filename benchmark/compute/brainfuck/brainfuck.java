// brainfuck: an interpreter for Brainfuck. A round reads the program text into instructions (runs of + - and
// of < > become one instruction with a count, every bracket knows where its partner is) and runs them on a tape
// of 30000 byte cells. The program keeps a number x in a cell, makes it 3x + 1 (cells wrap at 256) by copying
// loops 20 times, "prints" it, and does so 255 times for each of 12 outer turns. What it prints is not written
// out but folded into a checksum. The result is the checksum together with the number of instructions run.
public class brainfuck {
    static final int TAPE = 30000;

    static final int ADD = 1;       // add the argument to the cell
    static final int MOVE = 2;      // move the pointer by the argument
    static final int PRINT = 3;     // the cell goes into the checksum
    static final int OPEN = 4;      // cell is 0: go on after the matching CLOSE (the argument says where it is)
    static final int CLOSE = 5;     // cell is not 0: go back to after the matching OPEN

    static final String PROGRAM =
        ">>>>>+<<<<<"                       // cell 5: x = 1
        + "++++++++++++"                    // cell 0: 12 outer turns
        + "["
        + ">-"                              // cell 1: 255 turns (0 minus 1 wraps)
        + "["
        + ">++++++++++++++++++++"           // cell 2: 20 turns
        + "["
        + ">>>[<+<++>>-]"                   // x is moved out: cell 4 gets x, cell 3 gets 2x
        + "<[>+<-]"                         // cell 4 back into x
        + "<[>>+<<-]"                       // cell 3 added to x: now 3x
        + ">>+"                             // 3x + 1
        + "<<<-"
        + "]"
        + ">>>.<<<"                         // print x
        + "<-"
        + "]"
        + "<-"
        + "]";

    // The text becomes instructions in ops and args; the result is how many there are.
    static int parse(String text, int[] ops, int[] args) {
        int length = text.length();
        int[] open = new int[length];
        int depth = 0;
        int count = 0;
        for (int i = 0; i < length; i++) {
            int op = 0;
            int arg = 0;
            switch (text.charAt(i)) {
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
                int partner = open[depth];
                args[partner] = count;
                arg = partner;
            }
            ops[count] = op;
            args[count] = arg;
            count++;
        }
        return count;
    }

    static long run(int[] ops, int[] args, int count) {
        byte[] tape = new byte[TAPE];
        int pointer = 0;
        int pc = 0;
        long steps = 0;
        long checksum = 0;
        while (pc < count) {
            switch (ops[pc]) {
                case ADD:
                    tape[pointer] = (byte) (tape[pointer] + args[pc]);
                    break;
                case MOVE:
                    pointer += args[pc];
                    break;
                case PRINT:
                    checksum = (checksum * 31 + (tape[pointer] & 255)) % 1000000007;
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
        return (steps % 1000000) * 1000000007 + checksum;
    }

    static long oneRound() {
        int length = PROGRAM.length();
        int[] ops = new int[length];
        int[] args = new int[length];
        int count = parse(PROGRAM, ops, args);
        return run(ops, args, count);
    }

    public static void main(String[] args) {
        int rounds = args.length > 0 ? Integer.parseInt(args[0]) : 1;
        long result = 0;
        for (int r = 1; r <= rounds; r++) {
            long started = System.nanoTime();
            result = oneRound();
            System.out.println("round " + r + ": " + (System.nanoTime() - started) / 1000);
        }
        System.out.println("result: " + result);
    }
}
