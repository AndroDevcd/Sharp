// richards (Are We Fast Yet): Martin Richards' simulation of an operating system's scheduler. Six tasks (an idler,
// a worker, two handlers, two devices) pass packets to each other; what a task does when it runs is a function
// chosen by the kind of the task. The simulation is run 200 times a round, each from new tasks and packets.
// The result is, for the last simulation, packets queued * 100000 + tasks held (23246 and 9297).
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <time.h>

#define SIMULATIONS 200

#define IDLER 0
#define WORKER 1
#define HANDLER_A 2
#define HANDLER_B 3
#define DEVICE_A 4
#define DEVICE_B 5
#define NUM_TYPES 6

#define DEVICE_PACKET_KIND 0
#define WORK_PACKET_KIND 1

#define DATA_SIZE 4
#define NUM_PACKETS 8

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static void fail(const char *message) {
    fprintf(stderr, "%s\n", message);
    exit(1);
}

typedef struct Packet Packet;
typedef struct TaskControlBlock TaskControlBlock;
typedef struct ProcessFunction ProcessFunction;
typedef struct Scheduler Scheduler;

// ---------------------------------------------------------------- packets
struct Packet {
    Packet *link;
    int identity;
    int kind;
    int datum;
    int *data;
};

static Packet *packet_new(Packet *link, int identity, int kind) {
    Packet *p = malloc(sizeof(Packet));
    p->link = link;
    p->identity = identity;
    p->kind = kind;
    p->datum = 0;
    p->data = calloc(DATA_SIZE, sizeof(int));
    return p;
}

static Packet *append(Packet *packet, Packet *queue_head) {
    packet->link = NULL;
    if (queue_head == NULL) return packet;
    Packet *mouse = queue_head;
    Packet *link;
    while ((link = mouse->link) != NULL) mouse = link;
    mouse->link = packet;
    return queue_head;
}

// ---------------------------------------------------------------- what a task remembers between runs
typedef struct {
    Packet *pending;
} DeviceTaskDataRecord;

typedef struct {
    Packet *work_in;
    Packet *device_in;
} HandlerTaskDataRecord;

typedef struct {
    int control;
    int count;
} IdleTaskDataRecord;

typedef struct {
    int destination;
    int count;
} WorkerTaskDataRecord;

static DeviceTaskDataRecord *device_record_new(void) {
    DeviceTaskDataRecord *r = malloc(sizeof(DeviceTaskDataRecord));
    r->pending = NULL;
    return r;
}

static HandlerTaskDataRecord *handler_record_new(void) {
    HandlerTaskDataRecord *r = malloc(sizeof(HandlerTaskDataRecord));
    r->work_in = NULL;
    r->device_in = NULL;
    return r;
}

static void device_in_add(HandlerTaskDataRecord *r, Packet *packet) {
    r->device_in = append(packet, r->device_in);
}

static void work_in_add(HandlerTaskDataRecord *r, Packet *packet) {
    r->work_in = append(packet, r->work_in);
}

static IdleTaskDataRecord *idle_record_new(void) {
    IdleTaskDataRecord *r = malloc(sizeof(IdleTaskDataRecord));
    r->control = 1;
    r->count = 10000;
    return r;
}

static WorkerTaskDataRecord *worker_record_new(void) {
    WorkerTaskDataRecord *r = malloc(sizeof(WorkerTaskDataRecord));
    r->destination = HANDLER_A;
    r->count = 0;
    return r;
}

// ---------------------------------------------------------------- the state of a task
typedef struct {
    bool packet_pending;
    bool task_waiting;
    bool task_holding;
} TaskState;

static void to_packet_pending(TaskState *s) {
    s->packet_pending = true;
    s->task_waiting = false;
    s->task_holding = false;
}

static void to_running(TaskState *s) {
    s->packet_pending = false;
    s->task_waiting = false;
    s->task_holding = false;
}

static void to_waiting(TaskState *s) {
    s->packet_pending = false;
    s->task_holding = false;
    s->task_waiting = true;
}

static void to_waiting_with_packet(TaskState *s) {
    s->task_holding = false;
    s->task_waiting = true;
    s->packet_pending = true;
}

static bool is_task_holding_or_waiting(TaskState *s) {
    return s->task_holding || (!s->packet_pending && s->task_waiting);
}

static bool is_waiting_with_packet(TaskState *s) {
    return s->packet_pending && s->task_waiting && !s->task_holding;
}

static TaskState create_running(void) {
    TaskState s;
    to_running(&s);
    return s;
}

static TaskState create_waiting(void) {
    TaskState s;
    to_waiting(&s);
    return s;
}

static TaskState create_waiting_with_packet(void) {
    TaskState s;
    to_waiting_with_packet(&s);
    return s;
}

// ---------------------------------------------------------------- what a task does when it runs
// (the interface of the other languages: a function chosen by the task's kind, with the object it works on)
struct ProcessFunction {
    TaskControlBlock *(*apply)(ProcessFunction *self, Packet *work);
    Scheduler *scheduler;
    void *data;
};

// ---------------------------------------------------------------- task control blocks
struct TaskControlBlock {
    TaskState state;            // a task control block is a task state with more in it
    TaskControlBlock *link;
    int identity;
    int priority;
    Packet *input;
    ProcessFunction *fn;
};

static TaskControlBlock *task_new(TaskControlBlock *link, int identity, int priority, Packet *initial_work_queue,
                                  TaskState initial_state, ProcessFunction *fn) {
    TaskControlBlock *t = malloc(sizeof(TaskControlBlock));
    t->link = link;
    t->identity = identity;
    t->priority = priority;
    t->input = initial_work_queue;
    t->state.packet_pending = initial_state.packet_pending;
    t->state.task_waiting = initial_state.task_waiting;
    t->state.task_holding = initial_state.task_holding;
    t->fn = fn;
    return t;
}

static TaskControlBlock *add_input_and_check_priority(TaskControlBlock *t, Packet *packet, TaskControlBlock *old_task) {
    if (t->input == NULL) {
        t->input = packet;
        t->state.packet_pending = true;
        if (t->priority > old_task->priority) return t;
    } else {
        t->input = append(packet, t->input);
    }
    return old_task;
}

static TaskControlBlock *run_task(TaskControlBlock *t) {
    Packet *message;
    if (is_waiting_with_packet(&t->state)) {
        message = t->input;
        t->input = message->link;
        if (t->input == NULL) {
            to_running(&t->state);
        } else {
            to_packet_pending(&t->state);
        }
    } else {
        message = NULL;
    }
    return t->fn->apply(t->fn, message);
}

// ---------------------------------------------------------------- the scheduler
struct Scheduler {
    TaskControlBlock *task_list;
    TaskControlBlock *current_task;
    int current_task_identity;
    TaskControlBlock *task_table[NUM_TYPES];
    int queue_packet_count;
    int hold_count;
    Packet *packets[NUM_PACKETS];       // every packet made, to free them at the end (C only)
    int packets_made;
};

static TaskControlBlock *find_task(Scheduler *s, int identity) {
    TaskControlBlock *t = s->task_table[identity];
    if (t == NULL) fail("findTask failed");
    return t;
}

static TaskControlBlock *hold_self(Scheduler *s) {
    s->hold_count++;
    s->current_task->state.task_holding = true;
    return s->current_task->link;
}

static TaskControlBlock *queue_packet(Scheduler *s, Packet *packet) {
    TaskControlBlock *t = find_task(s, packet->identity);
    s->queue_packet_count++;
    packet->link = NULL;
    packet->identity = s->current_task_identity;
    return add_input_and_check_priority(t, packet, s->current_task);
}

static TaskControlBlock *release(Scheduler *s, int identity) {
    TaskControlBlock *t = find_task(s, identity);
    t->state.task_holding = false;
    if (t->priority > s->current_task->priority) return t;
    return s->current_task;
}

static TaskControlBlock *mark_waiting(Scheduler *s) {
    s->current_task->state.task_waiting = true;
    return s->current_task;
}

static TaskControlBlock *device_apply(ProcessFunction *self, Packet *work) {
    DeviceTaskDataRecord *data = self->data;
    if (work == NULL) {
        Packet *pending = data->pending;
        if (pending == NULL) return mark_waiting(self->scheduler);
        data->pending = NULL;
        return queue_packet(self->scheduler, pending);
    }
    data->pending = work;
    return hold_self(self->scheduler);
}

static TaskControlBlock *handler_apply(ProcessFunction *self, Packet *work) {
    HandlerTaskDataRecord *data = self->data;
    if (work != NULL) {
        if (work->kind == WORK_PACKET_KIND) {
            work_in_add(data, work);
        } else {
            device_in_add(data, work);
        }
    }
    Packet *work_packet = data->work_in;
    if (work_packet == NULL) return mark_waiting(self->scheduler);
    int count = work_packet->datum;
    if (count >= DATA_SIZE) {
        data->work_in = work_packet->link;
        return queue_packet(self->scheduler, work_packet);
    }
    Packet *device_packet = data->device_in;
    if (device_packet == NULL) return mark_waiting(self->scheduler);
    data->device_in = device_packet->link;
    device_packet->datum = work_packet->data[count];
    work_packet->datum = count + 1;
    return queue_packet(self->scheduler, device_packet);
}

static TaskControlBlock *idler_apply(ProcessFunction *self, Packet *work) {
    IdleTaskDataRecord *data = self->data;
    (void) work;
    data->count = data->count - 1;
    if (data->count == 0) return hold_self(self->scheduler);
    if ((data->control & 1) == 0) {
        data->control = data->control / 2;
        return release(self->scheduler, DEVICE_A);
    }
    data->control = (data->control / 2) ^ 53256;
    return release(self->scheduler, DEVICE_B);
}

static TaskControlBlock *worker_apply(ProcessFunction *self, Packet *work) {
    WorkerTaskDataRecord *data = self->data;
    if (work == NULL) return mark_waiting(self->scheduler);
    data->destination = data->destination == HANDLER_A ? HANDLER_B : HANDLER_A;
    work->identity = data->destination;
    work->datum = 0;
    for (int i = 0; i < DATA_SIZE; i++) {
        data->count = data->count + 1;
        if (data->count > 26) data->count = 1;
        work->data[i] = 65 + data->count - 1;
    }
    return queue_packet(self->scheduler, work);
}

static ProcessFunction *function_new(TaskControlBlock *(*apply)(ProcessFunction *, Packet *), Scheduler *s, void *data) {
    ProcessFunction *f = malloc(sizeof(ProcessFunction));
    f->apply = apply;
    f->scheduler = s;
    f->data = data;
    return f;
}

static void create_task(Scheduler *s, int identity, int priority, Packet *work, TaskState state, ProcessFunction *fn) {
    TaskControlBlock *t = task_new(s->task_list, identity, priority, work, state, fn);
    s->task_list = t;
    s->task_table[identity] = t;
}

static void create_device(Scheduler *s, int identity, int priority, Packet *work, TaskState state) {
    create_task(s, identity, priority, work, state, function_new(device_apply, s, device_record_new()));
}

static void create_handler(Scheduler *s, int identity, int priority, Packet *work, TaskState state) {
    create_task(s, identity, priority, work, state, function_new(handler_apply, s, handler_record_new()));
}

static void create_idler(Scheduler *s, int identity, int priority, Packet *work, TaskState state) {
    create_task(s, identity, priority, work, state, function_new(idler_apply, s, idle_record_new()));
}

static void create_worker(Scheduler *s, int identity, int priority, Packet *work, TaskState state) {
    create_task(s, identity, priority, work, state, function_new(worker_apply, s, worker_record_new()));
}

static Packet *create_packet(Scheduler *s, Packet *link, int identity, int kind) {
    Packet *p = packet_new(link, identity, kind);
    s->packets[s->packets_made++] = p;
    return p;
}

static void schedule(Scheduler *s) {
    s->current_task = s->task_list;
    while (s->current_task != NULL) {
        if (is_task_holding_or_waiting(&s->current_task->state)) {
            s->current_task = s->current_task->link;
        } else {
            s->current_task_identity = s->current_task->identity;
            s->current_task = run_task(s->current_task);
        }
    }
}

static Scheduler *scheduler_new(void) {
    Scheduler *s = malloc(sizeof(Scheduler));
    s->task_list = NULL;
    s->current_task = NULL;
    s->current_task_identity = 0;
    for (int i = 0; i < NUM_TYPES; i++) s->task_table[i] = NULL;
    s->queue_packet_count = 0;
    s->hold_count = 0;
    s->packets_made = 0;
    return s;
}

static void scheduler_free(Scheduler *s) {
    for (int i = 0; i < s->packets_made; i++) {
        free(s->packets[i]->data);
        free(s->packets[i]);
    }
    for (int i = 0; i < NUM_TYPES; i++) {
        TaskControlBlock *t = s->task_table[i];
        if (t != NULL) {
            free(t->fn->data);
            free(t->fn);
            free(t);
        }
    }
    free(s);
}

static long long start(Scheduler *s) {
    Packet *work_q;

    create_idler(s, IDLER, 0, NULL, create_running());

    work_q = create_packet(s, NULL, WORKER, WORK_PACKET_KIND);
    work_q = create_packet(s, work_q, WORKER, WORK_PACKET_KIND);
    create_worker(s, WORKER, 1000, work_q, create_waiting_with_packet());

    work_q = create_packet(s, NULL, DEVICE_A, DEVICE_PACKET_KIND);
    work_q = create_packet(s, work_q, DEVICE_A, DEVICE_PACKET_KIND);
    work_q = create_packet(s, work_q, DEVICE_A, DEVICE_PACKET_KIND);
    create_handler(s, HANDLER_A, 2000, work_q, create_waiting_with_packet());

    work_q = create_packet(s, NULL, DEVICE_B, DEVICE_PACKET_KIND);
    work_q = create_packet(s, work_q, DEVICE_B, DEVICE_PACKET_KIND);
    work_q = create_packet(s, work_q, DEVICE_B, DEVICE_PACKET_KIND);
    create_handler(s, HANDLER_B, 3000, work_q, create_waiting_with_packet());

    create_device(s, DEVICE_A, 4000, NULL, create_waiting());
    create_device(s, DEVICE_B, 5000, NULL, create_waiting());

    schedule(s);

    return (long long) s->queue_packet_count * 100000 + s->hold_count;
}

static long long one_round(void) {
    long long last = 0;
    for (int n = 0; n < SIMULATIONS; n++) {
        Scheduler *s = scheduler_new();
        last = start(s);
        scheduler_free(s);
    }
    return last;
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
