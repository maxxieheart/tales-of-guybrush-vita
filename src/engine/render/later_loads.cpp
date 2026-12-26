// See later_loads.h.
#include "render/later_loads.h"

#include <deque>
#include <mutex>
#include <new>

#include "anim/read_ahead.h"
#include "meta/meta.h"
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"

namespace tt {

struct LaterLoads::Shared {
    struct Want { std::string name; bool model = false; };
    ResourceSystem *res = nullptr;
    bool keep_pvrtc = false;
    void (*ready)(MeshData &) = nullptr;

    std::mutex lock;                       // everything below
    std::deque<Want> want[2];              // the place's; the kept ones
    std::set<std::string> asked[2];
    bool queued[2] = {false, false};       // a job for it is on the background thread's list, or being done
    std::deque<Loaded> loaded;
    size_t bytes = 0;                      // of `loaded`
    unsigned place = 0;                    // advanced by drop()
    bool closed = false;
    std::set<std::string> models, pictures;   // look_at's answer
    bool looked = false;                      // it is there

    // a turn on the background thread's list (queued[k] is set), and the turn itself
    static void queue(const std::shared_ptr<Shared> &s, int k) { read_ahead_job(*s->res, [s, k] { work(s, k); }, k == 1); }
    static void work(const std::shared_ptr<Shared> &s, int k);
};

namespace {

// (not more than this read and not yet taken over: the C heap's)
const size_t kWaiting = (size_t)4 << 20;

size_t size_of(const MeshData &d) {
    return (d.pos.size() + d.normal.size() + d.uv.size() + d.uv2.size() + d.alpha.size() + d.tangent.size() + d.vweights.size()) * sizeof(float) +
           d.indices.size() * sizeof(uint32_t) + d.vbones.size() * sizeof(int16_t);
}

// what the agents of a scene file name (through the property sets they inherit from, `props`: the caller's own)
void names_of(ResourceSystem &res, PropCache &props, const std::string &file, std::set<std::string> &models, std::set<std::string> &pictures, int depth) {
    static const uint64_t kMesh = crc64("D3D Mesh"), kList = crc64("D3D Mesh List"), kOverrides = crc64("Render Texture Overrides");
    std::vector<uint8_t> buf;
    MetaReader r;
    MetaValue scene;
    if (!res.exists(file) || !res.load(lower(file), buf) || !r.parse(buf.data(), buf.size(), "Scene", scene)) return;
    if (const MetaValue *agents = scene.member("mAgentList"))
        for (const auto &info : agents->items) {
            const MetaValue *sp = info.member("mAgentSceneProps");
            if (!sp) continue;
            PropertySet set;
            set.assign(*sp, false);
            if (const PropertySet::Key *k = set.find(kMesh, props); k && !k->value.s.empty()) models.insert(lower(k->value.s));
            if (const PropertySet::Key *k = set.find(kList, props))
                for (const auto &m : k->value.items) if (!m.s.empty()) models.insert(lower(m.s));
            if (const PropertySet::Key *k = set.find(kOverrides, props); k && k->value.kind == MetaValue::Pairs)
                for (size_t i = 0; i + 1 < k->value.items.size(); i += 2)
                    if (!k->value.items[i + 1].s.empty()) pictures.insert(lower(k->value.items[i + 1].s));
        }
    if (const MetaValue *refs = depth < 3 ? scene.member("mReferencedScenes") : nullptr)
        for (const auto &s : refs->items) names_of(res, props, s.s, models, pictures, depth + 1);
}

}  // namespace

// one model or picture; then the next turn is asked for: other jobs come in between
void LaterLoads::Shared::work(const std::shared_ptr<Shared> &s, int k) {
    Want w;
    unsigned place;
    {
        std::lock_guard<std::mutex> lk(s->lock);
        if (s->closed || s->want[k].empty() || s->bytes > kWaiting) { s->queued[k] = false; return; }   // (take() asks for the next turn)
        w = std::move(s->want[k].front());
        s->want[k].pop_front();
        place = s->place;
    }
    Loaded l;
    l.name = w.name;
    l.kept = k == 1;
    if (s->res->exists(w.name) && plat_heap_free() >= ((size_t)40 << 20)) {   // (short of memory: loaded when it is shown)
        try {
            if (w.model) {
                auto m = std::make_unique<MeshData>();
                if (load_mesh(*s->res, w.name, *m)) {
                    s->ready(*m);
                    l.bytes = size_of(*m);
                    l.model = std::move(m);
                }
            } else {
                auto p = std::make_unique<TextureImage>();
                if (load_texture(*s->res, w.name, *p, s->keep_pvrtc)) {
                    for (const auto &level : p->levels) l.bytes += level.size();
                    l.picture = std::move(p);
                }
            }
        } catch (const std::bad_alloc &) {
            l.model.reset();
            l.picture.reset();
        }
    }
    bool more;
    {
        std::lock_guard<std::mutex> lk(s->lock);
        if ((l.model || l.picture) && !s->closed && (l.kept || place == s->place)) {
            s->bytes += l.bytes;
            s->loaded.push_back(std::move(l));
        }
        more = !s->closed && !s->want[k].empty() && s->bytes <= kWaiting;
        s->queued[k] = more;
    }
    if (more) queue(s, k);
}

LaterLoads::LaterLoads(ResourceSystem &res, bool keep_pvrtc, void (*ready)(MeshData &)) : s_(std::make_shared<Shared>()) {
    s_->res = &res;
    s_->keep_pvrtc = keep_pvrtc;
    s_->ready = ready;
}

LaterLoads::~LaterLoads() {
    std::lock_guard<std::mutex> lk(s_->lock);
    s_->closed = true;
    s_->want[0].clear();
    s_->want[1].clear();
}

void LaterLoads::ask(const std::string &name, bool model, bool kept) {
    const int k = kept ? 1 : 0;
    {
        std::lock_guard<std::mutex> lk(s_->lock);
        if (!s_->asked[k].insert(name).second) return;
        s_->want[k].push_back({name, model});
        if (s_->queued[k]) return;
        s_->queued[k] = true;
    }
    Shared::queue(s_, k);
}

bool LaterLoads::take(Loaded &out) {
    bool next[2] = {false, false};
    {
        std::lock_guard<std::mutex> lk(s_->lock);
        if (s_->loaded.empty()) return false;
        out = std::move(s_->loaded.front());
        s_->loaded.pop_front();
        s_->bytes -= out.bytes;
        for (int k = 0; k < 2; k++)
            if (!s_->queued[k] && !s_->want[k].empty() && s_->bytes <= kWaiting) next[k] = s_->queued[k] = true;
    }
    for (int k = 0; k < 2; k++) if (next[k]) Shared::queue(s_, k);
    return true;
}

void LaterLoads::drop() {
    std::lock_guard<std::mutex> lk(s_->lock);
    s_->place++;
    s_->want[0].clear();
    s_->asked[0].clear();
    for (auto it = s_->loaded.begin(); it != s_->loaded.end();) {
        if (it->kept) { ++it; continue; }
        s_->bytes -= it->bytes;
        it = s_->loaded.erase(it);
    }
}

void LaterLoads::look_at(std::vector<std::string> scenes) {
    const std::shared_ptr<Shared> s = s_;
    read_ahead_job(*s->res, [s, scenes = std::move(scenes)] {
        PropCache props(*s->res);
        props.use_own_generation();   // (the game's remembered answers are not its business)
        std::set<std::string> models, pictures;
        for (const std::string &n : scenes) names_of(*s->res, props, n, models, pictures, 0);
        std::lock_guard<std::mutex> lk(s->lock);
        s->models = std::move(models);
        s->pictures = std::move(pictures);
        s->looked = true;
    }, true);
}

bool LaterLoads::named(std::set<std::string> &models, std::set<std::string> &pictures) {
    std::lock_guard<std::mutex> lk(s_->lock);
    if (!s_->looked) return false;
    s_->looked = false;
    models.swap(s_->models);
    pictures.swap(s_->pictures);
    return true;
}

bool LaterLoads::waiting() const {
    std::lock_guard<std::mutex> lk(s_->lock);
    return s_->queued[0] || s_->queued[1] || !s_->loaded.empty();
}

}  // namespace tt
