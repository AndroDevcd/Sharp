// sort: 400,000 whole numbers sorted twice, by a top-down merge sort (one auxiliary array) and by a heap sort,
// both written out here. The result is a checksum over the sorted array (-1 if the two sorts disagree).
public class sort {
    static final int COUNT = 400000;
    static final long MODULUS = 1000000007;

    static int seed;

    static int nextRandom() {
        seed = ((seed * 1309) + 13849) & 65535;
        return seed;
    }

    // sorts a[low .. high - 1]
    static void mergeSort(long[] a, long[] aux, int low, int high) {
        if (high - low < 2) return;
        int middle = low + (high - low) / 2;
        mergeSort(a, aux, low, middle);
        mergeSort(a, aux, middle, high);
        int i = low;
        int j = middle;
        int k = low;
        while (i < middle && j < high) {
            if (a[j] < a[i]) aux[k++] = a[j++];
            else aux[k++] = a[i++];
        }
        while (i < middle) aux[k++] = a[i++];
        while (j < high) aux[k++] = a[j++];
        for (k = low; k < high; k++) a[k] = aux[k];
    }

    static void siftDown(long[] a, int start, int end) {
        int root = start;
        while (2 * root + 1 < end) {
            int child = 2 * root + 1;
            if (child + 1 < end && a[child] < a[child + 1]) child++;
            if (a[root] >= a[child]) return;
            long held = a[root];
            a[root] = a[child];
            a[child] = held;
            root = child;
        }
    }

    static void heapSort(long[] a, int count) {
        for (int start = count / 2 - 1; start >= 0; start--) siftDown(a, start, count);
        for (int end = count - 1; end > 0; end--) {
            long held = a[0];
            a[0] = a[end];
            a[end] = held;
            siftDown(a, 0, end);
        }
    }

    static long oneRound() {
        seed = 74755;
        long[] numbers = new long[COUNT];
        for (int i = 0; i < COUNT; i++) {
            long high = nextRandom();
            long low = nextRandom();
            numbers[i] = (high * 65536 + low + (long) i * 7919) % MODULUS;
        }
        long[] merged = new long[COUNT];
        long[] heaped = new long[COUNT];
        long[] aux = new long[COUNT];
        for (int i = 0; i < COUNT; i++) {
            merged[i] = numbers[i];
            heaped[i] = numbers[i];
        }
        mergeSort(merged, aux, 0, COUNT);
        heapSort(heaped, COUNT);
        long sum = 0;
        for (int i = 0; i < COUNT; i++) {
            if (merged[i] != heaped[i]) { sum = -1; break; }
            sum = (sum + merged[i] * (i % 1000 + 1)) % MODULUS;
        }
        return sum;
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
