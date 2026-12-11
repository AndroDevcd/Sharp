//
// System interrupts about the process and the machine it runs on: do nothing,
// run a shell command, end the program, name the OS, find the program's path.
//
// Moved verbatim from the old switch in virtual_machine.cpp (OP_NOP,
// OP_SYSTEM_EXE, OP_EXIT, OP_OS_NAME, OP_PROGRAM_PATH). See interrupt_internal.h
// for what a handler is.
//
#include "interrupt_internal.h"
#include "../sig_handler.h"

// For asking the OS the path of THIS binary (see op_runtime_path). Each system
// has its own call; _WIN32 is the real predefined macro (same one sni_runtime.cpp
// uses to pick LoadLibrary over dlopen).
#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <climits>
#else
#include <unistd.h>
#include <sys/utsname.h>
#include <climits>
#endif

// nop(): do nothing. Kept as a real interrupt so a no-op has somewhere to go.
void op_nop(Int interrupt) {
}

//
// system(command): run a command through the OS shell and wait for it. The
// command string is popped; its exit code goes in CMT. The wait is a gc-safe
// region so the collector may run while the child runs.
//
void op_system(Int interrupt) {
    auto task = thread_self->task;
    auto str = pop_stack_object.o;
    if(str != NULL && str->holds_numbers()) {
        string cmd;
        cmd = read_string_value(str);
        console_output_flush();     // (the command writes to the same screen: ours first)
        gc_safe_region waitingForCommand;
        registers[CMT].i = system(cmd.c_str());
    } else
        throw vm_exception(vm.nullptr_except, "");
}

//
// exit(code): end the program with an exit code (popped off the stack). With a
// profiling build it dumps this thread's profile first, then shuts the VM down.
//
void op_exit(Int interrupt) {
    auto task = thread_self->task;
#ifdef SHARP_PROF_
    thread_self->tprof->endtm=Clock::steadyTimeInNSecs();
    thread_self->tprof->profile();
    thread_self->tprof->dump();

#endif
    task->exitVal = (int)pop_stack_number.i;
    vm.exitCalled = true;
    shutdown();
}

//
// os_name(): push the operating system the VM runs on, "win" or "posix". It is
// ASKED FOR, not only handed to the program's start function, because classes
// decide things by it while their static parts are set up (the file class picks
// its file system) - and that runs before the start function has stored anything.
//
//
// Signals the program asked to hear about (sig_handler.h; the library: std.system signals).
//
//   signal_watch: EBX = which signal (1 Ctrl+C, 2 asked to end, 3 terminal closed),
//                 ECX = 1 to hear about it, 0 to let it end the program again
//   signal_take:  EBX = how long to wait, in milliseconds; EBX = the signal that came, 0 for none.
//                 The wait is a gc-safe region: the thread touches no objects.
//
void op_signal_watch(Int interrupt) {
    watch_signal((int)registers[EBX].i, registers[ECX].i != 0);
}

void op_signal_take(Int interrupt) {
    registers[EBX].i = take_signal(registers[EBX].i);
}

void op_os_name(Int interrupt) {
    auto task = thread_self->task;
#ifdef WIN32_
    string name = "win";
#else
    string name = "posix";
#endif
    copy_object(&push_stack_object, create_string(name));
}

//
// platform_id(): push the platform THIS VM WAS COMPILED FOR, from the compiler's own macros (what `uname -m` says is the
// machine's business, and a 32-bit Raspberry Pi OS often runs a 64-bit kernel: only the binary knows what it is).
//      push "windows-x64" | "linux-x64" | "linux-arm64" | "linux-arm32" | "linux-x86" | "unknown-<os>-<cpu>"
//      ebx: the bits of a pointer (32 / 64);  ecx: the processor family, 1 x86, 2 arm, 0 any other
// The words are the ones of the release zips (sharp-<version>-<platform>.zip).
//
void op_platform_id(Int interrupt) {
    auto task = thread_self->task;
#if defined(_WIN32)
    const char *os = "windows";
#elif defined(__linux__)
    const char *os = "linux";
#elif defined(__APPLE__)
    const char *os = "mac";
#else
    const char *os = "other";
#endif
#if defined(__x86_64__) || defined(_M_X64)
    const char *cpu = "x64"; Int family = 1;
#elif defined(__i386__) || defined(_M_IX86)
    const char *cpu = "x86"; Int family = 1;
#elif defined(__aarch64__) || defined(_M_ARM64)
    const char *cpu = "arm64"; Int family = 2;
#elif defined(__arm__) || defined(_M_ARM)
    const char *cpu = "arm32"; Int family = 2;
#else
    const char *cpu = "other"; Int family = 0;
#endif
    string id = string(os) + "-" + cpu;
    bool known = id == "windows-x64" || id == "linux-x64" || id == "linux-arm64" || id == "linux-arm32" || id == "linux-x86";
    if(!known) id = string("unknown-") + os + "-" + cpu;
    registers[EBX].i = (Int)(sizeof(void *) * 8);
    registers[ECX].i = family;
    copy_object(&push_stack_object, create_string(id));
}

//
// machine_id(): push what the MACHINE is - the hardware as the system reports it, not what this VM was compiled for (a 32-bit
// VM on a 64-bit kernel or a 64-bit Windows says the 64-bit machine). No process is started.
//      "x86-64" | "x86-32" | "arm64" | "arm32" | "unknown"      (the cpu words of the platform ids: x64 is x86-64 here)
//   Windows: IsWow64Process2 (the native machine, also under emulation) when the system has it, else GetNativeSystemInfo.
//   POSIX:   the machine field of uname(2): x86_64, i386..i686, aarch64 / arm64, armv7l, armv8l, arm...
//
static const char *machine_word_of_uname(const std::string &machine) {
    if(machine == "x86_64" || machine == "amd64") return "x86-64";
    if(machine == "i386" || machine == "i486" || machine == "i586" || machine == "i686" || machine == "x86") return "x86-32";
    if(machine == "aarch64" || machine == "arm64" || machine == "aarch64_be") return "arm64";
    if(machine.compare(0, 3, "arm") == 0) return "arm32";
    return "unknown";
}

void op_machine_id(Int interrupt) {
    auto task = thread_self->task;
    const char *word = "unknown";
#ifdef _WIN32
    typedef BOOL (WINAPI *wow64_2_fn)(HANDLE, USHORT *, USHORT *);
    wow64_2_fn wow64_2 = (wow64_2_fn)GetProcAddress(GetModuleHandleA("kernel32.dll"), "IsWow64Process2");
    USHORT process_machine = 0, native_machine = 0;
    if(wow64_2 && wow64_2(GetCurrentProcess(), &process_machine, &native_machine) && native_machine != 0) {
        if(native_machine == 0x8664) word = "x86-64";
        else if(native_machine == 0x014c) word = "x86-32";
        else if(native_machine == 0xAA64) word = "arm64";
        else if(native_machine == 0x01c4 || native_machine == 0x01c0) word = "arm32";
    } else {
        SYSTEM_INFO info;
        GetNativeSystemInfo(&info);
        switch(info.wProcessorArchitecture) {
            case 9: word = "x86-64"; break;     // PROCESSOR_ARCHITECTURE_AMD64
            case 0: word = "x86-32"; break;     // INTEL
            case 12: word = "arm64"; break;     // ARM64
            case 5: word = "arm32"; break;      // ARM
            default: break;
        }
    }
#else
    struct utsname name;
    if(uname(&name) == 0) word = machine_word_of_uname(name.machine);
#endif
    copy_object(&push_stack_object, create_string(word));
}

//
// program_path(): push the whole path of the program file the VM is running, so
// a program can find what is installed beside it (its native libraries:
// load_library(program_folder() + "/foo")) wherever it is started from.
//
void op_program_path(Int interrupt) {
    auto task = thread_self->task;
    string absolute;
    File::resolvePath(executable, absolute);
    copy_object(&push_stack_object, create_string(absolute));
}

//
// runtime_path(): push the whole path of the `sharp` RUNTIME binary itself -
// not the program it is running (that is program_path()). A library that ships
// WITH the install, like the GUI's native backend, sits beside this binary, so
// std.gui loads it from runtime_folder() no matter where the user's program is
// or where it is started from. We ask the OS for our own path (/proc/self/exe on
// Linux, GetModuleFileName on Windows, _NSGetExecutablePath on macOS); if the OS
// will not say, we fall back to how the program was found.
//
void op_runtime_path(Int interrupt) {
    auto task = thread_self->task;
    string path;
#ifdef _WIN32
    char buf[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, buf, MAX_PATH);
    if(n > 0) path.assign(buf, (size_t)n);
#elif defined(__APPLE__)
    char buf[PATH_MAX];
    uint32_t size = sizeof(buf);
    if(_NSGetExecutablePath(buf, &size) == 0) path = buf;
#else
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if(n > 0) path.assign(buf, (size_t)n);
#endif
    if(path.empty())                       // last resort (very old/odd systems)
        File::resolvePath(executable, path);

    copy_object(&push_stack_object, create_string(path));
}
