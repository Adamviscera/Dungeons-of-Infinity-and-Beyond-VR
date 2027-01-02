#include "system/quest_vr_menu.h"

#include "core/vr_state.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace beyond {
namespace {

struct Color {
    uint8_t r, g, b, a;
};

struct Glyph5x7 {
    char ch;
    uint8_t rows[7];  // 5-bit rows, MSB = bit 4 (leftmost)
};

// Crisp 5x7 uppercase + digit + punctuation pixel font.
constexpr Glyph5x7 kFont[] = {
    {' ', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}},
    {'D', {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E}},
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}},
    {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}},
    {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'J', {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}},
    {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}},
    {'N', {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}},
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}},
    {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}},
    {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}},
    {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y', {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}},
    {'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
    {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}},
    {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2', {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F}},
    {'3', {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E}},
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},
    {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6', {0x0E, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x0E}},
    {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}},
    {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    {':', {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00}},
    {'/', {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10}},
    {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
    {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}},
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}},
    {'(', {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}},
    {')', {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}},
    {'%', {0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13}},
    {'<', {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}},
    {'>', {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}},
    {'*', {0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00}},
};

const Glyph5x7& find_glyph(char raw) {
    const char up = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
    for (const Glyph5x7& g : kFont) {
        if (g.ch == up) return g;
    }
    return kFont[0];
}

// Layout constants in top-down pixel space (960x640).
constexpr int kPanelX = 24;
constexpr int kPanelY = 18;
constexpr int kPanelW = QuestVrMenu::kWidth - 48;
constexpr int kPanelH = QuestVrMenu::kHeight - 36;
constexpr int kRowStartY = 96;
constexpr int kRowPitch = 44;
constexpr int kRowHeight = 38;
constexpr int kRowX = 52;
constexpr int kRowW = QuestVrMenu::kWidth - 104;

class Canvas {
public:
    Canvas(int w, int h, std::vector<uint8_t>& buf) : w_(w), h_(h), buf_(buf) {
        buf_.assign(static_cast<size_t>(w * h * 4), 0u);
    }

    void fill_rect(int x, int y, int w, int h, Color c) {
        const int x0 = std::max(0, x);
        const int y0 = std::max(0, y);
        const int x1 = std::min(w_, x + w);
        const int y1 = std::min(h_, y + h);
        for (int py = y0; py < y1; ++py) {
            // OpenGL texture row 0 is bottom, so flip Y when writing to RGBA buffer.
            const int gl_y = (h_ - 1) - py;
            uint8_t* row = buf_.data() + static_cast<size_t>((gl_y * w_ + x0) * 4);
            for (int px = x0; px < x1; ++px) {
                row[0] = c.r;
                row[1] = c.g;
                row[2] = c.b;
                row[3] = c.a;
                row += 4;
            }
        }
    }

    void stroke_rect(int x, int y, int w, int h, int thick, Color c) {
        fill_rect(x, y, w, thick, c);
        fill_rect(x, y + h - thick, w, thick, c);
        fill_rect(x, y, thick, h, c);
        fill_rect(x + w - thick, y, thick, h, c);
    }

    int text_width(const char* text, int scale) const {
        const size_t len = std::strlen(text);
        if (len == 0) return 0;
        return static_cast<int>(len) * 6 * scale - scale;
    }

    void draw_text(int x, int y, const char* text, int scale, Color c) {
        int cx = x;
        for (const char* p = text; *p; ++p) {
            const Glyph5x7& g = find_glyph(*p);
            for (int ry = 0; ry < 7; ++ry) {
                const uint8_t bits = g.rows[ry];
                for (int rx = 0; rx < 5; ++rx) {
                    if (bits & (1u << (4 - rx))) {
                        fill_rect(cx + rx * scale, y + ry * scale, scale, scale, c);
                    }
                }
            }
            cx += 6 * scale;
        }
    }

private:
    int w_;
    int h_;
    std::vector<uint8_t>& buf_;
};

const char* row_label(int row) {
    switch (row) {
        case 0: return "CAMERA VIEW";
        case 1: return "3P DISTANCE";
        case 2: return "TURN MODE";
        case 3: return "MOVE DIRECTION";
        case 4: return "COMFORT VIGNETTE";
        case 5: return "MOTION CONTROLS";
        case 6: return "HAPTICS STRENGTH";
        case 7: return "REFRESH RATE";
        case 8: return "ART TONE";
        case 9: return "CONTROL LAYOUT";
        case 10: return "FP HUD MODE";
        case 11: return "RECENTER VIEW";
#if defined(BEYOND_VR_DEV_CHEATS)
        case 12: return "DEV: INF HEARTS";
        case 13: return "DEV: INF ITEMS";
        case 14: return "DEV: MAX RUPEES";
#endif
        default: return "";
    }
}

const char* row_value(const VrState& vr, int row, bool& is_accent) {
    is_accent = true;
    switch (row) {
        case 0:
            return (vr.mode == VrCameraMode::kFirstPerson) ? "FIRST PERSON" : "3RD PERSON";
        case 1:
            if (vr.comfort.camera_distance <= 0) return "CLOSE";
            if (vr.comfort.camera_distance >= 2) return "WIDE";
            return "STANDARD";
        case 2:
            if (vr.comfort.smooth_turn) return "SMOOTH";
            return (vr.comfort.snap_turn_deg >= 40.0f) ? "SNAP 45 DEG" : "SNAP 30 DEG";
        case 3:
            return vr.comfort.hand_directed_move ? "LEFT HAND" : "CAMERA / HEAD";
        case 4:
            is_accent = vr.comfort.comfort_vignette;
            return vr.comfort.comfort_vignette ? "ON" : "OFF";
        case 5:
            is_accent = vr.comfort.motion_controls;
            return vr.comfort.motion_controls ? "ON" : "OFF";
        case 6:
            is_accent = (vr.comfort.haptics_level > 0);
            if (vr.comfort.haptics_level <= 0) return "OFF";
            if (vr.comfort.haptics_level == 1) return "MEDIUM (60%)";
            return "FULL (100%)";
        case 7:
            return (vr.comfort.refresh_rate_hz <= 72) ? "72 HZ" : "90 HZ";
        case 8:
            is_accent = vr.comfort.dark_alttp_art;
            return vr.comfort.dark_alttp_art ? "DARK ALTTP" : "ORIGINAL";
        case 9:
            is_accent = vr.comfort.vr_natural_controls;
            return vr.comfort.vr_natural_controls ? "VR NATURAL" : "CLASSIC PAD";
        case 10:
            is_accent = (vr.comfort.fp_hud_mode != VrHudMode::kOff);
            switch (vr.comfort.fp_hud_mode) {
                case VrHudMode::kHybrid: return "HYBRID";
                case VrHudMode::kWrist: return "WRIST ONLY";
                case VrHudMode::kPeripheral: return "PERIPHERAL";
                case VrHudMode::kOff: return "OFF";
            }
            return "HYBRID";
        case 11:
            return "RECENTER NOW";
#if defined(BEYOND_VR_DEV_CHEATS)
        case 12:
            is_accent = vr.comfort.cheat_infinite_hearts;
            return vr.comfort.cheat_infinite_hearts ? "ON (DEV)" : "OFF";
        case 13:
            is_accent = vr.comfort.cheat_infinite_items;
            return vr.comfort.cheat_infinite_items ? "ON (DEV)" : "OFF";
        case 14:
            is_accent = vr.comfort.cheat_max_rupees;
            return vr.comfort.cheat_max_rupees ? "ON (DEV)" : "OFF";
#endif
        default:
            return "";
    }
}

}  // namespace

bool QuestVrMenu::adjust_row(VrState& vr, int row, int dir) {
    const int step = (dir < 0) ? -1 : 1;
    switch (row) {
        case 0:
            vr.mode = (vr.mode == VrCameraMode::kBehindLink) ? VrCameraMode::kFirstPerson : VrCameraMode::kBehindLink;
            return true;
        case 1:
            vr.comfort.camera_distance = (vr.comfort.camera_distance + step + 3) % 3;
            return true;
        case 2: {
            int idx = vr.comfort.smooth_turn ? 2 : (vr.comfort.snap_turn_deg >= 40.0f ? 1 : 0);
            idx = (idx + step + 3) % 3;
            if (idx == 0) {
                vr.comfort.smooth_turn = false;
                vr.comfort.snap_turn_deg = 30.0f;
            } else if (idx == 1) {
                vr.comfort.smooth_turn = false;
                vr.comfort.snap_turn_deg = 45.0f;
            } else {
                vr.comfort.smooth_turn = true;
            }
            return true;
        }
        case 3:
            vr.comfort.hand_directed_move = !vr.comfort.hand_directed_move;
            return true;
        case 4:
            vr.comfort.comfort_vignette = !vr.comfort.comfort_vignette;
            return true;
        case 5:
            vr.comfort.motion_controls = !vr.comfort.motion_controls;
            return true;
        case 6:
            vr.comfort.haptics_level = (vr.comfort.haptics_level + step + 3) % 3;
            return true;
        case 7:
            vr.comfort.refresh_rate_hz = (vr.comfort.refresh_rate_hz <= 72) ? 90 : 72;
            return true;
        case 8:
            vr.comfort.dark_alttp_art = !vr.comfort.dark_alttp_art;
            return true;
        case 9:
            vr.comfort.vr_natural_controls = !vr.comfort.vr_natural_controls;
            return true;
        case 10: {
            const int cur = static_cast<int>(vr.comfort.fp_hud_mode);
            vr.comfort.fp_hud_mode = static_cast<VrHudMode>((cur + step + 4) % 4);
            return true;
        }
        case 11:
            vr.comfort.recenter_requested = true;
            return true;
#if defined(BEYOND_VR_DEV_CHEATS)
        case 12:
            vr.comfort.cheat_infinite_hearts = !vr.comfort.cheat_infinite_hearts;
            return true;
        case 13:
            vr.comfort.cheat_infinite_items = !vr.comfort.cheat_infinite_items;
            return true;
        case 14:
            vr.comfort.cheat_max_rupees = !vr.comfort.cheat_max_rupees;
            return true;
#endif
        default:
            return false;
    }
}

int QuestVrMenu::row_from_uv(float u, float v) {
    const int px = static_cast<int>(u * static_cast<float>(kWidth));
    const int py = static_cast<int>(v * static_cast<float>(kHeight));
    if (px < kRowX || px > kRowX + kRowW) return -1;
    for (int r = 0; r < kRowCount; ++r) {
        const int y0 = kRowStartY + r * kRowPitch;
        if (py >= y0 && py <= y0 + kRowHeight) return r;
    }
    return -1;
}

void QuestVrMenu::render_rgba(const VrState& vr, int hover_row, std::vector<uint8_t>& out_rgba) {
    Canvas c(kWidth, kHeight, out_rgba);

    // Hyrule Sanctum dark slate-navy panel with royal gold double frame.
    constexpr Color kBg{11, 17, 32, 240};
    constexpr Color kHeaderBg{18, 28, 52, 248};
    constexpr Color kGold{218, 178, 72, 255};
    constexpr Color kGoldDim{118, 94, 38, 255};
    constexpr Color kText{236, 240, 248, 255};
    constexpr Color kSubText{172, 186, 212, 255};
    constexpr Color kRowBg{20, 30, 52, 225};
    constexpr Color kRowSelected{38, 66, 114, 248};
    constexpr Color kRowHover{28, 46, 82, 240};
    constexpr Color kPillOn{30, 112, 92, 255};
    constexpr Color kPillOff{56, 64, 82, 255};
    constexpr Color kPillAction{164, 126, 36, 255};
#if defined(BEYOND_VR_DEV_CHEATS)
    constexpr Color kPillDevOn{168, 72, 32, 255};
#endif

    c.fill_rect(kPanelX, kPanelY, kPanelW, kPanelH, kBg);
    c.fill_rect(kPanelX + 4, kPanelY + 4, kPanelW - 8, 64, kHeaderBg);
    c.stroke_rect(kPanelX, kPanelY, kPanelW, kPanelH, 4, kGold);
    c.stroke_rect(kPanelX + 8, kPanelY + 8, kPanelW - 16, kPanelH - 16, 2, kGoldDim);
    c.fill_rect(kPanelX + 12, kPanelY + 68, kPanelW - 24, 2, kGoldDim);

    // Header title + close hint
    c.draw_text(kRowX, kPanelY + 24, "VR SETTINGS", 3, kGold);
    const char* close_hint = "L3+R3 OR B: CLOSE";
    const int close_w = c.text_width(close_hint, 2);
    c.draw_text(kRowX + kRowW - close_w, kPanelY + 30, close_hint, 2, kSubText);

    // 9 interactive setting rows
    const int selected = std::clamp(vr.comfort.quick_menu_cursor, 0, kRowCount - 1);
    for (int r = 0; r < kRowCount; ++r) {
        const int ry = kRowStartY + r * kRowPitch;
        const bool is_sel = (r == selected);
        const bool is_hov = (r == hover_row);
        const Color bg = is_sel ? kRowSelected : (is_hov ? kRowHover : kRowBg);
        c.fill_rect(kRowX, ry, kRowW, kRowHeight, bg);

        if (is_sel) {
            c.fill_rect(kRowX, ry, 8, kRowHeight, kGold);
            c.stroke_rect(kRowX, ry, kRowW, kRowHeight, 2, kGold);
        } else if (is_hov) {
            c.stroke_rect(kRowX, ry, kRowW, kRowHeight, 2, kGoldDim);
        }

        c.draw_text(kRowX + 24, ry + 9, row_label(r), 3, is_sel ? kGold : kText);

        bool accent = true;
        const char* val = row_value(vr, r, accent);
        const int pill_w = 320;
        const int pill_h = 28;
        const int pill_x = kRowX + kRowW - pill_w - 14;
        const int pill_y = ry + (kRowHeight - pill_h) / 2;
#if defined(BEYOND_VR_DEV_CHEATS)
        const Color pill_col = (r == 11) ? kPillAction : (r >= 12 ? (accent ? kPillDevOn : kPillOff) : (accent ? kPillOn : kPillOff));
#else
        const Color pill_col = (r == 11) ? kPillAction : (accent ? kPillOn : kPillOff);
#endif
        c.fill_rect(pill_x, pill_y, pill_w, pill_h, pill_col);
        if (is_sel) c.stroke_rect(pill_x, pill_y, pill_w, pill_h, 2, kGold);

        const int vw = c.text_width(val, 2);
        const int vx = pill_x + (pill_w - vw) / 2;
        const int vy = pill_y + (pill_h - 14) / 2;
        c.draw_text(vx, vy, val, 2, kText);
        if (r != 11) {
            c.draw_text(pill_x + 10, vy, "<", 2, kGold);
            c.draw_text(pill_x + pill_w - 20, vy, ">", 2, kGold);
        }
    }

    // Footer control bar
    const char* footer = "STICK/LASER: SELECT   A/TRIG/L-R: CHANGE   B: CLOSE";
    const int fw = c.text_width(footer, 2);
    c.draw_text((kWidth - fw) / 2, kPanelY + kPanelH - 36, footer, 2, kSubText);
}

}  // namespace beyond
