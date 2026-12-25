// queens (Are We Fast Yet): the eight queens problem solved by trying row after row for each column and going
// back when a column has no free row, 200000 times a round. Each run starts from new, empty arrays.
// The result is, added up over the runs that found a solution, the rows the queens stand on (row r counts
// (r + 1) * column).
public class queens {
    static final int RUNS = 200000;

    static final class Board {
        final boolean[] freeRows = new boolean[8];
        final boolean[] freeMaxs = new boolean[16];
        final boolean[] freeMins = new boolean[16];
        final int[] queenRows = new int[8];

        Board() {
            for (int i = 0; i < 8; i++) freeRows[i] = true;
            for (int i = 0; i < 16; i++) freeMaxs[i] = true;
            for (int i = 0; i < 16; i++) freeMins[i] = true;
            for (int i = 0; i < 8; i++) queenRows[i] = -1;
        }

        boolean getRowColumn(int r, int c) {
            return freeRows[r] && freeMaxs[c + r] && freeMins[c - r + 7];
        }

        void setRowColumn(int r, int c, boolean v) {
            freeRows[r] = v;
            freeMaxs[c + r] = v;
            freeMins[c - r + 7] = v;
        }

        boolean placeQueen(int c) {
            for (int r = 0; r < 8; r++) {
                if (getRowColumn(r, c)) {
                    queenRows[r] = c;
                    setRowColumn(r, c, false);
                    if (c == 7) return true;
                    if (placeQueen(c + 1)) return true;
                    setRowColumn(r, c, true);
                }
            }
            return false;
        }

        long checksum() {
            long sum = 0;
            for (int r = 0; r < 8; r++) sum += (long) (r + 1) * queenRows[r];
            return sum;
        }
    }

    static long oneRound() {
        long total = 0;
        for (int n = 0; n < RUNS; n++) {
            Board b = new Board();
            if (b.placeQueen(0)) total += b.checksum();
        }
        return total;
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
