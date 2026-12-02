//
// The files of a profile report (profile.h says what a profile run is):
//
//      index.html          one page to read, with everything in it: the functions (sortable,
//                          each with who calls it, what it calls and its source lines), the
//                          call tree, a flame graph, the lines that ran the most instructions.
//                          The numbers are in the page as data; the page's script draws them.
//      callgrind.out       the Callgrind format (valgrind.org/docs/manual/cl-format.html): per
//                          function its lines' costs and its calls with their whole cost.
//                          Three costs: Instructions, Nanoseconds (running), Waiting (ns).
//                          Read by KCachegrind / QCachegrind and callgrind_annotate.
//      stacks.folded       collapsed stacks: one line per place in the call tree,
//                          `main;load;parse 81234` - the functions from the outermost in,
//                          then the place's own time on a thread in nanoseconds. A function
//                          that calls itself is one frame; a stack ends at 500 frames.
//                          Read by speedscope.app, flamegraph.pl, inferno.
//
// Nothing in the two data files is Sharp's own. The paths in them start at the
// folder the run was started in (the project's folder), with `/` between folders.
//

#include "profile.h"
#include "../reports/report_text.h"
#include "../../runtime/main.h"
#include <algorithm>
#include <cmath>

// ---------------------------------------------------------------------------------
// What both data files need of the tree
// ---------------------------------------------------------------------------------

/** each place's amounts with everything below it (a place stands after its parent) */
static std::vector<profile_amount> with_below(const profile_result &result) {
    std::vector<profile_amount> below(result.tree.size());
    for(size_t i = result.tree.size(); i-- > 0;) {
        below[i].add(result.tree[i].own);
        if(i > 0) below[result.tree[i].parent].add(below[i]);
    }
    return below;
}

static string whole_number(double value) {
    char text[32];
    snprintf(text, sizeof(text), "%.0f", value < 0 ? 0.0 : value);
    return text;
}

// ---------------------------------------------------------------------------------
// callgrind.out
// ---------------------------------------------------------------------------------

static string callgrind_text(const profile_result &result) {
    std::vector<profile_amount> below = with_below(result);

    // a call as the format has it: from one function's line to another function - how often, and what it cost with everything below
    struct call { unsigned long long calls = 0; profile_amount whole; };
    std::vector<std::map<std::pair<int, int>, call>> calls(result.functions.size());     // [caller][callee, line]
    for(size_t i = 1; i < result.tree.size(); i++) {
        const profile_place &place = result.tree[i];
        if(place.function < 0 || place.parent <= 0 || result.tree[place.parent].function < 0) continue;
        call &made = calls[result.tree[place.parent].function][{ place.function, place.line }];
        made.calls += place.own.calls;
        made.whole.add(below[i]);
    }

    auto file_of = [&](const profile_function &function) {
        return function.file >= 0 ? result.files[function.file].shown : string("(no file)");
    };

    stringstream out;
    out << "# callgrind format\n";
    out << "version: 1\n";
    out << "creator: sdb (" << progname << " " << progvers << ")\n";
    out << "cmd: " << result.program << "\n";
    out << "positions: line\n";
    out << "event: Instructions : Instructions run\n";
    out << "event: Nanoseconds : Time running (ns)\n";
    out << "event: Waiting : Time waiting (ns)\n";
    out << "events: Instructions Nanoseconds Waiting\n";
    out << "summary: " << result.total.instructions << " " << whole_number(result.total.ran) << " " << whole_number(result.total.waited) << "\n";

    for(size_t f = 0; f < result.functions.size(); f++) {
        const profile_function &function = result.functions[f];
        out << "\nfl=" << file_of(function) << "\n";
        out << "fn=" << function.name << "\n";
        // the instructions line by line; the time is known for the function as a whole and stands on its first line
        out << function.line << " 0 " << whole_number(function.own.ran) << " " << whole_number(function.own.waited) << "\n";
        unsigned long long onLines = 0;
        for(auto &line : function.lines) {
            out << line.first << " " << line.second << " 0 0\n";
            onLines += line.second;
        }
        if(function.own.instructions > onLines) out << function.line << " " << (function.own.instructions - onLines) << " 0 0\n";

        for(auto &made : calls[f]) {
            const profile_function &callee = result.functions[made.first.first];
            out << "cfl=" << file_of(callee) << "\n";
            out << "cfn=" << callee.name << "\n";
            out << "calls=" << made.second.calls << " " << callee.line << "\n";
            out << (made.first.second > 0 ? made.first.second : function.line) << " " << made.second.whole.instructions << " "
                << whole_number(made.second.whole.ran) << " " << whole_number(made.second.whole.waited) << "\n";
        }
    }
    return out.str();
}

// ---------------------------------------------------------------------------------
// stacks.folded
// ---------------------------------------------------------------------------------

static string folded_text(const profile_result &result) {
    // a frame's name may hold neither the `;` between frames nor end in something read as the number
    auto frame_name = [&](int function) {
        string name = function >= 0 ? result.functions[function].name : string("(no function)");
        std::replace(name.begin(), name.end(), ';', ':');
        std::replace(name.begin(), name.end(), ' ', '_');
        return name;
    };

    // A line names every frame above its place, so a chain of calls N deep costs N * N / 2 names:
    // a recursion 20,000 deep was gigabytes. Two things keep a stack short:
    //   - a function that calls itself is ONE frame, however deep it goes (`walk;walk;walk` is `walk`)
    //   - a stack ends at FOLDED_DEPTH frames; what runs deeper is counted into the frame it ends at
    // `written[i]` is the place whose line place i is counted into (itself, unless one of the two applies).
    const int FOLDED_DEPTH = 500;
    size_t places = result.tree.size();
    std::vector<size_t> written(places, 0);
    std::vector<int> depth(places, 0);
    std::vector<string> stacks(places);
    std::vector<double> ran(places, 0);
    for(size_t i = 1; i < places; i++) {
        const profile_place &place = result.tree[i];
        size_t above = place.parent > 0 ? written[place.parent] : 0;
        if(above > 0 && (result.tree[above].function == place.function || depth[above] >= FOLDED_DEPTH)) {
            written[i] = above;
        } else {
            written[i] = i;
            depth[i] = above > 0 ? depth[above] + 1 : 1;
            stacks[i] = above > 0 ? stacks[above] + ";" + frame_name(place.function) : frame_name(place.function);
        }
        ran[written[i]] += place.own.ran;
    }

    stringstream out;
    for(size_t i = 1; i < places; i++) {
        if(written[i] == i && ran[i] >= 1) out << stacks[i] << " " << whole_number(ran[i]) << "\n";
    }
    return out.str();
}

// ---------------------------------------------------------------------------------
// index.html
// ---------------------------------------------------------------------------------

/** text as a JSON string (also safe inside a <script>: no `</` stands in it) */
static string json_text(const string &text) {
    string out = "\"";
    for(size_t i = 0; i < text.size(); i++) {
        unsigned char c = (unsigned char) text[i];
        switch(c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '/':  out += (i > 0 && text[i - 1] == '<') ? "\\/" : "/"; break;
            default:
                if(c < 0x20) { char code[8]; snprintf(code, sizeof(code), "\\u%04x", c); out += code; }
                else out += (char) c;
        }
    }
    return out + "\"";
}

/** the page's data: the program, the totals, the files (the program's own with their lines), the functions, the tree */
static string page_data(const profile_result &result) {
    stringstream out;
    out << "{\"program\":" << json_text(result.program) << ",\"lasted\":" << whole_number(result.lasted)
        << ",\"version\":" << json_text(string(progname) + " " + progvers);

    out << ",\n\"files\":[";
    for(size_t i = 0; i < result.files.size(); i++) {
        const profile_file &file = result.files[i];
        out << (i > 0 ? ",\n" : "") << "{\"name\":" << json_text(file.shown) << ",\"lib\":" << (file.library ? 1 : 0) << ",\"lines\":";
        std::vector<string> lines;
        if(!file.library) lines = source_lines(file.number, file.path);
        if(lines.empty()) out << "null";
        else {
            out << "[";
            for(size_t k = 0; k < lines.size(); k++) out << (k > 0 ? "," : "") << json_text(lines[k]);
            out << "]";
        }
        out << "}";
    }

    out << "],\n\"fns\":[";
    for(size_t i = 0; i < result.functions.size(); i++) {
        const profile_function &function = result.functions[i];
        out << (i > 0 ? ",\n" : "") << "{\"n\":" << json_text(function.name) << ",\"f\":" << function.file << ",\"l\":" << function.line
            << ",\"lib\":" << (function.library ? 1 : 0) << ",\"lines\":[";
        bool first = true;
        for(auto &line : function.lines) {
            out << (first ? "" : ",") << "[" << line.first << "," << line.second << "]";
            first = false;
        }
        out << "]}";
    }

    // a place: [function, parent, line of the call, calls, instructions, ns on a thread, ns waiting]
    out << "],\n\"tree\":[";
    for(size_t i = 0; i < result.tree.size(); i++) {
        const profile_place &place = result.tree[i];
        out << (i > 0 ? "," : "") << "[" << place.function << "," << place.parent << "," << place.line << "," << place.own.calls << ","
            << place.own.instructions << "," << whole_number(place.own.ran) << "," << whole_number(place.own.waited) << "]";
        if(i % 8 == 7) out << "\n";
    }
    out << "]}";
    return out.str();
}

static const char *page_style = R"STYLE(
:root{--bg:#fff;--fg:#1c1f23;--dim:#6b7280;--line:#e2e5e9;--head:#f4f5f7;--card:#f8f9fa;--link:#1a56b0;--bar:#3b7ddd;
--wait:#c98a1b;--pick:#e8f0fe;--hot:255,120,60;--lib:#d5d8dd}
@media(prefers-color-scheme:dark){:root{--bg:#16181b;--fg:#e4e6ea;--dim:#9aa2ad;--line:#2d3138;--head:#1f2226;--card:#1c1f23;
--link:#7fb0ff;--bar:#5b95ea;--wait:#d9a441;--pick:#22304a;--hot:255,130,70;--lib:#4a4f57;color-scheme:dark}}
*{box-sizing:border-box}[hidden]{display:none!important}
body{margin:0;padding:24px max(16px,env(safe-area-inset-right,0px)) 48px max(16px,env(safe-area-inset-left,0px));
background:var(--bg);color:var(--fg);font:14px/1.45 system-ui,-apple-system,'Segoe UI',sans-serif}
h1{font-size:20px;margin:0 0 4px;overflow-wrap:anywhere}h2{font-size:15px;margin:20px 0 8px}
p.sub{color:var(--dim);margin:0 0 16px}
.tiles{display:flex;flex-wrap:wrap;gap:10px;margin:0 0 18px}
.tile{background:var(--card);border:1px solid var(--line);border-radius:6px;padding:8px 14px;min-width:120px}
.tile b{display:block;font-size:18px;font-variant-numeric:tabular-nums}.tile span{color:var(--dim);font-size:12px}
.bar-row{display:flex;flex-wrap:wrap;gap:10px 16px;align-items:center;margin:0 0 12px}
.tabs{display:flex;flex-wrap:wrap;gap:4px}
.tabs button{font:inherit;color:var(--fg);background:none;border:1px solid var(--line);border-radius:6px;padding:5px 12px;cursor:pointer}
.tabs button.on{background:var(--pick);border-color:var(--bar);font-weight:600}
select,input[type=search]{font:inherit;color:var(--fg);background:var(--bg);border:1px solid var(--line);border-radius:6px;padding:5px 8px}
input[type=search]{min-width:0;width:220px;max-width:100%}
label{color:var(--dim);display:inline-flex;gap:6px;align-items:center}
.scroll{overflow-x:auto}
table{border-collapse:collapse;width:100%}
th,td{padding:5px 10px;border-bottom:1px solid var(--line);text-align:right;white-space:nowrap;font-variant-numeric:tabular-nums}
th{background:var(--head);font-weight:600;cursor:pointer;user-select:none}th.on::after{content:' \25BE'}
th:first-child,td:first-child{text-align:left}
td.name{max-width:520px;overflow:hidden;text-overflow:ellipsis}
tr.row{cursor:pointer}tr.row:hover td{background:var(--head)}tr.picked td{background:var(--pick)}
.lib{color:var(--dim)}.at{font-size:12px;margin-left:6px}
.pct{display:inline-block;width:70px;height:8px;background:var(--line);border-radius:2px;overflow:hidden;vertical-align:middle;margin-left:8px}
.pct i{display:block;height:100%;background:var(--bar)}
.detail{border:1px solid var(--line);border-radius:6px;padding:12px 14px;margin:14px 0;background:var(--card)}
.detail h2{margin-top:0;overflow-wrap:anywhere}.two{display:grid;grid-template-columns:repeat(auto-fit,minmax(280px,1fr));gap:14px}
.two>div{min-width:0}
pre{margin:0;font:13px/1.5 ui-monospace,Consolas,'Cascadia Mono',monospace}
.src{border:1px solid var(--line);border-radius:4px;overflow-x:auto;background:var(--bg)}
.src div{display:flex;min-width:max-content}.src span{padding:0 8px;white-space:pre}
.src .n,.src .h{color:var(--dim);text-align:right;user-select:none;flex:none}.src .n{width:6ch}
.src .h{width:14ch;border-right:1px solid var(--line)}.src .t{flex:1}
.tree div.node{display:flex;gap:10px;align-items:baseline;padding:2px 0;border-bottom:1px solid var(--line);white-space:nowrap}
.tree .amount{flex:none;width:84px;text-align:right;font-variant-numeric:tabular-nums}
.tree .share{flex:none;width:52px;text-align:right;color:var(--dim);font-variant-numeric:tabular-nums}
.tree .who{cursor:pointer}.tree .who:hover{color:var(--link)}
.tree .tw{display:inline-block;width:14px;color:var(--dim);cursor:pointer}
.flame{position:relative;border:1px solid var(--line);border-radius:4px;overflow:hidden;background:var(--bg)}
.flame div{position:absolute;height:20px;line-height:20px;font-size:12px;padding:0 4px;overflow:hidden;white-space:nowrap;
color:#1c1f23;border:1px solid var(--bg);border-radius:2px;cursor:pointer}
.flame div:hover{filter:brightness(.92)}
.note{color:var(--dim);font-size:13px;margin:8px 0}
a{color:var(--link);text-decoration:none}a:hover{text-decoration:underline}
)STYLE";

static const char *page_script = R"SCRIPT(
const $ = (id) => document.getElementById(id);
const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
const time = (ns) => ns >= 1e9 ? (ns / 1e9).toFixed(2) + ' s' : ns >= 1e6 ? (ns / 1e6).toFixed(2) + ' ms'
    : ns >= 1e3 ? (ns / 1e3).toFixed(2) + ' µs' : Math.round(ns) + ' ns';
const count = (n) => Math.round(n).toLocaleString('en-US');
const METRICS = {
    ran:    { name: 'Time running', text: time },
    waited: { name: 'Time waiting', text: time },
    instr:  { name: 'Instructions', text: count }
};
const state = { tab: 'functions', metric: 'ran', library: true, find: '', sort: 'ownRan', picked: -1, zoom: 0, open: new Set() };
let fns, nodes, total;      // what is shown: rebuilt when "library functions" changes

// The tree as it is shown: every function that ran. Only when the reader asks for
// library functions to be folded away do a library function's own amounts go to
// the nearest function of the program that called it, with what it called
// hanging under that function.
function build() {
    fns = D.fns.map((f) => ({ name: f.n, file: f.f, line: f.l, lib: !!f.lib, lines: f.lines }));
    const from = D.tree;
    const empty = (fn, parent, line) => ({ fn, parent, line, calls: 0, instr: 0, ran: 0, waited: 0, kids: [] });
    const add = (to, t, calls) => { if (calls) to.calls += t[3]; to.instr += t[4]; to.ran += t[5]; to.waited += t[6]; };
    nodes = [empty(-1, -1, 0)];
    add(nodes[0], from[0], true);
    const into = [0], found = new Map();
    const place = (parent, fn, line) => {
        const key = parent + ':' + fn;
        let at = found.get(key);
        if (at === undefined) { at = nodes.length; nodes.push(empty(fn, parent, line)); found.set(key, at); }
        return at;
    };
    let outside = -1;
    for (let i = 1; i < from.length; i++) {
        const t = from[i], parent = into[t[1]];
        if (t[0] < 0) { into[i] = parent; continue; }
        if (!state.library && fns[t[0]].lib) {
            if (parent === 0) {
                // library code with nothing of the program above it (what starts a coroutine, a thread)
                if (outside < 0) { outside = fns.length; fns.push({ name: '(library, outside the program\'s functions)', file: -1, line: 0, lib: true, lines: [] }); }
                add(nodes[place(0, outside, 0)], t, false);
            } else add(nodes[parent], t, false);
            into[i] = parent;
        } else {
            into[i] = place(parent, t[0], t[2]);
            add(nodes[into[i]], t, true);
        }
    }
    // a place's amounts with everything below it (a place stands after its parent)
    for (const n of nodes) { n.allRan = n.ran; n.allWaited = n.waited; n.allInstr = n.instr; }
    for (let i = nodes.length - 1; i > 0; i--) {
        const n = nodes[i], p = nodes[n.parent];
        p.allRan += n.allRan; p.allWaited += n.allWaited; p.allInstr += n.allInstr;
        p.kids.push(i);
    }
    total = { ran: nodes[0].allRan, waited: nodes[0].allWaited, instr: nodes[0].allInstr, calls: 0 };
    // per function: its own amounts, and with what it calls (not once per level when it calls itself)
    for (const f of fns) Object.assign(f, { calls: 0, ownRan: 0, ownWaited: 0, ownInstr: 0, allRan: 0, allWaited: 0, allInstr: 0, callers: new Map(), callees: new Map(), used: false });
    // is a place's function already running above it? One walk down the tree with a count per
    // function (asking every place by going up its callers took for ever on a deep recursion)
    const above = new Uint8Array(nodes.length), running = new Int32Array(fns.length), walk = [[0, 0]];
    while (walk.length) {
        const top = walk[walk.length - 1], n = nodes[top[0]];
        if (top[1] < n.kids.length) {
            const kid = n.kids[top[1]++], fn = nodes[kid].fn;
            if (running[fn] > 0) above[kid] = 1;
            running[fn]++;
            walk.push([kid, 0]);
        } else {
            if (top[0] !== 0) running[n.fn]--;
            walk.pop();
        }
    }
    for (let i = 1; i < nodes.length; i++) {
        const n = nodes[i], f = fns[n.fn];
        f.used = true; f.calls += n.calls; total.calls += n.calls;
        f.ownRan += n.ran; f.ownWaited += n.waited; f.ownInstr += n.instr;
        if (!above[i]) { f.allRan += n.allRan; f.allWaited += n.allWaited; f.allInstr += n.allInstr; }
        if (n.parent > 0) {
            const caller = nodes[n.parent].fn;
            const edge = (map, key) => { let e = map.get(key); if (!e) { e = { calls: 0, ran: 0, waited: 0, instr: 0 }; map.set(key, e); } return e; };
            for (const e of [edge(f.callers, caller), edge(fns[caller].callees, n.fn)]) { e.calls += n.calls; e.ran += n.allRan; e.waited += n.allWaited; e.instr += n.allInstr; }
        }
    }
}

const all = (n, metric) => metric === 'ran' ? n.allRan : metric === 'waited' ? n.allWaited : n.allInstr;
const own = (n, metric) => metric === 'ran' ? n.ran : metric === 'waited' ? n.waited : n.instr;
const share = (part, whole) => whole > 0 ? (100 * part / whole).toFixed(1) + '%' : '';
const where = (f) => f.file >= 0 ? D.files[f.file].name + (f.line ? ':' + f.line : '') : '';
const named = (f) => '<span class="' + (f.lib ? 'lib' : '') + '" title="' + esc(f.name + (where(f) ? '  -  ' + where(f) : '')) + '">' + esc(f.name) + '</span>' + (!f.lib && where(f) ? ' <span class="lib at">' + esc(where(f)) + '</span>' : '');

// ---- the functions
const COLUMNS = [
    ['ownRan', 'Own time', (f) => time(f.ownRan) + '<span class="pct"><i style="width:' + (total.ran > 0 ? 100 * f.ownRan / total.ran : 0).toFixed(1) + '%"></i></span>'],
    ['allRan', 'With calls', (f) => time(f.allRan)],
    ['allWaited', 'Waiting', (f) => time(f.allWaited)],
    ['calls', 'Calls', (f) => count(f.calls)],
    ['ownInstr', 'Instructions', (f) => count(f.ownInstr)],
    ['allInstr', 'With calls', (f) => count(f.allInstr)]
];
function functions_view() {
    const find = state.find.toLowerCase();
    const rows = fns.map((f, i) => [f, i]).filter(([f]) => f.used && (!find || f.name.toLowerCase().includes(find)));
    rows.sort((a, b) => b[0][state.sort] - a[0][state.sort]);
    let html = '<div class="scroll"><table><thead><tr><th data-sort="">Function</th>';
    for (const [key, title] of COLUMNS) html += '<th data-sort="' + key + '"' + (state.sort === key ? ' class="on"' : '') + '>' + title + '</th>';
    html += '</tr></thead><tbody>';
    for (const [f, i] of rows) {
        html += '<tr class="row' + (i === state.picked ? ' picked' : '') + '" data-fn="' + i + '"><td class="name">' + named(f) + '</td>';
        for (const column of COLUMNS) html += '<td>' + column[2](f) + '</td>';
        html += '</tr>';
    }
    html += '</tbody></table></div>';
    if (rows.length) html += '<p class="note">' + rows.length + (rows.length === 1 ? ' function' : ' functions') + (find ? ' with that in the name.' : ' ran: every one is listed.') + '</p>';
    if (!rows.length) html += '<p class="note">No function has that in its name.</p>';
    return html + detail_view();
}

function edges_table(title, map, whole) {
    const rows = [...map.entries()].sort((a, b) => b[1].ran - a[1].ran);
    if (!rows.length) return '<div><h2>' + title + '</h2><p class="note">Nothing.</p></div>';
    let html = '<div><h2>' + title + '</h2><div class="scroll"><table><thead><tr><th>Function</th><th>Calls</th><th>Time</th><th>Waiting</th><th>Instructions</th></tr></thead><tbody>';
    for (const [fn, e] of rows.slice(0, 30)) {
        html += '<tr class="row" data-fn="' + fn + '"><td class="name">' + named(fns[fn]) + '</td><td>' + count(e.calls) + '</td><td>' + time(e.ran)
            + '</td><td>' + time(e.waited) + '</td><td>' + count(e.instr) + '</td></tr>';
    }
    return html + '</tbody></table></div></div>';
}

function source_view(f) {
    const file = f.file >= 0 ? D.files[f.file] : null;
    if (!f.lines.length) return '<p class="note">No instructions of its own were counted on a line.</p>';
    const counted = new Map(f.lines), most = Math.max(...f.lines.map((l) => l[1]));
    if (!file || !file.lines) {
        let html = '<div class="scroll"><table><thead><tr><th>Line</th><th>Instructions</th></tr></thead><tbody>';
        for (const [line, n] of f.lines) html += '<tr><td>' + (file ? esc(file.name) + ':' : '') + line + '</td><td>' + count(n) + '</td></tr>';
        return html + '</tbody></table></div><p class="note">The source text is not shown: '
            + (file && file.lib ? 'a library file.' : 'it is not on this computer, and the program was built without -dbg.') + '</p>';
    }
    const first = Math.max(1, Math.min(f.line || f.lines[0][0], f.lines[0][0]) - 1), last = Math.min(file.lines.length, f.lines[f.lines.length - 1][0] + 1);
    let html = '<div class="src"><pre>';
    for (let line = first; line <= last; line++) {
        const n = counted.get(line);
        const heat = n ? ' style="background:rgba(var(--hot),' + (0.08 + 0.5 * n / most).toFixed(2) + ')"' : '';
        html += '<div' + heat + '><span class="n">' + line + '</span><span class="h">' + (n ? count(n) : '') + '</span><span class="t">' + esc(file.lines[line - 1]) + '</span></div>';
    }
    return html + '</pre></div>';
}

function detail_view() {
    if (state.picked < 0 || !fns[state.picked] || !fns[state.picked].used) return '<p class="note">Click a function to see who calls it, what it calls, and its lines.</p>';
    const f = fns[state.picked];
    let html = '<div class="detail" id="detail"><h2>' + esc(f.name) + '</h2><p class="sub">' + esc(where(f)) + (f.lib ? ' (library)' : '') + '</p>';
    html += '<div class="tiles">' + tile(time(f.ownRan), 'own time, ' + share(f.ownRan, total.ran)) + tile(time(f.allRan), 'with what it calls, ' + share(f.allRan, total.ran))
        + tile(time(f.allWaited), 'waiting') + tile(count(f.calls), 'calls') + tile(count(f.ownInstr), 'instructions of its own') + '</div>';
    html += '<div class="two">' + edges_table('Called by', f.callers) + edges_table('Calls', f.callees) + '</div>';
    html += '<h2>Instructions by line</h2>' + source_view(f) + '</div>';
    return html;
}

// ---- the call tree
function tree_view() {
    const metric = state.metric, whole = total[metric];
    let html = '<p class="note">Who called whom, the most ' + METRICS[metric].name.toLowerCase() + ' first. Each row: with everything it calls, its share, then its own.</p><div class="tree scroll">';
    const row = (i, depth) => {
        const n = nodes[i], f = fns[n.fn], kids = n.kids.slice().sort((a, b) => all(nodes[b], metric) - all(nodes[a], metric));
        const open = state.open.has(i);
        html += '<div class="node"><span class="amount">' + METRICS[metric].text(all(n, metric)) + '</span><span class="share">' + share(all(n, metric), whole)
            + '</span><span class="amount lib">' + METRICS[metric].text(own(n, metric)) + '</span><span style="padding-left:' + depth * 16 + 'px">'
            + '<span class="tw" data-node="' + i + '">' + (kids.length ? (open ? '▾' : '▸') : '') + '</span><span class="who" data-fn="' + n.fn + '">'
            + named(f) + '</span> <span class="lib">' + count(n.calls) + (n.calls === 1 ? ' call' : ' calls') + '</span></span></div>';
        if (open) for (const kid of kids) row(kid, depth + 1);
    };
    for (const kid of nodes[0].kids.slice().sort((a, b) => all(nodes[b], metric) - all(nodes[a], metric))) row(kid, 0);
    return html + '</div>';
}
/** open the rows along the heaviest path, as far as one call holds most of its caller */
function open_heaviest() {
    state.open.clear();
    let at = 0;
    for (let depth = 0; depth < 40; depth++) {
        const kids = nodes[at].kids;
        if (!kids.length) break;
        const metric = state.metric;
        const next = kids.reduce((a, b) => all(nodes[b], metric) > all(nodes[a], metric) ? b : a);
        if (at !== 0 && all(nodes[next], metric) < 0.4 * all(nodes[at], metric)) { state.open.add(at); break; }
        if (at !== 0) state.open.add(at);
        at = next;
    }
}

// ---- the flame graph
const FLAME_DEPTH = 300;    // levels drawn below the top (or below the box zoomed into)
const FLAME_ABOVE = 30;     // callers shown above a box zoomed into
function color(f) {
    if (f.lib) return 'var(--lib)';
    let hash = 0;
    for (let i = 0; i < f.name.length; i++) hash = (hash * 31 + f.name.charCodeAt(i)) >>> 0;
    return 'hsl(' + (10 + hash % 50) + ',' + (70 + hash % 25) + '%,' + (62 + (hash >> 8) % 14) + '%)';
}
function flame_view() {
    const metric = state.metric, root = nodes[state.zoom] ? state.zoom : 0;
    const width = Math.max(300, $('view').clientWidth - 2), whole = all(nodes[root], metric);
    let html = '', deepest = 0, cut = false;
    const lay = (i, x, w, depth) => {
        if (w < 1) return;
        if (depth >= FLAME_DEPTH) { cut = true; return; }     // a recursion thousands deep: click a box to go on from there
        const n = nodes[i];
        if (i !== 0) {
            const f = fns[n.fn];
            deepest = Math.max(deepest, depth);
            html += '<div data-node="' + i + '" style="left:' + x.toFixed(1) + 'px;top:' + depth * 21 + 'px;width:' + w.toFixed(1) + 'px;background:' + color(f)
                + '" title="' + esc(f.name + '\n' + METRICS[metric].text(all(n, metric)) + ' (' + share(all(n, metric), total[metric]) + ') with what it calls, '
                + METRICS[metric].text(own(n, metric)) + ' of its own, ' + count(n.calls) + ' calls') + '">' + (w > 30 ? esc(f.name) : '') + '</div>';
        }
        let at = x;
        for (const kid of n.kids.slice().sort((a, b) => all(nodes[b], metric) - all(nodes[a], metric))) {
            const kw = whole > 0 ? width * all(nodes[kid], metric) / whole : 0;
            lay(kid, at, kw, i === 0 ? depth : depth + 1);
            at += kw;
        }
    };
    if (root === 0) lay(0, 0, width, 0);
    else {
        // the functions above the one zoomed into, each as wide as the picture
        const above = [];
        for (let up = root; up > 0; up = nodes[up].parent) above.unshift(up);
        // (only the nearest ones when it sits very deep, so the picture stays a picture)
        const shown = above.slice(-FLAME_ABOVE);
        shown.forEach((i, depth) => {
            if (i === root) { lay(i, 0, width, depth); return; }
            html += '<div data-node="' + i + '" style="left:0;top:' + depth * 21 + 'px;width:' + width + 'px;background:' + color(fns[nodes[i].fn]) + ';opacity:.55">' + esc(fns[nodes[i].fn].name) + '</div>';
        });
    }
    const note = '<p class="note">Each box is a function; under it, what it called. The width is its ' + METRICS[metric].name.toLowerCase()
        + ' with everything it called. Click a box to look closer' + (root ? ' - <a href="#" id="unzoom">show everything again</a>' : '') + '.'
        + (cut ? ' The calls go deeper than the ' + FLAME_DEPTH + ' levels drawn: click a box at the bottom to go on from there.' : '') + '</p>';
    if (!(whole > 0)) return note + '<p class="note">Nothing was measured for this.</p>';
    return note + '<div class="flame" style="height:' + ((deepest + 1) * 21 + 2) + 'px">' + html + '</div>';
}

// ---- the lines
function lines_view() {
    const sums = new Map();
    let whole = 0;
    fns.forEach((f) => {
        if (!f.used || (!state.library && f.lib)) return;
        for (const [line, n] of f.lines) {
            const key = f.file + ':' + line;
            let have = sums.get(key);
            if (!have) { have = { file: f.file, line, n: 0, fn: f }; sums.set(key, have); }
            have.n += n; whole += n;
        }
    });
    const rows = [...sums.values()].sort((a, b) => b.n - a.n).slice(0, 500);
    let html = '<p class="note">The ' + (sums.size > 500 ? '500 lines' : 'lines') + ' that ran the most instructions' + (state.library ? '' : ' in the program\'s own files') + (sums.size > 500 ? ', of ' + count(sums.size) : '') + '. (Time is measured per function, not per line.)</p>'
        + '<div class="scroll"><table><thead><tr><th>Line</th><th>Instructions</th><th>Share</th><th style="text-align:left">Text</th></tr></thead><tbody>';
    for (const r of rows) {
        const file = r.file >= 0 ? D.files[r.file] : null;
        const text = file && file.lines && file.lines[r.line - 1] !== undefined ? file.lines[r.line - 1].trim() : '';
        html += '<tr><td>' + esc((file ? file.name : '(no file)') + ':' + r.line) + '</td><td>' + count(r.n) + '</td><td>' + share(r.n, whole)
            + '</td><td style="text-align:left"><pre>' + esc(text.slice(0, 140)) + '</pre></td></tr>';
    }
    return html + '</tbody></table></div>';
}

// ---- the page
const tile = (value, label) => '<div class="tile"><b>' + value + '</b><span>' + label + '</span></div>';
function draw() {
    $('tiles').innerHTML = tile(time(total.ran), 'running') + tile(time(total.waited), 'waiting') + tile(time(D.lasted), 'the run lasted')
        + tile(count(total.instr), 'instructions') + tile(count(total.calls), 'calls');
    for (const button of document.querySelectorAll('.tabs button')) button.classList.toggle('on', button.dataset.tab === state.tab);
    $('metric').parentElement.hidden = state.tab === 'functions' || state.tab === 'lines';
    $('find').parentElement.hidden = state.tab !== 'functions';
    $('view').innerHTML = state.tab === 'functions' ? functions_view() : state.tab === 'tree' ? tree_view() : state.tab === 'flame' ? flame_view() : lines_view();
}
function pick(fn) {
    if (fn < 0 || !fns[fn]) return;
    state.picked = fn; state.tab = 'functions'; state.find = ''; $('find').value = '';
    draw();
    const detail = $('detail');
    if (detail) detail.scrollIntoView({ block: 'nearest' });
}
document.addEventListener('click', (event) => {
    const tab = event.target.closest('.tabs button');
    if (tab) { state.tab = tab.dataset.tab; try { history.replaceState(null, '', '#' + state.tab); } catch (e) {} draw(); return; }
    if (event.target.id === 'unzoom') { event.preventDefault(); state.zoom = 0; draw(); return; }
    const head = event.target.closest('th[data-sort]');
    if (head && head.dataset.sort) { state.sort = head.dataset.sort; draw(); return; }
    const box = event.target.closest('.flame div');
    if (box) { state.zoom = +box.dataset.node; draw(); return; }
    const twist = event.target.closest('.tw');
    if (twist) { const i = +twist.dataset.node; state.open.has(i) ? state.open.delete(i) : state.open.add(i); draw(); return; }
    const who = event.target.closest('.who, tr.row');
    if (who) pick(+who.dataset.fn);
});
$('metric').addEventListener('change', (event) => { state.metric = event.target.value; if (state.tab === 'tree') open_heaviest(); draw(); });
$('library').addEventListener('change', (event) => {
    const picked = state.picked >= 0 && fns[state.picked] ? fns[state.picked].name : null;
    state.library = !event.target.checked; state.zoom = 0;
    build(); open_heaviest();
    state.picked = picked === null ? -1 : fns.findIndex((f) => f.name === picked && f.used);
    draw();
});
$('find').addEventListener('input', (event) => { state.find = event.target.value; $('view').innerHTML = functions_view(); });
window.addEventListener('resize', () => { if (state.tab === 'flame') draw(); });
// (a link may name the view: index.html#flame)
if (['functions', 'tree', 'flame', 'lines'].includes(location.hash.slice(1))) state.tab = location.hash.slice(1);
build(); open_heaviest(); draw();
)SCRIPT";

static string index_page(const profile_result &result) {
    stringstream out;
    out << "<!doctype html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
           "<title>Profile</title><style>" << page_style << "</style></head><body>\n";
    out << "<h1>Profile of " << escaped(result.program) << "</h1>\n";
    out << "<p class=\"sub\">Where the run spent its time and its instructions. Measured on the interpreter, with the measuring in it: "
           "compare the rows with each other. Instruction and call counts are exact.</p>\n";
    out << "<div class=\"tiles\" id=\"tiles\"></div>\n";
    out << "<div class=\"bar-row\"><div class=\"tabs\"><button data-tab=\"functions\">Functions</button><button data-tab=\"tree\">Call tree</button>"
           "<button data-tab=\"flame\">Flame graph</button><button data-tab=\"lines\">Lines</button></div>"
           "<label>Show <select id=\"metric\"><option value=\"ran\">time running</option><option value=\"waited\">time waiting</option>"
           "<option value=\"instr\">instructions</option></select></label>"
           "<label><input type=\"search\" id=\"find\" placeholder=\"Find a function\"></label>"
           "<label><input type=\"checkbox\" id=\"library\"> Fold library functions into their callers</label></div>\n";
    out << "<div id=\"view\"></div>\n";
    out << "<script>\nconst D = " << page_data(result) << ";\n" << page_script << "</script>\n</body></html>\n";
    return out.str();
}

bool write_profile_files(const profile_result &result, const string &folder, string &problem) {
    make_folders(folder);
    if(!write_file(folder + "/callgrind.out", callgrind_text(result), problem)) return false;
    if(!write_file(folder + "/stacks.folded", folded_text(result), problem)) return false;
    if(!write_file(folder + "/index.html", index_page(result), problem)) return false;
    return true;
}
