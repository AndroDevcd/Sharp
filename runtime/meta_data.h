//
// Created by bknun on 9/18/2022.
//

#ifndef SHARP_META_DATA_H
#define SHARP_META_DATA_H

#include "stdimports.h"
#include "util/linked_list.h"

struct file_data {
    file_data()
    :
        name(),
        whose(0),
        lines()
    {}

    string name;
    // whose code the file is, as the compiler wrote it (file version 6 on; 0: an older file, not said):
    // 'p' the program's own, 'P' the same in a build that kept every function of the program
    // (sharpc -coverage), 't' a test's, 'l' the standard library's, 'w' written by the compiler.
    // (A folder a project adds with "extern_lib" or -L is the program's own.)
    // The VM never asks; a coverage report goes by it (debugger/coverage).
    char whose;
   linkedlist<string> lines;
};

struct meta_data {
    meta_data()
    :
        files()
    {}

    linkedlist<file_data*> files;
};

void init_struct(file_data *fd);
string get_info(file_data *file, Int line);
string get_line_info(file_data *file, Int line);

#endif //SHARP_META_DATA_H
