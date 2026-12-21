//
// See view.h.
//
// HOW THE SCREEN IS DRAWN. Every drawing makes the whole screen anew as rows of
// text, each exactly as wide as the terminal (compose), and then writes only
// the rows that differ from what is on the terminal already (draw). So nothing
// flickers, and no part of the code has to know what another part left there.
//
// WHO DRAWS. The prompt's thread, after every key and every command; and the
// thread that reads what the program prints, when something arrives. One lock
// (screen_mut) is held for a whole drawing and for every change to what is
// drawn.
//
// WHAT THE RIGHT-HAND BOXES SHOW is worked out by the prompt's thread while the
// program is held (refresh_boxes) and kept as plain rows of text: the drawing
// itself never reads the program's memory, so the output thread may draw while
// the program runs.
//

// THE TERMINAL ITSELF is the one part that differs between the systems: how it
// is written to, how large it is, how a key is read, how the process's output
// is turned into a pipe. That part is here twice ("The terminal", "The
// keyboard", take_the_terminal); everything else is the same code. On Windows
// the console is asked to understand the same escape sequences (Windows 10 and
// later do), so what is drawn is the same text.
//

#include "view.h"
#include "../commands/commands.h"
#include "../values/values.h"
#include "../../runtime/multitasking/fiber/fiber.h"
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#else
#include <termios.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <poll.h>
#endif
#include <csignal>
#include <deque>
#include <iomanip>
#include <algorithm>
#include <thread>
#include <mutex>
#include <atomic>

#define NARROWEST 100           // the fewest columns the boxes fit in
#define LOWEST 20               // ... and the fewest lines
#define LINES_KEPT 5000         // how many lines of each left-hand box are kept to scroll back to
#define SOURCE_LINES_KEPT 200   // how many source lines around the current one are kept for the source box

static bool full = false;
#ifdef _WIN32
static HANDLE screen = INVALID_HANDLE_VALUE;        // the console itself, opened by its own name: the output streams become a pipe
static HANDLE keyboard = INVALID_HANDLE_VALUE;
static DWORD screen_as_found = 0;                   // the console's settings before sdb changed them
static DWORD keys_as_found = 0;
#else
static int terminal = -1;                           // the terminal itself: a copy kept when the output streams became a pipe
static termios as_found;                            // the terminal's settings before sdb changed them
#endif
static std::recursive_mutex &screen_mut = *new std::recursive_mutex();
static debug_session *session = nullptr;

// ---- what is drawn
static std::deque<string> output_lines;             // what the program printed, a line each
static string output_unfinished;                    // ... and its last line, when no line end has come yet
static std::deque<string> talk_lines;               // what was typed to sdb and what it answered
static int scrolled_back = 0;                       // how many lines the sdb box is scrolled back (PageUp)
static string typed;                                // the command being typed
static size_t cursor = 0;                           // where in it the next character goes (a byte of `typed`, never inside a character)
static std::vector<string> given;                   // the commands given before (Up / Down)
static size_t given_at = 0;
static string last_line;                            // the screen's last line: why the program stopped
static bool running = false;
static bool over = false;                           // the program has ended: Enter leaves sdb

static string source_title;
static std::vector<string> source_rows;             // the source around the current line ...
static int source_current = -1;                     // ... and which of them the current line is (-1: none)
static std::vector<string> local_rows;
static std::vector<string> call_rows;

static std::vector<string> on_screen;               // the rows the terminal shows now
static std::atomic<bool> resized(false);
static bool colours = true;

bool view_is_full() {
    return full;
}

// ---------------------------------------------------------------------------------
// The terminal
// ---------------------------------------------------------------------------------

static void size_changed(int) {
    resized = true;
}

#ifdef _WIN32

/** (the text is UTF-8; the console takes it as UTF-16, whatever code page it is set to) */
static void to_terminal(const string &text) {
    if(text.empty()) return;
    int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    if(count <= 0) return;
    std::vector<wchar_t> wide((size_t)count);
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), wide.data(), count);

    DWORD done = 0;
    while(done < (DWORD)count) {
        DWORD wrote = 0;
        if(!WriteConsoleW(screen, wide.data() + done, (DWORD)count - done, &wrote, nullptr) || wrote == 0) return;
        done += wrote;
    }
}

static void terminal_size(int &columns, int &lines) {
    CONSOLE_SCREEN_BUFFER_INFO size;
    columns = 0;
    lines = 0;
    if(GetConsoleScreenBufferInfo(screen != INVALID_HANDLE_VALUE ? screen : GetStdHandle(STD_OUTPUT_HANDLE), &size)) {
        columns = size.srWindow.Right - size.srWindow.Left + 1;     // (the window: the buffer behind it may be longer)
        lines = size.srWindow.Bottom - size.srWindow.Top + 1;
    }
}

/** keys come one at a time and are not shown by the console: sdb reads and shows them itself */
static void keys_to_sdb() {
    // (ENABLE_PROCESSED_INPUT stays: Ctrl+C is still the pause; a change of the window's size comes as an event)
    DWORD mode = keys_as_found & ~(DWORD)(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_VIRTUAL_TERMINAL_INPUT);
    SetConsoleMode(keyboard, mode | ENABLE_PROCESSED_INPUT | ENABLE_WINDOW_INPUT);
}

/** the keyboard as the program expects it: a line at a time, shown as typed */
static void keys_to_the_program() {
    SetConsoleMode(keyboard, keys_as_found);
}

/** (also run when the process ends by any road) */
static void give_the_terminal_back() {
    if(!full) return;
    full = false;
    keys_to_the_program();
    to_terminal("\x1b[0m\x1b[?25h\x1b[?1049l");     // plain text, the cursor shown, the first screen again
    SetConsoleMode(screen, screen_as_found);
}

bool view_can_be_full(string &why) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD inMode = 0, outMode = 0;
    // (a console answers for its settings; a pipe, a file - and the terminal of Git Bash, which is a pipe - do not)
    if(!GetConsoleMode(in, &inMode) || !GetConsoleMode(out, &outMode)) return false;

    // the boxes are drawn with escape sequences: the console must take them (Windows 10 and later)
    if(!SetConsoleMode(out, outMode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
        why = "this console cannot be drawn on (it takes Windows 10 or later)";
        return false;
    }
    SetConsoleMode(out, outMode);

    int columns, lines;
    terminal_size(columns, lines);
    if(columns < NARROWEST || lines < LOWEST) {
        stringstream words;
        words << "the terminal is " << columns << " by " << lines << ", and the boxes need " << NARROWEST << " by " << LOWEST;
        why = words.str();
        return false;
    }
    return true;
}

/** the next bytes of what the program printed; 0 or less when there will be no more */
static int read_printed(int from, char *bytes, int room) {
    return _read(from, bytes, (unsigned)room);
}

/**
 * The console is sdb's from here on: its settings are kept to be given back,
 * and what the process prints goes into a pipe. Gives the end of the pipe to
 * read from, or -1 when that cannot be done (the view stays plain).
 */
static int take_the_terminal() {
    keyboard = GetStdHandle(STD_INPUT_HANDLE);
    screen = CreateFileA("CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    int ends[2];
    if(screen == INVALID_HANDLE_VALUE || !GetConsoleMode(keyboard, &keys_as_found) || !GetConsoleMode(screen, &screen_as_found)
       || _pipe(ends, 65536, _O_BINARY) != 0) {
        return -1;
    }
    SetConsoleMode(screen, screen_as_found | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);

    _dup2(ends[1], 1);
    _dup2(ends[1], 2);
    _close(ends[1]);
    // (code that asks Windows itself for the output streams gets the pipe too)
    SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1));
    SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(2));
    setvbuf(stdout, nullptr, _IONBF, 0);            // (Windows has no line buffering: "by the line" there means "when full")
    return ends[0];
}

#else

static void to_terminal(const string &text) {
    size_t done = 0;
    while(done < text.size()) {
        ssize_t wrote = write(terminal, text.data() + done, text.size() - done);
        if(wrote <= 0) return;
        done += (size_t)wrote;
    }
}

static void terminal_size(int &columns, int &lines) {
    winsize size;
    columns = 0;
    lines = 0;
    if(ioctl(terminal >= 0 ? terminal : STDOUT_FILENO, TIOCGWINSZ, &size) == 0) {
        columns = size.ws_col;
        lines = size.ws_row;
    }
}

/** keys come one at a time and are not shown by the terminal: sdb reads and shows them itself */
static void keys_to_sdb() {
    termios raw = as_found;
    raw.c_lflag &= ~(ICANON | ECHO);        // (ISIG stays: Ctrl+C is still the pause)
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);
}

/** the keyboard as the program expects it: a line at a time, shown as typed */
static void keys_to_the_program() {
    tcsetattr(STDIN_FILENO, TCSANOW, &as_found);
}

/** (also run when the process ends by any road) */
static void give_the_terminal_back() {
    if(!full) return;
    full = false;
    keys_to_the_program();
    to_terminal("\x1b[0m\x1b[?25h\x1b[?1049l");     // plain text, the cursor shown, the first screen again
}

bool view_can_be_full(string &why) {
    if(!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) return false;
    const char *kind = getenv("TERM");
    if(kind == nullptr || string(kind) == "dumb") {
        why = "this terminal cannot be drawn on";
        return false;
    }

    int columns, lines;
    terminal_size(columns, lines);
    if(columns < NARROWEST || lines < LOWEST) {
        stringstream words;
        words << "the terminal is " << columns << " by " << lines << ", and the boxes need " << NARROWEST << " by " << LOWEST;
        why = words.str();
        return false;
    }
    return true;
}

/** the next bytes of what the program printed; 0 or less when there will be no more */
static int read_printed(int from, char *bytes, int room) {
    return (int)read(from, bytes, (size_t)room);
}

/**
 * The terminal is sdb's from here on: its settings are kept to be given back,
 * and what the process prints goes into a pipe. Gives the end of the pipe to
 * read from, or -1 when that cannot be done (the view stays plain).
 */
static int take_the_terminal() {
    tcgetattr(STDIN_FILENO, &as_found);
    terminal = dup(STDOUT_FILENO);
    int ends[2];
    if(terminal < 0 || pipe(ends) != 0) return -1;
    dup2(ends[1], STDOUT_FILENO);
    dup2(ends[1], STDERR_FILENO);
    close(ends[1]);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    std::signal(SIGWINCH, size_changed);
    return ends[0];
}

#endif

// ---------------------------------------------------------------------------------
// Text that fits
// ---------------------------------------------------------------------------------

/**
 * `text` as exactly `width` places on the screen: what does not print is left
 * out (a tab is four blanks; an escape sequence the program sent - colours -
 * is dropped whole), what is too long is cut, what is too short gets blanks.
 * (A character counts as one place: wide ones, as in Chinese, come out wrong.)
 */
static string fitted(const string &text, int width) {
    string made;
    int places = 0;

    for(size_t i = 0; i < text.size() && places < width; i++) {
        unsigned char c = (unsigned char)text[i];
        if(c == 0x1b) {
            // an escape sequence: ESC [ ... a letter
            if(i + 1 < text.size() && text[i + 1] == '[') {
                i += 2;
                while(i < text.size() && !((text[i] >= '@' && text[i] <= '~'))) i++;
            }
            continue;
        }
        if(c == '\t') {
            for(int blank = 0; blank < 4 && places < width; blank++) { made += ' '; places++; }
            continue;
        }
        if(c < 32 || c == 127) continue;

        made += (char)c;
        if((c & 0xC0) != 0x80) places++;            // (the first byte of a character; the others follow it)
        // the rest of this character's bytes belong to the same place
        while(i + 1 < text.size() && ((unsigned char)text[i + 1] & 0xC0) == 0x80) made += text[++i];
    }
    if(places < width) made += string(width - places, ' ');
    return made;
}

/** how many places a text takes */
static int places_of(const string &text) {
    int places = 0;
    for(unsigned char c : text) {
        if((c & 0xC0) != 0x80) places++;
    }
    return places;
}

/** `─` so many times */
static string dashes(int count) {
    string made;
    for(int i = 0; i < count; i++) made += "─";
    return made;
}

/** the top or a dividing line of a box, with a title in it: `┌ output ─────┐` */
static string edge(const string &left, const string &title, const string &right, int width) {
    string shown = title.empty() ? "" : " " + title + " ";
    if(places_of(shown) > width - 2) shown = fitted(shown, width - 2);
    return left + shown + dashes(width - 2 - places_of(shown)) + right;
}

/** one line inside a box: `│ text      │` */
static string inside(const string &text, int width, bool strong = false) {
    string cell = fitted(text, width - 3);
    if(strong && colours) cell = "\x1b[1m" + cell + "\x1b[0m";
    return "│ " + cell + "│";
}

// ---------------------------------------------------------------------------------
// The screen
// ---------------------------------------------------------------------------------

/** a line cut into pieces of at most `width` places, so that all of it can be read in a box */
static void wrap_into(std::deque<string> &rows, const string &line, int width) {
    if(places_of(line) <= width) {
        rows.push_back(line);
        return;
    }
    string piece;
    int places = 0;
    for(size_t i = 0; i < line.size(); i++) {
        unsigned char c = (unsigned char)line[i];
        if((c & 0xC0) != 0x80 && places == width) {
            rows.push_back(piece);
            piece = "    ";                             // (what follows belongs to the line above)
            places = 4;
        }
        piece += (char)c;
        if((c & 0xC0) != 0x80) places++;
    }
    rows.push_back(piece);
}

/** the last lines of a box as rows that fit it: long lines take several (only as many lines as can be in view are cut up) */
static std::deque<string> rows_of(const std::deque<string> &lines, int width, int most) {
    std::deque<string> rows;
    size_t from = lines.size() > (size_t)most ? lines.size() - most : 0;
    for(size_t i = from; i < lines.size(); i++) wrap_into(rows, lines[i], width);
    return rows;
}

/** the last `count` lines of a box, with `lines` at their end shown `back` lines further up */
static std::vector<string> window_of(const std::deque<string> &lines, int count, int back) {
    std::vector<string> shown;
    int last = std::max(0, (int)lines.size() - back);
    int first = std::max(0, last - count);
    if(last - first < count) last = std::min((int)lines.size(), first + count);     // (scrolled back to the top)
    for(int i = first; i < last; i++) shown.push_back(lines[i]);
    while((int)shown.size() < count) shown.push_back("");      // fewer lines than room: they stand at the top
    return shown;
}

/** every row of the screen, each `columns` places wide (screen_mut held) */
static std::vector<string> compose(int columns, int lines) {
    std::vector<string> rows;
    int left = columns * 45 / 100;
    int right = columns - left;
    int body = lines - 1;                           // (the last line is the one below the boxes)

    // ---- the left side: the program's output above, sdb below
    int output_inside = std::max(3, (body - 3) * 40 / 100);
    int talk_inside = body - 3 - output_inside;

    std::deque<string> printed = output_lines;
    if(!output_unfinished.empty()) printed.push_back(output_unfinished);

    std::deque<string> said = talk_lines;
    if(over) said.push_back("(press Enter to leave sdb)");
    else if(running) said.push_back("(the program is running: Ctrl+C stops it; what you type goes to it)");
    else {
        // the cursor: a block after the line, a bar between two characters of it
        string mark = scrolled_back != 0 ? "" : cursor >= typed.size() ? "█" : "│";
        said.push_back("(sdb) " + typed.substr(0, cursor) + mark + typed.substr(cursor));
    }

    // (a line longer than its box goes on in the next row)
    printed = rows_of(printed, left - 3, output_inside);
    said = rows_of(said, left - 3, talk_inside + scrolled_back);

    std::vector<string> leftRows;
    leftRows.push_back(edge("┌", "output", "┐", left));
    for(const string &line : window_of(printed, output_inside, 0)) leftRows.push_back(inside(line, left));
    leftRows.push_back(edge("├", scrolled_back > 0 ? "sdb (scrolled back: PageDown comes forward)" : "sdb", "┤", left));
    for(const string &line : window_of(said, talk_inside, scrolled_back)) leftRows.push_back(inside(line, left));
    leftRows.push_back(edge("└", "", "┘", left));

    // ---- the right side: the source, the variables, the calls
    int available = body - 4;
    int source_inside = available * 50 / 100;
    int locals_inside = available * 25 / 100;
    int calls_inside = available - source_inside - locals_inside;

    std::vector<string> rightRows;
    rightRows.push_back(edge("┌", source_title.empty() ? "source" : source_title, "┐", right));
    // the current line in the middle of its box, when there are more lines than room
    int first = 0;
    if((int)source_rows.size() > source_inside && source_current >= 0) {
        first = source_current - source_inside / 2;
        first = std::max(0, std::min(first, (int)source_rows.size() - source_inside));
    }
    for(int i = 0; i < source_inside; i++) {
        int at = first + i;
        rightRows.push_back(inside(at < (int)source_rows.size() ? source_rows[at] : "", right, at == source_current));
    }
    rightRows.push_back(edge("├", "locals", "┤", right));
    for(int i = 0; i < locals_inside; i++) rightRows.push_back(inside(i < (int)local_rows.size() ? local_rows[i] : "", right));
    rightRows.push_back(edge("├", "calls", "┤", right));
    for(int i = 0; i < calls_inside; i++) rightRows.push_back(inside(i < (int)call_rows.size() ? call_rows[i] : "", right));
    rightRows.push_back(edge("└", "", "┘", right));

    for(int i = 0; i < body; i++) rows.push_back(leftRows[i] + rightRows[i]);
    rows.push_back(fitted(" " + (running ? string("running") : last_line), columns));
    return rows;
}

/** bring the terminal in line with what is to be shown (takes screen_mut) */
static void draw() {
    if(!full) return;
    std::lock_guard<std::recursive_mutex> lock(screen_mut);

    int columns, lines;
    terminal_size(columns, lines);
    // (the size is looked at too: while the program runs nothing tells a Windows console's change)
    static int drawn_columns = 0, drawn_lines = 0;
    if(resized.exchange(false) || columns != drawn_columns || lines != drawn_lines) on_screen.clear();
    drawn_columns = columns;
    drawn_lines = lines;

    if(columns < NARROWEST || lines < LOWEST) {
        on_screen.clear();
        to_terminal("\x1b[2J\x1b[1;1Hthe terminal is too small for sdb's boxes: make it larger");
        return;
    }

    std::vector<string> rows = compose(columns, lines);
    if(on_screen.size() != rows.size()) {
        on_screen.assign(rows.size(), "");
        to_terminal("\x1b[2J");
    }

    string changes = "\x1b[?25l";                   // (the cursor is hidden: the prompt draws its own)
    for(size_t i = 0; i < rows.size(); i++) {
        if(rows[i] == on_screen[i]) continue;
        stringstream place;
        place << "\x1b[" << i + 1 << ";1H";
        changes += place.str() + rows[i];
        on_screen[i] = rows[i];
    }
    // while the program runs the terminal shows what is typed itself: on the last line, after the word there
    stringstream rest;
    rest << "\x1b[" << lines << ";" << 10 << "H";
    if(running) changes += rest.str() + "\x1b[?25h";
    to_terminal(changes);
}

static void keep(std::deque<string> &lines, const string &line) {
    lines.push_back(line);
    if(lines.size() > LINES_KEPT) lines.pop_front();
}

// ---------------------------------------------------------------------------------
// What the program prints
// ---------------------------------------------------------------------------------

/** the thread that reads the pipe the program's output goes into, for as long as the process lives */
static void read_the_output(int from) {
    // SDB_OUTPUT_COPY=<file>: everything the program printed, written to a file as well - the boxes
    // go when sdb ends, and with them what a program that crashed said last
    FILE *copy = getenv("SDB_OUTPUT_COPY") != nullptr ? fopen(getenv("SDB_OUTPUT_COPY"), "w") : nullptr;

    char bytes[8192];
    for(;;) {
        int count = read_printed(from, bytes, (int)sizeof(bytes));
        if(count <= 0) return;
        if(copy != nullptr) {
            fwrite(bytes, 1, (size_t)count, copy);
            fflush(copy);
        }
        {
            std::lock_guard<std::recursive_mutex> lock(screen_mut);
            for(int i = 0; i < count; i++) {
                if(bytes[i] == '\n') {
                    keep(output_lines, output_unfinished);
                    output_unfinished.clear();
                } else if(bytes[i] != '\r') {
                    output_unfinished += bytes[i];
                }
            }
        }
        draw();
    }
}

// ---------------------------------------------------------------------------------
// The right-hand boxes, from the held program
// ---------------------------------------------------------------------------------

/** work out what the three boxes show (the prompt's thread, while the program is held) */
static void refresh_boxes() {
    std::string title;
    std::vector<string> source, locals, calls;
    int current = -1;

    frame_view frame;
    if(session != nullptr && session->look != nullptr
       && (frame_at(session->look, session->frame, frame) || frame_at(session->look, 0, frame))) {
        sharp_function *function = frame.place.function;
        Int file = function->sourceFile;
        Int line = line_of(function, frame.place.pc);
        title = shown_file(file) + " ─ " + name_of(function);

        // the lines of the file that hold a breakpoint
        std::vector<Int> marked;
        for(breakpoint &point : sdb_breakpoints()) {
            for(code_place &place : point.places) {
                if(point.on && place.function->sourceFile == file) marked.push_back(line_of(place.function, place.pc));
            }
        }

        Int count = source_line_count(file);
        if(count == 0) {
            source.push_back("(the program does not carry its source text: build it with -dbg)");
        } else {
            Int from = std::max((Int)1, line - SOURCE_LINES_KEPT / 2);
            Int to = std::min(count, from + SOURCE_LINES_KEPT);
            for(Int at = from; at <= to; at++) {
                bool stops = std::find(marked.begin(), marked.end(), at) != marked.end();
                stringstream row;
                row << (at == line ? "→" : stops ? "●" : " ") << std::setw(5) << at << "  " << source_line(file, at);
                if(at == line) current = (int)source.size();
                source.push_back(row.str());
            }
        }

        std::vector<const local_data*> seen = locals_in_view(frame);
        size_t widest = 0;
        for(const local_data *local : seen) widest = std::max(widest, written_name(*local).size());
        for(const local_data *local : seen) {
            held_value value;
            string problem;
            string name = written_name(*local);
            string row = name + string(widest - name.size(), ' ') + " = ";
            if(is_being_declared(frame, *local)) row += "(not set yet)";
            else if(value_of_local(frame, *local, value, problem)) row += text_of(value);
            else row += "(" + problem + ")";
            locals.push_back(row);
        }
        if(seen.empty() && function->localCount == 0) locals.push_back("(no names: build with -dbg and without -O)");

        std::vector<code_place> stack = call_stack_of(session->look);
        for(size_t i = 0; i < stack.size(); i++) {
            stringstream row;
            row << ((Int)i == frame.index ? "* " : "  ") << i << "  " << describe_place(stack[i]);
            calls.push_back(row.str());
        }
    }

    std::lock_guard<std::recursive_mutex> lock(screen_mut);
    source_title = title;
    source_rows = source;
    source_current = current;
    local_rows = locals;
    call_rows = calls;
}

// ---------------------------------------------------------------------------------
// The view's life
// ---------------------------------------------------------------------------------

void view_begin(debug_session *theSession) {
    session = theSession;
    colours = getenv("NO_COLOR") == nullptr;

    // What the process prints goes into a pipe from now on, and a thread reads it into the output
    // box; sdb keeps the terminal itself to draw on. (Without a buffer in between: a line the
    // program printed must be in the box when the program stops.)
    cout << flush;
    fflush(stdout);
    int printed = take_the_terminal();
    if(printed < 0) return;
    cout.setf(std::ios::unitbuf);
    std::thread(read_the_output, printed).detach();

    full = true;
    atexit(give_the_terminal_back);
    to_terminal("\x1b[?1049h\x1b[2J");              // the terminal's second screen, empty
    keys_to_sdb();
    draw();
}

void view_say(const string &line) {
    std::lock_guard<std::recursive_mutex> lock(screen_mut);
    keep(talk_lines, line);
    scrolled_back = 0;
}

void view_program_stopped(const string &why) {
    keys_to_sdb();
    refresh_boxes();
    {
        std::lock_guard<std::recursive_mutex> lock(screen_mut);
        running = false;
        last_line = why;
    }
    draw();
}

void view_refresh() {
    refresh_boxes();
    draw();
}

void view_program_runs() {
    {
        std::lock_guard<std::recursive_mutex> lock(screen_mut);
        running = true;
        scrolled_back = 0;
    }
    keys_to_the_program();
    draw();
}

/** the next key: a character, or one of the names below; 0 when a tenth of a second passed without one */
enum { KEY_NONE = 0, KEY_UP = 1000, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_WORD_LEFT, KEY_WORD_RIGHT, KEY_HOME, KEY_END, KEY_DELETE,
       KEY_PAGE_UP, KEY_PAGE_DOWN, KEY_END_OF_INPUT };

#ifdef _WIN32

/** a character as the bytes of its UTF-8: the first is given back now, the others wait their turn */
static std::deque<int> bytes_waiting;

static int as_bytes(unsigned long character) {
    if(character < 0x80) return (int)character;
    if(character < 0x800) {
        bytes_waiting.push_back(0x80 | (character & 0x3F));
        return (int)(0xC0 | (character >> 6));
    }
    if(character < 0x10000) {
        bytes_waiting.push_back(0x80 | ((character >> 6) & 0x3F));
        bytes_waiting.push_back(0x80 | (character & 0x3F));
        return (int)(0xE0 | (character >> 12));
    }
    bytes_waiting.push_back(0x80 | ((character >> 12) & 0x3F));
    bytes_waiting.push_back(0x80 | ((character >> 6) & 0x3F));
    bytes_waiting.push_back(0x80 | (character & 0x3F));
    return (int)(0xF0 | (character >> 18));
}

static int next_key() {
    static unsigned long first_half = 0;            // the first of the two units a character beyond 0xFFFF comes as

    if(!bytes_waiting.empty()) {
        int byte = bytes_waiting.front();
        bytes_waiting.pop_front();
        return byte;
    }
    if(WaitForSingleObject(keyboard, 100) != WAIT_OBJECT_0) return KEY_NONE;

    INPUT_RECORD event;
    DWORD count = 0;
    if(!ReadConsoleInputW(keyboard, &event, 1, &count) || count == 0) return KEY_END_OF_INPUT;
    if(event.EventType == WINDOW_BUFFER_SIZE_EVENT) {
        resized = true;
        return KEY_NONE;
    }
    if(event.EventType != KEY_EVENT) return KEY_NONE;

    const KEY_EVENT_RECORD &key = event.Event.KeyEvent;
    unsigned long character = key.uChar.UnicodeChar;
    // (a character typed by its number - Alt and the digits - comes when Alt is let go)
    if(!key.bKeyDown && !(key.wVirtualKeyCode == VK_MENU && character != 0)) return KEY_NONE;

    bool ctrl = (key.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
    switch(key.wVirtualKeyCode) {
        case VK_UP:     return KEY_UP;
        case VK_DOWN:   return KEY_DOWN;
        case VK_LEFT:   return ctrl ? KEY_WORD_LEFT : KEY_LEFT;
        case VK_RIGHT:  return ctrl ? KEY_WORD_RIGHT : KEY_RIGHT;
        case VK_HOME:   return KEY_HOME;
        case VK_END:    return KEY_END;
        case VK_DELETE: return KEY_DELETE;
        case VK_PRIOR:  return KEY_PAGE_UP;
        case VK_NEXT:   return KEY_PAGE_DOWN;
    }
    if(character == 0) return KEY_NONE;             // (Shift, Ctrl, a function key: no character)

    if(character >= 0xD800 && character < 0xDC00) {
        first_half = character;
        return KEY_NONE;
    }
    if(character >= 0xDC00 && character < 0xE000) {
        if(first_half == 0) return KEY_NONE;
        character = 0x10000 + ((first_half - 0xD800) << 10) + (character - 0xDC00);
        first_half = 0;
    }
    return as_bytes(character);
}

#else

static int next_key() {
    pollfd waiting = { STDIN_FILENO, POLLIN, 0 };
    if(poll(&waiting, 1, 100) <= 0) return KEY_NONE;

    unsigned char c;
    if(read(STDIN_FILENO, &c, 1) != 1) return KEY_END_OF_INPUT;
    if(c != 0x1b) return c;

    // an escape sequence: the keys with arrows on them. What follows comes at once or not at all.
    string rest;
    while(rest.size() < 8) {
        pollfd more = { STDIN_FILENO, POLLIN, 0 };
        if(poll(&more, 1, 20) <= 0 || read(STDIN_FILENO, &c, 1) != 1) break;
        rest += (char)c;
        if(rest.size() > 1 && c >= '@' && c <= '~') break;
    }
    if(rest == "[A") return KEY_UP;
    if(rest == "[B") return KEY_DOWN;
    if(rest == "[D") return KEY_LEFT;
    if(rest == "[C") return KEY_RIGHT;
    if(rest == "[1;5D" || rest == "b") return KEY_WORD_LEFT;       // Ctrl+Left (Alt+B on a terminal that sends that)
    if(rest == "[1;5C" || rest == "f") return KEY_WORD_RIGHT;
    if(rest == "[H" || rest == "[1~" || rest == "OH") return KEY_HOME;
    if(rest == "[F" || rest == "[4~" || rest == "OF") return KEY_END;
    if(rest == "[3~") return KEY_DELETE;
    if(rest == "[5~") return KEY_PAGE_UP;
    if(rest == "[6~") return KEY_PAGE_DOWN;
    return KEY_NONE;
}

#endif

// ---- the line being typed (screen_mut held)

/** the start of the character before `at` */
static size_t character_before(size_t at) {
    if(at > 0) at--;
    while(at > 0 && ((unsigned char)typed[at] & 0xC0) == 0x80) at--;
    return at;
}

/** the start of the character after the one at `at` */
static size_t character_after(size_t at) {
    if(at < typed.size()) at++;
    while(at < typed.size() && ((unsigned char)typed[at] & 0xC0) == 0x80) at++;
    return at;
}

/** the line is `text` now, the cursor after it */
static void line_becomes(const string &text) {
    typed = text;
    cursor = typed.size();
}

/** Tab: finish the word before the cursor, as far as the words that fit agree; several: list them */
static void complete_the_word() {
    size_t from = 0;
    std::vector<string> fit = completions_of(typed.substr(0, cursor), from);
    if(fit.empty()) return;

    string common = fit[0];
    for(const string &one : fit) {
        size_t same = 0;
        while(same < common.size() && same < one.size() && common[same] == one[same]) same++;
        common.resize(same);
    }
    if(fit.size() == 1) common += " ";

    if(common.size() > cursor - from) {
        typed.replace(from, cursor - from, common);
        cursor = from + common.size();
    } else if(fit.size() > 1) {
        string listed;
        for(const string &one : fit) listed += (listed.empty() ? "" : "  ") + one;
        keep(talk_lines, listed);
    }
}

bool view_read_command(string &line) {
    {
        std::lock_guard<std::recursive_mutex> lock(screen_mut);
        line_becomes("");
        given_at = given.size();
    }
    draw();

    for(;;) {
        int key = next_key();
        if(resized.load()) draw();
        if(key == KEY_NONE) continue;

        std::lock_guard<std::recursive_mutex> lock(screen_mut);
        if(key == KEY_END_OF_INPUT || (key == 4 && typed.empty())) {
            return false;
        } else if(key == '\r' || key == '\n') {
            line = typed;
            keep(talk_lines, "(sdb) " + typed);
            if(!typed.empty() && (given.empty() || given.back() != typed)) given.push_back(typed);
            line_becomes("");
            scrolled_back = 0;
            draw();
            return true;
        } else if(key == 127 || key == 8) {
            size_t from = character_before(cursor);         // one character: all of its bytes
            typed.erase(from, cursor - from);
            cursor = from;
        } else if(key == KEY_DELETE || (key == 4 && cursor < typed.size())) {
            typed.erase(cursor, character_after(cursor) - cursor);
        } else if(key == KEY_LEFT) {
            cursor = character_before(cursor);
        } else if(key == KEY_RIGHT) {
            cursor = character_after(cursor);
        } else if(key == KEY_WORD_LEFT) {
            while(cursor > 0 && typed[cursor - 1] == ' ') cursor--;
            while(cursor > 0 && typed[cursor - 1] != ' ') cursor--;
        } else if(key == KEY_WORD_RIGHT) {
            while(cursor < typed.size() && typed[cursor] == ' ') cursor++;
            while(cursor < typed.size() && typed[cursor] != ' ') cursor++;
        } else if(key == KEY_HOME || key == 1) {
            cursor = 0;
        } else if(key == KEY_END || key == 5) {
            cursor = typed.size();
        } else if(key == 21) {
            typed.erase(0, cursor);                         // Ctrl+U: everything before the cursor
            cursor = 0;
        } else if(key == 11) {
            typed.erase(cursor);                            // Ctrl+K: everything after it
        } else if(key == '\t') {
            complete_the_word();
        } else if(key == KEY_UP) {
            if(given_at > 0) line_becomes(given[--given_at]);
        } else if(key == KEY_DOWN) {
            if(given_at + 1 < given.size()) line_becomes(given[++given_at]);
            else { given_at = given.size(); line_becomes(""); }
        } else if(key == KEY_PAGE_UP) {
            scrolled_back = std::min((int)talk_lines.size(), scrolled_back + 5);
        } else if(key == KEY_PAGE_DOWN) {
            scrolled_back = std::max(0, scrolled_back - 5);
        } else if(key == 12) {
            on_screen.clear();                      // Ctrl+L: everything again
        } else if(key >= 32 && key < 256) {
            typed.insert(cursor, 1, (char)key);
            cursor++;
        }
        draw();
    }
}

void view_end(const string &lastWords) {
    if(!full) return;

    if(!lastWords.empty()) {
        keys_to_sdb();
        {
            std::lock_guard<std::recursive_mutex> lock(screen_mut);
            running = false;
            over = true;
            last_line = lastWords;
            keep(talk_lines, lastWords);
            // (the program is gone: there is no line it is on, no variables, no calls)
            source_title = "the program has ended";
            source_rows.clear();
            source_current = -1;
            local_rows.clear();
            call_rows.clear();
        }
        draw();
        for(;;) {
            int key = next_key();
            if(resized.load()) draw();
            if(key == '\r' || key == '\n' || key == KEY_END_OF_INPUT || key == 4 || key == 'q') break;
        }
    }

    // the terminal as it was - and on it, what would otherwise be gone with the boxes: the last of
    // what the program printed, and the last words
    std::deque<string> printed;
    {
        std::lock_guard<std::recursive_mutex> lock(screen_mut);
        printed = output_lines;
        if(!output_unfinished.empty()) printed.push_back(output_unfinished);
    }
    give_the_terminal_back();
    size_t from = printed.size() > 30 ? printed.size() - 30 : 0;
    for(size_t i = from; i < printed.size(); i++) to_terminal(printed[i] + "\n");
    if(!lastWords.empty()) to_terminal(lastWords + "\n");
}
