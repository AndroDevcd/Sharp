//
// Created by bknun on 9/16/2022.
//

#ifndef SHARP_MAIN_H
#define SHARP_MAIN_H

#include "stdimports.h"

// Reads the VM's options, then loads and runs the program. Returns the program's exit code.
int start_vm(int argc, const char* argv[]);

void error(string message);

#define progname "sharp"
#define rev "r21"
#define progvers "4.1.19" rev

struct options {
    bool jit = true;
};

extern options c_options;
extern string executable;
extern std::list<string> exeArgs;

#endif //SHARP_MAIN_H
