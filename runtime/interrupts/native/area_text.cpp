//
// Native library area `text` (Unicode: properties, case mapping, normalization, segmentation): the numbers 250 to 299 of `which`
// (runtime/interrupts/native_areas.h). The tables are two libraries of others in runtime/third_party/:
//   utf8proc    (MIT, Unicode 18.0.0) general category, combining class, display width, case mapping, normalization
//               (NFC / NFD / NFKC / NFKD, case folding), grapheme cluster breaks
//   ucd_tables  (generated from the Unicode Character Database; see its generate.py) scripts, word and sentence break
//               classes, numeric values, the special casing (one letter to several)
// What is here is the part that must be fast: decoding of UTF-8, the tables, normalization. The rules that are
// the library's own - words, sentences, the shape of the API - are Sharp (std.text unicode*), which asks this area for the
// classes of the code points and does the rest.
//
//      250  is the area there?                 ebx: 1
//      251  UTF-8 checked                      pop: the bytes; ebx: -1 when they are well-formed UTF-8 (no overlong form, no surrogate,
//                                              nothing above U+10FFFF, nothing cut short), else the index of the first byte that is not
//      252  UTF-8 decoded                      pop: the bytes; push: the code points (an _int64[]); ebx: how many places were not
//                                              well-formed - each ill-formed part (the "maximal subpart" of Unicode 3.9) is one U+FFFD
//      253  code points encoded                pop: the code points (an _int64[]); push: the UTF-8 bytes; ebx: how many were no
//                                              Unicode scalar value (a surrogate, negative or above U+10FFFF) and became U+FFFD
//      254  properties of a code point         ecx: the code point; ebx: category (bits 0-4, the order of utf8proc: Cn Lu Ll Lt Lm Lo
//                                              Mn Mc Me Nd Nl No Pc Pd Ps Pe Pi Pf Po Sm Sc Sk So Zs Zl Zp Cc Cf Cs Co),
//                                              width (bits 5-6), ambiguous East Asian width (bit 7), grapheme class (bits 8-13),
//                                              combining class (bits 16-23), default ignorable (bit 24), bidi mirrored (bit 25)
//      255  simple case mapping                ecx: the code point, egx: 0 upper, 1 lower, 2 title; ebx: the code point it maps to
//      256  normalized                         pop: the bytes; ecx: the form (0 NFC, 1 NFD, 2 NFKC, 3 NFKD, 4 case folded + NFC,
//                                              5 case folded + NFKC + default ignorables removed, 6 NFC without the marks);
//                                              push: the bytes; ebx: 1, or -1 (not well-formed UTF-8; push null)
//      257  grapheme cluster boundaries        pop: the bytes; push: the byte offsets of the boundaries (an _int64[], from 0 to the
//                                              size, both in); ebx: 1 (ill-formed parts are one U+FFFD each, as in 252)
//      258  full case mapping of many          pop: the code points (an _int64[]); ecx: 0 lower, 1 title, 2 upper; push: the code points
//                                              mapped, one to three for each (an _int64[]; the cases that depend on the place in the
//                                              word - the final sigma - are Sharp's); ebx: 1
//      259  the classes of code points         pop: the code points (an _int64[]); ecx: 0 word break class, 1 sentence break class,
//                                              2 script, 3 category, 4 width, 5 all of 254; push: one number each (an _int64[]); ebx: 1
//      260  numeric value, the numerator       ecx: the code point; ebx: the numerator (0 when there is no value)
//      261  numeric value, the denominator     ecx: the code point; ebx: the denominator (0 when there is no numeric value)
//      262  full case mapping                  ecx: the code point, egx: 0 lower, 1 title, 2 upper; push: the code points (an
//                                              _int64[]: "ß" upper is "SS"); ebx: 1.  Without the cases that depend on context
//                                              (the final sigma, Turkish, Lithuanian): Sharp does what can be done there
//      263  the name of a script               ecx: its number; push: the name (a string, null for a number that is none);
//                                              ebx: how many scripts there are
//      264  the Unicode version                push: "18.0.0" (a string); ebx: 1
//      anything else                           ebx: -1
//
// Nothing of the VM is made while an array is read: results go into a buffer first, and the object is made at the end.
//
#include "../native_areas.h"
#include "../../third_party/utf8proc/utf8proc.h"
#include "../../third_party/ucd_tables/ucd_tables.h"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace {

const uint8_t* text_bytes_of(sharp_object *data, size_t &count) {
    count = 0;
    if(data == nullptr) return nullptr;
    if(!data->holds_numbers() || !data->holds_bytes())
        throw vm_exception(vm.ill_state_except, "the text area works on an array of bytes (an _int8[])");
    count = data->length();
    return data->elements<uint8_t>();
}

const int64_t* text_numbers_of(sharp_object *data, size_t &count) {
    count = 0;
    if(data == nullptr) return nullptr;
    if(!data->is_number_array() || data->element_bytes() != 8)
        throw vm_exception(vm.ill_state_except, "the text area works on an array of code points (an _int64[])");
    count = data->length();
    return data->elements<int64_t>();
}

void text_push_bytes(const uint8_t *bytes, size_t count) {
    auto task = thread_self->task;
    if(count == 0) {
        copy_object(&push_stack_object, (sharp_object*) nullptr);
        return;
    }
    sharp_object *made = create_object((Int) count, type_int8);
    memcpy(made->elements<uint8_t>(), bytes, count);
    copy_object(&push_stack_object, made);
}

void text_push_numbers(const int64_t *numbers, size_t count) {
    auto task = thread_self->task;
    sharp_object *made = create_object((Int) count, type_int64);
    if(count > 0) memcpy(made->elements<int64_t>(), numbers, count * sizeof(int64_t));
    copy_object(&push_stack_object, made);
}

/**
 * One step of decoding at `i`: the code point (U+FFFD for what is ill-formed), and how many bytes it took. An ill-formed part is
 * the longest start of a well-formed sequence ("maximal subpart", Unicode 3.9 table 3-7), at least one byte.
 */
size_t decode_step(const uint8_t *p, size_t n, size_t i, uint32_t &cp, bool &bad) {
    uint8_t b = p[i];
    bad = false;
    if(b < 0x80) { cp = b; return 1; }
    size_t need;
    uint8_t low = 0x80, high = 0xBF;
    uint32_t value;
    if(b >= 0xC2 && b <= 0xDF) { need = 1; value = b & 0x1F; }
    else if(b >= 0xE0 && b <= 0xEF) {
        need = 2; value = b & 0x0F;
        if(b == 0xE0) low = 0xA0;
        if(b == 0xED) high = 0x9F;
    } else if(b >= 0xF0 && b <= 0xF4) {
        need = 3; value = b & 0x07;
        if(b == 0xF0) low = 0x90;
        if(b == 0xF4) high = 0x8F;
    } else { cp = 0xFFFD; bad = true; return 1; }
    size_t used = 1;
    for(size_t k = 0; k < need; k++) {
        if(i + used >= n) { cp = 0xFFFD; bad = true; return used; }
        uint8_t c = p[i + used];
        if(c < low || c > high) { cp = 0xFFFD; bad = true; return used; }
        low = 0x80; high = 0xBF;
        value = (value << 6) | (c & 0x3F);
        used++;
    }
    cp = value;
    return used;
}

void encode_one(std::vector<uint8_t> &out, uint32_t cp) {
    if(cp < 0x80) out.push_back((uint8_t) cp);
    else if(cp < 0x800) { out.push_back((uint8_t) (0xC0 | (cp >> 6))); out.push_back((uint8_t) (0x80 | (cp & 0x3F))); }
    else if(cp < 0x10000) {
        out.push_back((uint8_t) (0xE0 | (cp >> 12))); out.push_back((uint8_t) (0x80 | ((cp >> 6) & 0x3F))); out.push_back((uint8_t) (0x80 | (cp & 0x3F)));
    } else {
        out.push_back((uint8_t) (0xF0 | (cp >> 18))); out.push_back((uint8_t) (0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((uint8_t) (0x80 | ((cp >> 6) & 0x3F))); out.push_back((uint8_t) (0x80 | (cp & 0x3F)));
    }
}

int64_t pack_properties(uint32_t cp) {
    const utf8proc_property_t *p = utf8proc_get_property((utf8proc_int32_t) cp);
    int64_t v = (int64_t) (p->category & 31);
    v |= (int64_t) (p->charwidth & 3) << 5;
    v |= (int64_t) (p->ambiguous_width & 1) << 7;
    v |= (int64_t) (p->boundclass & 63) << 8;
    v |= (int64_t) (p->combining_class & 255) << 16;
    v |= (int64_t) (p->ignorable & 1) << 24;
    v |= (int64_t) (p->bidi_mirrored & 1) << 25;
    return v;
}

bool scalar_value(int64_t cp) { return cp >= 0 && cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF); }

}  // namespace

void op_native_area_text(Int which) {
    auto task = thread_self->task;
    if(which == 250) {
        registers[EBX].i = 1;
        return;
    }
    if(which == 251) {
        size_t n;
        const uint8_t *p = text_bytes_of(pop_stack_object.o, n);
        int64_t first_bad = -1;
        for(size_t i = 0; i < n;) {
            uint32_t cp; bool bad;
            size_t used = decode_step(p, n, i, cp, bad);
            if(bad) { first_bad = (int64_t) i; break; }
            i += used;
        }
        registers[EBX].i = first_bad;
        return;
    }
    if(which == 252) {
        size_t n;
        const uint8_t *p = text_bytes_of(pop_stack_object.o, n);
        std::vector<int64_t> cps;
        cps.reserve(n);
        int64_t replaced = 0;
        for(size_t i = 0; i < n;) {
            uint32_t cp; bool bad;
            i += decode_step(p, n, i, cp, bad);
            if(bad) replaced++;
            cps.push_back(cp);
        }
        text_push_numbers(cps.data(), cps.size());
        registers[EBX].i = replaced;
        return;
    }
    if(which == 253) {
        size_t n;
        const int64_t *cps = text_numbers_of(pop_stack_object.o, n);
        std::vector<uint8_t> out;
        out.reserve(n * 2);
        int64_t replaced = 0;
        for(size_t i = 0; i < n; i++) {
            if(scalar_value(cps[i])) encode_one(out, (uint32_t) cps[i]);
            else { encode_one(out, 0xFFFD); replaced++; }
        }
        text_push_bytes(out.data(), out.size());
        registers[EBX].i = replaced;
        return;
    }
    if(which == 254) {
        int64_t cp = registers[ECX].i;
        registers[EBX].i = (cp < 0 || cp > 0x10FFFF) ? 0 : pack_properties((uint32_t) cp);
        return;
    }
    if(which == 255) {
        int64_t cp = registers[ECX].i, kind = registers[EGX].i;
        if(cp < 0 || cp > 0x10FFFF) { registers[EBX].i = cp; return; }
        // utf8proc maps U+00DF to U+1E9E (capital sharp s) in upper and title case; UnicodeData.txt gives it no simple mapping
        // (SpecialCasing.txt: "SS" / "Ss", which 258 and 262 do)
        if(cp == 0xDF && kind != 1) { registers[EBX].i = cp; return; }
        utf8proc_int32_t c = (utf8proc_int32_t) cp;
        registers[EBX].i = kind == 0 ? utf8proc_toupper(c) : kind == 1 ? utf8proc_tolower(c) : utf8proc_totitle(c);
        return;
    }
    if(which == 256) {
        size_t n;
        const uint8_t *p = text_bytes_of(pop_stack_object.o, n);
        int64_t form = registers[ECX].i;
        unsigned int options = UTF8PROC_STABLE;
        switch(form) {
            case 0: options |= UTF8PROC_COMPOSE; break;
            case 1: options |= UTF8PROC_DECOMPOSE; break;
            case 2: options |= UTF8PROC_COMPOSE | UTF8PROC_COMPAT; break;
            case 3: options |= UTF8PROC_DECOMPOSE | UTF8PROC_COMPAT; break;
            case 4: options |= UTF8PROC_COMPOSE | UTF8PROC_CASEFOLD; break;
            case 5: options |= UTF8PROC_COMPOSE | UTF8PROC_COMPAT | UTF8PROC_CASEFOLD | UTF8PROC_IGNORE; break;
            case 6: options |= UTF8PROC_COMPOSE | UTF8PROC_STRIPMARK; break;
            default: throw vm_exception(vm.ill_state_except, "a normalization form is 0 to 6");
        }
        if(n == 0) {
            copy_object(&push_stack_object, (sharp_object*) nullptr);
            registers[EBX].i = 1;
            return;
        }
        utf8proc_uint8_t *result = nullptr;
        utf8proc_ssize_t made = utf8proc_map((const utf8proc_uint8_t*) p, (utf8proc_ssize_t) n, &result, (utf8proc_option_t) options);
        if(made < 0) {
            copy_object(&push_stack_object, (sharp_object*) nullptr);
            registers[EBX].i = -1;
            return;
        }
        std::vector<uint8_t> copy(result, result + made);
        utf8proc_free(result);
        text_push_bytes(copy.data(), copy.size());
        registers[EBX].i = 1;
        return;
    }
    if(which == 257) {
        size_t n;
        const uint8_t *p = text_bytes_of(pop_stack_object.o, n);
        std::vector<int64_t> bounds;
        bounds.push_back(0);
        utf8proc_int32_t state = 0;
        uint32_t before = 0;
        bool first = true;
        for(size_t i = 0; i < n;) {
            uint32_t cp; bool bad;
            size_t at = i;
            i += decode_step(p, n, i, cp, bad);
            if(!first && utf8proc_grapheme_break_stateful((utf8proc_int32_t) before, (utf8proc_int32_t) cp, &state)) bounds.push_back((int64_t) at);
            first = false;
            before = cp;
        }
        if(n > 0) bounds.push_back((int64_t) n);
        text_push_numbers(bounds.data(), bounds.size());
        registers[EBX].i = 1;
        return;
    }
    if(which == 258) {
        size_t n;
        const int64_t *cps = text_numbers_of(pop_stack_object.o, n);
        int64_t kind = registers[ECX].i;
        if(kind < 0 || kind > 2) throw vm_exception(vm.ill_state_except, "the case mapping is 0 lower, 1 title, 2 upper");
        std::vector<int64_t> out;
        out.reserve(n + n / 8);
        for(size_t i = 0; i < n; i++) {
            int64_t cp = cps[i];
            uint32_t special[3];
            int count = (cp < 0 || cp > 0x10FFFF) ? 0 : ucd_special_case((uint32_t) cp, (int) kind, special);
            if(count > 0) {
                for(int k = 0; k < count; k++) out.push_back(special[k]);
            } else if(cp < 0 || cp > 0x10FFFF) {
                out.push_back(cp);
            } else {
                utf8proc_int32_t c = (utf8proc_int32_t) cp;
                out.push_back(kind == 0 ? utf8proc_tolower(c) : kind == 1 ? utf8proc_totitle(c) : utf8proc_toupper(c));
            }
        }
        text_push_numbers(out.data(), out.size());
        registers[EBX].i = 1;
        return;
    }
    if(which == 259) {
        size_t n;
        const int64_t *cps = text_numbers_of(pop_stack_object.o, n);
        int64_t kind = registers[ECX].i;
        if(kind < 0 || kind > 5) throw vm_exception(vm.ill_state_except, "the kind of class asked of the text area is 0 to 5");
        std::vector<int64_t> out(n);
        for(size_t i = 0; i < n; i++) {
            int64_t cp = cps[i];
            if(cp < 0 || cp > 0x10FFFF) { out[i] = 0; continue; }
            uint32_t c = (uint32_t) cp;
            switch(kind) {
                case 0: out[i] = ucd_word_break(c); break;
                case 1: out[i] = ucd_sentence_break(c); break;
                case 2: out[i] = ucd_script(c); break;
                case 3: out[i] = utf8proc_get_property((utf8proc_int32_t) c)->category & 31; break;
                case 4: out[i] = utf8proc_get_property((utf8proc_int32_t) c)->charwidth & 3; break;
                default: out[i] = pack_properties(c); break;
            }
        }
        text_push_numbers(out.data(), out.size());
        registers[EBX].i = 1;
        return;
    }
    if(which == 260 || which == 261) {
        int64_t cp = registers[ECX].i, numerator = 0, denominator = 0;
        if(cp < 0 || cp > 0x10FFFF || !ucd_numeric((uint32_t) cp, &numerator, &denominator)) { numerator = 0; denominator = 0; }
        registers[EBX].i = which == 260 ? numerator : denominator;
        return;
    }
    if(which == 262) {
        int64_t cp = registers[ECX].i, kind = registers[EGX].i;
        if(kind < 0 || kind > 2) throw vm_exception(vm.ill_state_except, "the full case mapping is 0 lower, 1 title, 2 upper");
        std::vector<int64_t> out;
        uint32_t special[3];
        int count = (cp < 0 || cp > 0x10FFFF) ? 0 : ucd_special_case((uint32_t) cp, (int) kind, special);
        if(count > 0) {
            for(int i = 0; i < count; i++) out.push_back(special[i]);
        } else if(cp < 0 || cp > 0x10FFFF) {
            out.push_back(cp);
        } else {
            utf8proc_int32_t c = (utf8proc_int32_t) cp;
            out.push_back(kind == 0 ? utf8proc_tolower(c) : kind == 1 ? utf8proc_totitle(c) : utf8proc_toupper(c));
        }
        text_push_numbers(out.data(), out.size());
        registers[EBX].i = 1;
        return;
    }
    if(which == 263) {
        int64_t id = registers[ECX].i;
        const char *name = (id < 0 || id > 100000) ? nullptr : ucd_script_name((int) id);
        registers[EBX].i = ucd_script_count();
        if(name == nullptr) copy_object(&push_stack_object, (sharp_object*) nullptr);
        else copy_object(&push_stack_object, create_string(std::string_view(name)));
        return;
    }
    if(which == 264) {
        copy_object(&push_stack_object, create_string(std::string_view(ucd_unicode_version())));
        registers[EBX].i = 1;
        return;
    }
    registers[EBX].i = -1;
}
