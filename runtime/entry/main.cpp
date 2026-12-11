#include <iostream>
#include "../stdimports.h"
#include "../util/time.h"

#include "../main.h"

// The start of the VM (`sharp`). The compiler is a Sharp program that this VM runs (compiler/).

 Int serializeTime = 0;

#ifdef _WIN32
#include <windows.h>
/**
 * Windows wakes a thread that sleeps or waits with a timeout only every 15.6 milliseconds, so a sleep of 1 ms takes
 * 15 (thread.sleep, a poll with a short timeout, a socket's timeout). It is asked here, once, for 1 ms for this
 * process - which is what the JVM and the browsers do - so a program that waits for a few milliseconds waits for a
 * few. (winmm is looked up when the VM starts, not linked: nothing changes in how the VM is built.)
 */
static void finer_timer() {
    HMODULE winmm = LoadLibraryA("winmm.dll");
    if(winmm == nullptr) return;
    typedef UINT (WINAPI *begin_period)(UINT);
    begin_period begin = (begin_period) GetProcAddress(winmm, "timeBeginPeriod");
    if(begin != nullptr) begin(1);
}
#endif

int main(int argc, const char* argv[]) {
#ifdef _WIN32
    finer_timer();
#endif
    uint64_t past= Clock::steadyTimeInNSecs(),now;
    Int result = 0;

    result = str_start( argc, argv );

    now= Clock::steadyTimeInNSecs();

#ifdef VM_DEBUG
    cout << endl << "Serialized in " << serializeTime << "us\n";
#endif
    // A program's output ends with the program's last line: the VM and the compiler add nothing of
    // their own. (Until 4.0.0r10 every run ended with "Executed in ..us & ..ms" and "vm exiting...".
    // Build with -DSHARP_SHOW_RUN_TIME to get the two lines back, e.g. for timing by hand.)
#ifdef SHARP_SHOW_RUN_TIME
    cout << endl << "Executed in " << NANO_TOMICRO(now-past) << "us & "
             << NANO_TOMILL(now-past) << "ms\n";
    cout << endl << "vm exiting..." << endl;
#endif
    return result;
}