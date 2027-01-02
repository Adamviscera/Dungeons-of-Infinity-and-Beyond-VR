#include "system/quest_vr_menu.h"

#include "core/vr_state.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstring>
#include <string>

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

// Layout constants in top-down pixel space.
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

    bool blit_sprite(const VrSpritePixels& sp, int ox, int oy, int max_w, int max_h) {
        if (sp.width <= 0 || sp.height <= 0 || sp.rgba.size() < static_cast<size_t>(sp.width * sp.height * 4)) return false;
        int min_x = sp.width, max_x = -1, min_y = sp.height, max_y = -1;
        for (int sy = 0; sy < sp.height; ++sy) {
            for (int sx = 0; sx < sp.width; ++sx) {
                if (sp.rgba[static_cast<size_t>((sy * sp.width + sx) * 4 + 3)] >= 24u) {
                    min_x = std::min(min_x, sx);
                    max_x = std::max(max_x, sx);
                    min_y = std::min(min_y, sy);
                    max_y = std::max(max_y, sy);
                }
            }
        }
        if (max_x < min_x || max_y < min_y) return false;
        const int bw = max_x - min_x + 1;
        const int bh = max_y - min_y + 1;
        const float scale = std::min(static_cast<float>(max_w) / static_cast<float>(bw),
                                     static_cast<float>(max_h) / static_cast<float>(bh));
        const int dw = std::max(1, static_cast<int>(std::lround(static_cast<float>(bw) * scale)));
        const int dh = std::max(1, static_cast<int>(std::lround(static_cast<float>(bh) * scale)));
        const int dx0 = ox + (max_w - dw) / 2;
        const int dy0 = oy + (max_h - dh) / 2;
        for (int dy = 0; dy < dh; ++dy) {
            const int py = dy0 + dy;
            if (py < 0 || py >= h_) continue;
            const int sy = min_y + std::min(bh - 1, (dy * bh) / dh);
            const int gl_y = (h_ - 1) - py;
            for (int dx = 0; dx < dw; ++dx) {
                const int px = dx0 + dx;
                if (px < 0 || px >= w_) continue;
                const int sx = min_x + std::min(bw - 1, (dx * bw) / dw);
                const size_t si = static_cast<size_t>((sy * sp.width + sx) * 4);
                const uint8_t sa = sp.rgba[si + 3];
                if (sa < 24u) continue;
                uint8_t* dst = buf_.data() + static_cast<size_t>((gl_y * w_ + px) * 4);
                if (sa >= 240u) {
                    dst[0] = sp.rgba[si + 0];
                    dst[1] = sp.rgba[si + 1];
                    dst[2] = sp.rgba[si + 2];
                    dst[3] = 255u;
                } else {
                    const uint32_t a = sa;
                    const uint32_t ia = 255u - a;
                    dst[0] = static_cast<uint8_t>((sp.rgba[si + 0] * a + dst[0] * ia) / 255u);
                    dst[1] = static_cast<uint8_t>((sp.rgba[si + 1] * a + dst[1] * ia) / 255u);
                    dst[2] = static_cast<uint8_t>((sp.rgba[si + 2] * a + dst[2] * ia) / 255u);
                    dst[3] = static_cast<uint8_t>(std::min<uint32_t>(255u, dst[3] + a));
                }
            }
        }
        return true;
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
        case 8: return "VR GRAPHICS";
        case 9: return "ART TONE";
        case 10: return "CONTROL LAYOUT";
        case 11: return "FP HUD MODE";
        case 12: return "RECENTER VIEW";
#if defined(BEYOND_VR_DEV_CHEATS)
        case 13: return "DEV: INF HEARTS";
        case 14: return "DEV: INF ITEMS";
        case 15: return "DEV: MAX RUPEES";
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
            if (vr.comfort.graphics_preset <= 0) {
                is_accent = false;
                return "BALANCED";
            }
            if (vr.comfort.graphics_preset == 1) return "HIGH";
            return "ULTRA (Q3)";
        case 9:
            is_accent = vr.comfort.dark_alttp_art;
            return vr.comfort.dark_alttp_art ? "DARK ALTTP" : "ORIGINAL";
        case 10:
            is_accent = vr.comfort.vr_natural_controls;
            return vr.comfort.vr_natural_controls ? "VR NATURAL" : "CLASSIC PAD";
        case 11:
            is_accent = (vr.comfort.fp_hud_mode != VrHudMode::kOff);
            switch (vr.comfort.fp_hud_mode) {
                case VrHudMode::kHybrid: return "HYBRID";
                case VrHudMode::kWrist: return "WRIST ONLY";
                case VrHudMode::kPeripheral: return "PERIPHERAL";
                case VrHudMode::kOff: return "OFF";
            }
            return "HYBRID";
        case 12:
            return "RECENTER NOW";
#if defined(BEYOND_VR_DEV_CHEATS)
        case 13:
            is_accent = vr.comfort.cheat_infinite_hearts;
            return vr.comfort.cheat_infinite_hearts ? "ON (DEV)" : "OFF";
        case 14:
            is_accent = vr.comfort.cheat_infinite_items;
            return vr.comfort.cheat_infinite_items ? "ON (DEV)" : "OFF";
        case 15:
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
            vr.comfort.graphics_preset = (vr.comfort.graphics_preset + step + 3) % 3;
            return true;
        case 9:
            vr.comfort.dark_alttp_art = !vr.comfort.dark_alttp_art;
            return true;
        case 10:
            vr.comfort.vr_natural_controls = !vr.comfort.vr_natural_controls;
            return true;
        case 11: {
            const int cur = static_cast<int>(vr.comfort.fp_hud_mode);
            vr.comfort.fp_hud_mode = static_cast<VrHudMode>((cur + step + 4) % 4);
            return true;
        }
        case 12:
            vr.comfort.recenter_requested = true;
            return true;
#if defined(BEYOND_VR_DEV_CHEATS)
        case 13:
            vr.comfort.cheat_infinite_hearts = !vr.comfort.cheat_infinite_hearts;
            return true;
        case 14:
            vr.comfort.cheat_infinite_items = !vr.comfort.cheat_infinite_items;
            return true;
        case 15:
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

    // Interactive setting rows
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
        const Color pill_col = (r == 12) ? kPillAction : (r >= 13 ? (accent ? kPillDevOn : kPillOff) : (accent ? kPillOn : kPillOff));
#else
        const Color pill_col = (r == 12) ? kPillAction : (accent ? kPillOn : kPillOff);
#endif
        c.fill_rect(pill_x, pill_y, pill_w, pill_h, pill_col);
        if (is_sel) c.stroke_rect(pill_x, pill_y, pill_w, pill_h, 2, kGold);

        const int vw = c.text_width(val, 2);
        const int vx = pill_x + (pill_w - vw) / 2;
        const int vy = pill_y + (pill_h - 14) / 2;
        c.draw_text(vx, vy, val, 2, kText);
        if (r != 12) {
            c.draw_text(pill_x + 10, vy, "<", 2, kGold);
            c.draw_text(pill_x + pill_w - 20, vy, ">", 2, kGold);
        }
    }

    // Footer control bar
    const char* footer = "STICK/LASER: SELECT   A/TRIG/L-R: CHANGE   B: CLOSE";
    const int fw = c.text_width(footer, 2);
    c.draw_text((kWidth - fw) / 2, kPanelY + kPanelH - 36, footer, 2, kSubText);
}

namespace {

constexpr Color kHudGold{228, 190, 96, 255};
constexpr Color kHudGoldDim{142, 114, 58, 255};
constexpr Color kHudText{244, 246, 250, 255};

void draw_heart_icon(Canvas& c, int ox, int oy, int state) {
    // 7x6 pixel-art heart scaled 3x (21x18 px). state: 0 = empty, 1 = half, 2 = full.
    static constexpr uint8_t kShape[6] = {
        0b0110110,
        0b1111111,
        0b1111111,
        0b0111110,
        0b0011100,
        0b0001000,
    };
    const Color full_col{224, 48, 60, 255};
    const Color hi_col{255, 130, 140, 255};
    const Color empty_col{58, 52, 66, 210};
    for (int row = 0; row < 6; ++row) {
        for (int col = 0; col < 7; ++col) {
            if (((kShape[row] >> (6 - col)) & 1u) == 0) continue;
            const bool filled = (state >= 2) || (state == 1 && col <= 3);
            Color col_px = empty_col;
            if (filled) col_px = (row == 1 && col == 1) ? hi_col : full_col;
            c.fill_rect(ox + col * 3, oy + row * 3, 3, 3, col_px);
        }
    }
}

void draw_rupee_icon(Canvas& c, int ox, int oy) {
    // 5x7 emerald rupee scaled 3x (15x21 px).
    static constexpr uint8_t kShape[7] = {
        0b00100,
        0b01110,
        0b11111,
        0b11111,
        0b11111,
        0b01110,
        0b00100,
    };
    const Color body{52, 204, 118, 255};
    const Color hi{165, 255, 198, 255};
    for (int row = 0; row < 7; ++row) {
        for (int col = 0; col < 5; ++col) {
            if (((kShape[row] >> (4 - col)) & 1u) == 0) continue;
            c.fill_rect(ox + col * 3, oy + row * 3, 3, 3, (row <= 2 && col == 1) ? hi : body);
        }
    }
}

void draw_key_icon(Canvas& c, int ox, int oy) {
    // 5x7 golden key scaled 3x (15x21 px).
    static constexpr uint8_t kShape[7] = {
        0b01110,
        0b10001,
        0b01110,
        0b00100,
        0b00110,
        0b00100,
        0b00111,
    };
    const Color gold{240, 202, 86, 255};
    for (int row = 0; row < 7; ++row) {
        for (int col = 0; col < 5; ++col) {
            if (((kShape[row] >> (4 - col)) & 1u) == 0) continue;
            c.fill_rect(ox + col * 3, oy + row * 3, 3, 3, gold);
        }
    }
}

void draw_hearts_block(Canvas& c, const VrState& vr, int x, int y, int hearts_q, int max_hearts) {
    const int whole_hearts = (hearts_q + 3) / 4;
    const int total = std::clamp(max_hearts > 0 ? max_hearts : std::max(whole_hearts, 3), 1, 20);
    const int cur_q = std::clamp(hearts_q, 0, total * 4);
    const int per_row = 10;
    for (int i = 0; i < total; ++i) {
        const int r = i / per_row;
        const int col = i % per_row;
        const int rem_q = std::clamp(cur_q - i * 4, 0, 4);
        const int hx = x + col * 24;
        const int hy = y + r * 22;
        if (!vr.hud_sprites.loaded || !c.blit_sprite(vr.hud_sprites.hearts[rem_q], hx, hy, 21, 18)) {
            const int state = (rem_q >= 4) ? 2 : (rem_q > 0 ? 1 : 0);
            draw_heart_icon(c, hx, hy, state);
        }
    }
}

void draw_magic_bar(Canvas& c, int x, int y, int w, int h, int magic) {
    const float frac = std::clamp(static_cast<float>(std::max(magic, 0)) / 64.0f, 0.0f, 1.0f);
    c.fill_rect(x, y, w, h, Color{20, 28, 34, 240});
    c.stroke_rect(x, y, w, h, 2, kHudGold);
    const int fill_w = static_cast<int>(static_cast<float>(w - 6) * frac);
    if (fill_w > 0) {
        c.fill_rect(x + 3, y + 3, fill_w, h - 6, Color{48, 206, 118, 255});
    }
}

}  // namespace

void QuestVrHud::render_rgba(const VrState& vr, uint32_t category_mask, bool wrist_mode, std::vector<uint8_t>& out_rgba) {
    Canvas c(kWidth, kHeight, out_rgba);
    const int hearts_q = std::max(vr.player_hearts_q, 0);
    const int max_hearts = vr.player_hearts_max > 0 ? vr.player_hearts_max : std::max((hearts_q + 3) / 4, 3);
    const int magic = std::max(vr.player_magic, 0);
    const int rupees = std::max(vr.player_rupees, 0);
    const int keys = std::max(vr.player_keys, 0);

    const uint32_t mask = category_mask ? category_mask : kAll;
    const bool show_h = wrist_mode || ((mask & kHearts) != 0);
    const bool show_m = wrist_mode || ((mask & kMagic) != 0);
    const bool show_r = wrist_mode || ((mask & kRupees) != 0);
    const bool show_k = wrist_mode || ((mask & kKeys) != 0);

    int row_w = 40;
    if (show_h) row_w += std::min(max_hearts, 10) * 24 + 12;
    if (show_m) row_w += 148;
    if (show_r) row_w += 118;
    if (show_k) row_w += 84;

    if (wrist_mode || row_w > kWidth - 16) {
        // Compact 2-row medieval badge (fits all 4 categories cleanly without clipping)
        c.fill_rect(6, 6, kWidth - 12, kHeight - 12, Color{14, 17, 24, 215});
        c.stroke_rect(6, 6, kWidth - 12, kHeight - 12, 3, kHudGold);
        c.stroke_rect(11, 11, kWidth - 22, kHeight - 22, 1, kHudGoldDim);

        if (show_h) draw_hearts_block(c, vr, 24, 22, hearts_q, max_hearts);

        const int bot_y = 92;
        if (show_m) draw_magic_bar(c, 24, bot_y + 4, 132, 22, magic);
        if (show_r) {
            if (!vr.hud_sprites.loaded || !c.blit_sprite(vr.hud_sprites.rupee, 174, bot_y + 3, 18, 22)) {
                draw_rupee_icon(c, 174, bot_y + 4);
            }
            const std::string rup_str = std::to_string(rupees);
            c.draw_text(196, bot_y + 6, rup_str.c_str(), 3, kHudText);
        }
        if (show_k) {
            if (!vr.hud_sprites.loaded || !c.blit_sprite(vr.hud_sprites.key, 316, bot_y + 3, 18, 22)) {
                draw_key_icon(c, 316, bot_y + 4);
            }
            const std::string key_str = std::to_string(keys);
            c.draw_text(338, bot_y + 6, key_str.c_str(), 3, kHudGold);
        }
        return;
    }

    // Selective-category lower-peripheral pulse pill: render ONLY the changed category(ies)
    const int pill_h = (show_h && max_hearts > 10) ? 74 : 58;
    const int pill_w = std::clamp(row_w, 128, kWidth - 16);
    const int px = (kWidth - pill_w) / 2;
    const int py = (kHeight - pill_h) / 2;

    c.fill_rect(px, py, pill_w, pill_h, Color{14, 17, 24, 215});
    c.stroke_rect(px, py, pill_w, pill_h, 3, kHudGold);

    int cx = px + 20;
    if (show_h) {
        const int hy = py + (pill_h - (max_hearts > 10 ? 40 : 18)) / 2;
        draw_hearts_block(c, vr, cx, hy, hearts_q, max_hearts);
        cx += std::min(max_hearts, 10) * 24 + 14;
    }
    if (show_m) {
        draw_magic_bar(c, cx, py + (pill_h - 22) / 2, 132, 22, magic);
        cx += 146;
    }
    if (show_r) {
        if (!vr.hud_sprites.loaded || !c.blit_sprite(vr.hud_sprites.rupee, cx, py + (pill_h - 22) / 2, 18, 22)) {
            draw_rupee_icon(c, cx, py + (pill_h - 21) / 2);
        }
        const std::string rup_str = std::to_string(rupees);
        c.draw_text(cx + 22, py + (pill_h - 21) / 2 + 2, rup_str.c_str(), 3, kHudText);
        cx += 116;
    }
    if (show_k) {
        if (!vr.hud_sprites.loaded || !c.blit_sprite(vr.hud_sprites.key, cx, py + (pill_h - 22) / 2, 18, 22)) {
            draw_key_icon(c, cx, py + (pill_h - 21) / 2);
        }
        const std::string key_str = std::to_string(keys);
        c.draw_text(cx + 22, py + (pill_h - 21) / 2 + 2, key_str.c_str(), 3, kHudGold);
    }
}

}  // namespace beyond
