//
// WHAT EVERY REPORT sdb WRITES IS MADE WITH: folders, files, paths as a report
// names them, text as it may stand in a page, a source file's lines.
//
// The reports are coverage (coverage/) and where the time goes (profile/);
// each says in its own header what it writes.
//

#ifndef SHARP_DEBUGGER_REPORT_TEXT_H
#define SHARP_DEBUGGER_REPORT_TEXT_H

#include "../../runtime/stdimports.h"
#include <vector>

/** make `folder` and every folder above it that is not there yet */
void make_folders(const string &folder);

/** write `text` to `path`; false with `problem` when it cannot be written */
bool write_file(const string &path, const string &text, string &problem);

/** text as it may stand in XML and HTML */
string escaped(const string &text);

/** `path` with `/` between folders, and a WSL path of a Windows drive (`/mnt/c/x`) written as that drive (`c:/x`) */
string plain_path(string path);

/**
 * The folder a report's file names start from: `asked` when one was asked for,
 * else the folder the run was started in. Plain, without a `/` at its end.
 */
string report_root(const string &asked);

/**
 * `path` from `root` on when it lies in it. A file beside the project - a
 * `common` folder it adds with "extern_lib" - is named from the root too,
 * with `../` for each folder up (at most three); else the path as it is.
 */
string from_root(const string &path, const string &root);

/**
 * The lines of source file `file` (its place in vm.mdata.files, `path` as the
 * executable names it): from the executable when it carries them (-dbg), else
 * from the disk; empty when neither.
 */
std::vector<string> source_lines(Int file, const string &path);

/** 81.3 -> "81.3%"; 100 -> "100%" (a percentage is cut, not rounded up: 99.96% is not "100%") */
string percent_text(double percent);

#endif //SHARP_DEBUGGER_REPORT_TEXT_H
