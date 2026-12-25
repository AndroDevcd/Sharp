// bounce (Are We Fast Yet): 100 balls with a place and a speed from the pseudo-random generator, moved 50 steps in
// a box, counting how often a ball hits a wall (1331 a run), 20000 runs a round. The result is the count of the
// last run, times the number of runs.
public class bounce {
    static final int BALLS = 100;
    static final int STEPS = 50;
    static final int RUNS = 20000;

    static final class Random {
        long seed = 74755;

        long next() {
            seed = ((seed * 1309) + 13849) & 65535;
            return seed;
        }
    }

    static final class Ball {
        long x, y, xVel, yVel;

        Ball(Random random) {
            x = random.next() % 500;
            y = random.next() % 500;
            xVel = (random.next() % 300) - 150;
            yVel = (random.next() % 300) - 150;
        }

        boolean bounce() {
            long xLimit = 500;
            long yLimit = 500;
            boolean bounced = false;

            x += xVel;
            y += yVel;
            if (x > xLimit) {
                x = xLimit;
                xVel = 0 - Math.abs(xVel);
                bounced = true;
            }
            if (x < 0) {
                x = 0;
                xVel = Math.abs(xVel);
                bounced = true;
            }
            if (y > yLimit) {
                y = yLimit;
                yVel = 0 - Math.abs(yVel);
                bounced = true;
            }
            if (y < 0) {
                y = 0;
                yVel = Math.abs(yVel);
                bounced = true;
            }
            return bounced;
        }
    }

    static long run() {
        Random random = new Random();
        Ball[] balls = new Ball[BALLS];
        for (int i = 0; i < BALLS; i++) balls[i] = new Ball(random);

        long bounces = 0;
        for (int step = 0; step < STEPS; step++) {
            for (int i = 0; i < BALLS; i++) {
                if (balls[i].bounce()) bounces++;
            }
        }
        return bounces;
    }

    static long oneRound() {
        long bounces = 0;
        for (int n = 0; n < RUNS; n++) bounces = run();
        return bounces * RUNS;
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
