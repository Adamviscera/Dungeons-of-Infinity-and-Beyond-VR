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

// OpenXR GLES2 texture format preference (GL_SRGB8_ALPHA8 or GL_RGBA8_OES).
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

// Extract yaw (clockwise from north), pitch (positive = looking down), and roll (head tilt)
// in degrees from an OpenXR right-handed Y-up, -Z-forward quaternion.
void quat_to_camera_angles(const XrQuaternionf& q, float& yaw_deg, float& pitch_deg, float& roll_deg) {
    // Forward vector = q * (0, 0, -1)
    const float fx = -2.0f * (q.x * q.z + q.w * q.y);
    const float fy = -2.0f * (q.y * q.z - q.w * q.x);
    const float fz = -(1.0f - 2.0f * (q.x * q.x + q.y * q.y));

    // Up vector = q * (0, 1, 0)
    const float ux = 2.0f * (q.x * q.y - q.w * q.z);
    const float uy = 1.0f - 2.0f * (q.x * q.x + q.z * q.z);
    const float uz = 2.0f * (q.y * q.z + q.w * q.x);

    // TiltedCamera::Follow::turn = 0 looks north (-Z in OpenXR), +90 looks east (+X).
    yaw_deg = std::atan2(fx, -fz) * kRadToDeg;
    // TiltedCamera::Follow::down > 0 looks downward (-Y in OpenXR).
    const float clamped_fy = std::clamp(-fy, -1.0f, 1.0f);
    pitch_deg = std::asin(clamped_fy) * kRadToDeg;

    // Right vector = normalize(cross(forward, world_up(0,1,0)))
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

    bool snap_armed = true;
    bool prev_rstick_click = false;
    bool prev_lstick_click = false;
    float last_raw_yaw_deg = 0.0f;

    bool has_world_frame = false;
    XrView last_world_views[2] = {};

    // Fallback 2D blit program for menus/title screen
    GLuint blit_prog = 0;
    GLuint blit_vbo = 0;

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

        XrInteractionProfileSuggestedBinding suggested{
            XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING, nullptr, profile,
            static_cast<uint32_t>(bindings.size()), bindings.data()};
        if (XR_FAILED(xrSuggestInteractionProfileBindings(xr_instance, &suggested))) return false;

        XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO, nullptr, 1, &action_set};
        return XR_SUCCEEDED(xrAttachSessionActionSets(session, &attach));
    }

    static uint32_t cb_begin_eye(void* user, int eye, int* w, int* h) {
        auto* self = static_cast<Impl*>(user);
        if (eye < 0 || eye > 1) return 0;
        return self->acquire_swapchain(self->eye_swapchains[eye], w, h);
    }
    static void cb_end_eye(void* user, int eye) {
        auto* self = static_cast<Impl*>(user);
        if (eye < 0 || eye > 1) return;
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

    // Query GLES graphics requirements (mandatory before xrCreateSession).
    PFN_xrGetOpenGLESGraphicsRequirementsKHR get_reqs = nullptr;
    if (XR_SUCCEEDED(xrGetInstanceProcAddr(d->xr_instance, "xrGetOpenGLESGraphicsRequirementsKHR",
                                           reinterpret_cast<PFN_xrVoidFunction*>(&get_reqs))) &&
        get_reqs) {
        XrGraphicsRequirementsOpenGLESKHR reqs{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR, nullptr, 0, 0};
        get_reqs(d->xr_instance, d->system_id, &reqs);
    }

    // Bind OpenXR session to the active SDL2 EGL context.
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

    // Reference spaces: LOCAL for seated/standing gameplay + VIEW for head-locked fallback.
    XrReferenceSpaceCreateInfo rsci{XR_TYPE_REFERENCE_SPACE_CREATE_INFO, nullptr, XR_REFERENCE_SPACE_TYPE_LOCAL,
                                    {{0, 0, 0, 1}, {0, 0, 0}}};
    xrCreateReferenceSpace(d->session, &rsci, &d->local_space);
    rsci.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    xrCreateReferenceSpace(d->session, &rsci, &d->view_space);

    // Query recommended per-eye stereo resolution.
    uint32_t view_count = 0;
    xrEnumerateViewConfigurationViews(d->xr_instance, d->system_id, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                      0, &view_count, nullptr);
    std::vector<XrViewConfigurationView> view_configs(std::max(view_count, 2u),
                                                      {XR_TYPE_VIEW_CONFIGURATION_VIEW, nullptr, 0, 0, 0, 0, 0, 0});
    xrEnumerateViewConfigurationViews(d->xr_instance, d->system_id, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                      static_cast<uint32_t>(view_configs.size()), &view_count, view_configs.data());

    for (int eye = 0; eye < 2; ++eye) {
        // Cap eye width at 1680 for smooth 72/90 Hz Quest 3 performance with HD-2D lighting.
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

    // Pump OpenXR lifecycle events.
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
            const float total_yaw = wrap_angle_deg((raw_yaw - vr.base_yaw_deg) + vr.snap_yaw_deg);

            for (int eye = 0; eye < 2; ++eye) {
                const XrView& xv = impl_->views[eye];
                VrEyePose& out = vr.eyes[eye];
                out.pos_x = xv.pose.position.x;
                out.pos_y = xv.pose.position.y;
                out.pos_z = xv.pose.position.z;
                out.yaw_deg = total_yaw;
                out.pitch_deg = raw_pitch;
                out.roll_deg = raw_roll;
                out.fov = {xv.fov.angleLeft, xv.fov.angleRight, xv.fov.angleUp, xv.fov.angleDown};
                out.width = impl_->eye_swapchains[eye].width;
                out.height = impl_->eye_swapchains[eye].height;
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

    // Left-stick click recenters HMD yaw.
    const bool lstick_click = read_bool(impl_->act_stick_l_click);
    if (lstick_click && !impl_->prev_lstick_click) {
        vr.base_yaw_deg = impl_->last_raw_yaw_deg;
        vr.snap_yaw_deg = 0.0f;
        apply_haptics(0.35f, 0.0f, 0.06f);
    }
    impl_->prev_lstick_click = lstick_click;

    uint32_t mask = 0;
    if (read_bool(impl_->act_a)) mask |= (1u << 0);        // gp_face1 (A)
    if (read_bool(impl_->act_b)) mask |= (1u << 1);        // gp_face2 (B)
    if (read_bool(impl_->act_x)) mask |= (1u << 2);        // gp_face3 (X)
    if (read_bool(impl_->act_y)) mask |= (1u << 3);        // gp_face4 (Y)
    if (grip_l > 0.5f) mask |= (1u << 4);                  // gp_shoulderl (L)
    if (grip_r > 0.5f) mask |= (1u << 5);                  // gp_shoulderr (R)
    if (in.left_trigger > 0.5f) mask |= (1u << 6);         // gp_shoulderlb (ZL)
    if (in.right_trigger > 0.5f) mask |= (1u << 7);        // gp_shoulderrb (ZR)
    if (read_bool(impl_->act_menu)) mask |= (1u << 9);     // gp_start (Menu)
    // Also map left stick to D-pad bits for menus that read D-pad directly.
    if (in.left_y < -0.6f) mask |= (1u << 12);             // gp_padu
    if (in.left_y > 0.6f) mask |= (1u << 13);              // gp_padd
    if (in.left_x < -0.6f) mask |= (1u << 14);             // gp_padl
    if (in.left_x > 0.6f) mask |= (1u << 15);              // gp_padr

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
    }

    // If we are on a flat 2D screen (title, menu, loading) and didn't render a 3D world or HUD directly,
    // blit the active 2D game texture onto the floating HUD Quad Layer.
    if (vr.should_render && !vr.rendered_hud && fallback_texture != 0 && fallback_width > 0 && fallback_height > 0 && impl_->blit_prog) {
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
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            impl_->release_swapchain(impl_->hud_swapchain);
            vr.rendered_hud = true;
        }
    }

    XrCompositionLayerQuad hud_layer{XR_TYPE_COMPOSITION_LAYER_QUAD, nullptr,
                                     XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT,
                                     impl_->view_space, XR_EYE_VISIBILITY_BOTH,
                                     {impl_->hud_swapchain.handle, {{0, 0}, {kHudWidth, kHudHeight}}, 0},
                                     {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, -0.05f, -1.6f}},
                                     {1.6f, 0.9f}};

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
