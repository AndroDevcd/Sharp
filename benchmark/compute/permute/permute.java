// permute (Are We Fast Yet): every permutation of an array of 6 elements by recursive swapping, counting the calls
// (8660 a run), 10000 runs a round. The result is the count of the last run, times the number of runs.
public class permute {
    static final int SIZE = 6;
    static final int RUNS = 10000;

    static final class Permute {
        long count;
        long[] v;

        void swap(int i, int j) {
            long tmp = v[i];
            v[i] = v[j];
            v[j] = tmp;
        }

        void permute(int n) {
            count++;
            if (n != 0) {
                int n1 = n - 1;
                permute(n1);
                for (int i = n1; i >= 0; i--) {
                    swap(n1, i);
                    permute(n1);
                    swap(n1, i);
                }
            }
        }

        long run() {
            count = 0;
            v = new long[SIZE];
            permute(SIZE);
            return count;
        }
    }

    static long oneRound() {
        long count = 0;
        for (int n = 0; n < RUNS; n++) count = new Permute().run();
        return count * RUNS;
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
