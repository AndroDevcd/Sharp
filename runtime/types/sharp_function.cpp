//
// Created by bknun on 9/18/2022.
//

#include "sharp_function.h"
#include "../virtual_machine.h"
#include "../util/list_helper.h"
#include "../main.h"

void init_struct(sharp_function *sf) {
    sf->address = 0;
    sf->guid = 0;
    new (&sf->name) string();
    new (&sf->fullName)  string();
    new (&sf->lineTable)  linkedlist<line_data>();
    new (&sf->tryCatchTable)  linkedlist<try_catch_data>();
    sf->owner = nullptr;
    sf->flags = 0;
    sf->bytecode = nullptr;
    sf->fnType = normal_function;
    sf->stackSize = 0;
    sf->paramSize = 0;
    sf->returnType = nullptr;
    sf->arrayReturn = 0;
    sf->sourceFile = 0;
    sf->bytecodeSize = 0;
    sf->delegateAddress = 0;
    sf->spOffset = 0;
    sf->fpOffset = 0;
    sf->frameStackOffset = 0;
    sf->nativeFunc = false;
    sf->nativeGlue = nullptr;
    sf->externC = nullptr;
    sf->callCount = 0;
    sf->loopCount = 0;
    sf->isHighFrequency = false;
    sf->jfunc = nullptr;
    sf->locals = nullptr;
    sf->localCount = 0;
    sf->whose = 0;
}

// The name of a function as a reader knows it. A function written outside any class belongs to its
// module's hidden class: `main#__srt_global.main` is `main#main` to whoever wrote it.
// A name as the reader wrote it: without the class global functions live in, and without what the
// optimizer adds to the name of a function it made from one of theirs - `move$rare` (the rare part
// of a split function), `scale$value`, `operator+$append` (twins) - which runs their code, on their
// lines. (A name the program writes cannot hold a `$`.)
static string name_for_a_reader(const string &fullName) {
    static const string hidden = "__srt_global.";
    string name = fullName;
    size_t at = name.find(hidden);
    if(at != string::npos) name.erase(at, hidden.size());
    size_t lastDot = name.rfind('.');
    size_t made = name.find('$', lastDot == string::npos ? 0 : lastDot);
    if(made != string::npos) name.erase(made);
    return name;
}

// One call of an exception's list of calls:
//
//      Source "/shop/src/till.sharp", line 17, in shop#till.sell()
//
// The file, the line and the function: what a reader goes to. (The function's address and the
// instruction it was at used to follow, `[294] $17`, from the days a crash was looked into by
// hand in the bytecode; sdb and the editor's debugger show all of that now.)
string get_info(sharp_function *sf, Int pc) {
    stringstream ss;
    ss << "\tSource ";
    if(sf->sourceFile != -1 && sf->sourceFile < vm.mf.sourceFiles) {
        ss << "\""; ss << vm.mdata.files.node_at(sf->sourceFile)->data->name << "\"";
    }
    else
        ss << "\"Unknown File\"";

    Int x=0, line=-1, linePos=-1;
    for(Int i = 0; i < sf->lineTable.size; i++) {
        auto info = sf->lineTable.node_at(i)->data;
        if(info.pc >= pc) {
            if(x > 0)
                linePos = x - 1;
            else
                linePos = x;
            break;
        }

        if(!((x+1) < sf->lineTable.size)) {
            linePos = x;
        }
        x++;
    }

    if(linePos != -1 && sf->lineTable.node_at(linePos)) {
        ss << ", line " << (line = sf->lineTable.node_at(linePos)->data.line_number);
    } else
        ss << ", line ?";

    ss << ", in "; ss << name_for_a_reader(sf->fullName) << "(" << (sf->nativeFunc ? "native" : "") << ")";

    if(sf->sourceFile != -1 && line != -1 && vm.mdata.files.size > 0 && vm.mdata.files.node_at(sf->sourceFile)) {
        auto info = get_info(vm.mdata.files.node_at(sf->sourceFile)->data, line);
        if(!info.empty()) ss << info;
    }

    return ss.str();
}