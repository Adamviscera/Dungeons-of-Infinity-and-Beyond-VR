// Shared VR state bridge between the OpenXR runtime (system/quest_xr.*),
// the 3D HD-2D renderer (view/hd_view.*, view/camera.*), and controller input.
// Kept dependency-free in core/ so all engine layers can inspect VR state without
// pulling in OpenXR or EGL headers.
#pragma once

#include <cstdint>

namespace beyond {

enum class VrCameraMode : int {
    kBehindLink = 0,   // Directly behind Link (centered, shoulder = 0)
    kFirstPerson = 1,  // First-person from Link's eyes (hero sprite hidden)
};

struct VrFov {
    float angle_left = -0.8f;   // radians (typically negative)
    float angle_right = 0.8f;   // radians (typically positive)
    float angle_up = 0.8f;      // radians (typically positive)
    float angle_down = -0.8f;   // radians (typically negative)
};

struct VrEyePose {
    // Raw eye position in meters in OpenXR LOCAL space.
    float pos_x = 0.0f;
    float pos_y = 0.0f;
    float pos_z = 0.0f;
    // Full 6DoF per-eye offset in meters relative to the recentered origin,
    // rotated into Hyrule world axes (+X east, +Y south, +Z up) and including true 3D IPD.
    float world_offset_x = 0.0f;
    float world_offset_y = 0.0f;
    float world_offset_z = 0.0f;
    // Euler angles in degrees derived from HMD orientation (after yaw recenter + snap turn).
    float yaw_deg = 0.0f;    // clockwise from north (matches TiltedCamera::Follow::turn)
    float pitch_deg = 0.0f;  // positive = looking down (matches TiltedCamera::Follow::down)
    float roll_deg = 0.0f;   // head tilt roll in degrees
    VrFov fov;
    uint32_t framebuffer = 0;
    int width = 0;
    int height = 0;
};

struct VrControllerInput {
    bool connected = false;
    // Bitmask matching GameMaker's 16 standard gamepad buttons (0..15):
    // 0: face1 (A/B), 1: face2 (B/A), 2: face3 (X), 3: face4 (Y),
    // 4: shoulderl (L/GripL), 5: shoulderr (R/GripR), 6: shoulderlb (ZL/TrigL), 7: shoulderrb (ZR/TrigR),
    // 8: select, 9: start (Left Menu), 10: stickl, 11: stickr,
    // 12: padu, 13: padd, 14: padl, 15: padr.
    uint32_t buttons = 0;
    float left_x = 0.0f;
    float left_y = 0.0f;
    float right_x = 0.0f;
    float right_y = 0.0f;
    float left_trigger = 0.0f;
    float right_trigger = 0.0f;
};

struct VrCallbacks {
    void* user = nullptr;
    // Acquire and bind the stereo eye swapchain FBO (eye = 0 left, 1 right).
    // Returns the GL framebuffer ID (0 if unavailable).
    uint32_t (*begin_eye)(void* user, int eye, int* out_width, int* out_height) = nullptr;
    void (*end_eye)(void* user, int eye) = nullptr;
    // Acquire and bind the 2D HUD / menu Quad Layer swapchain FBO.
    uint32_t (*begin_hud)(void* user, int* out_width, int* out_height) = nullptr;
    void (*end_hud)(void* user) = nullptr;
    // Trigger Touch Plus controller haptics (left/right amplitude 0..1, duration in seconds).
    void (*apply_haptics)(void* user, float left, float right, float seconds) = nullptr;
};

struct VrState {
    bool active = false;            // OpenXR session is running and focused
    bool frame_open = false;        // Currently inside xrBeginFrame..xrEndFrame
    bool should_render = false;     // xrWaitFrame returned shouldRender == XR_TRUE
    bool rendered_world = false;    // Set true by HdView when stereo 3D eyes were rendered this frame
    bool rendered_hud = false;      // Set true when HUD quad layer was drawn this frame

    VrCameraMode mode = VrCameraMode::kBehindLink;
    float snap_yaw_deg = 0.0f;      // Accumulated right-stick snap-turn yaw in degrees
    float base_yaw_deg = 0.0f;      // Recentered HMD yaw offset in degrees
    // Game units per meter for stereo IPD scaling (Link is ~16 game units tall ~ 1.6m -> ~10 units/m).
    float units_per_meter = 10.0f;

    VrEyePose eyes[2];
    VrControllerInput input;
    VrCallbacks callbacks;

    static VrState& get();
};

}  // namespace beyond
