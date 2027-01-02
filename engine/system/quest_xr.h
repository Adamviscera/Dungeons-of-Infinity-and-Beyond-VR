// Meta Quest 3 OpenXR runtime integration (stereo swapchains, HUD Quad Layer,
// Touch Plus controller actions, snap-turning, First-Person / Behind-Link toggle,
// and controller haptics). Enabled when built with -DBEYOND_QUEST_VR.
#pragma once

#include <cstdint>
#include <string>

namespace beyond {

class QuestXR {
public:
    static QuestXR& instance();

    // Initialize OpenXR loader, instance, system, EGL-bound session, stereo & HUD swapchains,
    // and Oculus Touch Plus action bindings. Safe to call on non-VR builds (returns false).
    bool start(std::string& error);
    void stop();

    bool is_running() const;

    // Poll OpenXR events, wait/begin the next VR frame, locate stereo views, and sync Touch Plus input.
    void begin_frame();

    // Submit rendered stereo projection layer (if world was rendered) + HUD Quad Layer via xrEndFrame.
    // If fallback_texture != 0 and neither stereo world nor HUD was drawn directly (e.g. title/menu),
    // blits fallback_texture into the HUD Quad Layer so flat 2D screens remain visible in VR.
    void end_frame(uint32_t fallback_texture = 0, int fallback_width = 0, int fallback_height = 0);

    // Sync Touch Plus input into VrState::get().input (safe to call once per step).
    void poll_input();

    // Pump a live head-tracked black loading frame during heavy synchronous work
    // (shader compilation, initial room build) so Quest Horizon OS never freezes.
    void pump_loading_frame();

    // Trigger Touch Plus controller haptics.
    void apply_haptics(float left, float right, float seconds);

private:
    QuestXR() = default;
    ~QuestXR();
    QuestXR(const QuestXR&) = delete;
    QuestXR& operator=(const QuestXR&) = delete;

    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace beyond
