// Scenes and agents at run time (iPad GameEngine/Scene.cpp, Agent.cpp).
//
// A Scene is opened from a .scene file: Scene::Initialize (0x32769c) creates the scene's own
// agent (the AgentInfo named like the scene) and then one Agent per AgentInfo
// (CreateAgentFromAgentInfo 0x3239d8, skipping "Scene: Transient" ones). An agent's properties are
// a run-time PropertySet whose parent is the AgentInfo's PropertySet from the scene file (which
// in turn has the .prop files as parents). Agent names are global (Agent::FindAgent).
//
// Opening is deferred: SceneOpen / SceneAdd record a request; update() (Scene::UpdateScenes
// 0x327ca4) does the work at the start of a frame.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "math/vec.h"
#include "props/property_set.h"
#include "scene/walkboxes.h"
#include "anim/keyframed.h"

namespace tt {

struct ChoreData;   // (below; Agent caches a pointer to its idle's)

class ResourceSystem;
class ScriptManager;
class Scene;

struct Agent;

// A camera (Camera.cpp): made for agents whose properties have module_camera.prop as a parent
// (Camera::OnSetupAgent 0x8d2a8); settings from the keys Camera::SetAgent reads.
struct Camera {
    Agent *agent = nullptr;
    float fov = 60;                   // "Field of View": degrees, for a 4:3 picture (GetAdjustedFOV)
    float near_clip = 0.01f, far_clip = 350;
    // its own values (the agent's keys, CameraSetFOV): fov / near / far go back to them each frame
    // before chores and animations key them - a chore's keyed view lasts only while the chore plays
    float base_fov = 60, base_near = 0.01f, base_far = 350;
};

// A navigation camera (NavCam.cpp): placed by a chore whose time follows a target agent.
struct NavCam {
    int mode = 4;                     // "NavCam - Mode" (EnumMode)
    std::string target;               // "NavCam - Target Agent"
    std::string target_node;          // "NavCam - Target Agent Node" (the ship: LookHere, Guybrush's look-at node)
    Vec3 offset;                      // "NavCam - Target Offset"
    float dampen = 3;                 // "NavCam - Dampen"
    float time = 0;                   // "NavCam - Animation Time": the time on the chore
    std::string chore;                // "NavCam - Animation" (AnimOrChore: its chore)
    bool always_active = false;       // "NavCam - Always Active" (NavCam+0xa4, SetAlwaysActive 0x4154c0)
    bool reset_on_activate = false;   // "NavCam - Reset On Activate" (+0xa5)
    bool started = false;
    std::string dyn_ref;              // "NavCam - Dynamic Conversation Reference Agent" (mode 8)
    float dyn_distance = 5;           // "NavCam - Dynamic Conversation Distance"
    Vec3 home;                        // "NavCam - Home Position" (0: where the camera stands)
    // update_navcams: its track in the chore, found once per chore name (it was looked up and the
    // names lower-cased every frame)
    std::string track_chore;
    const struct ChoreData *track_data = nullptr;
    const void *track = nullptr;      // (const TransformKeys *)
    float track_length = 0;
};

struct Agent {
    std::string name;
    Scene *scene = nullptr;
    PropertySet *props = nullptr;     // run-time properties (parent: the scene's AgentInfo set)
    PropertySet *scene_props = nullptr;
    uint32_t made = 0;                // which one of all agents made so far: see-through parts are drawn in this order
    bool hidden = false;
    bool selectable = true;   // only for TOMI_SELECTABLE_FLAG=1 and saves made before 2026-12-22: see set_game_selectable
    std::vector<uint64_t> hidden_textures;   // textures an animation keys invisible (CRC64 of the lower-case name, sorted)
    // "Render Axis Scale" keyed by an animation (chore_play.cpp): since when (World::updates), and its own before that
    bool sized = false;
    uint32_t sized_at = 0;
    Vec3 own_size{1, 1, 1};
    bool select_ae = false;           // RenderSetAgentSelectableAE: kept bright under the selection dim
    // its node (Node.cpp): transform relative to the parent's node; global = local * parent
    // (Node::CalcGlobalPosAndQuat 0x8e870). Starts at the scene's "Scene: Start Position" /
    // "Scene: Start Quaterion", attached as "Scene: Attached" / "Scene: Attach Agent" say.
    Transform local;
    Agent *parent = nullptr;
    std::vector<Agent *> children;
    std::unique_ptr<Camera> camera;   // when it is a camera
    std::unique_ptr<struct NavCam> navcam;   // navigation cameras (module_nav_cam.prop)
    // "Scene: Attach Node": attached to this bone (Symbol CRC) of the parent's skeleton, not to the
    // parent itself (Elaine's rope rides her root joint); drawn at the bone's current pose
    uint64_t attach_node = 0;
    // where that bone stood in the parent's frame in the last picture (the poses are made for the drawing:
    // Renderer::note_bones, WorldMirror::sync), for the scripts: world_transform_on_bone
    Transform bone_at;
    uint64_t bone_node = 0;              // (the bone it is of ...
    const Agent *bone_parent = nullptr;  // ... and whose)
    // an ended chore's animation still placing the agent (World::update): the node value an attached
    // agent took (chore_play.cpp, TOMI_NO_ATTACHED_NODE) stays after a chore that leaves it attached -
    // the real game's pirate rope is back up the rigging after cs_breakBottle's closing
    // AgentRestore (oracle ropebottle2.txt). Until another chore places it. (Not renderer-read.)
    bool node_held = false;
    const void *node_by = nullptr;   // the controller whose node value it took last
    Transform node_held_local;
    std::vector<std::string> trigger_inside;  // triggers (module_trigger.prop): agents now inside
    // the walk animator's idle: the chore "Walk Animation - Idle" names, looping on its own clock
    // that starts at 0 whenever the idle changes (the real game: LeChuckDemon's
    // adv_demo_lechuckvoodoomonkeysfaceguybrush starts at 0 the frame the opening ends)
    std::string idle_chore;   // lower case; empty: none
    std::string idle_src, idle_src_lower;      // apply_idles' cache: the idle key's chore name as last read,
    const ChoreData *idle_src_data = nullptr;  // lower-cased, and its data (looked up again only on a change)
    float idle_time = 0;
    float idle_speed = 1;        // the idle's speed, picked in "Idle Scale Range" when it starts (WalkAnimator::SetIdleAnimation)
    // apply_idles: the agent's "Walk Animation - Idle" key as last found (kept while the property
    // sets' structure is unchanged - values change in place), and whether it ever got an idle controller
    const PropertySet::Key *idle_key = nullptr;
    KeyMark idle_mark;                           // (also the set it was found from: an agent's set may be replaced)
    const PropertySet::Key *vis_key = nullptr;   // World::advance's visibility pass: "Runtime: Visible", the same way
    KeyMark vis_mark;
    bool idle_slot = false;
    bool idle_stopped = false;   // hidden: the idle is stopped; shown again it starts over (WalkAnimator::SetHidden 0x27152c)
    // the walk animator's two other idles, over the first (chore_play.cpp side_idles): "Walk Animation - Idle Face", "- Eyes"
    struct SideIdle { std::string file; int controller = 0; } side[2];
    float walk_over_face = 0;   // how far a walk that switches "Idle Face" off is faded in: the second idle has the rest
    // where ended animations left its bones (anim/mixer.h; made by World::hold_ended; null: nowhere but at their rest)
    std::shared_ptr<const struct HeldPose> held_pose;
    const PropertySet::Key *side_key[2] = {nullptr, nullptr};   // (found with idle_key)
    // RenderObject_Mesh texture overrides (ShaderOverrideTexture / ShaderOverrideAllTextures):
    // a mesh texture name -> the texture drawn instead; `all`: every texture (lower case)
    std::map<std::string, std::string> texture_overrides;
    std::string texture_override_all;
    // walking (PathMover.cpp): the path corners, how far along, the controller that stands for
    // the walk (PathAgentTo returns it; it stops on arrival)
    struct Mover {
        std::vector<Vec3> path;
        float along = 0, length = 0, speed_scale = 1;
        int controller = 0;
        bool active = false;
    } mover;
    Agent *mirror = nullptr;   // the drawing's copy of this agent (scene/world_mirror.h)
    uint32_t mark_at = 0;      // (that copy's place in its scene's `marks`)
};

// node.cpp
Transform world_transform(const Agent *a);
Transform world_transform_on_bone(const Agent *a);         // (what hangs on a bone: at that bone, as last drawn)
Transform pick_transform(const Agent *a);                  // (that, for clicks and screen positions)
void set_world_position(Agent *a, const Vec3 &p);          // Node::SetWorldPosition 0x8e9bc
void set_world_rotation(Agent *a, const Quat &q);          // Node::SetWorldQuaternion 0x3215a0
void attach(Agent *child, Agent *parent, bool keep_world); // Node::AttachTo 0x320f10 (nullptr: detach)
void set_agent_hidden(Agent *a, bool hide);   // node.cpp: flag + "Runtime: Visible" + scene
class World;
bool game_selectable(World &w, Agent *a);     // selection.cpp: may the player click it ("Game Selectable")
void set_game_selectable(Agent *a, bool on);
// Camera::WorldPosToViewportPos 0x8a900: x, y in 0..1 of the viewport, z the depth
Vec3 world_to_viewport(const Camera &c, const Vec3 &p, int vp_w, int vp_h);
// Camera::Visible(BoundingBox, Transform): any part of the box inside the view frustum
bool box_visible(const Camera &c, const Vec3 &mn, const Vec3 &mx, const Transform &t, int vp_w, int vp_h);
// box_visible for a single point already in the camera's frame: the frustum's half-angle tangents
// once (frustum_tangents), then a test per point - the same arithmetic as box_visible's
void frustum_tangents(const Camera &c, int vp_w, int vp_h, float &th, float &tv);
inline bool point_in_frustum(const Camera &c, const Vec3 &v, float th, float tv) {
    return !(v.z < c.near_clip) && !(v.z > c.far_clip) && !(v.x > th * v.z) && !(v.x < -th * v.z) && !(v.y > tv * v.z) &&
           !(v.y < -tv * v.z);
}

class Scene {
public:
    std::string name;                 // "adv_flotsamjungleday.scene"
    // the name in lower case (made on first use; chores compare it every frame)
    const std::string &name_lower() const;
    mutable std::string name_lower_;
    std::string own_name;             // what its file calls it (mName: SceneGetActiveSceneNames)
    uint32_t number = 0;              // which opening made it (its copy has the same): a new scene can get a closed one's memory
    std::vector<std::unique_ptr<Agent>> agents;
    Agent *scene_agent = nullptr;     // the agent named like the scene
    int priority = 0;
    bool hidden = false;
    // the view camera: the front of the camera layer's list (Scene::GetViewCamera 0x3247dc)
    std::vector<Camera *> cameras;
    // the view camera: the camera layer of the newest playing chore that names one (its scene
    // agent's "Active Camera", Scene::CreateCameraLayer from ChoreAgentInst::SetAgent 0x20bcec),
    // else the top of the camera stack
    Camera *view_camera() const {
        if (!chore_cameras.empty()) return chore_cameras.back();
        return cameras.empty() ? nullptr : cameras.front();
    }
    std::vector<Camera *> chore_cameras;   // rebuilt every frame by the playing chores
    // A location's first frames (SceneOpen): not drawn until a chore names a camera or `fresh`
    // runs out (World::advance). In the real game the new game's opening scene shows black until
    // the opening dialog's chore puts up its camera (oracle newgamestart2.txt: no camera, then
    // cam_cutsceneChore two frames after SceneOpen); the port drew the deck for a frame from a
    // nav camera ("Camera Push" in the scene's data), Guybrush still in T-pose - a second or more
    // on the Vita, where those loading frames are slow.
    int fresh = 0;
    bool drawable() const { return !hidden && view_camera() && !(fresh > 0 && chore_cameras.empty()); }
    std::vector<std::string> camera_callbacks;   // SceneAddOnCameraChangeCallback: global function names
    std::string callback_camera;      // the view camera the callbacks were last told about
    std::string walkboxes;            // the scene agent's "Walk Boxes" (SceneSetWalkBoxes changes it)
    Scene *mirror = nullptr;          // the drawing's copy of this scene (scene/world_mirror.h)
    // In that copy only (WorldMirror::sync), one per agent: the last sync that changed what the drawing reads of it - `look`: shown or
    // hidden, its size, opacity, layer ..., or its `dress`: its models and their pictures; `place`: where it stands, by itself or with
    // what it hangs on; `light`: how it shines. What the drawing worked out for an agent holds while these stay (render/renderer.cpp,
    // "the kept list"). dressed: the last sync that changed any agent's dress (or gave it another property set)
    struct AgentMark { uint32_t look = 0, dress = 0, place = 0, light = 0; };
    std::vector<AgentMark> marks;
    uint32_t dressed = 0;
    bool marks_behind = true;         // (not drawn at the last sync: its agents were not compared)
};

// A texture's transform this frame (TextureInstance Xlate / Scale / Rotate / Shear / Alpha)
struct TexXform {
    float xlate[2] = {0, 0}, scale[2] = {1, 1}, scale_origin[2] = {0, 0};
    float shear[2] = {0, 0}, shear_origin[2] = {0, 0}, rotate = 0, rotate_origin[2] = {0, 0};
    float alpha = 1;
    // the texture drawn in its place (a KeyframedValue<String> of type 0x16, stepped): the opening's
    // logo card turns from LucasArts' logo to Telltale's at 16.25 s this way; empty: itself
    std::string replace;
    // uv' = m (2 x 2, column major: m[0] m[1] first column) x uv + o
    void matrix(float m[4], float o[2]) const;
};

// A playback controller (PlaybackController.cpp), for now only its clock.
// What a chore does at run time so far: per chore agent, the "blocking" transform track of its
// resources' control animations (KeyframedValue<Transform>: where the agent stands, over chore
// time). Skeleton animation of the resources comes later.
struct ChoreData {
    float length = 0;
    // contribution: the resource's "contribution" keys (empty: 1) - the opening's fx_rain_parent
    // blocking fades 1 -> 0 by 40.44 s, then the prologue's placement (at the camera) rules
    struct Track { std::string agent; TransformKeys keys; FloatKeys contribution; };
    std::vector<Track> tracks;
    // Texture resources (mhObject a .d3dtx): keyed values of the texture's transform
    // (RenderObject_Mesh::AddAnimatedTextureValue: the value's type in the top byte of its flags,
    // 0x11 translate U, 0x12 V, 0x13 scale U, 0x14 V, 0x15 rotate (degrees), 0x16 alpha,
    // 0x18 / 0x19 shear U / V, 0x1a / 0x1b shear origin, 0x1c / 0x1d rotate origin,
    // 0x1e / 0x1f scale origin) - the opening's rain scrolls and tiles fx_rain.d3dtx this way
    struct TexTrack {
        std::string texture; int type = 0; FloatKeys keys;
        std::vector<std::string> agents;   // the chore agents the resource belongs to (lower case; mAgents' mResources)
        std::vector<std::pair<float, std::string>> names;   // a String track (texture swap), lower case
    };
    std::vector<TexTrack> tex;
    // ChoreAgent::Attachment (mAttachment, mbDoAttach set): while the chore plays the agent is
    // attached to another agent (ChoreAgentInst::PlaybackActivated 0x20beac)
    struct Attach {
        std::string agent, to, node;    // node: a skeleton bone of `to` (Agent::attach_node)
        Transform at;                   // mAttachPos / mAttachQuat when the world position is not kept
        bool keep_world = false, leave = false;
        // from a nested chore (a resource of this one): active only while the time is inside the
        // resource's blocks [t0, t1]; t1 < 0: for the whole chore (its own attachments)
        float t0 = 0, t1 = -1;
    };
    std::vector<Attach> attachments;
    // Agent resources (ChoreResource mbIsAgentResource): keyed values of the agent's properties
    // (KeyframedValue<bool / float / String / ...> named by the property key), in chore seconds.
    struct PropTrack {
        std::string agent;
        std::string agent_lower;    // (compared every frame: made once)
        uint64_t agent_crc = 0;     // crc64(agent): find_agent without hashing the name each frame
        uint64_t key = 0;
        bool is_float = false;
        bool is_color = false;                              // a KeyframedValue<Color> (keys' r g b a)
        FloatKeys fkeys;                                    // floats (interpolated)
        std::vector<FloatKeys> comp;                        // a colour's or a Vector3's numbers, each keyed (more than one key)
        std::vector<std::pair<float, MetaValue>> keys;      // others (held from each key)
        float first() const { return is_float ? (fkeys.empty() ? 0 : fkeys.front().time) : (keys.empty() ? 0 : keys.front().first); }
    };
    std::vector<PropTrack> props;
    mutable std::vector<uint64_t> prop_hashes;   // apply_chore_props: (key, agent) of props, sorted (made on first use)
};
std::unique_ptr<ChoreData> make_chore_data(const MetaValue &v, const std::string &key,
                                           const std::function<const ChoreData *(const std::string &)> &chore_data);   // chore_play.cpp

struct ChorePlan;   // chore_play.cpp: what a playing chore names, resolved once (agents, nested chores)
struct Controller {
    int id = 0;                        // (an agent's idle, World::idle_controllers: below 0, and find_controller does not find it)
    const ChoreData *data = nullptr;   // when it plays a chore whose blocking it applies
    bool activated = false;            // its chore's attachments are made (chore_activation)
    std::vector<char> nested_on;       // per windowed (nested) attachment: made now
    std::vector<std::pair<Agent *, uint64_t>> nested_prev;   // the parent / node it had before
    std::string chore;
    std::string agent;                 // PlayAnimation: the agent the .anm plays on (lower case)
    Agent *owner = nullptr;            // the agent the chore's "default" agent stands for (an idle's owner)
    std::string on;                    // ... its name, lower case (play_on): the drawing's copy of the world has the name only
    void play_on(Agent *a);
    const void *anims = nullptr;       // the renderer's parsed chore (anim/mixer.h ChoreAnims), once
    const void *looks = nullptr;       // ... and its look-ats (anim/lookat.h chore_lookat_paths)
    bool anims_tried = false;
    const void *sounds = nullptr;      // the sound system's sounds of the chore (SoundSystem::chore_sounds), once
    int priority = 0;                  // keyed properties: of several controllers keying the same
                                       // agent property, the highest priority wins (style idles: 1000)
    // animation: how it stacks among an agent's controllers (anim/mixer.h AnimLayer::rank; equal
    // ranks by start order, later on top): 0 chores, -1 style idles (and PlayAnimation loops),
    // -2 dialog background chores,
    // -3 the walk animator's idle, -4 a style idle on its way out over the keep-alive that takes its place
    // (just above -1: scene/style.cpp), -5 the walk animator's "Eyes" (over its walk, under every chore:
    // chore_play.cpp side_idles). In the real game a cutscene's chore owns the body over these
    // (LeChuck's idles do not move him in the opening's close-ups, whatever their priority), and
    // the mood idle over the background chore's plain idle (Guybrush's hands in the deck shot).
    // -6: a trigger's chore, see script_priority.
    int anim_rank = 0;
    int mix_priority = 0;              // the priority a script gave it, over its resources' (AnimLayer::base)
    void script_priority(int p);       // ChorePlay(chore, p), PlayAnimation(agent, animation, p): api_chore.cpp
    std::shared_ptr<ChorePlan> plan;   // made on first use, again when agents come or go (World::agent_gen)
    float length = 0, time = 0, speed = 1;
    bool playing = true, paused = false, looping = false;
    float done_for = 0;                // seconds since it stopped (World::drop_finished)
    float contribution = 1;    // PlaybackController +0x1c: how much it counts (animation, sound volume)
    // the sound kind (PlaybackController flags; Sound::ConfigureChannel picks the channel group):
    // ControllerSetVoice 0x2000, ControllerSetMusic 0x10000, ControllerSetAmbient 0x80000;
    // and ControllerDisableTimeSync 0x8000 (its own clock: never moved to the game's), ControllerDrift
    // 0x40000 (it goes on when the location changes)
    uint32_t sound_flags = 0;
    // a sound the scripts started (luaSoundPlay): it ends when a location change makes the Lua state anew,
    // unless it drifts (World::end_script_sounds)
    bool script_sound = false;
    // World::hold_ended: not looked at yet; it played at the end of the last update; its end is seen to in `after` updates; it was
    enum : char { kNew, kPlayed, kLater, kOver } looked = kNew;
    char after = 0;
    // PlaybackController::FadeTo (0x336d04) / Advance (0x3376b4): contribution from -> to over
    // `fade_time` seconds, linear (style 0) or eased (1); then stop (FadeOut) or pause
    struct Fade {
        bool on = false, stop = false, pause = false;
        float from = 0, to = 0, time = 0, elapsed = 0;
        int style = 0;
    } fade;
    void fade_to(float time, float from, float to, bool pause_at_end, int style);
};

class World {
public:
    World(ResourceSystem &res, PropCache &props) : res_(res), props_(props) {}

    ResourceSystem &resources() { return res_; }
    // GameEngine::GetPreferences: "prefs.prop", whose parents are every prefs_*.prop of the
    // game (GameEngine::CreatePreferences 0xd6d78; the user's saved prefs.prop is not read yet)
    PropertySet *preferences();
    PropCache &props() { return props_; }

    // SceneOpen: close every scene, then open `scene` and run `script` (a Lua call as text)
    void stop_old_chores();                                    // (at a location change)
    void end_script_sounds();                                  // (when the Lua state is made anew)
    void request_open(const std::string &scene, const std::string &script);
    void request_add(const std::string &scene, const std::string &script);
    void request_remove(const std::string &scene);
    // Scene::UpdateScenes: processes the requests. Needs the script manager for the callbacks.
    void update(ScriptManager &sm);

    // chores: plays one (a new controller); length from the .chore header (0 if unreadable)
    Controller *play_chore(const std::string &chore);
    // an idle of an agent's as a controller of its own, looping, before all the others: what it keys gives way to every
    // chore's (chore_play.cpp side_idles). A .chore or an .anm
    Controller *play_idle(const std::string &file, Agent *a);
    Controller *find_controller(int id);
    Controller *find_controller(const std::string &name);   // ControllerFind: by its resource name
    Controller *play_silent(const std::string &name);         // a controller that is done at once
    // LuaHelperPlaySound 0x3a2dbc: a playing controller of the sound's length, named after it
    Controller *play_sound(const std::string &name, float length);
    float chore_length(const std::string &chore);
    const std::vector<std::unique_ptr<Controller>> &controllers() const { return controllers_; }
    // Controllers stopped for more than 2 s go (the real engine frees a finished controller; the port
    // kept them all: Guybrush's pox-hand effect starts a chore about every 0.1 s, and on the beach
    // the list grew by ~18 a second - the chapter card at 10 fps and slower). Returns the removed
    // ones' addresses (already freed: to compare only) for the scripts to forget.
    // TOMI_KEEP_CONTROLLERS=1: all kept, as before
    std::vector<const void *> drop_finished(float dt);
    const ChoreData *chore_data(const std::string &chore);   // full parse, cached; nullptr if unreadable
    // whether a playing chore keys the agent's "Runtime: Visible" (the scene read-ahead takes such
    // hidden agents too: a shot will show them)
    bool chore_shows(const std::string &agent_lower);
    // all those agents; `from` is another number whenever other chores play
    const std::set<std::string> &chores_show(size_t &from) { chore_shows(std::string()); from = chore_shown_from_; return chore_shown_; }
    uint32_t opened = 0;   // how many scenes have been opened so far
    // the pictures that the playing chores put in place of others (lower case); `from` as above
    const std::set<std::string> &chores_swap(size_t &from) { chore_shows(std::string()); from = chore_shown_from_; return chore_swaps_; }
    // the chore read ahead into the caches its first play would fill (chore_data, its animations
    // and nested chores, look-ats): no archive reads then. Returns the clips read.
    int preload_chore(const std::string &chore, int depth = 0);
    void advance(float dt);                    // controllers' clocks; finished ones stop
    float idle_clock = 0;                      // the game clock agents' idle chores loop on
    uint32_t updates = 0;                      // advance() calls so far (Agent::sized_at)
    uint32_t controller_moves = 0;             // how often one came, went or changed its place among them (chore_play.cpp keyed_controllers)
    // RenderSetSelectDimAmountAE (the PC's 0x90f4ec): > 0 darkens the picture but the select_ae agents
    // (fx_dimselection; selectiondimmer.lua while the hotspot key is held)
    float select_dim = 0;
    // CursorSet: the cursor's look (script/api_misc.cpp) - texture "" for the plain pointer
    std::string cursor_tex;
    float cursor_rgba[4] = {1, 1, 1, 1};
    float cursor_off[2] = {0, 0};
    float cursor_size = 0;
    bool cursor_hidden = false;   // CursorHide: the scripts hide it while a scene plays by itself
    // the chores' placements of this frame (blocking), put back after the script threads: in the real
    // game a chore's placement wins over a script's write in the same frame (the prologue's thread
    // sets fx_rain_parent's world rotation to 0 every frame; the deck's storm idle places it, and its
    // draw has the idle's rotation). Not read by the renderer.
    struct BlockedPose { uint64_t crc; Agent *a; Transform local; Vec3 pos; Quat rot; float total; };   // local: as written; pos / rot / total: the blocking's weighted sum
    std::vector<BlockedPose> blocked_poses;
    std::vector<Agent *> script_moved;          // agents the scripts' AgentSet(World)Pos / Rot moved this frame
    std::map<const Agent *, std::unique_ptr<Controller>> idle_controllers;   // agents' idle chores (apply_idles)
    std::vector<std::unique_ptr<Controller>> retired_idles;   // ended idle controllers (scripts may still hold them)
    // At the end of each update: what the animations that ended in it leave on the bones that nothing plays on any more
    // (anim/mixer.h, HeldPose; held_pose.cpp). ended_idles: the idles among them - whose, which one, and where it was
    void hold_ended();
    struct EndedIdle { std::string agent, chore; uint32_t made; float time; };
    std::vector<EndedIdle> ended_idles;
    std::vector<std::pair<uint64_t, uint32_t>> held_agents;   // who has a held_pose (by the name's CRC64, and Agent::made)
    uint32_t held_look = 0;                                   // (and who of them was looked at last)
    std::map<std::string, TexXform> tex_xforms;   // by texture name (lower case), set each frame by chores
    uint32_t tex_xform_names = 0;                 // (the drawing's copy: moves when names come or go there)

    // AgentCreate: a new agent in a scene at run time; its properties' parent is `props`
    // (may be null). nullptr if the name is taken.
    Agent *create_agent(Scene *s, const std::string &name, PropertySet *props);
    Scene *bottom_scene();                     // Scene::GetBottomScene: the first opened
    // an animation (.anm) as a controller over its mLength
    Controller *play_animation(const std::string &anm);

    // Agent::SetupNewAgents: the engine's own setup of new agents (cameras, attachments);
    // the script callbacks follow (ScriptManager::setup_new_agents)
    void setup_agents(const std::vector<Agent *> &agents);
    std::vector<Agent *> take_new_agents() { std::vector<Agent *> v; v.swap(new_agents_); return v; }
    // walking: the walk boxes by file name (loaded on first use); an agent's own ("Walk Animator -
    // Walk Boxes") or else its scene's
    WalkBoxes *walkboxes(const std::string &name);
    WalkBoxes *walkboxes_for(Agent *a);
    const std::map<std::string, std::unique_ptr<WalkBoxes>> &floors() const { return walkboxes_; }   // (read so far, for tests)
    // PathAgentTo: a path from the agent to `goal` on its walk boxes; the controller, or nullptr
    // without walk boxes or path
    Controller *path_agent_to(Agent *a, const Vec3 &goal);
    void stop_pathing(Agent *a);
    // until characters walk with their animation: metres per second (approximate)
    float walk_speed = 1.2f;      // when an agent's walk animation gives none
    float agent_walk_speed(Agent *a);    // walking.cpp
    bool agent_has_path_to(Agent *a);    // under module_path_to.prop (PathTo object data)
    float agent_walk_radius(Agent *a);   // its "Walk Radius", 0 without PathTo

    // the logical viewport (the iPad's 1024 x 768 until the renderer sets its own)
    int viewport_w = 1024, viewport_h = 768;

    // SaveLoadManager::Update for a new game: every scene, controller and pending request goes
    void reset();

    Scene *find_scene(const std::string &name);
    Agent *find_agent(const std::string &name);
    Agent *find_agent(uint64_t crc);
    uint64_t agent_gen() const { return agent_gen_; }
    const std::vector<std::unique_ptr<Scene>> &scenes() const { return scenes_; }

private:
    friend class WorldMirror;
    Scene *open(const std::string &name);      // load + Initialize
    void close(Scene *s);
    Agent *create_agent(Scene *s, const MetaValue &info);
    // an agent from an AgentInfo's parts: its own scene properties (may be null) and the set it
    // inherits from a referenced scene's AgentInfo of the same name ("": none)
    Agent *create_agent_info(Scene *s, const std::string &name, const MetaValue *scene_props,
                             const std::string &ref_parent);
    // referenced scenes (Scene::CreateReferencedAgents / BuildDeepReferenceAgentParents): their
    // files parsed once, and the property set of one of their AgentInfos, chained deeper
    // a parsed scene file with its AgentInfos by name (lower case): `first` and `last` of a name (they differ where a file
    // has it twice). Kept: referenced scenes, and the interface's, which open and close in play (scene_file's `keep`)
    struct SceneFile {
        MetaValue v;
        const MetaValue *agents = nullptr;   // mAgentList
        std::unordered_map<std::string, const MetaValue *> first, last;
    };
    std::shared_ptr<const SceneFile> scene_file(const std::string &name, bool keep);
    std::string ref_agent_props(const std::string &scene, const std::string &agent);
    void init_transform(Agent *a);
    void setup_navcam(Agent *a);

    ResourceSystem &res_;
    PropCache &props_;
    uint32_t agents_made_ = 0;
    uint64_t agent_gen_ = 1;   // bumped when agents or scenes come or go (chore plans hold agent pointers)
    std::vector<std::unique_ptr<Scene>> scenes_;
    std::map<uint64_t, Agent *> agents_;       // by name CRC64
    std::vector<Agent *> new_agents_;          // for Agent::SetupNewAgents
    PropertySet *prefs_ = nullptr;
    std::vector<std::unique_ptr<Controller>> controllers_;
    // find_controller(id): each id's place in controllers_, checked at every use (the list only
    // grows during play - finished controllers stay - and a search through it per lookup grew to
    // 73 ms a frame for the subtitles after ~20 min on the Vita); TOMI_CTL_SEARCH=1: searched
    std::unordered_map<int, size_t> ctl_index_;
    std::mutex ctl_index_lock_;
    std::map<std::string, std::unique_ptr<WalkBoxes>> walkboxes_;
    std::map<std::string, float> chore_lengths_;
    std::map<std::string, std::shared_ptr<const SceneFile>> scene_files_;   // (null: cannot be read)
    std::map<std::string, bool> ref_props_built_;
    std::map<std::string, std::unique_ptr<ChoreData>> chore_data_;
public:
    size_t chore_data_count() const { return chore_data_.size(); }   // (the memory report)
private:
    std::set<std::string> chore_shown_;   // (chore_shows: agents, lower case)
    std::set<std::string> chore_swaps_;   // (chores_swap)
    size_t chore_shown_from_ = 0;      // (a signature of the playing controllers it was made from)
    std::map<std::string, float> anim_speeds_;   // walk animation -> its "relativeNode" speed (<0: none)
    int next_controller_ = 1;
    std::string open_scene_, open_script_;
    std::vector<std::pair<std::string, std::string>> add_;
    std::vector<std::string> remove_;
};

}  // namespace tt
