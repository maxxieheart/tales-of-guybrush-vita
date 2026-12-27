#include "dialog/dialog.h"
#include "render/font.h"

#include <cstdlib>
#include <set>

#include "meta/meta.h"
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"

namespace tt {

namespace {

// String::IsEquivalentTo 0x4109b8: equal after ToLower
bool equivalent(const std::string &a, const std::string &b) { return lower(a) == lower(b); }

const DialogElem *find_named(const std::vector<DialogElem> &v, const std::string &n) {
    for (const auto &e : v)
        if (equivalent(e.name, n)) return &e;
    return nullptr;
}

int int_member(const MetaValue *v, const char *name) {
    const MetaValue *m = v ? v->member(name) : nullptr;
    return m ? (int)m->i : 0;
}

// DialogBase::mFlags (a Flags object) bit 0: the element carries a Rule
bool has_rule(const MetaValue &elem) {
    const MetaValue *base = elem.member("Baseclass_DialogBase");
    const MetaValue *f = base ? base->member("mFlags") : nullptr;
    return f && (int_member(f, "mFlags") & 1);
}

std::string str_member(const MetaValue &v, const char *name) {
    const MetaValue *m = v.member(name);
    return m ? m->s : std::string();
}

DialogElem elem_from_meta(int id, const MetaValue &e, const char *proxy) {
    DialogElem d;
    d.id = id;
    d.name = str_member(e, "mName");
    d.lang_id = int_member(e.member(proxy), "mLangID");
    d.has_rule = has_rule(e);
    if (const MetaValue *base = e.member("Baseclass_DialogBase")) {
        d.uid = (uint32_t)int_member(base, "mUID");
        d.bg_chore = str_member(*base, "mhBackgroundChore");
        if (const MetaValue *r = base->member("rule")) rule_from_meta(*r, d.rule);
    }
    d.enter_script = str_member(e, "mEnterScript");
    d.exit_script = str_member(e, "mExitScript");
    d.branch_link = str_member(e, "mBranchLink");
    d.exit_trigger = int_member(&e, "mExitTrigger");
    if (const MetaValue *x = e.member("mExchanges"))
        for (const MetaValue &i : x->items) d.exchanges.push_back((int)i.i);
    if (const MetaValue *pm = e.member("mPlaybackMode")) d.playback_mode = int_member(pm, "mVal");
    if (const MetaValue *sp = e.member("mbSpoken")) d.spoken = sp->i != 0;
    if (const MetaValue *f = e.member("mbFallbackModeOn")) d.fallback = f->i != 0;
    if (const MetaValue *f = e.member("mFallbackInput")) d.fallback_input = f->kind == MetaValue::Object ? int_member(f, "mVal") : (int)f->i;
    if (const MetaValue *r = e.member("mbResetCurExchangeOnBranchReEntry")) d.reset_on_reentry = r->i != 0;
    if (const MetaValue *u = e.member("mUserData")) d.user_data = u->sym();
    d.chore = str_member(e, "mhChore");
    if (const MetaValue *el = e.member("mElems"))
        for (const MetaValue &x : el->items)
            if (int_member(&x, "mType") == 1) d.lines.push_back(int_member(&x, "mID"));
    auto ids = [&](const char *name, std::vector<int> &out) {
        if (const MetaValue *l = e.member(name)) for (const MetaValue &i : l->items) out.push_back((int)i.i);
    };
    ids("mBranches", d.branches);
    ids("mItems", d.items);
    ids("mEnterItems", d.enter_items);
    ids("mExitItems", d.exit_items);
    return d;
}

// The elements of `kind` (a Pairs member: id, element) that the id list `list` names, in its
// order (DialogResource::GetRes<T>(index) reads mDialogs / mSoloItems / mTexts the same way).
std::vector<DialogElem> elems(const MetaValue &res, const char *kind, const char *list, const char *proxy) {
    std::vector<DialogElem> out;
    const MetaValue *m = res.member(kind), *ids = res.member(list);
    if (!m || !ids) return out;
    for (const MetaValue &idv : ids->items) {
        for (size_t k = 0; k + 1 < m->items.size(); k += 2) {
            if (m->items[k].i != idv.i) continue;
            out.push_back(elem_from_meta((int)idv.i, m->items[k + 1], proxy));
            break;
        }
    }
    return out;
}

}  // namespace

const DialogElem *DialogResource::dialog(const std::string &n) const { return find_named(dialogs, n); }
const DialogElem *DialogResource::solo_item(const std::string &n) const { return find_named(solo_items, n); }
const DialogElem *DialogResource::text(const std::string &n) const { return find_named(texts, n); }
const DialogElem *DialogResource::exchange(int id) const {
    auto it = exchanges.find(id);
    return it == exchanges.end() ? nullptr : &it->second;
}
const DialogElem *DialogResource::item(int id) const {
    auto it = items.find(id);
    return it == items.end() ? nullptr : &it->second;
}
const DialogElem *DialogResource::branch(const DialogElem &dialog, const std::string &name) const {
    for (int id : dialog.branches) {
        auto it = branches.find(id);
        if (it != branches.end() && equivalent(it->second.name, name)) return &it->second;
    }
    return nullptr;
}
std::vector<const DialogElem *> DialogResource::solo_items_named(const std::string &n) const {
    std::vector<const DialogElem *> out;
    for (const auto &e : solo_items)
        if (equivalent(e.name, n)) out.push_back(&e);
    return out;
}

const LanguageResource *LanguageDatabase::get(int id) const {
    auto it = resources.find(id);
    return it == resources.end() ? nullptr : &it->second;
}

static std::unique_ptr<DialogResource> read_dialog(ResourceSystem &res, const std::string &key) {
    std::unique_ptr<DialogResource> d;
    std::vector<uint8_t> buf;
    if (res.load(key, buf)) {
        MetaReader r;
        MetaValue v;
        if (r.parse(buf.data(), buf.size(), "DialogResource", v)) {
            d.reset(new DialogResource);
            d->name = key;
            d->dialogs = elems(v, "DialogDialog", "mDialogs", "");
            d->solo_items = elems(v, "DialogItem", "mSoloItems", "mDispTextProxy");
            d->texts = elems(v, "DialogText", "mTexts", "mLangResProxy");
            // Chapter 3's finale asks now and then for "ambient_morgan" (finale.lua), but both items here are called
            // "ambient_morgan1": a slip in the original, whose Morgan never shouts there. In the port she does, on purpose.
            static const bool silent = getenv("TOMI_MORGAN_SILENT") != nullptr;
            if (key == "env_oceanfinale.dlg" && !silent)
                for (DialogElem &e : d->solo_items)
                    if (lower(e.name) == "ambient_morgan1") e.name = "ambient_morgan";
            auto all = [&](const char *kind, std::map<int, DialogElem> &out, const char *proxy) {
                if (const MetaValue *x = v.member(kind))
                    for (size_t k = 0; k + 1 < x->items.size(); k += 2)
                        out[(int)x->items[k].i] = elem_from_meta((int)x->items[k].i, x->items[k + 1], proxy);
            };
            all("DialogExchange", d->exchanges, "mDispTextProxy");
            all("DialogItem", d->items, "mDispTextProxy");
            all("DialogBranch", d->branches, "");
            if (const MetaValue *x = v.member("DialogLine"))
                for (size_t k = 0; k + 1 < x->items.size(); k += 2)
                    d->line_lang[(int)x->items[k].i] = int_member(x->items[k + 1].member("mLangResProxy"), "mLangID");
        } else {
            plat_log(PLAT_LOG_WARN, "%s: %s", key.c_str(), r.error().c_str());
        }
    }
    return d;
}

// (read once, when the first of the talk files is: at the opening of the sea floor, not at the first word)
int manatee_voice(ResourceSystem &res, int lang_id) {
    typedef std::map<int, int> Names;
    static std::map<std::string, std::unique_ptr<Names>> &cache = *new std::map<std::string, std::unique_ptr<Names>>;
    static const bool silent = getenv("TOMI_MANATEES_SILENT") != nullptr;
    if (silent) return 0;
    const Names *names = shared_cached(cache, std::string("french.langdb"), [&] {
        std::unique_ptr<Names> out(new Names);
        std::vector<uint8_t> buf;
        MetaReader r;
        MetaValue v;
        const MetaValue *map = nullptr;
        if (res.load("french.langdb", buf) && r.parse(buf.data(), buf.size(), "LanguageDatabase", v) && (map = v.member("mLanguageResources")))
            for (size_t k = 0; k + 1 < map->items.size(); k += 2)
                if (const MetaValue *h = map->items[k + 1].member("mhVoiceData"))
                    if (const int from = atoi(h->s.c_str())) (*out)[(int)map->items[k].i] = from;
        plat_log(PLAT_LOG_INFO, "manatees: %d lines take another line's recording", (int)out->size());
        return out;
    });
    if (!names) return 0;
    auto it = names->find(lang_id);
    return it == names->end() ? 0 : it->second;
}

const DialogResource *load_dialog(ResourceSystem &res, const std::string &name) {
    static std::map<std::string, std::unique_ptr<DialogResource>> &cache = *new std::map<std::string, std::unique_ptr<DialogResource>>;   // nullptr: missing
    const std::string key = lower(name);
    if (is_manatee_talk(key)) manatee_voice(res, 0);
    return shared_cached(cache, key, [&] { return read_dialog(res, key); });
}

// The place in a talk file's name is in the scene's, but for a "town" (flotsamDock_guybrush_winslow.dlg, adv_flotsamTownDock.scene).
std::vector<FirstWords> first_words(ResourceSystem &res, const std::string &scene, bool exact) {
    std::vector<FirstWords> out;
    std::string place = lower(scene);
    if (const size_t t = place.find("town"); t != std::string::npos && !exact) place.erase(t, 4);
    static const std::string mid = "_guybrush_";
    for (const std::string &f : res.names("", ".dlg")) {
        const size_t m = f.find(mid);
        if (m == std::string::npos || m == 0 || (exact ? place != f.substr(0, m) : place.find(f.substr(0, m)) == std::string::npos)) continue;
        const DialogResource *d = load_dialog(res, f);
        if (!d) continue;
        std::set<std::string> chores;
        auto take = [&](const std::string &c) { if (!c.empty()) chores.insert(lower(c)); };
        for (const DialogElem &e : d->dialogs) {
            take(e.bg_chore);
            for (int b : e.branches) {
                auto it = d->branches.find(b);
                if (it == d->branches.end() || it->second.enter_items.empty()) continue;
                take(it->second.bg_chore);
                for (int i : it->second.enter_items)
                    if (const DialogElem *item = d->item(i)) {
                        take(item->bg_chore);
                        for (int x : item->exchanges)
                            if (const DialogElem *ex = d->exchange(x)) take(ex->chore);
                    }
            }
        }
        out.push_back({f.substr(m + mid.size(), f.size() - 4 - m - mid.size()), std::vector<std::string>(chores.begin(), chores.end())});
    }
    return out;
}

const LanguageDatabase *DialogStore::language_db(const std::string &name) {
    std::string key = lower(name);
    auto it = languages_.find(key);
    if (it != languages_.end()) return it->second.get();
    std::unique_ptr<LanguageDatabase> db;
    std::vector<uint8_t> buf;
    if (res_.load(key, buf)) {
        MetaReader r;
        MetaValue v;
        const MetaValue *map = nullptr;
        if (r.parse(buf.data(), buf.size(), "LanguageDatabase", v) && (map = v.member("mLanguageResources"))) {
            db.reset(new LanguageDatabase);
            db->name = key;
            for (size_t k = 0; k + 1 < map->items.size(); k += 2) {
                const MetaValue &lr = map->items[k + 1];
                LanguageResource l;
                l.id = (int)map->items[k].i;
                if (const MetaValue *p = lr.member("mPrefix")) l.prefix = p->s;
                if (const MetaValue *t = lr.member("mText")) l.text = t->s;
                l.flags = (uint32_t)int_member(lr.member("mFlags"), "mFlags");   // a Flags object
                if (const MetaValue *na = lr.member("mbNoAnim")) l.no_anim = na->i != 0;
                if (const MetaValue *h = lr.member("mhVoiceData")) l.voice_from = atoi(h->s.c_str());
                if (const MetaValue *h = lr.member("mhAnimation")) l.anim_from = atoi(h->s.c_str());
                db->resources[l.id] = l;
            }
        } else {
            plat_log(PLAT_LOG_WARN, "%s: %s", key.c_str(), r.error().c_str());
        }
    }
    return (languages_[key] = std::move(db)).get();
}

void DialogStore::set_game_language_db(const std::string &name) {
    if (name != game_db_) lang_gen_++;
    game_db_ = name;
    fonts_use_cyrillic(lower(name).rfind("russian", 0) == 0);   // (render/font.h: Russian's letters)
}

const LanguageDatabase *DialogStore::game_language_db(PropertySet *prefs, PropCache &cache) {
    if (game_db_.empty() && prefs) {
        if (const PropertySetKey *k = prefs->find(crc64("Game Language Database"), cache)) {
            game_db_ = k->value.s;
            fonts_use_cyrillic(lower(game_db_).rfind("russian", 0) == 0);   // (render/font.h)
        }
    }
    return game_db_.empty() ? nullptr : language_db(game_db_);
}

const LanguageResource *DialogStore::language_resource(int lang_id, PropertySet *prefs, PropCache &cache) {
    const LanguageDatabase *db = game_language_db(prefs, cache);
    return db ? db->get(lang_id) : nullptr;
}

std::string DialogStore::text(int lang_id, PropertySet *prefs, PropCache &cache) {
    const LanguageDatabase *db = game_language_db(prefs, cache);
    const LanguageResource *r = db ? db->get(lang_id) : nullptr;
    return r ? r->text : std::string();
}

// String::RemoveDelimited(open, close, true) 0x410fc8: removes each `open ... close` (first
// open, first close) while close comes after open; with the bool, also the spaces around it
// but one (two after a full stop).
static void remove_delimited(std::string &s, const std::string &open, const std::string &close) {
    size_t b = s.find(open), e = s.find(close);
    while (b != std::string::npos && e != std::string::npos && e > b) {
        int len = (int)s.size(), before = 0, after = 0;
        bool stop = false;
        for (int i = (int)b - 1; i >= 0; i--) {
            if (s[i] != ' ') { stop = s[i] == '.'; break; }
            before++;
        }
        for (int i = (int)e + 1; i < len && s[i] == ' '; i++) after++;
        int extra = after + before - (stop ? 2 : 1);
        if (extra > 0) {
            int take = extra < before ? extra : before;
            b -= take;
            e += after < extra - take ? after : extra - take;
        }
        s.erase(b, e + 1 - b);
        b = s.find(open);
        e = s.find(close);
    }
}

std::string remove_all_comments(std::string s) {
    remove_delimited(s, "[", "]");   // DialogResource::msDirectorCommentBegin / End
    remove_delimited(s, "{", "}");   // msActingCommandBegin / End
    // String::RemoveSurroundingWhitespace 0x4103e8 (" \t\r\n")
    const char *ws = " \t\r\n";
    size_t f = s.find_first_not_of(ws);
    if (f != std::string::npos && f > 0) s.erase(0, f);
    long l = (long)(int)s.find_last_not_of(ws);
    if (l < (long)s.size() - 1) s.erase((size_t)(l + 1));
    return s;
}

}  // namespace tt
