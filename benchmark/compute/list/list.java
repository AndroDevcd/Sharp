// list (Are We Fast Yet): three singly linked lists of 15, 10 and 6 elements, and the Takeuchi function written
// on lists (`tail`), RUNS times a round. The result is the length of the list the last call gave (10), times the
// number of runs.
public class list {
    static final int RUNS = 20000;

    static final class Element {
        long val;
        Element next;

        Element(long val) { this.val = val; }
    }

    static Element makeList(long length) {
        if (length == 0) return null;
        Element e = new Element(length);
        e.next = makeList(length - 1);
        return e;
    }

    static long length(Element node) {
        if (node == null) return 0;
        return 1 + length(node.next);
    }

    static boolean isShorterThan(Element x, Element y) {
        Element xTail = x;
        Element yTail = y;
        while (yTail != null) {
            if (xTail == null) return true;
            xTail = xTail.next;
            yTail = yTail.next;
        }
        return false;
    }

    static Element tail(Element x, Element y, Element z) {
        if (isShorterThan(y, x)) {
            return tail(tail(x.next, y, z), tail(y.next, z, x), tail(z.next, x, y));
        }
        return z;
    }

    static long oneRun() {
        Element x = makeList(15);
        Element y = makeList(10);
        Element z = makeList(6);
        return length(tail(x, y, z));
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
