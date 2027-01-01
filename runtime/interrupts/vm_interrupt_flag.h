//
// Created by bknun on 9/16/2022.
//

#ifndef SHARP_VM_INTERRUPT_FLAG_H
#define SHARP_VM_INTERRUPT_FLAG_H

enum interrupt_flag
{
    OP_NOP     = 0x0,
    OP_PRINTF     = 0x1,
    OP_OS_TIME     = 0x2,
    OP_GC_EXPLICIT     = 0x3,
    OP_GC_LOW     = 0x4,
    OP_GC_COLLECT     = 0x5,
    OP_GC_SLEEP     = 0x6,
    OP_GC_WAKEUP     = 0x7,
    OP_GC_KILL     = 0x8,
    OP_GC_STATE     = 0x9,
    OP_GUI     = 0xa,
    OP_NAN_TIME     = 0xb,
    OP_THREAD_START     = 0xc,
    OP_THREAD_JOIN     = 0xd,
    OP_THREAD_INTERRUPT     = 0xe,
    OP_THREAD_CREATE     = 0x10,
    OP_THREAD_PRIORITY     = 0x11,
    OP_THREAD_SUSPEND     = 0x12,
    OP_THREAD_UNSUSPEND     = 0x13,
    OP_THREAD_CURRENT     = 0x15,
    OP_THREAD_ARGS     = 0x16,
    OP_THREAD_SET_CURRENT   = 0x17,
    OP_MATH     = 0x18,
    OP_RANDOM_INT     = 0x19,
    OP_SYSTEM_EXE     = 0x1a,
    OP_KBHIT     = 0x1b,
    OP_YIELD     = 0x1c,
    OP_EXIT     = 0x1d,
    OP_MEMORY_LIMIT     = 0x1e,
    OP_MEMORY     = 0x1f,
    OP_ABS_PATH     = 0x20,
    OP_MEM_COPY     = 0x21,
    OP_INVERT     = 0x22,
    OP_FILE_ACCESS     = 0x24,
    OP_FILE_ATTRS     = 0x25,
    OP_FILE_UPDATE_TM     = 0x26,
    OP_FILE_SIZE     = 0x27,
    OP_FILE_CREATE     = 0x28,
    OP_FILE_DELETE     = 0x29,
    OP_GET_FILES     = 0x2a,
    OP_CREATE_DIR     = 0x2b,
    OP_DELETE_DIR     = 0x2c,
    OP_UPDATE_FILE_TM     = 0x2d,
    OP_CHMOD     = 0x2e,
    OP_READ_FILE     = 0x2f,
    OP_RENAME_FILE     = 0x30,
    OP_WRITE_FILE     = 0x31,
    OP_DISK_SPACE     = 0x32,
    OP_SIZEOF     = 0x33,
    OP_FLUSH     = 0x34,
    OP_GET_FRAME_INFO     = 0x35,
    OP_GET_STACK_TRACE     = 0x36,
    OP_COPY     = 0x37,
    OP_CORES     = 0x38,
    OP_LOAD_LIBRARY     = 0x39,
    OP_FREE_LIBRARY     = 0x3a,
    OP_LINK_FUNC     = 0x3b,
    OP_RANDOM_INT_RANGED     = 0x3f,
    OP_RANDOM_DOUBLE    = 0x40,
    OP_RANDOM_DOUBLE_RANGED  = 0x41,
    OP_RANDOM_SEED     = 0x42,
    OP_STRTOD     = 0x43,
    OP_DELAY      = 0x44,
    OP_FIBER_START      = 0x45,
    OP_FIBER_SUSPEND      = 0x46,
    OP_FIBER_UNSUSPEND      = 0x47,
    OP_FIBER_KILL      = 0x48,
    OP_FIBER_BIND      = 0x49,
    OP_FIBER_BOUND_COUNT     = 0x4a,
    OP_FIBER_STATE     = 0x4b,
    OP_FIBER_CURRENT     = 0x4c,
    OP_SERIALIZE     = 0x4d,
    OP_DESERIALIZE     = 0x4e,
    OP_CURRENT_DIRECTORY = 0x4f,
    OP_STRTOL = 0x50,
    OP_REFLECT_FACTS = 0x51,         // pop: b, a, a kind; push: numbers about the program (interrupts/reflection.cpp)
    OP_REFLECT_TEXT = 0x52,          // pop: b, a, a kind; push: a name
    OP_PROGRAM_PATH = 0x53,          // push: the whole path of the program file the VM is running
    OP_OS_NAME = 0x54,               // push: the operating system the VM runs on, "win" or "posix"
    OP_RUNTIME_PATH = 0x55,
    OP_C_LIBRARY = 0x56,             // pop: where a C library is, pop: the library's name (cffi/c_bind.h)
    OP_C_LINK_ALL = 0x57,
    OP_C_KEEP = 0x58,                // pop: a function C will call after the call it is handed to (cffi/c_callback.h)
    OP_C_DROP = 0x59,
    OP_C_SERVE_ONE = 0x5a,           // run one call from a thread C started; push: an array of 1 item to go on, of none to stop
    OP_C_SERVE_START = 0x5b,
    OP_REFLECT_NEW = 0x5c,           // pop: a count, a class's number; push: an object of the class (count < 0) or an array of them
    OP_REFLECT_PUT = 0x5d,           // pop: a value, an object, a field's place, a class's number: the field is given the value
    OP_REFLECT_GET = 0x5e,           // pop: an object, a field's place, a class's number; push: the field's value
    OP_REFLECT_CLASS_OF = 0x5f,      // pop: an object; push: what it is
    OP_REFLECT_FIND = 0x60,          // pop: a class's full name; push: its number
    OP_REFLECT_SPREAD = 0x61,        // pop: a function's number, a list of arguments; push: each argument, for the call that follows
    OP_REFLECT_BOX = 0x62,           // pop: a function's number; the result of its call becomes an object
    OP_SIGNAL_WATCH = 0x63,          // ebx: which signal, ecx: 1 hear about it / 0 let it end the program again (sig_handler.h)
    OP_SIGNAL_TAKE = 0x64,           // ebx: how many milliseconds to wait; ebx: the signal that came, 0 for none
    OP_PRINT_BYTES = 0x65,           // pop: an array of characters, printed whole; ebx: +1 a line end after it, +2 to the error output (stderr)
    OP_GC_YOUNG = 0x66,              // ask for a minor collection, in either mode (memory/tracing_collector.h, MANUAL MODE)
    OP_GC_FACT = 0x67,               // ebx: which number about the collector; ebx: the number (tgc_fact)
    OP_MEMORY_HOOK = 0x68,           // ebx: a command of the out of memory hook, ecx: milliseconds; ebx: its answer (tgc_memory_hook)
    OP_WHOLE_TEXT = 0x69,            // ebx: a whole number, ecx: 1 when it is unsigned; push: its digits (never by way of a decimal)
    OP_CONSOLE_COLORS = 0x6a,        // cmt: 1 when what the program prints goes to a console that shows colours (termios.h)
    OP_ATOMIC_NUMBER = 0x6b,         // pop: the cell (an array of one 8-byte number); ebx: the operation, ecx, egx: its values; ebx: the answer (atomics.cpp)
    OP_TEXT_PLUS_WHOLE = 0x6d,       // pop: a text; ebx: a whole number, ecx: 1 when it is unsigned; push: the text with its digits behind it (text_numbers.cpp)
    OP_TEXT_PLUS_DECIMAL = 0x6e,     // pop: a text; ebx: a decimal; push: the text with the number behind it, written the shortest way
    OP_PARSE_WHOLE = 0x6f,           // pop: a text; ecx: 1 it is a whole number (ebx), 2 one of more than 18 digits, 0 it is none
    OP_TEXT_SAME = 0x70,             // pop: two texts; ecx: 1 when they hold the same characters (text_bytes.cpp)
    OP_TEXT_FIND_CHAR = 0x71,        // pop: a text; ebx: a character, ecx: from, egx: up to (below 0: the end); ebx: where it is, or -1
    OP_TEXT_FIND_TEXT = 0x72,        // pop: the text looked for, the text; ecx: from; ebx: where it is, or -1
    OP_TEXT_HASH = 0x73,             // pop: a text; ebx: the number string.hash() gives
    OP_TEXT_CASE = 0x74,             // top: a text, replaced by a copy (a string); ecx: 1 a-z become A-Z, 0 A-Z become a-z
    OP_ATOMIC_REFERENCE = 0x6c,      // pop: the objects of the operation, then the cell (an array of one object); ebx: the operation; push / ebx: the answer
    OP_RESIZED = 0x75,               // pop: a length, an array; push: a new array of that length, the old elements copied (native/memory_copy.cpp)
    OP_TEXT_OF = 0x76,               // pop: a text; ebx: from, ecx: up to; push: a new string of those characters (text_bytes.cpp)
    OP_TEXT_JOINED = 0x77,           // pop: the second text, the first; push: a new string of the two, one after the other
    OP_REFLECT_NOTES = 0x78,         // pop: b, a; top: the kind, replaced by the annotation list of that class / field / function (annotations.cpp)
    OP_REFLECT_NOTE = 0x79,          // pop: a list (or null), b, a, the kind: the annotation list of that class / field / function from now on
    OP_NATIVE_LIBRARY = 0x7a,        // ebx: which function of the native library (fingerprints, CRC-32, DEFLATE); the rest by function (native_library.cpp)
    OP_TIMED_ENTER = 0x7b,           // ebx: the address of a timed function that begins (timings.cpp)
    OP_TIMED_LEAVE = 0x7c,           // ebx: the address of the timed function (or the number of the name) that ends
    OP_TIMINGS = 0x7d,               // ebx: what is asked about the timings - a block under a name begins, the table, forget ... (timings.cpp)
    OP_MACHINE_ID = 0x80,            // push: what the MACHINE is, whatever this VM is: "x86-64", "x86-32", "arm64", "arm32" or "unknown" (process.cpp)
    OP_PLATFORM_ID = 0x7f,           // push: the platform the VM was compiled for ("windows-x64", "linux-arm64" ...); ebx: its bits (32 / 64), ecx: its processor (1 x86, 2 arm, 0 other) (process.cpp)
    OP_IDENTITY = 0x7e,              // pop: an object; ebx: where it is in memory - its identity while it lives (0 for null; reflection.cpp)
    OP_GC_EXPLICIT_ONE_THREAD = 0x82, // gc_explicit, marked by one thread however large the heap: gc.collect(false) (tracing_collector.cpp, PARALLEL MARKING)
    OP_FIBER_POOL = 0x83,            // ebx: 0 how many bytes the pool of finished fibers holds, 1 empty it at its next use; ebx: the bytes held now (fiber.cpp)
    OP_SCHED_TIME = 0x81,            // bmr: the scheduler's clock in nanoseconds - steady, and standing still while a debugger holds the
                                     // program: the clock a delay goes by, for deadlines; not for telling the time (time.cpp)
    OP_C_STRUCT_SIZE = 0x84,         // pop: an object of a struct class; ebx: how many bytes C has for the struct (cffi/c_bind.h)
    OP_C_STRUCT_COPY = 0x85,         // pop: an array of bytes, an object of a struct class; ebx: 0 the object's fields are laid out
                                     // into the array as C's bytes, 1 the array's bytes are read back into the fields
    OP_C_STRUCT_AT = 0x86,           // pop: an object of a struct class; ecx: an address; ebx: 0 the struct C has there is read into
                                     // the object's fields, 1 the fields are laid out there
};

#endif //SHARP_VM_INTERRUPT_FLAG_H
