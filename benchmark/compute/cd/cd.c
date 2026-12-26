// cd (Are We Fast Yet, from CDx): collision detection of aircraft. A simulator gives, for each of 400 frames, the
// positions of 1000 aircraft; the detector keeps every aircraft's last position in a red-black tree, makes a
// motion of each, draws the motions on a map of voxels (a red-black tree from voxel to the motions in it) and
// checks the motions that share a voxel pair by pair. The result is the number of collisions found in all frames.
//
// In C the vectors and call signs are plain structs handed around by value; the tree copies a key into its node
// and keeps a pointer for the value; lists hold pointers to objects made with malloc and freed when a frame is done.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <math.h>
#include <time.h>

#define AIRCRAFT 1000
#define FRAMES 400

#define MIN_X 0.0
#define MIN_Y 0.0
#define MAX_X 1000.0
#define MAX_Y 1000.0
#define MIN_Z 0.0
#define MAX_Z 10.0
#define PROXIMITY_RADIUS 1.0
#define GOOD_VOXEL_SIZE (PROXIMITY_RADIUS * 2.0)

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

// ---------------------------------------------------------------- a list of pointers

typedef struct {
    void **items;
    long long size;
    long long capacity;
} Vector;

static Vector *vector_new(void) {
    Vector *v = malloc(sizeof(Vector));
    v->items = NULL;
    v->size = 0;
    v->capacity = 0;
    return v;
}

static void vector_add(Vector *v, void *item) {
    if (v->size == v->capacity) {
        v->capacity = v->capacity == 0 ? 8 : v->capacity * 2;
        v->items = realloc(v->items, v->capacity * sizeof(void *));
    }
    v->items[v->size++] = item;
}

static void vector_free(Vector *v) {
    free(v->items);
    free(v);
}

static void vector_free_with_items(Vector *v) {
    for (long long i = 0; i < v->size; i++) free(v->items[i]);
    vector_free(v);
}

// ---------------------------------------------------------------- the red-black tree

typedef enum { RED, BLACK } Color;

typedef struct Node {
    void *key;                      // the key's bytes, kept right behind the node
    void *value;
    struct Node *left;
    struct Node *right;
    struct Node *parent;
    Color color;
} Node;

typedef int (*CompareFn)(const void *a, const void *b);

typedef struct {
    Node *root;
    size_t key_size;
    CompareFn compare;
} RedBlackTree;

typedef struct {
    const void *key;
    void *value;
} Entry;

typedef void (*EntryFn)(const Entry *entry, void *context);

typedef struct {
    bool is_new_entry;
    Node *new_node;
    void *old_value;
} InsertResult;

static void tree_init(RedBlackTree *tree, size_t key_size, CompareFn compare) {
    tree->root = NULL;
    tree->key_size = key_size;
    tree->compare = compare;
}

static Node *new_node(RedBlackTree *tree, const void *key, void *value) {
    Node *node = malloc(sizeof(Node) + tree->key_size);
    node->key = node + 1;
    memcpy(node->key, key, tree->key_size);
    node->value = value;
    node->left = NULL;
    node->right = NULL;
    node->parent = NULL;
    node->color = RED;
    return node;
}

static Node *tree_minimum(Node *x) {
    Node *current = x;
    while (current->left != NULL) current = current->left;
    return current;
}

static Node *node_successor(Node *node) {
    Node *x = node;
    if (x->right != NULL) return tree_minimum(x->right);
    Node *y = x->parent;
    while (y != NULL && x == y->right) {
        x = y;
        y = y->parent;
    }
    return y;
}

static Node *left_rotate(RedBlackTree *tree, Node *x) {
    Node *y = x->right;
    x->right = y->left;
    if (y->left != NULL) y->left->parent = x;
    y->parent = x->parent;
    if (x->parent == NULL) {
        tree->root = y;
    } else {
        if (x == x->parent->left) {
            x->parent->left = y;
        } else {
            x->parent->right = y;
        }
    }
    y->left = x;
    x->parent = y;
    return y;
}

static Node *right_rotate(RedBlackTree *tree, Node *y) {
    Node *x = y->left;
    y->left = x->right;
    if (x->right != NULL) x->right->parent = y;
    x->parent = y->parent;
    if (y->parent == NULL) {
        tree->root = x;
    } else {
        if (y == y->parent->left) {
            y->parent->left = x;
        } else {
            y->parent->right = x;
        }
    }
    x->right = y;
    y->parent = x;
    return x;
}

static Node *find_node(RedBlackTree *tree, const void *key) {
    Node *current = tree->root;
    while (current != NULL) {
        int comparison = tree->compare(key, current->key);
        if (comparison == 0) return current;
        if (comparison < 0) {
            current = current->left;
        } else {
            current = current->right;
        }
    }
    return NULL;
}

static InsertResult tree_insert(RedBlackTree *tree, const void *key, void *value) {
    Node *y = NULL;
    Node *x = tree->root;
    while (x != NULL) {
        y = x;
        int comparison = tree->compare(key, x->key);
        if (comparison < 0) {
            x = x->left;
        } else if (comparison > 0) {
            x = x->right;
        } else {
            void *old_value = x->value;
            x->value = value;
            return (InsertResult) { false, NULL, old_value };
        }
    }
    Node *z = new_node(tree, key, value);
    z->parent = y;
    if (y == NULL) {
        tree->root = z;
    } else {
        if (tree->compare(key, y->key) < 0) {
            y->left = z;
        } else {
            y->right = z;
        }
    }
    return (InsertResult) { true, z, NULL };
}

// gives the value the key had before, or NULL
static void *tree_put(RedBlackTree *tree, const void *key, void *value) {
    InsertResult insertion = tree_insert(tree, key, value);
    if (!insertion.is_new_entry) return insertion.old_value;
    Node *x = insertion.new_node;

    while (x != tree->root && x->parent->color == RED) {
        if (x->parent == x->parent->parent->left) {
            Node *y = x->parent->parent->right;
            if (y != NULL && y->color == RED) {
                x->parent->color = BLACK;
                y->color = BLACK;
                x->parent->parent->color = RED;
                x = x->parent->parent;
            } else {
                if (x == x->parent->right) {
                    x = x->parent;
                    left_rotate(tree, x);
                }
                x->parent->color = BLACK;
                x->parent->parent->color = RED;
                right_rotate(tree, x->parent->parent);
            }
        } else {
            Node *y = x->parent->parent->left;
            if (y != NULL && y->color == RED) {
                x->parent->color = BLACK;
                y->color = BLACK;
                x->parent->parent->color = RED;
                x = x->parent->parent;
            } else {
                if (x == x->parent->left) {
                    x = x->parent;
                    right_rotate(tree, x);
                }
                x->parent->color = BLACK;
                x->parent->parent->color = RED;
                left_rotate(tree, x->parent->parent);
            }
        }
    }
    tree->root->color = BLACK;
    return NULL;
}

static void remove_fixup(RedBlackTree *tree, Node *x, Node *x_parent) {
    while (x != tree->root && (x == NULL || x->color == BLACK)) {
        if (x == x_parent->left) {
            // w cannot be null here: that follows from the properties of the tree
            Node *w = x_parent->right;
            if (w->color == RED) {
                w->color = BLACK;
                x_parent->color = RED;
                left_rotate(tree, x_parent);
                w = x_parent->right;
            }
            if ((w->left == NULL || w->left->color == BLACK)
                    && (w->right == NULL || w->right->color == BLACK)) {
                w->color = RED;
                x = x_parent;
                x_parent = x->parent;
            } else {
                if (w->right == NULL || w->right->color == BLACK) {
                    w->left->color = BLACK;
                    w->color = RED;
                    right_rotate(tree, w);
                    w = x_parent->right;
                }
                w->color = x_parent->color;
                x_parent->color = BLACK;
                if (w->right != NULL) w->right->color = BLACK;
                left_rotate(tree, x_parent);
                x = tree->root;
                x_parent = x->parent;
            }
        } else {
            Node *w = x_parent->left;
            if (w->color == RED) {
                w->color = BLACK;
                x_parent->color = RED;
                right_rotate(tree, x_parent);
                w = x_parent->left;
            }
            if ((w->right == NULL || w->right->color == BLACK)
                    && (w->left == NULL || w->left->color == BLACK)) {
                w->color = RED;
                x = x_parent;
                x_parent = x->parent;
            } else {
                if (w->left == NULL || w->left->color == BLACK) {
                    w->right->color = BLACK;
                    w->color = RED;
                    left_rotate(tree, w);
                    w = x_parent->left;
                }
                w->color = x_parent->color;
                x_parent->color = BLACK;
                if (w->left != NULL) w->left->color = BLACK;
                right_rotate(tree, x_parent);
                x = tree->root;
                x_parent = x->parent;
            }
        }
    }
    if (x != NULL) x->color = BLACK;
}

// gives the value the key had, or NULL
static void *tree_remove(RedBlackTree *tree, const void *key) {
    Node *z = find_node(tree, key);
    if (z == NULL) return NULL;

    // y is the node that is unlinked from the tree
    Node *y;
    if (z->left == NULL || z->right == NULL) {
        y = z;
    } else {
        y = node_successor(z);
    }

    // x is the child of y, which may be null
    Node *x;
    if (y->left != NULL) {
        x = y->left;
    } else {
        x = y->right;
    }

    Node *x_parent;
    if (x != NULL) {
        x->parent = y->parent;
        x_parent = x->parent;
    } else {
        x_parent = y->parent;
    }
    if (y->parent == NULL) {
        tree->root = x;
    } else {
        if (y == y->parent->left) {
            y->parent->left = x;
        } else {
            y->parent->right = x;
        }
    }

    if (y != z) {
        if (y->color == BLACK) remove_fixup(tree, x, x_parent);
        y->parent = z->parent;
        y->color = z->color;
        y->left = z->left;
        y->right = z->right;
        if (z->left != NULL) z->left->parent = y;
        if (z->right != NULL) z->right->parent = y;
        if (z->parent != NULL) {
            if (z->parent->left == z) {
                z->parent->left = y;
            } else {
                z->parent->right = y;
            }
        } else {
            tree->root = y;
        }
    } else if (y->color == BLACK) {
        remove_fixup(tree, x, x_parent);
    }
    void *value = z->value;
    free(z);
    return value;
}

static void *tree_get(RedBlackTree *tree, const void *key) {
    Node *node = find_node(tree, key);
    if (node == NULL) return NULL;
    return node->value;
}

static void tree_for_each(RedBlackTree *tree, EntryFn fn, void *context) {
    if (tree->root == NULL) return;
    Node *current = tree_minimum(tree->root);
    while (current != NULL) {
        Entry entry = { current->key, current->value };
        fn(&entry, context);
        current = node_successor(current);
    }
}

static void free_nodes(Node *node) {
    if (node == NULL) return;
    free_nodes(node->left);
    free_nodes(node->right);
    free(node);
}

static void tree_destroy(RedBlackTree *tree) {
    free_nodes(tree->root);
    tree->root = NULL;
}

// ---------------------------------------------------------------- vectors, aircraft, motions

static int compare_numbers(double a, double b) {
    if (a == b) return 0;
    if (a < b) return -1;
    if (a > b) return 1;
    // the rest is for a number that is not a number
    if (a == a) return 1;
    return -1;
}

typedef struct {
    double x;
    double y;
} Vector2D;

static Vector2D v2_plus(Vector2D a, Vector2D b) { return (Vector2D) { a.x + b.x, a.y + b.y }; }

static Vector2D v2_minus(Vector2D a, Vector2D b) { return (Vector2D) { a.x - b.x, a.y - b.y }; }

static int v2_compare(const void *a, const void *b) {
    const Vector2D *one = a;
    const Vector2D *other = b;
    int result = compare_numbers(one->x, other->x);
    if (result != 0) return result;
    return compare_numbers(one->y, other->y);
}

typedef struct {
    double x;
    double y;
    double z;
} Vector3D;

static Vector3D v3_plus(Vector3D a, Vector3D b) { return (Vector3D) { a.x + b.x, a.y + b.y, a.z + b.z }; }

static Vector3D v3_minus(Vector3D a, Vector3D b) { return (Vector3D) { a.x - b.x, a.y - b.y, a.z - b.z }; }

static double v3_dot(Vector3D a, Vector3D b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

static double v3_squared_magnitude(Vector3D a) { return v3_dot(a, a); }

static double v3_magnitude(Vector3D a) { return sqrt(v3_squared_magnitude(a)); }

static Vector3D v3_times(Vector3D a, double amount) { return (Vector3D) { a.x * amount, a.y * amount, a.z * amount }; }

typedef struct {
    int value;
} CallSign;

static int call_sign_compare(const void *a, const void *b) {
    const CallSign *one = a;
    const CallSign *other = b;
    return (one->value == other->value) ? 0 : ((one->value < other->value) ? -1 : 1);
}

typedef struct {
    CallSign callsign;
    Vector3D position;
} Aircraft;

static Aircraft *new_aircraft(CallSign callsign, Vector3D position) {
    Aircraft *made = malloc(sizeof(Aircraft));
    made->callsign = callsign;
    made->position = position;
    return made;
}

typedef struct {
    CallSign aircraft_a;
    CallSign aircraft_b;
    Vector3D position;
} Collision;

static Collision *new_collision(CallSign aircraft_a, CallSign aircraft_b, Vector3D position) {
    Collision *made = malloc(sizeof(Collision));
    made->aircraft_a = aircraft_a;
    made->aircraft_b = aircraft_b;
    made->position = position;
    return made;
}

typedef struct {
    CallSign callsign;
    Vector3D pos_one;
    Vector3D pos_two;
} Motion;

static Motion *new_motion(CallSign callsign, Vector3D pos_one, Vector3D pos_two) {
    Motion *made = malloc(sizeof(Motion));
    made->callsign = callsign;
    made->pos_one = pos_one;
    made->pos_two = pos_two;
    return made;
}

static Vector3D motion_delta(const Motion *motion) { return v3_minus(motion->pos_two, motion->pos_one); }

// true when the two collide; the place is then written to *where
static bool find_intersection(const Motion *self, const Motion *other, Vector3D *where) {
    Vector3D init1 = self->pos_one;
    Vector3D init2 = other->pos_one;
    Vector3D vec1 = motion_delta(self);
    Vector3D vec2 = motion_delta(other);
    double radius = PROXIMITY_RADIUS;

    // not a test of two lines in space: the aircraft move, so the time matters too
    double a = v3_squared_magnitude(v3_minus(vec2, vec1));

    if (a != 0.0) {
        double b = 2.0 * v3_dot(v3_minus(init1, init2), v3_minus(vec1, vec2));
        double c = -radius * radius + v3_squared_magnitude(v3_minus(init2, init1));
        double discr = b * b - 4.0 * a * c;
        if (discr < 0.0) return false;

        double v1 = (-b - sqrt(discr)) / (2.0 * a);
        double v2 = (-b + sqrt(discr)) / (2.0 * a);

        if (v1 <= v2 && ((v1 <= 1.0 && 1.0 <= v2) || (v1 <= 0.0 && 0.0 <= v2) || (0.0 <= v1 && v2 <= 1.0))) {
            // a good "time" at which to report the collision
            double v;
            if (v1 <= 0.0) {
                v = 0.0;
            } else {
                v = v1;
            }
            Vector3D result1 = v3_plus(init1, v3_times(vec1, v));
            Vector3D result2 = v3_plus(init2, v3_times(vec2, v));
            Vector3D result = v3_times(v3_plus(result1, result2), 0.5);
            if (result.x >= MIN_X && result.x <= MAX_X && result.y >= MIN_Y && result.y <= MAX_Y
                    && result.z >= MIN_Z && result.z <= MAX_Z) {
                *where = result;
                return true;
            }
        }
        return false;
    }

    // the two move the same way: they collide when they are close
    double dist = v3_magnitude(v3_minus(init2, init1));
    if (dist <= radius) {
        *where = v3_times(v3_plus(init1, init2), 0.5);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- the detector

static const Vector2D HORIZONTAL = { GOOD_VOXEL_SIZE, 0.0 };
static const Vector2D VERTICAL = { 0.0, GOOD_VOXEL_SIZE };

static char seen_mark;
#define SEEN ((void *) &seen_mark)

static bool is_in_voxel(Vector2D voxel, const Motion *motion) {
    if (voxel.x > MAX_X || voxel.x < MIN_X || voxel.y > MAX_Y || voxel.y < MIN_Y) return false;

    Vector3D init = motion->pos_one;
    Vector3D fin = motion->pos_two;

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

static void put_into_map(RedBlackTree *voxel_map, Vector2D voxel, Motion *motion) {
    Vector *array = tree_get(voxel_map, &voxel);
    if (array == NULL) {
        array = vector_new();
        tree_put(voxel_map, &voxel, array);
    }
    vector_add(array, motion);
}

static void recurse(RedBlackTree *voxel_map, RedBlackTree *seen, Vector2D next_voxel, Motion *motion) {
    if (!is_in_voxel(next_voxel, motion)) return;
    if (tree_put(seen, &next_voxel, SEEN) != NULL) return;

    put_into_map(voxel_map, next_voxel, motion);

    recurse(voxel_map, seen, v2_minus(next_voxel, HORIZONTAL), motion);
    recurse(voxel_map, seen, v2_plus(next_voxel, HORIZONTAL), motion);
    recurse(voxel_map, seen, v2_minus(next_voxel, VERTICAL), motion);
    recurse(voxel_map, seen, v2_plus(next_voxel, VERTICAL), motion);
    recurse(voxel_map, seen, v2_minus(v2_minus(next_voxel, HORIZONTAL), VERTICAL), motion);
    recurse(voxel_map, seen, v2_plus(v2_minus(next_voxel, HORIZONTAL), VERTICAL), motion);
    recurse(voxel_map, seen, v2_minus(v2_plus(next_voxel, HORIZONTAL), VERTICAL), motion);
    recurse(voxel_map, seen, v2_plus(v2_plus(next_voxel, HORIZONTAL), VERTICAL), motion);
}

static Vector2D voxel_hash(Vector3D position) {
    int x_div = (int) (position.x / GOOD_VOXEL_SIZE);
    int y_div = (int) (position.y / GOOD_VOXEL_SIZE);

    double x = GOOD_VOXEL_SIZE * x_div;
    double y = GOOD_VOXEL_SIZE * y_div;

    if (position.x < 0.0) x -= GOOD_VOXEL_SIZE;
    if (position.y < 0.0) y -= GOOD_VOXEL_SIZE;

    return (Vector2D) { x, y };
}

static void draw_motion_on_voxel_map(RedBlackTree *voxel_map, Motion *motion) {
    RedBlackTree seen;
    tree_init(&seen, sizeof(Vector2D), v2_compare);
    recurse(voxel_map, &seen, voxel_hash(motion->pos_one), motion);
    tree_destroy(&seen);
}

// for_each over the voxel map: the lists of more than one motion are kept, the others are done with
static void keep_crowded_voxel(const Entry *entry, void *context) {
    Vector *result = context;
    Vector *motions = entry->value;
    if (motions->size > 1) {
        vector_add(result, motions);
    } else {
        vector_free(motions);
    }
}

static Vector *reduce_collision_set(Vector *motions) {
    RedBlackTree voxel_map;
    tree_init(&voxel_map, sizeof(Vector2D), v2_compare);
    for (long long i = 0; i < motions->size; i++) draw_motion_on_voxel_map(&voxel_map, motions->items[i]);

    Vector *result = vector_new();
    tree_for_each(&voxel_map, keep_crowded_voxel, result);
    tree_destroy(&voxel_map);
    return result;
}

typedef struct {
    RedBlackTree state;             // from call sign to the last position (a Vector3D made with malloc)
} CollisionDetector;

typedef struct {
    RedBlackTree *seen;
    Vector *to_remove;
} GoneContext;

// for_each over the state: the call signs that were not in this frame
static void note_gone_aircraft(const Entry *entry, void *context) {
    GoneContext *gone = context;
    if (tree_get(gone->seen, entry->key) == NULL) {
        CallSign *callsign = malloc(sizeof(CallSign));
        *callsign = *(const CallSign *) entry->key;
        vector_add(gone->to_remove, callsign);
    }
}

static Vector *handle_new_frame(CollisionDetector *detector, Vector *frame) {
    Vector *motions = vector_new();
    RedBlackTree seen;
    tree_init(&seen, sizeof(CallSign), call_sign_compare);

    for (long long i = 0; i < frame->size; i++) {
        Aircraft *aircraft = frame->items[i];
        Vector3D *kept = malloc(sizeof(Vector3D));
        *kept = aircraft->position;
        Vector3D *before = tree_put(&detector->state, &aircraft->callsign, kept);
        Vector3D new_position = aircraft->position;
        tree_put(&seen, &aircraft->callsign, SEEN);

        Vector3D old_position;
        if (before == NULL) {
            // an aircraft that is new is taken as standing still
            old_position = new_position;
        } else {
            old_position = *before;
            free(before);
        }
        vector_add(motions, new_motion(aircraft->callsign, old_position, new_position));
    }

    // the aircraft that are no longer there
    Vector *to_remove = vector_new();
    GoneContext gone = { &seen, to_remove };
    tree_for_each(&detector->state, note_gone_aircraft, &gone);
    for (long long i = 0; i < to_remove->size; i++) free(tree_remove(&detector->state, to_remove->items[i]));
    vector_free_with_items(to_remove);
    tree_destroy(&seen);

    Vector *all_reduced = reduce_collision_set(motions);
    Vector *collisions = vector_new();
    for (long long k = 0; k < all_reduced->size; k++) {
        Vector *reduced = all_reduced->items[k];
        for (long long i = 0; i < reduced->size; i++) {
            Motion *motion1 = reduced->items[i];
            for (long long j = i + 1; j < reduced->size; j++) {
                Motion *motion2 = reduced->items[j];
                Vector3D collision;
                if (find_intersection(motion1, motion2, &collision)) {
                    vector_add(collisions, new_collision(motion1->callsign, motion2->callsign, collision));
                }
            }
        }
        vector_free(reduced);
    }
    vector_free(all_reduced);
    vector_free_with_items(motions);
    return collisions;
}

// ---------------------------------------------------------------- the simulator

typedef struct {
    Vector *aircraft;               // the call signs
} Simulator;

static void simulator_init(Simulator *simulator, int num_aircraft) {
    simulator->aircraft = vector_new();
    for (int i = 0; i < num_aircraft; i++) {
        CallSign *callsign = malloc(sizeof(CallSign));
        callsign->value = i;
        vector_add(simulator->aircraft, callsign);
    }
}

static Vector *simulate(Simulator *simulator, double time) {
    Vector *frame = vector_new();
    for (long long i = 0; i < simulator->aircraft->size; i += 2) {
        vector_add(frame, new_aircraft(*(CallSign *) simulator->aircraft->items[i],
            (Vector3D) { time, cos(time) * 2.0 + i * 3.0, 10.0 }));
        vector_add(frame, new_aircraft(*(CallSign *) simulator->aircraft->items[i + 1],
            (Vector3D) { time, sin(time) * 2.0 + i * 3.0, 10.0 }));
    }
    return frame;
}

static void free_position(const Entry *entry, void *context) {
    (void) context;
    free(entry->value);
}

static long long one_round(void) {
    Simulator simulator;
    simulator_init(&simulator, AIRCRAFT);
    CollisionDetector detector;
    tree_init(&detector.state, sizeof(CallSign), call_sign_compare);
    long long actual_collisions = 0;
    for (int i = 0; i < FRAMES; i++) {
        double time = i / 10.0;
        Vector *frame = simulate(&simulator, time);
        Vector *collisions = handle_new_frame(&detector, frame);
        actual_collisions += collisions->size;
        vector_free_with_items(collisions);
        vector_free_with_items(frame);
    }
    tree_for_each(&detector.state, free_position, NULL);
    tree_destroy(&detector.state);
    vector_free_with_items(simulator.aircraft);
    return actual_collisions;
}

int main(int argc, char **argv) {
    int rounds = argc > 1 ? atoi(argv[1]) : 1;
    long long result = 0;
    for (int r = 1; r <= rounds; r++) {
        long long started = now_micros();
        result = one_round();
        printf("round %d: %lld\n", r, now_micros() - started);
    }
    printf("result: %lld\n", result);
    return 0;
}
