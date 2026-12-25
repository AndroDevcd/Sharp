// towers (Are We Fast Yet): the Towers of Hanoi with 13 disks. The disks are objects linked into three piles;
// a tower is built on the first pile and moved to the second, 8000 times a round.
// The result is the number of moves made, added up over the runs (8191 a run).
public class towers {
    static final int RUNS = 8000;
    static final int DISKS = 13;

    static final class TowersDisk {
        final int size;
        TowersDisk next;

        TowersDisk(int size) {
            this.size = size;
        }
    }

    static final class Towers {
        final TowersDisk[] piles = new TowersDisk[3];
        int movesDone = 0;

        void pushDisk(TowersDisk disk, int pile) {
            TowersDisk top = piles[pile];
            if (top != null && disk.size >= top.size) {
                throw new RuntimeException("Cannot put a big disk on a smaller one");
            }
            disk.next = top;
            piles[pile] = disk;
        }

        TowersDisk popDiskFrom(int pile) {
            TowersDisk top = piles[pile];
            if (top == null) {
                throw new RuntimeException("Attempting to remove a disk from an empty pile");
            }
            piles[pile] = top.next;
            top.next = null;
            return top;
        }

        void moveTopDisk(int fromPile, int toPile) {
            pushDisk(popDiskFrom(fromPile), toPile);
            movesDone++;
        }

        void buildTowerAt(int pile, int disks) {
            for (int i = disks; i >= 0; i--) pushDisk(new TowersDisk(i), pile);
        }

        void moveDisks(int disks, int fromPile, int toPile) {
            if (disks == 1) {
                moveTopDisk(fromPile, toPile);
            } else {
                int otherPile = (3 - fromPile) - toPile;
                moveDisks(disks - 1, fromPile, otherPile);
                moveTopDisk(fromPile, toPile);
                moveDisks(disks - 1, otherPile, toPile);
            }
        }
    }

    static long oneRound() {
        long total = 0;
        for (int n = 0; n < RUNS; n++) {
            Towers t = new Towers();
            t.buildTowerAt(0, DISKS);
            t.movesDone = 0;
            t.moveDisks(DISKS, 0, 1);
            total += t.movesDone;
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
