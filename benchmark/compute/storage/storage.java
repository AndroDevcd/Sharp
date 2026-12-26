// storage (Are We Fast Yet): a tree of arrays built recursively, 7 levels deep: a leaf is an array of 2 to 11
// empty places (the generator decides), every other node an array of 4 subtrees. RUNS trees a round, each counting
// the arrays it made (5461). The result is the count of the last tree, times the number of runs.
public class storage {
    static final int RUNS = 1000;
    static final int DEPTH = 7;

    static final class Random {
        private long seed = 74755;

        long next() {
            seed = ((seed * 1309) + 13849) & 65535;
            return seed;
        }
    }

    static long count;

    static Object buildTreeDepth(long depth, Random random) {
        count++;
        if (depth == 1) {
            return new Object[(int) (random.next() % 10 + 2)];
        }
        Object[] arr = new Object[4];
        for (int i = 0; i < 4; i++) arr[i] = buildTreeDepth(depth - 1, random);
        return arr;
    }

    static long oneRun() {
        Random random = new Random();
        count = 0;
        buildTreeDepth(DEPTH, random);
        return count;
    }

    static long oneRound() {
        long total = 0;
        for (int n = 0; n < RUNS; n++) total += oneRun();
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
