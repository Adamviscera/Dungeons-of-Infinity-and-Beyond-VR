#include "system/quest_vr_assets.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(BEYOND_QUEST_VR)
#include <GLES2/gl2.h>
#endif

namespace beyond {
namespace vr_assets {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kRadToDeg = 180.0f / kPi;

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
    push_quad(out, x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1, 0, 0, 1, r, g, b);
    push_quad(out, x1, y0, z0, x0, y0, z0, x0, y1, z0, x1, y1, z0, 0, 0, -1, r, g, b);
    push_quad(out, x1, y0, z1, x1, y0, z0, x1, y1, z0, x1, y1, z1, 1, 0, 0, r, g, b);
    push_quad(out, x0, y0, z0, x0, y0, z1, x0, y1, z1, x0, y1, z0, -1, 0, 0, r, g, b);
    push_quad(out, x0, y1, z1, x1, y1, z1, x1, y1, z0, x0, y1, z0, 0, 1, 0, r, g, b);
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

// Add a carved gold-bevel "VR" emblem matching Beyond's stone-and-gold title aesthetic.
void push_gold_vr_emblem(std::vector<VrVertex>& v, float cy, float z) {
    // Dark stone medallion plaque with gold border
    push_box(v, 0.0f, cy, z - 0.03f, 0.96f, 0.34f, 0.04f, 0.14f, 0.15f, 0.19f);
    push_box(v, 0.0f, cy + 0.17f, z - 0.01f, 0.98f, 0.025f, 0.05f, 0.88f, 0.72f, 0.20f);
    push_box(v, 0.0f, cy - 0.17f, z - 0.01f, 0.98f, 0.025f, 0.05f, 0.88f, 0.72f, 0.20f);

    const float gr = 0.96f, gg = 0.80f, gb = 0.22f;
    // Letter "V" on left half (centered around x = -0.18)
    push_box(v, -0.25f, cy + 0.02f, z, 0.045f, 0.20f, 0.035f, gr, gg, gb);
    push_box(v, -0.11f, cy + 0.02f, z, 0.045f, 0.20f, 0.035f, gr, gg, gb);
    push_box(v, -0.18f, cy - 0.08f, z, 0.11f, 0.05f, 0.035f, gr, gg, gb);

    // Letter "R" on right half (centered around x = +0.16)
    push_box(v, 0.08f, cy, z, 0.045f, 0.22f, 0.035f, gr, gg, gb);          // stem
    push_box(v, 0.17f, cy + 0.09f, z, 0.15f, 0.04f, 0.035f, gr, gg, gb);  // top bar
    push_box(v, 0.17f, cy + 0.00f, z, 0.15f, 0.04f, 0.035f, gr, gg, gb);  // mid bar
    push_box(v, 0.24f, cy + 0.045f, z, 0.045f, 0.10f, 0.035f, gr, gg, gb); // bowl right
    push_box(v, 0.22f, cy - 0.06f, z, 0.05f, 0.11f, 0.035f, gr, gg, gb);  // leg
}

#if defined(BEYOND_QUEST_VR)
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
    float d1 = length(v_world - vec3(-1.85, -0.07, -2.6));
    float d2 = length(v_world - vec3( 1.85, -0.07, -2.6));
    float torch = (1.0 / (1.0 + 0.28 * d1 * d1) + 1.0 / (1.0 + 0.28 * d2 * d2)) * u_flicker;
    vec3 amb = vec3(0.22, 0.24, 0.30);
    vec3 warm = vec3(1.0, 0.68, 0.34) * torch * 0.65;
    vec3 lit = v_color * (amb + vec3(0.62, 0.64, 0.70) * diff + warm);
    gl_FragColor = vec4(min(lit, vec3(1.0)), 1.0);
}
)";

constexpr const char* kVignetteVert = R"(
attribute vec2 a_pos;
varying vec2 v_ndc;
void main() {
    gl_Position = vec4(a_pos, 0.0, 1.0);
    v_ndc = a_pos;
}
)";

constexpr const char* kVignetteFrag = R"(
precision mediump float;
varying vec2 v_ndc;
uniform float u_strength;
void main() {
    float r = length(v_ndc);
    float edge = smoothstep(0.48, 0.96, r) * u_strength;
    gl_FragColor = vec4(0.0, 0.0, 0.0, clamp(edge, 0.0, 0.82));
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

GLuint link_program(const char* vs_src, const char* fs_src, int attribs) {
    const GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    const GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    const GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "a_pos");
    if (attribs >= 2) glBindAttribLocation(prog, 1, "a_normal");
    if (attribs >= 3) glBindAttribLocation(prog, 2, "a_color");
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
#endif

}  // namespace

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

Mat4 mat4_from_quat_pos(float x, float y, float z, float w, float px, float py, float pz) {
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
    r.m[12] = px;
    r.m[13] = py;
    r.m[14] = pz;
    r.m[15] = 1.0f;
    return r;
}

Mat4 mat4_view_from_quat_pos(float qx, float qy, float qz, float qw, float px, float py, float pz) {
    const Mat4 tr = mat4_from_quat_pos(qx, qy, qz, qw, px, py, pz);
    Mat4 v{};
    for (int c = 0; c < 3; ++c) {
        for (int r = 0; r < 3; ++r) v.m[c * 4 + r] = tr.m[r * 4 + c];
    }
    v.m[12] = -(v.m[0] * px + v.m[4] * py + v.m[8] * pz);
    v.m[13] = -(v.m[1] * px + v.m[5] * py + v.m[9] * pz);
    v.m[14] = -(v.m[2] * px + v.m[6] * py + v.m[10] * pz);
    v.m[15] = 1.0f;
    return v;
}

Mat4 mat4_proj_from_fov(float angle_left, float angle_right, float angle_up, float angle_down, float znear, float zfar) {
    const float tl = std::tan(angle_left);
    const float tr = std::tan(angle_right);
    const float tu = std::tan(angle_up);
    const float td = std::tan(angle_down);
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

Mat4 mat4_yaw_y(float yaw_rad) {
    const float c = std::cos(yaw_rad), s = std::sin(yaw_rad);
    Mat4 r{};
    r.m[0] = c;
    r.m[2] = -s;
    r.m[8] = s;
    r.m[10] = c;
    return r;
}

void quat_to_camera_angles(float qx, float qy, float qz, float qw, float& yaw_deg, float& pitch_deg, float& roll_deg) {
    const float fx = -2.0f * (qx * qz + qw * qy);
    const float fy = -2.0f * (qy * qz - qw * qx);
    const float fz = -(1.0f - 2.0f * (qx * qx + qy * qy));

    const float ux = 2.0f * (qx * qy - qw * qz);
    const float uy = 1.0f - 2.0f * (qx * qx + qz * qz);
    const float uz = 2.0f * (qy * qz + qw * qx);

    yaw_deg = std::atan2(fx, -fz) * kRadToDeg;
    pitch_deg = std::asin(std::clamp(-fy, -1.0f, 1.0f)) * kRadToDeg;

    float rx = -fz, rz = fx;
    const float rlen = std::sqrt(rx * rx + rz * rz);
    if (rlen > 1e-4f) {
        rx /= rlen;
        rz /= rlen;
        roll_deg = std::atan2(ux * rx + uz * rz, uy) * kRadToDeg;
    } else {
        roll_deg = 0.0f;
    }
}

float wrap_angle_deg(float deg) {
    while (deg >= 180.0f) deg -= 360.0f;
    while (deg < -180.0f) deg += 360.0f;
    return deg;
}

std::vector<VrVertex> build_sanctum_mesh() {
    std::vector<VrVertex> v;
    const float floor_y = -1.45f;

    for (int ix = -5; ix < 5; ++ix) {
        for (int iz = -5; iz < 5; ++iz) {
            const bool alt = ((ix + iz) & 1) != 0;
            const float x0 = static_cast<float>(ix) * 0.9f;
            const float z0 = static_cast<float>(iz) * 0.9f;
            const float r = alt ? 0.22f : 0.17f, g = alt ? 0.24f : 0.19f, b = alt ? 0.27f : 0.22f;
            push_quad(v, x0, floor_y, z0 + 0.9f, x0 + 0.9f, floor_y, z0 + 0.9f,
                      x0 + 0.9f, floor_y, z0, x0, floor_y, z0, 0, 1, 0, r, g, b);
        }
    }

    // Royal crimson & gold dungeon carpet leading to the floating screen
    push_box(v, 0.0f, floor_y + 0.01f, -1.2f, 1.8f, 0.02f, 4.6f, 0.45f, 0.10f, 0.13f);
    push_box(v, -0.82f, floor_y + 0.015f, -1.2f, 0.08f, 0.02f, 4.6f, 0.78f, 0.62f, 0.18f);
    push_box(v,  0.82f, floor_y + 0.015f, -1.2f, 0.08f, 0.02f, 4.6f, 0.78f, 0.62f, 0.18f);

    // Surrounding stone dungeon walls
    const float wy = floor_y + 2.1f;
    push_box(v,  0.0f, wy, -4.5f, 9.2f, 4.2f, 0.35f, 0.20f, 0.21f, 0.25f);
    push_box(v,  0.0f, wy,  4.5f, 9.2f, 4.2f, 0.35f, 0.18f, 0.19f, 0.23f);
    push_box(v, -4.5f, wy,  0.0f, 0.35f, 4.2f, 9.2f, 0.19f, 0.20f, 0.24f);
    push_box(v,  4.5f, wy,  0.0f, 0.35f, 4.2f, 9.2f, 0.19f, 0.20f, 0.24f);
    push_box(v,  0.0f, floor_y + 0.18f, -4.3f, 9.0f, 0.36f, 0.22f, 0.26f, 0.27f, 0.30f);
    push_box(v,  0.0f, floor_y + 4.05f, -4.3f, 9.0f, 0.30f, 0.28f, 0.26f, 0.27f, 0.30f);

    // Eight stone pillars
    const float px_list[4] = {-3.6f, -1.9f, 1.9f, 3.6f};
    const float pz_list[2] = {-3.6f, 3.2f};
    for (float px : px_list) {
        for (float pz : pz_list) {
            push_box(v, px, floor_y + 0.22f, pz, 0.68f, 0.44f, 0.68f, 0.27f, 0.28f, 0.31f);
            push_box(v, px, floor_y + 2.15f, pz, 0.48f, 3.5f, 0.48f, 0.24f, 0.25f, 0.29f);
            push_box(v, px, floor_y + 3.95f, pz, 0.70f, 0.34f, 0.70f, 0.28f, 0.29f, 0.33f);
        }
    }

    // Four torchlit iron braziers
    const float bx[4] = {-1.85f, 1.85f, -2.8f, 2.8f};
    const float bz[4] = {-2.6f, -2.6f, 0.6f, 0.6f};
    for (int i = 0; i < 4; ++i) {
        push_box(v, bx[i], floor_y + 0.55f, bz[i], 0.24f, 1.10f, 0.24f, 0.16f, 0.15f, 0.17f);
        push_box(v, bx[i], floor_y + 1.16f, bz[i], 0.42f, 0.18f, 0.42f, 0.22f, 0.20f, 0.19f);
        push_box(v, bx[i], floor_y + 1.38f, bz[i], 0.20f, 0.30f, 0.20f, 1.00f, 0.62f, 0.12f);
        push_box(v, bx[i], floor_y + 1.56f, bz[i], 0.11f, 0.18f, 0.11f, 1.00f, 0.90f, 0.45f);
    }

    // Golden Triforce-inspired crest + carved gold "VR" medallion on north wall
    const float ty = floor_y + 3.25f, tz = -4.25f;
    push_tri(v, -0.24f, ty, tz, 0.24f, ty, tz, 0.0f, ty + 0.40f, tz, 0, 0, 1, 0.96f, 0.80f, 0.18f);
    push_tri(v, -0.48f, ty - 0.40f, tz, 0.0f, ty - 0.40f, tz, -0.24f, ty, tz, 0, 0, 1, 0.96f, 0.80f, 0.18f);
    push_tri(v, 0.0f, ty - 0.40f, tz, 0.48f, ty - 0.40f, tz, 0.24f, ty, tz, 0, 0, 1, 0.96f, 0.80f, 0.18f);
    push_gold_vr_emblem(v, floor_y + 2.48f, -4.26f);

    return v;
}

std::vector<VrVertex> build_link_hand_mesh(bool is_right) {
    std::vector<VrVertex> v;
    const float side = is_right ? 1.0f : -1.0f;

    // Forest-green Hylian tunic sleeve + cuff
    push_box(v, 0.0f, -0.01f, 0.20f, 0.092f, 0.090f, 0.20f, 0.13f, 0.48f, 0.20f);
    push_box(v, 0.0f, -0.01f, 0.11f, 0.098f, 0.096f, 0.03f, 0.10f, 0.38f, 0.16f);

    // Brown leather bracer / gauntlet + gold buckle
    push_box(v, 0.0f, -0.008f, 0.065f, 0.082f, 0.078f, 0.085f, 0.44f, 0.26f, 0.12f);
    push_box(v, side * 0.042f, -0.008f, 0.065f, 0.008f, 0.032f, 0.032f, 0.88f, 0.72f, 0.22f);

    // Hand palm, fingers, thumb
    push_box(v, 0.0f, -0.005f, -0.005f, 0.072f, 0.062f, 0.075f, 0.88f, 0.70f, 0.54f);
    push_box(v, 0.0f, -0.012f, -0.052f, 0.068f, 0.052f, 0.036f, 0.84f, 0.65f, 0.49f);
    push_box(v, -side * 0.038f, 0.018f, -0.025f, 0.026f, 0.028f, 0.048f, 0.86f, 0.68f, 0.52f);

    if (is_right) {
        // Master-inspired sword
        push_box(v, 0.0f, 0.0f, -0.02f, 0.028f, 0.034f, 0.13f, 0.22f, 0.28f, 0.42f);
        push_box(v, 0.0f, 0.0f, 0.055f, 0.036f, 0.036f, 0.025f, 0.90f, 0.74f, 0.20f);
        push_box(v, 0.0f, 0.01f, -0.095f, 0.16f, 0.036f, 0.030f, 0.16f, 0.28f, 0.66f);
        push_box(v, 0.0f, 0.01f, -0.095f, 0.034f, 0.042f, 0.034f, 0.92f, 0.76f, 0.22f);
        push_box(v, 0.0f, 0.01f, -0.34f, 0.042f, 0.012f, 0.46f, 0.78f, 0.84f, 0.90f);
        push_box(v, 0.0f, 0.01f, -0.59f, 0.024f, 0.010f, 0.06f, 0.85f, 0.90f, 0.96f);
    } else {
        // Hylian-inspired forearm shield
        const float sx = -0.075f;
        push_box(v, sx, 0.01f, 0.02f, 0.022f, 0.28f, 0.22f, 0.14f, 0.26f, 0.62f);
        push_box(v, sx - 0.004f,  0.145f, 0.02f, 0.026f, 0.024f, 0.24f, 0.74f, 0.78f, 0.84f);
        push_box(v, sx - 0.004f, -0.125f, 0.02f, 0.026f, 0.024f, 0.24f, 0.74f, 0.78f, 0.84f);
        push_box(v, sx - 0.004f,  0.01f, -0.095f, 0.026f, 0.28f, 0.024f, 0.74f, 0.78f, 0.84f);
        push_box(v, sx - 0.004f,  0.01f,  0.135f, 0.026f, 0.28f, 0.024f, 0.74f, 0.78f, 0.84f);
        push_box(v, sx - 0.013f, 0.055f, 0.02f, 0.008f, 0.065f, 0.070f, 0.94f, 0.78f, 0.20f);
        push_box(v, sx - 0.013f, -0.025f, 0.02f, 0.008f, 0.060f, 0.100f, 0.76f, 0.16f, 0.18f);
    }
    return v;
}

std::vector<VrVertex> build_item_mesh(VrEquippedItem item) {
    std::vector<VrVertex> v;
    switch (item) {
        case VrEquippedItem::kBow:
            push_box(v, 0.0f, 0.0f, -0.07f, 0.03f, 0.48f, 0.035f, 0.52f, 0.32f, 0.14f);
            push_box(v, 0.0f, 0.26f, -0.03f, 0.026f, 0.10f, 0.06f, 0.86f, 0.70f, 0.20f);
            push_box(v, 0.0f, -0.26f, -0.03f, 0.026f, 0.10f, 0.06f, 0.86f, 0.70f, 0.20f);
            push_box(v, 0.0f, 0.0f, 0.01f, 0.006f, 0.54f, 0.006f, 0.92f, 0.92f, 0.88f);
            break;
        case VrEquippedItem::kBomb:
            push_box(v, 0.0f, 0.05f, -0.08f, 0.13f, 0.13f, 0.13f, 0.12f, 0.20f, 0.46f);
            push_box(v, 0.0f, 0.13f, -0.08f, 0.045f, 0.035f, 0.045f, 0.78f, 0.64f, 0.22f);
            push_box(v, 0.0f, 0.17f, -0.08f, 0.022f, 0.05f, 0.022f, 1.0f, 0.65f, 0.15f);
            break;
        case VrEquippedItem::kHookshot:
            push_box(v, 0.0f, 0.01f, -0.14f, 0.055f, 0.055f, 0.22f, 0.45f, 0.48f, 0.54f);
            push_box(v, 0.0f, 0.01f, -0.28f, 0.09f, 0.02f, 0.08f, 0.86f, 0.72f, 0.22f);
            break;
        case VrEquippedItem::kBoomerang:
            push_box(v, -0.06f, 0.01f, -0.10f, 0.16f, 0.016f, 0.035f, 0.18f, 0.34f, 0.76f);
            push_box(v, 0.01f, 0.01f, -0.17f, 0.035f, 0.016f, 0.16f, 0.90f, 0.74f, 0.20f);
            break;
        case VrEquippedItem::kHammer:
            push_box(v, 0.0f, 0.0f, -0.16f, 0.032f, 0.032f, 0.32f, 0.50f, 0.30f, 0.14f);
            push_box(v, 0.0f, 0.0f, -0.32f, 0.16f, 0.09f, 0.09f, 0.72f, 0.16f, 0.18f);
            break;
        case VrEquippedItem::kRod:
            push_box(v, 0.0f, 0.0f, -0.18f, 0.028f, 0.028f, 0.38f, 0.84f, 0.68f, 0.20f);
            push_box(v, 0.0f, 0.0f, -0.39f, 0.065f, 0.065f, 0.065f, 0.96f, 0.24f, 0.16f);
            break;
        case VrEquippedItem::kLantern:
            push_box(v, 0.0f, -0.06f, -0.10f, 0.09f, 0.14f, 0.09f, 0.98f, 0.76f, 0.22f);
            push_box(v, 0.0f, 0.02f, -0.10f, 0.11f, 0.025f, 0.11f, 0.35f, 0.24f, 0.16f);
            break;
        case VrEquippedItem::kPotion:
            push_box(v, 0.0f, 0.02f, -0.06f, 0.07f, 0.11f, 0.07f, 0.86f, 0.16f, 0.24f);
            push_box(v, 0.0f, 0.09f, -0.06f, 0.032f, 0.035f, 0.032f, 0.72f, 0.56f, 0.36f);
            break;
        default:
            break;
    }
    return v;
}

std::vector<VrVertex> build_laser_mesh() {
    std::vector<VrVertex> v;
    // Thin golden Triforce-tinted pointer beam extending forward along -Z (2.4m)
    push_box(v, 0.0f, 0.0f, -1.2f, 0.006f, 0.006f, 2.4f, 0.98f, 0.84f, 0.26f);
    return v;
}

#if defined(BEYOND_QUEST_VR)
uint32_t make_blit_program() { return link_program(kBlitVert, kBlitFrag, 1); }
uint32_t make_lit3d_program() { return link_program(kLit3DVert, kLit3DFrag, 3); }
uint32_t make_vignette_program() { return link_program(kVignetteVert, kVignetteFrag, 1); }

uint32_t upload_mesh(const std::vector<VrVertex>& verts) {
    if (verts.empty()) return 0;
    GLuint vbo = 0;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(VrVertex)), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return vbo;
}
#endif

}  // namespace vr_assets
}  // namespace beyond
