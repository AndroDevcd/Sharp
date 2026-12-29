//
// A REGISTER FOR EVERY VALUE, THE BUSIEST FIRST (layout.h).
//
// The values are taken in the order of their weight: how often they are used, a use inside a loop counting eight
// times one outside it (live_ranges.cpp). For each:
//
//      a register a PARTNER already lives in, and that is free wherever this value is needed?     that one
//      any register of its kind that is free wherever it is needed?                               that one
//      none?                                                                                      it lives in memory
//
// "Free wherever it is needed": no value already in the register has a stretch that overlaps one of this value's.
// So what is used most gets a register first, and what is left over when they are all taken was used least.
//
// PARTNERS are values that are better off in the same register, because then a move disappears:
//      a JOIN and each value it chooses from       the move on the way into the JOIN's block
//      a result and the operation's first input    "result = first input" before the operation
// (the second only when the two do not overlap - when this operation is the last to read that input).
// A value that gets a register brings its partners into it at once, where the register is free for them
// (bring_partners_along); and partners that both end up in memory share one place of the machine frame the same
// way (memory_home).
//
// NOT EVERY VALUE WANTS A REGISTER
//      a constant                          is written into the instruction that uses it
//      a value only frame states name      is only read if the code falls back: it lives in memory
//
// WHERE "MEMORY" IS (memory_home): what the function was entered with is in the fiber's stack or the VM's register
// array already and stays there; anything else gets a place of its own in the machine frame.
//

#include "layout.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../../../virtual_machine.h"
#include <algorithm>
#include <sstream>

namespace optimizing {

location fiber_home_of(const operation &o) {
    location home;
    home.number = (int) o.number;
    switch(o.kind) {
        case ENTRY_NUMBER: case AFTER_CALL_NUMBER:          home.where = location::SLOT_NUMBER; break;
        case ENTRY_REFERENCE: case AFTER_CALL_REFERENCE:    home.where = location::SLOT_REFERENCE; break;
        case ENTRY_REGISTER: case AFTER_CALL_REGISTER:      home.where = location::VM_REGISTER; break;
        default:                                            home.where = location::NOWHERE; home.number = 0; break;
    }
    return home;
}

namespace {

struct allocator {
    const function_form &form;
    function_layout &layout;
    std::vector<bool> used_by_an_operation;             // by value: something other than a frame state uses it
    std::vector<std::vector<value_id>> partners;        // by value: see the top of this file
    // by kind (0 whole, 1 decimal), by register: the values that live there
    std::vector<std::vector<std::vector<value_id>>> in_register;
    struct fiber_write {
        int position;
        const frame_state *state;
        bool is_call;
        value_id operation;
        int first_slot_of_callee;
    };
    std::vector<fiber_write> fiber_writes;
    int first_for_references_only;                      // the whole registers from this one on hold references only (layout.h)
    std::vector<std::vector<value_id>> in_place;        // by place of the machine frame: the values that live there (memory_home)
    std::vector<bool> waits_for_its_turn;               // by value: it is to get a register or a place, and has neither yet
    bool few_registers;                                 // (layout.h, register_counts::few)

    allocator(const function_form &form, const register_counts &registers, function_layout &layout)
        : form(form), layout(layout), used_by_an_operation(form.operations.size(), false), partners(form.operations.size()) {
        in_register.push_back(std::vector<std::vector<value_id>>((size_t) registers.whole));
        in_register.push_back(std::vector<std::vector<value_id>>((size_t) registers.decimal));
        first_for_references_only = registers.whole - registers.for_references_only;
        few_registers = registers.few;
    }

    /**
     * How early a value's turn comes: the higher, the sooner.
     *
     * By its weight - what is used most gets a register first. That is right while there are registers to go round.
     * WHERE THEY ARE FEW it hands every register to the few values that live all through a loop, and the many that
     * live for one or two operations between them - made, read, gone - all go through memory, each a store and a
     * load. But those short values can take turns in ONE register. So there the turn goes by weight for each
     * position the value holds its register: the short values come first and crowd into the first registers, and
     * the long ones get the registers that are left whole.
     */
    double turn_of(value_id id) {
        const live_range &range = layout.ranges[(size_t) id];
        if(!few_registers) return range.weight;
        const int positions = positions_of(id);
        return range.weight / (positions > 0 ? positions : 1);
    }

    /** for how many positions of the line the value is needed */
    int positions_of(value_id id) {
        int positions = 0;
        for(const stretch &one : layout.ranges[(size_t) id].stretches) positions += one.last - one.first + 1;
        return positions;
    }

    /**
     * WHERE REGISTERS ARE FEW: THE VALUES A JOIN TIES TOGETHER TAKE THEIR TURN TOGETHER, the longest-lived first.
     *
     * A value that goes round a loop is a JOIN at the loop's top - needed all through the loop - and short values
     * that flow into it at the bottom. Each by itself (turn_of), the short ones come first and settle in a register
     * that is busy elsewhere in the loop; the long one cannot follow them there, and the value changes its place
     * every time round. So all of them wait for the turn of the one that needs its register longest, that one is
     * placed first - in a register that is free for the whole of it - and brings the others along.
     *
     * Gives back, by value, the turn it is placed at (`turns`) and how long it is needed (`lengths`).
     */
    void turns_by_family(const std::vector<value_id> &values, std::vector<double> &turns, std::vector<int> &lengths) {
        turns.assign(form.operations.size(), 0);
        lengths.assign(form.operations.size(), 0);
        for(value_id id : values) {
            turns[(size_t) id] = turn_of(id);
            lengths[(size_t) id] = positions_of(id);
        }
        if(!few_registers) return;

        // which family a value is of: the values a JOIN chooses from are of the JOIN's
        std::vector<value_id> family(form.operations.size());
        for(size_t v = 0; v < family.size(); v++) family[v] = (value_id) v;
        auto head_of = [&](value_id id) {
            while(family[(size_t) id] != id) id = family[(size_t) id] = family[(size_t) family[(size_t) id]];
            return id;
        };
        for(value_id id : values) {
            for(value_id input : form.of(id).joined) {
                if(waits_for_its_turn[(size_t) input]) family[(size_t) head_of(input)] = head_of(id);
            }
        }
        // the one of each family that is needed longest, and its turn for all of them
        std::vector<value_id> longest(form.operations.size(), NO_ID);
        for(value_id id : values) {
            value_id &so_far = longest[(size_t) head_of(id)];
            if(so_far == NO_ID || lengths[(size_t) id] > lengths[(size_t) so_far]) so_far = id;
        }
        for(value_id id : values) turns[(size_t) id] = turn_of(longest[(size_t) head_of(id)]);
    }

    static bool is_constant(operation_kind kind) {
        return kind == WHOLE_CONSTANT || kind == DECIMAL_CONSTANT || kind == NULL_REFERENCE || kind == UNWRITTEN;
    }

    void make_partners(value_id a, value_id b) {
        partners[(size_t) a].push_back(b);
        partners[(size_t) b].push_back(a);
    }

    void find_uses_and_partners() {
        for(const block &one : form.blocks) {
            for(value_id id : one.operations) {
                const operation &o = form.of(id);
                for(value_id input : o.inputs) if(input != NO_ID) used_by_an_operation[(size_t) input] = true;
                for(value_id input : o.joined) {
                    used_by_an_operation[(size_t) input] = true;
                    make_partners(id, input);
                }
                if(o.gives != NO_VALUE && o.inputs[0] != NO_ID) make_partners(id, o.inputs[0]);
            }
        }
    }

    /**
     * The places where the code writes a frame state to the fiber's memory and then GOES ON: a call, a safe point
     * (whose slow way lets the VM look and comes back), and the making of an object (which asks the runtime when it
     * cannot do it alone). Where each stands in the line, its state, and - for a call - the first frame slot the
     * callee owns.
     */
    void find_fiber_writes() {
        for(const block &one : form.blocks) {
            for(value_id id : one.operations) {
                const operation &o = form.of(id);
                if(o.kind != CALL && o.kind != SAFE_POINT && !makes_an_object(o.kind)) continue;
                fiber_write write;
                write.position = layout.position[(size_t) id];
                write.state = &form.states[(size_t) o.state];
                write.is_call = o.kind == CALL;
                write.operation = id;
                write.first_slot_of_callee = write.is_call ? write.state->top - vm.methods[o.number].fpOffset : 0;
                fiber_writes.push_back(write);
            }
        }
    }

    /** is the value needed both before and behind position `at`? (read AT it does not count: that is before) */
    bool is_needed_across(value_id id, int at) {
        for(const stretch &one : layout.ranges[(size_t) id].stretches) {
            if(one.first <= at && one.last >= at + 2) return true;
        }
        return false;
    }

    /**
     * Does the fiber's memory at `home` hold the value for as long as it is needed? Not when it is needed across a
     * place that changes that memory (find_fiber_writes):
     *      the frame state names ANOTHER value for that slot or VM register    it is written there, and stays
     *      a call, and `home` is a VM register                                 the callee may change every one
     *      a call, and `home` is a slot the callee owns                        its arguments, and everything above
     */
    bool stays_in_fiber_memory(value_id id, const location &home) {
        for(const fiber_write &write : fiber_writes) {
            if(!is_needed_across(id, write.position)) continue;
            if(write.is_call && (home.where == location::VM_REGISTER || home.number >= write.first_slot_of_callee)) return false;

            const std::vector<value_id> &named = home.where == location::SLOT_NUMBER ? write.state->numbers
                                               : home.where == location::SLOT_REFERENCE ? write.state->references
                                               : write.state->registers;
            const value_id there = (size_t) home.number < named.size() ? named[(size_t) home.number] : NO_ID;
            if(there != NO_ID && there != id) return false;
        }
        return true;
    }

    /**
     * Where the value lives when it has no register: where the fiber keeps it, when that lasts - else a place of
     * the machine frame. A PARTNER'S place, when that is free wherever this value is needed: then the move between
     * the two disappears, as it does when two partners share a register (a JOIN that lives in memory, and what
     * flows into it round a loop). Else a place of its own.
     */
    location memory_home(value_id id) {
        const location home = fiber_home_of(form.of(id));
        if(home.where != location::NOWHERE && stays_in_fiber_memory(id, home)) return home;
        for(value_id partner : partners[(size_t) id]) {
            const location &theirs = layout.of(partner);
            if(theirs.where != location::MACHINE_FRAME || !is_free_for(in_place[(size_t) theirs.number], id)) continue;
            in_place[(size_t) theirs.number].push_back(id);
            return theirs;
        }
        in_place.push_back({ id });
        return { location::MACHINE_FRAME, layout.frame_places++ };
    }

    /**
     * THE COLLECTOR MUST SEE EVERY OBJECT THAT IS STILL NEEDED. It looks at the fiber's stack only - never at a
     * processor register or the machine frame. So across every call and every safe point (where it may run) a
     * reference that is needed on the other side must also be in the fiber's stack: the frame state, which is written
     * there first, names it - or the reference lives in its frame slot anyway.
     * Every form built from bytecode keeps this (what is needed further on is in a frame slot the bytecode reads
     * further on). A pass that broke it is found here, and the function is not compiled.
     */
    void check_the_collector_sees(value_id id) {
        const operation &o = form.of(id);
        // (null is no object; a class's statics are a root of the collector themselves)
        if(o.gives != REFERENCE || o.kind == NULL_REFERENCE || o.kind == UNWRITTEN || o.kind == STATICS_OF) return;
        if(layout.of(id).where == location::SLOT_REFERENCE) return;

        for(const fiber_write &write : fiber_writes) {
            if(!is_needed_across(id, write.position)) continue;
            bool named = write.state->pointer.object == id;
            for(value_id reference : write.state->references) named = named || reference == id;
            if(!named) {
                layout.problem = "a reference is needed across a call or safe point whose frame state does not name it (v"
                                 + std::to_string(id) + ", " + name_of(o.kind) + "; at v" + std::to_string(write.operation)
                                 + ", " + name_of(form.of(write.operation).kind) + ", state " + std::to_string(form.of(write.operation).state) + ")";
            }
        }
    }

    bool is_free_for(const std::vector<value_id> &living_there, value_id id) {
        for(value_id other : living_there) {
            if(layout.ranges[(size_t) other].overlaps(layout.ranges[(size_t) id])) return false;
        }
        return true;
    }

    /**
     * A register for the value - a partner's when that works, else the first free one - or its place in memory.
     * (A value that is needed on both sides of a call may live in a register too: a callee uses every register, so
     *  the code writer puts such a register into the machine frame before the call and reads it back behind it -
     *  reserve_call_saves. A loop with a call on a way it hardly ever takes keeps its values in registers.)
     */
    void place(value_id id) {
        const bool decimal = form.of(id).gives == DECIMAL;
        std::vector<std::vector<value_id>> &registers = in_register[decimal ? 1 : 0];
        const location::kind kind = decimal ? location::DECIMAL_REGISTER : location::WHOLE_REGISTER;
        // (the whole registers that hold references only: not for a number - and a reference tries them first, which
        //  leaves the others to the numbers)
        const int may_use = registers_it_may_use(id);
        const int tried_first = !decimal && form.of(id).gives == REFERENCE ? first_for_references_only : 0;

        waits_for_its_turn[(size_t) id] = false;
        if(few_registers && joins_its_join_in_memory(id)) return;
        int chosen = -1;
        for(value_id partner : partners[(size_t) id]) {
            const location &theirs = layout.of(partner);
            if(theirs.where == kind && theirs.number < may_use && is_free_for(registers[(size_t) theirs.number], id)) { chosen = theirs.number; break; }
        }
        for(int r = tried_first; chosen < 0 && r < may_use; r++) {
            if(is_free_for(registers[(size_t) r], id)) chosen = r;
        }
        for(int r = 0; chosen < 0 && r < tried_first; r++) {
            if(is_free_for(registers[(size_t) r], id)) chosen = r;
        }

        if(chosen < 0) { layout.locations[(size_t) id] = memory_home(id); return; }
        registers[(size_t) chosen].push_back(id);
        layout.locations[(size_t) id] = { kind, chosen };
        bring_partners_along(id);
    }

    /**
     * Where registers are few: a JOIN one of whose JOINs lives in the machine frame lives in that very place, when
     * the place is free for it. (A value that goes round a loop and got no register: the JOIN at the loop's top is
     * in memory. The JOIN that carries it to the loop's bottom would find a register free for its few positions -
     * and be read from memory into it and written back from it every time round, for nothing.)
     * true: it was placed there.
     */
    bool joins_its_join_in_memory(value_id id) {
        if(form.of(id).kind != JOIN) return false;
        for(value_id partner : partners[(size_t) id]) {
            const location &theirs = layout.of(partner);
            if(form.of(partner).kind != JOIN || theirs.where != location::MACHINE_FRAME) continue;
            if(!is_free_for(in_place[(size_t) theirs.number], id)) continue;
            in_place[(size_t) theirs.number].push_back(id);
            layout.locations[(size_t) id] = theirs;
            return true;
        }
        return false;
    }

    /** how many of the registers of its kind the value may live in, counted from the first (layout.h, for_references_only) */
    int registers_it_may_use(value_id id) {
        const value_kind gives = form.of(id).gives;
        if(gives == DECIMAL) return (int) in_register[1].size();
        return gives == REFERENCE ? (int) in_register[0].size() : first_for_references_only;
    }

    /**
     * THE PARTNERS OF A VALUE THAT GOT A REGISTER GET THAT REGISTER NOW - each where the register is free for it,
     * and their partners after them - although their own turn, by weight, comes later.
     *
     * A value that goes round a loop is three values in the form: the JOIN at the loop's top, the new value worked
     * out from it, and often a JOIN further down that carries it past an `if`. The JOIN at the top is used all
     * through the loop and is placed early; the other two are used once each and would be placed late - by which
     * time anything may have taken the register in the few places they need it, and the value changes its place
     * twice every time round. The fewer registers a processor has, the surer that is.
     * (Only the SAME register: whether a partner gets another one is decided when its own turn comes.)
     */
    void bring_partners_along(value_id placed) {
        const location at = layout.of(placed);
        std::vector<std::vector<value_id>> &registers = in_register[at.where == location::DECIMAL_REGISTER ? 1 : 0];
        std::vector<value_id> to_look_at = { placed };
        while(!to_look_at.empty()) {
            const value_id from = to_look_at.back();
            to_look_at.pop_back();
            for(value_id partner : partners[(size_t) from]) {
                if(!waits_for_its_turn[(size_t) partner]) continue;
                // (where registers are few a JOIN goes where its family goes - turns_by_family - and is not taken
                //  out of it by a value that merely flows into it)
                if(few_registers && form.of(partner).kind == JOIN && form.of(from).kind != JOIN) continue;
                if((form.of(partner).gives == DECIMAL) != (at.where == location::DECIMAL_REGISTER)) continue;
                if(at.number >= registers_it_may_use(partner) || !is_free_for(registers[(size_t) at.number], partner)) continue;
                waits_for_its_turn[(size_t) partner] = false;
                registers[(size_t) at.number].push_back(partner);
                layout.locations[(size_t) partner] = at;
                to_look_at.push_back(partner);
            }
        }
    }

    /**
     * A place in the machine frame for every register that holds a value while some callee runs: where it waits.
     * (Only those: a place for every register made a function's machine frame some two hundred bytes, and a
     *  recursion pays for its frame at every level.)
     */
    void reserve_call_saves() {
        layout.whole_registers = (int) in_register[0].size();
        layout.call_save_of.assign(in_register[0].size() + in_register[1].size(), -1);
        for(size_t kind = 0; kind < 2; kind++) {
            for(size_t r = 0; r < in_register[kind].size(); r++) {
                bool waits = false;
                for(const fiber_write &write : fiber_writes) {
                    if(!write.is_call) continue;
                    for(value_id id : in_register[kind][r]) waits = waits || is_needed_across(id, write.position);
                }
                if(waits) layout.call_save_of[kind * in_register[0].size() + r] = layout.frame_places++;
            }
        }
    }

    void allocate() {
        find_uses_and_partners();
        find_fiber_writes();
        layout.locations.assign(form.operations.size(), location());

        std::vector<value_id> by_weight;
        waits_for_its_turn.assign(form.operations.size(), false);
        for(const block &one : form.blocks) {
            for(value_id id : one.operations) {
                const operation &o = form.of(id);
                if(o.gives == NO_VALUE || !layout.ranges[(size_t) id].is_needed()) continue;
                if(is_constant(o.kind)) layout.locations[(size_t) id] = { location::CONSTANT, 0 };
                else if(!used_by_an_operation[(size_t) id]) layout.locations[(size_t) id] = memory_home(id);
                else {
                    by_weight.push_back(id);
                    waits_for_its_turn[(size_t) id] = true;
                }
            }
        }
        std::vector<double> turns;
        std::vector<int> lengths;
        turns_by_family(by_weight, turns, lengths);
        std::stable_sort(by_weight.begin(), by_weight.end(), [&](value_id a, value_id b) {
            if(turns[(size_t) a] != turns[(size_t) b]) return turns[(size_t) a] > turns[(size_t) b];
            return few_registers && lengths[(size_t) a] > lengths[(size_t) b];      // (of a family: the longest first)
        });
        for(value_id id : by_weight) {
            if(waits_for_its_turn[(size_t) id]) place(id);         // (not one that a partner brought along already)
        }
        reserve_call_saves();

        layout.still_at_home.assign(form.operations.size(), false);
        for(const block &one : form.blocks) {
            for(value_id id : one.operations) {
                check_the_collector_sees(id);
                const location home = fiber_home_of(form.of(id));
                layout.still_at_home[(size_t) id] = home.where != location::NOWHERE && stays_in_fiber_memory(id, home);
            }
        }
    }
};

const char *name_of(location::kind where) {
    switch(where) {
        case location::NOWHERE: return "nowhere";
        case location::WHOLE_REGISTER: return "whole register";
        case location::DECIMAL_REGISTER: return "decimal register";
        case location::MACHINE_FRAME: return "machine frame place";
        case location::SLOT_NUMBER: return "the number of frame slot";
        case location::SLOT_REFERENCE: return "the reference of frame slot";
        case location::VM_REGISTER: return "VM register";
        case location::CONSTANT: return "a constant";
    }
    return "?";
}

} // namespace

void allocate_registers(const function_form &form, const register_counts &registers, function_layout &layout) {
    allocator(form, registers, layout).allocate();
}

std::string print_layout(const function_form &form, const function_layout &layout) {
    std::ostringstream out;
    out << "the layout of " << form.function->fullName << " (" << layout.frame_places << " places of the machine frame)\n";
    for(const block &one : form.blocks) {
        for(value_id id : one.operations) {
            if(form.of(id).gives == NO_VALUE) continue;
            const location &at = layout.of(id);
            out << "    v" << id << ": in " << name_of(at.where);
            if(at.where != location::NOWHERE && at.where != location::CONSTANT) out << " " << at.number;
            out << ", weight " << layout.ranges[(size_t) id].weight << ", needed at";
            for(const stretch &one_stretch : layout.ranges[(size_t) id].stretches) out << " " << one_stretch.first << ".." << one_stretch.last;
            out << "\n";
        }
    }
    return out.str();
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
