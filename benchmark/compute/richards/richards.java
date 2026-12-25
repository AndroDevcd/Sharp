// richards (Are We Fast Yet): Martin Richards' simulation of an operating system's scheduler. Six tasks (an idler,
// a worker, two handlers, two devices) pass packets to each other; what a task does when it runs is a function
// chosen by the kind of the task. The simulation is run 200 times a round, each from new tasks and packets.
// The result is, for the last simulation, packets queued * 100000 + tasks held (23246 and 9297).
public class richards {
    static final int SIMULATIONS = 200;

    static final int IDLER = 0;
    static final int WORKER = 1;
    static final int HANDLER_A = 2;
    static final int HANDLER_B = 3;
    static final int DEVICE_A = 4;
    static final int DEVICE_B = 5;
    static final int NUM_TYPES = 6;

    static final int DEVICE_PACKET_KIND = 0;
    static final int WORK_PACKET_KIND = 1;

    static final int DATA_SIZE = 4;

    // ---------------------------------------------------------------- packets
    static final class Packet {
        Packet link;
        int identity;
        final int kind;
        int datum;
        final int[] data;

        Packet(Packet link, int identity, int kind) {
            this.link = link;
            this.identity = identity;
            this.kind = kind;
            this.datum = 0;
            this.data = new int[DATA_SIZE];
        }
    }

    static Packet append(Packet packet, Packet queueHead) {
        packet.link = null;
        if (queueHead == null) return packet;
        Packet mouse = queueHead;
        Packet link;
        while ((link = mouse.link) != null) mouse = link;
        mouse.link = packet;
        return queueHead;
    }

    // ---------------------------------------------------------------- what a task remembers between runs
    static final class DeviceTaskDataRecord {
        Packet pending = null;
    }

    static final class HandlerTaskDataRecord {
        Packet workIn = null;
        Packet deviceIn = null;

        void deviceInAdd(Packet packet) {
            deviceIn = append(packet, deviceIn);
        }

        void workInAdd(Packet packet) {
            workIn = append(packet, workIn);
        }
    }

    static final class IdleTaskDataRecord {
        int control = 1;
        int count = 10000;
    }

    static final class WorkerTaskDataRecord {
        int destination = HANDLER_A;
        int count = 0;
    }

    // ---------------------------------------------------------------- the state of a task
    static class TaskState {
        boolean packetPending;
        boolean taskWaiting;
        boolean taskHolding;

        void toPacketPending() {
            packetPending = true;
            taskWaiting = false;
            taskHolding = false;
        }

        void toRunning() {
            packetPending = false;
            taskWaiting = false;
            taskHolding = false;
        }

        void toWaiting() {
            packetPending = false;
            taskHolding = false;
            taskWaiting = true;
        }

        void toWaitingWithPacket() {
            taskHolding = false;
            taskWaiting = true;
            packetPending = true;
        }

        boolean isTaskHoldingOrWaiting() {
            return taskHolding || (!packetPending && taskWaiting);
        }

        boolean isWaitingWithPacket() {
            return packetPending && taskWaiting && !taskHolding;
        }

        static TaskState createRunning() {
            TaskState s = new TaskState();
            s.toRunning();
            return s;
        }

        static TaskState createWaiting() {
            TaskState s = new TaskState();
            s.toWaiting();
            return s;
        }

        static TaskState createWaitingWithPacket() {
            TaskState s = new TaskState();
            s.toWaitingWithPacket();
            return s;
        }
    }

    // ---------------------------------------------------------------- what a task does when it runs
    interface ProcessFunction {
        TaskControlBlock apply(Packet work);
    }

    // ---------------------------------------------------------------- task control blocks
    static final class TaskControlBlock extends TaskState {
        final TaskControlBlock link;
        final int identity;
        final int priority;
        Packet input;
        final ProcessFunction fn;

        TaskControlBlock(TaskControlBlock link, int identity, int priority, Packet initialWorkQueue,
                         TaskState initialState, ProcessFunction fn) {
            this.link = link;
            this.identity = identity;
            this.priority = priority;
            this.input = initialWorkQueue;
            this.packetPending = initialState.packetPending;
            this.taskWaiting = initialState.taskWaiting;
            this.taskHolding = initialState.taskHolding;
            this.fn = fn;
        }

        TaskControlBlock addInputAndCheckPriority(Packet packet, TaskControlBlock oldTask) {
            if (input == null) {
                input = packet;
                packetPending = true;
                if (priority > oldTask.priority) return this;
            } else {
                input = append(packet, input);
            }
            return oldTask;
        }

        TaskControlBlock runTask() {
            Packet message;
            if (isWaitingWithPacket()) {
                message = input;
                input = message.link;
                if (input == null) {
                    toRunning();
                } else {
                    toPacketPending();
                }
            } else {
                message = null;
            }
            return fn.apply(message);
        }
    }

    static final class DeviceFunction implements ProcessFunction {
        final Scheduler scheduler;
        final DeviceTaskDataRecord data;

        DeviceFunction(Scheduler scheduler, DeviceTaskDataRecord data) {
            this.scheduler = scheduler;
            this.data = data;
        }

        @Override
        public TaskControlBlock apply(Packet work) {
            if (work == null) {
                Packet pending = data.pending;
                if (pending == null) return scheduler.markWaiting();
                data.pending = null;
                return scheduler.queuePacket(pending);
            }
            data.pending = work;
            return scheduler.holdSelf();
        }
    }

    static final class HandlerFunction implements ProcessFunction {
        final Scheduler scheduler;
        final HandlerTaskDataRecord data;

        HandlerFunction(Scheduler scheduler, HandlerTaskDataRecord data) {
            this.scheduler = scheduler;
            this.data = data;
        }

        @Override
        public TaskControlBlock apply(Packet work) {
            if (work != null) {
                if (work.kind == WORK_PACKET_KIND) {
                    data.workInAdd(work);
                } else {
                    data.deviceInAdd(work);
                }
            }
            Packet workPacket = data.workIn;
            if (workPacket == null) return scheduler.markWaiting();
            int count = workPacket.datum;
            if (count >= DATA_SIZE) {
                data.workIn = workPacket.link;
                return scheduler.queuePacket(workPacket);
            }
            Packet devicePacket = data.deviceIn;
            if (devicePacket == null) return scheduler.markWaiting();
            data.deviceIn = devicePacket.link;
            devicePacket.datum = workPacket.data[count];
            workPacket.datum = count + 1;
            return scheduler.queuePacket(devicePacket);
        }
    }

    static final class IdlerFunction implements ProcessFunction {
        final Scheduler scheduler;
        final IdleTaskDataRecord data;

        IdlerFunction(Scheduler scheduler, IdleTaskDataRecord data) {
            this.scheduler = scheduler;
            this.data = data;
        }

        @Override
        public TaskControlBlock apply(Packet work) {
            data.count = data.count - 1;
            if (data.count == 0) return scheduler.holdSelf();
            if ((data.control & 1) == 0) {
                data.control = data.control / 2;
                return scheduler.release(DEVICE_A);
            }
            data.control = (data.control / 2) ^ 53256;
            return scheduler.release(DEVICE_B);
        }
    }

    static final class WorkerFunction implements ProcessFunction {
        final Scheduler scheduler;
        final WorkerTaskDataRecord data;

        WorkerFunction(Scheduler scheduler, WorkerTaskDataRecord data) {
            this.scheduler = scheduler;
            this.data = data;
        }

        @Override
        public TaskControlBlock apply(Packet work) {
            if (work == null) return scheduler.markWaiting();
            data.destination = data.destination == HANDLER_A ? HANDLER_B : HANDLER_A;
            work.identity = data.destination;
            work.datum = 0;
            for (int i = 0; i < DATA_SIZE; i++) {
                data.count = data.count + 1;
                if (data.count > 26) data.count = 1;
                work.data[i] = 65 + data.count - 1;
            }
            return scheduler.queuePacket(work);
        }
    }

    // ---------------------------------------------------------------- the scheduler
    static final class Scheduler {
        TaskControlBlock taskList = null;
        TaskControlBlock currentTask = null;
        int currentTaskIdentity = 0;
        final TaskControlBlock[] taskTable = new TaskControlBlock[NUM_TYPES];
        int queuePacketCount = 0;
        int holdCount = 0;

        TaskControlBlock findTask(int identity) {
            TaskControlBlock t = taskTable[identity];
            if (t == null) throw new RuntimeException("findTask failed");
            return t;
        }

        TaskControlBlock holdSelf() {
            holdCount++;
            currentTask.taskHolding = true;
            return currentTask.link;
        }

        TaskControlBlock queuePacket(Packet packet) {
            TaskControlBlock t = findTask(packet.identity);
            queuePacketCount++;
            packet.link = null;
            packet.identity = currentTaskIdentity;
            return t.addInputAndCheckPriority(packet, currentTask);
        }

        TaskControlBlock release(int identity) {
            TaskControlBlock t = findTask(identity);
            t.taskHolding = false;
            if (t.priority > currentTask.priority) return t;
            return currentTask;
        }

        TaskControlBlock markWaiting() {
            currentTask.taskWaiting = true;
            return currentTask;
        }

        void createTask(int identity, int priority, Packet work, TaskState state, ProcessFunction fn) {
            TaskControlBlock t = new TaskControlBlock(taskList, identity, priority, work, state, fn);
            taskList = t;
            taskTable[identity] = t;
        }

        void createDevice(int identity, int priority, Packet work, TaskState state) {
            createTask(identity, priority, work, state, new DeviceFunction(this, new DeviceTaskDataRecord()));
        }

        void createHandler(int identity, int priority, Packet work, TaskState state) {
            createTask(identity, priority, work, state, new HandlerFunction(this, new HandlerTaskDataRecord()));
        }

        void createIdler(int identity, int priority, Packet work, TaskState state) {
            createTask(identity, priority, work, state, new IdlerFunction(this, new IdleTaskDataRecord()));
        }

        void createWorker(int identity, int priority, Packet work, TaskState state) {
            createTask(identity, priority, work, state, new WorkerFunction(this, new WorkerTaskDataRecord()));
        }

        Packet createPacket(Packet link, int identity, int kind) {
            return new Packet(link, identity, kind);
        }

        void schedule() {
            currentTask = taskList;
            while (currentTask != null) {
                if (currentTask.isTaskHoldingOrWaiting()) {
                    currentTask = currentTask.link;
                } else {
                    currentTaskIdentity = currentTask.identity;
                    currentTask = currentTask.runTask();
                }
            }
        }

        long start() {
            Packet workQ;

            createIdler(IDLER, 0, null, TaskState.createRunning());

            workQ = createPacket(null, WORKER, WORK_PACKET_KIND);
            workQ = createPacket(workQ, WORKER, WORK_PACKET_KIND);
            createWorker(WORKER, 1000, workQ, TaskState.createWaitingWithPacket());

            workQ = createPacket(null, DEVICE_A, DEVICE_PACKET_KIND);
            workQ = createPacket(workQ, DEVICE_A, DEVICE_PACKET_KIND);
            workQ = createPacket(workQ, DEVICE_A, DEVICE_PACKET_KIND);
            createHandler(HANDLER_A, 2000, workQ, TaskState.createWaitingWithPacket());

            workQ = createPacket(null, DEVICE_B, DEVICE_PACKET_KIND);
            workQ = createPacket(workQ, DEVICE_B, DEVICE_PACKET_KIND);
            workQ = createPacket(workQ, DEVICE_B, DEVICE_PACKET_KIND);
            createHandler(HANDLER_B, 3000, workQ, TaskState.createWaitingWithPacket());

            createDevice(DEVICE_A, 4000, null, TaskState.createWaiting());
            createDevice(DEVICE_B, 5000, null, TaskState.createWaiting());

            schedule();

            return (long) queuePacketCount * 100000 + holdCount;
        }
    }

    static long oneRound() {
        long last = 0;
        for (int n = 0; n < SIMULATIONS; n++) {
            Scheduler s = new Scheduler();
            last = s.start();
        }
        return last;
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
