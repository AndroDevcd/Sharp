//
// The files of a coverage report (coverage.h says what a coverage run is):
//
//      lcov.info           an LCOV tracefile - per file: SF, the functions (FN, FNDA), a DA line
//                          for every line with code, the totals
//      cobertura.xml       Cobertura XML (coverage-04.dtd): a package per folder, a "class" per
//                          source file (what tools for languages without one class per file do),
//                          a <line> for every line with code
//      index.html          a table of the files, the least covered first where it matters
//      files/<n>.html      one source file: every line, green when it ran, red when it did not
//
// The two data files are the formats services and build servers read; nothing in
// them is Sharp's own. The paths in them start at the folder the run was started
// in (the project's folder), with `/` between folders.
//

#include "coverage.h"
#include "../../runtime/main.h"
#include "../../runtime/virtual_machine.h"
#include "../../runtime/util/File.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#ifdef _WIN32
#include <direct.h>
#define make_one_folder(path) _mkdir(path)
#else
#include <sys/stat.h>
#define make_one_folder(path) mkdir(path, 0755)
#endif

/** make `folder` and every folder above it that is not there yet */
static void make_folders(const string &folder) {
    for(size_t at = 1; at <= folder.size(); at++) {
        if(at == folder.size() || folder[at] == '/' || folder[at] == '\\') {
            string part = folder.substr(0, at);
            if(!part.empty() && part.back() != ':') make_one_folder(part.c_str());
        }
    }
}

static bool write_file(const string &path, const string &text, string &problem) {
    if(File::write(path.c_str(), text) != 0) {
        problem = "`" + path + "` cannot be written";
        return false;
    }
    return true;
}

/** a rate as the formats want it: 0.8125 */
static string rate(int ran, int lines) {
    char text[32];
    snprintf(text, sizeof(text), "%.4f", lines == 0 ? 1.0 : ran / (double) lines);
    return text;
}

/** "81.3%": cut, not rounded up (as on the console) */
static string percent_text(double percent) {
    double cut = floor(percent * 10.0) / 10.0;
    char text[32];
    if(cut == floor(cut)) snprintf(text, sizeof(text), "%.0f%%", cut);
    else snprintf(text, sizeof(text), "%.1f%%", cut);
    return text;
}

/** text as it may stand in XML and HTML */
static string escaped(const string &text) {
    string out;
    for(char c : text) {
        switch(c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default:  out += c;
        }
    }
    return out;
}

// ---------------------------------------------------------------------------------
// lcov.info
// ---------------------------------------------------------------------------------

static string lcov_text(const coverage_result &result) {
    stringstream out;
    for(const covered_file &file : result.files) {
        out << "TN:\n";
        out << "SF:" << file.shown << "\n";

        // a function's name stands once per file (the instances of a generic function share one)
        std::map<string, covered_function> functions;
        for(const covered_function &function : file.functions) {
            auto found = functions.find(function.name);
            if(found == functions.end()) functions[function.name] = function;
            else found->second.hits += function.hits;
        }
        int entered = 0;
        for(auto &function : functions) out << "FN:" << function.second.line << "," << function.first << "\n";
        for(auto &function : functions) {
            out << "FNDA:" << function.second.hits << "," << function.first << "\n";
            if(function.second.hits > 0) entered++;
        }
        out << "FNF:" << functions.size() << "\n";
        out << "FNH:" << entered << "\n";

        for(auto &line : file.lines) out << "DA:" << line.first << "," << line.second << "\n";
        out << "LF:" << file.lines.size() << "\n";
        out << "LH:" << file.ran << "\n";
        out << "end_of_record\n";
    }
    return out.str();
}

// ---------------------------------------------------------------------------------
// cobertura.xml
// ---------------------------------------------------------------------------------

/** the folder of a shown path, with dots: `src/util/logger.sharp` -> `src.util`; "" for a file in the root */
static string package_of(const string &shown) {
    size_t slash = shown.find_last_of('/');
    if(slash == string::npos) return "";
    string folder = shown.substr(0, slash);
    std::replace(folder.begin(), folder.end(), '/', '.');
    return folder;
}

static string cobertura_text(const coverage_result &result) {
    std::map<string, std::vector<const covered_file*>> packages;
    for(const covered_file &file : result.files) packages[package_of(file.shown)].push_back(&file);

    stringstream out;
    out << "<?xml version=\"1.0\" ?>\n";
    out << "<!DOCTYPE coverage SYSTEM \"http://cobertura.sourceforge.net/xml/coverage-04.dtd\">\n";
    out << "<coverage line-rate=\"" << rate(result.ran, result.lines) << "\" branch-rate=\"0\""
        << " lines-covered=\"" << result.ran << "\" lines-valid=\"" << result.lines << "\""
        << " branches-covered=\"0\" branches-valid=\"0\" complexity=\"0\""
        << " version=\"sdb (" << progname << " " << progvers << ")\" timestamp=\"" << (long long) time(nullptr) << "\">\n";
    out << "  <sources>\n    <source>" << escaped(result.root) << "</source>\n  </sources>\n";
    out << "  <packages>\n";
    for(auto &package : packages) {
        int lines = 0, ran = 0;
        for(const covered_file *file : package.second) { lines += (int) file->lines.size(); ran += file->ran; }
        out << "    <package name=\"" << escaped(package.first) << "\" line-rate=\"" << rate(ran, lines)
            << "\" branch-rate=\"0\" complexity=\"0\">\n      <classes>\n";
        for(const covered_file *file : package.second) {
            size_t slash = file->shown.find_last_of('/');
            string name = slash == string::npos ? file->shown : file->shown.substr(slash + 1);
            out << "        <class name=\"" << escaped(name) << "\" filename=\"" << escaped(file->shown) << "\" line-rate=\""
                << rate(file->ran, (int) file->lines.size()) << "\" branch-rate=\"0\" complexity=\"0\">\n";
            out << "          <methods/>\n          <lines>\n";
            for(auto &line : file->lines) {
                out << "            <line number=\"" << line.first << "\" hits=\"" << line.second << "\" branch=\"false\"/>\n";
            }
            out << "          </lines>\n        </class>\n";
        }
        out << "      </classes>\n    </package>\n";
    }
    out << "  </packages>\n</coverage>\n";
    return out.str();
}

// ---------------------------------------------------------------------------------
// The pages
// ---------------------------------------------------------------------------------

static const char *page_style =
    ":root{--bg:#fff;--fg:#1c1f23;--dim:#6b7280;--line:#e2e5e9;--head:#f4f5f7;--ran:#d8f5d8;--missed:#ffd6d6;"
    "--bar-ran:#2e9e47;--bar-missed:#d64545;--link:#1a56b0}"
    "@media(prefers-color-scheme:dark){:root{--bg:#16181b;--fg:#e4e6ea;--dim:#9aa2ad;--line:#2d3138;--head:#1f2226;"
    "--ran:#163a1f;--missed:#4a1d1d;--bar-ran:#3fb85a;--bar-missed:#e06060;--link:#7fb0ff}}"
    "body{margin:0;padding:24px max(16px,env(safe-area-inset-right,0px)) 40px max(16px,env(safe-area-inset-left,0px));"
    "background:var(--bg);color:var(--fg);font:14px/1.45 system-ui,-apple-system,'Segoe UI',sans-serif}"
    "h1{font-size:20px;margin:0 0 4px}p.sub{color:var(--dim);margin:0 0 20px}a{color:var(--link);text-decoration:none}"
    "a:hover{text-decoration:underline}.scroll{overflow-x:auto}"
    "table{border-collapse:collapse;width:100%}th,td{padding:6px 10px;border-bottom:1px solid var(--line);text-align:right;"
    "white-space:nowrap}th{background:var(--head);font-weight:600}th:first-child,td:first-child{text-align:left}"
    "tfoot td{font-weight:600;border-top:2px solid var(--line)}"
    ".bar{display:inline-block;width:140px;height:10px;background:var(--bar-missed);border-radius:2px;overflow:hidden;"
    "vertical-align:middle}.bar i{display:block;height:100%;background:var(--bar-ran)}"
    "pre{margin:0;font:13px/1.5 ui-monospace,Consolas,'Cascadia Mono',monospace}"
    ".src{border:1px solid var(--line);border-radius:4px;overflow-x:auto}"
    ".src div{display:flex;min-width:max-content}.src span{padding:0 8px;white-space:pre}"
    ".src .n,.src .h{color:var(--dim);text-align:right;user-select:none;flex:none}.src .n{width:5ch}.src .h{width:7ch;"
    "border-right:1px solid var(--line)}.src .ran{background:var(--ran)}.src .missed{background:var(--missed)}"
    ".src .t{flex:1}";

static string page_head(const string &title) {
    return "<!doctype html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
           "<title>" + escaped(title) + "</title><style>" + page_style + "</style></head><body>\n";
}

static string bar(double percent) {
    char text[96];
    snprintf(text, sizeof(text), "<span class=\"bar\"><i style=\"width:%.1f%%\"></i></span>", percent);
    return text;
}

static string index_page(const coverage_result &result) {
    stringstream out;
    out << page_head("Coverage");
    out << "<h1>Coverage: " << percent_text(result.percent()) << " of lines</h1>\n";
    out << "<p class=\"sub\">" << result.ran << " of " << result.lines << " lines with code ran, in " << result.files.size()
        << (result.files.size() == 1 ? " file" : " files") << " of the program. Libraries and tests are not counted.</p>\n";
    out << "<div class=\"scroll\"><table><thead><tr><th>File</th><th>Lines run</th><th>Cov.</th><th>Missed</th><th>Lines</th></tr></thead><tbody>\n";
    for(size_t i = 0; i < result.files.size(); i++) {
        const covered_file &file = result.files[i];
        out << "<tr><td><a href=\"files/" << i << ".html\">" << escaped(file.shown) << "</a></td><td>" << bar(file.percent())
            << "</td><td>" << percent_text(file.percent()) << "</td><td>" << (file.lines.size() - file.ran) << "</td><td>"
            << file.lines.size() << "</td></tr>\n";
    }
    out << "</tbody><tfoot><tr><td>Total</td><td>" << bar(result.percent()) << "</td><td>" << percent_text(result.percent())
        << "</td><td>" << (result.lines - result.ran) << "</td><td>" << result.lines << "</td></tr></tfoot></table></div>\n";
    out << "</body></html>\n";
    return out.str();
}

/** the lines of a source file: from the executable when it carries them (-dbg), else from the disk; empty when neither */
static std::vector<string> source_lines(const covered_file &file) {
    std::vector<string> lines;
    file_data *carried = vm.mdata.files.node_at(file.number)->data;
    if(carried->lines.size > 1) {
        for(auto *line = carried->lines.node_at(0); line != nullptr; line = line->next) lines.push_back(line->data);
        return lines;
    }
    if(!File::exists(file.path.c_str())) return lines;
    string text;
    File::read_alltext(file.path.c_str(), text);
    string line;
    for(char c : text) {
        if(c == '\n') { lines.push_back(line); line.clear(); }
        else if(c != '\r') line += c;
    }
    if(!line.empty()) lines.push_back(line);
    return lines;
}

static string file_page(const covered_file &file) {
    stringstream out;
    out << page_head(file.shown);
    out << "<p class=\"sub\"><a href=\"../index.html\">Coverage</a></p>\n";
    out << "<h1>" << escaped(file.shown) << "</h1>\n";
    out << "<p class=\"sub\">" << percent_text(file.percent()) << " of lines: " << file.ran << " of " << file.lines.size()
        << " ran.";
    string missed = lines_not_run(file, 40);
    if(!missed.empty()) out << " Not run: " << missed << ".";
    out << "</p>\n";

    std::vector<string> lines = source_lines(file);
    if(lines.empty()) {
        out << "<p>The source text is not at <code>" << escaped(file.path) << "</code> on this computer, and the program was built "
               "without -dbg, so it is not shown.</p>\n";
    } else {
        out << "<div class=\"src\"><pre>";
        for(size_t i = 0; i < lines.size(); i++) {
            auto counted = file.lines.find((int) i + 1);
            const char *kind = counted == file.lines.end() ? "" : counted->second > 0 ? " class=\"ran\"" : " class=\"missed\"";
            out << "<div" << kind << "><span class=\"n\">" << (i + 1) << "</span><span class=\"h\">";
            if(counted != file.lines.end()) out << counted->second;
            out << "</span><span class=\"t\">" << escaped(lines[i]) << "</span></div>";
        }
        out << "</pre></div>\n";
    }
    out << "</body></html>\n";
    return out.str();
}

bool write_coverage_files(const coverage_result &result, const string &folder, string &problem) {
    make_folders(folder + "/files");
    if(!write_file(folder + "/lcov.info", lcov_text(result), problem)) return false;
    if(!write_file(folder + "/cobertura.xml", cobertura_text(result), problem)) return false;
    if(!write_file(folder + "/index.html", index_page(result), problem)) return false;
    for(size_t i = 0; i < result.files.size(); i++) {
        if(!write_file(folder + "/files/" + std::to_string(i) + ".html", file_page(result.files[i]), problem)) return false;
    }
    return true;
}
