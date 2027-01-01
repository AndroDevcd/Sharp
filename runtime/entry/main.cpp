#include "../main.h"

// The start of the VM (`sharp`). The compiler is a Sharp program that this VM runs (compiler/).

#ifdef _WIN32
#include <windows.h>
/**
 * Windows wakes a thread that sleeps or waits with a timeout only every 15.6 milliseconds, so a sleep of 1 ms takes
 * 15 (thread.sleep, a poll with a short timeout, a socket's timeout). It is asked here, once, for 1 ms for this
 * process - which is what the JVM and the browsers do - so a program that waits for a few milliseconds waits for a
 * few. (winmm is looked up when the VM starts, not linked: nothing changes in how the VM is built.)
 */
static void set_sleep_resolution() {
    HMODULE winmm = LoadLibraryA("winmm.dll");
    if(winmm == nullptr) return;
    typedef UINT (WINAPI *begin_period)(UINT);
    begin_period begin = (begin_period) GetProcAddress(winmm, "timeBeginPeriod");
    if(begin != nullptr) begin(1);
}
#endif

// A program's output ends with the program's last line: the VM adds nothing of its own.
int main(int argc, const char* argv[]) {
#ifdef _WIN32
    set_sleep_resolution();
#endif
    return start_vm(argc, argv);
}
