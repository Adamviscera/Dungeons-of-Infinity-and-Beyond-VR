// Self-contained native in-headset VR Settings Menu renderer and state controller.
// Draws a crisp 960x640 RGBA8 panel with a built-in 5x7 bitmap font (3x scale)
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
    static constexpr int kHeight = 824;
    static constexpr int kRowCount = 15;
#else
    static constexpr int kHeight = 692;
    static constexpr int kRowCount = 12;
#endif

    // Adjusts the setting on `row` (0..kRowCount-1) in direction `dir` (+1 or -1).
    // Returns true if state changed or an action was triggered.
    static bool adjust_row(VrState& vr, int row, int dir);

    // Maps normalized quad coordinates u, v in [0, 1] (top-down v) to a row index, or -1 if outside.
    static int row_from_uv(float u, float v);

    // Renders the 960x640 RGBA8 panel into `out_rgba` (row 0 at bottom for OpenGL texture upload).
    static void render_rgba(const VrState& vr, int hover_row, std::vector<uint8_t>& out_rgba);
};

}  // namespace beyond
