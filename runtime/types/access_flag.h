//
// Created by BNunnally on 8/31/2021.
//

#ifndef SHARP_ACCESS_FLAG_H
#define SHARP_ACCESS_FLAG_H

#include "../stdimports.h"

enum access_flag {
    flag_none = 0x000,

    flag_public = 0x001,
    flag_private = (flag_public << 1),
    flag_protected = (flag_public << 2),

    flag_override = (flag_public << 3),

    flag_excuse = (flag_public << 4), // this flag excuses a non-nullable fields not being initialized

    flag_local = (flag_public << 5),

    flag_const = (flag_public << 6),
    flag_static = (flag_public << 7),

    flag_stable = (flag_public << 8),
    flag_unstable = (flag_public << 9),

    flag_extension = (flag_public << 10),

    flag_native = (flag_public << 11),

    flag_global = (flag_public << 12),

    // -profile, on a native function or a function of an `extern` block (which has no code of its
    // own to say that it begins and ends): the VM times the call (interrupts/timings.h)
    flag_profiled = (flag_public << 13),
    flag_profile_skipped = (flag_public << 14),     // ... and takes its time out of the table

    // -profile (all, locks): on the function the program starts at - the VM watches the program's `lock` blocks
    // (memory/lock_watch.h)
    flag_watches_locks = (flag_public << 15)
};

void set_flag(uInt &flags, access_flag flag, bool enable);
bool check_flag(uInt flags, access_flag flag);

#endif //SHARP_ACCESS_FLAG_H
