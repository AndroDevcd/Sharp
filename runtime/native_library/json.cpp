//
// JSON, written: a text in its quotes (sharp_native.h). The walk over a document's values is the
// VM's (runtime/interrupts/native_library.cpp); READING JSON is yyjson's
// (runtime/interrupts/native/yyjson).
//
#include "sharp_native.h"
#include <cstring>

static inline uint8_t* escape_u(uint8_t *out, unsigned code) {
    static const char digits[] = "0123456789abcdef";
    *out++ = '\\'; *out++ = 'u';
    *out++ = (uint8_t) digits[(code >> 12) & 15]; *out++ = (uint8_t) digits[(code >> 8) & 15];
    *out++ = (uint8_t) digits[(code >> 4) & 15];  *out++ = (uint8_t) digits[code & 15];
    return out;
}

size_t sn_json_quote(const uint8_t *text, size_t n, int ascii_only, uint8_t *out) {
    uint8_t *at = out;
    *at++ = '"';
    size_t i = 0;
    while(i < n) {
        // the characters that go out as they are, as far as they reach, in one piece
        const size_t plain_from = i;
        while(i < n) {
            const uint8_t c = text[i];
            if(c < 32 || c == '"' || c == '\\' || c == 127 || (c >= 128 && ascii_only)) break;
            i++;
        }
        if(i > plain_from) {
            memcpy(at, text + plain_from, i - plain_from);
            at += i - plain_from;
            if(i >= n) break;
        }
        const unsigned ch = text[i];
        if(ch == '"') { *at++ = '\\'; *at++ = '"'; }
        else if(ch == '\\') { *at++ = '\\'; *at++ = '\\'; }
        else if(ch == 10) { *at++ = '\\'; *at++ = 'n'; }
        else if(ch == 13) { *at++ = '\\'; *at++ = 'r'; }
        else if(ch == 9) { *at++ = '\\'; *at++ = 't'; }
        else if(ch == 8) { *at++ = '\\'; *at++ = 'b'; }
        else if(ch == 12) { *at++ = '\\'; *at++ = 'f'; }
        else if(ch < 32 || ch == 127) { at = escape_u(at, ch); }
        else {
            // (only with ascii_only) one UTF-8 character: how many bytes follow the first one?
            size_t extra = 0;
            unsigned code = ch;
            if(ch >= 0xF0 && ch < 0xF8) { extra = 3; code = ch & 0x07; }
            else if(ch >= 0xE0) { extra = 2; code = ch & 0x0F; }
            else if(ch >= 0xC0) { extra = 1; code = ch & 0x1F; }
            bool valid = extra > 0 && i + extra < n;
            for(size_t k = 1; valid && k <= extra; k++) {
                const unsigned following = text[i + k];
                if(following < 0x80 || following > 0xBF) valid = false;
                else code = code * 64 + (following & 0x3F);
            }
            if(!valid) {
                // not UTF-8: the single byte as the character with that number
                at = escape_u(at, ch);
            } else {
                i += extra;
                if(code >= 0x10000) {
                    code -= 0x10000;
                    at = escape_u(at, 0xD800 + (code >> 10));
                    at = escape_u(at, 0xDC00 + (code & 0x3FF));
                } else {
                    at = escape_u(at, code);
                }
            }
        }
        i++;
    }
    *at++ = '"';
    return (size_t) (at - out);
}
