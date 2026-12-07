//
// Created by BraxtonN on 1/22/2018.
//

#include "time.h"
#include <time.h>
#include <chrono>
#include <atomic>
#include <cstdint>
#include "../stdimports.h"

struct tm  tstruct;
int Clock::__os_time(int ty) {
    time_t     now = time(0);
    tstruct = *localtime(&now);
    if(ty==0)
        return tstruct.tm_sec;
    else if(ty==1)
        return tstruct.tm_min;
    else if(ty==2)
        return tstruct.tm_hour;
    else if(ty==3)
        return tstruct.tm_mday;
    else if(ty==4)
        return tstruct.tm_mon;
    else if(ty==5)
        return tstruct.tm_year;
    else if(ty==6)
        return tstruct.tm_wday;
    else if(ty==7)
        return tstruct.tm_yday;
    else if(ty==8)
        return tstruct.tm_isdst;
    else
        return tstruct.tm_sec;
}

/*
* For the VM's own measuring - how long it has waited, how long something took: nanoseconds
* since some fixed moment, counted evenly. It says nothing about the date and never jumps,
* not even forward (realTimeInNSecs follows the date forward).
*/
int64_t Clock::steadyTimeInNSecs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>
            (std::chrono::steady_clock::now().time_since_epoch()).count();
}

/*
* What has to be added to the steady clock to get the time since 1970. It only ever grows.
*/
static std::atomic<int64_t> since_1970_ahead_of_steady(INT64_MIN);

/*
* The total ammount of time in nano seconds
* since Jan 1, 1970 (UTC Format)
*
* ONE time for everything, and it never goes backward: the machine's own time is read through
* the steady clock (which counts on evenly whatever happens to the date) and set forward to the
* date's clock whenever that one is ahead - at the first call, after the machine slept, after
* the date was corrected forward. When the date is corrected BACKWARD the time here goes on
* counting from where it was, so two readings never give a negative amount.
*/
int64_t Clock::realTimeInNSecs()
{
    int64_t steady = std::chrono::duration_cast<std::chrono::nanoseconds>
            (std::chrono::steady_clock::now().time_since_epoch()).count();
    int64_t ahead_now = std::chrono::duration_cast<std::chrono::nanoseconds>
            (std::chrono::system_clock::now().time_since_epoch()).count() - steady;

    int64_t ahead = since_1970_ahead_of_steady.load(std::memory_order_relaxed);
    while(ahead_now > ahead
            && !since_1970_ahead_of_steady.compare_exchange_weak(ahead, ahead_now, std::memory_order_relaxed)) { }
    return steady + (ahead_now > ahead ? ahead_now : ahead);
}