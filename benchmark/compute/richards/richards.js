// richards (Are We Fast Yet): Martin Richards' simulation of an operating system's scheduler. Six tasks (an idler,
// a worker, two handlers, two devices) pass packets to each other; what a task does when it runs is a function
// chosen by the kind of the task. The simulation is run 200 times a round, each from new tasks and packets.
// The result is, for the last simulation, packets queued * 100000 + tasks held (23246 and 9297).
'use strict';
const SIMULATIONS = 200;

const IDLER = 0;
const WORKER = 1;
const HANDLER_A = 2;
const HANDLER_B = 3;
const DEVICE_A = 4;
const DEVICE_B = 5;
const NUM_TYPES = 6;

const DEVICE_PACKET_KIND = 0;
const WORK_PACKET_KIND = 1;

const DATA_SIZE = 4;

// ---------------------------------------------------------------- packets
class Packet {
    constructor(link, identity, kind) {
        this.link = link;
        this.identity = identity;
        this.kind = kind;
        this.datum = 0;
        this.data = new Array(DATA_SIZE).fill(0);
    }
}

function append(packet, queueHead) {
    packet.link = null;
    if (queueHead === null) return packet;
    let mouse = queueHead;
    let link;
    while ((link = mouse.link) !== null) mouse = link;
    mouse.link = packet;
    return queueHead;
}

// ---------------------------------------------------------------- what a task remembers between runs
class DeviceTaskDataRecord {
    constructor() {
        this.pending = null;
    }
}

class HandlerTaskDataRecord {
    constructor() {
        this.workIn = null;
        this.deviceIn = null;
    }

    deviceInAdd(packet) {
        this.deviceIn = append(packet, this.deviceIn);
    }

    workInAdd(packet) {
        this.workIn = append(packet, this.workIn);
    }
}

class IdleTaskDataRecord {
    constructor() {
        this.control = 1;
        this.count = 10000;
    }
}

class WorkerTaskDataRecord {
    constructor() {
        this.destination = HANDLER_A;
        this.count = 0;
    }
}

// ---------------------------------------------------------------- the state of a task
class TaskState {
    constructor() {
        this.packetPending = false;
        this.taskWaiting = false;
        this.taskHolding = false;
    }

    toPacketPending() {
        this.packetPending = true;
        this.taskWaiting = false;
        this.taskHolding = false;
    }

    toRunning() {
        this.packetPending = false;
        this.taskWaiting = false;
        this.taskHolding = false;
    }

    toWaiting() {
        this.packetPending = false;
        this.taskHolding = false;
        this.taskWaiting = true;
    }

    toWaitingWithPacket() {
        this.taskHolding = false;
        this.taskWaiting = true;
        this.packetPending = true;
    }

    isTaskHoldingOrWaiting() {
        return this.taskHolding || (!this.packetPending && this.taskWaiting);
    }

    isWaitingWithPacket() {
        return this.packetPending && this.taskWaiting && !this.taskHolding;
    }

    static createRunning() {
        const s = new TaskState();
        s.toRunning();
        return s;
    }

    static createWaiting() {
        const s = new TaskState();
        s.toWaiting();
        return s;
    }

    static createWaitingWithPacket() {
        const s = new TaskState();
        s.toWaitingWithPacket();
        return s;
    }
}

// ---------------------------------------------------------------- task control blocks
// (what a task does when it runs is its `fn`: an object with apply(work), one class for each kind of task)
class TaskControlBlock extends TaskState {
    constructor(link, identity, priority, initialWorkQueue, initialState, fn) {
        super();
        this.link = link;
        this.identity = identity;
        this.priority = priority;
        this.input = initialWorkQueue;
        this.packetPending = initialState.packetPending;
        this.taskWaiting = initialState.taskWaiting;
        this.taskHolding = initialState.taskHolding;
        this.fn = fn;
    }

    addInputAndCheckPriority(packet, oldTask) {
        if (this.input === null) {
            this.input = packet;
            this.packetPending = true;
            if (this.priority > oldTask.priority) return this;
        } else {
            this.input = append(packet, this.input);
        }
        return oldTask;
    }

    runTask() {
        let message;
        if (this.isWaitingWithPacket()) {
            message = this.input;
            this.input = message.link;
            if (this.input === null) {
                this.toRunning();
            } else {
                this.toPacketPending();
            }
        } else {
            message = null;
        }
        return this.fn.apply(message);
    }
}

class DeviceFunction {
    constructor(scheduler, data) {
        this.scheduler = scheduler;
        this.data = data;
    }

    apply(work) {
        const data = this.data;
        if (work === null) {
            const pending = data.pending;
            if (pending === null) return this.scheduler.markWaiting();
            data.pending = null;
            return this.scheduler.queuePacket(pending);
        }
        data.pending = work;
        return this.scheduler.holdSelf();
    }
}

class HandlerFunction {
    constructor(scheduler, data) {
        this.scheduler = scheduler;
        this.data = data;
    }

    apply(work) {
        const data = this.data;
        if (work !== null) {
            if (work.kind === WORK_PACKET_KIND) {
                data.workInAdd(work);
            } else {
                data.deviceInAdd(work);
            }
        }
        const workPacket = data.workIn;
        if (workPacket === null) return this.scheduler.markWaiting();
        const count = workPacket.datum;
        if (count >= DATA_SIZE) {
            data.workIn = workPacket.link;
            return this.scheduler.queuePacket(workPacket);
        }
        const devicePacket = data.deviceIn;
        if (devicePacket === null) return this.scheduler.markWaiting();
        data.deviceIn = devicePacket.link;
        devicePacket.datum = workPacket.data[count];
        workPacket.datum = count + 1;
        return this.scheduler.queuePacket(devicePacket);
    }
}

class IdlerFunction {
    constructor(scheduler, data) {
        this.scheduler = scheduler;
        this.data = data;
    }

    apply(work) {
        const data = this.data;
        data.count = data.count - 1;
        if (data.count === 0) return this.scheduler.holdSelf();
        if ((data.control & 1) === 0) {
            data.control = (data.control / 2) | 0;
            return this.scheduler.release(DEVICE_A);
        }
        data.control = ((data.control / 2) | 0) ^ 53256;
        return this.scheduler.release(DEVICE_B);
    }
}

class WorkerFunction {
    constructor(scheduler, data) {
        this.scheduler = scheduler;
        this.data = data;
    }

    apply(work) {
        const data = this.data;
        if (work === null) return this.scheduler.markWaiting();
        data.destination = data.destination === HANDLER_A ? HANDLER_B : HANDLER_A;
        work.identity = data.destination;
        work.datum = 0;
        for (let i = 0; i < DATA_SIZE; i++) {
            data.count = data.count + 1;
            if (data.count > 26) data.count = 1;
            work.data[i] = 65 + data.count - 1;
        }
        return this.scheduler.queuePacket(work);
    }
}

// ---------------------------------------------------------------- the scheduler
class Scheduler {
    constructor() {
        this.taskList = null;
        this.currentTask = null;
        this.currentTaskIdentity = 0;
        this.taskTable = new Array(NUM_TYPES).fill(null);
        this.queuePacketCount = 0;
        this.holdCount = 0;
    }

    findTask(identity) {
        const t = this.taskTable[identity];
        if (t === null) throw new Error('findTask failed');
        return t;
    }

    holdSelf() {
        this.holdCount++;
        this.currentTask.taskHolding = true;
        return this.currentTask.link;
    }

    queuePacket(packet) {
        const t = this.findTask(packet.identity);
        this.queuePacketCount++;
        packet.link = null;
        packet.identity = this.currentTaskIdentity;
        return t.addInputAndCheckPriority(packet, this.currentTask);
    }

    release(identity) {
        const t = this.findTask(identity);
        t.taskHolding = false;
        if (t.priority > this.currentTask.priority) return t;
        return this.currentTask;
    }

    markWaiting() {
        this.currentTask.taskWaiting = true;
        return this.currentTask;
    }

    createTask(identity, priority, work, state, fn) {
        const t = new TaskControlBlock(this.taskList, identity, priority, work, state, fn);
        this.taskList = t;
        this.taskTable[identity] = t;
    }

    createDevice(identity, priority, work, state) {
        this.createTask(identity, priority, work, state, new DeviceFunction(this, new DeviceTaskDataRecord()));
    }

    createHandler(identity, priority, work, state) {
        this.createTask(identity, priority, work, state, new HandlerFunction(this, new HandlerTaskDataRecord()));
    }

    createIdler(identity, priority, work, state) {
        this.createTask(identity, priority, work, state, new IdlerFunction(this, new IdleTaskDataRecord()));
    }

    createWorker(identity, priority, work, state) {
        this.createTask(identity, priority, work, state, new WorkerFunction(this, new WorkerTaskDataRecord()));
    }

    createPacket(link, identity, kind) {
        return new Packet(link, identity, kind);
    }

    schedule() {
        this.currentTask = this.taskList;
        while (this.currentTask !== null) {
            if (this.currentTask.isTaskHoldingOrWaiting()) {
                this.currentTask = this.currentTask.link;
            } else {
                this.currentTaskIdentity = this.currentTask.identity;
                this.currentTask = this.currentTask.runTask();
            }
        }
    }

    start() {
        let workQ;

        this.createIdler(IDLER, 0, null, TaskState.createRunning());

        workQ = this.createPacket(null, WORKER, WORK_PACKET_KIND);
        workQ = this.createPacket(workQ, WORKER, WORK_PACKET_KIND);
        this.createWorker(WORKER, 1000, workQ, TaskState.createWaitingWithPacket());

        workQ = this.createPacket(null, DEVICE_A, DEVICE_PACKET_KIND);
        workQ = this.createPacket(workQ, DEVICE_A, DEVICE_PACKET_KIND);
        workQ = this.createPacket(workQ, DEVICE_A, DEVICE_PACKET_KIND);
        this.createHandler(HANDLER_A, 2000, workQ, TaskState.createWaitingWithPacket());

        workQ = this.createPacket(null, DEVICE_B, DEVICE_PACKET_KIND);
        workQ = this.createPacket(workQ, DEVICE_B, DEVICE_PACKET_KIND);
        workQ = this.createPacket(workQ, DEVICE_B, DEVICE_PACKET_KIND);
        this.createHandler(HANDLER_B, 3000, workQ, TaskState.createWaitingWithPacket());

        this.createDevice(DEVICE_A, 4000, null, TaskState.createWaiting());
        this.createDevice(DEVICE_B, 5000, null, TaskState.createWaiting());

        this.schedule();

        return this.queuePacketCount * 100000 + this.holdCount;
    }
}

function oneRound() {
    let last = 0;
    for (let n = 0; n < SIMULATIONS; n++) {
        const s = new Scheduler();
        last = s.start();
    }
    return last;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
