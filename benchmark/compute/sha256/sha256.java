// sha256: SHA-256 written out by hand, over a buffer of 1 MB of pseudo-random bytes. A round hashes the buffer
// 32 times; after each hash the 32 bytes of the digest are written back into the buffer, so that every hash
// depends on the one before. The result is the first 6 bytes of the last digest as one number.
public class sha256 {
    static final int SIZE = 1048576;
    static final int PASSES = 32;

    static final int[] K = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
    };

    static int rotr(int x, int n) {
        return (x >>> n) | (x << (32 - n));
    }

    // One block of 64 bytes, starting at data[start], is worked into the state.
    static void compress(int[] state, byte[] data, int start, int[] w) {
        for (int i = 0; i < 16; i++) {
            int p = start + i * 4;
            w[i] = ((data[p] & 255) << 24) | ((data[p + 1] & 255) << 16) | ((data[p + 2] & 255) << 8) | (data[p + 3] & 255);
        }
        for (int i = 16; i < 64; i++) {
            int x = w[i - 15];
            int y = w[i - 2];
            int s0 = rotr(x, 7) ^ rotr(x, 18) ^ (x >>> 3);
            int s1 = rotr(y, 17) ^ rotr(y, 19) ^ (y >>> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        int a = state[0];
        int b = state[1];
        int c = state[2];
        int d = state[3];
        int e = state[4];
        int f = state[5];
        int g = state[6];
        int h = state[7];
        for (int i = 0; i < 64; i++) {
            int s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            int choice = (e & f) ^ (~e & g);
            int t1 = h + s1 + choice + K[i] + w[i];
            int s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            int majority = (a & b) ^ (a & c) ^ (b & c);
            int t2 = s0 + majority;
            h = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }
        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
        state[5] += f;
        state[6] += g;
        state[7] += h;
    }

    // The SHA-256 of data[0 .. length) is written into digest (32 bytes).
    static void sha256(byte[] data, int length, byte[] digest) {
        int[] state = new int[8];
        int[] w = new int[64];
        byte[] tail = new byte[128];
        state[0] = 0x6a09e667;
        state[1] = 0xbb67ae85;
        state[2] = 0x3c6ef372;
        state[3] = 0xa54ff53a;
        state[4] = 0x510e527f;
        state[5] = 0x9b05688c;
        state[6] = 0x1f83d9ab;
        state[7] = 0x5be0cd19;
        int start = 0;
        while (start + 64 <= length) {
            compress(state, data, start, w);
            start += 64;
        }
        // what is left, the byte 0x80, zeros, and the length in bits as 8 bytes: one block or two
        int rest = length - start;
        int tailSize = rest + 9 <= 64 ? 64 : 128;
        for (int i = 0; i < tailSize; i++) tail[i] = 0;
        for (int i = 0; i < rest; i++) tail[i] = data[start + i];
        tail[rest] = (byte) 0x80;
        long bits = (long) length * 8;
        for (int i = 1; i <= 8; i++) {
            tail[tailSize - i] = (byte) (bits % 256);
            bits = bits / 256;
        }
        compress(state, tail, 0, w);
        if (tailSize == 128) compress(state, tail, 64, w);
        for (int i = 0; i < 8; i++) {
            digest[i * 4] = (byte) ((state[i] >>> 24) & 255);
            digest[i * 4 + 1] = (byte) ((state[i] >>> 16) & 255);
            digest[i * 4 + 2] = (byte) ((state[i] >>> 8) & 255);
            digest[i * 4 + 3] = (byte) (state[i] & 255);
        }
    }

    static long oneRound() {
        byte[] buffer = new byte[SIZE];
        byte[] digest = new byte[32];
        long seed = 74755;
        for (int i = 0; i < SIZE; i++) {
            seed = ((seed * 1309) + 13849) & 65535;
            buffer[i] = (byte) ((seed >> 8) & 255);
        }
        for (int pass = 0; pass < PASSES; pass++) {
            sha256(buffer, SIZE, digest);
            for (int i = 0; i < 32; i++) buffer[pass * 64 + i] = digest[i];
        }
        long result = 0;
        for (int i = 0; i < 6; i++) result = result * 256 + (digest[i] & 255);
        return result;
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
