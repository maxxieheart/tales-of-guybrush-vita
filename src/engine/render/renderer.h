// The scene renderer: draws a scene's agents from its view camera on the shared GL path
// (src/platform: gl_api.h shaders, gfx_gl.h textures; PC OpenGL / Vita vitaGL).
//
// What the original does (iPad RenderObject_Mesh::Render 0x229378, RenderTriangleSetFX 0x224ffc,
// GameRender::RenderScenePass 0x21aae0) and what is here:
//   - an agent is drawn when it has "D3D Mesh" / "D3D Mesh List" and is not hidden; its node's
//     world transform, scaled by "Render Axis Scale" x "Render Global Scale";
//   - every triangle set with its diffuse texture, its lightmap (mhLightMap /
//     mLightMapTextureIndex) when it has one, the vertex alpha, and the blend mode of mAlphaMode
//     (T3RenderStateBlock::SetBlendMode 0x3f221c: opaque, blend, alpha test, add, multiply);
//     opaque sets first, then the blended ones back to front;
//   - skinned meshes are posed on the CPU from the agent's skeleton ("Skeleton File"): the bones
//     of the animation that a playing chore gives the agent (anim/pose.h), else the rest pose;
//   - the camera: Camera::WorldPosToViewportPos's projection (scene/node.cpp: vertical fov =
//     "Field of View" / (4/3), the 4:3 1024 x 768 viewport), letterboxed into the window.
// Not here yet: the scene's lights (one fixed light for meshes without a lightmap), toon
// outlines, shadows, glow, texture animation / override maps, the after-effects passes,
// render layers and scene priorities beyond drawing in order.
#pragma once

#include <deque>
#include <cstdint>
#include <functional>
#include <map>
#include <unordered_map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "math/vec.h"
#include "scene/agent_pick.h"

namespace tt { class LipSyncSystem; class DepthOfField; class Glow; class HalfLayer; struct Controller; struct ChoreAnims; struct LookAtPath; struct PropertySetKey; }

namespace tt {

class World;
class Scene;
struct Camera;
bool pose_check_on();   // debug, TOMI_POSE_CHECK=1 (render/pose_check.cpp)
struct Agent;
struct MeshData;
struct SkeletonData;
struct TextureImage;
class LaterLoads;

class Renderer {
public:
    explicit Renderer(World &w);
    ~Renderer();

    // after the GL context exists; false if the shaders do not build
    bool init();
    // Draws `s` from its view camera into the back buffer (fb_w x fb_h pixels), clearing it first
    // when `clear`. false when the scene has no view camera.
    // a wait run once before the frame's first GPU work (the first drawn scene's gl_begin), or by
    // run_gpu_wait if no scene got that far (the Vita: glFinish for the last frame)
    void set_gpu_wait(std::function<void()> f) { gpu_wait_ = std::move(f); }
    void run_gpu_wait();
    static bool split_order();   // test switches: late-order.txt / late-sync.txt (renderer.cpp)
    bool draw_scene(Scene &s, int fb_w, int fb_h, bool clear = true);
    // After the scenes: the cursor's picture (World::cursor_*) while it is an inventory item's, at
    // (x, y) of the viewport (0 - 1, from the top left). Leaves the fixed-function 2D state set.
    void draw_cursor(int fb_w, int fb_h, float x, float y);

    // The clocks of the walk animators (set before drawing): the game's time in seconds (the idle
    // animations loop on it) and, per agent name, the forward walk's time and contribution
    // (scene/footsteps.h: WalkAnimator::Update). Without them characters stand in their idle's
    // first frame.
    struct WalkClock { float time = 0, contribution = 0; };
    void set_clocks(float seconds, const std::map<std::string, WalkClock> *walks) { clock_ = seconds; walks_ = walks; }
    // the speaking agents' mouth animations (dialog/lipsync.h), mixed over everything else
    void set_lipsync(const LipSyncSystem *ls) { lipsync_ = ls; }
    // depth of field in cut-scenes (render/dof.h, the port's own); on by default
    void set_depth_of_field(bool on) { dof_on_ = on; }
    // the text of a dialog resource's item, for text agents with "Text Dialog File" / "Text
    // Dialog Text Resource" (the program connects it to the dialog store: dialog_item_text)
    std::function<std::string(const std::string &dlg, const std::string &item)> text_lookup;
    // how far the subtitle a text agent shows has played, 0..1 (-1: none) - its pages follow it
    std::function<float(const std::string &agent)> text_progress;
    // what draw_texts will ask text_lookup (dialog file, item) and text_progress (agent names) for,
    // over the text agents of every scene to be drawn - the drawing's copy asks the live game at its sync
    // (scene/world_mirror.h), and the drawing then reads those answers
    void text_queries(std::vector<std::pair<std::string, std::string>> &items, std::vector<std::string> &agents);
    // run between init()'s shader compiles (the loading screen turns meanwhile)
    std::function<void()> init_tick;

    struct Stats { int agents = 0, meshes = 0, sets = 0, triangles = 0, skinned = 0, missing_textures = 0, texts = 0, culled = 0, palette_uploads = 0; };
    const Stats &stats() const { return stats_; }
    // (measurements: the names of the models and pictures that are loaded)
    void loaded(std::vector<std::string> &models, std::vector<std::string> &pictures) const {
        for (const auto &m : meshes_) if (m.second) models.push_back(m.first);
        for (const auto &t : textures_) if (t.second.id) pictures.push_back(t.first);
    }
    // agents drawn by the last draw_scene, with their meshes (for logs)
    const std::vector<std::string> &drawn() const { return drawn_; }
    bool keep_drawn_ = false;   // fill drawn() (a debug list: a string per drawn mesh, per frame)

    // checks: a bone's world position in the last drawn pose (bone_pose placed by the agent's
    // world transform); false if the agent has no such bone
    bool bone_world(Agent *a, uint64_t node, Vec3 &out);
    // an agent's world transform through every attachment up its parents, bones included ("Scene:
    // Attach Node": local . bone . parent's world) - world_transform leaves the bones out, so an
    // agent on an agent that hangs from a bone (the monkey's clouded eyes on the monkey on
    // LeChuck's wrist) was placed by the bone-less position
    Transform placed(Agent *a, int depth = 0);
    // this draw's placements and skeletons per agent (cleared at each draw_scene): ~40 ship parts
    // hang on bones of the ships' skeletons, and each placed() walked to the ship's own placement
    // and looked its skeleton up by name again (5.2 ms a frame on the Vita, run r19)
    std::unordered_map<const Agent *, Transform> placed_memo_;
    std::unordered_map<const Agent *, const SkeletonData *> skel_memo_;
    // bone_pose: per parent its finished pose this draw, or null for none (the ships have no
    // skinned mesh: each of their parts asked again, the long way, every frame)
    std::unordered_map<const Agent *, const std::vector<Transform> *> parent_pose_memo_;
    const SkeletonData *agent_skeleton(Agent *a);
    // per mesh and skeleton: each mesh bone's skeleton bone (-1: none), made once
    std::map<std::pair<const MeshData *, const SkeletonData *>, std::vector<int>> bone_maps_;
    const std::vector<int> &bone_map(const MeshData &d, const SkeletonData &skel);
    // a bone's move from its rest place to its posed one, in the agent's frame (a rigid part that
    // follows the bone: MeshData::Set::rigid_bone); false if the agent has no such bone
    bool bone_delta(Agent *a, uint64_t node, Transform &out);

    // the hidden scenes' meshes and textures read ahead too (the inventory, the examine view), one
    // scene at a time, a frame's budget each: opened the first time, the inventory loaded its 15
    // meshes and textures in one frame (387 ms on the PC; the Vita: 266 ms at game time 349.7 s)
    void preload_hidden(const std::vector<Scene *> &scenes);
    // Once a frame, before any scene is drawn: what the shown scenes still have to load (draw_scene did each one's
    // own at its start) and the hidden ones. On the Vita a picture goes over only while the graphics chip does not
    // draw (gfx_gl.c), so loading between two scenes' drawing would wait for the chip in the middle of the frame.
    // TOMI_PRELOAD_BETWEEN=1: as before.
    void preload_first(const std::vector<Scene *> &shown, const std::vector<Scene *> &hidden);
    // After a location change (the loading screen's end): the models and pictures that no agent of
    // `open` (every scene still open, hidden ones too) uses are freed, and the caches that point at
    // them cleared - they were kept for the whole run: the Vita ran out of memory at its
    // fourth location (2026-12-17, 113 of 128 MB of C heap, 23 MB of vitaGL's RAM left).
    // keep-loaded.txt in the data folder / TOMI_KEEP_LOADED=1: the old way (nothing freed).
    // Returns whether anything was freed.
    bool release_unused(const std::vector<Scene *> &open);
    // Scenes were opened or closed (`open`: those that are open now): what is remembered by the address of a scene or an agent is
    // forgotten, a new one may have a closed one's. To be called before release_unused then (which does it too when it freed something).
    void scenes_changed(const std::vector<Scene *> &open);
    // While the loading screen is up: every model and picture that these scenes' agents will need and
    // that is not loaded yet, read and unpacked by all the cores at once (render/load_many.h), before the
    // scenes' first picture - which loaded them one after another on the main thread before (14 - 16 s of
    // one frame on the Vita, play5 log). Cheap when there is nothing new. serial-load.txt in the
    // data folder / TOMI_SERIAL_LOAD=1: the old way.
    void load_ahead(const std::vector<Scene *> &scenes);
    // Once a frame, before the drawing: what the open scenes (all of them, hidden ones too) have that is hidden now and shown later, and
    // what keep() named: asked of the background thread, and what it has read taken over, a few milliseconds a frame - more
    // under the loading screen (render/later_loads.h)
    void load_later(const std::vector<Scene *> &open, bool loading);
    bool load_later_on();   // (not with load-when-shown.txt, nor without that thread)
    // What the agents of these scene files show, and these pictures, is loaded once, in the background after everything else, and stays
    // loaded whatever scenes are open: what the interface opens in play. Into main memory: the faster video memory is the places'
    void keep(std::vector<std::string> scenes, const std::vector<std::string> &pictures);
private:
    struct GpuMesh;
    // seq: how many pictures (models) the drawing had asked for before this one. The opaque parts are drawn in
    // that order, and of two at the same depth the first one wins - by GL name / address it changed with the
    // order things are loaded in (load_ahead reads them as they lie in the archive)
    struct GpuTexture { unsigned id = 0; bool alpha = false; unsigned seq = 0; };
    // draw_scene's list: a part's pictures; a part; what its draw call needs (renderer.cpp)
    struct TexPick;
    struct Item;
    struct Inst;
    // the same, kept from picture to picture for the agents that did not change (renderer.cpp, "the kept list")
    struct KeptPart;
    struct KeptMesh;
    struct KeptAgent;
    struct KeptScene;
    std::unordered_map<const Scene *, std::unique_ptr<KeptScene>> kept_;
    int pick_lights(KeptScene &ks, const KeptPart &p, const Vec3 &at);
    unsigned texture_seq_ = 0, mesh_seq_ = 0;
    GpuMesh *mesh(const std::string &name);
    const GpuTexture *texture(const std::string &name);
    // their second halves: a model / picture in memory to the GPU, and into the table under `key`
    GpuMesh *add_mesh(const std::string &key, std::unique_ptr<GpuMesh> m);
    const GpuTexture *add_texture(const std::string &key, TextureImage *img);   // null: missing
    bool shown_sometime(Agent *a);   // (preload_scene, load_ahead: worth loading before it is seen)
    bool hidden_now(Agent *a);
    bool preloaded_first_ = false;   // (preload_first is in use: draw_scene loads nothing ahead itself)
    std::vector<std::string> agent_meshes(Agent *a);
    // an agent's meshes, kept between frames while its "D3D Mesh" / "D3D Mesh List" keys stay the same
    // (they were a list of names lower-cased and looked up for every agent every frame)
    struct MeshListCache { const void *k1 = nullptr, *k2 = nullptr; std::vector<std::string> names; std::vector<GpuMesh *> meshes; };
    std::unordered_map<const Agent *, MeshListCache> mesh_lists_;
    const std::vector<GpuMesh *> &agent_gpu_meshes(Agent *a);
    // from a scene's first draw on: every visible agent's meshes and textures loaded ahead, a few
    // milliseconds' worth each frame, rather than all at the first shot that shows them
    void preload_scene(Scene &s);
    struct Preload { size_t next = 0, meshes = 0, textures = 0; uint64_t spent_us = 0; bool done = false; size_t ahead = 0; unsigned seen = 0; size_t later = 0; };   // ahead: how many agents load_ahead has seen; seen: at which of its calls last; later: how many load_later has asked for
    unsigned ahead_calls_ = 0;
    bool in_picture_ = false;                // a scene is being drawn (TOMI_LATE_LOAD_LOG: what is loaded only then)
    void preload_chores();
    std::unique_ptr<LaterLoads> later_;
    std::set<std::string> kept_models_, kept_pictures_;   // keep()'s, and the pictures those models name (lower case)
    std::vector<std::string> made_models_;   // the last small models of things that scripts made in play (load_ahead): they stay as well
    void keep_names(const std::set<std::string> &models, const std::set<std::string> &pictures);
    size_t swaps_from_ = 0;                  // (World::chores_swap's count when they were asked for)
    bool later_full_ = false;                // no room in the graphics memory: nothing more until the next location
    size_t later_models_ = 0, later_pictures_ = 0, later_late_ = 0, later_bytes_ = 0;   // (for the log: taken over; there already, read when they were shown)
    uint64_t later_us_ = 0;
    size_t chores_from_ = 0;                 // (World::chores_show's count when they were looked at)
    std::set<std::string> chores_seen_;
    std::deque<std::string> chores_wait_;    // the agents they show whose models and pictures are still to be looked at
    std::map<const Scene *, Preload> preloaded_;
    // an agent's draw-related keys (renderer.cpp kAgentKeyNames), found again only when a property
    // set's structure changed (PropertySet::generation) or the agent has another set; their values
    // are read each frame through these
    enum AgentKey { kRuntimeVisible, kCameraFacing, kAxisScale, kGlobalScale, kLayer, kDepthTest, kDepthWrite,
                    kConstAlpha, kCull, kTexOverrides, kSkeleton, kMesh, kMeshList, kLightingGroups, kShareSkeleton, k3DAlpha, kDepthWriteAlpha, kForceAsAlpha, kAgentKeyCount };
    struct AgentKeys { KeyMark mark; const PropertySetKey *k[kAgentKeyCount] = {}; };
    std::unordered_map<const Agent *, AgentKeys> agent_keys_;
    const PropertySetKey *akey(Agent *a, AgentKey which);
    // poses a skinned mesh: GPU-skinned meshes fill *palette (per mesh bone, TT_SKIN_BONES x 4
    // rotations then as many translations), others get their vertices skinned on the CPU
    void skin(GpuMesh &m, Agent *a, std::vector<float> *palette);
    // the scene's text agents (RenderObject_Text) over the picture: render/text.cpp
    // `only`: just these (a scene's layered texts, below); else every text but those drawn already (texts_done_)
    void draw_texts(Scene &s, Camera &cam, int vw, int vh, const std::vector<Agent *> *only = nullptr);
    // texts drawn among the scene's parts, by their layer ("Text World Space Z" ones; draw_scene)
    std::vector<std::pair<int, Agent *>> layered_texts_;
    std::vector<Agent *> texts_done_;
    // for draw_texts: the scene's own depth is in the framebuffer (its meshes drawn there, not into
    // the depth of field's target), and its camera's clip planes - "Text World Space Z" texts are
    // depth-tested against it
    bool text_depth_ok_ = false;
    float text_near_ = 0.01f, text_far_ = 1000.0f;
    bool init_text();
    // a scene's agents that can show text (a "Text Font" key somewhere in their properties), in the
    // scene's order - kept while its agents and the property sets' structure stay the same (every
    // agent was asked for two keys every frame, by draw_texts and by text_queries)
    std::unordered_map<const Scene *, AgentPick> text_agents_;
    const std::vector<Agent *> &text_agents(Scene &s);
    unsigned text_prog_ = 0, text_vbo_ = 0;
    int tu_mvp_ = -1, tu_tex_ = -1;
    std::map<const void *, std::vector<unsigned>> font_pages_;   // FontData -> GL textures

    World &w_;
    unsigned prog_ = 0;
    int u_mvp_ = -1, u_model_ = -1, u_light_ = -1, u_ambient_ = -1, u_tex_ = -1, u_lm_ = -1,
        u_use_lm_ = -1, u_alpha_ref_ = -1, u_lm_scale_ = -1, u_const_alpha_ = -1, u_flip_u_ = -1, u_lm_add_ = -1, u_tex_m_ = -1, u_tex_o_ = -1, u_scr_ = -1, u_skin_ = -1, u_bq_ = -1, u_bt_ = -1,
        u_lit_ = -1, u_light_clamp_ = -1, u_lm_bump_ = -1, u_bumplut_ = -1, u_bump_ = -1, u_bump_depth_ = -1, u_cam_pos_ = -1, u_cam_fwd_ = -1, u_dofp_ = -1, u_dof_out_ = -1, u_glow_out_ = -1, u_lamb_ = -1, u_shx_ = -1, u_shy_ = -1, u_shz_ = -1, u_lpos_ = -1, u_lcol_ = -1, u_latt_ = -1, u_env_ = -1, u_refl_ = -1, u_spec_ = -1, u_spec_col_ = -1, u_spec_map_ = -1, u_specmap_ = -1, u_vnd_ = -1;
    int skin_bones_ = 112;                        // the GPU palette (TT_SKIN_BONES; gpu-bones.txt)
    int small_bones_ = 16;                        // the small palette's (variants 6 - 8)
    bool gpu_skin_ = false;                       // TOMI_CPU_SKIN: skinning on the CPU (comparisons)
    bool skin_attribs_ = false;                   // the bone attributes are enabled
    std::vector<std::vector<float>> palettes_;    // this draw's bone palettes (per skinned item)
    unsigned pal_prog_[6] = {0, 0, 0, 0, 0, 0};    // programs and the palette each holds now (-1: none)
    int pal_last_[6] = {-1, -1, -1, -1, -1, -1};
    void build_agent_controllers();
    struct Light {
        int type = 1;                              // 0 directional, 1 point, 2 ambient
        Vec3 color{1, 1, 1}, pos{0, 0, 0}, dir{0, 0, 1};   // dir: forward axis
        float min_dist = 0, inv_range = 0, wrap_scale = 1, wrap_bias = 0, reach = 0;   // reach: "Light Max Distance"
        std::vector<uint64_t> groups;              // "Light Groups" (CRC64 of the names)
        bool on_lightmap = false;                  // "Dynamic on LightMap": also lights lightmapped parts (PC)
        std::string name;                          // (debug)
    };
    std::vector<Light> lights_;                    // this drawn scene's
public:
    // RenderUseLightsRadiusForDistances (_project.lua: true): the point lights' picking measures from
    // each light's radius (set_lights)
    bool light_radius_distances_ = true;
private:
    // per lighting group: its lights (indices into lights_, in their order, each once) - set_lights
    // and set_lights_pc walked every light of the scene (75 in the opening) for every light set
    std::unordered_map<uint64_t, std::vector<int>> lights_by_group_;
    // gather_lights: per scene its light agents (module_light.prop), and per light agent its keys -
    // kept while agents and the property sets' structure are unchanged (values are read each frame)
    struct LightAgentKeys {
        KeyMark mark;
        const PropertySetKey *on = nullptr, *type = nullptr, *color = nullptr, *intensity = nullptr, *dimmer = nullptr,
                             *min_d = nullptr, *max_d = nullptr, *wrap = nullptr, *groups = nullptr, *dyn_lm = nullptr;
        std::vector<std::string> group_names;   // "Light Groups" as last read, and their CRCs
        std::vector<uint64_t> group_crcs;
    };
    struct SceneLights {
        AgentPick pick;
        std::vector<std::pair<Agent *, LightAgentKeys>> agents;
        // from the last picture (a scene of the drawing's copy only: Scene::marks): per agent the marks it was read at and which light it
        // is (-1: turned off); and, while another scene has lights_ and lights_by_group_, this one's
        struct Seen { uint32_t light = 0, place = 0; int at = -1; };
        std::vector<Seen> seen;
        std::vector<Light> lights;
        std::unordered_map<uint64_t, std::vector<int>> by_group;
        uint32_t changes = 0;   // moves whenever something of a light is another
    };
    std::unordered_map<const Scene *, SceneLights> scene_lights_;
    SceneLights *lights_of_ = nullptr;   // whose lights lights_ and lights_by_group_ are
    void gather_lights(Scene &s);
    // "Render Lighting Groups" maps a part's diffuse texture (its name's CRC, with .d3dtx) to a
    // light group; unmapped parts keep their mesh lighting group ("default")
    // a part's lights as shader values (computed once per distinct light set a frame, uploaded
    // only when the set changes between draws)
    struct LightBlock { float amb[3], sx[3], sy[3], sz[3], pos[16], col[12], att[16]; float vnd = 0; };
    // own: the part's mAmbientColor, null for none
        float light_rank(const Light &l, const Vec3 &at, float size) const;
    bool set_lights(Agent *a, uint64_t group, uint64_t texture, const Vec3 &centre, float size, bool lightmapped, const Vec3 *own, LightBlock &out);
    // set_lights' scratch lists (kept: no allocation per call), and set_lights_pc's part that does
    // not depend on the object's place - the group's ambient sum and strongest directional light -
    // once per group and lightmapped-ness for this drawn scene (cleared by gather_lights)
    std::vector<std::pair<float, const Light *>> lt_pts_;
    std::vector<const Light *> lt_pl_;
    struct PcGroupBase { uint64_t group; bool lightmapped; Vec3 amb; const Light *dir; bool vnd; bool have_amb; };
    std::vector<PcGroupBase> pc_base_;
    PcGroupBase pc_group(uint64_t group, bool lightmapped);
    void pc_nearest(uint64_t group, const Vec3 &at, int &amb, int &dir) const;
    PcGroupBase pc_part(uint64_t group, bool lightmapped, int amb, int dir, bool dynamic) const;
    bool set_lights_pc(const PcGroupBase &base, const std::vector<std::pair<float, const Light *>> &pts, const Vec3 *own, LightBlock &out);
    std::function<void()> gpu_wait_;
    bool prep_phase_ = false;                 // a scene being prepared: no GPU work yet (gl_begin)
    std::vector<GpuMesh *> skin_uploads_;     // processor-skinned meshes to upload at gl_begin
    void upload_skinned(GpuMesh &m);
    void note_bones(Scene &s);
    // held: the block the current program has now (null: none that is known): only what differs is sent
    void upload_lights(const LightBlock &b, const LightBlock *held);
    // the scene shader's variants (renderer.cpp: 0 main, 1 no cutout, 2 plain; 3 - 5 the same without
    // the bone palette, for draws not skinned; 6 - 8 with a small palette, for meshes of few bones)
    // and their uniform locations (TT_UNIFORMS order); use_variant makes one current and its
    // locations the u_*_ ones
    struct Variant { unsigned id = 0; int loc[48] = {}; uint32_t picture = 0; };   // picture: the last one it has the values of (pictures_; 0: never used)
    Variant variants_[10];   // (9: plain with the cutout's discard, not skinned - renderer.cpp)
    int cur_variant_ = 0;
    uint32_t pictures_ = 0;                   // draw_scene's calls
    void use_variant(int v);
    // the parent's posed bone `node` in the parent's frame (its pose made if not yet this draw)
    bool bone_pose(Agent *parent, uint64_t node, Transform &out);
    // a playing controller that animates an agent; `on`: as the "default" of its chore (Controller::play_on)
    struct AgentCtl { const Controller *first; const ChoreAnims *second; bool on = false; };
    std::unordered_map<std::string, std::vector<AgentCtl>> agent_ctl_;
    // ... and the look-ats they turn its head and eyes with (anim/lookat.h)
    struct AgentLook { const Controller *ctl; const LookAtPath *path; };
    std::unordered_map<std::string, std::vector<AgentLook>> agent_look_;
    // per agent with an idle chore: whether that has anything for others, or look-ats (looked up once: every agent's, each
    // time a chore starts or ends)
    struct IdleMemo { std::string chore, own; const ChoreAnims *anims = nullptr; const std::vector<LookAtPath> *looks = nullptr; bool any = false; };
    std::unordered_map<const Agent *, IdleMemo> idle_memo_;
    uint64_t idle_memo_gen_ = 0;   // (World::agent_gen it was made for ...
    uint32_t idle_memo_cache_ = 0; // ... and g_cache_gen: resource.h)
    bool agent_ctl_built_ = false;
    std::deque<Controller> idle_ctls_;   // other agents' idle chores, as controllers (build_agent_controllers)
    std::vector<std::pair<const Agent *, const ChoreAnims *>> idle_owner_;   // per idle_ctls_ entry: its owner and chore (the clock)
    uint64_t agent_ctl_sig_ = 0;          // the playing controllers and agents' idles agent_ctl_ was built for
    bool agent_ctl_valid_ = false;
    std::map<const SkeletonData *, std::vector<Transform>> rest_poses_;              // per skeleton
    std::map<std::pair<Agent *, const SkeletonData *>, std::vector<Transform>> poses_;   // this draw's
    // debug, TOMI_POSE_CHECK (render/pose_check.cpp): the bones the meshes hang on, per skeleton
    std::map<const SkeletonData *, std::set<int>> pose_check_bones_;
    void pose_check(const Camera &cam, const Transform &ct, long frame, float time);
    unsigned white_ = 0;
    std::map<std::string, std::unique_ptr<GpuMesh>> meshes_;
    std::map<std::string, GpuTexture> textures_;
    float clock_ = 0;
    const std::map<std::string, WalkClock> *walks_ = nullptr;
    const LipSyncSystem *lipsync_ = nullptr;
    std::unique_ptr<DepthOfField> dof_;
    std::unique_ptr<Glow> glow_;
    std::unique_ptr<HalfLayer> half_;   // the rain at half size (rain-half.txt)
    bool dof_on_ = false;   // off by default: as modelled it blurs too much (the deck keeps 42 % of its detail)
    Stats stats_;
    std::vector<std::string> drawn_;
};

}  // namespace tt
