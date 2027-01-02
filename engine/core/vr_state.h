// Shared VR state bridge between the OpenXR runtime (system/quest_xr.*),
// the 3D HD-2D renderer (view/hd_view.*, view/camera.*), and controller/pointer input.
// Kept dependency-free in core/ so all engine layers can inspect VR state without
// pulling in OpenXR or EGL headers.
#pragma once

#include <cstdint>
#include <vector>

namespace beyond {

enum class VrCameraMode : int {
    kBehindLink = 0,   // Directly behind Link (centered, no shoulder offset)
    kFirstPerson = 1,  // First-person from Link's eyes (hero sprite hidden)
};

enum class VrHudMode : int {
    kHybrid = 0,      // Left-wrist diegetic HUD + lower-peripheral pulse on damage/pickups
    kWrist = 1,       // Left-wrist diegetic HUD only
    kPeripheral = 2,  // Always-on subtle lower-peripheral HUD
    kOff = 3,         // Gameplay HUD hidden (menus/dialogs/Game Over still shown)
};

struct VrSpritePixels {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
    uint32_t version = 0;
};

struct VrHandLighting {
    float amb_r = 0.30f, amb_g = 0.31f, amb_b = 0.36f;
    float key_r = 0.68f, key_g = 0.66f, key_b = 0.62f;
    float warm_r = 0.26f, warm_g = 0.17f, warm_b = 0.08f;
};

struct VrHudSprites {
    VrSpritePixels hearts[5];  // sHUD_Heart frames 0..4 (empty -> quarter -> half -> 3/4 -> full)
    VrSpritePixels rupee;      // sHUD_Icon_Rupees
    VrSpritePixels key;        // sHUD_Icon_Keys
    bool loaded = false;
};

enum class VrEquippedItem : int {
    kDefault = 0,
    kBow = 1,
    kBomb = 2,
    kHookshot = 3,
    kBoomerang = 4,
    kHammer = 5,
    kRod = 6,
    kLantern = 7,
    kPotion = 8,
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
    // Euler angles in degrees derived from HMD orientation (after yaw recenter + snap/smooth turn).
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
    // 0: face1 (B / Sword / Back), 1: face2 (A / Confirm / Interact), 2: face3 (X / Item), 3: face4 (Y / Map),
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

struct VrMenuPointer {
    bool active = false;        // True when pointing at or touching the floating menu screen
    bool pressed = false;       // True when trigger-clicking or physically poking the menu quad
    bool direct_touch = false;  // True when fingertip physically intersects the floating screen
    float u = 0.5f;             // Normalized [0, 1] horizontal coordinate (0 = left, 1 = right)
    float v = 0.5f;             // Normalized [0, 1] vertical coordinate (0 = top, 1 = bottom)
};

struct VrComfortSettings {
    float snap_turn_deg = 30.0f;    // 30 or 45 degrees when smooth_turn == false
    bool smooth_turn = true;        // Smooth yaw turning on right stick
    bool motion_controls = true;    // 6DoF physical sword/bow/bomb/shield/item gestures
    bool comfort_vignette = false;  // Peripheral darkening during smooth locomotion
    bool hand_directed_move = false;  // Move relative to left hand yaw instead of headset yaw
    int camera_distance = 1;        // 3rd-person distance preset: 0 = Close (58), 1 = Standard (74), 2 = Wide (92)
    int haptics_level = 2;          // Touch Plus haptics strength: 0 = Off, 1 = Medium (60%), 2 = Full (100%)
    int refresh_rate_hz = 90;       // Target Quest display refresh rate: 72 or 90 Hz
    int graphics_preset = 2;        // Quest 3 quality preset: 0 = Balanced, 1 = High, 2 = Ultra (default)
    bool quick_menu_open = false;   // In-VR dedicated VR Settings overlay toggle (click both sticks L3+R3)
    int quick_menu_cursor = 0;      // Selected row in VR Settings menu
    bool recenter_requested = false;  // One-shot recenter trigger from VR Settings menu
    bool dark_alttp_art = false;      // Moody ALttP dark-fantasy grading
    bool vr_natural_controls = true;  // True = VR Natural (trigger attack/shield), False = Classic Gamepad
    VrHudMode fp_hud_mode = VrHudMode::kHybrid;  // First-person VR HUD mode (Hybrid / Wrist / Peripheral / Off)
#if defined(BEYOND_VR_DEV_CHEATS)
    bool cheat_infinite_hearts = false;  // Temporary QA cheat: full hearts / no heart loss
    bool cheat_infinite_items = false;   // Temporary QA cheat: 99 bombs, 99 arrows, full magic
    bool cheat_max_rupees = false;       // Temporary QA cheat: 9999 rupees
#endif
};

struct VrCallbacks {
    void* user = nullptr;
    // Acquire and bind the stereo eye swapchain FBO (eye = 0 left, 1 right).
    uint32_t (*begin_eye)(void* user, int eye, int* out_width, int* out_height) = nullptr;
    void (*end_eye)(void* user, int eye) = nullptr;
    // Trigger Touch Plus controller haptics (left/right amplitude 0..1, duration in seconds).
    void (*apply_haptics)(void* user, float left, float right, float seconds) = nullptr;
};

struct VrState {
    bool active = false;            // OpenXR session is running and focused
    bool frame_open = false;        // Currently inside xrBeginFrame..xrEndFrame
    bool should_render = false;     // xrWaitFrame returned shouldRender == XR_TRUE
    bool rendered_world = false;    // Set true by HdView when stereo 3D eyes were rendered this frame
    bool rendered_hud = false;       // Set true when HUD quad layer was drawn this frame
    bool in_title_menu = false;      // True when 3D Vista title screen is active
    bool in_game_menu = false;       // True when full-screen pause/inventory/map/chess menu is open
    bool in_dialogue = false;        // True when an in-world dialog box (chest, NPC, sign) is open
    bool loading_world = false;      // True while 3D VR gameplay room/shaders are initializing

    VrCameraMode mode = VrCameraMode::kFirstPerson;
    VrEquippedItem equipped_item = VrEquippedItem::kDefault;
    int player_hearts_q = -1;       // Player health in quarter-hearts (4 = 1.0 heart, -1 = unknown)
    int player_hearts_max = -1;     // Max heart containers (whole hearts, -1 = unknown)
    int player_magic = -1;
    int player_rupees = -1;
    int player_keys = -1;
    VrSpritePixels voxel_sword;     // Native equipped sword sprite pixels for 3D voxel extrusion
    VrSpritePixels voxel_shield;    // Native equipped shield sprite pixels for 3D voxel extrusion
    VrSpritePixels voxel_item;      // Native equipped inventory item sprite pixels for 3D voxel extrusion
    VrHandLighting hand_lighting;   // Live room ambient + sun + torchlight at Link's position
    VrHudSprites hud_sprites;       // Extracted native HUD sprites (hearts, rupee, key)

    float snap_yaw_deg = 0.0f;      // Accumulated right-stick snap/smooth turn yaw in degrees
    float base_yaw_deg = 0.0f;      // Recentered HMD yaw offset in degrees

    VrEyePose eyes[2];
    VrControllerInput input;
    VrMenuPointer menu_pointer;
    VrComfortSettings comfort;
    VrCallbacks callbacks;

    static VrState& get();
};

}  // namespace beyond
