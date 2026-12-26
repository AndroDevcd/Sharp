// havlak (Are We Fast Yet; Hundt, "Loop Recognition in C++/Java/Go/Scala"): the loops of a control flow graph,
// found with Havlak's algorithm (numbering by a depth-first walk, back edges told from the others, union-find).
// A round builds the usual synthetic graph (a small one whose loops are found DUMMY_LOOPS times, then PAR_LOOPS
// branches of PPAR_LOOPS loops that each hold PPPAR_LOOPS base loops) and finds its loops 1 + FIND_ITERATIONS times.
// The result is the number of loops found * 1000000 + the number of basic blocks.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>

#define DUMMY_LOOPS 100
#define FIND_ITERATIONS 150
#define PAR_LOOPS 10
#define PPAR_LOOPS 10
#define PPPAR_LOOPS 5

#define UNVISITED (-1)
#define MAX_NON_BACK_PREDS (32 * 1024)

enum { BB_NONHEADER, BB_REDUCIBLE, BB_SELF, BB_IRREDUCIBLE, BB_DEAD };

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

// ---------------------------------------------------------------- a growable array of objects
typedef struct {
    void **items;
    long size, capacity;
} List;

static List *list_new(void) {
    return calloc(1, sizeof(List));
}

static void list_add(List *list, void *item) {
    if (list->size == list->capacity) {
        list->capacity = list->capacity == 0 ? 4 : list->capacity * 2;
        list->items = realloc(list->items, list->capacity * sizeof(void *));
    }
    list->items[list->size++] = item;
}

static void *list_remove_first(List *list) {
    void *first = list->items[0];
    list->size--;
    memmove(list->items, list->items + 1, list->size * sizeof(void *));
    return first;
}

static bool list_contains(List *list, void *item) {
    for (long i = 0; i < list->size; i++) {
        if (list->items[i] == item) return true;
    }
    return false;
}

static void list_free(List *list) {
    free(list->items);
    free(list);
}

// ---------------------------------------------------------------- a growable array of numbers
typedef struct {
    long *items;
    long size, capacity;
} IntList;

static IntList *int_list_new(void) {
    return calloc(1, sizeof(IntList));
}

static void int_list_add(IntList *list, long item) {
    if (list->size == list->capacity) {
        list->capacity = list->capacity == 0 ? 4 : list->capacity * 2;
        list->items = realloc(list->items, list->capacity * sizeof(long));
    }
    list->items[list->size++] = item;
}

static void int_list_free(IntList *list) {
    free(list->items);
    free(list);
}

// ---------------------------------------------------------------- a hash table (open addressing)
// One table serves as the set of numbers, the set of objects, the map from a number to an object and the map from
// an object to a number: a key is a hash and an object (no object for a number key), a value an object or a number.
typedef struct {
    bool used;
    long hash;
    void *object;
    void *value;
    long number;
} Slot;

typedef struct {
    Slot *slots;
    long size, capacity;
} Table;

static Table *table_new(void) {
    return calloc(1, sizeof(Table));
}

static Slot *table_find(Table *table, long hash, void *object) {
    if (table->capacity == 0) return NULL;
    long mask = table->capacity - 1;
    long at = hash & mask;
    while (table->slots[at].used) {
        Slot *slot = &table->slots[at];
        if (slot->hash == hash && slot->object == object) return slot;
        at = (at + 1) & mask;
    }
    return NULL;
}

static Slot *table_place(Table *table, long hash, void *object) {
    long mask = table->capacity - 1;
    long at = hash & mask;
    while (table->slots[at].used) at = (at + 1) & mask;
    Slot *slot = &table->slots[at];
    slot->used = true;
    slot->hash = hash;
    slot->object = object;
    return slot;
}

static void table_grow(Table *table) {
    Slot *old = table->slots;
    long old_capacity = table->capacity;
    table->capacity = old_capacity == 0 ? 8 : old_capacity * 2;
    table->slots = calloc(table->capacity, sizeof(Slot));
    for (long i = 0; i < old_capacity; i++) {
        if (old[i].used) {
            Slot *slot = table_place(table, old[i].hash, old[i].object);
            slot->value = old[i].value;
            slot->number = old[i].number;
        }
    }
    free(old);
}

// the slot of a key, made when the key is new
static Slot *table_put(Table *table, long hash, void *object) {
    Slot *slot = table_find(table, hash, object);
    if (slot != NULL) return slot;
    if ((table->size + 1) * 2 > table->capacity) table_grow(table);
    table->size++;
    slot = table_place(table, hash, object);
    slot->value = NULL;
    slot->number = 0;
    return slot;
}

static void table_free(Table *table) {
    free(table->slots);
    free(table);
}

// ---------------------------------------------------------------- the control flow graph
typedef struct BasicBlock {
    List *in_edges;
    List *out_edges;
    long name;
} BasicBlock;

typedef struct {
    BasicBlock *from;
    BasicBlock *to;
} BasicBlockEdge;

typedef struct {
    Table *basic_block_map;     // name -> BasicBlock
    BasicBlock *start_node;
    List *edge_list;
} ControlFlowGraph;

static BasicBlock *basic_block_new(long name) {
    BasicBlock *bb = malloc(sizeof(BasicBlock));
    bb->in_edges = list_new();
    bb->out_edges = list_new();
    bb->name = name;
    return bb;
}

static ControlFlowGraph *cfg_new(void) {
    ControlFlowGraph *cfg = malloc(sizeof(ControlFlowGraph));
    cfg->basic_block_map = table_new();
    cfg->start_node = NULL;
    cfg->edge_list = list_new();
    return cfg;
}

static long cfg_num_nodes(ControlFlowGraph *cfg) {
    return cfg->basic_block_map->size;
}

static BasicBlock *cfg_create_node(ControlFlowGraph *cfg, long name) {
    Slot *slot = table_find(cfg->basic_block_map, name, NULL);
    if (slot != NULL) return slot->value;
    BasicBlock *node = basic_block_new(name);
    table_put(cfg->basic_block_map, name, NULL)->value = node;
    if (cfg_num_nodes(cfg) == 1) cfg->start_node = node;
    return node;
}

static BasicBlockEdge *edge_new(ControlFlowGraph *cfg, long from_name, long to_name) {
    BasicBlockEdge *edge = malloc(sizeof(BasicBlockEdge));
    edge->from = cfg_create_node(cfg, from_name);
    edge->to = cfg_create_node(cfg, to_name);
    list_add(edge->from->out_edges, edge->to);
    list_add(edge->to->in_edges, edge->from);
    list_add(cfg->edge_list, edge);
    return edge;
}

static void cfg_free(ControlFlowGraph *cfg) {
    Table *map = cfg->basic_block_map;
    for (long i = 0; i < map->capacity; i++) {
        if (map->slots[i].used) {
            BasicBlock *bb = map->slots[i].value;
            list_free(bb->in_edges);
            list_free(bb->out_edges);
            free(bb);
        }
    }
    table_free(map);
    for (long i = 0; i < cfg->edge_list->size; i++) free(cfg->edge_list->items[i]);
    list_free(cfg->edge_list);
    free(cfg);
}

// ---------------------------------------------------------------- loops
typedef struct SimpleLoop {
    Table *basic_blocks;        // a set of BasicBlock
    Table *children;            // a set of SimpleLoop
    struct SimpleLoop *parent;
    BasicBlock *header;
    bool is_root;
    bool is_reducible;
    long counter;
    long nesting_level;
    long depth_level;
} SimpleLoop;

typedef struct {
    SimpleLoop *root;
    List *loops;
    long loop_counter;
} LoopStructureGraph;

static void loop_add_node(SimpleLoop *loop, BasicBlock *bb) {
    table_put(loop->basic_blocks, bb->name, bb);
}

static SimpleLoop *loop_new(BasicBlock *bb, bool is_reducible) {
    SimpleLoop *loop = malloc(sizeof(SimpleLoop));
    loop->basic_blocks = table_new();
    loop->children = table_new();
    loop->parent = NULL;
    loop->is_root = false;
    loop->is_reducible = is_reducible;
    loop->counter = 0;
    loop->nesting_level = 0;
    loop->depth_level = 0;
    if (bb != NULL) loop_add_node(loop, bb);
    loop->header = bb;
    return loop;
}

static void loop_add_child_loop(SimpleLoop *loop, SimpleLoop *child) {
    table_put(loop->children, child->counter, child);
}

static void loop_set_parent(SimpleLoop *loop, SimpleLoop *parent) {
    loop->parent = parent;
    loop_add_child_loop(parent, loop);
}

static void loop_set_nesting_level(SimpleLoop *loop, long level) {
    loop->nesting_level = level;
    if (level == 0) loop->is_root = true;
}

static LoopStructureGraph *lsg_new(void) {
    LoopStructureGraph *lsg = malloc(sizeof(LoopStructureGraph));
    lsg->root = loop_new(NULL, true);
    lsg->loops = list_new();
    lsg->loop_counter = 0;
    loop_set_nesting_level(lsg->root, 0);
    lsg->root->counter = lsg->loop_counter;
    lsg->loop_counter++;
    list_add(lsg->loops, lsg->root);
    return lsg;
}

static SimpleLoop *lsg_create_new_loop(LoopStructureGraph *lsg, BasicBlock *bb, bool is_reducible) {
    SimpleLoop *loop = loop_new(bb, is_reducible);
    loop->counter = lsg->loop_counter;
    lsg->loop_counter++;
    list_add(lsg->loops, loop);
    return loop;
}

static long lsg_num_loops(LoopStructureGraph *lsg) {
    return lsg->loops->size;
}

static void lsg_free(LoopStructureGraph *lsg) {
    for (long i = 0; i < lsg->loops->size; i++) {
        SimpleLoop *loop = lsg->loops->items[i];
        table_free(loop->basic_blocks);
        table_free(loop->children);
        free(loop);
    }
    list_free(lsg->loops);
    free(lsg);
}

// ---------------------------------------------------------------- union-find
typedef struct UnionFindNode {
    struct UnionFindNode *parent;
    BasicBlock *bb;
    SimpleLoop *loop;
    long dfs_number;
} UnionFindNode;

static UnionFindNode *union_find_node_new(void) {
    return calloc(1, sizeof(UnionFindNode));
}

static void union_find_init_node(UnionFindNode *node, BasicBlock *bb, long dfs_number) {
    node->parent = node;
    node->bb = bb;
    node->dfs_number = dfs_number;
    node->loop = NULL;
}

static void union_find_union(UnionFindNode *node, UnionFindNode *other) {
    node->parent = other;
}

// the head of the set, with the path to it made short
static UnionFindNode *union_find_find_set(UnionFindNode *self) {
    List *node_list = list_new();
    UnionFindNode *node = self;
    while (node != node->parent) {
        if (node->parent != node->parent->parent) list_add(node_list, node);
        node = node->parent;
    }
    for (long i = 0; i < node_list->size; i++) {
        union_find_union(node_list->items[i], self->parent);
    }
    list_free(node_list);
    return node;
}

// ---------------------------------------------------------------- Havlak's loop finder
typedef struct {
    ControlFlowGraph *cfg;
    LoopStructureGraph *lsg;
    List *non_back_preds;       // a list of sets of numbers
    List *back_preds;           // a list of lists of numbers
    Table *number;              // BasicBlock -> its number in the depth-first walk
    long *header;
    long *type;
    long *last;
    UnionFindNode **nodes;
    long size;
} HavlakLoopFinder;

static HavlakLoopFinder *finder_new(ControlFlowGraph *cfg, LoopStructureGraph *lsg) {
    HavlakLoopFinder *finder = malloc(sizeof(HavlakLoopFinder));
    finder->cfg = cfg;
    finder->lsg = lsg;
    finder->non_back_preds = list_new();
    finder->back_preds = list_new();
    finder->number = table_new();
    finder->header = NULL;
    finder->type = NULL;
    finder->last = NULL;
    finder->nodes = NULL;
    finder->size = 0;
    return finder;
}

static void finder_free(HavlakLoopFinder *finder) {
    for (long i = 0; i < finder->non_back_preds->size; i++) table_free(finder->non_back_preds->items[i]);
    for (long i = 0; i < finder->back_preds->size; i++) int_list_free(finder->back_preds->items[i]);
    for (long i = 0; i < finder->size; i++) free(finder->nodes[i]);
    list_free(finder->non_back_preds);
    list_free(finder->back_preds);
    table_free(finder->number);
    free(finder->header);
    free(finder->type);
    free(finder->last);
    free(finder->nodes);
    free(finder);
}

// is w an ancestor of v in the tree of the depth-first walk?
static bool finder_is_ancestor(HavlakLoopFinder *finder, long w, long v) {
    return w <= v && v <= finder->last[w];
}

static long finder_do_dfs(HavlakLoopFinder *finder, BasicBlock *current_node, long current) {
    union_find_init_node(finder->nodes[current], current_node, current);
    table_put(finder->number, current_node->name, current_node)->number = current;

    long last_id = current;
    List *outer_blocks = current_node->out_edges;
    for (long i = 0; i < outer_blocks->size; i++) {
        BasicBlock *target = outer_blocks->items[i];
        if (table_find(finder->number, target->name, target)->number == UNVISITED) {
            last_id = finder_do_dfs(finder, target, last_id + 1);
        }
    }
    finder->last[current] = last_id;
    return last_id;
}

static void finder_init_all_nodes(HavlakLoopFinder *finder) {
    Table *map = finder->cfg->basic_block_map;
    for (long i = 0; i < map->capacity; i++) {
        if (map->slots[i].used) {
            BasicBlock *bb = map->slots[i].value;
            table_put(finder->number, bb->name, bb)->number = UNVISITED;
        }
    }
    finder_do_dfs(finder, finder->cfg->start_node, 0);
}

static void finder_process_edges(HavlakLoopFinder *finder, BasicBlock *node_w, long w) {
    List *in_edges = node_w->in_edges;
    if (in_edges->size > 0) {
        for (long i = 0; i < in_edges->size; i++) {
            BasicBlock *node_v = in_edges->items[i];
            long v = table_find(finder->number, node_v->name, node_v)->number;
            if (v != UNVISITED) {
                if (finder_is_ancestor(finder, w, v)) {
                    int_list_add(finder->back_preds->items[w], v);
                } else {
                    table_put(finder->non_back_preds->items[w], v, NULL);
                }
            }
        }
    }
}

static void finder_identify_edges(HavlakLoopFinder *finder, long size) {
    for (long w = 0; w < size; w++) {
        finder->header[w] = 0;
        finder->type[w] = BB_NONHEADER;

        BasicBlock *node_w = finder->nodes[w]->bb;
        if (node_w == NULL) {
            finder->type[w] = BB_DEAD;
        } else {
            finder_process_edges(finder, node_w, w);
        }
    }
}

static void finder_step_d(HavlakLoopFinder *finder, long w, List *node_pool) {
    IntList *back = finder->back_preds->items[w];
    for (long i = 0; i < back->size; i++) {
        long v = back->items[i];
        if (v != w) {
            list_add(node_pool, union_find_find_set(finder->nodes[v]));
        } else {
            finder->type[w] = BB_SELF;
        }
    }
}

static void finder_step_e_process_non_back_preds(HavlakLoopFinder *finder, long w, List *node_pool, List *work_list,
                                                 UnionFindNode *x) {
    Table *preds = finder->non_back_preds->items[x->dfs_number];
    for (long i = 0; i < preds->capacity; i++) {
        if (!preds->slots[i].used) continue;
        long iter = preds->slots[i].hash;
        UnionFindNode *y = finder->nodes[iter];
        UnionFindNode *ydash = union_find_find_set(y);

        if (!finder_is_ancestor(finder, w, ydash->dfs_number)) {
            finder->type[w] = BB_IRREDUCIBLE;
            table_put(finder->non_back_preds->items[w], ydash->dfs_number, NULL);
        } else if (ydash->dfs_number != w) {
            if (!list_contains(node_pool, ydash)) {
                list_add(work_list, ydash);
                list_add(node_pool, ydash);
            }
        }
    }
}

static void finder_set_loop_attributes(HavlakLoopFinder *finder, long w, List *node_pool, SimpleLoop *loop) {
    finder->nodes[w]->loop = loop;
    for (long i = 0; i < node_pool->size; i++) {
        UnionFindNode *node = node_pool->items[i];
        finder->header[node->dfs_number] = w;
        union_find_union(node, finder->nodes[w]);

        if (node->loop != NULL) {
            loop_set_parent(node->loop, loop);
        } else {
            loop_add_node(loop, node->bb);
        }
    }
}

static void finder_find_loops(HavlakLoopFinder *finder) {
    if (finder->cfg->start_node == NULL) return;

    long size = cfg_num_nodes(finder->cfg);
    finder->size = size;
    finder->header = calloc(size, sizeof(long));
    finder->type = calloc(size, sizeof(long));
    finder->last = calloc(size, sizeof(long));
    finder->nodes = calloc(size, sizeof(UnionFindNode *));

    for (long i = 0; i < size; i++) {
        list_add(finder->non_back_preds, table_new());
        list_add(finder->back_preds, int_list_new());
        finder->nodes[i] = union_find_node_new();
    }

    finder_init_all_nodes(finder);
    finder_identify_edges(finder, size);

    // the start node is the root of every loop
    finder->header[0] = 0;

    for (long w = size - 1; w >= 0; w--) {
        // the pool of nodes for this loop header
        List *node_pool = list_new();
        BasicBlock *node_w = finder->nodes[w]->bb;

        if (node_w != NULL) {
            finder_step_d(finder, w, node_pool);

            // the work list starts as a copy of the pool
            List *work_list = list_new();
            for (long i = 0; i < node_pool->size; i++) list_add(work_list, node_pool->items[i]);

            if (node_pool->size != 0) finder->type[w] = BB_REDUCIBLE;

            // walk the work list
            while (work_list->size > 0) {
                UnionFindNode *x = list_remove_first(work_list);

                // a node with a very large number of non-back predecessors: give up
                long non_back_size = ((Table *) finder->non_back_preds->items[x->dfs_number])->size;
                if (non_back_size > MAX_NON_BACK_PREDS) {
                    list_free(work_list);
                    list_free(node_pool);
                    return;
                }
                finder_step_e_process_non_back_preds(finder, w, node_pool, work_list, x);
            }
            list_free(work_list);

            // collapse/unionize the nodes of the loop into its header
            if (node_pool->size > 0 || finder->type[w] == BB_SELF) {
                SimpleLoop *loop = lsg_create_new_loop(finder->lsg, node_w, finder->type[w] != BB_IRREDUCIBLE);
                finder_set_loop_attributes(finder, w, node_pool, loop);
            }
        }
        list_free(node_pool);
    }
}

// ---------------------------------------------------------------- the graph that is searched
typedef struct {
    ControlFlowGraph *cfg;
    LoopStructureGraph *lsg;
} LoopTesterApp;

static long build_connect(LoopTesterApp *app, long start, long end) {
    edge_new(app->cfg, start, end);
    return end;
}

static long build_straight(LoopTesterApp *app, long start, long n) {
    for (long i = 0; i < n; i++) build_connect(app, start + i, start + i + 1);
    return start + n;
}

static long build_diamond(LoopTesterApp *app, long start) {
    long bb0 = start;
    build_connect(app, bb0, bb0 + 1);
    build_connect(app, bb0, bb0 + 2);
    build_connect(app, bb0 + 1, bb0 + 3);
    build_connect(app, bb0 + 2, bb0 + 3);
    return bb0 + 3;
}

static long build_base_loop(LoopTesterApp *app, long from) {
    long header = build_straight(app, from, 1);
    long diamond1 = build_diamond(app, header);
    long d11 = build_straight(app, diamond1, 1);
    long diamond2 = build_diamond(app, d11);
    long footer = build_straight(app, diamond2, 1);
    build_connect(app, diamond2, d11);
    build_connect(app, diamond1, header);
    build_connect(app, footer, from);
    footer = build_straight(app, footer, 1);
    return footer;
}

static void find_loops(LoopTesterApp *app, LoopStructureGraph *lsg) {
    HavlakLoopFinder *finder = finder_new(app->cfg, lsg);
    finder_find_loops(finder);
    finder_free(finder);
}

static void construct_simple_cfg(LoopTesterApp *app) {
    cfg_create_node(app->cfg, 0);
    build_base_loop(app, 0);
    cfg_create_node(app->cfg, 1);
    build_connect(app, 0, 2);
}

static void add_dummy_loops(LoopTesterApp *app, long num_dummy_loops) {
    for (long i = 0; i < num_dummy_loops; i++) find_loops(app, app->lsg);
}

static void construct_cfg(LoopTesterApp *app, long par_loops, long ppar_loops, long pppar_loops) {
    long n = 2;
    for (long par_loop = 0; par_loop < par_loops; par_loop++) {
        cfg_create_node(app->cfg, n + 1);
        build_connect(app, 2, n + 1);
        n += 1;

        for (long i = 0; i < ppar_loops; i++) {
            long top = n;
            n = build_straight(app, n, 1);
            for (long j = 0; j < pppar_loops; j++) n = build_base_loop(app, n);
            long bottom = build_straight(app, n, 1);
            build_connect(app, n, top);
            n = bottom;
        }
        build_connect(app, n, 1);
    }
}

static long long one_round(void) {
    LoopTesterApp app;
    app.cfg = cfg_new();
    app.lsg = lsg_new();

    construct_simple_cfg(&app);
    add_dummy_loops(&app, DUMMY_LOOPS);
    construct_cfg(&app, PAR_LOOPS, PPAR_LOOPS, PPPAR_LOOPS);

    find_loops(&app, app.lsg);
    for (long i = 0; i < FIND_ITERATIONS; i++) {
        LoopStructureGraph *lsg = lsg_new();
        find_loops(&app, lsg);
        lsg_free(lsg);
    }

    long long result = (long long) lsg_num_loops(app.lsg) * 1000000 + cfg_num_nodes(app.cfg);
    lsg_free(app.lsg);
    cfg_free(app.cfg);
    return result;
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
