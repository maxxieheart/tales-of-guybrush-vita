// Prints what a chapter's dialogs (.dlg) say and need, to see what its story asks for: every action ("use_x", "cs_y"),
// branch and line to choose, with its conditions (if), what it changes (then), where it leads (->) and its words.
//   dialog_dump <data root> <archive>... [-d part of a dialog's name] [-w]
// -w: the spoken words too. The story's switches are stored as numbers; a name that no script of the chapter says is #<number>.
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "dialog/dialog.h"
#include "meta/meta.h"
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"
#include "script/lenc.h"

using namespace tt;

namespace {

std::map<uint64_t, std::string> g_names;
const LanguageDatabase *g_lang;
bool g_words;

void learn(const uint8_t *p, size_t n) {   // every readable piece of a file as a possible name
    std::string s;
    for (size_t i = 0; i <= n; i++) {
        if (i < n && p[i] >= 32 && p[i] < 127) { s += (char)p[i]; continue; }
        if (s.size() > 2 && s.size() < 80) g_names.emplace(crc64(s.c_str()), s);
        s.clear();
    }
}

std::string value(const MetaValue &v) {
    char b[48];
    if (v.type == "bool") return v.i ? "true" : "false";
    if (v.kind == MetaValue::Float) { snprintf(b, sizeof b, "%g", v.f); return b; }
    if (v.kind == MetaValue::Str || v.kind == MetaValue::Handle) return "'" + v.s + "'";
    snprintf(b, sizeof b, "%lld", (long long)v.i);
    return b;
}

std::string group(const LogicGroup &g, bool act) {
    std::string out;
    for (const LogicItem &it : g.items)
        for (const LogicItem::Key &k : it.keys) {
            char b[24];
            snprintf(b, sizeof b, "#%016llx", (unsigned long long)k.crc);
            auto n = g_names.find(k.crc);
            if (!out.empty()) out += act ? ", " : g.op == 2 ? " or " : " and ";
            if (it.name != "Game Logic") out += it.name + ".";
            out += (n == g_names.end() ? std::string(b) : n->second) + (act ? k.action == 1 ? " += " : k.action == 2 ? " -= " : " = " : k.negate ? " ~= " : k.comparison ? " <" + std::to_string(k.comparison) + "> " : " == ") + value(k.value);
        }
    for (const LogicGroup &s : g.groups) {
        const std::string t = group(s, act);
        if (!t.empty()) out += (out.empty() ? "" : act ? ", " : g.group_op == 2 ? " or " : " and ") + ("(" + t + ")");
    }
    return out;
}

std::string one_line(std::string s) {
    for (char &c : s) if (c == '\n' || c == '\r') c = ' ';
    return s;
}

std::string words(int lang) {
    const LanguageResource *l = g_lang ? g_lang->get(lang) : nullptr;
    return l ? one_line(remove_all_comments(l->text)) : std::string();
}

std::string first_line(const DialogResource &d, int exchange) {
    const DialogElem *ex = d.exchange(exchange);
    if (ex)
        for (int l : ex->lines) {
            auto it = d.line_lang.find(l);
            const std::string w = it == d.line_lang.end() ? std::string() : words(it->second);
            if (!w.empty()) return w;
        }
    return {};
}

void print(const DialogResource &d, const DialogElem &e, const char *kind, int depth) {
    printf("%*s%s %s", depth * 2, "", kind, e.name.c_str());
    const std::string say = words(e.lang_id), c = group(e.rule.conditions, false), a = group(e.rule.actions, true), o = group(e.rule.otherwise, true);
    if (!say.empty()) printf(" \"%s\"", say.c_str());
    else if (!strcmp(kind, "say"))   // (the menu shows its first words then)
        for (int x : e.exchanges) {
            const std::string w = first_line(d, x);
            if (!w.empty()) { printf(" (%s)", w.c_str()); break; }
        }
    if (e.has_rule && !c.empty()) printf("  if %s", c.c_str());
    if (e.has_rule && !a.empty()) printf("  then %s", a.c_str());
    if (e.has_rule && !o.empty()) printf("  else %s", o.c_str());
    if (!e.enter_script.empty()) printf("  first {%s}", one_line(e.enter_script).c_str());
    if (!e.exit_script.empty()) printf("  last {%s}", one_line(e.exit_script).c_str());
    if (e.fallback) printf("  only when nothing else is left (%d)", e.fallback_input);
    if (!e.branch_link.empty()) printf("  -> %s", e.branch_link.c_str());
    if (e.exit_trigger) printf("  exit %d", e.exit_trigger);
    printf("\n");
    for (int x : e.exchanges)
        if (const DialogElem *ex = d.exchange(x)) {
            const std::string s = words(ex->lang_id), xc = group(ex->rule.conditions, false), xa = group(ex->rule.actions, true);
            if (!s.empty() || !xc.empty() || !xa.empty() || !ex->exit_script.empty() || !ex->enter_script.empty() || g_words)
                printf("%*s* %s%s%s%s%s%s\n", depth * 2 + 2, "", ex->chore.c_str(), s.empty() ? "" : (" \"" + s + "\"").c_str(), xc.empty() ? "" : ("  if " + xc).c_str(),
                       xa.empty() ? "" : ("  then " + xa).c_str(), ex->enter_script.empty() ? "" : ("  first {" + one_line(ex->enter_script) + "}").c_str(),
                       ex->exit_script.empty() ? "" : ("  last {" + one_line(ex->exit_script) + "}").c_str());
            if (g_words)
                for (int l : ex->lines) {
                    auto it = d.line_lang.find(l);
                    const LanguageResource *r = it != d.line_lang.end() && g_lang ? g_lang->get(it->second) : nullptr;
                    if (r) printf("%*s%s: %s\n", depth * 2 + 6, "", r->prefix.c_str(), one_line(remove_all_comments(r->text)).c_str());
                }
        }
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: dialog_dump <data root> <archive>... [-d name] [-w]\n"); return 2; }
    plat_set_data_root(argv[1]);
    ResourceSystem res;
    std::string only, err;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-d") && i + 1 < argc) only = lower(argv[++i]);
        else if (!strcmp(argv[i], "-w")) g_words = true;
        else res.mount(argv[i]);
    }
    std::vector<uint8_t> buf;
    if (lenc::init_from_data(&err))
        for (const std::string &n : res.names("", ".lenc"))
            if (res.load(n, buf)) { lenc::decrypt(buf.data(), buf.size()); learn(buf.data(), buf.size()); }
    for (const std::string &n : res.names("", ".dlg"))
        if (res.load(n, buf)) learn(buf.data(), buf.size());
    DialogStore store(res);
    g_lang = store.language_db("english.langdb");
    for (const std::string &n : res.names("", ".dlg")) {
        if (n.find(only) == std::string::npos) continue;
        const DialogResource *d = load_dialog(res, n);
        if (!d) { printf("%s: not read\n", n.c_str()); continue; }
        printf("==== %s\n", n.c_str());
        for (const DialogElem &e : d->solo_items) print(*d, e, "ITEM", 0);
        for (const DialogElem &t : d->dialogs) {
            print(*d, t, "DIALOG", 0);
            for (int b : t.branches) {
                auto it = d->branches.find(b);
                if (it == d->branches.end()) continue;
                print(*d, it->second, "BRANCH", 1);
                for (int i : it->second.enter_items) if (const DialogElem *x = d->item(i)) print(*d, *x, "enter", 2);
                for (int i : it->second.items) if (const DialogElem *x = d->item(i)) print(*d, *x, "say", 2);
                for (int i : it->second.exit_items) if (const DialogElem *x = d->item(i)) print(*d, *x, "exit", 2);
            }
        }
    }
    return 0;
}
