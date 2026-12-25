// levenshtein: the edit distance between pairs of texts, with the classic table kept as two rows.
// 200 texts of 100-400 lowercase letters; a round takes the distance of 1200 pairs. The result is the sum of the distances.
public class levenshtein {
    static final int TEXTS = 200;
    static final int PAIRS_EACH = 6;

    static int seed;

    static int nextRandom() {
        seed = ((seed * 1309) + 13849) & 65535;
        return seed;
    }

    static String makeText() {
        int length = 100 + nextRandom() % 301;
        StringBuilder text = new StringBuilder();
        for (int i = 0; i < length; i++) text.append((char) ('a' + nextRandom() % 26));
        return text.toString();
    }

    static int distance(String a, String b) {
        int n = a.length();
        int m = b.length();
        int[] previous = new int[m + 1];
        int[] current = new int[m + 1];
        for (int j = 0; j <= m; j++) previous[j] = j;
        for (int i = 1; i <= n; i++) {
            char ca = a.charAt(i - 1);
            current[0] = i;
            for (int j = 1; j <= m; j++) {
                int cost = ca == b.charAt(j - 1) ? 0 : 1;
                int best = previous[j - 1] + cost;
                int up = previous[j] + 1;
                int left = current[j - 1] + 1;
                if (up < best) best = up;
                if (left < best) best = left;
                current[j] = best;
            }
            int[] swap = previous;
            previous = current;
            current = swap;
        }
        return previous[m];
    }

    static long oneRound() {
        seed = 74755;
        String[] texts = new String[TEXTS];
        for (int i = 0; i < TEXTS; i++) texts[i] = makeText();
        long total = 0;
        for (int i = 0; i < TEXTS; i++) {
            for (int k = 1; k <= PAIRS_EACH; k++) {
                total += distance(texts[i], texts[(i + k * 31) % TEXTS]);
            }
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
