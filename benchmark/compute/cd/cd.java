// cd (Are We Fast Yet, from CDx): collision detection of aircraft. A simulator gives, for each of 400 frames, the
// positions of 1000 aircraft; the detector keeps every aircraft's last position in a red-black tree, makes a
// motion of each, draws the motions on a map of voxels (a red-black tree from voxel to the motions in it) and
// checks the motions that share a voxel pair by pair. The result is the number of collisions found in all frames.
import java.util.ArrayList;
import java.util.function.Consumer;

public class cd {
    static final int AIRCRAFT = 1000;
    static final int FRAMES = 400;

    static final double MIN_X = 0.0;
    static final double MIN_Y = 0.0;
    static final double MAX_X = 1000.0;
    static final double MAX_Y = 1000.0;
    static final double MIN_Z = 0.0;
    static final double MAX_Z = 10.0;
    static final double PROXIMITY_RADIUS = 1.0;
    static final double GOOD_VOXEL_SIZE = PROXIMITY_RADIUS * 2.0;

    // ---------------------------------------------------------------- the red-black tree

    enum Color { RED, BLACK }

    static final class Node<K, V> {
        final K key;
        V value;
        Node<K, V> left;
        Node<K, V> right;
        Node<K, V> parent;
        Color color;

        Node(K key, V value) {
            this.key = key;
            this.value = value;
            this.color = Color.RED;
        }

        Node<K, V> successor() {
            Node<K, V> x = this;
            if (x.right != null) return treeMinimum(x.right);
            Node<K, V> y = x.parent;
            while (y != null && x == y.right) {
                x = y;
                y = y.parent;
            }
            return y;
        }
    }

    static <K, V> Node<K, V> treeMinimum(Node<K, V> x) {
        Node<K, V> current = x;
        while (current.left != null) current = current.left;
        return current;
    }

    static final class Entry<K, V> {
        final K key;
        final V value;

        Entry(K key, V value) {
            this.key = key;
            this.value = value;
        }
    }

    static final class InsertResult<K, V> {
        final boolean isNewEntry;
        final Node<K, V> newNode;
        final V oldValue;

        InsertResult(boolean isNewEntry, Node<K, V> newNode, V oldValue) {
            this.isNewEntry = isNewEntry;
            this.newNode = newNode;
            this.oldValue = oldValue;
        }
    }

    static final class RedBlackTree<K extends Comparable<K>, V> {
        Node<K, V> root;

        V put(K key, V value) {
            InsertResult<K, V> insertion = treeInsert(key, value);
            if (!insertion.isNewEntry) return insertion.oldValue;
            Node<K, V> x = insertion.newNode;

            while (x != root && x.parent.color == Color.RED) {
                if (x.parent == x.parent.parent.left) {
                    Node<K, V> y = x.parent.parent.right;
                    if (y != null && y.color == Color.RED) {
                        x.parent.color = Color.BLACK;
                        y.color = Color.BLACK;
                        x.parent.parent.color = Color.RED;
                        x = x.parent.parent;
                    } else {
                        if (x == x.parent.right) {
                            x = x.parent;
                            leftRotate(x);
                        }
                        x.parent.color = Color.BLACK;
                        x.parent.parent.color = Color.RED;
                        rightRotate(x.parent.parent);
                    }
                } else {
                    Node<K, V> y = x.parent.parent.left;
                    if (y != null && y.color == Color.RED) {
                        x.parent.color = Color.BLACK;
                        y.color = Color.BLACK;
                        x.parent.parent.color = Color.RED;
                        x = x.parent.parent;
                    } else {
                        if (x == x.parent.left) {
                            x = x.parent;
                            rightRotate(x);
                        }
                        x.parent.color = Color.BLACK;
                        x.parent.parent.color = Color.RED;
                        leftRotate(x.parent.parent);
                    }
                }
            }
            root.color = Color.BLACK;
            return null;
        }

        V remove(K key) {
            Node<K, V> z = findNode(key);
            if (z == null) return null;

            // y is the node that is unlinked from the tree
            Node<K, V> y;
            if (z.left == null || z.right == null) {
                y = z;
            } else {
                y = z.successor();
            }

            // x is the child of y, which may be null
            Node<K, V> x;
            if (y.left != null) {
                x = y.left;
            } else {
                x = y.right;
            }

            Node<K, V> xParent;
            if (x != null) {
                x.parent = y.parent;
                xParent = x.parent;
            } else {
                xParent = y.parent;
            }
            if (y.parent == null) {
                root = x;
            } else {
                if (y == y.parent.left) {
                    y.parent.left = x;
                } else {
                    y.parent.right = x;
                }
            }

            if (y != z) {
                if (y.color == Color.BLACK) removeFixup(x, xParent);
                y.parent = z.parent;
                y.color = z.color;
                y.left = z.left;
                y.right = z.right;
                if (z.left != null) z.left.parent = y;
                if (z.right != null) z.right.parent = y;
                if (z.parent != null) {
                    if (z.parent.left == z) {
                        z.parent.left = y;
                    } else {
                        z.parent.right = y;
                    }
                } else {
                    root = y;
                }
            } else if (y.color == Color.BLACK) {
                removeFixup(x, xParent);
            }
            return z.value;
        }

        V get(K key) {
            Node<K, V> node = findNode(key);
            if (node == null) return null;
            return node.value;
        }

        void forEach(Consumer<Entry<K, V>> fn) {
            if (root == null) return;
            Node<K, V> current = treeMinimum(root);
            while (current != null) {
                fn.accept(new Entry<>(current.key, current.value));
                current = current.successor();
            }
        }

        Node<K, V> findNode(K key) {
            Node<K, V> current = root;
            while (current != null) {
                int comparison = key.compareTo(current.key);
                if (comparison == 0) return current;
                if (comparison < 0) {
                    current = current.left;
                } else {
                    current = current.right;
                }
            }
            return null;
        }

        InsertResult<K, V> treeInsert(K key, V value) {
            Node<K, V> y = null;
            Node<K, V> x = root;
            while (x != null) {
                y = x;
                int comparison = key.compareTo(x.key);
                if (comparison < 0) {
                    x = x.left;
                } else if (comparison > 0) {
                    x = x.right;
                } else {
                    V oldValue = x.value;
                    x.value = value;
                    return new InsertResult<>(false, null, oldValue);
                }
            }
            Node<K, V> z = new Node<>(key, value);
            z.parent = y;
            if (y == null) {
                root = z;
            } else {
                if (key.compareTo(y.key) < 0) {
                    y.left = z;
                } else {
                    y.right = z;
                }
            }
            return new InsertResult<>(true, z, null);
        }

        Node<K, V> leftRotate(Node<K, V> x) {
            Node<K, V> y = x.right;
            x.right = y.left;
            if (y.left != null) y.left.parent = x;
            y.parent = x.parent;
            if (x.parent == null) {
                root = y;
            } else {
                if (x == x.parent.left) {
                    x.parent.left = y;
                } else {
                    x.parent.right = y;
                }
            }
            y.left = x;
            x.parent = y;
            return y;
        }

        Node<K, V> rightRotate(Node<K, V> y) {
            Node<K, V> x = y.left;
            y.left = x.right;
            if (x.right != null) x.right.parent = y;
            x.parent = y.parent;
            if (y.parent == null) {
                root = x;
            } else {
                if (y == y.parent.left) {
                    y.parent.left = x;
                } else {
                    y.parent.right = x;
                }
            }
            x.right = y;
            y.parent = x;
            return x;
        }

        void removeFixup(Node<K, V> x, Node<K, V> xParent) {
            while (x != root && (x == null || x.color == Color.BLACK)) {
                if (x == xParent.left) {
                    // w cannot be null here: that follows from the properties of the tree
                    Node<K, V> w = xParent.right;
                    if (w.color == Color.RED) {
                        w.color = Color.BLACK;
                        xParent.color = Color.RED;
                        leftRotate(xParent);
                        w = xParent.right;
                    }
                    if ((w.left == null || w.left.color == Color.BLACK)
                            && (w.right == null || w.right.color == Color.BLACK)) {
                        w.color = Color.RED;
                        x = xParent;
                        xParent = x.parent;
                    } else {
                        if (w.right == null || w.right.color == Color.BLACK) {
                            w.left.color = Color.BLACK;
                            w.color = Color.RED;
                            rightRotate(w);
                            w = xParent.right;
                        }
                        w.color = xParent.color;
                        xParent.color = Color.BLACK;
                        if (w.right != null) w.right.color = Color.BLACK;
                        leftRotate(xParent);
                        x = root;
                        xParent = x.parent;
                    }
                } else {
                    Node<K, V> w = xParent.left;
                    if (w.color == Color.RED) {
                        w.color = Color.BLACK;
                        xParent.color = Color.RED;
                        rightRotate(xParent);
                        w = xParent.left;
                    }
                    if ((w.right == null || w.right.color == Color.BLACK)
                            && (w.left == null || w.left.color == Color.BLACK)) {
                        w.color = Color.RED;
                        x = xParent;
                        xParent = x.parent;
                    } else {
                        if (w.left == null || w.left.color == Color.BLACK) {
                            w.right.color = Color.BLACK;
                            w.color = Color.RED;
                            leftRotate(w);
                            w = xParent.left;
                        }
                        w.color = xParent.color;
                        xParent.color = Color.BLACK;
                        if (w.left != null) w.left.color = Color.BLACK;
                        rightRotate(xParent);
                        x = root;
                        xParent = x.parent;
                    }
                }
            }
            if (x != null) x.color = Color.BLACK;
        }
    }

    // ---------------------------------------------------------------- vectors, aircraft, motions

    static int compareNumbers(double a, double b) {
        if (a == b) return 0;
        if (a < b) return -1;
        if (a > b) return 1;
        // the rest is for a number that is not a number
        if (a == a) return 1;
        return -1;
    }

    static final class Vector2D implements Comparable<Vector2D> {
        final double x;
        final double y;

        Vector2D(double x, double y) {
            this.x = x;
            this.y = y;
        }

        Vector2D plus(Vector2D other) { return new Vector2D(x + other.x, y + other.y); }

        Vector2D minus(Vector2D other) { return new Vector2D(x - other.x, y - other.y); }

        @Override
        public int compareTo(Vector2D other) {
            int result = compareNumbers(x, other.x);
            if (result != 0) return result;
            return compareNumbers(y, other.y);
        }
    }

    static final class Vector3D {
        final double x;
        final double y;
        final double z;

        Vector3D(double x, double y, double z) {
            this.x = x;
            this.y = y;
            this.z = z;
        }

        Vector3D plus(Vector3D other) { return new Vector3D(x + other.x, y + other.y, z + other.z); }

        Vector3D minus(Vector3D other) { return new Vector3D(x - other.x, y - other.y, z - other.z); }

        double dot(Vector3D other) { return x * other.x + y * other.y + z * other.z; }

        double squaredMagnitude() { return this.dot(this); }

        double magnitude() { return Math.sqrt(squaredMagnitude()); }

        Vector3D times(double amount) { return new Vector3D(x * amount, y * amount, z * amount); }
    }

    static final class CallSign implements Comparable<CallSign> {
        final int value;

        CallSign(int value) { this.value = value; }

        @Override
        public int compareTo(CallSign other) {
            return (value == other.value) ? 0 : ((value < other.value) ? -1 : 1);
        }
    }

    static final class Aircraft {
        final CallSign callsign;
        final Vector3D position;

        Aircraft(CallSign callsign, Vector3D position) {
            this.callsign = callsign;
            this.position = position;
        }
    }

    static final class Collision {
        final CallSign aircraftA;
        final CallSign aircraftB;
        final Vector3D position;

        Collision(CallSign aircraftA, CallSign aircraftB, Vector3D position) {
            this.aircraftA = aircraftA;
            this.aircraftB = aircraftB;
            this.position = position;
        }
    }

    static final class Motion {
        final CallSign callsign;
        final Vector3D posOne;
        final Vector3D posTwo;

        Motion(CallSign callsign, Vector3D posOne, Vector3D posTwo) {
            this.callsign = callsign;
            this.posOne = posOne;
            this.posTwo = posTwo;
        }

        Vector3D delta() { return posTwo.minus(posOne); }

        Vector3D findIntersection(Motion other) {
            Vector3D init1 = this.posOne;
            Vector3D init2 = other.posOne;
            Vector3D vec1 = this.delta();
            Vector3D vec2 = other.delta();
            double radius = PROXIMITY_RADIUS;

            // not a test of two lines in space: the aircraft move, so the time matters too
            double a = vec2.minus(vec1).squaredMagnitude();

            if (a != 0.0) {
                double b = 2.0 * init1.minus(init2).dot(vec1.minus(vec2));
                double c = -radius * radius + init2.minus(init1).squaredMagnitude();
                double discr = b * b - 4.0 * a * c;
                if (discr < 0.0) return null;

                double v1 = (-b - Math.sqrt(discr)) / (2.0 * a);
                double v2 = (-b + Math.sqrt(discr)) / (2.0 * a);

                if (v1 <= v2 && ((v1 <= 1.0 && 1.0 <= v2) || (v1 <= 0.0 && 0.0 <= v2) || (0.0 <= v1 && v2 <= 1.0))) {
                    // a good "time" at which to report the collision
                    double v;
                    if (v1 <= 0.0) {
                        v = 0.0;
                    } else {
                        v = v1;
                    }
                    Vector3D result1 = init1.plus(vec1.times(v));
                    Vector3D result2 = init2.plus(vec2.times(v));
                    Vector3D result = result1.plus(result2).times(0.5);
                    if (result.x >= MIN_X && result.x <= MAX_X && result.y >= MIN_Y && result.y <= MAX_Y
                            && result.z >= MIN_Z && result.z <= MAX_Z) {
                        return result;
                    }
                }
                return null;
            }

            // the two move the same way: they collide when they are close
            double dist = init2.minus(init1).magnitude();
            if (dist <= radius) return init1.plus(init2).times(0.5);
            return null;
        }
    }

    // ---------------------------------------------------------------- the detector

    static final Vector2D HORIZONTAL = new Vector2D(GOOD_VOXEL_SIZE, 0.0);
    static final Vector2D VERTICAL = new Vector2D(0.0, GOOD_VOXEL_SIZE);

    static boolean isInVoxel(Vector2D voxel, Motion motion) {
        if (voxel.x > MAX_X || voxel.x < MIN_X || voxel.y > MAX_Y || voxel.y < MIN_Y) return false;

        Vector3D init = motion.posOne;
        Vector3D fin = motion.posTwo;

        double v_s = GOOD_VOXEL_SIZE;
        double r = PROXIMITY_RADIUS / 2.0;

        double v_x = voxel.x;
        double x0 = init.x;
        double xv = fin.x - init.x;

        double v_y = voxel.y;
        double y0 = init.y;
        double yv = fin.y - init.y;

        double low_x = (v_x - r - x0) / xv;
        double high_x = (v_x + v_s + r - x0) / xv;
        if (xv < 0.0) {
            double tmp = low_x;
            low_x = high_x;
            high_x = tmp;
        }

        double low_y = (v_y - r - y0) / yv;
        double high_y = (v_y + v_s + r - y0) / yv;
        if (yv < 0.0) {
            double tmp = low_y;
            low_y = high_y;
            high_y = tmp;
        }

        return (((xv == 0.0 && v_x <= x0 + r && x0 - r <= v_x + v_s)
                    || (low_x <= 1.0 && 1.0 <= high_x) || (low_x <= 0.0 && 0.0 <= high_x)
                    || (0.0 <= low_x && high_x <= 1.0))
                && ((yv == 0.0 && v_y <= y0 + r && y0 - r <= v_y + v_s)
                    || (low_y <= 1.0 && 1.0 <= high_y) || (low_y <= 0.0 && 0.0 <= high_y)
                    || (0.0 <= low_y && high_y <= 1.0))
                && (xv == 0.0 || yv == 0.0
                    || (low_y <= high_x && high_x <= high_y)
                    || (low_y <= low_x && low_x <= high_y)
                    || (low_x <= low_y && high_y <= high_x)));
    }

    static void putIntoMap(RedBlackTree<Vector2D, ArrayList<Motion>> voxelMap, Vector2D voxel, Motion motion) {
        ArrayList<Motion> array = voxelMap.get(voxel);
        if (array == null) {
            array = new ArrayList<>();
            voxelMap.put(voxel, array);
        }
        array.add(motion);
    }

    static void recurse(RedBlackTree<Vector2D, ArrayList<Motion>> voxelMap, RedBlackTree<Vector2D, Boolean> seen,
                        Vector2D nextVoxel, Motion motion) {
        if (!isInVoxel(nextVoxel, motion)) return;
        if (seen.put(nextVoxel, true) != null) return;

        putIntoMap(voxelMap, nextVoxel, motion);

        recurse(voxelMap, seen, nextVoxel.minus(HORIZONTAL), motion);
        recurse(voxelMap, seen, nextVoxel.plus(HORIZONTAL), motion);
        recurse(voxelMap, seen, nextVoxel.minus(VERTICAL), motion);
        recurse(voxelMap, seen, nextVoxel.plus(VERTICAL), motion);
        recurse(voxelMap, seen, nextVoxel.minus(HORIZONTAL).minus(VERTICAL), motion);
        recurse(voxelMap, seen, nextVoxel.minus(HORIZONTAL).plus(VERTICAL), motion);
        recurse(voxelMap, seen, nextVoxel.plus(HORIZONTAL).minus(VERTICAL), motion);
        recurse(voxelMap, seen, nextVoxel.plus(HORIZONTAL).plus(VERTICAL), motion);
    }

    static Vector2D voxelHash(Vector3D position) {
        int xDiv = (int) (position.x / GOOD_VOXEL_SIZE);
        int yDiv = (int) (position.y / GOOD_VOXEL_SIZE);

        double x = GOOD_VOXEL_SIZE * xDiv;
        double y = GOOD_VOXEL_SIZE * yDiv;

        if (position.x < 0.0) x -= GOOD_VOXEL_SIZE;
        if (position.y < 0.0) y -= GOOD_VOXEL_SIZE;

        return new Vector2D(x, y);
    }

    static void drawMotionOnVoxelMap(RedBlackTree<Vector2D, ArrayList<Motion>> voxelMap, Motion motion) {
        RedBlackTree<Vector2D, Boolean> seen = new RedBlackTree<>();
        recurse(voxelMap, seen, voxelHash(motion.posOne), motion);
    }

    static ArrayList<ArrayList<Motion>> reduceCollisionSet(ArrayList<Motion> motions) {
        RedBlackTree<Vector2D, ArrayList<Motion>> voxelMap = new RedBlackTree<>();
        for (int i = 0; i < motions.size(); i++) drawMotionOnVoxelMap(voxelMap, motions.get(i));

        ArrayList<ArrayList<Motion>> result = new ArrayList<>();
        voxelMap.forEach(e -> {
            if (e.value.size() > 1) result.add(e.value);
        });
        return result;
    }

    static final class CollisionDetector {
        final RedBlackTree<CallSign, Vector3D> state = new RedBlackTree<>();

        ArrayList<Collision> handleNewFrame(ArrayList<Aircraft> frame) {
            ArrayList<Motion> motions = new ArrayList<>();
            RedBlackTree<CallSign, Boolean> seen = new RedBlackTree<>();

            for (int i = 0; i < frame.size(); i++) {
                Aircraft aircraft = frame.get(i);
                Vector3D oldPosition = state.put(aircraft.callsign, aircraft.position);
                Vector3D newPosition = aircraft.position;
                seen.put(aircraft.callsign, true);

                if (oldPosition == null) {
                    // an aircraft that is new is taken as standing still
                    oldPosition = newPosition;
                }
                motions.add(new Motion(aircraft.callsign, oldPosition, newPosition));
            }

            // the aircraft that are no longer there
            ArrayList<CallSign> toRemove = new ArrayList<>();
            state.forEach(e -> {
                if (seen.get(e.key) == null) toRemove.add(e.key);
            });
            for (int i = 0; i < toRemove.size(); i++) state.remove(toRemove.get(i));

            ArrayList<ArrayList<Motion>> allReduced = reduceCollisionSet(motions);
            ArrayList<Collision> collisions = new ArrayList<>();
            for (int k = 0; k < allReduced.size(); k++) {
                ArrayList<Motion> reduced = allReduced.get(k);
                for (int i = 0; i < reduced.size(); i++) {
                    Motion motion1 = reduced.get(i);
                    for (int j = i + 1; j < reduced.size(); j++) {
                        Motion motion2 = reduced.get(j);
                        Vector3D collision = motion1.findIntersection(motion2);
                        if (collision != null) {
                            collisions.add(new Collision(motion1.callsign, motion2.callsign, collision));
                        }
                    }
                }
            }
            return collisions;
        }
    }

    // ---------------------------------------------------------------- the simulator

    static final class Simulator {
        final ArrayList<CallSign> aircraft = new ArrayList<>();

        Simulator(int numAircraft) {
            for (int i = 0; i < numAircraft; i++) aircraft.add(new CallSign(i));
        }

        ArrayList<Aircraft> simulate(double time) {
            ArrayList<Aircraft> frame = new ArrayList<>();
            for (int i = 0; i < aircraft.size(); i += 2) {
                frame.add(new Aircraft(aircraft.get(i),
                    new Vector3D(time, Math.cos(time) * 2.0 + i * 3.0, 10.0)));
                frame.add(new Aircraft(aircraft.get(i + 1),
                    new Vector3D(time, Math.sin(time) * 2.0 + i * 3.0, 10.0)));
            }
            return frame;
        }
    }

    static long oneRound() {
        Simulator simulator = new Simulator(AIRCRAFT);
        CollisionDetector detector = new CollisionDetector();
        long actualCollisions = 0;
        for (int i = 0; i < FRAMES; i++) {
            double time = i / 10.0;
            ArrayList<Collision> collisions = detector.handleNewFrame(simulator.simulate(time));
            actualCollisions += collisions.size();
        }
        return actualCollisions;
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
