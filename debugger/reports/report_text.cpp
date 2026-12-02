//
// What every report sdb writes is made with (report_text.h).
//

#include "report_text.h"
#include "../../runtime/virtual_machine.h"
#include "../../runtime/util/File.h"
#include "../../runtime/interrupts/native/file_system.h"
#include <algorithm>
#include <cmath>
#ifdef _WIN32
#include <direct.h>
#define make_one_folder(path) _mkdir(path)
#else
#include <sys/stat.h>
#define make_one_folder(path) mkdir(path, 0755)
#endif

void make_folders(const string &folder) {
    for(size_t at = 1; at <= folder.size(); at++) {
        if(at == folder.size() || folder[at] == '/' || folder[at] == '\\') {
            string part = folder.substr(0, at);
            if(!part.empty() && part.back() != ':') make_one_folder(part.c_str());
        }
    }
}

bool write_file(const string &path, const string &text, string &problem) {
    if(File::write(path.c_str(), text) != 0) {
        problem = "`" + path + "` cannot be written";
        return false;
    }
    return true;
}

string escaped(const string &text) {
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

string plain_path(string path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    if(path.size() > 6 && path.compare(0, 5, "/mnt/") == 0 && path[6] == '/') {
        path = string(1, path[5]) + ":" + path.substr(6);
    }
    if(path.size() > 1 && path[1] == ':') path[0] = (char) tolower(path[0]);
    return path;
}

string report_root(const string &asked) {
    string here = asked;
    if(here.empty()) current_directory(here);
    string root = plain_path(here);
    while(root.size() > 1 && root.back() == '/') root.pop_back();
    return root;
}

string from_root(const string &path, const string &root) {
    string plain = plain_path(path);
    string folder = root, up;
    for(int level = 0; level <= 3 && !folder.empty(); level++) {
        if(plain.size() > folder.size() + 1 && plain.compare(0, folder.size(), folder) == 0 && plain[folder.size()] == '/') {
            return up + plain.substr(folder.size() + 1);
        }
        size_t slash = folder.find_last_of('/');
        if(slash == string::npos || slash == 0) break;
        folder = folder.substr(0, slash);
        up += "../";
    }
    return plain;
}

std::vector<string> source_lines(Int file, const string &path) {
    std::vector<string> lines;
    if(file >= 0 && file < (Int) vm.mdata.files.size) {
        file_data *carried = vm.mdata.files.node_at(file)->data;
        if(carried->lines.size > 1) {
            for(auto *line = carried->lines.node_at(0); line != nullptr; line = line->next) lines.push_back(line->data);
            return lines;
        }
    }
    if(!File::exists(path.c_str())) return lines;
    string text;
    File::read_alltext(path.c_str(), text);
    string line;
    for(char c : text) {
        if(c == '\n') { lines.push_back(line); line.clear(); }
        else if(c != '\r') line += c;
    }
    if(!line.empty()) lines.push_back(line);
    return lines;
}

string percent_text(double percent) {
    double cut = floor(percent * 10.0) / 10.0;
    char text[32];
    if(cut == floor(cut)) snprintf(text, sizeof(text), "%.0f%%", cut);
    else snprintf(text, sizeof(text), "%.1f%%", cut);
    return text;
}
