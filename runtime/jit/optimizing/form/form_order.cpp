//
// WHAT COMES BEFORE WHAT (form.h, form_order): the question every pass asks before it lets one operation stand in
// for another - "has this one always run by the time that one does?"
//
// Inside a block that is the order of its operations. Between blocks: block A comes before block B when EVERY way
// from the entry to B passes through A ("A dominates B"). That is worked out for all blocks at once:
//
//      passed through on the way to B = B itself, and what the ways to all the blocks B comes from have in common
//
// round and round until nothing changes (the entry is passed through by itself only).
//

#include "form.h"

#ifdef SHARP_OPTIMIZING_COMPILER

namespace optimizing {

form_order::form_order(const function_form &form) : form(form) {
    const size_t blocks = form.blocks.size();
    passes_through.assign(blocks, std::vector<bool>(blocks, true));
    passes_through[0].assign(blocks, false);
    passes_through[0][0] = true;

    for(bool changed = true; changed;) {
        changed = false;
        for(size_t b = 1; b < blocks; b++) {
            if(!form.blocks[b].reached) continue;
            std::vector<bool> common(blocks, true);
            for(block_id from : form.blocks[b].comes_from) {
                for(size_t i = 0; i < blocks; i++) common[i] = common[i] && passes_through[(size_t) from][i];
            }
            common[b] = true;
            if(common != passes_through[b]) { passes_through[b] = common; changed = true; }
        }
    }

    place_in_block.assign(form.operations.size(), -1);
    for(const block &one : form.blocks) {
        for(size_t i = 0; i < one.operations.size(); i++) place_in_block[(size_t) one.operations[i]] = (int) i;
    }
}

bool form_order::block_is_before(block_id first, block_id second) const {
    return passes_through[(size_t) second][(size_t) first];
}

bool form_order::is_before(value_id first, value_id second) const {
    const block_id a = form.of(first).block, b = form.of(second).block;
    if(a == b) return place_in_block[(size_t) first] < place_in_block[(size_t) second];
    return block_is_before(a, b);
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
