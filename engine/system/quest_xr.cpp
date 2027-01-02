#include "system/quest_xr.h"

#include <SDL_rwops.h>
#include "core/png.h"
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
void QuestXR::pump_loading_frame() {}
void QuestXR::apply_haptics(float, float, float) {}

}  // namespace beyond

#else

#include "system/quest_vr_assets.h"
#include "system/quest_vr_menu.h"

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
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace beyond {

using namespace vr_assets;

namespace {

#if defined(__ANDROID__)
#define VR_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "BeyondVR", __VA_ARGS__)
#define VR_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "BeyondVR", __VA_ARGS__)
#else
#define VR_LOGI(...) ((void)0)
#define VR_LOGE(...) ((void)0)
#endif

constexpr int kHudWidth = 1600;
constexpr int kHudHeight = 900;
constexpr float kSnapTurnThreshold = 0.65f;
constexpr float kSnapTurnReset = 0.25f;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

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

#ifndef GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE_EXT
#define GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE_EXT 0x8D56
#endif
using PfnRenderbufferStorageMultisampleEXT = void (GL_APIENTRY*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
using PfnFramebufferTexture2DMultisampleEXT = void (GL_APIENTRY*)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei);

// Forward unit vector (-Z) transformed by an OpenXR quaternion.
void quat_forward(const XrQuaternionf& q, float& fx, float& fy, float& fz) {
    fx = -2.0f * (q.x * q.z + q.w * q.y);
    fy = -2.0f * (q.y * q.z - q.w * q.x);
    fz = -(1.0f - 2.0f * (q.x * q.x + q.y * q.y));
}

XrQuaternionf quat_mul(const XrQuaternionf& a, const XrQuaternionf& b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

XrVector3f quat_rotate(const XrQuaternionf& q, float vx, float vy, float vz) {
    const float tx = 2.0f * (q.y * vz - q.z * vy);
    const float ty = 2.0f * (q.z * vx - q.x * vz);
    const float tz = 2.0f * (q.x * vy - q.y * vx);
    return {
        vx + q.w * tx + (q.y * tz - q.z * ty),
        vy + q.w * ty + (q.z * tx - q.x * tz),
        vz + q.w * tz + (q.x * ty - q.y * tx),
    };
}

}  // namespace

struct QuestXR::Impl {
    XrInstance xr_instance = XR_NULL_HANDLE;
    XrSystemId system_id = XR_NULL_SYSTEM_ID;
    XrSession session = XR_NULL_HANDLE;
    XrSpace local_space = XR_NULL_HANDLE;
    bool session_running = false;
    bool ext_perf = false;
    bool ext_refresh = false;
    bool ext_layer_settings = false;
    bool opt_applied = false;



    XrSwapchainData eye_swapchains[2];
    XrSwapchainData hud_swapchain;
    XrSwapchainData menu_swapchain;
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
    bool prev_both_sticks = false;
    bool prev_menu_ptr_pressed = false;
    bool prev_in_game_menu = false;
    bool prev_in_dialogue = false;
    bool prev_vr_menu_up = false;
    bool prev_vr_menu_down = false;
    bool prev_vr_menu_left = false;
    bool prev_vr_menu_right = false;
    bool prev_vr_menu_a = false;
    bool prev_vr_menu_b = false;
    bool prev_vr_menu_click = false;
    bool menu_dirty = true;
    bool menu_has_frame = false;
    bool menu_tex_allocated = false;
    int menu_hover_row = -1;
    int applied_refresh_hz = 90;
    int applied_graphics_preset = -1;
    int boot_ready_frames = 0;
    std::vector<uint8_t> menu_rgba;
    float last_raw_yaw_deg = 0.0f;
    float screen_yaw_rad = 0.0f;
    bool screen_yaw_init = false;

    // 6DoF room-scale origin (recentered on startup and on Left Stick Click)
    float origin_x = 0.0f;
    float origin_y = 0.0f;
    float origin_z = 0.0f;
    bool origin_init = false;

    // 6DoF motion-control gesture state (active only in 3D gameplay)
    XrVector3f prev_right_pos = {0.0f, 0.0f, 0.0f};
    XrTime prev_hand_time = 0;
    bool prev_right_valid = false;
    int sword_hold_frames = 0;
    int sword_cooldown_frames = 0;
    int item_hold_frames = 0;
    int item_cooldown_frames = 0;
    bool bow_drawing = false;
    int bow_tick_step = 0;
    bool bomb_primed = false;
    float move_intensity = 0.0f;
    int last_hearts = -1;
    int last_magic = -1;
    int last_rupees = -1;
    int last_keys = -1;
    int hud_pulse_frames = 0;
    uint32_t hud_pulse_mask = 0;
    GLuint hud_vr_tex = 0;
    bool hud_vr_tex_allocated = false;
    std::vector<uint8_t> hud_vr_rgba;
    int hud_cached_hearts = -99;
    int hud_cached_max_hearts = -99;
    int hud_cached_magic = -99;
    int hud_cached_rupees = -99;
    int hud_cached_keys = -99;
    uint32_t hud_cached_mask = 0xFFFFFFFFu;
    bool hud_cached_wrist = false;
    bool hud_layer_is_compact = false;
    uint32_t frame_counter = 0;
    bool input_polled_this_step = false;

    bool has_world_frame = false;
    bool has_hud_frame = false;
    bool has_game_frame = false;
    bool in_loading_pump = false;
    std::chrono::steady_clock::time_point last_pump_time{};
    XrView last_world_views[2] = {};

    // GLES2 programs & meshes
    GLuint blit_prog = 0;
    GLuint blit_vbo = 0;
    GLuint menu_tex = 0;
    GLuint splash_tex = 0;
    GLuint vignette_prog = 0;
    GLint loc_vig_strength = -1;
    GLuint lit_prog = 0;
    GLint loc_mvp = -1;
    GLint loc_model = -1;
    GLint loc_flicker = -1;
    GLint loc_amb = -1;
    GLint loc_key = -1;
    GLint loc_warm = -1;
    GLuint laser_vbo = 0;
    GLsizei laser_count = 0;
    GLuint hand_vbo[2] = {0, 0};
    GLsizei hand_count[2] = {0, 0};
    GLuint hand_arm_vbo[2] = {0, 0};
    GLsizei hand_arm_count[2] = {0, 0};
    GLuint voxel_sword_vbo = 0;
    GLsizei voxel_sword_count = 0;
    uint32_t voxel_sword_ver = 0;
    GLuint voxel_shield_vbo = 0;
    GLsizei voxel_shield_count = 0;
    uint32_t voxel_shield_ver = 0;
    GLuint voxel_item_vbo = 0;
    GLsizei voxel_item_count = 0;
    uint32_t voxel_item_ver = 0;
    GLuint item_vbo[9] = {};
    GLsizei item_count[9] = {};

    bool create_swapchain(XrSwapchainData& sc, int width, int height, bool with_depth) {
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO, nullptr, 0,
                                 XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT,
                                 GL_RGBA8, 1,
                                 static_cast<uint32_t>(width), static_cast<uint32_t>(height),
                                 1, 1, 1};
        const XrResult res = xrCreateSwapchain(session, &ci, &sc.handle);
        if (XR_FAILED(res)) {
            VR_LOGE("xrCreateSwapchain failed (%d) for %dx%d", static_cast<int>(res), width, height);
            return false;
        }
        sc.width = width;
        sc.height = height;

        uint32_t count = 0;
        if (XR_FAILED(xrEnumerateSwapchainImages(sc.handle, 0, &count, nullptr)) || count == 0) return false;
        std::vector<XrSwapchainImageOpenGLESKHR> images(count, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR, nullptr, 0});
        if (XR_FAILED(xrEnumerateSwapchainImages(sc.handle, count, &count,
                                                 reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data())))) {
            return false;
        }

        PfnRenderbufferStorageMultisampleEXT fn_rb_ms = nullptr;
        PfnFramebufferTexture2DMultisampleEXT fn_tex_ms = nullptr;
        bool use_msaa = false;
        if (with_depth) {
            const char* exts = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
            if (exts && std::strstr(exts, "GL_EXT_multisampled_render_to_texture")) {
                fn_rb_ms = reinterpret_cast<PfnRenderbufferStorageMultisampleEXT>(
                    eglGetProcAddress("glRenderbufferStorageMultisampleEXT"));
                fn_tex_ms = reinterpret_cast<PfnFramebufferTexture2DMultisampleEXT>(
                    eglGetProcAddress("glFramebufferTexture2DMultisampleEXT"));
                use_msaa = (fn_rb_ms != nullptr && fn_tex_ms != nullptr);
            }
        }

        sc.buffers.resize(count);
        for (uint32_t i = 0; i < count; ++i) {
            SwapchainBuffer& buf = sc.buffers[i];
            buf.image = images[i].image;
            glGenFramebuffers(1, &buf.fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, buf.fbo);
            bool msaa_ok = false;
            if (use_msaa) {
                fn_tex_ms(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, buf.image, 0, 4);
                glGenRenderbuffers(1, &buf.depth_rb);
                glBindRenderbuffer(GL_RENDERBUFFER, buf.depth_rb);
                fn_rb_ms(GL_RENDERBUFFER, 4, GL_DEPTH_COMPONENT24, width, height);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, buf.depth_rb);
                msaa_ok = (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
                if (!msaa_ok) {
                    glDeleteRenderbuffers(1, &buf.depth_rb);
                    buf.depth_rb = 0;
                    use_msaa = false;
                }
            }
            if (!msaa_ok) {
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, buf.image, 0);
                if (with_depth) {
                    glGenRenderbuffers(1, &buf.depth_rb);
                    glBindRenderbuffer(GL_RENDERBUFFER, buf.depth_rb);
                    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
                    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, buf.depth_rb);
                }
            }
        }
        if (with_depth) {
            VR_LOGI("Eye swapchain %dx%d ready (tile MSAA: %s)", width, height, use_msaa ? "4x" : "1x");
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

    void apply_safe_quest_clocks() {
        const VrState& vr = VrState::get();
        applied_graphics_preset = vr.comfort.graphics_preset;
        if (ext_perf) {
            PFN_xrPerfSettingsSetPerformanceLevelEXT fn = nullptr;
            if (XR_SUCCEEDED(xrGetInstanceProcAddr(xr_instance, "xrPerfSettingsSetPerformanceLevelEXT",
                                                   reinterpret_cast<PFN_xrVoidFunction*>(&fn))) && fn) {
                const XrPerfSettingsLevelEXT gpu_level =
                    (vr.comfort.graphics_preset >= 2)
                        ? XR_PERF_SETTINGS_LEVEL_BOOST_EXT
                        : XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT;
                fn(session, XR_PERF_SETTINGS_DOMAIN_CPU_EXT, XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT);
                fn(session, XR_PERF_SETTINGS_DOMAIN_GPU_EXT, gpu_level);
            }
        }
        apply_refresh_rate(static_cast<float>(vr.comfort.refresh_rate_hz));
    }

    void apply_refresh_rate(float hz) {
        applied_refresh_hz = static_cast<int>(hz);
        if (!ext_refresh || xr_instance == XR_NULL_HANDLE || session == XR_NULL_HANDLE) return;
        PFN_xrRequestDisplayRefreshRateFB fn = nullptr;
        if (XR_SUCCEEDED(xrGetInstanceProcAddr(xr_instance, "xrRequestDisplayRefreshRateFB",
                                               reinterpret_cast<PFN_xrVoidFunction*>(&fn))) && fn) {
            fn(session, hz);
        }
    }

    void recenter_view() {
        VrState& vr = VrState::get();
        vr.base_yaw_deg = last_raw_yaw_deg;
        vr.snap_yaw_deg = 0.0f;
        screen_yaw_rad = -last_raw_yaw_deg * kDegToRad;
        origin_x = 0.5f * (views[0].pose.position.x + views[1].pose.position.x);
        origin_y = 0.5f * (views[0].pose.position.y + views[1].pose.position.y);
        origin_z = 0.5f * (views[0].pose.position.z + views[1].pose.position.z);
        origin_init = true;
    }

    void draw_mesh(GLuint vbo, GLsizei count, const Mat4& vp, const Mat4& model, float flicker) const {
        if (!vbo || count <= 0 || !lit_prog) return;
        const Mat4 mvp = mat4_mul(vp, model);
        const VrHandLighting& hl = VrState::get().hand_lighting;
        glUniformMatrix4fv(loc_mvp, 1, GL_FALSE, mvp.m);
        glUniformMatrix4fv(loc_model, 1, GL_FALSE, model.m);
        glUniform1f(loc_flicker, flicker);
        if (loc_amb >= 0) glUniform3f(loc_amb, hl.amb_r, hl.amb_g, hl.amb_b);
        if (loc_key >= 0) glUniform3f(loc_key, hl.key_r, hl.key_g, hl.key_b);
        if (loc_warm >= 0) glUniform3f(loc_warm, hl.warm_r, hl.warm_g, hl.warm_b);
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

    void draw_vignette_overlay(float strength) const {
        if (!vignette_prog || !blit_vbo || strength <= 0.01f) return;
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(vignette_prog);
        glUniform1f(loc_vig_strength, strength);
        glBindBuffer(GL_ARRAY_BUFFER, blit_vbo);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(0);
        glDisable(GL_BLEND);
    }

    // Render calm dark backdrop (if startup/title), 6DoF Link arms/hands/equipped item, pointer laser, and comfort vignette.
    void render_vr_overlay(int eye, bool backdrop_only, bool hide_hands = false) {
        if (!lit_prog || eye < 0 || eye > 1) return;
        const VrState& vr = VrState::get();
        const bool allow_hands = !backdrop_only && !hide_hands && !vr.in_title_menu;
        const bool draw_hands = (allow_hands || vr.comfort.quick_menu_open) && (hand_valid[0] || hand_valid[1]);
        const bool draw_vignette = !backdrop_only && vr.comfort.comfort_vignette && move_intensity > 0.15f;
        if (!backdrop_only && !draw_hands && !draw_vignette) return;

        const int w = eye_swapchains[eye].width;
        const int h = eye_swapchains[eye].height;
        const uint32_t fbo = eye_swapchains[eye].buffers[eye_swapchains[eye].current_index].fbo;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

        if (backdrop_only) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            // Solid pitch-black theater backdrop for the floating flatscreen start menu.
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        } else if (draw_hands) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glClear(GL_DEPTH_BUFFER_BIT);
        }

        if (draw_hands) {
            const XrPosef& ep = views[eye].pose;
            const XrFovf& ef = views[eye].fov;
            const Mat4 view = mat4_view_from_quat_pos(ep.orientation.x, ep.orientation.y, ep.orientation.z, ep.orientation.w,
                                                      ep.position.x, ep.position.y, ep.position.z);
            const Mat4 proj = mat4_proj_from_fov(ef.angleLeft, ef.angleRight, ef.angleUp, ef.angleDown, 0.04f, 40.0f);
            const Mat4 vp = mat4_mul(proj, view);
            const float t = static_cast<float>(frame_counter) * 0.08f;
            const float flicker = 0.88f + 0.12f * std::sin(t) * std::cos(t * 1.7f);

            // Lazily extrude native equipped sword & shield sprites into 3D voxel VBOs on equip change.
            if (vr.voxel_sword.version != voxel_sword_ver && !vr.voxel_sword.rgba.empty()) {
                if (voxel_sword_vbo) glDeleteBuffers(1, &voxel_sword_vbo);
                const auto vm = build_voxel_sword_mesh(vr.voxel_sword);
                voxel_sword_vbo = upload_mesh(vm);
                voxel_sword_count = static_cast<GLsizei>(vm.size());
                voxel_sword_ver = vr.voxel_sword.version;
            }
            if (vr.voxel_shield.version != voxel_shield_ver && !vr.voxel_shield.rgba.empty()) {
                if (voxel_shield_vbo) glDeleteBuffers(1, &voxel_shield_vbo);
                const auto vm = build_voxel_shield_mesh(vr.voxel_shield);
                voxel_shield_vbo = upload_mesh(vm);
                voxel_shield_count = static_cast<GLsizei>(vm.size());
                voxel_shield_ver = vr.voxel_shield.version;
            }
            if (vr.voxel_item.version != voxel_item_ver) {
                if (voxel_item_vbo) {
                    glDeleteBuffers(1, &voxel_item_vbo);
                    voxel_item_vbo = 0;
                    voxel_item_count = 0;
                }
                if (!vr.voxel_item.rgba.empty()) {
                    const auto vm = build_voxel_item_mesh(vr.voxel_item);
                    voxel_item_vbo = upload_mesh(vm);
                    voxel_item_count = static_cast<GLsizei>(vm.size());
                }
                voxel_item_ver = vr.voxel_item.version;
            }

            glUseProgram(lit_prog);
            for (int hand = 0; hand < 2; ++hand) {
                if (!hand_valid[hand]) continue;
                const XrPosef& hp = hand_poses[hand];
                const Mat4 model = mat4_from_quat_pos(hp.orientation.x, hp.orientation.y, hp.orientation.z, hp.orientation.w,
                                                      hp.position.x, hp.position.y, hp.position.z);
                if (hand == 0 && voxel_shield_vbo && voxel_shield_count > 0 && hand_arm_vbo[0]) {
                    draw_mesh(hand_arm_vbo[0], hand_arm_count[0], vp, model, flicker);
                    draw_mesh(voxel_shield_vbo, voxel_shield_count, vp, model, flicker);
                } else if (hand == 1 && voxel_sword_vbo && voxel_sword_count > 0 && hand_arm_vbo[1]) {
                    draw_mesh(hand_arm_vbo[1], hand_arm_count[1], vp, model, flicker);
                    draw_mesh(voxel_sword_vbo, voxel_sword_count, vp, model, flicker);
                } else {
                    draw_mesh(hand_vbo[hand], hand_count[hand], vp, model, flicker);
                }
                if (hand == 0 && voxel_item_vbo && voxel_item_count > 0) {
                    draw_mesh(voxel_item_vbo, voxel_item_count, vp, model, flicker);
                }
                if (hand == 1) {
                    const int idx = static_cast<int>(vr.equipped_item);
                    if (voxel_item_vbo == 0 && idx > 0 && idx < 9 && item_vbo[idx]) {
                        draw_mesh(item_vbo[idx], item_count[idx], vp, model, flicker);
                    }
                    if ((vr.comfort.quick_menu_open || (!backdrop_only && !vr.in_title_menu && (vr.in_game_menu || vr.in_dialogue))) && vr.menu_pointer.active && !vr.menu_pointer.direct_touch && laser_vbo) {
                        draw_mesh(laser_vbo, laser_count, vp, model, 1.0f);
                    }
                }
            }
            glDisableVertexAttribArray(0);
            glDisableVertexAttribArray(1);
            glDisableVertexAttribArray(2);
        }

        if (draw_vignette) {
            draw_vignette_overlay(std::clamp(move_intensity * 0.75f, 0.0f, 0.75f));
        }

        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glUseProgram(0);
        glDisable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    // Update native VR menu interaction: direct physical finger-touch OR laser-pointer raycast onto the floating screen.
    void update_menu_pointer(bool in_menu, float right_trigger) {
        VrState& vr = VrState::get();
        vr.menu_pointer = {};
        if (!in_menu || (!hand_valid[0] && !hand_valid[1])) {
            prev_menu_ptr_pressed = false;
            return;
        }
        const bool vr_menu = vr.comfort.quick_menu_open;
        const bool game_menu = !vr_menu && prev_in_game_menu && !vr.in_title_menu;
        const bool dialogue_only = !vr_menu && !game_menu && prev_in_dialogue && !vr.in_title_menu;
        const float dist = vr_menu ? 1.55f : (dialogue_only ? 1.45f : (game_menu ? 1.80f : 1.65f));
        const float sy = std::sin(screen_yaw_rad), cy = std::cos(screen_yaw_rad);
        const float quad_w = vr_menu ? 1.35f : (dialogue_only ? 1.65f : (game_menu ? 2.05f : 2.25f));
        const float menu_h = 1.35f * static_cast<float>(QuestVrMenu::kHeight) / static_cast<float>(QuestVrMenu::kWidth);
        const float quad_h = vr_menu ? menu_h : (dialogue_only ? 0.93f : (game_menu ? 1.15f : 1.27f));
        // Quad center & basis in LOCAL space
        const float qcx = -dist * sy, qcy = dialogue_only ? -0.04f : 0.02f, qcz = -dist * cy;
        const float rx_axis = cy, rz_axis = -sy;     // Quad +Right
        const float nx = sy, nz = cy;                // Quad normal pointing back toward player

        auto eval_uv = [&](float hx, float hy, float hz, float& u, float& v) -> bool {
            const float dx = hx - qcx, dy = hy - qcy, dz = hz - qcz;
            const float local_x = dx * rx_axis + dz * rz_axis;
            u = local_x / quad_w + 0.5f;
            v = 0.5f - dy / quad_h;
            return u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f;
        };

        // 1. Check direct fingertip touch on either hand (within 6cm of the floating quad plane)
        for (int hand = 1; hand >= 0; --hand) {
            if (!hand_valid[hand]) continue;
            const XrVector3f& p = hand_poses[hand].position;
            const float plane_d = (p.x - qcx) * nx + (p.z - qcz) * nz;
            float u = 0.5f, v = 0.5f;
            if (std::fabs(plane_d) < 0.06f && eval_uv(p.x, p.y, p.z, u, v)) {
                vr.menu_pointer = {true, true, true, u, v};
                if (!prev_menu_ptr_pressed) cb_haptics(this, hand == 0 ? 0.30f : 0.0f, hand == 1 ? 0.30f : 0.0f, 0.03f);
                prev_menu_ptr_pressed = true;
                return;
            }
        }

        // 2. Fallback: right-hand laser pointer raycast onto the floating screen
        if (hand_valid[1]) {
            const XrVector3f& o = hand_poses[1].position;
            float fx = 0.0f, fy = 0.0f, fz = -1.0f;
            quat_forward(hand_poses[1].orientation, fx, fy, fz);
            const float denom = fx * nx + fz * nz;
            if (std::fabs(denom) > 1e-4f) {
                const float t = ((qcx - o.x) * nx + (qcz - o.z) * nz) / denom;
                if (t > 0.05f && t < 5.0f) {
                    const float hx = o.x + fx * t, hy = o.y + fy * t, hz = o.z + fz * t;
                    float u = 0.5f, v = 0.5f;
                    if (eval_uv(hx, hy, hz, u, v)) {
                        const bool clicked = right_trigger > 0.60f;
                        vr.menu_pointer = {true, clicked, false, u, v};
                        if (clicked && !prev_menu_ptr_pressed) cb_haptics(this, 0.0f, 0.22f, 0.025f);
                        prev_menu_ptr_pressed = clicked;
                        return;
                    }
                }
            }
        }
        prev_menu_ptr_pressed = false;
    }

    bool setup_actions() {
        XrActionSetCreateInfo asci{XR_TYPE_ACTION_SET_CREATE_INFO, nullptr, {}, {}, 0};
        std::strcpy(asci.actionSetName, "gameplay");
        std::strcpy(asci.localizedActionSetName, "Gameplay");
        if (XR_FAILED(xrCreateActionSet(xr_instance, &asci, &action_set))) return false;

        xrStringToPath(xr_instance, "/user/hand/left", &hand_paths[0]);
        xrStringToPath(xr_instance, "/user/hand/right", &hand_paths[1]);

        auto make_act = [&](XrActionType type, const char* name, const char* label, XrAction& out, bool both = false) -> bool {
            XrActionCreateInfo ci{XR_TYPE_ACTION_CREATE_INFO, nullptr, {}, type,
                                  both ? 2u : 0u, both ? hand_paths : nullptr, {}};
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
            if (XR_SUCCEEDED(xrStringToPath(xr_instance, path_str, &p))) bindings.push_back({act, p});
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
        return (eye == 0 || eye == 1) ? self->acquire_swapchain(self->eye_swapchains[eye], w, h) : 0;
    }
    static void cb_end_eye(void* user, int eye) {
        auto* self = static_cast<Impl*>(user);
        if (eye != 0 && eye != 1) return;
        const VrState& vr = VrState::get();
        if (vr.in_title_menu || vr.in_game_menu || vr.in_dialogue || vr.comfort.quick_menu_open || vr.mode == VrCameraMode::kFirstPerson || vr.comfort.comfort_vignette) {
            self->render_vr_overlay(eye, false);
        }
        self->release_swapchain(self->eye_swapchains[eye]);
    }
    static void cb_haptics(void* user, float left, float right, float seconds) {
        auto* self = static_cast<Impl*>(user);
        if (!self->session_running || self->act_haptic == XR_NULL_HANDLE) return;
        const int hlevel = VrState::get().comfort.haptics_level;
        const float hscale = (hlevel <= 0) ? 0.0f : (hlevel == 1 ? 0.6f : 1.0f);
        const XrDuration dur = static_cast<XrDuration>(std::clamp(seconds, 0.02f, 2.0f) * 1e9f);
        const float amps[2] = {std::clamp(left * hscale, 0.0f, 1.0f), std::clamp(right * hscale, 0.0f, 1.0f)};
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
    static jobject g_loader_activity = nullptr;
    PFN_xrInitializeLoaderKHR init_loader = nullptr;
    if (XR_SUCCEEDED(xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR",
                                           reinterpret_cast<PFN_xrVoidFunction*>(&init_loader))) && init_loader) {
        JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
        JavaVM* vm = nullptr;
        if (env) env->GetJavaVM(&vm);
        jobject local_act = static_cast<jobject>(SDL_AndroidGetActivity());
        if (env && local_act) {
            if (!g_loader_activity) g_loader_activity = env->NewGlobalRef(local_act);
            env->DeleteLocalRef(local_act);
        }
        XrLoaderInitInfoAndroidKHR loader_info{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR, nullptr, vm, g_loader_activity};
        init_loader(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&loader_info));
    }
#endif

    uint32_t ext_count = 0;
    xrEnumerateInstanceExtensionProperties(nullptr, 0, &ext_count, nullptr);
    std::vector<XrExtensionProperties> avail(ext_count, {XR_TYPE_EXTENSION_PROPERTIES, nullptr, {}, 0});
    if (ext_count > 0) xrEnumerateInstanceExtensionProperties(nullptr, ext_count, &ext_count, avail.data());
    auto has_ext = [&](const char* name) {
        for (const auto& e : avail) {
            if (std::strcmp(e.extensionName, name) == 0) return true;
        }
        return false;
    };

    std::vector<const char*> extensions;
    extensions.push_back(XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME);
#if defined(__ANDROID__)
    extensions.push_back(XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME);
#endif
    if (has_ext(XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME)) {
        extensions.push_back(XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME);
        d->ext_perf = true;
    }
    if (has_ext(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME)) {
        extensions.push_back(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
        d->ext_refresh = true;
    }
#ifdef XR_FB_composition_layer_settings
    if (has_ext(XR_FB_COMPOSITION_LAYER_SETTINGS_EXTENSION_NAME)) {
        extensions.push_back(XR_FB_COMPOSITION_LAYER_SETTINGS_EXTENSION_NAME);
        d->ext_layer_settings = true;
    }
#endif

    XrInstanceCreateInfo ici{XR_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, {}, 0, nullptr,
                             static_cast<uint32_t>(extensions.size()), extensions.data()};
    std::strcpy(ici.applicationInfo.applicationName, "Dungeons of Infinity VR");
    ici.applicationInfo.applicationVersion = 2;
    std::strcpy(ici.applicationInfo.engineName, "BeyondVR");
    ici.applicationInfo.engineVersion = 2;
    ici.applicationInfo.apiVersion = XR_CURRENT_API_VERSION;

#if defined(__ANDROID__)
    JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    JavaVM* vm = nullptr;
    if (env) env->GetJavaVM(&vm);
    jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
    XrInstanceCreateInfoAndroidKHR android_ici{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR, nullptr, vm, activity};
    ici.next = &android_ici;
#endif

    XrResult inst_res = xrCreateInstance(&ici, &d->xr_instance);
    if (XR_FAILED(inst_res)) {
        d->ext_perf = d->ext_refresh = d->ext_layer_settings = false;
        std::vector<const char*> core_exts;
        core_exts.push_back(XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME);
#if defined(__ANDROID__)
        core_exts.push_back(XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME);
#endif
        ici.enabledExtensionCount = static_cast<uint32_t>(core_exts.size());
        ici.enabledExtensionNames = core_exts.data();
        inst_res = xrCreateInstance(&ici, &d->xr_instance);
    }
    if (XR_FAILED(inst_res)) {
        VR_LOGE("xrCreateInstance failed (%d)", static_cast<int>(inst_res));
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
    VR_LOGI("OpenXR instance created");

    XrSystemGetInfo sgi{XR_TYPE_SYSTEM_GET_INFO, nullptr, XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
    if (XR_FAILED(xrGetSystem(d->xr_instance, &sgi, &d->system_id))) {
        xrDestroyInstance(d->xr_instance);
        delete d;
        error = "OpenXR: no HMD system available";
        return false;
    }

    PFN_xrGetOpenGLESGraphicsRequirementsKHR get_reqs = nullptr;
    if (XR_SUCCEEDED(xrGetInstanceProcAddr(d->xr_instance, "xrGetOpenGLESGraphicsRequirementsKHR",
                                           reinterpret_cast<PFN_xrVoidFunction*>(&get_reqs))) && get_reqs) {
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

    uint32_t view_count = 0;
    xrEnumerateViewConfigurationViews(d->xr_instance, d->system_id, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                      0, &view_count, nullptr);
    std::vector<XrViewConfigurationView> view_configs(std::max(view_count, 2u),
                                                      {XR_TYPE_VIEW_CONFIGURATION_VIEW, nullptr, 0, 0, 0, 0, 0, 0});
    xrEnumerateViewConfigurationViews(d->xr_instance, d->system_id, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                      static_cast<uint32_t>(view_configs.size()), &view_count, view_configs.data());

    for (int eye = 0; eye < 2; ++eye) {
        const int rec_w = static_cast<int>(view_configs[static_cast<size_t>(eye)].recommendedImageRectWidth);
        const int rec_h = static_cast<int>(view_configs[static_cast<size_t>(eye)].recommendedImageRectHeight);
        const int base_w = rec_w > 0 ? rec_w : 1680;
        const int base_h = rec_h > 0 ? rec_h : 1760;
        const int w = std::min(((static_cast<int>(std::lround(base_w * 1.35)) + 15) / 16) * 16, 2240);
        const int h = std::min(((static_cast<int>(std::lround(base_h * 1.35)) + 15) / 16) * 16, 2304);
        if (!d->create_swapchain(d->eye_swapchains[eye], w, h, true)) {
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
    d->create_swapchain(d->menu_swapchain, QuestVrMenu::kWidth, QuestVrMenu::kHeight, false);
    glGenTextures(1, &d->menu_tex);
    glBindTexture(GL_TEXTURE_2D, d->menu_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenTextures(1, &d->hud_vr_tex);
    glBindTexture(GL_TEXTURE_2D, d->hud_vr_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    d->setup_actions();

    d->blit_prog = make_blit_program();
    constexpr float kQuad[] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};
    glGenBuffers(1, &d->blit_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, d->blit_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuad), kQuad, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    d->vignette_prog = make_vignette_program();
    if (d->vignette_prog) d->loc_vig_strength = glGetUniformLocation(d->vignette_prog, "u_strength");

    d->lit_prog = make_lit3d_program();
    if (d->lit_prog) {
        d->loc_mvp = glGetUniformLocation(d->lit_prog, "u_mvp");
        d->loc_model = glGetUniformLocation(d->lit_prog, "u_model");
        d->loc_flicker = glGetUniformLocation(d->lit_prog, "u_flicker");
        d->loc_amb = glGetUniformLocation(d->lit_prog, "u_amb");
        d->loc_key = glGetUniformLocation(d->lit_prog, "u_key");
        d->loc_warm = glGetUniformLocation(d->lit_prog, "u_warm");
    }

    // Load themed dark-fantasy splash image from APK assets/vr_splash.png for smooth in-app loading quad.
    if (SDL_RWops* rw = SDL_RWFromFile("vr_splash.png", "rb")) {
        const Sint64 sz = SDL_RWsize(rw);
        if (sz > 0 && sz < 16 * 1024 * 1024) {
            std::vector<uint8_t> raw(static_cast<size_t>(sz));
            if (SDL_RWread(rw, raw.data(), 1, raw.size()) == raw.size()) {
                Pixels px;
                if (read_png({raw.data(), raw.size()}, px) && px.width > 0 && px.height > 0) {
                    const size_t stride = static_cast<size_t>(px.width) * 4u;
                    std::vector<uint8_t> flipped(px.rgba.size());
                    for (int row = 0; row < px.height; ++row) {
                        const size_t src_off = static_cast<size_t>(row) * stride;
                        const size_t dst_off = static_cast<size_t>(px.height - 1 - row) * stride;
                        std::memcpy(flipped.data() + dst_off, px.rgba.data() + src_off, stride);
                    }
                    glGenTextures(1, &d->splash_tex);
                    glBindTexture(GL_TEXTURE_2D, d->splash_tex);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, px.width, px.height, 0,
                                 GL_RGBA, GL_UNSIGNED_BYTE, flipped.data());
                    glBindTexture(GL_TEXTURE_2D, 0);
                    VR_LOGI("Loaded themed VR splash texture (%dx%d)", px.width, px.height);
                }
            }
        }
        SDL_RWclose(rw);
    }
    const auto laser = build_laser_mesh();
    d->laser_vbo = upload_mesh(laser);
    d->laser_count = static_cast<GLsizei>(laser.size());
    for (int hand = 0; hand < 2; ++hand) {
        const auto hm = build_link_hand_mesh(hand == 1, true);
        d->hand_vbo[hand] = upload_mesh(hm);
        d->hand_count[hand] = static_cast<GLsizei>(hm.size());
        const auto am = build_link_hand_mesh(hand == 1, false);
        d->hand_arm_vbo[hand] = upload_mesh(am);
        d->hand_arm_count[hand] = static_cast<GLsizei>(am.size());
    }
    for (int i = 1; i < 9; ++i) {
        const auto im = build_item_mesh(static_cast<VrEquippedItem>(i));
        d->item_vbo[i] = upload_mesh(im);
        d->item_count[i] = static_cast<GLsizei>(im.size());
    }

    impl_ = d;

    VrState& vr = VrState::get();
    vr.active = true;
    vr.callbacks.user = d;
    vr.callbacks.begin_eye = &Impl::cb_begin_eye;
    vr.callbacks.end_eye = &Impl::cb_end_eye;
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
    vr.menu_pointer = {};

    if (impl_->laser_vbo) glDeleteBuffers(1, &impl_->laser_vbo);
    for (int hand = 0; hand < 2; ++hand) {
        if (impl_->hand_vbo[hand]) glDeleteBuffers(1, &impl_->hand_vbo[hand]);
        if (impl_->hand_arm_vbo[hand]) glDeleteBuffers(1, &impl_->hand_arm_vbo[hand]);
        if (impl_->hand_spaces[hand] != XR_NULL_HANDLE) xrDestroySpace(impl_->hand_spaces[hand]);
    }
    if (impl_->voxel_sword_vbo) glDeleteBuffers(1, &impl_->voxel_sword_vbo);
    if (impl_->voxel_shield_vbo) glDeleteBuffers(1, &impl_->voxel_shield_vbo);
    if (impl_->voxel_item_vbo) glDeleteBuffers(1, &impl_->voxel_item_vbo);
    for (int i = 1; i < 9; ++i) {
        if (impl_->item_vbo[i]) glDeleteBuffers(1, &impl_->item_vbo[i]);
    }
    if (impl_->lit_prog) glDeleteProgram(impl_->lit_prog);
    if (impl_->vignette_prog) glDeleteProgram(impl_->vignette_prog);
    if (impl_->blit_vbo) glDeleteBuffers(1, &impl_->blit_vbo);
    if (impl_->menu_tex) glDeleteTextures(1, &impl_->menu_tex);
    if (impl_->hud_vr_tex) glDeleteTextures(1, &impl_->hud_vr_tex);
    if (impl_->splash_tex) glDeleteTextures(1, &impl_->splash_tex);
    if (impl_->blit_prog) glDeleteProgram(impl_->blit_prog);
    impl_->destroy_swapchain(impl_->eye_swapchains[0]);
    impl_->destroy_swapchain(impl_->eye_swapchains[1]);
    impl_->destroy_swapchain(impl_->hud_swapchain);
    impl_->destroy_swapchain(impl_->menu_swapchain);
    if (impl_->action_set != XR_NULL_HANDLE) xrDestroyActionSet(impl_->action_set);
    if (impl_->local_space != XR_NULL_HANDLE) xrDestroySpace(impl_->local_space);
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
            if (sc->state == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo sbi{XR_TYPE_SESSION_BEGIN_INFO, nullptr, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
                if (XR_SUCCEEDED(xrBeginSession(impl_->session, &sbi))) {
                    impl_->session_running = true;
                    VR_LOGI("OpenXR session running");
                    if (!impl_->opt_applied) {
                        impl_->apply_safe_quest_clocks();
                        impl_->opt_applied = true;
                    }
                }
            } else if (sc->state == XR_SESSION_STATE_STOPPING) {
                xrEndSession(impl_->session);
                impl_->session_running = false;
            }
        }
        ev = {XR_TYPE_EVENT_DATA_BUFFER, nullptr, {}};
    }

    vr.active = impl_->session_running;
    vr.rendered_world = false;
    vr.rendered_hud = false;
    vr.in_title_menu = false;
    vr.in_game_menu = false;
    vr.in_dialogue = false;
    vr.loading_world = false;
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
            const XrQuaternionf& q = impl_->views[0].pose.orientation;
            quat_to_camera_angles(q.x, q.y, q.z, q.w, raw_yaw, raw_pitch, raw_roll);
            impl_->last_raw_yaw_deg = raw_yaw;
            if (!impl_->screen_yaw_init) {
                impl_->screen_yaw_rad = -raw_yaw * kDegToRad;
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
            const float frame_yaw_rad = (vr.snap_yaw_deg - vr.base_yaw_deg) * kDegToRad;
            const float cf = std::cos(frame_yaw_rad), sf = std::sin(frame_yaw_rad);

            for (int eye = 0; eye < 2; ++eye) {
                const XrView& xv = impl_->views[eye];
                VrEyePose& out = vr.eyes[eye];
                out.pos_x = xv.pose.position.x;
                out.pos_y = xv.pose.position.y;
                out.pos_z = xv.pose.position.z;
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
    }

    // Contextual damage/pickup haptics & selective-category FP HUD pulse
    if (impl_->hud_pulse_frames > 0) {
        if (--impl_->hud_pulse_frames == 0) impl_->hud_pulse_mask = 0;
    }
    if (vr.player_hearts_q >= 0) {
        if (impl_->last_hearts >= 0 && vr.player_hearts_q != impl_->last_hearts) {
            impl_->hud_pulse_frames = 210;  // ~2.3s selective Hearts pulse
            impl_->hud_pulse_mask |= QuestVrHud::kHearts;
            if (impl_->last_hearts > 0 && vr.player_hearts_q < impl_->last_hearts) {
                apply_haptics(0.75f, 0.75f, 0.14f);  // Dual-hand damage thump
            }
        } else if (vr.player_hearts_q > 0 && vr.player_hearts_q <= 8 && (impl_->frame_counter % 75u) == 0u) {
            apply_haptics(0.28f, 0.0f, 0.06f);   // Subtle low-health left-hand heartbeat
        }
        impl_->last_hearts = vr.player_hearts_q;
    }
    if (vr.player_magic >= 0) {
        if (impl_->last_magic >= 0 && vr.player_magic != impl_->last_magic) {
            impl_->hud_pulse_frames = std::max(impl_->hud_pulse_frames, 180);
            impl_->hud_pulse_mask |= QuestVrHud::kMagic;
        }
        impl_->last_magic = vr.player_magic;
    }
    if (vr.player_rupees >= 0) {
        if (impl_->last_rupees >= 0 && vr.player_rupees != impl_->last_rupees) {
            impl_->hud_pulse_frames = std::max(impl_->hud_pulse_frames, 180);
            impl_->hud_pulse_mask |= QuestVrHud::kRupees;
        }
        impl_->last_rupees = vr.player_rupees;
    }
    if (vr.player_keys >= 0) {
        if (impl_->last_keys >= 0 && vr.player_keys != impl_->last_keys) {
            impl_->hud_pulse_frames = std::max(impl_->hud_pulse_frames, 210);
            impl_->hud_pulse_mask |= QuestVrHud::kKeys;
        }
        impl_->last_keys = vr.player_keys;
    }

    if (!impl_->input_polled_this_step) {
        poll_input();
    } else if (impl_->frame_state.predictedDisplayTime > 0) {
        // Refresh 6DoF hand poses at the newly predicted display time without double-stepping input/gestures.
        for (int hand = 0; hand < 2; ++hand) {
            impl_->hand_valid[hand] = false;
            if (impl_->hand_spaces[hand] == XR_NULL_HANDLE || impl_->act_hand_pose == XR_NULL_HANDLE) continue;
            XrActionStateGetInfo pgi{XR_TYPE_ACTION_STATE_GET_INFO, nullptr, impl_->act_hand_pose, impl_->hand_paths[hand]};
            XrActionStatePose pst{XR_TYPE_ACTION_STATE_POSE, nullptr, XR_FALSE};
            if (XR_FAILED(xrGetActionStatePose(impl_->session, &pgi, &pst)) || !pst.isActive) continue;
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
    impl_->input_polled_this_step = false;
}

void QuestXR::poll_input() {
    if (!impl_ || !impl_->session_running || impl_->action_set == XR_NULL_HANDLE) return;
    impl_->input_polled_this_step = true;
    VrState& vr = VrState::get();

    XrActiveActionSet aas{impl_->action_set, XR_NULL_PATH};
    XrActionsSyncInfo asi{XR_TYPE_ACTIONS_SYNC_INFO, nullptr, 1, &aas};
    if (XR_FAILED(xrSyncActions(impl_->session, &asi))) return;

    // Locate both Touch Plus controllers AFTER xrSyncActions() so 6DoF poses stay live every frame.
    if (impl_->frame_state.predictedDisplayTime > 0) {
        for (int hand = 0; hand < 2; ++hand) {
            impl_->hand_valid[hand] = false;
            if (impl_->hand_spaces[hand] == XR_NULL_HANDLE || impl_->act_hand_pose == XR_NULL_HANDLE) continue;
            XrActionStateGetInfo pgi{XR_TYPE_ACTION_STATE_GET_INFO, nullptr, impl_->act_hand_pose, impl_->hand_paths[hand]};
            XrActionStatePose pst{XR_TYPE_ACTION_STATE_POSE, nullptr, XR_FALSE};
            if (XR_FAILED(xrGetActionStatePose(impl_->session, &pgi, &pst)) || !pst.isActive) continue;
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

    // Optional hand-directed movement: rotate Left Stick vector by left-hand yaw relative to head yaw.
    if (vr.comfort.hand_directed_move && impl_->has_world_frame && impl_->hand_valid[0]) {
        float hy = 0.0f, hp = 0.0f, hr = 0.0f;
        const XrQuaternionf& hq = impl_->hand_poses[0].orientation;
        quat_to_camera_angles(hq.x, hq.y, hq.z, hq.w, hy, hp, hr);
        const float delta = (hy - impl_->last_raw_yaw_deg) * kDegToRad;
        const float c = std::cos(delta), s = std::sin(delta);
        const float lx = in.left_x, ly = in.left_y;
        in.left_x = lx * c - ly * s;
        in.left_y = lx * s + ly * c;
    }
    impl_->move_intensity = std::clamp(std::hypot(in.left_x, in.left_y), 0.0f, 1.0f);

    const bool lstick_click = read_bool(impl_->act_stick_l_click);
    const bool rstick_click = read_bool(impl_->act_stick_r_click);
    const bool both_sticks = lstick_click && rstick_click;

    // Click both thumbsticks together (L3+R3): toggle the dedicated native VR Settings Menu anywhere.
    if (both_sticks && !impl_->prev_both_sticks) {
        vr.comfort.quick_menu_open = !vr.comfort.quick_menu_open;
        if (vr.comfort.quick_menu_open) {
            impl_->screen_yaw_rad = -impl_->last_raw_yaw_deg * kDegToRad;
            impl_->menu_dirty = true;
            impl_->menu_hover_row = -1;
        } else {
            std::vector<uint8_t>().swap(impl_->menu_rgba);
        }
        apply_haptics(0.35f, 0.35f, 0.05f);
    }

    // Native VR menu pointer: active for VR Settings and in-game menus/dialogs; disabled on start menu.
    impl_->update_menu_pointer(vr.comfort.quick_menu_open || (!vr.in_title_menu && impl_->has_world_frame && (impl_->prev_in_game_menu || impl_->prev_in_dialogue)), in.right_trigger);

    // Dedicated native VR Settings Menu input handler (intercepts game controls while open).
    if (vr.comfort.quick_menu_open) {
        const bool btn_a = read_bool(impl_->act_a);
        const bool btn_b = read_bool(impl_->act_b);
        const bool nav_up = (in.left_y < -0.55f);
        const bool nav_down = (in.left_y > 0.55f);
        const bool nav_left = (in.left_x < -0.55f);
        const bool nav_right = (in.left_x > 0.55f);

        int hover = -1;
        if (vr.menu_pointer.active) {
            hover = QuestVrMenu::row_from_uv(vr.menu_pointer.u, vr.menu_pointer.v);
        }
        if (hover != impl_->menu_hover_row) {
            impl_->menu_hover_row = hover;
            impl_->menu_dirty = true;
        }

        if (nav_up && !impl_->prev_vr_menu_up) {
            vr.comfort.quick_menu_cursor = (vr.comfort.quick_menu_cursor + QuestVrMenu::kRowCount - 1) % QuestVrMenu::kRowCount;
            impl_->menu_dirty = true;
            apply_haptics(0.18f, 0.0f, 0.025f);
        } else if (nav_down && !impl_->prev_vr_menu_down) {
            vr.comfort.quick_menu_cursor = (vr.comfort.quick_menu_cursor + 1) % QuestVrMenu::kRowCount;
            impl_->menu_dirty = true;
            apply_haptics(0.18f, 0.0f, 0.025f);
        }

        bool changed = false;
        if (nav_left && !impl_->prev_vr_menu_left) {
            changed = QuestVrMenu::adjust_row(vr, vr.comfort.quick_menu_cursor, -1);
        } else if (nav_right && !impl_->prev_vr_menu_right) {
            changed = QuestVrMenu::adjust_row(vr, vr.comfort.quick_menu_cursor, 1);
        } else if (btn_a && !impl_->prev_vr_menu_a) {
            changed = QuestVrMenu::adjust_row(vr, vr.comfort.quick_menu_cursor, 1);
        } else if (vr.menu_pointer.active && vr.menu_pointer.pressed && !impl_->prev_vr_menu_click && hover >= 0) {
            vr.comfort.quick_menu_cursor = hover;
            const int dir = (vr.menu_pointer.u >= 0.58f && vr.menu_pointer.u <= 0.72f) ? -1 : 1;
            changed = QuestVrMenu::adjust_row(vr, hover, dir);
        }

        if (changed) {
            if (vr.comfort.recenter_requested) {
                impl_->recenter_view();
                vr.comfort.recenter_requested = false;
            }
            if (vr.comfort.refresh_rate_hz != impl_->applied_refresh_hz) {
                impl_->apply_refresh_rate(static_cast<float>(vr.comfort.refresh_rate_hz));
            }
            if (vr.comfort.graphics_preset != impl_->applied_graphics_preset) {
                impl_->apply_safe_quest_clocks();
            }
            impl_->menu_dirty = true;
            apply_haptics(0.0f, 0.28f, 0.035f);
        }

        if (btn_b && !impl_->prev_vr_menu_b) {
            vr.comfort.quick_menu_open = false;
            std::vector<uint8_t>().swap(impl_->menu_rgba);
            apply_haptics(0.22f, 0.22f, 0.03f);
        }

        impl_->prev_vr_menu_up = nav_up;
        impl_->prev_vr_menu_down = nav_down;
        impl_->prev_vr_menu_left = nav_left;
        impl_->prev_vr_menu_right = nav_right;
        impl_->prev_vr_menu_a = btn_a;
        impl_->prev_vr_menu_b = btn_b;
        impl_->prev_vr_menu_click = vr.menu_pointer.active && vr.menu_pointer.pressed;
        impl_->prev_both_sticks = both_sticks;
        impl_->prev_rstick_click = rstick_click;
        impl_->prev_lstick_click = lstick_click;

        vr.input = {};
        vr.input.connected = true;
        return;
    }

    impl_->prev_vr_menu_up = impl_->prev_vr_menu_down = impl_->prev_vr_menu_left = impl_->prev_vr_menu_right = false;
    impl_->prev_vr_menu_a = impl_->prev_vr_menu_b = impl_->prev_vr_menu_click = false;

    // Turning: snap-turn (30° or 45°) or smooth-turn on Right Stick during active 3D gameplay.
    const bool in_gameplay = impl_->has_world_frame && !impl_->prev_in_game_menu && !impl_->prev_in_dialogue && !vr.in_title_menu;
    if (in_gameplay) {
        if (vr.comfort.smooth_turn) {
            if (std::fabs(in.right_x) > 0.18f) {
                vr.snap_yaw_deg = wrap_angle_deg(vr.snap_yaw_deg + in.right_x * 2.2f);
            }
        } else {
            if (impl_->snap_armed) {
                if (in.right_x > kSnapTurnThreshold) {
                    vr.snap_yaw_deg = wrap_angle_deg(vr.snap_yaw_deg + vr.comfort.snap_turn_deg);
                    impl_->snap_armed = false;
                } else if (in.right_x < -kSnapTurnThreshold) {
                    vr.snap_yaw_deg = wrap_angle_deg(vr.snap_yaw_deg - vr.comfort.snap_turn_deg);
                    impl_->snap_armed = false;
                }
            } else if (std::fabs(in.right_x) < kSnapTurnReset) {
                impl_->snap_armed = true;
            }
        }
        // Prevent GML's NovaThird_Look() from double-turning against VR snap/smooth yaw.
        in.right_x = 0.0f;
        in.right_y = 0.0f;
    }

    if (!both_sticks) {
        // Right-stick click alone: toggle First-Person VR <-> Directly-Behind-Link 3P VR.
        if (rstick_click && !impl_->prev_rstick_click && !lstick_click) {
            vr.mode = (vr.mode == VrCameraMode::kBehindLink) ? VrCameraMode::kFirstPerson : VrCameraMode::kBehindLink;
            impl_->menu_dirty = true;
            apply_haptics(0.0f, 0.35f, 0.06f);
        }
        // Left-stick click alone: recenter HMD yaw, 6DoF seated/standing origin, and floating screen.
        if (lstick_click && !impl_->prev_lstick_click && !rstick_click) {
            impl_->recenter_view();
            apply_haptics(0.35f, 0.0f, 0.06f);
        }
    }
    impl_->prev_both_sticks = both_sticks;
    impl_->prev_rstick_click = rstick_click;
    impl_->prev_lstick_click = lstick_click;

    uint32_t mask = 0;
    const bool btn_a_now = read_bool(impl_->act_a);
    const bool btn_b_now = read_bool(impl_->act_b);
    const bool btn_x_now = read_bool(impl_->act_x);
    const bool btn_y_now = read_bool(impl_->act_y);
    if (vr.comfort.vr_natural_controls && in_gameplay) {
        // Intuitive VR Touch Plus layout: Right Trigger = Sword/Attack, Left Trigger = Shield/Lock-on,
        // A = Interact/Confirm, B = Back/Sword, X = Item, Y = Map, Right Grip = Quick Item, Left Grip = Strafe.
        if (in.right_trigger > 0.45f || btn_b_now) mask |= (1u << 0);  // gp_face1 (Sword / Attack)
        if (btn_a_now) mask |= (1u << 1);                              // gp_face2 (Interact / Lift / Dash)
        if (btn_x_now || grip_r > 0.55f) mask |= (1u << 2);            // gp_face3 (Use Equipped Item)
        if (btn_y_now) mask |= (1u << 3);                              // gp_face4 (Map)
        if (grip_l > 0.50f) mask |= (1u << 4) | (1u << 7);             // L + ZR (Strafe / Focus)
        if (grip_r > 0.55f) mask |= (1u << 5);                         // R
        if (in.left_trigger > 0.45f) mask |= (1u << 6);                // ZL (Shield / Lock-on)
    } else {
        // Classic Gamepad layout (also used in 2D menus so A confirms and B goes back cleanly).
        if (btn_b_now) mask |= (1u << 0);                  // gp_face1 (B = Sword / Back)
        if (btn_a_now) mask |= (1u << 1);                  // gp_face2 (A = Confirm / Interact)
        if (btn_x_now) mask |= (1u << 2);                  // gp_face3 (X = Use Item)
        if (btn_y_now) mask |= (1u << 3);                  // gp_face4 (Y = Map)
        if (grip_l > 0.5f) mask |= (1u << 4);              // gp_shoulderl (L)
        if (grip_r > 0.5f) mask |= (1u << 5);              // gp_shoulderr (R)
        if (in.left_trigger > 0.5f) mask |= (1u << 6);     // gp_shoulderlb (ZL = Lock-on / Shield)
        if (in.right_trigger > 0.5f) mask |= (1u << 7);    // gp_shoulderrb (ZR = Strafe)
    }
    if (read_bool(impl_->act_menu)) mask |= (1u << 9);     // gp_start (Menu)
    if (in.left_y < -0.6f) mask |= (1u << 12);             // gp_padu
    if (in.left_y > 0.6f) mask |= (1u << 13);              // gp_padd
    if (in.left_x < -0.6f) mask |= (1u << 14);             // gp_padl
    if (in.left_x > 0.6f) mask |= (1u << 15);              // gp_padr

    // --- Real-World 6DoF Item Motion Controls (Active Only in 3D Gameplay) ---
    if (impl_->sword_cooldown_frames > 0) --impl_->sword_cooldown_frames;
    if (impl_->item_cooldown_frames > 0) --impl_->item_cooldown_frames;
    if (impl_->sword_hold_frames > 0) { --impl_->sword_hold_frames; mask |= (1u << 0); }
    if (impl_->item_hold_frames > 0) { --impl_->item_hold_frames; mask |= (1u << 2); }

    if (vr.comfort.motion_controls && in_gameplay && impl_->hand_valid[1]) {
        const XrVector3f& rp = impl_->hand_poses[1].position;
        const XrVector3f& hp = impl_->views[0].pose.position;
        const XrTime now = impl_->frame_state.predictedDisplayTime;
        float vx = 0.0f, vy = 0.0f, vz = 0.0f, speed = 0.0f;
        if (impl_->prev_right_valid && now > impl_->prev_hand_time) {
            const float dt = static_cast<float>(now - impl_->prev_hand_time) * 1e-9f;
            if (dt > 0.002f && dt < 0.15f) {
                vx = (rp.x - impl_->prev_right_pos.x) / dt;
                vy = (rp.y - impl_->prev_right_pos.y) / dt;
                vz = (rp.z - impl_->prev_right_pos.z) / dt;
                speed = std::sqrt(vx * vx + vy * vy + vz * vz);
            }
        }
        impl_->prev_right_pos = rp;
        impl_->prev_hand_time = now;
        impl_->prev_right_valid = true;

        // 1. Two-Handed Archer Bow Draw: hold Left Grip (bow) + pull Right Hand back while holding Right Trigger
        if (impl_->hand_valid[0] && grip_l > 0.5f && in.right_trigger > 0.5f) {
            const XrVector3f& lp = impl_->hand_poses[0].position;
            const float draw = std::sqrt((rp.x - lp.x) * (rp.x - lp.x) + (rp.y - lp.y) * (rp.y - lp.y) + (rp.z - lp.z) * (rp.z - lp.z));
            if (draw > 0.30f) {
                impl_->bow_drawing = true;
                const int step = static_cast<int>((draw - 0.30f) / 0.06f);
                if (step > impl_->bow_tick_step) {
                    impl_->bow_tick_step = step;
                    apply_haptics(0.18f, 0.25f, 0.025f);  // Bowstring tension tick
                }
            }
        } else if (impl_->bow_drawing) {
            impl_->bow_drawing = false;
            impl_->bow_tick_step = 0;
            if (impl_->item_cooldown_frames == 0) {
                mask |= (1u << 2);  // Fire arrow (X = Use Item)
                impl_->item_hold_frames = 5;
                impl_->item_cooldown_frames = 18;
                apply_haptics(0.25f, 0.50f, 0.06f);
            }
        }

        // 2. Bomb Grenade Throw / Boomerang Flick: hold Right Grip to prime, throw & release to toss
        if (grip_r > 0.5f) {
            if (!impl_->bomb_primed && (impl_->frame_counter % 20u) == 0u) apply_haptics(0.0f, 0.14f, 0.02f);
            impl_->bomb_primed = true;
        } else if (impl_->bomb_primed) {
            impl_->bomb_primed = false;
            if (speed > 1.35f && impl_->item_cooldown_frames == 0) {
                mask |= (1u << 2);  // Toss bomb / boomerang (X = Use Item)
                impl_->item_hold_frames = 5;
                impl_->item_cooldown_frames = 20;
                apply_haptics(0.0f, 0.45f, 0.055f);
            }
        }

        // 3. Potion / Food Drink: bring hand within 22cm of mouth/headset while gripping
        const float dist_to_mouth = std::sqrt((rp.x - hp.x) * (rp.x - hp.x) + (rp.y - (hp.y - 0.10f)) * (rp.y - (hp.y - 0.10f)) + (rp.z - hp.z) * (rp.z - hp.z));
        if (grip_r > 0.5f && dist_to_mouth < 0.22f && impl_->item_cooldown_frames == 0) {
            mask |= (1u << 2);
            impl_->item_hold_frames = 5;
            impl_->item_cooldown_frames = 35;
            apply_haptics(0.0f, 0.30f, 0.09f);
        }

        // 4. Overhead Hammer Slam: strong downward velocity while holding Right Trigger
        if (in.right_trigger > 0.5f && vy < -1.85f && impl_->item_cooldown_frames == 0) {
            mask |= (1u << 2);
            impl_->item_hold_frames = 5;
            impl_->item_cooldown_frames = 22;
            apply_haptics(0.35f, 0.70f, 0.09f);
        }

        // 5. Physical Sword Slash: brisk right-hand swing (when not holding grip/trigger for bow or bomb)
        if (!impl_->bow_drawing && grip_r < 0.5f && speed > 1.75f && impl_->sword_cooldown_frames == 0) {
            mask |= (1u << 0);  // B = Sword
            impl_->sword_hold_frames = 5;
            impl_->sword_cooldown_frames = 18;
            apply_haptics(0.0f, 0.55f, 0.065f);
        }

        // 6. Hylian Shield Raise (Left Hand): raise left forearm in front of chest/head to guard / lock-on (ZL)
        if (impl_->hand_valid[0]) {
            const XrVector3f& lp = impl_->hand_poses[0].position;
            const float horiz = std::hypot(lp.x - hp.x, lp.z - hp.z);
            if (lp.y > hp.y - 0.32f && horiz < 0.52f && !impl_->bow_drawing) {
                mask |= (1u << 6);  // ZL = Lock-on / Guard
            }
        }
    } else {
        impl_->prev_right_valid = false;
        impl_->bow_drawing = false;
        impl_->bomb_primed = false;
    }

    in.buttons = mask;
    vr.input = in;
}

void QuestXR::end_frame(uint32_t fallback_texture, int fallback_width, int fallback_height) {
    if (!impl_) return;
    VrState& vr = VrState::get();
    if (!vr.frame_open) return;

    const XrCompositionLayerBaseHeader* layers[3];
    uint32_t layer_count = 0;
    XrCompositionLayerProjectionView proj_views[2] = {};
#ifdef XR_FB_composition_layer_settings
    XrCompositionLayerSettingsFB proj_settings{
        XR_TYPE_COMPOSITION_LAYER_SETTINGS_FB, nullptr,
        XR_COMPOSITION_LAYER_SETTINGS_QUALITY_SHARPENING_BIT_FB |
            XR_COMPOSITION_LAYER_SETTINGS_QUALITY_SUPER_SAMPLING_BIT_FB};
    XrCompositionLayerSettingsFB hud_settings{
        XR_TYPE_COMPOSITION_LAYER_SETTINGS_FB, nullptr,
        XR_COMPOSITION_LAYER_SETTINGS_NORMAL_SUPER_SAMPLING_BIT_FB};
    XrCompositionLayerSettingsFB menu_settings{
        XR_TYPE_COMPOSITION_LAYER_SETTINGS_FB, nullptr,
        XR_COMPOSITION_LAYER_SETTINGS_NORMAL_SUPER_SAMPLING_BIT_FB};
    const void* const proj_next = impl_->ext_layer_settings ? &proj_settings : nullptr;
    const void* const hud_next = impl_->ext_layer_settings ? &hud_settings : nullptr;
    const void* const menu_next = impl_->ext_layer_settings ? &menu_settings : nullptr;
#else
    const void* const proj_next = nullptr;
    const void* const hud_next = nullptr;
    const void* const menu_next = nullptr;
#endif
    XrCompositionLayerProjection proj_layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION, proj_next, 0,
                                            impl_->local_space, 2, proj_views};

    const bool submit_world = vr.should_render && (vr.rendered_world || (impl_->has_world_frame && fallback_texture == 0));
    if (vr.rendered_world) {
        impl_->has_world_frame = true;
        impl_->has_game_frame = true;
        impl_->last_world_views[0] = impl_->views[0];
        impl_->last_world_views[1] = impl_->views[1];
    } else if (fallback_texture != 0) {
        impl_->has_world_frame = false;
    }

    const bool floor_transition = !submit_world && impl_->has_game_frame && !vr.in_title_menu && !vr.in_game_menu && !vr.in_dialogue;
    if (floor_transition) { impl_->has_hud_frame = false; impl_->hud_layer_is_compact = false; }

    if (submit_world && !vr.in_title_menu) {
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
        layers[layer_count++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&proj_layer);
    } else if (vr.should_render) {
        bool sanctum_ok = true;
        for (int eye = 0; eye < 2; ++eye) {
            int ew = 0, eh = 0;
            if (impl_->acquire_swapchain(impl_->eye_swapchains[eye], &ew, &eh)) {
                impl_->render_vr_overlay(eye, true, floor_transition);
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
        if (sanctum_ok) layers[layer_count++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&proj_layer);
    }

    if (vr.rendered_hud) {
        impl_->has_hud_frame = true;
    }

    const bool dialogue_only = submit_world && vr.in_dialogue && !vr.in_game_menu && !vr.in_title_menu;
    const bool gameplay_hud_only = submit_world && !vr.in_title_menu && !vr.in_game_menu && !dialogue_only;
    const bool fp_gameplay_hud = gameplay_hud_only && vr.mode == VrCameraMode::kFirstPerson;
    const bool fp_hud_low_hp = (vr.player_hearts_q > 0 && vr.player_hearts_q <= 8);
    const bool fp_hud_pulse = impl_->hud_pulse_frames > 0 || fp_hud_low_hp;
    const bool fp_hud_wrist = fp_gameplay_hud && impl_->hand_valid[0] &&
                              ((vr.comfort.fp_hud_mode == VrHudMode::kWrist) ||
                               (vr.comfort.fp_hud_mode == VrHudMode::kHybrid && !fp_hud_pulse));
    const bool fp_hud_peripheral = (gameplay_hud_only && !fp_gameplay_hud) ||
                                   (fp_gameplay_hud &&
                                    ((vr.comfort.fp_hud_mode == VrHudMode::kPeripheral) ||
                                     (vr.comfort.fp_hud_mode == VrHudMode::kHybrid && (fp_hud_pulse || !impl_->hand_valid[0]))));
    const bool show_gameplay_hud = fp_hud_wrist || fp_hud_peripheral;
    const bool allow_fallback_blit = !floor_transition &&
                                     (!submit_world || vr.in_game_menu || vr.in_title_menu || dialogue_only ||
                                      (gameplay_hud_only && show_gameplay_hud));
    if (!submit_world && (vr.in_title_menu || (fallback_texture != 0 && fallback_width > 0 && fallback_height > 0))) {
        impl_->boot_ready_frames++;
    }
    const bool splash_holding = !submit_world && !impl_->has_game_frame && impl_->splash_tex != 0 &&
                                (impl_->boot_ready_frames < 15);
    const bool masking_vr_load = !submit_world && vr.loading_world && impl_->splash_tex != 0 && !floor_transition;
    if (vr.should_render && !vr.rendered_hud && allow_fallback_blit && impl_->blit_prog) {
        const bool draw_splash = splash_holding || masking_vr_load ||
                                 (!impl_->has_game_frame && (fallback_texture == 0 || fallback_width <= 0 || fallback_height <= 0) && impl_->splash_tex != 0);
        const bool draw_compact_vr_hud = !draw_splash && gameplay_hud_only && show_gameplay_hud && impl_->hud_vr_tex != 0;
        bool need_hud_blit = true;
        if (draw_compact_vr_hud) {
            uint32_t cat_mask = QuestVrHud::kAll;
            if (!fp_hud_wrist) {
                if (!fp_gameplay_hud || (vr.comfort.fp_hud_mode == VrHudMode::kPeripheral && impl_->hud_pulse_mask == 0)) {
                    cat_mask = QuestVrHud::kAll;
                } else {
                    cat_mask = impl_->hud_pulse_mask;
                    if (fp_hud_low_hp) cat_mask |= QuestVrHud::kHearts;
                    if (cat_mask == 0) cat_mask = QuestVrHud::kAll;
                }
            }
            const bool hud_dirty = !impl_->hud_vr_tex_allocated ||
                impl_->hud_cached_hearts != vr.player_hearts_q ||
                impl_->hud_cached_max_hearts != vr.player_hearts_max ||
                impl_->hud_cached_magic != vr.player_magic ||
                impl_->hud_cached_rupees != vr.player_rupees ||
                impl_->hud_cached_keys != vr.player_keys ||
                impl_->hud_cached_mask != cat_mask ||
                impl_->hud_cached_wrist != fp_hud_wrist;
            if (hud_dirty) {
                QuestVrHud::render_rgba(vr, cat_mask, fp_hud_wrist, impl_->hud_vr_rgba);
                glBindTexture(GL_TEXTURE_2D, impl_->hud_vr_tex);
                if (!impl_->hud_vr_tex_allocated) {
                    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, QuestVrHud::kWidth, QuestVrHud::kHeight, 0,
                                 GL_RGBA, GL_UNSIGNED_BYTE, impl_->hud_vr_rgba.data());
                    impl_->hud_vr_tex_allocated = true;
                } else {
                    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, QuestVrHud::kWidth, QuestVrHud::kHeight,
                                    GL_RGBA, GL_UNSIGNED_BYTE, impl_->hud_vr_rgba.data());
                }
                glBindTexture(GL_TEXTURE_2D, 0);
                impl_->hud_cached_hearts = vr.player_hearts_q;
                impl_->hud_cached_max_hearts = vr.player_hearts_max;
                impl_->hud_cached_magic = vr.player_magic;
                impl_->hud_cached_rupees = vr.player_rupees;
                impl_->hud_cached_keys = vr.player_keys;
                impl_->hud_cached_mask = cat_mask;
                impl_->hud_cached_wrist = fp_hud_wrist;
            }
            need_hud_blit = hud_dirty || !impl_->hud_layer_is_compact || !impl_->has_hud_frame;
        }
        const GLuint src_tex = draw_splash ? impl_->splash_tex : (draw_compact_vr_hud ? impl_->hud_vr_tex : fallback_texture);
        if (src_tex != 0 && need_hud_blit) {
            int hw = 0, hh = 0;
            const uint32_t fbo = impl_->acquire_swapchain(impl_->hud_swapchain, &hw, &hh);
            if (fbo) {
                glBindFramebuffer(GL_FRAMEBUFFER, fbo);
                glViewport(0, 0, hw, hh);
                glDisable(GL_SCISSOR_TEST);
                glDisable(GL_DEPTH_TEST);
                glDisable(GL_BLEND);
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                glClearColor(0.0f, 0.0f, 0.0f, (dialogue_only || gameplay_hud_only) ? 0.0f : 1.0f);
                glClear(GL_COLOR_BUFFER_BIT);
                glUseProgram(impl_->blit_prog);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, src_tex);
                glBindBuffer(GL_ARRAY_BUFFER, impl_->blit_vbo);
                glEnableVertexAttribArray(0);
                glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                glDisableVertexAttribArray(0);
                glBindTexture(GL_TEXTURE_2D, 0);
                glUseProgram(0);
                glBindBuffer(GL_ARRAY_BUFFER, 0);
                if (draw_splash) {
                    // Subtle animated golden-emerald loading bar along the lower stone steps.
                    const int bar_w = (hw * 42) / 100;
                    const int bar_h = std::max(8, hh / 64);
                    const int bar_x = (hw - bar_w) / 2;
                    const int bar_y = (hh * 8) / 100;
                    const float phase = 0.15f + 0.85f * (0.5f + 0.5f * std::sin(static_cast<float>(impl_->frame_counter) * 0.045f));
                    const int fill_w = std::max(4, static_cast<int>(static_cast<float>(bar_w - 4) * phase));
                    glEnable(GL_SCISSOR_TEST);
                    glScissor(bar_x - 2, bar_y - 2, bar_w + 4, bar_h + 4);
                    glClearColor(0.76f, 0.60f, 0.24f, 1.0f);  // Engraved gold border
                    glClear(GL_COLOR_BUFFER_BIT);
                    glScissor(bar_x, bar_y, bar_w, bar_h);
                    glClearColor(0.05f, 0.07f, 0.10f, 1.0f);  // Dark stone trough
                    glClear(GL_COLOR_BUFFER_BIT);
                    glScissor(bar_x + 2, bar_y + 2, fill_w, std::max(2, bar_h - 4));
                    glClearColor(0.86f, 0.72f, 0.30f, 1.0f);  // Warm golden progress fill
                    glClear(GL_COLOR_BUFFER_BIT);
                    glDisable(GL_SCISSOR_TEST);
                }
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                impl_->release_swapchain(impl_->hud_swapchain);
                vr.rendered_hud = true;
                impl_->has_hud_frame = true;
                impl_->hud_layer_is_compact = draw_compact_vr_hud;
                if (!draw_splash) {
                    impl_->has_game_frame = true;
                }
            }
        }
    }

    if ((vr.in_game_menu && !impl_->prev_in_game_menu) || (dialogue_only && !impl_->prev_in_dialogue)) {
        // Snap floating menu or in-world dialog box directly in front of where the player is looking.
        impl_->screen_yaw_rad = -impl_->last_raw_yaw_deg * kDegToRad;
    } else if (submit_world && !vr.in_game_menu && !dialogue_only && !vr.comfort.quick_menu_open) {
        const float target_yaw = -impl_->last_raw_yaw_deg * kDegToRad;
        float diff = target_yaw - impl_->screen_yaw_rad;
        while (diff > kPi) diff -= 2.0f * kPi;
        while (diff < -kPi) diff += 2.0f * kPi;
        if (std::fabs(diff) > 0.38f) impl_->screen_yaw_rad += diff * 0.08f;
    }
    impl_->prev_in_game_menu = vr.in_game_menu;
    impl_->prev_in_dialogue = dialogue_only;

    const bool hud_only = gameplay_hud_only;
    const bool game_menu = submit_world && vr.in_game_menu && !vr.in_title_menu;
    const float dist = fp_hud_peripheral ? 1.35f : (hud_only ? 1.60f : (dialogue_only ? 1.45f : (game_menu ? 1.80f : 1.65f)));
    const float sy = std::sin(impl_->screen_yaw_rad), cy = std::cos(impl_->screen_yaw_rad);
    const float half_yaw = impl_->screen_yaw_rad * 0.5f;
    XrPosef quad_pose{
        {0.0f, std::sin(half_yaw), 0.0f, std::cos(half_yaw)},
        {-dist * sy, fp_hud_peripheral ? -0.26f : (hud_only ? -0.05f : (dialogue_only ? -0.04f : 0.02f)), -dist * cy},
    };
    XrExtent2Df quad_size = fp_hud_peripheral
        ? XrExtent2Df{0.42f, 0.148f}
        : (hud_only ? XrExtent2Df{1.50f, 0.84f}
                    : (dialogue_only ? XrExtent2Df{1.65f, 0.93f}
                                     : (game_menu ? XrExtent2Df{2.05f, 1.15f} : XrExtent2Df{2.25f, 1.27f})));
    if (fp_hud_wrist) {
        // Compact diegetic left-wrist HUD: wristwatch-sized badge floating right above the left forearm.
        constexpr float kWristTiltHalfRad = -32.5f * kDegToRad;
        const XrQuaternionf wrist_tilt{std::sin(kWristTiltHalfRad), 0.0f, 0.0f, std::cos(kWristTiltHalfRad)};
        const XrPosef& lp = impl_->hand_poses[0];
        const XrVector3f off = quat_rotate(lp.orientation, 0.0f, 0.068f, 0.035f);
        quad_pose.orientation = quat_mul(lp.orientation, wrist_tilt);
        quad_pose.position = {lp.position.x + off.x, lp.position.y + off.y, lp.position.z + off.z};
        quad_size = {0.165f, 0.058f};
    }
    XrCompositionLayerQuad hud_layer{XR_TYPE_COMPOSITION_LAYER_QUAD, hud_next,
                                     XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT,
                                     impl_->local_space, XR_EYE_VISIBILITY_BOTH,
                                     {impl_->hud_swapchain.handle, {{0, 0}, {kHudWidth, kHudHeight}}, 0},
                                     quad_pose, quad_size};

    const bool submit_hud_layer = !floor_transition && (!gameplay_hud_only || show_gameplay_hud) &&
                                  (vr.rendered_hud || impl_->has_hud_frame);
    if (vr.should_render && submit_hud_layer) {
        impl_->release_swapchain(impl_->hud_swapchain);
        layers[layer_count++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&hud_layer);
    }

    XrCompositionLayerQuad menu_layer{XR_TYPE_COMPOSITION_LAYER_QUAD, menu_next,
                                      XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT,
                                      impl_->local_space, XR_EYE_VISIBILITY_BOTH,
                                      {impl_->menu_swapchain.handle, {{0, 0}, {QuestVrMenu::kWidth, QuestVrMenu::kHeight}}, 0},
                                      {{0.0f, std::sin(half_yaw), 0.0f, std::cos(half_yaw)},
                                       {-1.55f * sy, 0.02f, -1.55f * cy}},
                                      {1.35f, 1.35f * static_cast<float>(QuestVrMenu::kHeight) / static_cast<float>(QuestVrMenu::kWidth)}};
    if (vr.should_render && vr.comfort.quick_menu_open && impl_->menu_swapchain.handle != XR_NULL_HANDLE &&
        impl_->menu_tex && impl_->blit_prog) {
        if (impl_->menu_dirty || !impl_->menu_has_frame) {
            if (impl_->menu_dirty) {
                QuestVrMenu::render_rgba(vr, impl_->menu_hover_row, impl_->menu_rgba);
                glBindTexture(GL_TEXTURE_2D, impl_->menu_tex);
                if (!impl_->menu_tex_allocated) {
                    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, QuestVrMenu::kWidth, QuestVrMenu::kHeight, 0,
                                 GL_RGBA, GL_UNSIGNED_BYTE, impl_->menu_rgba.data());
                    impl_->menu_tex_allocated = true;
                } else {
                    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, QuestVrMenu::kWidth, QuestVrMenu::kHeight,
                                    GL_RGBA, GL_UNSIGNED_BYTE, impl_->menu_rgba.data());
                }
                glBindTexture(GL_TEXTURE_2D, 0);
                impl_->menu_dirty = false;
            }
            int mw = 0, mh = 0;
            const uint32_t mfbo = impl_->acquire_swapchain(impl_->menu_swapchain, &mw, &mh);
            if (mfbo) {
                glBindFramebuffer(GL_FRAMEBUFFER, mfbo);
                glViewport(0, 0, mw, mh);
                glDisable(GL_SCISSOR_TEST);
                glDisable(GL_DEPTH_TEST);
                glDisable(GL_BLEND);
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
                glClear(GL_COLOR_BUFFER_BIT);
                glUseProgram(impl_->blit_prog);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, impl_->menu_tex);
                glBindBuffer(GL_ARRAY_BUFFER, impl_->blit_vbo);
                glEnableVertexAttribArray(0);
                glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                glDisableVertexAttribArray(0);
                glBindTexture(GL_TEXTURE_2D, 0);
                glUseProgram(0);
                glBindBuffer(GL_ARRAY_BUFFER, 0);
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                impl_->release_swapchain(impl_->menu_swapchain);
                impl_->menu_has_frame = true;
            }
        }
        if (impl_->menu_has_frame) {
            layers[layer_count++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&menu_layer);
        }
    }

    XrFrameEndInfo fei{XR_TYPE_FRAME_END_INFO, nullptr,
                       impl_->frame_state.predictedDisplayTime,
                       XR_ENVIRONMENT_BLEND_MODE_OPAQUE,
                       layer_count,
                       layer_count ? layers : nullptr};
    xrEndFrame(impl_->session, &fei);
    vr.frame_open = false;
}

void QuestXR::pump_loading_frame() {
    if (!impl_ || !impl_->session_running || impl_->in_loading_pump) return;
    if (impl_->eye_swapchains[0].acquired || impl_->eye_swapchains[1].acquired ||
        impl_->hud_swapchain.acquired || impl_->menu_swapchain.acquired) {
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    if (impl_->last_pump_time.time_since_epoch().count() != 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - impl_->last_pump_time).count() < 18) {
        return;
    }
    impl_->last_pump_time = now;
    impl_->in_loading_pump = true;

    VrState& vr = VrState::get();

    // Save caller OpenGL state so shader compilation / room building is completely undisturbed.
    GLint prev_fbo = 0, prev_prog = 0, prev_vbo = 0, prev_active_tex = GL_TEXTURE0, prev_tex = 0, prev_tex0 = 0;
    GLint prev_vp[4] = {0, 0, 0, 0};
    GLboolean prev_color_mask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    GLboolean prev_depth_mask = GL_TRUE;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fbo);
    glGetIntegerv(GL_VIEWPORT, prev_vp);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active_tex);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex0);
    glActiveTexture(static_cast<GLenum>(prev_active_tex));
    glGetBooleanv(GL_COLOR_WRITEMASK, prev_color_mask);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prev_depth_mask);
    const GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);
    const GLboolean prev_depth = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean prev_blend = glIsEnabled(GL_BLEND);
    const GLboolean prev_cull = glIsEnabled(GL_CULL_FACE);

    auto submit_black_loading_frame = [&]() {
        const XrCompositionLayerBaseHeader* layers[2];
        uint32_t layer_count = 0;
        XrCompositionLayerProjectionView proj_views[2] = {};
        XrCompositionLayerProjection proj_layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION, nullptr, 0,
                                                impl_->local_space, 2, proj_views};
        XrCompositionLayerQuad hud_layer{XR_TYPE_COMPOSITION_LAYER_QUAD, nullptr, 0,
                                         impl_->local_space, XR_EYE_VISIBILITY_BOTH, {}, {}, {}};

        if (vr.should_render) {
            bool eyes_ok = true;
            for (int eye = 0; eye < 2; ++eye) {
                int ew = 0, eh = 0;
                const uint32_t efbo = impl_->acquire_swapchain(impl_->eye_swapchains[eye], &ew, &eh);
                if (efbo) {
                    glBindFramebuffer(GL_FRAMEBUFFER, efbo);
                    glViewport(0, 0, ew, eh);
                    glDisable(GL_SCISSOR_TEST);
                    glDisable(GL_DEPTH_TEST);
                    glDisable(GL_BLEND);
                    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                    glClear(GL_COLOR_BUFFER_BIT);
                    glBindFramebuffer(GL_FRAMEBUFFER, 0);
                    impl_->release_swapchain(impl_->eye_swapchains[eye]);
                    proj_views[eye].type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
                    proj_views[eye].pose = impl_->views[eye].pose;
                    proj_views[eye].fov = impl_->views[eye].fov;
                    proj_views[eye].subImage.swapchain = impl_->eye_swapchains[eye].handle;
                    proj_views[eye].subImage.imageRect = {{0, 0}, {ew, eh}};
                    proj_views[eye].subImage.imageArrayIndex = 0;
                } else {
                    eyes_ok = false;
                }
            }
            if (eyes_ok) {
                layers[layer_count++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&proj_layer);
            }

            // Keep the existing HUD/start-menu quad visible, or animate the splash loading bar if none yet.
            if (!impl_->has_hud_frame && impl_->splash_tex != 0 && impl_->blit_prog != 0) {
                int hw = 0, hh = 0;
                const uint32_t hfbo = impl_->acquire_swapchain(impl_->hud_swapchain, &hw, &hh);
                if (hfbo) {
                    glBindFramebuffer(GL_FRAMEBUFFER, hfbo);
                    glViewport(0, 0, hw, hh);
                    glDisable(GL_SCISSOR_TEST);
                    glDisable(GL_DEPTH_TEST);
                    glDisable(GL_BLEND);
                    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                    glClear(GL_COLOR_BUFFER_BIT);
                    glUseProgram(impl_->blit_prog);
                    glActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, impl_->splash_tex);
                    glBindBuffer(GL_ARRAY_BUFFER, impl_->blit_vbo);
                    glEnableVertexAttribArray(0);
                    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
                    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                    glDisableVertexAttribArray(0);
                    glUseProgram(0);
                    glBindBuffer(GL_ARRAY_BUFFER, 0);
                    const int bar_w = (hw * 42) / 100;
                    const int bar_h = std::max(8, hh / 64);
                    const int bar_x = (hw - bar_w) / 2;
                    const int bar_y = (hh * 8) / 100;
                    const float phase = 0.15f + 0.85f * (0.5f + 0.5f * std::sin(static_cast<float>(impl_->frame_counter) * 0.06f));
                    const int fill_w = std::max(4, static_cast<int>(static_cast<float>(bar_w - 4) * phase));
                    glEnable(GL_SCISSOR_TEST);
                    glScissor(bar_x - 2, bar_y - 2, bar_w + 4, bar_h + 4);
                    glClearColor(0.76f, 0.60f, 0.24f, 1.0f);
                    glClear(GL_COLOR_BUFFER_BIT);
                    glScissor(bar_x, bar_y, bar_w, bar_h);
                    glClearColor(0.05f, 0.07f, 0.10f, 1.0f);
                    glClear(GL_COLOR_BUFFER_BIT);
                    glScissor(bar_x + 2, bar_y + 2, fill_w, std::max(2, bar_h - 4));
                    glClearColor(0.86f, 0.72f, 0.30f, 1.0f);
                    glClear(GL_COLOR_BUFFER_BIT);
                    glDisable(GL_SCISSOR_TEST);
                    glBindFramebuffer(GL_FRAMEBUFFER, 0);
                    impl_->release_swapchain(impl_->hud_swapchain);
                    impl_->has_hud_frame = true;
                }
            }

            if (impl_->has_hud_frame && (!impl_->has_game_frame || vr.in_title_menu || vr.in_game_menu)) {
                const float dist = 1.65f;
                const float sy = std::sin(impl_->screen_yaw_rad), cy = std::cos(impl_->screen_yaw_rad);
                const float half_yaw = impl_->screen_yaw_rad * 0.5f;
                hud_layer = {
                    XR_TYPE_COMPOSITION_LAYER_QUAD, nullptr,
                    XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT,
                    impl_->local_space, XR_EYE_VISIBILITY_BOTH,
                    {impl_->hud_swapchain.handle, {{0, 0}, {kHudWidth, kHudHeight}}, 0},
                    {{0.0f, std::sin(half_yaw), 0.0f, std::cos(half_yaw)}, {-dist * sy, 0.02f, -dist * cy}},
                    {2.25f, 1.27f}};
                layers[layer_count++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&hud_layer);
            }
        }

        XrFrameEndInfo fei{XR_TYPE_FRAME_END_INFO, nullptr,
                           impl_->frame_state.predictedDisplayTime,
                           XR_ENVIRONMENT_BLEND_MODE_OPAQUE,
                           layer_count,
                           layer_count ? layers : nullptr};
        xrEndFrame(impl_->session, &fei);
        vr.frame_open = false;
    };

    auto begin_and_locate = [&]() -> bool {
        XrFrameWaitInfo fwi{XR_TYPE_FRAME_WAIT_INFO, nullptr};
        impl_->frame_state = {XR_TYPE_FRAME_STATE, nullptr, 0, 0, XR_FALSE};
        if (XR_FAILED(xrWaitFrame(impl_->session, &fwi, &impl_->frame_state))) return false;
        XrFrameBeginInfo fbi{XR_TYPE_FRAME_BEGIN_INFO, nullptr};
        if (XR_FAILED(xrBeginFrame(impl_->session, &fbi))) return false;
        vr.frame_open = true;
        vr.should_render = (impl_->frame_state.shouldRender == XR_TRUE);
        impl_->frame_counter++;
        if (vr.should_render) {
            XrViewLocateInfo vli{XR_TYPE_VIEW_LOCATE_INFO, nullptr, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                 impl_->frame_state.predictedDisplayTime, impl_->local_space};
            XrViewState vs{XR_TYPE_VIEW_STATE, nullptr, 0};
            uint32_t count = 2;
            XrView tmp[2] = {{XR_TYPE_VIEW, nullptr, {{0, 0, 0, 1}, {0, 0, 0}}, {}},
                             {XR_TYPE_VIEW, nullptr, {{0, 0, 0, 1}, {0, 0, 0}}, {}}};
            if (XR_SUCCEEDED(xrLocateViews(impl_->session, &vli, &vs, 2, &count, tmp)) && count == 2) {
                impl_->views[0] = tmp[0];
                impl_->views[1] = tmp[1];
            }
        }
        return true;
    };

    if (vr.frame_open) {
        submit_black_loading_frame();
        begin_and_locate();
    } else if (begin_and_locate()) {
        submit_black_loading_frame();
    }

    // Restore caller GL state cleanly.
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prev_fbo));
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    glUseProgram(static_cast<GLuint>(prev_prog));
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(prev_vbo));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prev_tex0));
    glActiveTexture(static_cast<GLenum>(prev_active_tex));
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prev_tex));
    glColorMask(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
    glDepthMask(prev_depth_mask);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (prev_depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prev_blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (prev_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);

    impl_->in_loading_pump = false;
}

void QuestXR::apply_haptics(float left, float right, float seconds) {
    if (!impl_) return;
    Impl::cb_haptics(impl_, left, right, seconds);
}

}  // namespace beyond

#endif
