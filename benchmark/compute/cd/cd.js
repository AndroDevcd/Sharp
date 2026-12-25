// cd (Are We Fast Yet, from CDx): collision detection of aircraft. A simulator gives, for each of 400 frames, the
// positions of 1000 aircraft; the detector keeps every aircraft's last position in a red-black tree, makes a
// motion of each, draws the motions on a map of voxels (a red-black tree from voxel to the motions in it) and
// checks the motions that share a voxel pair by pair. The result is the number of collisions found in all frames.
'use strict';
const AIRCRAFT = 1000;
const FRAMES = 400;

const MIN_X = 0.0;
const MIN_Y = 0.0;
const MAX_X = 1000.0;
const MAX_Y = 1000.0;
const MIN_Z = 0.0;
const MAX_Z = 10.0;
const PROXIMITY_RADIUS = 1.0;
const GOOD_VOXEL_SIZE = PROXIMITY_RADIUS * 2.0;

// ---------------------------------------------------------------- the red-black tree

const RED = 0;
const BLACK = 1;

class Node {
    constructor(key, value) {
        this.key = key;
        this.value = value;
        this.left = null;
        this.right = null;
        this.parent = null;
        this.color = RED;
    }

    successor() {
        let x = this;
        if (x.right !== null) return treeMinimum(x.right);
        let y = x.parent;
        while (y !== null && x === y.right) {
            x = y;
            y = y.parent;
        }
        return y;
    }
}

function treeMinimum(x) {
    let current = x;
    while (current.left !== null) current = current.left;
    return current;
}

class Entry {
    constructor(key, value) {
        this.key = key;
        this.value = value;
    }
}

class InsertResult {
    constructor(isNewEntry, newNode, oldValue) {
        this.isNewEntry = isNewEntry;
        this.newNode = newNode;
        this.oldValue = oldValue;
    }
}

class RedBlackTree {
    constructor() {
        this.root = null;
    }

    put(key, value) {
        const insertion = this.treeInsert(key, value);
        if (!insertion.isNewEntry) return insertion.oldValue;
        let x = insertion.newNode;

        while (x !== this.root && x.parent.color === RED) {
            if (x.parent === x.parent.parent.left) {
                const y = x.parent.parent.right;
                if (y !== null && y.color === RED) {
                    x.parent.color = BLACK;
                    y.color = BLACK;
                    x.parent.parent.color = RED;
                    x = x.parent.parent;
                } else {
                    if (x === x.parent.right) {
                        x = x.parent;
                        this.leftRotate(x);
                    }
                    x.parent.color = BLACK;
                    x.parent.parent.color = RED;
                    this.rightRotate(x.parent.parent);
                }
            } else {
                const y = x.parent.parent.left;
                if (y !== null && y.color === RED) {
                    x.parent.color = BLACK;
                    y.color = BLACK;
                    x.parent.parent.color = RED;
                    x = x.parent.parent;
                } else {
                    if (x === x.parent.left) {
                        x = x.parent;
                        this.rightRotate(x);
                    }
                    x.parent.color = BLACK;
                    x.parent.parent.color = RED;
                    this.leftRotate(x.parent.parent);
                }
            }
        }
        this.root.color = BLACK;
        return null;
    }

    remove(key) {
        const z = this.findNode(key);
        if (z === null) return null;

        // y is the node that is unlinked from the tree
        let y;
        if (z.left === null || z.right === null) {
            y = z;
        } else {
            y = z.successor();
        }

        // x is the child of y, which may be null
        let x;
        if (y.left !== null) {
            x = y.left;
        } else {
            x = y.right;
        }

        let xParent;
        if (x !== null) {
            x.parent = y.parent;
            xParent = x.parent;
        } else {
            xParent = y.parent;
        }
        if (y.parent === null) {
            this.root = x;
        } else {
            if (y === y.parent.left) {
                y.parent.left = x;
            } else {
                y.parent.right = x;
            }
        }

        if (y !== z) {
            if (y.color === BLACK) this.removeFixup(x, xParent);
            y.parent = z.parent;
            y.color = z.color;
            y.left = z.left;
            y.right = z.right;
            if (z.left !== null) z.left.parent = y;
            if (z.right !== null) z.right.parent = y;
            if (z.parent !== null) {
                if (z.parent.left === z) {
                    z.parent.left = y;
                } else {
                    z.parent.right = y;
                }
            } else {
                this.root = y;
            }
        } else if (y.color === BLACK) {
            this.removeFixup(x, xParent);
        }
        return z.value;
    }

    get(key) {
        const node = this.findNode(key);
        if (node === null) return null;
        return node.value;
    }

    forEach(fn) {
        if (this.root === null) return;
        let current = treeMinimum(this.root);
        while (current !== null) {
            fn(new Entry(current.key, current.value));
            current = current.successor();
        }
    }

    findNode(key) {
        let current = this.root;
        while (current !== null) {
            const comparison = key.compareTo(current.key);
            if (comparison === 0) return current;
            if (comparison < 0) {
                current = current.left;
            } else {
                current = current.right;
            }
        }
        return null;
    }

    treeInsert(key, value) {
        let y = null;
        let x = this.root;
        while (x !== null) {
            y = x;
            const comparison = key.compareTo(x.key);
            if (comparison < 0) {
                x = x.left;
            } else if (comparison > 0) {
                x = x.right;
            } else {
                const oldValue = x.value;
                x.value = value;
                return new InsertResult(false, null, oldValue);
            }
        }
        const z = new Node(key, value);
        z.parent = y;
        if (y === null) {
            this.root = z;
        } else {
            if (key.compareTo(y.key) < 0) {
                y.left = z;
            } else {
                y.right = z;
            }
        }
        return new InsertResult(true, z, null);
    }

    leftRotate(x) {
        const y = x.right;
        x.right = y.left;
        if (y.left !== null) y.left.parent = x;
        y.parent = x.parent;
        if (x.parent === null) {
            this.root = y;
        } else {
            if (x === x.parent.left) {
                x.parent.left = y;
            } else {
                x.parent.right = y;
            }
        }
        y.left = x;
        x.parent = y;
        return y;
    }

    rightRotate(y) {
        const x = y.left;
        y.left = x.right;
        if (x.right !== null) x.right.parent = y;
        x.parent = y.parent;
        if (y.parent === null) {
            this.root = x;
        } else {
            if (y === y.parent.left) {
                y.parent.left = x;
            } else {
                y.parent.right = x;
            }
        }
        x.right = y;
        y.parent = x;
        return x;
    }

    removeFixup(x, xParent) {
        while (x !== this.root && (x === null || x.color === BLACK)) {
            if (x === xParent.left) {
                // w cannot be null here: that follows from the properties of the tree
                let w = xParent.right;
                if (w.color === RED) {
                    w.color = BLACK;
                    xParent.color = RED;
                    this.leftRotate(xParent);
                    w = xParent.right;
                }
                if ((w.left === null || w.left.color === BLACK)
                        && (w.right === null || w.right.color === BLACK)) {
                    w.color = RED;
                    x = xParent;
                    xParent = x.parent;
                } else {
                    if (w.right === null || w.right.color === BLACK) {
                        w.left.color = BLACK;
                        w.color = RED;
                        this.rightRotate(w);
                        w = xParent.right;
                    }
                    w.color = xParent.color;
                    xParent.color = BLACK;
                    if (w.right !== null) w.right.color = BLACK;
                    this.leftRotate(xParent);
                    x = this.root;
                    xParent = x.parent;
                }
            } else {
                let w = xParent.left;
                if (w.color === RED) {
                    w.color = BLACK;
                    xParent.color = RED;
                    this.rightRotate(xParent);
                    w = xParent.left;
                }
                if ((w.right === null || w.right.color === BLACK)
                        && (w.left === null || w.left.color === BLACK)) {
                    w.color = RED;
                    x = xParent;
                    xParent = x.parent;
                } else {
                    if (w.left === null || w.left.color === BLACK) {
                        w.right.color = BLACK;
                        w.color = RED;
                        this.leftRotate(w);
                        w = xParent.left;
                    }
                    w.color = xParent.color;
                    xParent.color = BLACK;
                    if (w.left !== null) w.left.color = BLACK;
                    this.rightRotate(xParent);
                    x = this.root;
                    xParent = x.parent;
                }
            }
        }
        if (x !== null) x.color = BLACK;
    }
}

// ---------------------------------------------------------------- vectors, aircraft, motions

function compareNumbers(a, b) {
    if (a === b) return 0;
    if (a < b) return -1;
    if (a > b) return 1;
    // the rest is for a number that is not a number
    if (a === a) return 1;
    return -1;
}

class Vector2D {
    constructor(x, y) {
        this.x = x;
        this.y = y;
    }

    plus(other) { return new Vector2D(this.x + other.x, this.y + other.y); }

    minus(other) { return new Vector2D(this.x - other.x, this.y - other.y); }

    compareTo(other) {
        const result = compareNumbers(this.x, other.x);
        if (result !== 0) return result;
        return compareNumbers(this.y, other.y);
    }
}

class Vector3D {
    constructor(x, y, z) {
        this.x = x;
        this.y = y;
        this.z = z;
    }

    plus(other) { return new Vector3D(this.x + other.x, this.y + other.y, this.z + other.z); }

    minus(other) { return new Vector3D(this.x - other.x, this.y - other.y, this.z - other.z); }

    dot(other) { return this.x * other.x + this.y * other.y + this.z * other.z; }

    squaredMagnitude() { return this.dot(this); }

    magnitude() { return Math.sqrt(this.squaredMagnitude()); }

    times(amount) { return new Vector3D(this.x * amount, this.y * amount, this.z * amount); }
}

class CallSign {
    constructor(value) {
        this.value = value;
    }

    compareTo(other) {
        return (this.value === other.value) ? 0 : ((this.value < other.value) ? -1 : 1);
    }
}

class Aircraft {
    constructor(callsign, position) {
        this.callsign = callsign;
        this.position = position;
    }
}

class Collision {
    constructor(aircraftA, aircraftB, position) {
        this.aircraftA = aircraftA;
        this.aircraftB = aircraftB;
        this.position = position;
    }
}

class Motion {
    constructor(callsign, posOne, posTwo) {
        this.callsign = callsign;
        this.posOne = posOne;
        this.posTwo = posTwo;
    }

    delta() { return this.posTwo.minus(this.posOne); }

    findIntersection(other) {
        const init1 = this.posOne;
        const init2 = other.posOne;
        const vec1 = this.delta();
        const vec2 = other.delta();
        const radius = PROXIMITY_RADIUS;

        // not a test of two lines in space: the aircraft move, so the time matters too
        const a = vec2.minus(vec1).squaredMagnitude();

        if (a !== 0.0) {
            const b = 2.0 * init1.minus(init2).dot(vec1.minus(vec2));
            const c = -radius * radius + init2.minus(init1).squaredMagnitude();
            const discr = b * b - 4.0 * a * c;
            if (discr < 0.0) return null;

            const v1 = (-b - Math.sqrt(discr)) / (2.0 * a);
            const v2 = (-b + Math.sqrt(discr)) / (2.0 * a);

            if (v1 <= v2 && ((v1 <= 1.0 && 1.0 <= v2) || (v1 <= 0.0 && 0.0 <= v2) || (0.0 <= v1 && v2 <= 1.0))) {
                // a good "time" at which to report the collision
                let v;
                if (v1 <= 0.0) {
                    v = 0.0;
                } else {
                    v = v1;
                }
                const result1 = init1.plus(vec1.times(v));
                const result2 = init2.plus(vec2.times(v));
                const result = result1.plus(result2).times(0.5);
                if (result.x >= MIN_X && result.x <= MAX_X && result.y >= MIN_Y && result.y <= MAX_Y
                        && result.z >= MIN_Z && result.z <= MAX_Z) {
                    return result;
                }
            }
            return null;
        }

        // the two move the same way: they collide when they are close
        const dist = init2.minus(init1).magnitude();
        if (dist <= radius) return init1.plus(init2).times(0.5);
        return null;
    }
}

// ---------------------------------------------------------------- the detector

const HORIZONTAL = new Vector2D(GOOD_VOXEL_SIZE, 0.0);
const VERTICAL = new Vector2D(0.0, GOOD_VOXEL_SIZE);

function isInVoxel(voxel, motion) {
    if (voxel.x > MAX_X || voxel.x < MIN_X || voxel.y > MAX_Y || voxel.y < MIN_Y) return false;

    const init = motion.posOne;
    const fin = motion.posTwo;

    const v_s = GOOD_VOXEL_SIZE;
    const r = PROXIMITY_RADIUS / 2.0;

    const v_x = voxel.x;
    const x0 = init.x;
    const xv = fin.x - init.x;

    const v_y = voxel.y;
    const y0 = init.y;
    const yv = fin.y - init.y;

    let low_x = (v_x - r - x0) / xv;
    let high_x = (v_x + v_s + r - x0) / xv;
    if (xv < 0.0) {
        const tmp = low_x;
        low_x = high_x;
        high_x = tmp;
    }

    let low_y = (v_y - r - y0) / yv;
    let high_y = (v_y + v_s + r - y0) / yv;
    if (yv < 0.0) {
        const tmp = low_y;
        low_y = high_y;
        high_y = tmp;
    }

    return (((xv === 0.0 && v_x <= x0 + r && x0 - r <= v_x + v_s)
                || (low_x <= 1.0 && 1.0 <= high_x) || (low_x <= 0.0 && 0.0 <= high_x)
                || (0.0 <= low_x && high_x <= 1.0))
            && ((yv === 0.0 && v_y <= y0 + r && y0 - r <= v_y + v_s)
                || (low_y <= 1.0 && 1.0 <= high_y) || (low_y <= 0.0 && 0.0 <= high_y)
                || (0.0 <= low_y && high_y <= 1.0))
            && (xv === 0.0 || yv === 0.0
                || (low_y <= high_x && high_x <= high_y)
                || (low_y <= low_x && low_x <= high_y)
                || (low_x <= low_y && high_y <= high_x)));
}

function putIntoMap(voxelMap, voxel, motion) {
    let array = voxelMap.get(voxel);
    if (array === null) {
        array = [];
        voxelMap.put(voxel, array);
    }
    array.push(motion);
}

function recurse(voxelMap, seen, nextVoxel, motion) {
    if (!isInVoxel(nextVoxel, motion)) return;
    if (seen.put(nextVoxel, true) !== null) return;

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

function voxelHash(position) {
    const xDiv = (position.x / GOOD_VOXEL_SIZE) | 0;
    const yDiv = (position.y / GOOD_VOXEL_SIZE) | 0;

    let x = GOOD_VOXEL_SIZE * xDiv;
    let y = GOOD_VOXEL_SIZE * yDiv;

    if (position.x < 0.0) x -= GOOD_VOXEL_SIZE;
    if (position.y < 0.0) y -= GOOD_VOXEL_SIZE;

    return new Vector2D(x, y);
}

function drawMotionOnVoxelMap(voxelMap, motion) {
    const seen = new RedBlackTree();
    recurse(voxelMap, seen, voxelHash(motion.posOne), motion);
}

function reduceCollisionSet(motions) {
    const voxelMap = new RedBlackTree();
    for (let i = 0; i < motions.length; i++) drawMotionOnVoxelMap(voxelMap, motions[i]);

    const result = [];
    voxelMap.forEach(e => {
        if (e.value.length > 1) result.push(e.value);
    });
    return result;
}

class CollisionDetector {
    constructor() {
        this.state = new RedBlackTree();
    }

    handleNewFrame(frame) {
        const motions = [];
        const seen = new RedBlackTree();

        for (let i = 0; i < frame.length; i++) {
            const aircraft = frame[i];
            let oldPosition = this.state.put(aircraft.callsign, aircraft.position);
            const newPosition = aircraft.position;
            seen.put(aircraft.callsign, true);

            if (oldPosition === null) {
                // an aircraft that is new is taken as standing still
                oldPosition = newPosition;
            }
            motions.push(new Motion(aircraft.callsign, oldPosition, newPosition));
        }

        // the aircraft that are no longer there
        const toRemove = [];
        this.state.forEach(e => {
            if (seen.get(e.key) === null) toRemove.push(e.key);
        });
        for (let i = 0; i < toRemove.length; i++) this.state.remove(toRemove[i]);

        const allReduced = reduceCollisionSet(motions);
        const collisions = [];
        for (let k = 0; k < allReduced.length; k++) {
            const reduced = allReduced[k];
            for (let i = 0; i < reduced.length; i++) {
                const motion1 = reduced[i];
                for (let j = i + 1; j < reduced.length; j++) {
                    const motion2 = reduced[j];
                    const collision = motion1.findIntersection(motion2);
                    if (collision !== null) {
                        collisions.push(new Collision(motion1.callsign, motion2.callsign, collision));
                    }
                }
            }
        }
        return collisions;
    }
}

// ---------------------------------------------------------------- the simulator

class Simulator {
    constructor(numAircraft) {
        this.aircraft = [];
        for (let i = 0; i < numAircraft; i++) this.aircraft.push(new CallSign(i));
    }

    simulate(time) {
        const frame = [];
        for (let i = 0; i < this.aircraft.length; i += 2) {
            frame.push(new Aircraft(this.aircraft[i],
                new Vector3D(time, Math.cos(time) * 2.0 + i * 3.0, 10.0)));
            frame.push(new Aircraft(this.aircraft[i + 1],
                new Vector3D(time, Math.sin(time) * 2.0 + i * 3.0, 10.0)));
        }
        return frame;
    }
}

function oneRound() {
    const simulator = new Simulator(AIRCRAFT);
    const detector = new CollisionDetector();
    let actualCollisions = 0;
    for (let i = 0; i < FRAMES; i++) {
        const time = i / 10.0;
        const collisions = detector.handleNewFrame(simulator.simulate(time));
        actualCollisions += collisions.length;
    }
    return actualCollisions;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
