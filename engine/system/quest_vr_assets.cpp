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
void main() {
    v_normal = normalize((u_model * vec4(a_normal, 0.0)).xyz);
    v_color = a_color;
    gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

constexpr const char* kLit3DFrag = R"(
precision mediump float;
varying vec3 v_normal;
varying vec3 v_color;
uniform float u_flicker;
uniform vec3 u_amb;
uniform vec3 u_key;
uniform vec3 u_warm;
void main() {
    vec3 n = normalize(v_normal);
    vec3 key_dir = normalize(vec3(0.32, 0.82, 0.48));
    vec3 fill_dir = normalize(vec3(-0.45, -0.20, 0.65));
    float key_d = max(dot(n, key_dir), 0.0);
    float fill_d = max(dot(n, fill_dir), 0.0);
    vec3 key_c = u_key * (0.25 + 0.75 * key_d);
    vec3 warm = u_warm * (0.45 + 0.55 * fill_d) * u_flicker;
    vec3 lit = v_color * (u_amb + key_c + warm);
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

std::vector<VrVertex> build_link_hand_mesh(bool is_right, bool include_default_gear) {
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

    if (!include_default_gear) return v;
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


namespace {

bool voxel_opaque(const VrSpritePixels& px, int x, int y) {
    if (x < 0 || y < 0 || x >= px.width || y >= px.height) return false;
    const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(px.width) + static_cast<size_t>(x)) * 4u;
    if (idx + 3u >= px.rgba.size()) return false;
    return px.rgba[idx + 3u] >= 128u;
}

bool voxel_bounds(const VrSpritePixels& px, int& min_x, int& max_x, int& min_y, int& max_y) {
    if (px.width <= 0 || px.height <= 0 || px.rgba.size() < static_cast<size_t>(px.width) * static_cast<size_t>(px.height) * 4u) {
        return false;
    }
    min_x = px.width;
    min_y = px.height;
    max_x = -1;
    max_y = -1;
    for (int y = 0; y < px.height; ++y) {
        for (int x = 0; x < px.width; ++x) {
            if (voxel_opaque(px, x, y)) {
                min_x = std::min(min_x, x);
                max_x = std::max(max_x, x);
                min_y = std::min(min_y, y);
                max_y = std::max(max_y, y);
            }
        }
    }
    return max_x >= min_x && max_y >= min_y;
}

// Emits a single extruded voxel cell in arbitrary local basis (u_axis, v_axis, w_axis),
// culling every internal face shared with an adjacent opaque pixel.
void emit_voxel_cell(std::vector<VrVertex>& out,
                     const VrSpritePixels& px, int x, int y,
                     float u0, float u1, float v0, float v1, float w0, float w1,
                     const float org[3], const float ux[3], const float vx[3], const float wx[3]) {
    const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(px.width) + static_cast<size_t>(x)) * 4u;
    const float r = static_cast<float>(px.rgba[idx + 0u]) / 255.0f;
    const float g = static_cast<float>(px.rgba[idx + 1u]) / 255.0f;
    const float b = static_cast<float>(px.rgba[idx + 2u]) / 255.0f;

    auto pt = [&](float u, float v, float w, float p[3]) {
        p[0] = org[0] + ux[0] * u + vx[0] * v + wx[0] * w;
        p[1] = org[1] + ux[1] * u + vx[1] * v + wx[1] * w;
        p[2] = org[2] + ux[2] * u + vx[2] * v + wx[2] * w;
    };
    auto quad = [&](float au, float av, float aw,
                    float bu, float bv, float bw,
                    float cu, float cv, float cw,
                    float du, float dv, float dw,
                    const float n[3], float shade) {
        float a[3], bb[3], c[3], d[3];
        pt(au, av, aw, a);
        pt(bu, bv, bw, bb);
        pt(cu, cv, cw, c);
        pt(du, dv, dw, d);
        push_quad(out,
                  a[0], a[1], a[2],
                  bb[0], bb[1], bb[2],
                  c[0], c[1], c[2],
                  d[0], d[1], d[2],
                  n[0], n[1], n[2],
                  r * shade, g * shade, b * shade);
    };

    const float nw[3] = {wx[0], wx[1], wx[2]};
    const float pw[3] = {-wx[0], -wx[1], -wx[2]};
    // +W and -W front/back faces are always exterior for a 1-layer extruded sprite.
    quad(u0, v0, w1, u1, v0, w1, u1, v1, w1, u0, v1, w1, nw, 1.00f);
    quad(u1, v0, w0, u0, v0, w0, u0, v1, w0, u1, v1, w0, pw, 0.92f);

    if (!voxel_opaque(px, x + 1, y)) {
        quad(u1, v0, w1, u1, v0, w0, u1, v1, w0, u1, v1, w1, ux, 0.88f);
    }
    if (!voxel_opaque(px, x - 1, y)) {
        const float nu[3] = {-ux[0], -ux[1], -ux[2]};
        quad(u0, v0, w0, u0, v0, w1, u0, v1, w1, u0, v1, w0, nu, 0.86f);
    }
    if (!voxel_opaque(px, x, y - 1)) {
        quad(u0, v1, w1, u1, v1, w1, u1, v1, w0, u0, v1, w0, vx, 0.96f);
    }
    if (!voxel_opaque(px, x, y + 1)) {
        const float nv[3] = {-vx[0], -vx[1], -vx[2]};
        quad(u0, v0, w0, u1, v0, w0, u1, v0, w1, u0, v0, w1, nv, 0.80f);
    }
}

}  // namespace

std::vector<VrVertex> build_voxel_sword_mesh(const VrSpritePixels& px) {
    std::vector<VrVertex> v;
    int min_x = 0, max_x = 0, min_y = 0, max_y = 0;
    if (!voxel_bounds(px, min_x, max_x, min_y, max_y)) return v;

    const int bw = max_x - min_x + 1;
    const int bh = max_y - min_y + 1;
    const int longest = std::max(bw, bh);
    // Native sword sprites are drawn diagonally from bottom-left (pommel) to top-right (tip).
    // Rotate -45 deg in the vertical YZ blade plane so the diagonal (+u,+v) points straight forward (-Z),
    // the crossguard sits vertically (+Y/-Y), and the grip (~22% up from pommel) sits centered in Link's fist.
    constexpr float kInvSqrt2 = 0.70710678f;
    const float cell = 0.46f / (static_cast<float>(std::max(longest, 1)) * 1.41421356f);
    const float half_w = 0.009f;

    const float org[3] = {0.0f, 0.014f, -0.025f};
    const float ux[3] = {0.0f, kInvSqrt2, -kInvSqrt2};
    const float vx[3] = {0.0f, -kInvSqrt2, -kInvSqrt2};
    const float wx[3] = {-1.0f, 0.0f, 0.0f};
    const float u_grip = static_cast<float>(bw) * 0.22f;
    const float v_grip = static_cast<float>(bh) * 0.22f;

    v.reserve(static_cast<size_t>(bw * bh) * 18u);
    for (int y = min_y; y <= max_y; ++y) {
        const float v0 = (static_cast<float>(max_y - y) - v_grip) * cell;
        const float v1 = v0 + cell;
        for (int x = min_x; x <= max_x; ++x) {
            if (!voxel_opaque(px, x, y)) continue;
            const float u0 = (static_cast<float>(x - min_x) - u_grip) * cell;
            const float u1 = u0 + cell;
            emit_voxel_cell(v, px, x, y, u0, u1, v0, v1, -half_w, half_w, org, ux, vx, wx);
        }
    }
    return v;
}

std::vector<VrVertex> build_voxel_shield_mesh(const VrSpritePixels& px) {
    std::vector<VrVertex> v;
    int min_x = 0, max_x = 0, min_y = 0, max_y = 0;
    if (!voxel_bounds(px, min_x, max_x, min_y, max_y)) return v;

    const int bw = max_x - min_x + 1;
    const int bh = max_y - min_y + 1;
    const int longest = std::max(bw, bh);
    const float cell = 0.28f / static_cast<float>(std::max(longest, 1));
    const float half_w = 0.013f;

    // Mount on Link's left forearm facing outward (-X): u_axis = +Z (width along forearm), v_axis = +Y (up), w_axis = -X (outward).
    const float org[3] = {-0.078f, 0.01f, 0.02f};
    const float ux[3] = {0.0f, 0.0f, 1.0f};
    const float vx[3] = {0.0f, 1.0f, 0.0f};
    const float wx[3] = {-1.0f, 0.0f, 0.0f};
    const float cx = static_cast<float>(min_x + max_x + 1) * 0.5f;
    const float cy = static_cast<float>(min_y + max_y + 1) * 0.5f;

    v.reserve(static_cast<size_t>(bw * bh) * 18u);
    for (int y = min_y; y <= max_y; ++y) {
        const float v0 = (cy - static_cast<float>(y + 1)) * cell;
        const float v1 = v0 + cell;
        for (int x = min_x; x <= max_x; ++x) {
            if (!voxel_opaque(px, x, y)) continue;
            const float u0 = (static_cast<float>(x) - cx) * cell;
            const float u1 = u0 + cell;
            emit_voxel_cell(v, px, x, y, u0, u1, v0, v1, -half_w, half_w, org, ux, vx, wx);
        }
    }
    return v;
}

std::vector<VrVertex> build_voxel_item_mesh(const VrSpritePixels& px) {
    std::vector<VrVertex> v;
    int min_x = 0, max_x = 0, min_y = 0, max_y = 0;
    if (!voxel_bounds(px, min_x, max_x, min_y, max_y)) return v;

    const int bw = max_x - min_x + 1;
    const int bh = max_y - min_y + 1;
    const int longest = std::max(bw, bh);
    const float cell = 0.16f / static_cast<float>(std::max(longest, 1));
    const float half_w = 0.011f;

    // Hold equipped inventory item cleanly in Link's left hand fist (+X right, +Y up, -Z forward),
    // clear of the shield strapped to the left outer forearm (-X).
    const float org[3] = {0.012f, 0.042f, -0.055f};
    const float ux[3] = {1.0f, 0.0f, 0.0f};
    const float vx[3] = {0.0f, 1.0f, 0.0f};
    const float wx[3] = {0.0f, 0.0f, 1.0f};
    const float cx = static_cast<float>(min_x + max_x + 1) * 0.5f;
    const float cy = static_cast<float>(min_y + max_y + 1) * 0.5f;

    v.reserve(static_cast<size_t>(bw * bh) * 18u);
    for (int y = min_y; y <= max_y; ++y) {
        const float v0 = (cy - static_cast<float>(y + 1)) * cell;
        const float v1 = v0 + cell;
        for (int x = min_x; x <= max_x; ++x) {
            if (!voxel_opaque(px, x, y)) continue;
            const float u0 = (static_cast<float>(x) - cx) * cell;
            const float u1 = u0 + cell;
            emit_voxel_cell(v, px, x, y, u0, u1, v0, v1, -half_w, half_w, org, ux, vx, wx);
        }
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
