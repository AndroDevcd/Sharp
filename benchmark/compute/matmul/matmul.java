// matmul: the product of two 600 x 600 matrices of doubles, each an array of rows. The second matrix is
// transposed first, so that the inner loop walks two rows. Every element is a whole number of 1024ths, so
// every sum is exact. The result is the middle element plus the diagonal of the product, in 1048576ths.
public class matmul {
    static final int N = 600;

    static double[][] filled(int n, long byRow, long byColumn) {
        double[][] m = new double[n][n];
        for (int i = 0; i < n; i++) {
            double[] row = m[i];
            for (int j = 0; j < n; j++) row[j] = (double) ((i * byRow + j * byColumn) % 1000 - 300) / 1024.0;
        }
        return m;
    }

    static double[][] transposed(double[][] m, int n) {
        double[][] t = new double[n][n];
        for (int i = 0; i < n; i++) {
            double[] row = m[i];
            for (int j = 0; j < n; j++) t[j][i] = row[j];
        }
        return t;
    }

    static double[][] multiplied(double[][] a, double[][] b, int n) {
        double[][] bt = transposed(b, n);
        double[][] c = new double[n][n];
        for (int i = 0; i < n; i++) {
            double[] ai = a[i];
            double[] ci = c[i];
            for (int j = 0; j < n; j++) {
                double[] bj = bt[j];
                double sum = 0.0;
                for (int k = 0; k < n; k++) sum += ai[k] * bj[k];
                ci[j] = sum;
            }
        }
        return c;
    }

    static long oneRound() {
        double[][] a = filled(N, 31, 17);
        double[][] b = filled(N, 13, 29);
        double[][] c = multiplied(a, b, N);
        double total = c[N / 2][N / 2];
        for (int i = 0; i < N; i++) total += c[i][i];
        return (long) Math.floor(total * 1048576.0);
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
