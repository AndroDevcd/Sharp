//
// Created by bknun on 4/26/2023.
//

#include "console_helper.h"
#include "memory/sharp_object.h"
#include "opcode/opcode_macros.h"
#include "multitasking/thread/sharp_thread.h"
#include "multitasking/fiber/fiber.h"
#include "reflect/reflect_helpers.h"
#include <cstdint>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#if __has_include(<charconv>)
#include <charconv>
#endif

// std::to_chars for a double (GCC 11 and later): the shortest digits in one go
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
#define SHORTEST_DIGITS_IN_ONE_GO 1
#else
#define SHORTEST_DIGITS_IN_ONE_GO 0
#endif

//
// natural_number(value): a decimal as text, the way a person would write it.
//
//      5.0                     ->  5
//      0.25                    ->  0.25
//      0.1                     ->  0.1          (not 0.1000000000000000055511151231257827)
//      0.1 + 0.2               ->  0.30000000000000004
//      1e21                    ->  1e+21        (very large and very small numbers keep an exponent)
//
// THE RULE: the FEWEST digits that still read back as exactly the same
// number. A double holds 15 to 17 significant digits; printing a fixed 16
// places after the point (what this VM did until November 2026) shows the
// zeros of every whole number and the rounding dust of every fraction. So:
// try 1 digit, then 2, then 3 ... and stop at the first that, read back in,
// gives the number we started with. That is what JavaScript, Python, Kotlin
// and Swift print too.
//
// The digits are then laid out without an exponent as long as that stays
// readable (up to 21 digits before the point, down to 6 zeros after it),
// and with one beyond that.
//
// natural_number_chars(value, out): the text natural_number() gives, written into `out` (room for 40 bytes);
// the length comes back. natural_number() below is this, in a std::string - the one rule for both.
//
// Three ways to the same text:
//   - a whole number below 1e15: its digits
//   - a decimal of at most 6 places below 1e9 (prices, coordinates, percentages - most decimals a program
//     writes): the digits of value * 10^places, with the point put in. It is taken only when that number
//     divided by 10^places gives back exactly the value: then it is a text of at most 15 digits that reads
//     back as the value, and no two different texts of 15 digits read back as the same double (they are
//     farther apart than two doubles are), so it is THE shortest one - what the general way would find,
//     found without printing and reading back
//   - anything else: the shortest digits that read back (std::to_chars), laid out as described above
size_t natural_number_chars(double value, char *out) {
    if(value != value) { memcpy(out, "NaN", 3); return 3; }
    if(value == 0) { out[0] = '0'; return 1; }                  // (also "minus zero")
    if(value > 1.7976931348623157e308) { memcpy(out, "Infinity", 8); return 8; }
    if(value < -1.7976931348623157e308) { memcpy(out, "-Infinity", 9); return 9; }

    char *at = out;
    char reverse[24];

    // a whole number: its digits straight away. Below 1e15 every whole number is exact.
    if(value > -1e15 && value < 1e15 && value == (double) (int64_t) value) {
        const int64_t whole = (int64_t) value;
        uint64_t left = whole < 0 ? (uint64_t) 0 - (uint64_t) whole : (uint64_t) whole;
        if(whole < 0) *at++ = '-';
        int n = 0;
        do { reverse[n++] = (char) ('0' + left % 10); left /= 10; } while(left != 0);
        while(n > 0) *at++ = reverse[--n];
        return (size_t) (at - out);
    }

    if(value < 0) *at++ = '-';
    const double magnitude = value < 0 ? -value : value;

    // a decimal of a few places
    if(magnitude >= 1e-6 && magnitude < 1e9) {
        static const double scales[] = { 1, 10, 100, 1e3, 1e4, 1e5, 1e6 };
        static const int64_t whole_scales[] = { 1, 10, 100, 1000, 10000, 100000, 1000000 };
        for(int places = 1; places <= 6; places++) {
            const double scaled = std::nearbyint(magnitude * scales[places]);
            if(scaled / scales[places] != magnitude) continue;
            const int64_t digits = (int64_t) scaled;
            uint64_t integer = (uint64_t) (digits / whole_scales[places]);
            uint64_t fraction = (uint64_t) (digits % whole_scales[places]);
            int n = 0;
            do { reverse[n++] = (char) ('0' + integer % 10); integer /= 10; } while(integer != 0);
            while(n > 0) *at++ = reverse[--n];
            *at++ = '.';
            at += places;
            for(int i = 1; i <= places; i++) { at[-i] = (char) ('0' + fraction % 10); fraction /= 10; }
            return (size_t) (at - out);
        }
    }

    // the shortest "d.ddddde+XX" that reads back as the same number
    char text[64];
#if SHORTEST_DIGITS_IN_ONE_GO
    auto made = std::to_chars(text, text + sizeof(text) - 1, magnitude, std::chars_format::scientific);
    *made.ptr = '\0';
#else
    // (an older compiler: try 1 digit, then 2 ... - up to 17 rounds of printing and reading back)
    for(int digits = 1; digits <= 17; digits++) {
        snprintf(text, sizeof(text), "%.*e", digits - 1, magnitude);
        if(strtod(text, nullptr) == magnitude) break;
    }
#endif

    // take it apart: the digits (without the point), the power of ten
    char digits[24];
    int count = 0;
    const char *from = text;
    while(*from != 'e' && *from != '\0') {
        if(*from != '.' && count < (int) sizeof(digits)) digits[count++] = *from;
        from++;
    }
    const int power = *from == 'e' ? atoi(from + 1) : 0;        // the first digit stands for 10^power

    if(power >= 0 && power < 21) {
        // an ordinary number: the digits, zeros up to the point if needed, then what follows the point
        if(count <= power + 1) {
            memcpy(at, digits, (size_t) count); at += count;
            for(int i = count; i < power + 1; i++) *at++ = '0';
        } else {
            memcpy(at, digits, (size_t) (power + 1)); at += power + 1;
            *at++ = '.';
            memcpy(at, digits + power + 1, (size_t) (count - power - 1)); at += count - power - 1;
        }
    } else if(power < 0 && power >= -7) {
        // a small fraction: 0.000ddd
        *at++ = '0'; *at++ = '.';
        for(int i = 0; i < -power - 1; i++) *at++ = '0';
        memcpy(at, digits, (size_t) count); at += count;
    } else {
        // too large or too small to read as plain digits: d.ddde+XX
        *at++ = digits[0];
        if(count > 1) {
            *at++ = '.';
            memcpy(at, digits + 1, (size_t) (count - 1)); at += count - 1;
        }
        *at++ = 'e';
        *at++ = power < 0 ? '-' : '+';
        int n = 0;
        int rest = power < 0 ? -power : power;
        do { reverse[n++] = (char) ('0' + rest % 10); rest /= 10; } while(rest != 0);
        while(n > 0) *at++ = reverse[--n];
    }
    return (size_t) (at - out);
}

std::string natural_number(double value) {
    char text[48];
    return std::string(text, natural_number_chars(value, text));
}

thread_local char buf[256];
void dbl_printf(int format, double value, int precision) {
    memset(buf, 0, sizeof(char)*256);
    auto task = thread_self->task;

    switch(format) {
        case 'd':
        case 'i':
            snprintf(buf, 256, "%d", (int)value);
            break;
        case 'u':
            snprintf(buf, 256, "%u", (unsigned int)value);
            break;
        case 'o':
            snprintf(buf, 256, "%o", (unsigned int)value);
            break;
        case 'x':
            snprintf(buf, 256, "%x", (unsigned int)value);
            break;
        case 'X':
            snprintf(buf, 256, "%X", (unsigned int)value);
            break;
        case 'f':
            if(precision) {
                stringstream ss;
                ss << "%." << precision << 'f';
                snprintf(buf, 256, ss.str().c_str(), value);
            } else
                snprintf(buf, 256, "%f", value);
            break;
        case 'F':
            if(precision) {
                stringstream ss;
                ss << "%." << precision << 'F';
                snprintf(buf, 256, ss.str().c_str(), value);
            } else
                snprintf(buf, 256, "%F", value);
            break;
        case 'e':
            snprintf(buf, 256, "%e", value);
            break;
        case 'E':
            snprintf(buf, 256, "%E", value);
            break;
        case 'g':
            snprintf(buf, 256, "%g", value);
            break;
        case 'G':
            snprintf(buf, 256, "%G", value);
            break;
        case 'a':
            snprintf(buf, 256, "%a", value);
            break;
        case 'A':
            snprintf(buf, 256, "%A", value);
            break;
        case 'c':
            snprintf(buf, 256, "%c", (unsigned int)value);
            break;
        case '%':
            snprintf(buf, 256, "%%");
            break;
        case 'n': {     // "natural": the fewest digits that read back as the same number
            string str(natural_number(value));
            copy_object(&push_stack_object, create_string(str));
            return;
        }
        case 'l': {
            string str(to_string((int64_t)value));
            copy_object(&push_stack_object, create_string(str));
            return;
        }
        case 'L': {
            string str(to_string((uint64_t)value));
            copy_object(&push_stack_object, create_string(str));
            return;
        }
        default: {
            string str(natural_number(value));
            copy_object(&push_stack_object, create_string(str));
            return;
        }
    }

    string str(buf);
    copy_object(&push_stack_object, create_string(str));
}

//
// WHAT THE PROGRAM PRINTS, AND WHEN IT REACHES THE SCREEN (console_helper.h says what is promised)
//
// The thread below sleeps until something was printed, lets the program go on printing for a few
// milliseconds, and flushes. Should something reach stdout that the VM did not write itself - C++
// the program called - it is flushed too, a little later: the thread also wakes without being told.
//
namespace {
    const int FLUSH_AFTER_MILLISECONDS = 5;         // after something was printed
    const int FLUSH_ANYWAY_MILLISECONDS = 100;      // and whether or not the VM knows of anything

    struct output_watch {
        std::mutex lock;
        std::condition_variable wake;
        std::atomic<bool> pending{false};           // something was printed since the last flush
    };

    // (made with `new` and never deleted: it must outlive the thread that waits on it, and that
    //  thread runs until the process is gone - a global object would be destroyed under it at exit)
    output_watch *output = nullptr;

    void flush_now_and_then() {
        for(;;) {
            {
                std::unique_lock<std::mutex> held(output->lock);
                output->wake.wait_for(held, std::chrono::milliseconds(FLUSH_ANYWAY_MILLISECONDS),
                                      [] { return output->pending.load(); });
            }
            if(output->pending.load())
                std::this_thread::sleep_for(std::chrono::milliseconds(FLUSH_AFTER_MILLISECONDS));
            output->pending.store(false);
            fflush(stdout);
        }
    }
}

void console_output_start() {
    if(output != nullptr) return;
    static char buffer[1 << 16];
    setvbuf(stdout, buffer, _IOFBF, sizeof(buffer));
    output = new output_watch();
    std::thread(flush_now_and_then).detach();
}

void console_output_written() {
    if(output == nullptr || output->pending.load(std::memory_order_relaxed)) return;
    if(!output->pending.exchange(true)) {
        std::lock_guard<std::mutex> held(output->lock);
        output->wake.notify_one();
    }
}

void console_output_flush() {
    fflush(stdout);
}
