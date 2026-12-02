//
// Created by bknun on 9/18/2022.
//

#include "vm_exception.h"
#include "../virtual_machine.h"
#include "../multitasking/thread/sharp_thread.h"
#include "../memory/garbage_collector.h"
#include "../multitasking/fiber/fiber.h"
#include "../reflect/reflect_helpers.h"
#include "../multitasking/thread_state.h"
#include "../opcode/opcode_macros.h"
#include "../telemetry/telemetry.h"


vm_exception::vm_exception(const char *msg, bool native)
        :
        runtime_error(msg)
{
    err.init(vm.runtime_except, msg, native);
    push_exception();
}

vm_exception::vm_exception(const std::string &__arg, bool native)
        :
        err(vm.runtime_except, __arg, native),
        runtime_error(__arg)
{
    push_exception();
}

vm_exception::vm_exception(sharp_class* throwable, const std::string &__arg, bool native)
        :
        err(throwable, __arg, native),
        runtime_error(__arg)
{
    push_exception();
}

vm_exception::vm_exception(vm_err &err)
        :
        runtime_error("")
{
    this->err.init();
    this->err = err;
}

void fill_stack_trace(string &output) {
    sharp_thread *thread = thread_self;
    if(thread->task->frames)
    {
        uInt functions = 0;
        fiber *task = thread->task;
        frame *frames = task->frames;

        if(task->callFramePtr + 1 < EXCEPTION_PRINT_MAX)
        {
            for(Int i = 0; i < task->callFramePtr; i++) {
                if(functions++ >= EXCEPTION_PRINT_MAX) break;
                output += get_info(&vm.methods[frames[i].returnAddress], frames[i].pc-vm.methods[frames[i].returnAddress].bytecode) + "\n";
            }
        } else {
            for(Int i = (task->callFramePtr + 1) - EXCEPTION_PRINT_MAX; i < task->callFramePtr + 1; i++) {
                if(functions++ >= EXCEPTION_PRINT_MAX) break;
                output += get_info(&vm.methods[frames[i].returnAddress], frames[i].pc-vm.methods[frames[i].returnAddress].bytecode) + "\n";
            }
        }

        output += get_info(&vm.methods[task->current->address], current_pc) + "\n";
    }
}

void dump_stack_trace() {
    string trace;
    fill_stack_trace(trace);
    cout << "Dumped Stack Trace: " << endl << trace << endl;
}

void fill_stack_trace_from_frame_info() {
    auto task = thread_self->task;
    auto stackState = pop_stack_object.o;
    auto methodsField = resolve_field("methods", stackState);
    auto pcField = resolve_field("pc", stackState);

    if(methodsField->o && pcField->o) {
        std::list<KeyPair<Int, Int>> frameInfo;
        for (Int i = 0; i < methodsField->o->size; i++) {
            frameInfo.push_back(KeyPair<Int, Int>(integer_at(methodsField->o, i), integer_at(pcField->o, i)));
        }

        string str;
        fill_stack_trace(str, frameInfo);
        auto stacktrace = &push_stack_object;

        copy_object(stacktrace, create_object(vm.string_class));
        auto dataField = resolve_field("data", stacktrace->o);
        auto strObject = create_object(str.size(), type_int8);

        copy_object(dataField, strObject);

        if (str.size() > 0)
            assign_string_field(strObject, str);
    } else {
        copy_object(&push_stack_object, (sharp_object*) nullptr);
    }
}

// Is this call part of an exception MAKING ITSELF? An exception notes where it is when it is made
// (throwable's `init`, through vm.get_frame_info), so the calls it remembers end with its own
// constructors - of throwable and of every class between it and the one thrown.
static bool makes_the_exception(sharp_function *function) {
    static const string noting = "vm.get_frame_info";
    const string &full = function->fullName;
    if(full.size() >= noting.size() && full.compare(full.size() - noting.size(), noting.size(), noting) == 0) return true;

    bool is_exception = false;
    for(sharp_class *owner = function->owner; owner != nullptr && !is_exception; owner = owner->base) {
        is_exception = owner == vm.throwable;
    }
    if(!is_exception) return false;
    // a constructor has its class's name; the field values and init { } blocks are `init<class>`
    if(function->name == function->owner->name) return true;
    return function->name.compare(0, 5, "init<") == 0;
}

// The calls an exception remembers, the oldest first, ENDING AT THE LINE THAT THREW IT: the calls
// in which the exception made itself are left off the end (Java and Python do the same - the
// last line of a list of calls is where to look).
void fill_stack_trace(string &output, std::list<KeyPair<Int, Int>> frameInfo) {
    while(!frameInfo.empty() && makes_the_exception(&vm.methods[frameInfo.back().key])) {
        frameInfo.pop_back();
    }
    for(KeyPair<Int, Int> &info : frameInfo) {
        output += get_info(&vm.methods[info.key], info.value) + "\n";
    }
}

// An out of memory ends the program - unless the allocation that raises it said just before that
// this one can be caught (memory/tracing_collector.h, OUT OF MEMORY).
static thread_local bool catchableOutOfMemory = false;

void next_out_of_memory_can_be_caught() {
    catchableOutOfMemory = true;
}

void vm_exception::push_exception() {
    TELEMETRY_COUNT(tm_exceptions_thrown)
    sharp_thread *thread = thread_self;
    if(thread != NULL && !err.internal) {

        if(err.handlingClass == vm.out_of_memory_except) {
            bool fatal = !catchableOutOfMemory;
            catchableOutOfMemory = false;

            if(fatal) print_memory_diagnostics();
            if(thread->task != NULL && thread->task != NULL) {
                /*
                 * The exception object was made when the VM started: there may be
                 * no memory for one now.
                 */
                guard_mutex(thread->mut);
                copy_object(&thread->task->exceptionObject, &vm.memoryExcept);

                string str;
                fill_stack_trace(str);
                object *field = resolve_field("stack_trace", thread->task->exceptionObject.o);

                if (field) {
                    copy_object(field, create_object(vm.string_class, true));
                    object *dataField = resolve_field("data", field->o);

                    if (dataField != NULL) {
                        copy_object(dataField, create_object(str.size(), type_int8, true));

                        for (Int i = 0; i < str.size(); i++) {
                            set_integer_at(dataField->o, i, str[i]);
                        }
                    }
                }
            }

            // If there is no memory left at all we exit
            if(fatal) sendSignal(thread->signal, tsig_kill, 1);
            return;
        }

        copy_object(&thread->task->exceptionObject, create_object(err.handlingClass));
        object *msg = resolve_field("message", thread->task->exceptionObject.o);
        object *info = resolve_field("frame_info", thread->task->exceptionObject.o);
        copy_object(msg, create_object(err.message.size(), type_int8));

        for (Int i = 0; i < err.message.size(); i++) {
            set_integer_at(msg->o, i, err.message[i]);
        }

        auto frameInfo = get_frame_info(thread->task);
        copy_object(info, create_object(vm.stack_sate));

        object *pc = resolve_field("pc", info->o);
        object *methods = resolve_field("methods", info->o);
        copy_object(pc, create_object(frameInfo.size(), type_int64));
        copy_object(methods, create_object(frameInfo.size(), type_int64));

        Int i = 0; // here we assign frame info to the fields
        for(auto frame : frameInfo) {
            set_integer_at(methods->o, i, frame.key);
            set_integer_at(pc->o, i, frame.value);

            i++;
        }
    }
}

recursive_mutex exceptionMut;
void print_thrown_exception() {
    guard_mutex(exceptionMut)
    auto thread = thread_self;
    fiber *task = thread_self->task;

    if(hasSignal(thread->signal, tsig_except) && thread->task) {
        auto frameInfo = resolve_field("frame_info", task->exceptionObject.o);
        auto message = resolve_field("message", task->exceptionObject.o);
        auto stackTrace = resolve_field("stack_trace", task->exceptionObject.o);
        sharp_class *exceptionClass = NULL;
        if(task->exceptionObject.o != NULL)
            exceptionClass = &vm.classes[CLASS(task->exceptionObject.o->info)];


        cout << "Unhandled exception on thread " << thread->name << " (most recent call last):\n";
        if(stackTrace != NULL && stackTrace->o != NULL){
            auto data = resolve_field("data", stackTrace->o);

            if(data != NULL) {
                cout << read_string_value(data->o);
            }
        } else if(frameInfo && frameInfo->o) {
            if(((task->sp - task->stack) + 1) >= task->stackLimit) {
                task->sp = task->stack - 1;
            }

            if(exceptionClass != NULL && exceptionClass->guid != vm.out_of_memory_except->guid) {
                copy_object(&(++task->sp)->obj, frameInfo);
                fill_stack_trace_from_frame_info();

                auto exceptionString = pop_stack_object.o;
                auto data = resolve_field("data", exceptionString);
                if(data) cout << read_string_value(data->o);
            }
        }

        sendSignal(thread->signal, tsig_except, 0);
        // the exception's class, then what it said - `illegal_state_exception: the till is closed` - or the
        // class alone for one that says nothing (as Python and Java end theirs)
        string said = message != NULL ? read_string_value(message->o) : "";
        cout << endl << (exceptionClass != NULL ? exceptionClass->name : "");
        if(!said.empty()) cout << ": " << said;
        cout << "\n";

        // nobody caught an out of memory: what memory looked like
        // (one that stopped the thread at once has printed it already: push_exception)
        if(exceptionClass != NULL && exceptionClass->guid == vm.out_of_memory_except->guid
           && !hasSignal(thread->signal, tsig_kill))
            print_memory_diagnostics();
    }
}
