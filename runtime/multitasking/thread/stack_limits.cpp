//
// Created by bknun on 9/16/2022.
//
#include "stack_limits.h"
#include "thread_controller.h"
#include "sharp_thread.h"
#include "../../memory/memory_helpers.h"
#include "../../virtual_machine.h"
#include "../fiber/fiber.h"
#include "../../reflect/reflect_helpers.h"

size_t threadStackSize = STACK_SIZE;
size_t virtualStackSize = INTERNAL_STACK_SIZE;

bool valid_stack_size(uInt stackSize) {
    return stackSize >= STACK_MIN;
}

bool valid_internal_stack_size(uInt stackSize) {
    return stackSize >= INTERNAL_STACK_MIN;
}

void initialize_main_thread_stack(std::list<string>& appArgs) {
    sharp_thread *main = get_main_thread();
    const short MIN_ARGS = 5;
    Int size = MIN_ARGS+appArgs.size();
    object *argsObject = &(++main->task->sp)->obj;
    Int iter=0;

    stringstream ss;
    ss << vm.mf.target;
    string str = ss.str();

    copy_object(argsObject, create_object(size));

    argsObject->o->set_object_at(iter++, create_string(vm.mf.application));
    argsObject->o->set_object_at(iter++, create_string(vm.mf.version));
    argsObject->o->set_object_at(iter++, create_string(str));


#ifdef WIN32_
    str = ("win");
#endif
#ifdef POSIX_
    str = ("posix");
#endif
    argsObject->o->set_object_at(iter++, create_string(str));

    copy_object(argsObject->o->slot_at(iter++), create_object(vm.thread_class));
    sharp_object *mainThread = argsObject->o->object_at(iter-1);
    main->currentThread.o = mainThread;

    set_number_field(mainThread, "native_handle", 0);

    copy_object(resolve_field("name", mainThread), create_string("main"));


    set_number_field(mainThread, "started", true);

    set_number_field(mainThread, "stack_size", threadStackSize);

    /*
     * Assign program args to be passed to main
     */
    for(auto arg : appArgs) {
        argsObject->o->set_object_at(iter++, create_string(arg));
    }

    appArgs.clear();
}
