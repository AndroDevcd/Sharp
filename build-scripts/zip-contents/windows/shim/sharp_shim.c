/*
 * The Windows starter of Sharp: bin\sharp.exe (and bin\sdb.exe: the same file under another name).
 *
 * It is on the PATH and is carried by each version (versions<v>starters; `hone sharp use` puts it in bin). All it does is find the version of Sharp in
 * use and start THAT version's program with the same command line, the same standard input, output
 * and error, and give back its exit code:
 *
 *     <root>\bin\sharp.exe           ->   <root>\versions\<version>\sharp-vm.exe          the VM
 *     <root>\bin\sharp.exe --debug   ->   <root>\versions\<version>\sharp-vm-debug.exe    the debug VM: the collector's log and
 *                                         stress (-gclog, -gcstress <n>), the VM's own counters, what its compiled code does.
 *                                         `--debug` is this starter's word and has to come first: the VM does not get it.
 *     <root>\bin\sdb.exe             ->   <root>\versions\<version>\sdb.exe               the debugger
 *
 *   <root>      the folder above the one this file is in (SHARP_INSTALL_ROOT names another, for tests)
 *   <version>   the text of <root>\current, or the environment variable SHARP_VERSION for one run
 *
 * A version from before the VM had two programs has one, sharp.exe: that one is started, and `--debug` says that such a
 * version has none.
 *
 * It runs for EVERY start of a Sharp program, so it is a small native program (a .cmd would add the
 * start of cmd.exe to every run): no C library, only kernel32. Build (build-scripts/steps/vm.py,
 * build_shim):  g++ -Os -s -nostdlib -ffreestanding -mconsole -e shim_start sharp_shim.c -lkernel32
 */
#include <windows.h>

#define BIG 32768

static wchar_t g_self[BIG], g_root[BIG], g_target[BIG], g_command[BIG], g_version[256], g_name[64];
static wchar_t g_line[BIG];
static char g_bytes[512];

static void say(const wchar_t *a, const wchar_t *b, const wchar_t *c, const wchar_t *d)
{
    /* the message goes to standard error as UTF-8 (everything said here is plain text or a path) */
    HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    const wchar_t *parts[4] = { a, b, c, d };
    static char out[BIG * 3];
    int used = 0;
    for (int p = 0; p < 4; p++) {
        if (!parts[p]) continue;
        int n = WideCharToMultiByte(CP_UTF8, 0, parts[p], -1, out + used, (int)sizeof(out) - used - 2, NULL, NULL);
        if (n > 0) used += n - 1;
    }
    out[used++] = '\r';
    out[used++] = '\n';
    DWORD written;
    WriteFile(err, out, used, &written, NULL);
}

static int length(const wchar_t *s) { int n = 0; while (s[n]) n++; return n; }

static void append(wchar_t *to, int room, const wchar_t *what)
{
    int n = length(to), i = 0;
    while (what[i] && n < room - 1) to[n++] = what[i++];
    to[n] = 0;
}

/* a version is text like 0.7.0, 0.7.1-dev: it names a folder, so nothing else may be in it */
static BOOL good_version(const wchar_t *v)
{
    if (!v[0]) return FALSE;
    for (int i = 0; v[i]; i++) {
        wchar_t c = v[i];
        BOOL ok = (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'.' || c == L'-' || c == L'_' || c == L'+';
        if (!ok) return FALSE;
    }
    return !(v[0] == L'.');
}

/* `sdb` gets a memory ceiling for the program it debugs: sdb.memory in <root>\options, else memory, else 1gb (hone config set sdb.memory 2gb) */
static char g_options[16384];

static BOOL same_name(const wchar_t *a, const wchar_t *b)
{
    int i = 0;
    while (a[i] && a[i] == b[i]) i++;
    return a[i] == 0 && b[i] == 0;
}

/* the last line `key = value` of the options text (blanks around the = are fine, a # ends the value); FALSE when no line has the key */
static BOOL option_value(const char *text, int size, const char *key, wchar_t *out, int room)
{
    BOOL found = FALSE;
    int at = 0;
    while (at < size) {
        int begin = at;
        while (at < size && text[at] != '\n') at++;
        int end = at;
        if (at < size) at++;
        int i = begin;
        while (i < end && (text[i] == ' ' || text[i] == '\t')) i++;
        int k = 0;
        while (key[k] && i < end && text[i] == key[k]) { i++; k++; }
        if (key[k]) continue;
        while (i < end && (text[i] == ' ' || text[i] == '\t')) i++;
        if (i >= end || text[i] != '=') continue;
        i++;
        while (i < end && (text[i] == ' ' || text[i] == '\t')) i++;
        int n = 0;
        while (i < end && n < room - 1 && text[i] != ' ' && text[i] != '\t' && text[i] != '\r' && text[i] != '#') out[n++] = (wchar_t)(unsigned char)text[i++];
        out[n] = 0;
        if (n > 0) found = TRUE;
    }
    return found;
}

/* the memory sdb is given: from <root>\options, else 1gb */
static void sdb_memory(wchar_t *out, int room)
{
    int size = 0;
    g_line[0] = 0;
    append(g_line, BIG, g_root);
    append(g_line, BIG, L"\\options");
    HANDLE f = CreateFileW(g_line, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD got = 0;
        if (ReadFile(f, g_options, sizeof(g_options) - 1, &got, NULL)) size = (int)got;
        CloseHandle(f);
    }
    out[0] = 0;
    if (size > 0 && (option_value(g_options, size, "sdb.memory", out, room) || option_value(g_options, size, "memory", out, room))) return;
    out[0] = L'1'; out[1] = L'g'; out[2] = L'b'; out[3] = 0;
}

/* the rest of the command line after the program's own name, as it was typed (quotes and all) */
static const wchar_t *after_program(const wchar_t *line)
{
    const wchar_t *p = line;
    while (*p == L' ' || *p == L'\t') p++;
    if (*p == L'"') {
        p++;
        while (*p && *p != L'"') p++;
        if (*p == L'"') p++;
    } else {
        while (*p && *p != L' ' && *p != L'\t') p++;
    }
    return p;     /* the blank (if any) after the name is kept */
}

/*
 * `rest` is what after_program gave. When its first word is --debug: what comes after that word (the blank after it is
 * kept, as after_program keeps the one after the name); else NULL.
 */
static const wchar_t *after_debug(const wchar_t *rest)
{
    static const wchar_t word[] = L"--debug";
    const wchar_t *p = rest;
    while (*p == L' ' || *p == L'\t') p++;
    int i = 0;
    while (word[i] && p[i] == word[i]) i++;
    if (word[i]) return NULL;
    if (p[i] && p[i] != L' ' && p[i] != L'\t') return NULL;      /* --debugger, --debug=x: another word, the VM's to refuse */
    return p + i;
}

/* is there a file <root>\versions\<version>\<program>.exe ? (g_target is left holding that path) */
static BOOL version_has(const wchar_t *program)
{
    g_target[0] = 0;
    append(g_target, BIG, g_root);
    append(g_target, BIG, L"\\versions\\");
    append(g_target, BIG, g_version);
    append(g_target, BIG, L"\\");
    append(g_target, BIG, program);
    append(g_target, BIG, L".exe");
    return GetFileAttributesW(g_target) != INVALID_FILE_ATTRIBUTES;
}

static int run(void)
{
    DWORD n = GetModuleFileNameW(NULL, g_self, BIG);
    if (n == 0 || n >= BIG) { say(L"sharp: cannot tell where it is installed", NULL, NULL, NULL); return 1; }

    /* g_self = <folder>\<name>.exe */
    int slash = n - 1;
    while (slash >= 0 && g_self[slash] != L'\\') slash--;
    {   /* the name without ".exe" */
        int k = 0, i = slash + 1;
        while (g_self[i] && k < 60) g_name[k++] = g_self[i++];
        g_name[k] = 0;
        if (k > 4 && g_name[k - 4] == L'.') g_name[k - 4] = 0;
    }

    DWORD r = GetEnvironmentVariableW(L"SHARP_INSTALL_ROOT", g_root, BIG);
    if (r > 0 && r < BIG) {
        while (length(g_root) > 3 && g_root[length(g_root) - 1] == L'\\') g_root[length(g_root) - 1] = 0;
    } else {
        int s2 = slash - 1;
        while (s2 >= 0 && g_self[s2] != L'\\') s2--;
        if (s2 < 1) { say(g_name, L": cannot tell where Sharp is installed", NULL, NULL); return 1; }
        for (int i = 0; i < s2; i++) g_root[i] = g_self[i];
        g_root[s2] = 0;
    }

    /* the version: SHARP_VERSION, else the text in <root>\current */
    r = GetEnvironmentVariableW(L"SHARP_VERSION", g_version, 256);
    if (!(r > 0 && r < 256)) {
        g_version[0] = 0;
        append(g_line, BIG, L"");
        g_line[0] = 0;
        append(g_line, BIG, g_root);
        append(g_line, BIG, L"\\current");
        HANDLE f = CreateFileW(g_line, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD got = 0;
        if (f != INVALID_HANDLE_VALUE) {
            if (!ReadFile(f, g_bytes, sizeof(g_bytes) - 1, &got, NULL)) got = 0;
            CloseHandle(f);
        }
        int k = 0, i = 0;
        if (got >= 3 && (unsigned char)g_bytes[0] == 0xEF && (unsigned char)g_bytes[1] == 0xBB && (unsigned char)g_bytes[2] == 0xBF) i = 3;
        while (i < (int)got && (g_bytes[i] == ' ' || g_bytes[i] == '\t')) i++;
        while (i < (int)got && g_bytes[i] != '\r' && g_bytes[i] != '\n' && k < 255) g_version[k++] = (wchar_t)(unsigned char)g_bytes[i++];
        while (k > 0 && (g_version[k - 1] == L' ' || g_version[k - 1] == L'\t')) k--;
        g_version[k] = 0;
        if (!g_version[0]) {
            say(g_name, L": no Sharp version is selected: run  hone sharp use <version>", NULL, NULL);
            return 1;
        }
    }
    if (!good_version(g_version)) {
        say(g_name, L": '", g_version, L"' is not a version of Sharp (SHARP_VERSION or the file 'current')");
        return 1;
    }

    g_target[0] = 0;
    append(g_target, BIG, g_root);
    append(g_target, BIG, L"\\versions\\");
    append(g_target, BIG, g_version);
    DWORD attributes = GetFileAttributesW(g_target);
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        say(g_name, L": version ", g_version, L" is not installed: run  hone sharp install <version>  or  hone sharp use <another version>");
        return 1;
    }
    /* which program of the version: sharp -> the VM, or the debug VM when the first word is --debug; any other name -> itself */
    const wchar_t *rest = after_program(GetCommandLineW());
    if (same_name(g_name, L"sharp")) {
        const wchar_t *debugged = after_debug(rest);
        if (debugged) {
            rest = debugged;
            if (!version_has(L"sharp-vm-debug")) {
                say(L"sharp: Sharp ", g_version, L" has no debug VM (sharp-vm-debug.exe): run the program without --debug", NULL);
                return 1;
            }
        } else if (!version_has(L"sharp-vm") && !version_has(L"sharp")) {
            say(g_name, L": Sharp ", g_version, L" has no program of that name");
            return 1;
        }
    } else if (!version_has(g_name)) {
        say(g_name, L": Sharp ", g_version, L" has no program of that name");
        return 1;
    }

    /* the program is told where Sharp is installed (what the other starters tell it too) */
    SetEnvironmentVariableW(L"SHARP_ROOT", g_root);

    /* the same command line, with the path of the real program in front */
    g_command[0] = 0;
    append(g_command, BIG, L"\"");
    append(g_command, BIG, g_target);
    append(g_command, BIG, L"\"");
    if (same_name(g_name, L"sdb")) {
        static wchar_t memory[64];
        sdb_memory(memory, 64);
        SetEnvironmentVariableW(L"SHARP_TOOL_MEMORY", memory);
        append(g_command, BIG, L" -mem ");
        append(g_command, BIG, memory);
    }
    append(g_command, BIG, rest);

    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    for (unsigned i = 0; i < sizeof(startup); i++) ((char *)&startup)[i] = 0;
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    HANDLE all[3] = { startup.hStdInput, startup.hStdOutput, startup.hStdError };
    for (int i = 0; i < 3; i++)
        if (all[i] && all[i] != INVALID_HANDLE_VALUE) SetHandleInformation(all[i], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);

    if (!CreateProcessW(g_target, g_command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &process)) {
        say(g_name, L": could not start ", g_target, NULL);
        return 1;
    }
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    return (int)code;
}

/* Ctrl+C and Ctrl+Break reach the program itself (it shares the console): this one only waits for it */
static BOOL WINAPI ignore(DWORD kind) { (void)kind; return TRUE; }

void shim_start(void)
{
    SetConsoleCtrlHandler(ignore, TRUE);
    ExitProcess((UINT)run());
}
