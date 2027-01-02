// Self-contained native in-headset VR Settings Menu renderer and state controller.
// Draws a crisp RGBA8 panel with a built-in 5x7 bitmap font (3x scale)
// uploaded to an OpenXR Quad Layer when dirty.
#pragma once

#include <cstdint>
#include <vector>

namespace beyond {

struct VrState;

class QuestVrMenu {
public:
    static constexpr int kWidth = 960;
#if defined(BEYOND_VR_DEV_CHEATS)
    static constexpr int kHeight = 868;
    static constexpr int kRowCount = 16;
#else
    static constexpr int kHeight = 736;
    static constexpr int kRowCount = 13;
#endif

    // Adjusts the setting on `row` (0..kRowCount-1) in direction `dir` (+1 or -1).
    // Returns true if state changed or an action was triggered.
    static bool adjust_row(VrState& vr, int row, int dir);

    // Maps normalized quad coordinates u, v in [0, 1] (top-down v) to a row index, or -1 if outside.
    static int row_from_uv(float u, float v);

    // Renders the VR Settings RGBA8 panel into `out_rgba` (row 0 at bottom for OpenGL texture upload).
    static void render_rgba(const VrState& vr, int hover_row, std::vector<uint8_t>& out_rgba);
};

// Compact diegetic First-Person VR HUD renderer (left-wrist badge + selective-category peripheral pills).
class QuestVrHud {
public:
    static constexpr int kWidth = 420;
    static constexpr int kHeight = 148;
    static constexpr uint32_t kHearts = 1u << 0;
    static constexpr uint32_t kMagic  = 1u << 1;
    static constexpr uint32_t kRupees = 1u << 2;
    static constexpr uint32_t kKeys   = 1u << 3;
    static constexpr uint32_t kAll    = kHearts | kMagic | kRupees | kKeys;

    // Renders either the compact full wrist panel (wrist_mode=true) or a selective-category pulse pill
    // containing only the bits set in `category_mask` (wrist_mode=false) with transparent background.
    static void render_rgba(const VrState& vr, uint32_t category_mask, bool wrist_mode, std::vector<uint8_t>& out_rgba);
};

}  // namespace beyond
