// deltablue (Are We Fast Yet): the DeltaBlue incremental one-way constraint solver (Freeman-Benson, Maloney).
// A run is the chain test (a chain of SIZE equal variables, edited at one end) and the projection test
// (SIZE scaled and shifted variables, edited from both sides and through the scale and the offset); RUNS runs a round.
// The result is the sum of the values the last run read back from the variables it checks, times the number of runs.
//
// What the others do with classes is done here with structs that begin with their base struct and a table of
// function pointers per kind of constraint; the list is a small growable array of pointers.
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>

#define SIZE 100
#define RUNS 3000

#define NONE 0
#define FORWARD 1
#define BACKWARD 2

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

// ------------------------------------------------------------ the list
typedef struct {
    void **items;
    long long size;
    long long capacity;
} List;

static List *list_new(void) {
    List *l = malloc(sizeof(List));
    l->items = NULL;
    l->size = 0;
    l->capacity = 0;
    return l;
}

static void list_free(List *l) {
    free(l->items);
    free(l);
}

static void list_add(List *l, void *item) {
    if (l->size == l->capacity) {
        l->capacity = l->capacity == 0 ? 10 : l->capacity + (l->capacity >> 1);
        l->items = realloc(l->items, l->capacity * sizeof(void *));
    }
    l->items[l->size++] = item;
}

static void *list_remove_first(List *l) {
    void *item = l->items[0];
    l->size--;
    memmove(l->items, l->items + 1, l->size * sizeof(void *));
    return item;
}

static void list_remove(List *l, void *item) {
    for (long long i = 0; i < l->size; i++) {
        if (l->items[i] == item) {
            l->size--;
            memmove(l->items + i, l->items + i + 1, (l->size - i) * sizeof(void *));
            return;
        }
    }
}

// ------------------------------------------------------------ strengths
typedef struct {
    long long value;
} Strength;

static Strength STRENGTHS[7] = { {0}, {1}, {2}, {3}, {4}, {5}, {6} };
#define REQUIRED (&STRENGTHS[0])
#define STRONG_PREFERRED (&STRENGTHS[1])
#define PREFERRED (&STRENGTHS[2])
#define STRONG_DEFAULT (&STRENGTHS[3])
#define NORMAL (&STRENGTHS[4])
#define WEAK_DEFAULT (&STRENGTHS[5])
#define WEAKEST (&STRENGTHS[6])

static bool strength_stronger(Strength *s, Strength *other) { return s->value < other->value; }
static bool strength_weaker(Strength *s, Strength *other) { return s->value > other->value; }
static Strength *strength_weakest(Strength *s, Strength *other) { return strength_weaker(other, s) ? other : s; }

static Strength *strength_next_weaker(Strength *s) {
    if (s->value == 0) return STRONG_PREFERRED;
    if (s->value == 1) return PREFERRED;
    if (s->value == 2) return STRONG_DEFAULT;
    if (s->value == 3) return NORMAL;
    if (s->value == 4) return WEAK_DEFAULT;
    return WEAKEST;
}

// ------------------------------------------------------------ variables
typedef struct Constraint Constraint;

typedef struct {
    long long value;
    List *constraints;
    Constraint *determined_by;
    long long mark;
    Strength *walk_strength;
    bool stay;
} Variable;

// C has no collector: what a test makes is written down here and freed when the test is over.
static List *made_variables;
static List *made_constraints;

static Variable *variable_new(long long value) {
    Variable *v = malloc(sizeof(Variable));
    v->value = value;
    v->constraints = list_new();
    v->determined_by = NULL;
    v->mark = 0;
    v->walk_strength = WEAKEST;
    v->stay = true;
    list_add(made_variables, v);
    return v;
}

static void variable_add_constraint(Variable *v, Constraint *c) { list_add(v->constraints, c); }

static void variable_remove_constraint(Variable *v, Constraint *c) {
    list_remove(v->constraints, c);
    if (v->determined_by == c) v->determined_by = NULL;
}

// ------------------------------------------------------------ constraints
typedef struct {
    bool (*is_input)(Constraint *c);
    bool (*is_satisfied)(Constraint *c);
    void (*add_to_graph)(Constraint *c);
    void (*remove_from_graph)(Constraint *c);
    void (*choose_method)(Constraint *c, long long mark);
    void (*mark_inputs)(Constraint *c, long long mark);
    bool (*inputs_known)(Constraint *c, long long mark);
    Variable *(*output)(Constraint *c);
    void (*mark_unsatisfied)(Constraint *c);
    void (*recalculate)(Constraint *c);
    void (*execute)(Constraint *c);
} ConstraintClass;

struct Constraint {
    const ConstraintClass *class;
    Strength *strength;
};

typedef struct {
    long long current_mark;
    long long failures;
} Planner;

static void planner_incremental_add(Planner *p, Constraint *c);
static void planner_incremental_remove(Planner *p, Constraint *c);
static bool planner_add_propagate(Planner *p, Constraint *c, long long mark);

static void constraint_add_constraint(Constraint *c, Planner *planner) {
    c->class->add_to_graph(c);
    planner_incremental_add(planner, c);
}

static void constraint_destroy_constraint(Constraint *c, Planner *planner) {
    if (c->class->is_satisfied(c)) planner_incremental_remove(planner, c);
    else c->class->remove_from_graph(c);
}

// Tries to satisfy this constraint; gives the constraint it overrode, or NULL.
static Constraint *constraint_satisfy(Constraint *c, long long mark, Planner *planner) {
    c->class->choose_method(c, mark);
    if (!c->class->is_satisfied(c)) {
        if (c->strength == REQUIRED) planner->failures++;
        return NULL;
    }
    c->class->mark_inputs(c, mark);
    Variable *out = c->class->output(c);
    Constraint *overridden = out->determined_by;
    if (overridden != NULL) overridden->class->mark_unsatisfied(overridden);
    out->determined_by = c;
    if (!planner_add_propagate(planner, c, mark)) planner->failures++;
    out->mark = mark;
    return overridden;
}

// ---- unary
typedef struct {
    Constraint base;
    Variable *my_output;
    bool satisfied;
} UnaryConstraint;

static bool unary_is_input(Constraint *c) { (void) c; return false; }
static bool unary_is_satisfied(Constraint *c) { return ((UnaryConstraint *) c)->satisfied; }

static void unary_add_to_graph(Constraint *c) {
    UnaryConstraint *u = (UnaryConstraint *) c;
    variable_add_constraint(u->my_output, c);
    u->satisfied = false;
}

static void unary_remove_from_graph(Constraint *c) {
    UnaryConstraint *u = (UnaryConstraint *) c;
    variable_remove_constraint(u->my_output, c);
    u->satisfied = false;
}

static void unary_choose_method(Constraint *c, long long mark) {
    UnaryConstraint *u = (UnaryConstraint *) c;
    u->satisfied = u->my_output->mark != mark && strength_stronger(c->strength, u->my_output->walk_strength);
}

static void unary_mark_inputs(Constraint *c, long long mark) { (void) c; (void) mark; }
static bool unary_inputs_known(Constraint *c, long long mark) { (void) c; (void) mark; return true; }
static Variable *unary_output(Constraint *c) { return ((UnaryConstraint *) c)->my_output; }
static void unary_mark_unsatisfied(Constraint *c) { ((UnaryConstraint *) c)->satisfied = false; }

static void unary_recalculate(Constraint *c) {
    UnaryConstraint *u = (UnaryConstraint *) c;
    u->my_output->walk_strength = c->strength;
    u->my_output->stay = !c->class->is_input(c);
    if (u->my_output->stay) c->class->execute(c);
}

static void stay_execute(Constraint *c) { (void) c; }

static bool edit_is_input(Constraint *c) { (void) c; return true; }
static void edit_execute(Constraint *c) { (void) c; }

static const ConstraintClass STAY_CLASS = {
    unary_is_input, unary_is_satisfied, unary_add_to_graph, unary_remove_from_graph, unary_choose_method,
    unary_mark_inputs, unary_inputs_known, unary_output, unary_mark_unsatisfied, unary_recalculate, stay_execute
};

static const ConstraintClass EDIT_CLASS = {
    edit_is_input, unary_is_satisfied, unary_add_to_graph, unary_remove_from_graph, unary_choose_method,
    unary_mark_inputs, unary_inputs_known, unary_output, unary_mark_unsatisfied, unary_recalculate, edit_execute
};

static void unary_init(UnaryConstraint *u, const ConstraintClass *class, Variable *v, Strength *strength) {
    u->base.class = class;
    u->base.strength = strength;
    u->my_output = v;
    u->satisfied = false;
    list_add(made_constraints, u);
}

static Constraint *stay_new(Variable *v, Strength *strength, Planner *planner) {
    UnaryConstraint *u = malloc(sizeof(UnaryConstraint));
    unary_init(u, &STAY_CLASS, v, strength);
    constraint_add_constraint(&u->base, planner);
    return &u->base;
}

static Constraint *edit_new(Variable *v, Strength *strength, Planner *planner) {
    UnaryConstraint *u = malloc(sizeof(UnaryConstraint));
    unary_init(u, &EDIT_CLASS, v, strength);
    constraint_add_constraint(&u->base, planner);
    return &u->base;
}

// ---- binary
typedef struct {
    Constraint base;
    Variable *v1;
    Variable *v2;
    int direction;
} BinaryConstraint;

static bool binary_is_input(Constraint *c) { (void) c; return false; }
static bool binary_is_satisfied(Constraint *c) { return ((BinaryConstraint *) c)->direction != NONE; }

static void binary_add_to_graph(Constraint *c) {
    BinaryConstraint *b = (BinaryConstraint *) c;
    variable_add_constraint(b->v1, c);
    variable_add_constraint(b->v2, c);
    b->direction = NONE;
}

static void binary_remove_from_graph(Constraint *c) {
    BinaryConstraint *b = (BinaryConstraint *) c;
    variable_remove_constraint(b->v1, c);
    variable_remove_constraint(b->v2, c);
    b->direction = NONE;
}

static void binary_choose_method(Constraint *c, long long mark) {
    BinaryConstraint *b = (BinaryConstraint *) c;
    if (b->v1->mark == mark) {
        b->direction = (b->v2->mark != mark && strength_stronger(c->strength, b->v2->walk_strength)) ? FORWARD : NONE;
        return;
    }
    if (b->v2->mark == mark) {
        b->direction = (b->v1->mark != mark && strength_stronger(c->strength, b->v1->walk_strength)) ? BACKWARD : NONE;
        return;
    }
    if (strength_weaker(b->v1->walk_strength, b->v2->walk_strength)) {
        b->direction = strength_stronger(c->strength, b->v1->walk_strength) ? BACKWARD : NONE;
    } else {
        b->direction = strength_stronger(c->strength, b->v2->walk_strength) ? FORWARD : NONE;
    }
}

static Variable *binary_input(BinaryConstraint *b) { return b->direction == FORWARD ? b->v1 : b->v2; }

static Variable *binary_output(Constraint *c) {
    BinaryConstraint *b = (BinaryConstraint *) c;
    return b->direction == FORWARD ? b->v2 : b->v1;
}

static void binary_mark_inputs(Constraint *c, long long mark) { binary_input((BinaryConstraint *) c)->mark = mark; }

static bool binary_inputs_known(Constraint *c, long long mark) {
    Variable *in = binary_input((BinaryConstraint *) c);
    return in->mark == mark || in->stay || in->determined_by == NULL;
}

static void binary_mark_unsatisfied(Constraint *c) { ((BinaryConstraint *) c)->direction = NONE; }

static void binary_recalculate(Constraint *c) {
    Variable *in = binary_input((BinaryConstraint *) c);
    Variable *out = binary_output(c);
    out->walk_strength = strength_weakest(c->strength, in->walk_strength);
    out->stay = in->stay;
    if (out->stay) c->class->execute(c);
}

static void equality_execute(Constraint *c) {
    binary_output(c)->value = binary_input((BinaryConstraint *) c)->value;
}

static const ConstraintClass EQUALITY_CLASS = {
    binary_is_input, binary_is_satisfied, binary_add_to_graph, binary_remove_from_graph, binary_choose_method,
    binary_mark_inputs, binary_inputs_known, binary_output, binary_mark_unsatisfied, binary_recalculate,
    equality_execute
};

static void binary_init(BinaryConstraint *b, const ConstraintClass *class, Variable *v1, Variable *v2,
                        Strength *strength) {
    b->base.class = class;
    b->base.strength = strength;
    b->v1 = v1;
    b->v2 = v2;
    b->direction = NONE;
    list_add(made_constraints, b);
}

static Constraint *equality_new(Variable *v1, Variable *v2, Strength *strength, Planner *planner) {
    BinaryConstraint *b = malloc(sizeof(BinaryConstraint));
    binary_init(b, &EQUALITY_CLASS, v1, v2, strength);
    constraint_add_constraint(&b->base, planner);
    return &b->base;
}

// ---- scale
typedef struct {
    BinaryConstraint base;
    Variable *scale;
    Variable *offset;
} ScaleConstraint;

static void scale_add_to_graph(Constraint *c) {
    ScaleConstraint *s = (ScaleConstraint *) c;
    binary_add_to_graph(c);
    variable_add_constraint(s->scale, c);
    variable_add_constraint(s->offset, c);
}

static void scale_remove_from_graph(Constraint *c) {
    ScaleConstraint *s = (ScaleConstraint *) c;
    binary_remove_from_graph(c);
    variable_remove_constraint(s->scale, c);
    variable_remove_constraint(s->offset, c);
}

static void scale_mark_inputs(Constraint *c, long long mark) {
    ScaleConstraint *s = (ScaleConstraint *) c;
    binary_mark_inputs(c, mark);
    s->scale->mark = mark;
    s->offset->mark = mark;
}

static void scale_execute(Constraint *c) {
    ScaleConstraint *s = (ScaleConstraint *) c;
    BinaryConstraint *b = &s->base;
    if (b->direction == FORWARD) b->v2->value = b->v1->value * s->scale->value + s->offset->value;
    else b->v1->value = (b->v2->value - s->offset->value) / s->scale->value;
}

static void scale_recalculate(Constraint *c) {
    ScaleConstraint *s = (ScaleConstraint *) c;
    Variable *in = binary_input(&s->base);
    Variable *out = binary_output(c);
    out->walk_strength = strength_weakest(c->strength, in->walk_strength);
    out->stay = in->stay && s->scale->stay && s->offset->stay;
    if (out->stay) c->class->execute(c);
}

static const ConstraintClass SCALE_CLASS = {
    binary_is_input, binary_is_satisfied, scale_add_to_graph, scale_remove_from_graph, binary_choose_method,
    scale_mark_inputs, binary_inputs_known, binary_output, binary_mark_unsatisfied, scale_recalculate,
    scale_execute
};

static Constraint *scale_new(Variable *src, Variable *scale, Variable *offset, Variable *dest, Strength *strength,
                             Planner *planner) {
    ScaleConstraint *s = malloc(sizeof(ScaleConstraint));
    binary_init(&s->base, &SCALE_CLASS, src, dest, strength);
    s->scale = scale;
    s->offset = offset;
    constraint_add_constraint(&s->base.base, planner);
    return &s->base.base;
}

// ------------------------------------------------------------ plans and the planner
typedef struct {
    List *constraints;
} Plan;

static Plan *plan_new(void) {
    Plan *plan = malloc(sizeof(Plan));
    plan->constraints = list_new();
    return plan;
}

static void plan_free(Plan *plan) {
    list_free(plan->constraints);
    free(plan);
}

static void plan_add_constraint(Plan *plan, Constraint *c) { list_add(plan->constraints, c); }

static void plan_execute(Plan *plan) {
    for (long long i = 0; i < plan->constraints->size; i++) {
        Constraint *c = plan->constraints->items[i];
        c->class->execute(c);
    }
}

static Planner *planner_new(void) {
    Planner *p = malloc(sizeof(Planner));
    p->current_mark = 0;
    p->failures = 0;
    return p;
}

static long long planner_new_mark(Planner *p) {
    p->current_mark++;
    return p->current_mark;
}

static void planner_add_constraints_consuming_to(Planner *p, Variable *v, List *coll) {
    (void) p;
    Constraint *determining = v->determined_by;
    for (long long i = 0; i < v->constraints->size; i++) {
        Constraint *c = v->constraints->items[i];
        if (c != determining && c->class->is_satisfied(c)) list_add(coll, c);
    }
}

static void planner_incremental_add(Planner *p, Constraint *c) {
    long long mark = planner_new_mark(p);
    Constraint *overridden = constraint_satisfy(c, mark, p);
    while (overridden != NULL) overridden = constraint_satisfy(overridden, mark, p);
}

static List *planner_remove_propagate_from(Planner *p, Variable *out) {
    (void) p;
    out->determined_by = NULL;
    out->walk_strength = WEAKEST;
    out->stay = true;
    List *unsatisfied = list_new();
    List *todo = list_new();
    list_add(todo, out);
    while (todo->size > 0) {
        Variable *v = list_remove_first(todo);
        for (long long i = 0; i < v->constraints->size; i++) {
            Constraint *c = v->constraints->items[i];
            if (!c->class->is_satisfied(c)) list_add(unsatisfied, c);
        }
        Constraint *determining = v->determined_by;
        for (long long i = 0; i < v->constraints->size; i++) {
            Constraint *next = v->constraints->items[i];
            if (next != determining && next->class->is_satisfied(next)) {
                next->class->recalculate(next);
                list_add(todo, next->class->output(next));
            }
        }
    }
    list_free(todo);
    return unsatisfied;
}

static void planner_incremental_remove(Planner *p, Constraint *c) {
    Variable *out = c->class->output(c);
    c->class->mark_unsatisfied(c);
    c->class->remove_from_graph(c);
    List *unsatisfied = planner_remove_propagate_from(p, out);
    Strength *strength = REQUIRED;
    do {
        for (long long i = 0; i < unsatisfied->size; i++) {
            Constraint *u = unsatisfied->items[i];
            if (u->strength == strength) planner_incremental_add(p, u);
        }
        strength = strength_next_weaker(strength);
    } while (strength != WEAKEST);
    list_free(unsatisfied);
}

// Takes the list of sources over (it is the list of what is still to do) and frees it.
static Plan *planner_make_plan(Planner *p, List *sources) {
    long long mark = planner_new_mark(p);
    Plan *plan = plan_new();
    List *todo = sources;
    while (todo->size > 0) {
        Constraint *c = list_remove_first(todo);
        if (c->class->output(c)->mark != mark && c->class->inputs_known(c, mark)) {
            plan_add_constraint(plan, c);
            c->class->output(c)->mark = mark;
            planner_add_constraints_consuming_to(p, c->class->output(c), todo);
        }
    }
    list_free(todo);
    return plan;
}

static Plan *planner_extract_plan_from_constraints(Planner *p, List *constraints) {
    List *sources = list_new();
    for (long long i = 0; i < constraints->size; i++) {
        Constraint *c = constraints->items[i];
        if (c->class->is_input(c) && c->class->is_satisfied(c)) list_add(sources, c);
    }
    return planner_make_plan(p, sources);
}

static bool planner_add_propagate(Planner *p, Constraint *c, long long mark) {
    List *todo = list_new();
    list_add(todo, c);
    while (todo->size > 0) {
        Constraint *d = list_remove_first(todo);
        if (d->class->output(d)->mark == mark) {
            planner_incremental_remove(p, c);
            list_free(todo);
            return false;
        }
        d->class->recalculate(d);
        planner_add_constraints_consuming_to(p, d->class->output(d), todo);
    }
    list_free(todo);
    return true;
}

// ------------------------------------------------------------ the two tests
static void test_begin(void) {
    made_variables = list_new();
    made_constraints = list_new();
}

static void test_end(void) {
    for (long long i = 0; i < made_variables->size; i++) {
        Variable *v = made_variables->items[i];
        list_free(v->constraints);
        free(v);
    }
    for (long long i = 0; i < made_constraints->size; i++) free(made_constraints->items[i]);
    list_free(made_variables);
    list_free(made_constraints);
}

// A chain of n + 1 variables held equal by required constraints, a stay on the last and an edit on the first:
// what is put into the first must arrive in the last.
static long long chain_test(int n) {
    test_begin();
    Planner *planner = planner_new();
    Variable *prev = NULL;
    Variable *first = NULL;
    Variable *last = NULL;
    for (int i = 0; i <= n; i++) {
        Variable *v = variable_new(0);
        if (prev != NULL) equality_new(prev, v, REQUIRED, planner);
        if (i == 0) first = v;
        if (i == n) last = v;
        prev = v;
    }
    stay_new(last, STRONG_DEFAULT, planner);
    Constraint *edit = edit_new(first, PREFERRED, planner);
    List *edits = list_new();
    list_add(edits, edit);
    Plan *plan = planner_extract_plan_from_constraints(planner, edits);
    long long sum = 0;
    for (int i = 0; i < 100; i++) {
        first->value = i;
        plan_execute(plan);
        sum += last->value;
    }
    constraint_destroy_constraint(edit, planner);
    sum -= planner->failures;
    plan_free(plan);
    list_free(edits);
    free(planner);
    test_end();
    return sum;
}

static void change(Variable *v, long long new_value, Planner *planner) {
    Constraint *edit = edit_new(v, PREFERRED, planner);
    List *edits = list_new();
    list_add(edits, edit);
    Plan *plan = planner_extract_plan_from_constraints(planner, edits);
    for (int i = 0; i < 10; i++) {
        v->value = new_value;
        plan_execute(plan);
    }
    constraint_destroy_constraint(edit, planner);
    plan_free(plan);
    list_free(edits);
}

// n pairs with dst = src * scale + offset: a change of a src moves its dst, a change of a dst moves its src,
// and a change of the scale or of the offset moves every dst.
static long long projection_test(int n) {
    test_begin();
    Planner *planner = planner_new();
    Variable *scale = variable_new(10);
    Variable *offset = variable_new(1000);
    Variable *src = NULL;
    Variable *dst = NULL;
    List *dests = list_new();
    for (int i = 0; i < n; i++) {
        src = variable_new(i);
        dst = variable_new(i);
        list_add(dests, dst);
        stay_new(src, NORMAL, planner);
        scale_new(src, scale, offset, dst, REQUIRED, planner);
    }
    long long sum = 0;
    change(src, 17, planner);
    sum += dst->value;
    change(dst, 1050, planner);
    sum += src->value;
    change(scale, 5, planner);
    for (int i = 0; i < n - 1; i++) sum += ((Variable *) dests->items[i])->value;
    change(offset, 2000, planner);
    for (int i = 0; i < n - 1; i++) sum += ((Variable *) dests->items[i])->value;
    sum -= planner->failures;
    list_free(dests);
    free(planner);
    test_end();
    return sum;
}

static long long one_round(void) {
    long long sum = 0;
    for (int n = 0; n < RUNS; n++) sum = chain_test(SIZE) + projection_test(SIZE);
    return sum * RUNS;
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
