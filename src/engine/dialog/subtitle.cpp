#include "dialog/subtitle.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "anim/mixer.h"
#include "dialog/dialog_manager.h"
#include "meta/meta.h"
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/chore_ready.h"
#include "scene/world.h"
#include "script/script_manager.h"

extern "C" {
#include "lua.h"
}

namespace tt {

namespace {

int flags_of(const MetaValue *v) {
    if (!v) return 0;
    if (v->kind == MetaValue::Object) {
        const MetaValue *m = v->member("mFlags");
        return m ? (int)m->i : 0;
    }
    return (int)v->i;
}

float float_of(const MetaValue *v) { return v ? (float)v->f : 0.f; }

}  // namespace

const std::vector<SubtitleSystem::Line> &SubtitleSystem::chore_lines(const std::string &chore, ScriptManager &sm) {
    std::string key = lower(chore);
    auto it = chores_.find(key);
    if (it != chores_.end()) return it->second;
    std::vector<Line> &out = chores_[key];
    const std::string chore_ext = ".chore";   // controllers of animations (.anm) have none
    if (key.size() <= chore_ext.size() || key.compare(key.size() - chore_ext.size(), chore_ext.size(), chore_ext) != 0)
        return out;
    if (ready_chore_lines(key, out)) return out;   // (made in the background already)
    if (const std::shared_ptr<const MetaValue> v = parsed_chore(sm.resources(), key)) {
        std::vector<Line> made = make_chore_lines(*v, key, [&](const std::string &sub) { return chore_lines(sub, sm); });
        out = std::move(made);
    }
    return out;
}

// The language resources of a chore: ChoreResources whose object is "<id>.langres" (a
// Handle<LanguageResource>: the line with that id in the game language database), with the
// resource's flags and time blocks
std::vector<SubtitleSystem::Line> SubtitleSystem::make_chore_lines(const MetaValue &v, const std::string &key,
                                                                   const std::function<std::vector<Line>(const std::string &)> &chore_lines) {
    std::vector<Line> out;
    const std::string chore_ext = ".chore";
    const MetaValue *res = v.member("mResources");
    if (!res) return out;
    // ChoreAgent::mResources: the resources each agent owns
    std::map<int64_t, std::string> owner;
    std::map<int64_t, std::vector<std::string>> listed;   // (lower case: whom an inner chore counts for, InnerFor)
    if (const MetaValue *ags = v.member("mAgents"))
        for (const MetaValue &ag : ags->items) {
            const MetaValue *n = ag.member("mAgentName"), *rs = ag.member("mResources");
            if (n && rs) for (const MetaValue &i : rs->items) { owner[i.i] = n->s; listed[i.i].push_back(lower(n->s)); }
        }
    int64_t index = -1;
    for (const MetaValue &cr : res->items) {
        index++;
        const MetaValue *h = cr.member("mhObject");
        if (!h) continue;
        std::string name = lower(h->s);
        // a nested chore's lines, at its place in this one (its blocks; nested time = time since
        // the block's start): Guybrush's lines in the ending were in sk14_lechuckswordingut_
        // tograbguybrush / sk20_action_guybrushwithdrawsword / sk20_action_guybrushthrowssword,
        // nested in demo_cs_demoend_e1_35, and never spoke (his reply was silent).
        // TOMI_NESTED_LINES_OFF=1: the chore's own lines only, as before
        static const bool nested_off = getenv("TOMI_NESTED_LINES_OFF") != nullptr;
        if (!nested_off && name.size() > chore_ext.size() &&
            name.compare(name.size() - chore_ext.size(), chore_ext.size(), chore_ext) == 0 && name != key) {
            static thread_local int depth = 0;
            if (depth >= 4) continue;
            std::vector<std::pair<float, float>> pb;
            if (const MetaValue *bl = cr.member("mBlocks"))
                for (const MetaValue &b : bl->items) pb.push_back({float_of(b.member("mStartTime")), float_of(b.member("mEndTime"))});
            depth++;
            const std::vector<Line> nested = chore_lines(name);
            depth--;
            const std::vector<std::string> &by = listed[index];
            for (const Line &nl : nested) {
                // (chapter 1's finale: Morgan's "I've been waiting a long time for this!" is in the scene itself and once more
                // in sk20_action_guybrushswordatthroat.chore, which lists her no longer: she said it twice at once)
                const std::string whom = lower(nl.agent);
                if (!inner_for_all() && !by.empty() && !whom.empty() && whom != "default" && std::find(by.begin(), by.end(), whom) == by.end()) continue;
                Line l = nl;
                l.blocks.clear();
                for (const auto &p : pb)
                    for (const auto &q : nl.blocks) {
                        const float st = p.first + q.first, en = std::min(p.first + q.second, p.second);
                        if (st < en) l.blocks.push_back({st, en});
                    }
                if (!l.blocks.empty()) out.push_back(std::move(l));
            }
            continue;
        }
        const std::string ext = ".langres";
        if (name.size() <= ext.size() || name.compare(name.size() - ext.size(), ext.size(), ext) != 0) continue;
        Line l;
        l.lang_id = atoi(name.c_str());
        if (owner.count(index)) l.agent = owner[index];
        l.flags = (uint32_t)flags_of(cr.member("mFlags"));
        if (const MetaValue *bl = cr.member("mBlocks"))
            for (const MetaValue &b : bl->items)
                l.blocks.push_back({float_of(b.member("mStartTime")), float_of(b.member("mEndTime"))});
        out.push_back(std::move(l));
    }
    return out;
}

SubtitleSystem::Subtitle *SubtitleSystem::find(int id) {
    for (auto &s : subs_) if (s.id == id) return &s;
    return nullptr;
}

std::string SubtitleSystem::text(const Subtitle &s, DialogSystem &d, ScriptManager &sm) {
    World &w = sm.world();
    const LanguageResource *r = d.store.language_resource(s.lang_id, w.preferences(), w.props());
    return r ? r->text : std::string();
}

std::string SubtitleSystem::prefix(const Subtitle &s, DialogSystem &d, ScriptManager &sm) {
    World &w = sm.world();
    const LanguageResource *r = d.store.language_resource(s.lang_id, w.preferences(), w.props());
    return r ? r->prefix : std::string();
}

std::string SubtitleSystem::actor_to_agent(const std::string &actor, ScriptManager &sm) {
    World &w = sm.world();
    std::string map = "_actors.aam";   // ActorAgentMapper::msActorAgentDefaultValue
    if (PropertySet *prefs = w.preferences())
        if (const PropertySetKey *k = prefs->find(crc64("Actor to Agent Map"), w.props())) map = k->value.s;
    auto it = actor_maps_.find(lower(map));
    if (it == actor_maps_.end()) {
        // the .aam is an ActorAgentMapper: mActorAgentMap, a PropertySet actor Symbol -> agent String
        std::map<uint64_t, std::string> &m = actor_maps_[lower(map)];
        std::vector<uint8_t> buf;
        MetaValue v;
        MetaReader r;
        if (sm.resources().load(lower(map), buf) && r.parse(buf.data(), buf.size(), "ActorAgentMapper", v)) {
            if (const MetaValue *ps = v.member("mActorAgentMap"))
                for (size_t k = 0; k < ps->keys.size(); k++) m[ps->keys[k]] = ps->items[ps->nmembers() + k].s;
        } else {
            plat_log(PLAT_LOG_WARN, "cannot read the actor agent map %s", map.c_str());
        }
        it = actor_maps_.find(lower(map));
    }
    auto a = it->second.find(crc64(actor));   // ActorToAgent 0x27bd14
    return a == it->second.end() ? std::string() : a->second;
}

// Subtitle::GetSubtitlesHidden 0x33ce6c: the line's flags 4 or 0x10, or the dialog that plays it
// does not show subtitles (an item that is not "spoken")
bool SubtitleSystem::hidden(const Subtitle &s, DialogSystem &d, ScriptManager &sm) {
    if (s.res_flags & 0x14) return true;
    return d.exists(s.dialog) && !d.shows_subtitles(s.dialog);
}

// Subtitle::HasText 0x33cb10: some text is left without comments
bool SubtitleSystem::has_text(const Subtitle &s, DialogSystem &d, ScriptManager &sm) {
    return !remove_all_comments(text(s, d, sm)).empty();
}

// DoSubBeginSequenceCallback: the callback when a begin-sequence function is set, the subtitle
// is shown and no chore's sequence is active yet; its chore joins the active sequences
void SubtitleSystem::begin_sequence(Subtitle &s, DialogSystem &d, ScriptManager &sm) {
    // a sequence whose chore no longer plays never gets its end: then no later sequence calls the begin callback,
    // subtitle.imap is never switched on again, and CIRCLE (the right button) skips no line for the rest of the run
    // (2026-12-24, on the Vita; not seen on the PC). Such ones are dropped first, and the log names them.
    // TOMI_KEEP_STALE_SEQUENCES=1: as before.
    static const bool keep_stale = getenv("TOMI_KEEP_STALE_SEQUENCES") != nullptr;
    if (!keep_stale && !active_sequences_.empty())
        for (auto it = active_sequences_.begin(); it != active_sequences_.end();) {
            if (*it != s.chore && !sm.world().find_controller(*it)) {
                plat_log(PLAT_LOG_INFO, "subtitles: the sequence of %s was still open, its chore no longer plays: dropped", it->c_str());
                it = active_sequences_.erase(it);
            } else {
                ++it;
            }
        }
    bool hid = hidden(s, d, sm);
    bool call = !callbacks_[BeginSequence].empty() && !hid && active_sequences_.empty();
    if (!hid) active_sequences_.insert(s.chore);
    if (call) callback(BeginSequence, s.id, sm);
}

// DoSubEndSequenceCallback: the chore leaves the active sequences; the callback when none is left
void SubtitleSystem::end_sequence(Subtitle &s, DialogSystem &d, ScriptManager &sm) {
    if (hidden(s, d, sm)) return;
    if (active_sequences_.erase(s.chore) && active_sequences_.empty()) callback(EndSequence, s.id, sm);
}

void SubtitleSystem::end_playback(Subtitle &s, DialogSystem &d, ScriptManager &sm) {
    s.display_agent.clear();                               // BindDisplayAgent(nullptr)
    if (s.contribution > 0) {
        if (has_text(s, d, sm) && !hidden(s, d, sm)) callback(Destroy, s.id, sm);
        s.contribution = 0;
    }
    if ((s.flags & 2) && active_sequences_.count(s.chore)) end_sequence(s, d, sm);
}

// Callbacks<int> with a LUAFunction: the function with the subtitle id, as a thread
void SubtitleSystem::callback(Callback c, int id, ScriptManager &sm) {
    const std::string &fn = callbacks_[c];
    lua_State *L = sm.state();
    if (fn.empty() || !L) return;
    lua_getglobal(L, fn.c_str());
    if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
    int f = lua_gettop(L);
    lua_pushnumber(L, (lua_Number)id);
    sm.create_thread(L, f);
    lua_settop(L, 0);
}

SubtitleSystem::Subtitle *SubtitleSystem::by_display_agent(const std::string &agent) {
    for (Subtitle &s : subs_) {
        if (s.display_agent.empty() || s.contribution <= 0 || s.display_agent.size() != agent.size()) continue;
        bool same = true;
        for (size_t i = 0; i < agent.size() && same; i++)
            same = tolower((unsigned char)agent[i]) == tolower((unsigned char)s.display_agent[i]);
        if (same) return &s;
    }
    return nullptr;
}

float SubtitleSystem::display_progress(const std::string &agent) const {
    for (const Subtitle &s : subs_) {
        if (s.display_agent.empty() || s.contribution <= 0) continue;
        if (s.display_agent.size() != agent.size()) continue;
        bool same = true;
        for (size_t i = 0; i < agent.size() && same; i++)
            same = tolower((unsigned char)agent[i]) == tolower((unsigned char)s.display_agent[i]);
        if (!same) continue;
        if (s.block_len <= 0.75f) return 1.0f;   // (a line that short: all of it)
        float p = s.local / (s.block_len - 0.75f);
        return p < 0 ? 0 : p > 1 ? 1 : p;
    }
    return -1;
}

void SubtitleSystem::periodic(DialogSystem &d, ScriptManager &sm) {
    World &w = sm.world();
    // new chore controllers: a subtitle per language resource (AddToChoreInst at Chore::CreateInstance)
    for (const auto &c : w.controllers()) {
        if (!seen_controllers_.insert(c->id).second) continue;
        for (const Line &l : chore_lines(c->chore, sm)) {
            Subtitle s;
            s.id = next_id_++;                             // GenerateNewSubtitleID
            if (next_id_ == 0x7fffffff) next_id_ = 1;
            s.controller = c->id;
            s.lang_id = l.lang_id;
            if (l.flags & 0x100) s.flags |= 1;
            if (l.flags & 0x200) s.flags |= 2;
            s.chore = c->chore;
            s.dialog = d.dialog_of_controller(c->id);
            s.blocks = l.blocks;
            s.agent = l.agent;
            World &ww = sm.world();
            const LanguageResource *r = d.store.language_resource(l.lang_id, ww.preferences(), ww.props());
            if (r) s.res_flags = r->flags;
            // LanguageResource::MetaOperation_AddToChoreInst: voice unless line flag 0x10; the
            // lip-sync animation also not with resource flags 2 / 0x400 or mbNoAnim
            if (!(s.res_flags & 0x10)) {
                // (a line can name another line's recording and mouth: the courtroom's "admit it", chapter 4. Its own if
                // that one is not there. Where only the mouth is another's (chapter 3's
                // "What is it?" in the manatee's mouth, English and German) the recording is that line's too, as French and Russian say)
                static const bool own_only = getenv("TOMI_OWN_VOICE_ONLY") != nullptr;
                const bool other = r && !own_only;
                s.voice_file = other && r->voice_from ? r->voice_from : l.lang_id;
                s.voice_length = voice_length(s.voice_file, sm);
                if (s.voice_length <= 0 && s.voice_file != l.lang_id) s.voice_length = voice_length(s.voice_file = l.lang_id, sm);
                if (s.voice_length <= 0 && other && r->anim_from) s.voice_length = voice_length(s.voice_file = r->anim_from, sm);
                // the talks with the manatees: whale sounds, also where the text does not name them (dialog.h)
                const int whale = s.voice_length <= 0 && is_manatee_talk(lower(c->chore)) ? manatee_voice(sm.resources(), l.lang_id) : 0;
                if (whale) s.voice_length = voice_length(s.voice_file = whale, sm);
                if (!(l.flags & 0x402) && !(r && r->no_anim)) {
                    if (other && r->anim_from) s.phonemes = phoneme_keys(r->anim_from, sm);
                    if (whale) s.phonemes = phoneme_keys(whale, sm);
                    if (s.phonemes.empty()) s.phonemes = phoneme_keys(l.lang_id, sm);
                }
            }
            subs_.push_back(std::move(s));
        }
    }
    // Subtitle::PeriodicCall; a controller that ended ends its subtitles (PlaybackComplete)
    for (size_t i = 0; i < subs_.size();) {
        Subtitle &s = subs_[i];
        Controller *c = w.find_controller(s.controller);
        if (!c || !c->playing) {
            end_playback(s, d, sm);
            subs_.erase(subs_.begin() + i);
            continue;
        }
        float contrib = 0;
        for (const auto &b : s.blocks)
            if (c->time >= b.first && c->time < b.second) {
                contrib = c->contribution > 0 ? c->contribution : 0;
                s.local = c->time - b.first;
                s.block_len = b.second - b.first;
            }
        // the voice plays with the chore over the line's block
        bool voice = contrib > 0 && s.voice_length > 0 && s.local < s.voice_length;
        if (voice && !s.voice_on)
            plat_log(PLAT_LOG_DEBUG, "voice %d.vox (%s): %.2f s, %d lip-sync keys", s.voice_file, s.agent.c_str(),
                     s.voice_length, (int)s.phonemes.size());
        s.voice_on = voice;
        // the lip-sync animation sets the agent's "Phoneme" property key by key
        if (contrib > 0)
            while (s.next_phoneme < s.phonemes.size() && s.phonemes[s.next_phoneme].time <= s.local)
                lipsync.phoneme_key(s.agent, s.phonemes[s.next_phoneme++], sm);
        if (s.contribution <= 0 && contrib > 0) {
            if (s.flags & 1) begin_sequence(s, d, sm);
            if (has_text(s, d, sm) && !hidden(s, d, sm)) {                        // DoSubCreateCallback
                plat_log(PLAT_LOG_DEBUG, "subtitle %d (dialog %d): %s: %s", s.id, s.dialog,
                         prefix(s, d, sm).c_str(), remove_all_comments(text(s, d, sm)).c_str());
                callback(Create, s.id, sm);
            }
        } else if (s.contribution > 0 && contrib <= 0) {
            if (has_text(s, d, sm) && !hidden(s, d, sm)) callback(Destroy, s.id, sm);
            if (s.flags & 2) end_sequence(s, d, sm);
        }
        s.contribution = contrib;
        i++;
    }
    lipsync.update(sm.frame_time());
    // forget controllers that are gone
    for (auto it = seen_controllers_.begin(); it != seen_controllers_.end();)
        it = w.find_controller(*it) ? std::next(it) : seen_controllers_.erase(it);
}

// LanguageResource::RetrieveVoiceData 0x3c0714: "<id>.wav" - the iPad stores it as <id>.vox, the PC
// mostly as <id>.aud
float SubtitleSystem::voice_length(int lang_id, ScriptManager &sm) {
    auto it = voice_lengths_.find(lang_id);
    if (it != voice_lengths_.end()) return it->second;
    float len = 0;
    MetaValue v;
    // (its head alone: the line itself is read when it starts, sound/sound_system.cpp)
    if (load_described(sm.resources(), std::to_string(lang_id) + ".vox", "VoiceData", v)) {
        if (const MetaValue *l = v.member("mLength")) len = (float)l->f;
    } else if (load_described(sm.resources(), std::to_string(lang_id) + ".aud", "AudioData", v)) {
        if (const MetaValue *l = v.member("mLength")) len = (float)l->f;   // the PC: most lines are .aud
    }
    return voice_lengths_[lang_id] = len;
}

// LanguageResource::RetrieveAnimation 0x3c0534: "<id>.anm"; its "Phoneme" value
// (CompressedPhonemeKeys) decoded
const std::vector<PhonemeKeyValue> &SubtitleSystem::phoneme_keys(int lang_id, ScriptManager &sm) {
    auto it = phoneme_keys_.find(lang_id);
    if (it != phoneme_keys_.end()) return it->second;
    std::vector<PhonemeKeyValue> &out = phoneme_keys_[lang_id];
    std::vector<uint8_t> buf;
    MetaReader r;
    MetaValue v;
    if (!sm.resources().load(std::to_string(lang_id) + ".anm", buf) || !r.parse(buf.data(), buf.size(), "Animation", v))
        return out;
    if (const MetaValue *vals = v.member("mValues"))
        for (const MetaValue &val : vals->items) {
            if (val.type != "CompressedPhonemeKeys") continue;
            const MetaValue *k = val.member("mKeys"), *t = val.member("mTimeKeys");
            if (k && t && !decode_phoneme_keys(k->s, t->s, out)) out.clear();
            break;
        }
    return out;
}

std::vector<SubtitleSystem::Voice> SubtitleSystem::voices() const {
    std::vector<Voice> out;
    for (const auto &s : subs_)
        if (s.voice_on) out.push_back({s.lang_id, s.voice_file, s.agent, s.local, s.voice_length});
    return out;
}

void SubtitleSystem::reset() {
    lipsync.reset();
    subs_.clear();
    seen_controllers_.clear();
    active_sequences_.clear();
}

}  // namespace tt
