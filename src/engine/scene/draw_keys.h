// The property keys of an agent that the drawing's list of parts goes by, in the order of Renderer::AgentKey (Renderer::akey looks
// them up by these names). The renderer keeps its list, and the scenes' lights, from picture to picture, and the drawing's copy of the
// game (WorldMirror) tells it which agents' keys got other values: a key that they read must be in here.
#pragma once

namespace tt {

inline constexpr const char *kDrawKeys[] = {
    "Runtime: Visible", "Camera Facing", "Render Axis Scale", "Render Global Scale", "Render Layer", "Render Depth Test",
    "Render Depth Write", "Render Constant Alpha", "Render Cull",
    // from here on: its models and their pictures
    "Render Texture Overrides", "Skeleton File", "D3D Mesh", "D3D Mesh List", "Render Lighting Groups", "Render Share Skeleton With Agent", "Render 3D Alpha", "Render Depth Write Alpha", "Render Force As Alpha"};
inline constexpr int kDrawDressKeys = 9;   // (the first of those)

// what a light is made of (Renderer::gather_lights)
inline constexpr const char *kLightKeys[] = {
    "Light Turned On", "Light Type", "Light Color", "Light Intensity", "Light Dimmer", "Light Min Distance", "Light Max Distance",
    "Light Wrap Around", "Light Groups", "Dynamic on LightMap"};

}  // namespace tt
