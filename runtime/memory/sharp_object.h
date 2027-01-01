//
// Created by bknun on 9/16/2022.
//

#ifndef SHARP_SHARP_OBJECT_H
#define SHARP_SHARP_OBJECT_H

#include "../stdimports.h"
#include "../types/data_type.h"
#include <string_view>

struct sharp_object;
struct sharp_class;

/**
 * Loose representation of an object if this object drops its
 * reference the reference lives on until the gc kills it
 */
/**
 * A reference to an object - and ALWAYS 8 BYTES, also where a pointer is 4 (a 32-bit CPU).
 *
 * The fields of a class instance are one block of 8-byte slots (see THE SLOTS OF A CLASS INSTANCE
 * below): a slot is a reference, or a number - a vm_cell, 8 bytes on every machine. The two kinds
 * sit side by side in one array and are found by index, so they must be the same size. `whole`
 * makes it so; nothing reads it.
 *
 *      32-bit:   [ o: 4 bytes ][ 4 unused ]        64-bit:   [ o: 8 bytes ]
 */
struct object {
    union {
        sharp_object *o;
        uint64_t whole;
    };
};
static_assert(sizeof(object) == 8, "a reference slot is 8 bytes on every machine: number fields share the array");
static_assert(sizeof(vm_cell) == 8, "a VM number is 8 bytes on every machine");

/**
 * How many bytes one element of a number array of this type takes.
 *
 *      _int8  _uint8                        1      (a string is an _int8[])
 *      _int16 _uint16                       2
 *      _int32 _uint32                       4
 *      _int64 _uint64, function pointers    8
 *      decimal                              8      (a double)
 *
 * It used to be 16 bytes for every element (an 80-bit float), then 8.
 */
inline int element_size(int type) {
    switch(type) {
        case type_int8: case type_uint8: return 1;
        case type_int16: case type_uint16: return 2;
        case type_int32: case type_uint32: return 4;
        default: return 8;
    }
}

/**
 * THE KIND OF A FIELD: how many bytes it takes and how a number in it is read (the compiler's
 * backend/finalizer/layout/field_packing.sharp has the same numbers; field instructions carry it).
 */
enum field_kind : int {
    FK_INT8   = 0,      // char                         1 byte, with its sign
    FK_UINT8  = 1,      // uchar, byte, bool            1 byte
    FK_INT16  = 2,      // short
    FK_UINT16 = 3,      // ushort
    FK_INT32  = 4,      // int
    FK_UINT32 = 5,      // uint
    FK_CELL   = 7       // long, ulong, double, a reference, a function: 8 bytes as they are
};

/** how many bytes a field of this kind takes */
inline int field_size(int kind) {
    switch(kind) {
        case FK_INT8: case FK_UINT8: return 1;
        case FK_INT16: case FK_UINT16: return 2;
        case FK_INT32: case FK_UINT32: return 4;
        default: return 8;
    }
}

/** a number field as the VM keeps a number: a whole one widened (with its sign or not), a cell as it is */
inline vm_cell load_field(const void *at, int kind) {
    vm_cell cell;
    switch(kind) {
        case FK_INT8:   cell.i = *(const int8_t*) at; break;
        case FK_UINT8:  cell.i = *(const uint8_t*) at; break;
        case FK_INT16:  cell.i = *(const int16_t*) at; break;
        case FK_UINT16: cell.i = *(const uint16_t*) at; break;
        case FK_INT32:  cell.i = *(const int32_t*) at; break;
        case FK_UINT32: cell.i = *(const uint32_t*) at; break;
        default:        cell = *(const vm_cell*) at; break;
    }
    return cell;
}

/** a VM number into a number field: a whole one cut to the field's size, a cell as it is */
inline void store_field(void *at, int kind, vm_cell value) {
    switch(kind) {
        case FK_INT8: case FK_UINT8:   *(uint8_t*) at = (uint8_t) value.i; break;
        case FK_INT16: case FK_UINT16: *(uint16_t*) at = (uint16_t) value.i; break;
        case FK_INT32: case FK_UINT32: *(uint32_t*) at = (uint32_t) value.i; break;
        default:                       *(vm_cell*) at = value; break;
    }
}

/**
 * WHAT AN OBJECT IS - the five kinds. Every piece of C++ that looks at an object
 * asks this instead of testing type numbers and flags.
 *
 *      instance        a class instance: its fields, `length()` 8-byte words (THE FIELDS OF A CLASS
 *                      INSTANCE; which words hold references: number_slots_of() in types/sharp_class.h)
 *      object_array    `length()` references. class_id() is the element class when has_class()
 *      number_array    `length()` numbers of element_type(), packed (1, 2, 4 or 8 bytes each)
 *      string          a std#string: `length()` bytes of UTF-8 text, element type _int8, and its
 *                      class is std#string. ONE object, the text right behind the header - so
 *                      every reader of an _int8[] reads a string as one (holds_numbers()), and
 *                      `s.data` in the language is the string itself. A string never changes
 *                      after it is made: the hash of its text is kept in the header
 *                      (string_hash()).
 *      statics         the static fields of class_id(): words described by its STATIC fields
 */
enum class object_kind : uint8_t {
    instance,
    object_array,
    number_array,
    string,
    statics
};

/** the element type of a number array: the same numbers as data_type, so turning one into the other is free */
enum class number_type : uint8_t {
    int8 = type_int8,
    int16 = type_int16,
    int32 = type_int32,
    int64 = type_int64,
    uint8 = type_uint8,
    uint16 = type_uint16,
    uint32 = type_uint32,
    uint64 = type_uint64,
    unused_8 = type_unused_8,
    decimal = type_var
};

// what the accessors below are: always inlined, so that reading a field through one costs exactly
// what reading it by hand did (build-scripts/internal/accessor_shape.sh proves it with objdump)
#define OBJECT_ACCESSOR [[gnu::always_inline]] inline

/*
 * SHARP_CHECKED: the accessors check what they are asked.
 *
 * Build the VM with -DSHARP_CHECKED (or -DSHARP_TYPE_CHECK, the kind-check build of tests 9 and
 * 10, which turns it on as well) and every accessor checks, before it reads or writes:
 *
 *      the kind        ref_field() on an instance or statics, object_at() on an object array ...
 *      the place       a field inside the object, aligned to its size; an element 0 <= i < length()
 *      the word        ref_field() only on a word of references, get_field() / put_field() only
 *                      on a word of numbers - by the class's map of number words
 *      the element     element<T>() only with a T as big as one element
 *
 * A failed check prints one `[type check] object ...` line (what the kind-check test looks for)
 * and goes on. Without SHARP_CHECKED the checks are not there at all: no code, no cost.
 */
#if defined(SHARP_TYPE_CHECK) && !defined(SHARP_CHECKED)
#define SHARP_CHECKED
#endif

#ifdef SHARP_CHECKED
void object_check_failed(const sharp_object *o, const char *accessor, const char *problem, Int index);
const bool* number_slots_of(const sharp_object *o);     // types/sharp_class.h
#define OBJECT_CHECK(condition, problem, index) \
    do { if(!(condition)) object_check_failed(this, __func__, (problem), (Int)(index)); } while(0)
#else
#define OBJECT_CHECK(condition, problem, index) do { } while(0)
#endif

struct object_layout;
struct object_heap;

/*
 * AN OBJECT, AND HOW C++ READS IT
 *
 * Code outside the heap never touches the header's fields: they are private, and the named
 * accessors below are the only way in. So when the layout changes, it changes here - and
 * nowhere else.
 *
 *      o->kind()                      what it is (object_kind)
 *      o->length()                    words of fields, elements or bytes
 *      o->class_id()                  its class (instances, statics, arrays of a class)
 *      o->ref_field(offset)           the reference field at a byte offset  (set_ref_field: with
 *      o->get_field(offset, kind) ... a number field, of its kind           the write barrier)
 *      o->object_at(i)                element i of an object array          (set_object_at: idem)
 *      o->whole_at(i) / decimal_at    element i of a number array, whatever its element type
 *      o->element<int8_t>(i)          element i, typed - for loops over one known type
 *      o->text()                      the bytes of an _int8[] as a std::string_view
 *
 * Every cast to the data is in ONE place: fields_data(), elements_data() and data() (the three of them, below).
 *
 * The interpreter's and the JITs' hot paths reach the header by the offsets of object_layout
 * (OBJECT_DATA_OFFSET, OBJECT_COUNT_OFFSET ...): named, never numbers.
 *
* THE LAYOUT: an 8-byte header for an object that has FIELDS (a class instance, the statics of a
 * class), and 16 bytes for an object that has a COUNT of its own (an array, a string). The data is
 * right behind the header; there is no pointer to it.
 *
 *      instance, statics     +0   bits         one 64-bit word (the table below)
 *                            +8   the fields   their number is the class's (instanceWords, staticWords)
 *
 *      array, string         +0   bits         the same word
 *                            +8   count        elements or bytes: length()
 *                            +12  hash_value   a string's text hash, kept once worked out (0: not yet);
 *                                              an array's identity hash, made when it is asked for
 *                            +16  the elements the references of an object array, the numbers of a number
 *                                              array, the bytes of a string
 *
 *      "has a count of its own" is the kind (is_sized(): bits 28 and 29 of the word say "an array or a
 *      string" - the numbers of object_kind, which sizeof_into_eax in the x64 JIT reads the same way).
 *      The one block of the heap (memory/heap.h) holds the header and the data, for an object of any size.
 *
 *      the bits of `bits`, from the lowest:
 *       0-23   the class id                  class_id()
 *      24-27   the element type (data_type)  a number type, type_object (object[]) or type_class
 *      28-30   the kind                      kind() - object_kind
 *      31      spare                         (so the collector's bits begin a byte of their own)
 *      32-33   the generation                is_young() / is_old() / is_permanent()
 *      34      aged                          is_aged(): young, and it survived one minor collection
 *                                            (whether the collector reached the object is not here:
 *                                            it is a bit of the page - heap_page::mark in heap.h)
 *      35      remembered                    is_remembered()
 *      36      has a lock                    has_lock()
 *      37-63   the identity hash             an instance's or statics' (27 bits, 0: not made yet); an
 *                                            array and a string keep theirs in hash_value
 *
 * The collector's bits (32-36) and the identity hash (37-63) are in the same word, and the collector's may
 * be set by two threads at once on the same object (one remembers it while another gives it a lock), so
 * they are set and cleared with ONE atomic instruction on the whole word - never read, changed and written
 * back; the identity hash is written with one compare-and-swap from 0, which keeps every other bit.
 *
 *      C++ comparison: a C++ object with a vtable pointer is a header + its fields too; here the
 *      header is two words and says what the data is.
 */
// (8: the data right behind the header holds 8-byte numbers, also on a 32-bit CPU)
struct sized_object;

/** the words of fields of an instance, and of the statics, of every class by its id: work_out_object_sizes() (heap.cpp) */
extern const uint32_t *class_instance_words;
extern const uint32_t *class_static_words;

struct alignas(8) sharp_object {
private:
    uint64_t bits;

    friend struct sized_object;
    friend struct object_layout;
    friend struct object_heap;

    // the bits of `bits`
    static constexpr uint64_t CLASS_ID_BITS = 0xFFFFFFu;
    static constexpr int ELEMENT_TYPE_SHIFT = 24;
    static constexpr uint64_t ELEMENT_TYPE_BITS = 0xFu;
    static constexpr int KIND_SHIFT = 28;
    static constexpr uint64_t KIND_BITS = 0x7u;
    // the collector's bits: the upper half of the word (a 32-bit word of its own at +4 for the JITs)
    static constexpr int COLLECTOR_SHIFT = 32;
    static constexpr uint64_t GENERATION_BITS = (uint64_t) 0x3 << COLLECTOR_SHIFT;
    // not a generation of its own: an aged object is young still, and the write barrier, which reads the generation
    // only, treats it as any young one
    static constexpr uint64_t AGED_BIT = (uint64_t) 1 << 34;
    static constexpr uint64_t REMEMBERED_BIT = (uint64_t) 1 << 35;
    static constexpr uint64_t LOCK_BIT = (uint64_t) 1 << 36;
    // the identity hash of an instance or statics: the rest of the word
    static constexpr int IDENTITY_HASH_SHIFT = 37;
    static constexpr uint64_t IDENTITY_HASH_BITS = ((uint64_t) 1 << 27) - 1;
    // "an array or a string": kinds 1, 2 and 3 have bit 28 or bit 29 set; instance (0) and statics (4) have neither
    static constexpr uint64_t SIZED_KINDS = (uint64_t) 3 << KIND_SHIFT;
    // THE GENERATIONS (tracing_collector.h, GENERATIONS), two bits:
    //   YOUNG      made since the last collection. Freed by the next collection of any kind when
    //              nothing refers to it any more.
    //   OLD        survived a collection. Only a full collection looks at it again.
    //   PERMANENT  lives for the whole program and is never freed, and everything it refers to
    //              stays alive with it (the collector treats it as a root). The static object of
    //              every class and the reflection objects built at startup are permanent. Set with
    //              tgc_make_permanent() only - the collector keeps a list of them.
    // Each comes from the one before it by setting bits, never clearing one: an atomic OR.
    static constexpr uint64_t YOUNG = 0, OLD = 1, PERMANENT = 3;

    /**
     * THE casts to the data. An accessor that knows what it deals with says so and costs one load, like a field read by
     * hand: the FIELDS of an instance or statics are right behind the 8-byte header, the ELEMENTS of an array or the
     * bytes of a string behind the 16-byte one. data() is for the code that cannot know (it looks at the kind: one more
     * load) - the collector's walks over any object, `movn` on any object.
     */
    static constexpr size_t FIELDS_AT = 8;
    static constexpr size_t ELEMENTS_AT = 16;
    OBJECT_ACCESSOR char* fields_data() const { return (char*) this + FIELDS_AT; }
    OBJECT_ACCESSOR char* elements_data() const { return (char*) this + ELEMENTS_AT; }
    OBJECT_ACCESSOR char* data() const { return (char*) this + header_bytes(); }

    // (a plain read: the class, element type and kind never change after the object is made, and
    // a collector bit read while another thread sets one is what it was a moment before or after -
    // which every reader of them allows for. A plain read lets the compiler load only the half it
    // needs, one instruction, also on a 32-bit CPU)
    OBJECT_ACCESSOR uint64_t read_bits() const { return bits; }
    OBJECT_ACCESSOR void set_bits(uint64_t which) { __atomic_fetch_or(&bits, which, __ATOMIC_RELAXED); }
    OBJECT_ACCESSOR void clear_bits(uint64_t which) { __atomic_fetch_and(&bits, ~which, __ATOMIC_RELAXED); }

    OBJECT_ACCESSOR uint64_t generation() const { return (read_bits() & GENERATION_BITS) >> COLLECTOR_SHIFT; }
    /** the element type field: a number type, type_object or type_class */
    OBJECT_ACCESSOR int type_bits() const { return (int)((read_bits() >> ELEMENT_TYPE_SHIFT) & ELEMENT_TYPE_BITS); }

    /** an instance or the statics of a class: what has fields */
    OBJECT_ACCESSOR bool has_fields() const {
        object_kind k = kind();
        return k == object_kind::instance || k == object_kind::statics;
    }

#ifdef SHARP_CHECKED
    // the field at byte `offset` of an instance or statics, read as a reference (`reference`) or as a number
    void check_field(const char *accessor, Int offset, bool reference) const {
        if(!has_fields()) { object_check_failed(this, accessor, "not an instance or statics", offset); return; }
        if(offset < 0 || offset >= (Int) length() * 8) { object_check_failed(this, accessor, "offset out of range", offset); return; }
        const bool *numbers = number_slots_of(this);
        bool isNumber = numbers != nullptr && numbers[offset >> 3];
        if(isNumber == reference)
            object_check_failed(this, accessor, reference ? "the word holds numbers" : "the word holds a reference", offset);
    }
#define OBJECT_CHECK_FIELD(i, reference) check_field(__func__, (i), (reference))
#else
#define OBJECT_CHECK_FIELD(i, reference) do { } while(0)
#endif

public:
    // ---- what it is

    /** an array or a string: it has a count and a hash word of its own (+8, +12) and its data at +16 */
    OBJECT_ACCESSOR bool is_sized() const { return (read_bits() & SIZED_KINDS) != 0; }
    /** the bytes in front of the data: 8 for an instance or statics, 16 for an array or a string */
    OBJECT_ACCESSOR size_t header_bytes() const { return is_sized() ? 16 : 8; }

    OBJECT_ACCESSOR object_kind kind() const { return (object_kind)((read_bits() >> KIND_SHIFT) & KIND_BITS); }
    OBJECT_ACCESSOR bool is_instance() const { return kind() == object_kind::instance; }
    OBJECT_ACCESSOR bool is_statics() const { return kind() == object_kind::statics; }
    OBJECT_ACCESSOR bool is_number_array() const { return kind() == object_kind::number_array; }
    OBJECT_ACCESSOR bool is_object_array() const { return kind() == object_kind::object_array; }
    /** a std#string: its text is its data */
    OBJECT_ACCESSOR bool is_string() const { return kind() == object_kind::string; }
    /** packed numbers: a number array, or the bytes of a string (which every reader of an _int8[] may read) */
    OBJECT_ACCESSOR bool holds_numbers() const { return is_number_array() || is_string(); }
    /** an array of any kind: what `[]` is written after in a message */
    OBJECT_ACCESSOR bool is_array() const { return is_number_array() || is_object_array(); }
    /** class_id() names a class: an instance, statics, a string, or an array of a class (not object[]) */
    OBJECT_ACCESSOR bool has_class() const { return type_bits() == type_class || is_string(); }
    OBJECT_ACCESSOR uint32_t class_id() const { return (uint32_t)(read_bits() & CLASS_ID_BITS); }

    /** the element type of a number array (or of a string: _int8) */
    OBJECT_ACCESSOR number_type element_type() const {
        OBJECT_CHECK(holds_numbers(), "not a number array", 0);
        return (number_type) type_bits();
    }
    /** how many bytes one element of a number array takes (element_size()) */
    OBJECT_ACCESSOR int element_bytes() const {
        OBJECT_CHECK(holds_numbers(), "not a number array", 0);
        return element_size(type_bits());
    }
    /** a number array of decimals (the only kind of number array that is not whole numbers) */
    OBJECT_ACCESSOR bool holds_decimals() const { return type_bits() == type_var; }
    /** a number array of one byte per element - _int8[] or _uint8[]: the characters of a text */
    OBJECT_ACCESSOR bool holds_bytes() const { int t = type_bits(); return t == type_int8 || t == type_uint8; }

    /** slots, elements or bytes: an array's or a string's from its header, an instance's from its class */
    OBJECT_ACCESSOR uint32_t length() const;
    /** the count of an ARRAY or a STRING (not of an instance): one load, for the code that knows what it has */
    OBJECT_ACCESSOR uint32_t array_length() const;
    /** how many bytes the slots or the elements take */
    OBJECT_ACCESSOR size_t data_bytes() const {
        return (size_t) length() * (holds_numbers() ? (size_t) element_size(type_bits()) : sizeof(object));
    }

    /**
     * The hash of a string's text (what string.hash_code() gives), kept in the header once it has
     * been worked out (interrupts/text_bytes.cpp): a string never changes, so it is worked out once.
     * 0: not worked out yet - a text whose hash is 0 is simply worked out again each time.
     */
    OBJECT_ACCESSOR uint32_t kept_hash() const;
    OBJECT_ACCESSOR void keep_hash(uint32_t hash);

    /**
     * A number for this object that never changes and is never 0 (what a hash map of objects by
     * identity wants). Made the first time it is asked for and kept in the header: the object's
     * address cannot be used for it, two objects may have the same address one after the other.
     * Not for a string: its header keeps the hash of its TEXT there (kept_hash).
     */
    inline uint32_t identity_hash();

    // ---- the fields of an instance or statics (THE FIELDS OF A CLASS INSTANCE, below): a field is at
    //      its byte OFFSET after the header (sharp_field.address) and of its KIND (FK_..., above).
    //      A reference, and every number of kind FK_CELL, fills one whole 8-byte word.

    /** the address of the reference field at `offset` (task->ptr, copy_object); offset == length() * 8 is the end */
    OBJECT_ACCESSOR object* field_ref(Int offset) const {
        OBJECT_CHECK(has_fields(), "not an instance or statics", offset);
        OBJECT_CHECK(offset >= 0 && offset <= (Int) length() * 8 && (offset & 7) == 0, "offset out of range", offset);
        return (object*) ((uint8_t*) fields_data() + offset);
    }
    OBJECT_ACCESSOR sharp_object* ref_field(Int offset) const {
        OBJECT_CHECK_FIELD(offset, true);
        return ((object*) ((uint8_t*) fields_data() + offset))->o;
    }
    /** stores a reference into the field at `offset`, and tells the collector (THE WRITE BARRIER, below) */
    inline void set_ref_field(Int offset, sharp_object *value);

    /** the 8-byte number field (FK_CELL) at `offset` as a whole cell: for code that moves it without knowing its kind */
    OBJECT_ACCESSOR vm_cell& cell_field(Int offset) const {
        OBJECT_CHECK_FIELD(offset, false);
        return *(vm_cell*) ((uint8_t*) fields_data() + offset);
    }
    /** the number field at `offset` of kind `kind`, as the VM keeps a number: a whole one widened, a cell as it is */
    OBJECT_ACCESSOR vm_cell get_field(Int offset, int kind) const {
        OBJECT_CHECK_FIELD(offset, false);
        return load_field((uint8_t*) fields_data() + offset, kind);
    }
    /** store a VM number into the number field at `offset`: cut to the kind's size, a cell as it is */
    OBJECT_ACCESSOR void put_field(Int offset, int kind, vm_cell value) {
        OBJECT_CHECK_FIELD(offset, false);
        store_field((uint8_t*) fields_data() + offset, kind, value);
    }
    OBJECT_ACCESSOR int64_t whole_field_at(Int offset, int kind) const { return get_field(offset, kind).i; }
    OBJECT_ACCESSOR void set_whole_field_at(Int offset, int kind, int64_t value) {
        vm_cell cell; cell.i = value;
        put_field(offset, kind, cell);
    }
    OBJECT_ACCESSOR double decimal_field_at(Int offset) const { return cell_field(offset).d; }
    OBJECT_ACCESSOR void set_decimal_field_at(Int offset, double value) { cell_field(offset).d = value; }

    // ---- the elements of an object array

    OBJECT_ACCESSOR sharp_object* object_at(Int i) const {
        OBJECT_CHECK(is_object_array(), "not an object array", i);
        OBJECT_CHECK(i >= 0 && i < (Int) length(), "index out of range", i);
        return ((object*) elements_data())[i].o;
    }
    /** stores a reference into element i, and tells the collector (THE WRITE BARRIER, below) */
    inline void set_object_at(Int i, sharp_object *value);
    /** the address of element i: i == length() is the end */
    OBJECT_ACCESSOR object* slot_at(Int i) const {
        OBJECT_CHECK(is_object_array(), "not an object array", i);
        OBJECT_CHECK(i >= 0 && i <= (Int) length(), "index out of range", i);
        return (object*) elements_data() + i;
    }

    /**
     * The address slot i of ANY object would have, not checked. MOVN / MOVND move the object
     * pointer there - and the compiler also writes `movn 0` as the null test of `x!!` on any object,
     * a number array or an instance with no fields included; that address is then never used
     * (for an object with no data it is the first byte past the object: see heap_object_containing).
     */
    OBJECT_ACCESSOR object* slot_address(Int i) const { return (object*) data() + i; }
    /** the address `offset` bytes into the data of ANY object, not checked: where MOVN points (a reference field) */
    OBJECT_ACCESSOR object* byte_address(Int offset) const { return (object*) ((uint8_t*) data() + offset); }

    /** the slots of an instance, statics or object array, from the first: for the collector's walks */
    OBJECT_ACCESSOR object* slots() const {
        OBJECT_CHECK(!holds_numbers(), "a number array has no slots", 0);
        return (object*) data();
    }

    // ---- the elements of a number array (and the bytes of a string, read as an _int8[])

    /** element i as a whole number, whatever the element type (a decimal is cut toward zero) */
    OBJECT_ACCESSOR int64_t whole_at(Int i) const {
        OBJECT_CHECK(holds_numbers(), "not a number array", i);
        OBJECT_CHECK(i >= 0 && i < (Int) length(), "index out of range", i);
        switch(type_bits()) {
            case type_int8:   return ((int8_t*) elements_data())[i];
            case type_uint8:  return ((uint8_t*) elements_data())[i];
            case type_int16:  return ((int16_t*) elements_data())[i];
            case type_uint16: return ((uint16_t*) elements_data())[i];
            case type_int32:  return ((int32_t*) elements_data())[i];
            case type_uint32: return ((uint32_t*) elements_data())[i];
            case type_var:    return decimal_to_integer(((double*) elements_data())[i]);
            default:          return ((int64_t*) elements_data())[i];
        }
    }
    /** stores `value` cut to the element size, like a store from bytecode does */
    OBJECT_ACCESSOR void set_whole_at(Int i, int64_t value) {
        OBJECT_CHECK(holds_numbers(), "not a number array", i);
        OBJECT_CHECK(i >= 0 && i < (Int) length(), "index out of range", i);
        switch(type_bits()) {
            case type_int8: case type_uint8:   ((int8_t*) elements_data())[i] = (int8_t) value; break;
            case type_int16: case type_uint16: ((int16_t*) elements_data())[i] = (int16_t) value; break;
            case type_int32: case type_uint32: ((int32_t*) elements_data())[i] = (int32_t) value; break;
            case type_var:                     ((double*) elements_data())[i] = (double) value; break;
            default:                           ((int64_t*) elements_data())[i] = value; break;
        }
    }
    /** element i as a decimal, whatever the element type */
    OBJECT_ACCESSOR double decimal_at(Int i) const {
        return holds_decimals() ? element<double>(i) : (double) whole_at(i);
    }
    OBJECT_ACCESSOR void set_decimal_at(Int i, double value) {
        if(holds_decimals()) element<double>(i) = value;
        else set_whole_at(i, decimal_to_integer(value));
    }

    /** element i of a number array whose element type is T: for loops over one known type */
    template<class T>
    OBJECT_ACCESSOR T& element(Int i) const {
        OBJECT_CHECK(holds_numbers(), "not a number array", i);
        OBJECT_CHECK(sizeof(T) == (size_t) element_size(type_bits()), "T is not as big as one element", i);
        OBJECT_CHECK(i >= 0 && i < (Int) length(), "index out of range", i);
        return ((T*) elements_data())[i];
    }
    /** the first element of a number array: for memcpy, files, the native interface */
    template<class T>
    OBJECT_ACCESSOR T* elements() const {
        OBJECT_CHECK(holds_numbers(), "not a number array", 0);
        return (T*) elements_data();
    }
    /** the text of a string, or the bytes of an _int8[] (or _uint8[]) as text */
    OBJECT_ACCESSOR std::string_view text() const {
        OBJECT_CHECK(holds_bytes() && holds_numbers(), "not a string or an _int8[]", 0);
        return std::string_view(elements_data(), array_length());
    }

    // ---- what the collector keeps in the header

    /** made since the last collection, or aged (below) */
    OBJECT_ACCESSOR bool is_young() const { return (read_bits() & GENERATION_BITS) == 0; }
    /** survived its collections: a minor one frees it no more (a permanent object is old too) */
    OBJECT_ACCESSOR bool is_old() const { return (read_bits() & GENERATION_BITS) != 0; }
    OBJECT_ACCESSOR void make_old() { set_bits(OLD << COLLECTOR_SHIFT); }
    /** young, and it survived one minor collection: old when it survives the next (tracing_collector.h, GENERATIONS) */
    OBJECT_ACCESSOR bool is_aged() const { return (read_bits() & AGED_BIT) != 0; }
    OBJECT_ACCESSOR void make_aged() { set_bits(AGED_BIT); }
    /** lives as long as the program (tgc_make_permanent) */
    OBJECT_ACCESSOR bool is_permanent() const { return generation() == PERMANENT; }
    OBJECT_ACCESSOR void make_permanent() { set_bits(PERMANENT << COLLECTOR_SHIFT); }

    /** in the collector's remembered set (THE WRITE BARRIER, below) */
    OBJECT_ACCESSOR bool is_remembered() const { return (read_bits() & REMEMBERED_BIT) != 0; }
    OBJECT_ACCESSOR void remember() { set_bits(REMEMBERED_BIT); }
    OBJECT_ACCESSOR void forget_remembered() { clear_bits(REMEMBERED_BIT); }

    /** it has an entry in the lock table (gc.f_locks): the collector removes it when the object dies */
    OBJECT_ACCESSOR bool has_lock() const { return (read_bits() & LOCK_BIT) != 0; }
    OBJECT_ACCESSOR void note_lock() { set_bits(LOCK_BIT); }
};
static_assert(sizeof(sharp_object) == 8, "an instance's header is one word on every machine; its fields start right behind it");
static_assert(__atomic_always_lock_free(sizeof(uint64_t), 0), "the collector's bits are set with one atomic instruction");
static_assert((int) object_kind::instance == 0 && (int) object_kind::object_array == 1 && (int) object_kind::number_array == 2
              && (int) object_kind::string == 3 && (int) object_kind::statics == 4,
              "is_sized(): bits 28 and 29 of the kind are set for an array or a string, and for no other kind");

/** an array or a string: the header word, then its count and a hash word - the data starts at +16 */
struct alignas(8) sized_object : sharp_object {
private:
    uint32_t count;         // +8: elements or bytes
    uint32_t hash_value;    // +12: a string's text hash, or an array's identity hash (0: not yet)

    friend struct sharp_object;
    friend struct object_layout;
    friend struct object_heap;
};
static_assert(sizeof(sized_object) == 16, "the data of an array or a string starts at +16");

OBJECT_ACCESSOR uint32_t sharp_object::array_length() const {
    OBJECT_CHECK(is_sized(), "an instance has no count of its own: its length is its class's", 0);
    return static_cast<const sized_object*>(this)->count;
}

OBJECT_ACCESSOR uint32_t sharp_object::length() const {
    if(is_sized()) return static_cast<const sized_object*>(this)->count;
    // an instance's or the statics' length is its class's: the same for every one of them
    return (kind() == object_kind::statics ? class_static_words : class_instance_words)[class_id()];
}

OBJECT_ACCESSOR uint32_t sharp_object::kept_hash() const {
    OBJECT_CHECK(is_sized(), "only a string keeps the hash of its text", 0);
    return __atomic_load_n(&static_cast<const sized_object*>(this)->hash_value, __ATOMIC_RELAXED);
}

OBJECT_ACCESSOR void sharp_object::keep_hash(uint32_t hash) {
    OBJECT_CHECK(is_string(), "only a string keeps the hash of its text", 0);
    __atomic_store_n(&static_cast<sized_object*>(this)->hash_value, hash, __ATOMIC_RELAXED);
}

/*
 * THE OFFSETS THE MACHINE CODE AND THE INTERPRETER'S HOT PATHS USE
 *
 * Compiled code reads the header itself (it cannot call an accessor). It does so by these names,
 * never by a number, so a change of the layout is a change here.
 */
struct object_layout {
    static constexpr int32_t class_word = (int32_t) offsetof(sharp_object, bits);
    static constexpr int32_t collector_word = (int32_t) offsetof(sharp_object, bits) + 4;
    static constexpr int32_t count = (int32_t) offsetof(sized_object, count);           // an array or a string only
    static constexpr int32_t hash = (int32_t) offsetof(sized_object, hash_value);       // ... the same
    static constexpr int32_t fields = (int32_t) sizeof(sharp_object);                    // an instance's or the statics' fields
    static constexpr int32_t elements = (int32_t) sizeof(sized_object);                  // an array's elements, a string's bytes
    static constexpr int32_t free_link = (int32_t) sizeof(sharp_object);                 // a free block's link to the next one
    static constexpr uint64_t sized_kinds = sharp_object::SIZED_KINDS;
    static_assert(fields == (int32_t) sharp_object::FIELDS_AT && elements == (int32_t) sharp_object::ELEMENTS_AT,
                  "the accessors cast to the data at the offsets the machine code uses");
    static constexpr uint32_t class_bits = (uint32_t) sharp_object::CLASS_ID_BITS;
    static constexpr int element_type_shift = sharp_object::ELEMENT_TYPE_SHIFT;
    static constexpr uint32_t element_type_bits = (uint32_t) sharp_object::ELEMENT_TYPE_BITS;
    static constexpr int kind_shift = sharp_object::KIND_SHIFT;
    static constexpr uint32_t kind_bits = (uint32_t) sharp_object::KIND_BITS;
    static constexpr uint32_t generation_bits = (uint32_t)(sharp_object::GENERATION_BITS >> 32);
    static constexpr uint32_t remembered_bit = (uint32_t)(sharp_object::REMEMBERED_BIT >> 32);
};
// where the data starts - there are TWO places: the fields of an instance (and of the statics) at +8, the
// elements of an array (and the bytes of a string) at +16: slot i of an object array is at +16 + 8 * i,
// element i of a number array at +16 + its size * i. An instruction knows which it is dealing with.
constexpr int32_t OBJECT_FIELDS_OFFSET = object_layout::fields;
constexpr int32_t OBJECT_ELEMENTS_OFFSET = object_layout::elements;
// length() of an array or a string: a 32-bit count (an instance has none: its length is its class's)
constexpr int32_t OBJECT_COUNT_OFFSET = object_layout::count;
// ... and "this object has a count": bits 28 and 29 of the class word (a 32-bit read of +0)
constexpr uint32_t OBJECT_SIZED_KINDS_MASK = (uint32_t) object_layout::sized_kinds;
// the 32-bit word whose low 24 bits are the class (class_id()) ...
constexpr int32_t OBJECT_CLASS_OFFSET = object_layout::class_word;
constexpr uint32_t OBJECT_CLASS_ID_MASK = object_layout::class_bits;
// ... then the element type (type_class: class_id() names a class) and the kind (object_kind), each
// to be shifted down and masked
constexpr int OBJECT_ELEMENT_TYPE_SHIFT = object_layout::element_type_shift;
constexpr uint32_t OBJECT_ELEMENT_TYPE_MASK = object_layout::element_type_bits;
constexpr int OBJECT_KIND_SHIFT = object_layout::kind_shift;
constexpr uint32_t OBJECT_KIND_MASK = object_layout::kind_bits;
// ... and the 32-bit word of the collector's bits (the upper half of the same 64-bit word, on a
// little-endian machine - every machine the VM runs on): the generation (none set: young) and
// the remembered bit
constexpr int32_t OBJECT_COLLECTOR_OFFSET = object_layout::collector_word;
constexpr uint32_t OBJECT_GENERATION_BITS = object_layout::generation_bits;
constexpr uint32_t OBJECT_REMEMBERED_BIT = object_layout::remembered_bit;
static_assert(OBJECT_FIELDS_OFFSET == 8 && OBJECT_ELEMENTS_OFFSET == 16 && OBJECT_COUNT_OFFSET == 8 && object_layout::hash == 12, "the layout the JITs write by");

/**
 * The data_type an object is of, as the language numbers it (std/reflect/data_type.sharp, the
 * files of std.export, the messages of a failed cast): the element type of a number array,
 * type_class for an instance, statics, a string or an array of a class, type_object for an object[].
 */
inline data_type type_of(const sharp_object *o) {
    if(o->is_number_array()) return (data_type) o->element_type();
    return o->has_class() ? type_class : type_object;
}

/**
 * THE FIELDS OF A CLASS INSTANCE
 *
 * An instance of a class (object_kind::instance) - and the static object of a class
 * (object_kind::statics) - is its fields after the header, each at the byte OFFSET the compiler
 * gave it (sharp_field.address) and of its KIND (FK_..., below): its size, and whether a number in
 * it is read with its sign. The compiler puts a class's own fields after its base's (the base's
 * keep their offsets in every class below) and orders them so that none needs padding in front
 * of it: references and 8-byte numbers first, then 4, 2 and 1 bytes (compiler
 * backend/finalizer/layout/field_packing.sharp).
 *
 *      class row { flag : bool; total : long; label : string; size : int; }
 *      [ label: -> string ][ total: 8 bytes ][ size: 4 ][ flag: 1 ][ 3 unused ]      = 3 words
 *
 * The object's length() is its data in 8-byte WORDS. A reference, and an 8-byte number (FK_CELL:
 * long, ulong, double, a function), always fills one whole aligned word; smaller numbers share
 * words. WHICH words hold numbers is a property of the class (number_slots_of() in
 * types/sharp_class.h, one entry per word): the garbage collector follows only the others.
 *
 * From bytecode, GETF / PUTF (and their slot forms) carry the offset and the kind, so the
 * interpreter and the JITs read a field without looking anything up. C++ goes through the
 * accessors above with the field's offset and kind.
 *
 *      C++ comparison: a C++ class, laid out by its compiler - with the members reordered by size.
 *      Java and C# (the CLR) order fields the same way.
 *
 * Arrays are not affected: a class array or object array is all references,
 * a number array is packed numbers.
 */

void init_struct(object *);

/**
 * Point the slot `to` at an object (or at nothing).
 *
 * This is ALL a reference assignment is: one pointer store. It used to take a
 * global lock and update two atomic reference counts (about 25ns each time);
 * the tracing collector needs neither, because it only looks at slots while
 * every thread is stopped at a safe point.
 *
 *      C++ comparison: assigning a raw pointer instead of a std::shared_ptr.
 */

/*
 * THE WRITE BARRIER (memory/tracing_collector.h, "GENERATIONS")
 *
 * A minor collection looks at young objects only. It finds them from the roots
 * - and from OLD objects that point at young ones, which it can only know
 * about if every store of a reference tells it. That is the write barrier:
 * the little extra work beside a store.
 *
 *      store_object(slot, value)       the store alone. For slots the collector
 *                                      scans anyway: a fiber's stack, a field of
 *                                      the fiber or the thread.
 *      write_barrier(owner, value,     `value` was stored into `slot`, a slot of
 *                    slot)             the object `owner`: if owner is old and
 *                                      value young, the next minor collection is
 *                                      told where to look. For most objects that
 *                                      is "all of owner, once" (is_remembered()).
 *                                      For a LARGE ARRAY it is the one slot: a
 *                                      list of a million elements that gets one
 *                                      new element must not be read through a
 *                                      million times.
 *      set_ref_field(offset, value)    the store and the barrier, for a field of
 *      set_object_at(i, value)         an instance / an element of an object array.
 *      copy_object(slot, value)        for C++ code that does not know which
 *                                      object a slot belongs to: stores, and
 *                                      when the value is young and the slot is
 *                                      not on the running fiber's stack, keeps
 *                                      the VALUE alive through the next minor
 *                                      collection. Never wrong, sometimes keeps
 *                                      an object one collection too long.
 *
 *      C++ comparison: none. Java, C#, Go, Ruby and Lua all have one.
 */

// an array with more elements than this is remembered slot by slot, not as a whole
#define LARGE_ARRAY_SLOTS 128

void gc_remember(sharp_object *owner);                  // tracing_collector.cpp
void gc_remember_store(sharp_object *owner, object *slot);
void gc_remember_range(sharp_object *owner, Int first, Int count);
void gc_keep_young(object *slot, sharp_object *value);  // tracing_collector.cpp

inline void store_object(object *to, sharp_object *from) {
    to->o = from;
}

inline void store_object(object *to, object *from) {
    to->o = from ? from->o : nullptr;
}

inline void write_barrier(sharp_object *owner, sharp_object *value, object *slot) {
    if(value != nullptr && owner != nullptr && value->is_young()
       && owner->is_old() && !owner->is_remembered())
        gc_remember_store(owner, slot);
}

/** `count` references were stored into `owner` from element `first` on, by a block copy */
inline void write_barrier_range(sharp_object *owner, Int first, Int count) {
    if(owner != nullptr && owner->is_old() && !owner->is_remembered())
        gc_remember_range(owner, first, count);
}

inline void copy_object(object *to, sharp_object *from) {
    to->o = from;
    if(from != nullptr && from->is_young())
        gc_keep_young(to, from);
}

inline void copy_object(object *to, object *from) {
    copy_object(to, from ? from->o : (sharp_object*) nullptr);
}

inline void sharp_object::set_ref_field(Int offset, sharp_object *value) {
    object *slot = field_ref(offset);
    OBJECT_CHECK_FIELD(offset, true);
    slot->o = value;
    write_barrier(this, value, slot);
}

inline void sharp_object::set_object_at(Int i, sharp_object *value) {
    OBJECT_CHECK(i < (Int) length(), "index out of range", i);
    object *slot = slot_at(i);
    slot->o = value;
    write_barrier(this, value, slot);
}

uint32_t next_identity_hash();                         // sharp_object.cpp

inline uint32_t sharp_object::identity_hash() {
    OBJECT_CHECK(!is_string(), "a string keeps the hash of its text, not of its identity", 0);
    if(is_sized()) {
        // an array: the hash word, as it always was
        uint32_t *at = &static_cast<sized_object*>(this)->hash_value;
        uint32_t hash = __atomic_load_n(at, __ATOMIC_RELAXED);
        if(hash != 0) return hash;
        uint32_t expected = 0, made = next_identity_hash();
        // two threads may ask at once: the first one's number is the object's
        if(__atomic_compare_exchange_n(at, &expected, made, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return made;
        return expected;
    }
    // an instance or statics: bits 37-63 of the header word, written once with a compare-and-swap that keeps every
    // other bit (the collector sets its own with an atomic OR on the same word: a retry sees them)
    uint64_t old = __atomic_load_n(&bits, __ATOMIC_RELAXED);
    uint32_t hash = (uint32_t)((old >> IDENTITY_HASH_SHIFT) & IDENTITY_HASH_BITS);
    if(hash != 0) return hash;
    uint64_t made = next_identity_hash() & IDENTITY_HASH_BITS;
    if(made == 0) made = 1;
    while(true) {
        if(__atomic_compare_exchange_n(&bits, &old, old | (made << IDENTITY_HASH_SHIFT), true, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
            return (uint32_t) made;
        // `old` is the word as it is now: a collector bit was set, or another thread made the hash first
        hash = (uint32_t)((old >> IDENTITY_HASH_SHIFT) & IDENTITY_HASH_BITS);
        if(hash != 0) return hash;
    }
}

// (unsafe: counted, but never "out of memory" - for what the handling of an out of memory needs)
sharp_object* create_object(sharp_class* sc, bool unsafe = false);
sharp_object* create_object(sharp_class* sc, Int size, bool unsafe = false);
sharp_object* create_static_object(sharp_class* sc);
sharp_object* create_object(Int size, data_type type, bool unsafe = false);
sharp_object* create_empty_array(data_type type);   // length 0, but an object
// a new array like `from` (its kind and element type), `length` long, its first elements copied from `from`, the rest 0
sharp_object* create_resized(sharp_object *from, Int length);
// called by an instruction at its start, before it makes an array: for a large one that does not fit, a full
// collection runs right there (sharp_object.cpp)
void make_room_for_array(Int length, size_t elementBytes);
// a new string with this text (one object: the header, then the bytes - also for an empty text)
sharp_object* create_string(std::string_view text, bool unsafe = false);
// a new string of two texts, one after the other: made once, each copied once
sharp_object* create_string(std::string_view first, std::string_view second, bool unsafe = false);
sharp_object* shared_text(Int operand);             // the shared string of a text literal (SHARED TEXT in sharp_object.cpp)
sharp_object* create_object(Int size, bool unsafe = false);
Int sizeof_object(sharp_object *o);
void cast_object(object *from, Int toClass);
void cast_numeric_array(object *from, Int toType);
bool lock_object(sharp_object *o);
class fiber;
void release_locks_left_by_exception(fiber *task, Int depth, Int fromPc, Int toPc);
void unlock_object(sharp_object *o);


#endif //SHARP_SHARP_OBJECT_H
