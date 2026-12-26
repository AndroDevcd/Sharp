// sieve (Are We Fast Yet): the primes below 5000 with the sieve of Eratosthenes, 3000 times a round.
// The result is the number of primes the last sieve found, times the number of sieves.
public class sieve {
    static final int SIZE = 5000;
    static final int SIEVES = 3000;

    static long sieve(boolean[] flags, int size) {
        long count = 0;
        for (int i = 0; i < size; i++) flags[i] = true;
        for (int i = 2; i <= size; i++) {
            if (flags[i - 1]) {
                count++;
                for (int k = i + i; k <= size; k += i) flags[k - 1] = false;
            }
        }
        return count;
    }

    static long oneRound() {
        long total = 0;
        for (int n = 0; n < SIEVES; n++) {
            boolean[] flags = new boolean[SIZE];
            total += sieve(flags, SIZE);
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
