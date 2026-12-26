// lzw: 500,000 bytes of made-up words are compressed with LZW (codes up to 16 bits, the dictionary thrown away
// and started again when it is full), decompressed and compared with the original, 20 times a round.
// The compressor's dictionary is a hand-written hash table (open addressing over number arrays) from
// prefix code * 256 + next byte to a code; the decompressor's is two arrays (prefix code, last byte) and a stack.
// The result adds up, per pass, the number of codes * 1000003 + a checksum of the decompressed bytes.
public class lzw {
    static final int SIZE = 500000;
    static final int WORDS = 2000;
    static final int PASSES = 20;
    static final int MAX_CODES = 65536;
    static final int SLOTS = 131072;            // a power of two, twice the number of codes

    static long seed = 74755;

    static long nextRandom() {
        seed = ((seed * 1309) + 13849) & 65535;
        return seed;
    }

    static byte[] makeData() {
        byte[] letters = new byte[WORDS * 10];
        int[] lengths = new int[WORDS];
        for (int k = 0; k < WORDS; k++) {
            lengths[k] = (int) (2 + (nextRandom() >> 8) % 4);
            for (int j = 0; j < lengths[k]; j++) letters[k * 10 + j] = (byte) (97 + nextRandom() % 26);
        }
        byte[] data = new byte[SIZE];
        int n = 0;
        int pick = 0;
        while (n < SIZE) {
            long r = nextRandom();
            pick = (int) ((pick + (r * r) / 65536) % WORDS);
            int k = pick;
            for (int j = 0; j < lengths[k] && n < SIZE; j++) {
                data[n] = letters[k * 10 + j];
                n++;
            }
            if (n < SIZE) {
                data[n] = 32;
                n++;
            }
        }
        return data;
    }

    // compresses data[0 .. size) into codes; says how many codes there are
    static int compress(byte[] data, int size, int[] codes) {
        int[] keys = new int[SLOTS];
        int[] values = new int[SLOTS];
        for (int i = 0; i < SLOTS; i++) keys[i] = -1;
        int next = 256;
        int count = 0;
        int w = data[0] & 255;
        for (int i = 1; i < size; i++) {
            int c = data[i] & 255;
            int key = w * 256 + c;
            int at = (w * 1031 + c * 40503) & (SLOTS - 1);
            while (keys[at] != -1 && keys[at] != key) at = (at + 1) & (SLOTS - 1);
            if (keys[at] == key) {
                w = values[at];
            } else {
                codes[count] = w;
                count++;
                if (next < MAX_CODES) {
                    keys[at] = key;
                    values[at] = next;
                    next++;
                } else {
                    for (int k = 0; k < SLOTS; k++) keys[k] = -1;
                    next = 256;
                }
                w = c;
            }
        }
        codes[count] = w;
        count++;
        return count;
    }

    // rebuilds the bytes from the codes into out; says how many bytes there are
    static int decompress(int[] codes, int count, byte[] out) {
        int[] prefix = new int[MAX_CODES];
        byte[] last = new byte[MAX_CODES];
        byte[] stack = new byte[MAX_CODES];
        int next = 256;
        int previous = codes[0];
        int first = previous;
        int n = 0;
        out[n] = (byte) previous;
        n++;
        for (int j = 1; j < count; j++) {
            int code = codes[j];
            if (next == MAX_CODES) {
                // the compressor threw its dictionary away here: this code is a byte
                next = 256;
                first = code;
                out[n] = (byte) code;
                n++;
            } else {
                int depth = 0;
                int c = code;
                if (code == next) {
                    // the code that is only being made: the previous text and its first byte again
                    stack[depth] = (byte) first;
                    depth++;
                    c = previous;
                }
                while (c >= 256) {
                    stack[depth] = last[c];
                    depth++;
                    c = prefix[c];
                }
                first = c;
                out[n] = (byte) c;
                n++;
                while (depth > 0) {
                    depth--;
                    out[n] = stack[depth];
                    n++;
                }
                prefix[next] = previous;
                last[next] = (byte) first;
                next++;
            }
            previous = code;
        }
        return n;
    }

    static long onePass(byte[] data, int size) {
        int[] codes = new int[size];
        byte[] out = new byte[size];
        int count = compress(data, size, codes);
        int length = decompress(codes, count, out);
        long result = -1;
        if (length == size) {
            long sum = 0;
            boolean same = true;
            for (int i = 0; i < size; i++) {
                if (out[i] != data[i]) same = false;
                sum = (sum + (long) (out[i] & 255) * (i % 251 + 1)) % 1000000007;
            }
            if (same) result = (long) count * 1000003 + sum;
        }
        return result;
    }

    static long oneRound(byte[] data, int size) {
        long total = 0;
        for (int n = 0; n < PASSES; n++) total += onePass(data, size);
        return total;
    }

    public static void main(String[] args) {
        int rounds = args.length > 0 ? Integer.parseInt(args[0]) : 1;
        byte[] data = makeData();
        long result = 0;
        for (int r = 1; r <= rounds; r++) {
            long started = System.nanoTime();
            result = oneRound(data, SIZE);
            System.out.println("round " + r + ": " + (System.nanoTime() - started) / 1000);
        }
        System.out.println("result: " + result);
    }
}
