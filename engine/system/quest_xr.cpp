#include "system/quest_xr.h"

#include "core/vr_state.h"

#if !defined(BEYOND_QUEST_VR)

namespace beyond {

struct QuestXR::Impl {};

QuestXR& QuestXR::instance() {
    static QuestXR xr;
    return xr;
}

QuestXR::~QuestXR() = default;
bool QuestXR::start(std::string&) { return false; }
void QuestXR::stop() {}
bool QuestXR::is_running() const { return false; }
void QuestXR::begin_frame() {}
void QuestXR::end_frame(uint32_t, int, int) {}
void QuestXR::poll_input() {}
void QuestXR::apply_haptics(float, float, float) {}

}  // namespace beyond

#else

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#if defined(__ANDROID__)
#include <SDL.h>
#include <android/log.h>
#include <jni.h>
#define XR_USE_PLATFORM_ANDROID
#endif

#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace beyond {

namespace {

constexpr int kHudWidth = 1280;
constexpr int kHudHeight = 720;
constexpr float kSnapTurnStepDeg = 30.0f;
constexpr float kSnapTurnThreshold = 0.65f;
constexpr float kSnapTurnReset = 0.25f;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kRadToDeg = 180.0f / kPi;

#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif

struct SwapchainBuffer {
    uint32_t image = 0;
    uint32_t depth_rb = 0;
    uint32_t fbo = 0;
};

struct XrSwapchainData {
    XrSwapchain handle = XR_NULL_HANDLE;
    int width = 0;
    int height = 0;
    std::vector<SwapchainBuffer> buffers;
    bool acquired = false;
    uint32_t current_index = 0;
};

struct Mat4 {
    float m[16] = {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1,
    };
};

Mat4 mat4_mul(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int c = 0; c < 4; ++c) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) sum += a.m[k * 4 + row] * b.m[c * 4 + k];
            r.m[c * 4 + row] = sum;
        }
    }
    return r;
}

Mat4 mat4_from_pose(const XrPosef& p) {
    const float x = p.orientation.x, y = p.orientation.y, z = p.orientation.z, w = p.orientation.w;
    const float xx = x * x, yy = y * y, zz = z * z;
    const float xy = x * y, xz = x * z, yz = y * z;
    const float wx = w * x, wy = w * y, wz = w * z;
    Mat4 r{};
    r.m[0] = 1.0f - 2.0f * (yy + zz);
    r.m[1] = 2.0f * (xy + wz);
    r.m[2] = 2.0f * (xz - wy);
    r.m[3] = 0.0f;
    r.m[4] = 2.0f * (xy - wz);
    r.m[5] = 1.0f - 2.0f * (xx + zz);
    r.m[6] = 2.0f * (yz + wx);
    r.m[7] = 0.0f;
    r.m[8] = 2.0f * (xz + wy);
    r.m[9] = 2.0f * (yz - wx);
    r.m[10] = 1.0f - 2.0f * (xx + yy);
    r.m[11] = 0.0f;
    r.m[12] = p.position.x;
    r.m[13] = p.position.y;
    r.m[14] = p.position.z;
    r.m[15] = 1.0f;
    return r;
}

Mat4 mat4_view_from_pose(const XrPosef& p) {
    const Mat4 tr = mat4_from_pose(p);
    Mat4 v{};
    // Transpose 3x3 rotation
    for (int c = 0; c < 3; ++c) {
        for (int r = 0; r < 3; ++r) v.m[c * 4 + r] = tr.m[r * 4 + c];
    }
    const float px = p.position.x, py = p.position.y, pz = p.position.z;
    v.m[12] = -(v.m[0] * px + v.m[4] * py + v.m[8] * pz);
    v.m[13] = -(v.m[1] * px + v.m[5] * py + v.m[9] * pz);
    v.m[14] = -(v.m[2] * px + v.m[6] * py + v.m[10] * pz);
    v.m[15] = 1.0f;
    return v;
}

Mat4 mat4_proj_from_fov(const XrFovf& fov, float znear, float zfar) {
    const float tl = std::tan(fov.angleLeft);
    const float tr = std::tan(fov.angleRight);
    const float tu = std::tan(fov.angleUp);
    const float td = std::tan(fov.angleDown);
    const float w = std::max(tr - tl, 1e-4f);
    const float h = std::max(tu - td, 1e-4f);
    Mat4 p{};
    std::memset(p.m, 0, sizeof(p.m));
    p.m[0] = 2.0f / w;
    p.m[5] = 2.0f / h;
    p.m[8] = (tr + tl) / w;
    p.m[9] = (tu + td) / h;
    p.m[10] = -(zfar + znear) / (zfar - znear);
    p.m[11] = -1.0f;
    p.m[14] = -(2.0f * zfar * znear) / (zfar - znear);
    return p;
}

// Extract yaw (clockwise from north), pitch (positive = looking down), and roll (head tilt)
// in degrees from an OpenXR right-handed Y-up, -Z-forward quaternion.
void quat_to_camera_angles(const XrQuaternionf& q, float& yaw_deg, float& pitch_deg, float& roll_deg) {
    const float fx = -2.0f * (q.x * q.z + q.w * q.y);
    const float fy = -2.0f * (q.y * q.z - q.w * q.x);
    const float fz = -(1.0f - 2.0f * (q.x * q.x + q.y * q.y));

    const float ux = 2.0f * (q.x * q.y - q.w * q.z);
    const float uy = 1.0f - 2.0f * (q.x * q.x + q.z * q.z);
    const float uz = 2.0f * (q.y * q.z + q.w * q.x);

    yaw_deg = std::atan2(fx, -fz) * kRadToDeg;
    const float clamped_fy = std::clamp(-fy, -1.0f, 1.0f);
    pitch_deg = std::asin(clamped_fy) * kRadToDeg;

    float rx = -fz;
    float rz = fx;
    const float rlen = std::sqrt(rx * rx + rz * rz);
    if (rlen > 1e-4f) {
        rx /= rlen;
        rz /= rlen;
        const float dot_right = ux * rx + uz * rz;
        roll_deg = std::atan2(dot_right, uy) * kRadToDeg;
    } else {
        roll_deg = 0.0f;
    }
}

float wrap_angle_deg(float deg) {
    while (deg >= 180.0f) deg -= 360.0f;
    while (deg < -180.0f) deg += 360.0f;
    return deg;
}

// --- Procedural 3D VR Mesh Builder (Dungeon Sanctum + Link Arms/Hands/Sword/Shield) ---

struct VrVertex {
    float x, y, z;
    float nx, ny, nz;
    float r, g, b;
};

void push_quad(std::vector<VrVertex>& out,
               float x0, float y0, float z0,
               float x1, float y1, float z1,
               float x2, float y2, float z2,
               float x3, float y3, float z3,
               float nx, float ny, float nz,
               float r, float g, float b) {
    out.push_back({x0, y0, z0, nx, ny, nz, r, g, b});
    out.push_back({x1, y1, z1, nx, ny, nz, r, g, b});
    out.push_back({x2, y2, z2, nx, ny, nz, r, g, b});
    out.push_back({x0, y0, z0, nx, ny, nz, r, g, b});
    out.push_back({x2, y2, z2, nx, ny, nz, r, g, b});
    out.push_back({x3, y3, z3, nx, ny, nz, r, g, b});
}

void push_box(std::vector<VrVertex>& out,
              float cx, float cy, float cz,
              float sx, float sy, float sz,
              float r, float g, float b) {
    const float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    const float x0 = cx - hx, x1 = cx + hx;
    const float y0 = cy - hy, y1 = cy + hy;
    const float z0 = cz - hz, z1 = cz + hz;
    // +Z front
    push_quad(out, x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1, 0, 0, 1, r, g, b);
    // -Z back
    push_quad(out, x1, y0, z0, x0, y0, z0, x0, y1, z0, x1, y1, z0, 0, 0, -1, r, g, b);
    // +X right
    push_quad(out, x1, y0, z1, x1, y0, z0, x1, y1, z0, x1, y1, z1, 1, 0, 0, r, g, b);
    // -X left
    push_quad(out, x0, y0, z0, x0, y0, z1, x0, y1, z1, x0, y1, z0, -1, 0, 0, r, g, b);
    // +Y top
    push_quad(out, x0, y1, z1, x1, y1, z1, x1, y1, z0, x0, y1, z0, 0, 1, 0, r, g, b);
    // -Y bottom
    push_quad(out, x0, y0, z0, x1, y0, z0, x1, y0, z1, x0, y0, z1, 0, -1, 0, r, g, b);
}

void push_tri(std::vector<VrVertex>& out,
              float x0, float y0, float z0,
              float x1, float y1, float z1,
              float x2, float y2, float z2,
              float nx, float ny, float nz,
              float r, float g, float b) {
    out.push_back({x0, y0, z0, nx, ny, nz, r, g, b});
    out.push_back({x1, y1, z1, nx, ny, nz, r, g, b});
    out.push_back({x2, y2, z2, nx, ny, nz, r, g, b});
}

// Build a 360-degree Hyrule Dungeon Sanctum themed around Dungeons of Infinity's HD-2D rooms.
std::vector<VrVertex> build_sanctum_mesh() {
    std::vector<VrVertex> v;
    const float floor_y = -1.45f;

    // Checkered carved stone dungeon floor (10x10 tiles, 0.9m each)
    for (int ix = -5; ix < 5; ++ix) {
        for (int iz = -5; iz < 5; ++iz) {
            const bool alt = ((ix + iz) & 1) != 0;
            const float x0 = static_cast<float>(ix) * 0.9f;
            const float z0 = static_cast<float>(iz) * 0.9f;
            const float r = alt ? 0.22f : 0.17f;
            const float g = alt ? 0.24f : 0.19f;
            const float b = alt ? 0.27f : 0.22f;
            push_quad(v, x0, floor_y, z0 + 0.9f, x0 + 0.9f, floor_y, z0 + 0.9f,
                      x0 + 0.9f, floor_y, z0, x0, floor_y, z0, 0, 1, 0, r, g, b);
        }
    }

    // Royal crimson & gold dungeon carpet leading to the floating screen
    push_box(v, 0.0f, floor_y + 0.01f, -1.2f, 1.8f, 0.02f, 4.6f, 0.45f, 0.10f, 0.13f);
    push_box(v, -0.82f, floor_y + 0.015f, -1.2f, 0.08f, 0.02f, 4.6f, 0.78f, 0.62f, 0.18f);
    push_box(v,  0.82f, floor_y + 0.015f, -1.2f, 0.08f, 0.02f, 4.6f, 0.78f, 0.62f, 0.18f);

    // Surrounding stone dungeon walls (4.5m radius, 4.2m tall)
    const float wy = floor_y + 2.1f;
    push_box(v,  0.0f, wy, -4.5f, 9.2f, 4.2f, 0.35f, 0.20f, 0.21f, 0.25f);  // North
    push_box(v,  0.0f, wy,  4.5f, 9.2f, 4.2f, 0.35f, 0.18f, 0.19f, 0.23f);  // South
    push_box(v, -4.5f, wy,  0.0f, 0.35f, 4.2f, 9.2f, 0.19f, 0.20f, 0.24f);  // West
    push_box(v,  4.5f, wy,  0.0f, 0.35f, 4.2f, 9.2f, 0.19f, 0.20f, 0.24f);  // East

    // Carved stone cornice trim & baseboard
    push_box(v,  0.0f, floor_y + 0.18f, -4.3f, 9.0f, 0.36f, 0.22f, 0.26f, 0.27f, 0.30f);
    push_box(v,  0.0f, floor_y + 4.05f, -4.3f, 9.0f, 0.30f, 0.28f, 0.26f, 0.27f, 0.30f);

    // Eight dungeon stone pillars with capitals & plinths
    const float px_list[4] = {-3.6f, -1.9f, 1.9f, 3.6f};
    const float pz_list[2] = {-3.6f, 3.2f};
    for (float px : px_list) {
        for (float pz : pz_list) {
            push_box(v, px, floor_y + 0.22f, pz, 0.68f, 0.44f, 0.68f, 0.27f, 0.28f, 0.31f);
            push_box(v, px, floor_y + 2.15f, pz, 0.48f, 3.5f, 0.48f, 0.24f, 0.25f, 0.29f);
            push_box(v, px, floor_y + 3.95f, pz, 0.70f, 0.34f, 0.70f, 0.28f, 0.29f, 0.33f);
        }
    }

    // Four dungeon iron torch braziers with glowing embers (flanking the floating screen)
    const float bx[4] = {-1.85f, 1.85f, -2.8f, 2.8f};
    const float bz[4] = {-2.6f, -2.6f, 0.6f, 0.6f};
    for (int i = 0; i < 4; ++i) {
        push_box(v, bx[i], floor_y + 0.55f, bz[i], 0.24f, 1.10f, 0.24f, 0.16f, 0.15f, 0.17f);
        push_box(v, bx[i], floor_y + 1.16f, bz[i], 0.42f, 0.18f, 0.42f, 0.22f, 0.20f, 0.19f);
        // Flame core (bright warm gold/orange)
        push_box(v, bx[i], floor_y + 1.38f, bz[i], 0.20f, 0.30f, 0.20f, 1.00f, 0.62f, 0.12f);
        push_box(v, bx[i], floor_y + 1.56f, bz[i], 0.11f, 0.18f, 0.11f, 1.00f, 0.90f, 0.45f);
    }

    // Golden Triforce-inspired crest high on the north dungeon wall above the screen
    const float ty = floor_y + 3.10f, tz = -4.25f;
    // Top triangle
    push_tri(v, -0.24f, ty, tz, 0.24f, ty, tz, 0.0f, ty + 0.40f, tz, 0, 0, 1, 0.96f, 0.80f, 0.18f);
    // Bottom-left triangle
    push_tri(v, -0.48f, ty - 0.40f, tz, 0.0f, ty - 0.40f, tz, -0.24f, ty, tz, 0, 0, 1, 0.96f, 0.80f, 0.18f);
    // Bottom-right triangle
    push_tri(v, 0.0f, ty - 0.40f, tz, 0.48f, ty - 0.40f, tz, 0.24f, ty, tz, 0, 0, 1, 0.96f, 0.80f, 0.18f);

    return v;
}

// Build Link-themed 6DoF forearm + gauntlet + hand mesh in controller grip space.
// is_right == true: carries a stylized Master-style sword; is_right == false: carries a Hylian-style forearm shield.
std::vector<VrVertex> build_link_hand_mesh(bool is_right) {
    std::vector<VrVertex> v;
    const float side = is_right ? 1.0f : -1.0f;

    // Forest-green Hylian tunic sleeve (upper forearm, extending back +Z toward elbow)
    push_box(v, 0.0f, -0.01f, 0.20f, 0.092f, 0.090f, 0.20f, 0.13f, 0.48f, 0.20f);
    // Tunic cuff fold
    push_box(v, 0.0f, -0.01f, 0.11f, 0.098f, 0.096f, 0.03f, 0.10f, 0.38f, 0.16f);

    // Brown leather bracer / gauntlet around wrist
    push_box(v, 0.0f, -0.008f, 0.065f, 0.082f, 0.078f, 0.085f, 0.44f, 0.26f, 0.12f);
    // Gold wrist buckle accent
    push_box(v, side * 0.042f, -0.008f, 0.065f, 0.008f, 0.032f, 0.032f, 0.88f, 0.72f, 0.22f);

    // Hand palm (warm skin tone)
    push_box(v, 0.0f, -0.005f, -0.005f, 0.072f, 0.062f, 0.075f, 0.88f, 0.70f, 0.54f);
    // Curled fingers gripping handle/hilt
    push_box(v, 0.0f, -0.012f, -0.052f, 0.068f, 0.052f, 0.036f, 0.84f, 0.65f, 0.49f);
    // Thumb on inner side
    push_box(v, -side * 0.038f, 0.018f, -0.025f, 0.026f, 0.028f, 0.048f, 0.86f, 0.68f, 0.52f);

    if (is_right) {
        // Stylized Hylian / Master-inspired sword held in right hand (pointing forward -Z, slightly up)
        // Grip wrapped in dark leather
        push_box(v, 0.0f, 0.0f, -0.02f, 0.028f, 0.034f, 0.13f, 0.22f, 0.28f, 0.42f);
        // Gold pommel
        push_box(v, 0.0f, 0.0f, 0.055f, 0.036f, 0.036f, 0.025f, 0.90f, 0.74f, 0.20f);
        // Winged royal-blue crossguard
        push_box(v, 0.0f, 0.01f, -0.095f, 0.16f, 0.036f, 0.030f, 0.16f, 0.28f, 0.66f);
        push_box(v, 0.0f, 0.01f, -0.095f, 0.034f, 0.042f, 0.034f, 0.92f, 0.76f, 0.22f);  // Gold gem center
        // Polished steel blade
        push_box(v, 0.0f, 0.01f, -0.34f, 0.042f, 0.012f, 0.46f, 0.78f, 0.84f, 0.90f);
        // Blade tip
        push_box(v, 0.0f, 0.01f, -0.59f, 0.024f, 0.010f, 0.06f, 0.85f, 0.90f, 0.96f);
    } else {
        // Stylized Hylian-inspired shield strapped to outer left forearm
        const float sx = -0.075f;
        // Royal blue shield body
        push_box(v, sx, 0.01f, 0.02f, 0.022f, 0.28f, 0.22f, 0.14f, 0.26f, 0.62f);
        // Silver metallic border trim
        push_box(v, sx - 0.004f,  0.145f, 0.02f, 0.026f, 0.024f, 0.24f, 0.74f, 0.78f, 0.84f);
        push_box(v, sx - 0.004f, -0.125f, 0.02f, 0.026f, 0.024f, 0.24f, 0.74f, 0.78f, 0.84f);
        push_box(v, sx - 0.004f,  0.01f, -0.095f, 0.026f, 0.28f, 0.024f, 0.74f, 0.78f, 0.84f);
        push_box(v, sx - 0.004f,  0.01f,  0.135f, 0.026f, 0.28f, 0.024f, 0.74f, 0.78f, 0.84f);
        // Gold crest emblem on outer shield face
        push_box(v, sx - 0.013f, 0.055f, 0.02f, 0.008f, 0.065f, 0.070f, 0.94f, 0.78f, 0.20f);
        // Crimson bird motif accent
        push_box(v, sx - 0.013f, -0.025f, 0.02f, 0.008f, 0.060f, 0.100f, 0.76f, 0.16f, 0.18f);
    }

    return v;
}

constexpr const char* kBlitVert = R"(
attribute vec2 a_pos;
varying vec2 v_uv;
void main() {
    gl_Position = vec4(a_pos, 0.0, 1.0);
    v_uv = a_pos * 0.5 + 0.5;
}
)";

constexpr const char* kBlitFrag = R"(
precision mediump float;
varying vec2 v_uv;
uniform sampler2D u_tex;
void main() {
    gl_FragColor = texture2D(u_tex, v_uv);
}
)";

constexpr const char* kLit3DVert = R"(
attribute vec3 a_pos;
attribute vec3 a_normal;
attribute vec3 a_color;
uniform mat4 u_mvp;
uniform mat4 u_model;
varying vec3 v_normal;
varying vec3 v_color;
varying vec3 v_world;
void main() {
    vec4 world = u_model * vec4(a_pos, 1.0);
    v_world = world.xyz;
    v_normal = normalize((u_model * vec4(a_normal, 0.0)).xyz);
    v_color = a_color;
    gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

constexpr const char* kLit3DFrag = R"(
precision mediump float;
varying vec3 v_normal;
varying vec3 v_color;
varying vec3 v_world;
uniform float u_flicker;
void main() {
    vec3 n = normalize(v_normal);
    vec3 light_dir = normalize(vec3(0.25, 0.85, 0.45));
    float diff = max(dot(n, light_dir), 0.0);
    // Warm dungeon torchlight falloff from front braziers
    float d1 = length(v_world - vec3(-1.85, -0.07, -2.6));
    float d2 = length(v_world - vec3( 1.85, -0.07, -2.6));
    float torch = (1.0 / (1.0 + 0.28 * d1 * d1) + 1.0 / (1.0 + 0.28 * d2 * d2)) * u_flicker;
    vec3 amb = vec3(0.22, 0.24, 0.30);
    vec3 warm = vec3(1.0, 0.68, 0.34) * torch * 0.65;
    vec3 lit = v_color * (amb + vec3(0.62, 0.64, 0.70) * diff + warm);
    gl_FragColor = vec4(min(lit, vec3(1.0)), 1.0);
}
)";

GLuint compile_shader(GLenum type, const char* src) {
    const GLuint s = glCreateShader(type);
    if (!s) return 0;
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint make_blit_program() {
    const GLuint vs = compile_shader(GL_VERTEX_SHADER, kBlitVert);
    const GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kBlitFrag);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    const GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "a_pos");
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

GLuint make_lit3d_program() {
    const GLuint vs = compile_shader(GL_VERTEX_SHADER, kLit3DVert);
    const GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kLit3DFrag);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    const GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "a_pos");
    glBindAttribLocation(prog, 1, "a_normal");
    glBindAttribLocation(prog, 2, "a_color");
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

GLuint upload_mesh(const std::vector<VrVertex>& verts) {
    GLuint vbo = 0;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(VrVertex)), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return vbo;
}

}  // namespace

struct QuestXR::Impl {
    XrInstance xr_instance = XR_NULL_HANDLE;
    XrSystemId system_id = XR_NULL_SYSTEM_ID;
    XrSession session = XR_NULL_HANDLE;
    XrSpace local_space = XR_NULL_HANDLE;
    XrSpace view_space = XR_NULL_HANDLE;
    XrSessionState session_state = XR_SESSION_STATE_UNKNOWN;
    bool session_running = false;
    bool focused = false;

    XrSwapchainData eye_swapchains[2];
    XrSwapchainData hud_swapchain;
    XrView views[2] = {};
    XrFrameState frame_state = {XR_TYPE_FRAME_STATE, nullptr, 0, 0, XR_FALSE};

    // Action set & Touch Plus bindings
    XrActionSet action_set = XR_NULL_HANDLE;
    XrPath hand_paths[2] = {XR_NULL_PATH, XR_NULL_PATH};
    XrAction act_left_stick = XR_NULL_HANDLE;
    XrAction act_right_stick = XR_NULL_HANDLE;
    XrAction act_a = XR_NULL_HANDLE;
    XrAction act_b = XR_NULL_HANDLE;
    XrAction act_x = XR_NULL_HANDLE;
    XrAction act_y = XR_NULL_HANDLE;
    XrAction act_trigger_l = XR_NULL_HANDLE;
    XrAction act_trigger_r = XR_NULL_HANDLE;
    XrAction act_grip_l = XR_NULL_HANDLE;
    XrAction act_grip_r = XR_NULL_HANDLE;
    XrAction act_menu = XR_NULL_HANDLE;
    XrAction act_stick_l_click = XR_NULL_HANDLE;
    XrAction act_stick_r_click = XR_NULL_HANDLE;
    XrAction act_haptic = XR_NULL_HANDLE;
    XrAction act_hand_pose = XR_NULL_HANDLE;
    XrSpace hand_spaces[2] = {XR_NULL_HANDLE, XR_NULL_HANDLE};
    XrPosef hand_poses[2] = {{{0, 0, 0, 1}, {-0.25f, -0.35f, -0.4f}}, {{0, 0, 0, 1}, {0.25f, -0.35f, -0.4f}}};
    bool hand_valid[2] = {false, false};

    bool snap_armed = true;
    bool prev_rstick_click = false;
    bool prev_lstick_click = false;
    float last_raw_yaw_deg = 0.0f;
    float screen_yaw_rad = 0.0f;
    bool screen_yaw_init = false;
    // 6DoF room-scale origin (recentered on startup and on Left Stick Click)
    float origin_x = 0.0f;
    float origin_y = 0.0f;
    float origin_z = 0.0f;
    bool origin_init = false;
    // 6DoF right-hand sword swing detection (active only in 3D gameplay)
    XrVector3f prev_right_hand_pos = {0.0f, 0.0f, 0.0f};
    XrTime prev_hand_time = 0;
    bool prev_right_hand_valid = false;
    int swing_hold_frames = 0;
    int swing_cooldown_frames = 0;
    uint32_t frame_counter = 0;

    bool has_world_frame = false;
    XrView last_world_views[2] = {};

    // Blit & 3D lit VR shaders/meshes
    GLuint blit_prog = 0;
    GLuint blit_vbo = 0;
    GLuint lit_prog = 0;
    GLint loc_mvp = -1;
    GLint loc_model = -1;
    GLint loc_flicker = -1;
    GLuint sanctum_vbo = 0;
    GLsizei sanctum_count = 0;
    GLuint hand_vbo[2] = {0, 0};
    GLsizei hand_count[2] = {0, 0};

    bool create_swapchain(XrSwapchainData& sc, int width, int height, bool with_depth) {
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO, nullptr, 0,
                                 XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT,
                                 GL_RGBA8, 1,
                                 static_cast<uint32_t>(width), static_cast<uint32_t>(height),
                                 1, 1, 1};
        if (XR_FAILED(xrCreateSwapchain(session, &ci, &sc.handle))) return false;
        sc.width = width;
        sc.height = height;

        uint32_t count = 0;
        if (XR_FAILED(xrEnumerateSwapchainImages(sc.handle, 0, &count, nullptr)) || count == 0) return false;
        std::vector<XrSwapchainImageOpenGLESKHR> images(count, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR, nullptr, 0});
        if (XR_FAILED(xrEnumerateSwapchainImages(sc.handle, count, &count, reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data())))) {
            return false;
        }

        sc.buffers.resize(count);
        for (uint32_t i = 0; i < count; ++i) {
            SwapchainBuffer& buf = sc.buffers[i];
            buf.image = images[i].image;
            glGenFramebuffers(1, &buf.fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, buf.fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, buf.image, 0);
            if (with_depth) {
                glGenRenderbuffers(1, &buf.depth_rb);
                glBindRenderbuffer(GL_RENDERBUFFER, buf.depth_rb);
                glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, buf.depth_rb);
            }
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return true;
    }

    void destroy_swapchain(XrSwapchainData& sc) {
        for (SwapchainBuffer& buf : sc.buffers) {
            if (buf.fbo) glDeleteFramebuffers(1, &buf.fbo);
            if (buf.depth_rb) glDeleteRenderbuffers(1, &buf.depth_rb);
        }
        sc.buffers.clear();
        if (sc.handle != XR_NULL_HANDLE) {
            xrDestroySwapchain(sc.handle);
            sc.handle = XR_NULL_HANDLE;
        }
        sc.acquired = false;
    }

    uint32_t acquire_swapchain(XrSwapchainData& sc, int* out_w, int* out_h) {
        if (sc.handle == XR_NULL_HANDLE) return 0;
        if (sc.acquired) {
            if (out_w) *out_w = sc.width;
            if (out_h) *out_h = sc.height;
            return sc.buffers[sc.current_index].fbo;
        }
        XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO, nullptr};
        uint32_t idx = 0;
        if (XR_FAILED(xrAcquireSwapchainImage(sc.handle, &ai, &idx))) return 0;
        XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, nullptr, XR_INFINITE_DURATION};
        if (XR_FAILED(xrWaitSwapchainImage(sc.handle, &wi))) return 0;
        sc.current_index = idx;
        sc.acquired = true;
        if (out_w) *out_w = sc.width;
        if (out_h) *out_h = sc.height;
        return sc.buffers[idx].fbo;
    }

    void release_swapchain(XrSwapchainData& sc) {
        if (!sc.acquired || sc.handle == XR_NULL_HANDLE) return;
        XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO, nullptr};
        xrReleaseSwapchainImage(sc.handle, &ri);
        sc.acquired = false;
    }

    void draw_mesh(GLuint vbo, GLsizei count, const Mat4& vp, const Mat4& model, float flicker) const {
        if (!vbo || count <= 0 || !lit_prog) return;
        const Mat4 mvp = mat4_mul(vp, model);
        glUniformMatrix4fv(loc_mvp, 1, GL_FALSE, mvp.m);
        glUniformMatrix4fv(loc_model, 1, GL_FALSE, model.m);
        glUniform1f(loc_flicker, flicker);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        const GLsizei stride = static_cast<GLsizei>(sizeof(VrVertex));
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(0));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(3 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(6 * sizeof(float)));
        glDrawArrays(GL_TRIANGLES, 0, count);
    }

    // Render tracked 6DoF Link arms, gauntlets, sword (right), and Hylian shield (left) into the currently bound eye FBO.
    void render_link_hands(int eye, bool clear_color_and_sanctum) {
        if (!lit_prog || eye < 0 || eye > 1) return;
        const int w = eye_swapchains[eye].width;
        const int h = eye_swapchains[eye].height;
        const uint32_t fbo = eye_swapchains[eye].buffers[eye_swapchains[eye].current_index].fbo;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glDisable(GL_CULL_FACE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

        if (clear_color_and_sanctum) {
            glClearColor(0.04f, 0.05f, 0.11f, 1.0f);  // Deep Hyrule twilight sky
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        } else {
            glClear(GL_DEPTH_BUFFER_BIT);
        }

        const Mat4 view = mat4_view_from_pose(views[eye].pose);
        const Mat4 proj = mat4_proj_from_fov(views[eye].fov, 0.04f, 40.0f);
        const Mat4 vp = mat4_mul(proj, view);
        const float t = static_cast<float>(frame_counter) * 0.08f;
        const float flicker = 0.88f + 0.12f * std::sin(t) * std::cos(t * 1.7f);

        glUseProgram(lit_prog);
        if (clear_color_and_sanctum) {
            // Rotate sanctum to match recentered screen yaw so the Triforce wall stays behind the floating screen
            const float c = std::cos(screen_yaw_rad), s = std::sin(screen_yaw_rad);
            Mat4 sanctum_model{};
            sanctum_model.m[0] = c;
            sanctum_model.m[2] = -s;
            sanctum_model.m[8] = s;
            sanctum_model.m[10] = c;
            draw_mesh(sanctum_vbo, sanctum_count, vp, sanctum_model, flicker);
        }

        for (int hand = 0; hand < 2; ++hand) {
            if (!hand_valid[hand]) continue;
            const Mat4 model = mat4_from_pose(hand_poses[hand]);
            draw_mesh(hand_vbo[hand], hand_count[hand], vp, model, flicker);
        }

        glDisableVertexAttribArray(0);
        glDisableVertexAttribArray(1);
        glDisableVertexAttribArray(2);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glUseProgram(0);
        glDisable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    bool setup_actions() {
        XrActionSetCreateInfo asci{XR_TYPE_ACTION_SET_CREATE_INFO, nullptr, {}, {}, 0};
        std::strcpy(asci.actionSetName, "gameplay");
        std::strcpy(asci.localizedActionSetName, "Gameplay");
        if (XR_FAILED(xrCreateActionSet(xr_instance, &asci, &action_set))) return false;

        xrStringToPath(xr_instance, "/user/hand/left", &hand_paths[0]);
        xrStringToPath(xr_instance, "/user/hand/right", &hand_paths[1]);

        auto make_act = [&](XrActionType type, const char* name, const char* label, XrAction& out, bool both_hands = false) -> bool {
            XrActionCreateInfo ci{XR_TYPE_ACTION_CREATE_INFO, nullptr, {}, type,
                                  both_hands ? 2u : 0u, both_hands ? hand_paths : nullptr, {}};
            std::strncpy(ci.actionName, name, XR_MAX_ACTION_NAME_SIZE - 1);
            std::strncpy(ci.localizedActionName, label, XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
            return XR_SUCCEEDED(xrCreateAction(action_set, &ci, &out));
        };

        if (!make_act(XR_ACTION_TYPE_VECTOR2F_INPUT, "left_stick", "Move", act_left_stick)) return false;
        if (!make_act(XR_ACTION_TYPE_VECTOR2F_INPUT, "right_stick", "Turn / Aim", act_right_stick)) return false;
        if (!make_act(XR_ACTION_TYPE_BOOLEAN_INPUT, "btn_a", "A Button", act_a)) return false;
        if (!make_act(XR_ACTION_TYPE_BOOLEAN_INPUT, "btn_b", "B Button", act_b)) return false;
        if (!make_act(XR_ACTION_TYPE_BOOLEAN_INPUT, "btn_x", "X Button", act_x)) return false;
        if (!make_act(XR_ACTION_TYPE_BOOLEAN_INPUT, "btn_y", "Y Button", act_y)) return false;
        if (!make_act(XR_ACTION_TYPE_FLOAT_INPUT, "trigger_l", "Left Trigger", act_trigger_l)) return false;
        if (!make_act(XR_ACTION_TYPE_FLOAT_INPUT, "trigger_r", "Right Trigger", act_trigger_r)) return false;
        if (!make_act(XR_ACTION_TYPE_FLOAT_INPUT, "grip_l", "Left Grip", act_grip_l)) return false;
        if (!make_act(XR_ACTION_TYPE_FLOAT_INPUT, "grip_r", "Right Grip", act_grip_r)) return false;
        if (!make_act(XR_ACTION_TYPE_BOOLEAN_INPUT, "btn_menu", "Menu", act_menu)) return false;
        if (!make_act(XR_ACTION_TYPE_BOOLEAN_INPUT, "stick_l_click", "Recenter View", act_stick_l_click)) return false;
        if (!make_act(XR_ACTION_TYPE_BOOLEAN_INPUT, "stick_r_click", "Toggle FP / 3P VR", act_stick_r_click)) return false;
        if (!make_act(XR_ACTION_TYPE_VIBRATION_OUTPUT, "haptic", "Haptic Feedback", act_haptic, true)) return false;
        if (!make_act(XR_ACTION_TYPE_POSE_INPUT, "hand_pose", "Hand Pose", act_hand_pose, true)) return false;

        XrPath profile = XR_NULL_PATH;
        xrStringToPath(xr_instance, "/interaction_profiles/oculus/touch_controller", &profile);

        std::vector<XrActionSuggestedBinding> bindings;
        auto bind = [&](XrAction act, const char* path_str) {
            XrPath p = XR_NULL_PATH;
            if (XR_SUCCEEDED(xrStringToPath(xr_instance, path_str, &p))) {
                bindings.push_back({act, p});
            }
        };

        bind(act_left_stick, "/user/hand/left/input/thumbstick");
        bind(act_right_stick, "/user/hand/right/input/thumbstick");
        bind(act_a, "/user/hand/right/input/a/click");
        bind(act_b, "/user/hand/right/input/b/click");
        bind(act_x, "/user/hand/left/input/x/click");
        bind(act_y, "/user/hand/left/input/y/click");
        bind(act_trigger_l, "/user/hand/left/input/trigger/value");
        bind(act_trigger_r, "/user/hand/right/input/trigger/value");
        bind(act_grip_l, "/user/hand/left/input/squeeze/value");
        bind(act_grip_r, "/user/hand/right/input/squeeze/value");
        bind(act_menu, "/user/hand/left/input/menu/click");
        bind(act_stick_l_click, "/user/hand/left/input/thumbstick/click");
        bind(act_stick_r_click, "/user/hand/right/input/thumbstick/click");
        bind(act_haptic, "/user/hand/left/output/haptic");
        bind(act_haptic, "/user/hand/right/output/haptic");
        bind(act_hand_pose, "/user/hand/left/input/grip/pose");
        bind(act_hand_pose, "/user/hand/right/input/grip/pose");

        XrInteractionProfileSuggestedBinding suggested{
            XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING, nullptr, profile,
            static_cast<uint32_t>(bindings.size()), bindings.data()};
        if (XR_FAILED(xrSuggestInteractionProfileBindings(xr_instance, &suggested))) return false;

        XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO, nullptr, 1, &action_set};
        if (XR_FAILED(xrAttachSessionActionSets(session, &attach))) return false;

        for (int hand = 0; hand < 2; ++hand) {
            XrActionSpaceCreateInfo sp{XR_TYPE_ACTION_SPACE_CREATE_INFO, nullptr, act_hand_pose, hand_paths[hand],
                                       {{0, 0, 0, 1}, {0, 0, 0}}};
            xrCreateActionSpace(session, &sp, &hand_spaces[hand]);
        }
        return true;
    }

    static uint32_t cb_begin_eye(void* user, int eye, int* w, int* h) {
        auto* self = static_cast<Impl*>(user);
        if (eye < 0 || eye > 1) return 0;
        return self->acquire_swapchain(self->eye_swapchains[eye], w, h);
    }
    static void cb_end_eye(void* user, int eye) {
        auto* self = static_cast<Impl*>(user);
        if (eye < 0 || eye > 1) return;
        // In First-Person VR gameplay, render Link's tracked 6DoF arms/hands/sword/shield right in front of the player.
        if (VrState::get().mode == VrCameraMode::kFirstPerson) {
            self->render_link_hands(eye, false);
        }
        self->release_swapchain(self->eye_swapchains[eye]);
    }
    static uint32_t cb_begin_hud(void* user, int* w, int* h) {
        auto* self = static_cast<Impl*>(user);
        return self->acquire_swapchain(self->hud_swapchain, w, h);
    }
    static void cb_end_hud(void* user) {
        auto* self = static_cast<Impl*>(user);
        self->release_swapchain(self->hud_swapchain);
    }
    static void cb_haptics(void* user, float left, float right, float seconds) {
        auto* self = static_cast<Impl*>(user);
        if (!self->session_running || self->act_haptic == XR_NULL_HANDLE) return;
        const XrDuration dur = static_cast<XrDuration>(std::clamp(seconds, 0.02f, 2.0f) * 1e9f);
        const float amps[2] = {std::clamp(left, 0.0f, 1.0f), std::clamp(right, 0.0f, 1.0f)};
        for (int hand = 0; hand < 2; ++hand) {
            XrHapticActionInfo hi{XR_TYPE_HAPTIC_ACTION_INFO, nullptr, self->act_haptic, self->hand_paths[hand]};
            if (amps[hand] > 0.01f) {
                XrHapticVibration vib{XR_TYPE_HAPTIC_VIBRATION, nullptr, dur, XR_FREQUENCY_UNSPECIFIED, amps[hand]};
                xrApplyHapticFeedback(self->session, &hi, reinterpret_cast<const XrHapticBaseHeader*>(&vib));
            } else {
                xrStopHapticFeedback(self->session, &hi);
            }
        }
    }
};

QuestXR& QuestXR::instance() {
    static QuestXR xr;
    return xr;
}

QuestXR::~QuestXR() { stop(); }

bool QuestXR::start(std::string& error) {
    if (impl_) return true;
    auto* d = new Impl();

#if defined(__ANDROID__)
    PFN_xrInitializeLoaderKHR init_loader = nullptr;
    if (XR_SUCCEEDED(xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR",
                                           reinterpret_cast<PFN_xrVoidFunction*>(&init_loader))) &&
        init_loader) {
        JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
        JavaVM* vm = nullptr;
        if (env) env->GetJavaVM(&vm);
        jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
        XrLoaderInitInfoAndroidKHR loader_info{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR, nullptr, vm, activity};
        init_loader(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&loader_info));
        if (env && activity) env->DeleteLocalRef(activity);
    }
#endif

    std::vector<const char*> extensions;
    extensions.push_back(XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME);
#if defined(__ANDROID__)
    extensions.push_back(XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME);
#endif

    XrInstanceCreateInfo ici{XR_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, {}, 0, nullptr,
                             static_cast<uint32_t>(extensions.size()), extensions.data()};
    std::strcpy(ici.applicationInfo.applicationName, "Dungeons of Infinity VR");
    ici.applicationInfo.applicationVersion = 1;
    std::strcpy(ici.applicationInfo.engineName, "BeyondVR");
    ici.applicationInfo.engineVersion = 1;
    ici.applicationInfo.apiVersion = XR_CURRENT_API_VERSION;

#if defined(__ANDROID__)
    JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    JavaVM* vm = nullptr;
    if (env) env->GetJavaVM(&vm);
    jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
    XrInstanceCreateInfoAndroidKHR android_ici{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR, nullptr, vm, activity};
    ici.next = &android_ici;
#endif

    if (XR_FAILED(xrCreateInstance(&ici, &d->xr_instance))) {
#if defined(__ANDROID__)
        if (env && activity) env->DeleteLocalRef(activity);
#endif
        delete d;
        error = "OpenXR: failed to create XrInstance";
        return false;
    }
#if defined(__ANDROID__)
    if (env && activity) env->DeleteLocalRef(activity);
#endif

    XrSystemGetInfo sgi{XR_TYPE_SYSTEM_GET_INFO, nullptr, XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
    if (XR_FAILED(xrGetSystem(d->xr_instance, &sgi, &d->system_id))) {
        xrDestroyInstance(d->xr_instance);
        delete d;
        error = "OpenXR: no HMD system available";
        return false;
    }

    PFN_xrGetOpenGLESGraphicsRequirementsKHR get_reqs = nullptr;
    if (XR_SUCCEEDED(xrGetInstanceProcAddr(d->xr_instance, "xrGetOpenGLESGraphicsRequirementsKHR",
                                           reinterpret_cast<PFN_xrVoidFunction*>(&get_reqs))) &&
        get_reqs) {
        XrGraphicsRequirementsOpenGLESKHR reqs{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR, nullptr, 0, 0};
        get_reqs(d->xr_instance, d->system_id, &reqs);
    }

    XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO, nullptr, 0, d->system_id};
#if defined(__ANDROID__)
    XrGraphicsBindingOpenGLESAndroidKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR, nullptr,
                                                eglGetCurrentDisplay(), static_cast<EGLConfig>(nullptr),
                                                eglGetCurrentContext()};
    EGLint cfg_id = 0;
    if (eglQueryContext(binding.display, binding.context, EGL_CONFIG_ID, &cfg_id)) {
        const EGLint attrs[] = {EGL_CONFIG_ID, cfg_id, EGL_NONE};
        EGLint num = 0;
        eglChooseConfig(binding.display, attrs, &binding.config, 1, &num);
    }
    sci.next = &binding;
#endif
    if (XR_FAILED(xrCreateSession(d->xr_instance, &sci, &d->session))) {
        xrDestroyInstance(d->xr_instance);
        delete d;
        error = "OpenXR: failed to create EGL-bound XrSession";
        return false;
    }

    XrReferenceSpaceCreateInfo rsci{XR_TYPE_REFERENCE_SPACE_CREATE_INFO, nullptr, XR_REFERENCE_SPACE_TYPE_LOCAL,
                                    {{0, 0, 0, 1}, {0, 0, 0}}};
    xrCreateReferenceSpace(d->session, &rsci, &d->local_space);
    rsci.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    xrCreateReferenceSpace(d->session, &rsci, &d->view_space);

    uint32_t view_count = 0;
    xrEnumerateViewConfigurationViews(d->xr_instance, d->system_id, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                      0, &view_count, nullptr);
    std::vector<XrViewConfigurationView> view_configs(std::max(view_count, 2u),
                                                      {XR_TYPE_VIEW_CONFIGURATION_VIEW, nullptr, 0, 0, 0, 0, 0, 0});
    xrEnumerateViewConfigurationViews(d->xr_instance, d->system_id, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                      static_cast<uint32_t>(view_configs.size()), &view_count, view_configs.data());

    for (int eye = 0; eye < 2; ++eye) {
        const int w = std::min(static_cast<int>(view_configs[static_cast<size_t>(eye)].recommendedImageRectWidth), 1680);
        const int h = std::min(static_cast<int>(view_configs[static_cast<size_t>(eye)].recommendedImageRectHeight), 1680);
        if (!d->create_swapchain(d->eye_swapchains[eye], w > 0 ? w : 1440, h > 0 ? h : 1440, true)) {
            error = "OpenXR: failed to create stereo eye swapchain";
            impl_ = d;
            stop();
            return false;
        }
    }
    if (!d->create_swapchain(d->hud_swapchain, kHudWidth, kHudHeight, false)) {
        error = "OpenXR: failed to create HUD quad layer swapchain";
        impl_ = d;
        stop();
        return false;
    }

    d->setup_actions();

    d->blit_prog = make_blit_program();
    constexpr float kQuad[] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};
    glGenBuffers(1, &d->blit_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, d->blit_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuad), kQuad, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    d->lit_prog = make_lit3d_program();
    if (d->lit_prog) {
        d->loc_mvp = glGetUniformLocation(d->lit_prog, "u_mvp");
        d->loc_model = glGetUniformLocation(d->lit_prog, "u_model");
        d->loc_flicker = glGetUniformLocation(d->lit_prog, "u_flicker");
    }
    const std::vector<VrVertex> sanctum = build_sanctum_mesh();
    d->sanctum_vbo = upload_mesh(sanctum);
    d->sanctum_count = static_cast<GLsizei>(sanctum.size());
    for (int hand = 0; hand < 2; ++hand) {
        const std::vector<VrVertex> hm = build_link_hand_mesh(hand == 1);
        d->hand_vbo[hand] = upload_mesh(hm);
        d->hand_count[hand] = static_cast<GLsizei>(hm.size());
    }

    impl_ = d;

    VrState& vr = VrState::get();
    vr.active = true;
    vr.callbacks.user = d;
    vr.callbacks.begin_eye = &Impl::cb_begin_eye;
    vr.callbacks.end_eye = &Impl::cb_end_eye;
    vr.callbacks.begin_hud = &Impl::cb_begin_hud;
    vr.callbacks.end_hud = &Impl::cb_end_hud;
    vr.callbacks.apply_haptics = &Impl::cb_haptics;
    return true;
}

void QuestXR::stop() {
    if (!impl_) return;
    VrState& vr = VrState::get();
    vr.active = false;
    vr.frame_open = false;
    vr.should_render = false;
    vr.callbacks = {};
    vr.input = {};

    if (impl_->sanctum_vbo) glDeleteBuffers(1, &impl_->sanctum_vbo);
    for (int hand = 0; hand < 2; ++hand) {
        if (impl_->hand_vbo[hand]) glDeleteBuffers(1, &impl_->hand_vbo[hand]);
        if (impl_->hand_spaces[hand] != XR_NULL_HANDLE) xrDestroySpace(impl_->hand_spaces[hand]);
    }
    if (impl_->lit_prog) glDeleteProgram(impl_->lit_prog);
    if (impl_->blit_vbo) glDeleteBuffers(1, &impl_->blit_vbo);
    if (impl_->blit_prog) glDeleteProgram(impl_->blit_prog);
    impl_->destroy_swapchain(impl_->eye_swapchains[0]);
    impl_->destroy_swapchain(impl_->eye_swapchains[1]);
    impl_->destroy_swapchain(impl_->hud_swapchain);
    if (impl_->action_set != XR_NULL_HANDLE) xrDestroyActionSet(impl_->action_set);
    if (impl_->local_space != XR_NULL_HANDLE) xrDestroySpace(impl_->local_space);
    if (impl_->view_space != XR_NULL_HANDLE) xrDestroySpace(impl_->view_space);
    if (impl_->session != XR_NULL_HANDLE) xrDestroySession(impl_->session);
    if (impl_->xr_instance != XR_NULL_HANDLE) xrDestroyInstance(impl_->xr_instance);
    delete impl_;
    impl_ = nullptr;
}

bool QuestXR::is_running() const { return impl_ && impl_->session_running; }

void QuestXR::begin_frame() {
    if (!impl_) return;
    VrState& vr = VrState::get();
    if (vr.frame_open) return;

    XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER, nullptr, {}};
    while (xrPollEvent(impl_->xr_instance, &ev) == XR_SUCCESS) {
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            const auto* sc = reinterpret_cast<const XrEventDataSessionStateChanged*>(&ev);
            impl_->session_state = sc->state;
            if (sc->state == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo sbi{XR_TYPE_SESSION_BEGIN_INFO, nullptr, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
                if (XR_SUCCEEDED(xrBeginSession(impl_->session, &sbi))) {
                    impl_->session_running = true;
                }
            } else if (sc->state == XR_SESSION_STATE_STOPPING) {
                xrEndSession(impl_->session);
                impl_->session_running = false;
            }
            impl_->focused = (sc->state == XR_SESSION_STATE_FOCUSED);
        }
        ev = {XR_TYPE_EVENT_DATA_BUFFER, nullptr, {}};
    }

    vr.active = impl_->session_running;
    vr.rendered_world = false;
    vr.rendered_hud = false;
    if (!impl_->session_running) return;

    XrFrameWaitInfo fwi{XR_TYPE_FRAME_WAIT_INFO, nullptr};
    impl_->frame_state = {XR_TYPE_FRAME_STATE, nullptr, 0, 0, XR_FALSE};
    if (XR_FAILED(xrWaitFrame(impl_->session, &fwi, &impl_->frame_state))) return;

    XrFrameBeginInfo fbi{XR_TYPE_FRAME_BEGIN_INFO, nullptr};
    if (XR_FAILED(xrBeginFrame(impl_->session, &fbi))) return;

    vr.frame_open = true;
    vr.should_render = (impl_->frame_state.shouldRender == XR_TRUE);
    impl_->frame_counter++;

    if (vr.should_render) {
        XrViewLocateInfo vli{XR_TYPE_VIEW_LOCATE_INFO, nullptr, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                             impl_->frame_state.predictedDisplayTime, impl_->local_space};
        XrViewState vs{XR_TYPE_VIEW_STATE, nullptr, 0};
        uint32_t count = 2;
        impl_->views[0] = {XR_TYPE_VIEW, nullptr, {{0, 0, 0, 1}, {0, 0, 0}}, {}};
        impl_->views[1] = {XR_TYPE_VIEW, nullptr, {{0, 0, 0, 1}, {0, 0, 0}}, {}};
        if (XR_SUCCEEDED(xrLocateViews(impl_->session, &vli, &vs, 2, &count, impl_->views)) && count == 2) {
            float raw_yaw = 0.0f, raw_pitch = 0.0f, raw_roll = 0.0f;
            quat_to_camera_angles(impl_->views[0].pose.orientation, raw_yaw, raw_pitch, raw_roll);
            impl_->last_raw_yaw_deg = raw_yaw;
            if (!impl_->screen_yaw_init) {
                impl_->screen_yaw_rad = -raw_yaw * (kPi / 180.0f);
                impl_->screen_yaw_init = true;
            }
            const float mid_x = 0.5f * (impl_->views[0].pose.position.x + impl_->views[1].pose.position.x);
            const float mid_y = 0.5f * (impl_->views[0].pose.position.y + impl_->views[1].pose.position.y);
            const float mid_z = 0.5f * (impl_->views[0].pose.position.z + impl_->views[1].pose.position.z);
            if (!impl_->origin_init) {
                impl_->origin_x = mid_x;
                impl_->origin_y = mid_y;
                impl_->origin_z = mid_z;
                impl_->origin_init = true;
            }
            const float total_yaw = wrap_angle_deg((raw_yaw - vr.base_yaw_deg) + vr.snap_yaw_deg);
            const float frame_yaw_rad = (vr.snap_yaw_deg - vr.base_yaw_deg) * (kPi / 180.0f);
            const float cf = std::cos(frame_yaw_rad);
            const float sf = std::sin(frame_yaw_rad);

            for (int eye = 0; eye < 2; ++eye) {
                const XrView& xv = impl_->views[eye];
                VrEyePose& out = vr.eyes[eye];
                out.pos_x = xv.pose.position.x;
                out.pos_y = xv.pose.position.y;
                out.pos_z = xv.pose.position.z;
                // Full 6DoF per-eye offset in meters (head translation + true 3D IPD), rotated into Hyrule world axes.
                const float rx = xv.pose.position.x - impl_->origin_x;
                const float ry = xv.pose.position.y - impl_->origin_y;
                const float rz = xv.pose.position.z - impl_->origin_z;
                out.world_offset_x = rx * cf - rz * sf;
                out.world_offset_y = rx * sf + rz * cf;
                out.world_offset_z = ry;
                out.yaw_deg = total_yaw;
                out.pitch_deg = raw_pitch;
                out.roll_deg = raw_roll;
                out.fov = {xv.fov.angleLeft, xv.fov.angleRight, xv.fov.angleUp, xv.fov.angleDown};
                out.width = impl_->eye_swapchains[eye].width;
                out.height = impl_->eye_swapchains[eye].height;
            }
        }

        // Locate both Quest Touch Plus controllers in LOCAL space for 6DoF Link arms & hands.
        for (int hand = 0; hand < 2; ++hand) {
            impl_->hand_valid[hand] = false;
            if (impl_->hand_spaces[hand] == XR_NULL_HANDLE) continue;
            XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION, nullptr, 0, {{0, 0, 0, 1}, {0, 0, 0}}};
            if (XR_SUCCEEDED(xrLocateSpace(impl_->hand_spaces[hand], impl_->local_space,
                                           impl_->frame_state.predictedDisplayTime, &loc))) {
                const XrSpaceLocationFlags need = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
                if ((loc.locationFlags & need) == need) {
                    impl_->hand_poses[hand] = loc.pose;
                    impl_->hand_valid[hand] = true;
                }
            }
        }
    }

    poll_input();
}

void QuestXR::poll_input() {
    if (!impl_ || !impl_->session_running || impl_->action_set == XR_NULL_HANDLE) return;
    VrState& vr = VrState::get();

    XrActiveActionSet aas{impl_->action_set, XR_NULL_PATH};
    XrActionsSyncInfo asi{XR_TYPE_ACTIONS_SYNC_INFO, nullptr, 1, &aas};
    if (XR_FAILED(xrSyncActions(impl_->session, &asi))) return;

    auto read_bool = [&](XrAction act) -> bool {
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO, nullptr, act, XR_NULL_PATH};
        XrActionStateBoolean st{XR_TYPE_ACTION_STATE_BOOLEAN, nullptr, XR_FALSE, XR_FALSE, 0, XR_FALSE};
        return XR_SUCCEEDED(xrGetActionStateBoolean(impl_->session, &gi, &st)) && st.isActive && st.currentState;
    };
    auto read_float = [&](XrAction act) -> float {
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO, nullptr, act, XR_NULL_PATH};
        XrActionStateFloat st{XR_TYPE_ACTION_STATE_FLOAT, nullptr, 0.0f, XR_FALSE, 0, XR_FALSE};
        return (XR_SUCCEEDED(xrGetActionStateFloat(impl_->session, &gi, &st)) && st.isActive) ? st.currentState : 0.0f;
    };
    auto read_vec2 = [&](XrAction act, float& out_x, float& out_y) {
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO, nullptr, act, XR_NULL_PATH};
        XrActionStateVector2f st{XR_TYPE_ACTION_STATE_VECTOR2F, nullptr, {0.0f, 0.0f}, XR_FALSE, 0, XR_FALSE};
        if (XR_SUCCEEDED(xrGetActionStateVector2f(impl_->session, &gi, &st)) && st.isActive) {
            out_x = st.currentState.x;
            out_y = -st.currentState.y;  // OpenXR +Y is up; GameMaker +Y is down
        } else {
            out_x = 0.0f;
            out_y = 0.0f;
        }
    };

    VrControllerInput in{};
    in.connected = true;
    read_vec2(impl_->act_left_stick, in.left_x, in.left_y);
    read_vec2(impl_->act_right_stick, in.right_x, in.right_y);
    in.left_trigger = read_float(impl_->act_trigger_l);
    in.right_trigger = read_float(impl_->act_trigger_r);
    const float grip_l = read_float(impl_->act_grip_l);
    const float grip_r = read_float(impl_->act_grip_r);

    // Right-stick horizontal snap-turning (30-degree steps) for VR comfort.
    if (impl_->snap_armed) {
        if (in.right_x > kSnapTurnThreshold) {
            vr.snap_yaw_deg = wrap_angle_deg(vr.snap_yaw_deg + kSnapTurnStepDeg);
            impl_->snap_armed = false;
        } else if (in.right_x < -kSnapTurnThreshold) {
            vr.snap_yaw_deg = wrap_angle_deg(vr.snap_yaw_deg - kSnapTurnStepDeg);
            impl_->snap_armed = false;
        }
    } else if (std::fabs(in.right_x) < kSnapTurnReset) {
        impl_->snap_armed = true;
    }

    // Right-stick click toggles First-Person VR <-> Directly-Behind-Link Third-Person VR.
    const bool rstick_click = read_bool(impl_->act_stick_r_click);
    if (rstick_click && !impl_->prev_rstick_click) {
        vr.mode = (vr.mode == VrCameraMode::kBehindLink) ? VrCameraMode::kFirstPerson : VrCameraMode::kBehindLink;
        apply_haptics(0.0f, 0.35f, 0.06f);
    }
    impl_->prev_rstick_click = rstick_click;

    // Left-stick click recenters HMD yaw, 6DoF room-scale origin, and floating screen directly ahead.
    const bool lstick_click = read_bool(impl_->act_stick_l_click);
    if (lstick_click && !impl_->prev_lstick_click) {
        vr.base_yaw_deg = impl_->last_raw_yaw_deg;
        vr.snap_yaw_deg = 0.0f;
        impl_->screen_yaw_rad = -impl_->last_raw_yaw_deg * (kPi / 180.0f);
        impl_->origin_x = 0.5f * (impl_->views[0].pose.position.x + impl_->views[1].pose.position.x);
        impl_->origin_y = 0.5f * (impl_->views[0].pose.position.y + impl_->views[1].pose.position.y);
        impl_->origin_z = 0.5f * (impl_->views[0].pose.position.z + impl_->views[1].pose.position.z);
        impl_->origin_init = true;
        apply_haptics(0.35f, 0.0f, 0.06f);
    }
    impl_->prev_lstick_click = lstick_click;

    uint32_t mask = 0;
    // GameMaker/engine convention (controller_kinds.h): gp_face1=B (back), gp_face2=A (confirm), gp_face3=X, gp_face4=Y
    if (read_bool(impl_->act_b)) mask |= (1u << 0);        // gp_face1 (B)
    if (read_bool(impl_->act_a)) mask |= (1u << 1);        // gp_face2 (A)
    if (read_bool(impl_->act_x)) mask |= (1u << 2);        // gp_face3 (X)
    if (read_bool(impl_->act_y)) mask |= (1u << 3);        // gp_face4 (Y)
    if (grip_l > 0.5f) mask |= (1u << 4);                  // gp_shoulderl (L)
    if (grip_r > 0.5f) mask |= (1u << 5);                  // gp_shoulderr (R)
    if (in.left_trigger > 0.5f) mask |= (1u << 6);         // gp_shoulderlb (ZL)
    if (in.right_trigger > 0.5f) mask |= (1u << 7);        // gp_shoulderrb (ZR)
    if (read_bool(impl_->act_menu)) mask |= (1u << 9);     // gp_start (Menu)
    if (in.left_y < -0.6f) mask |= (1u << 12);             // gp_padu
    if (in.left_y > 0.6f) mask |= (1u << 13);              // gp_padd
    if (in.left_x < -0.6f) mask |= (1u << 14);             // gp_padl
    if (in.left_x > 0.6f) mask |= (1u << 15);              // gp_padr

    // 6DoF physical sword swing (right Touch Plus hand) during active 3D gameplay.
    if (impl_->swing_cooldown_frames > 0) --impl_->swing_cooldown_frames;
    if (impl_->swing_hold_frames > 0) {
        --impl_->swing_hold_frames;
        mask |= (1u << 0);  // gp_face1 (B = Sword)
    }
    if (impl_->has_world_frame && impl_->hand_valid[1]) {
        const XrVector3f cur = impl_->hand_poses[1].position;
        const XrTime now = impl_->frame_state.predictedDisplayTime;
        if (impl_->prev_right_hand_valid && now > impl_->prev_hand_time) {
            const float dt = static_cast<float>(now - impl_->prev_hand_time) * 1e-9f;
            if (dt > 0.002f && dt < 0.15f) {
                const float dx = cur.x - impl_->prev_right_hand_pos.x;
                const float dy = cur.y - impl_->prev_right_hand_pos.y;
                const float dz = cur.z - impl_->prev_right_hand_pos.z;
                const float speed = std::sqrt(dx * dx + dy * dy + dz * dz) / dt;
                if (speed > 1.75f && impl_->swing_cooldown_frames == 0) {
                    mask |= (1u << 0);  // gp_face1 (B = Sword)
                    impl_->swing_hold_frames = 5;
                    impl_->swing_cooldown_frames = 18;
                    apply_haptics(0.0f, 0.55f, 0.065f);
                }
            }
        }
        impl_->prev_right_hand_pos = cur;
        impl_->prev_hand_time = now;
        impl_->prev_right_hand_valid = true;
    } else {
        impl_->prev_right_hand_valid = false;
    }

    in.buttons = mask;
    vr.input = in;
}

void QuestXR::end_frame(uint32_t fallback_texture, int fallback_width, int fallback_height) {
    if (!impl_) return;
    VrState& vr = VrState::get();
    if (!vr.frame_open) return;

    std::vector<const XrCompositionLayerBaseHeader*> layers;

    XrCompositionLayerProjectionView proj_views[2] = {};
    XrCompositionLayerProjection proj_layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION, nullptr, 0,
                                            impl_->local_space, 2, proj_views};

    const bool submit_world = vr.should_render && (vr.rendered_world || (impl_->has_world_frame && fallback_texture == 0));
    if (vr.rendered_world) {
        impl_->has_world_frame = true;
        impl_->last_world_views[0] = impl_->views[0];
        impl_->last_world_views[1] = impl_->views[1];
    } else if (fallback_texture != 0) {
        impl_->has_world_frame = false;
    }

    if (submit_world) {
        for (int eye = 0; eye < 2; ++eye) {
            impl_->release_swapchain(impl_->eye_swapchains[eye]);
            proj_views[eye].type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
            proj_views[eye].pose = impl_->last_world_views[eye].pose;
            proj_views[eye].fov = impl_->last_world_views[eye].fov;
            proj_views[eye].subImage.swapchain = impl_->eye_swapchains[eye].handle;
            proj_views[eye].subImage.imageRect = {{0, 0},
                                                  {impl_->eye_swapchains[eye].width, impl_->eye_swapchains[eye].height}};
            proj_views[eye].subImage.imageArrayIndex = 0;
        }
        layers.push_back(reinterpret_cast<const XrCompositionLayerBaseHeader*>(&proj_layer));
    } else if (vr.should_render) {
        // Startup / Title / Menu VR Environment: render the 360-degree torchlit Hyrule Dungeon Sanctum
        // and tracked 6DoF Link arms/hands/sword/shield into both stereo eyes behind the floating screen!
        bool sanctum_ok = true;
        for (int eye = 0; eye < 2; ++eye) {
            int ew = 0, eh = 0;
            if (impl_->acquire_swapchain(impl_->eye_swapchains[eye], &ew, &eh)) {
                impl_->render_link_hands(eye, true);
                impl_->release_swapchain(impl_->eye_swapchains[eye]);
                proj_views[eye].type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
                proj_views[eye].pose = impl_->views[eye].pose;
                proj_views[eye].fov = impl_->views[eye].fov;
                proj_views[eye].subImage.swapchain = impl_->eye_swapchains[eye].handle;
                proj_views[eye].subImage.imageRect = {{0, 0}, {ew, eh}};
                proj_views[eye].subImage.imageArrayIndex = 0;
            } else {
                sanctum_ok = false;
            }
        }
        if (sanctum_ok) {
            layers.push_back(reinterpret_cast<const XrCompositionLayerBaseHeader*>(&proj_layer));
        }
    }

    // Blit flat 2D title/menu screen into the world-locked floating cinema screen Quad Layer.
    if (vr.should_render && !submit_world && !vr.rendered_hud && fallback_texture != 0 && fallback_width > 0 && fallback_height > 0 && impl_->blit_prog) {
        int hw = 0, hh = 0;
        const uint32_t fbo = impl_->acquire_swapchain(impl_->hud_swapchain, &hw, &hh);
        if (fbo) {
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glViewport(0, 0, hw, hh);
            glDisable(GL_SCISSOR_TEST);
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_BLEND);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            glUseProgram(impl_->blit_prog);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, fallback_texture);
            glBindBuffer(GL_ARRAY_BUFFER, impl_->blit_vbo);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glDisableVertexAttribArray(0);
            glUseProgram(0);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            impl_->release_swapchain(impl_->hud_swapchain);
            vr.rendered_hud = true;
        }
    }

    // World-locked floating cinema screen in LOCAL space (eliminates head-locked motion sickness!).
    // During menus/intro: floats 2.1m ahead at comfortable eye level inside the 3D Dungeon Sanctum.
    // During 3D gameplay: HUD floats softly in LOCAL space at 1.6m ahead (recenterable with Left Stick Click).
    // During 3D gameplay, gently lazy-follow head yaw in LOCAL space if the player turns >25 deg away,
    // so the HUD never gets stranded behind you while still avoiding head-locked motion sickness.
    // During intro/menus (!submit_world), the cinema screen stays 100% stationary in LOCAL space.
    if (submit_world) {
        const float target_yaw = -impl_->last_raw_yaw_deg * (kPi / 180.0f);
        float diff = target_yaw - impl_->screen_yaw_rad;
        while (diff > kPi) diff -= 2.0f * kPi;
        while (diff < -kPi) diff += 2.0f * kPi;
        if (std::fabs(diff) > 0.44f) {
            impl_->screen_yaw_rad += diff * 0.06f;
        }
    }
    const float dist = submit_world ? 1.65f : 2.15f;
    const float sy = std::sin(impl_->screen_yaw_rad);
    const float cy = std::cos(impl_->screen_yaw_rad);
    const float half_yaw = impl_->screen_yaw_rad * 0.5f;
    const XrPosef quad_pose{
        {0.0f, std::sin(half_yaw), 0.0f, std::cos(half_yaw)},
        {-dist * sy, submit_world ? -0.05f : 0.05f, -dist * cy},
    };
    const XrExtent2Df quad_size = submit_world ? XrExtent2Df{1.55f, 0.87f} : XrExtent2Df{2.10f, 1.18f};

    XrCompositionLayerQuad hud_layer{XR_TYPE_COMPOSITION_LAYER_QUAD, nullptr,
                                     XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT,
                                     impl_->local_space, XR_EYE_VISIBILITY_BOTH,
                                     {impl_->hud_swapchain.handle, {{0, 0}, {kHudWidth, kHudHeight}}, 0},
                                     quad_pose, quad_size};

    if (vr.should_render && vr.rendered_hud) {
        impl_->release_swapchain(impl_->hud_swapchain);
        layers.push_back(reinterpret_cast<const XrCompositionLayerBaseHeader*>(&hud_layer));
    }

    XrFrameEndInfo fei{XR_TYPE_FRAME_END_INFO, nullptr,
                       impl_->frame_state.predictedDisplayTime,
                       XR_ENVIRONMENT_BLEND_MODE_OPAQUE,
                       static_cast<uint32_t>(layers.size()),
                       layers.empty() ? nullptr : layers.data()};
    xrEndFrame(impl_->session, &fei);
    vr.frame_open = false;
}

void QuestXR::apply_haptics(float left, float right, float seconds) {
    if (!impl_) return;
    Impl::cb_haptics(impl_, left, right, seconds);
}

}  // namespace beyond

#endif
