# Dungeons of Infinity and Beyond — Meta Quest 3 VR Technical & Build Guide

This document covers the technical architecture, Quest 3 optimizations, and cloud build instructions for the native OpenXR full-6DoF VR port (`v0.2.0-alpha`). For an overview and controls table, see the main [`README.md`](README.md).

## Quest 3 / 3S Platform Optimizations

- `XR_EXT_performance_settings`: Requests `SUSTAINED_HIGH` CPU/GPU performance levels.
- `XR_FB_display_refresh_rate`: Requests 90 Hz display refresh when supported by the headset.
- `XR_FB_foveation` + `XR_FB_foveation_configuration`: Enables dynamic medium fixed foveated rendering on stereo eye swapchains.
- `XR_FB_color_space`: Configures `XR_COLOR_SPACE_REC709_FB` for accurate color reproduction.
- Native VR eye resolution (`1680x1680`) forced via `HdView::shown_size()` with `Quality::kFull` and flat-screen tilt-shift DoF blur disabled in VR.

## Hands-Off Cloud Build (GitHub Actions)

No Android Studio, NDK, or local compilers required:

1. Fork or clone this repository on GitHub.
2. Open the **Actions** tab → select **Build Meta Quest 3 VR APK** → click **Run workflow**.
3. When the run finishes (~3–4 minutes), download the `Dungeons-of-Infinity-Quest3-VR-APK` artifact and sideload `Dungeons-of-Infinity-Quest3-VR.apk` onto your Quest 3 / 3S via SideQuest or:
   ```bash
   adb install -r Dungeons-of-Infinity-Quest3-VR.apk
   ```

The APK uses package ID `io.github.saschb2b.beyond.vr`, installing cleanly side-by-side without overwriting the flat Android build.

## Architecture & What Changed

- `engine/core/vr_state.h`, `engine/core/vr_state.cpp`: Dependency-free VR state bridge (full 6DoF stereo eye poses & rotated world offsets, camera mode, comfort presets, equipped item/health slots, Touch Plus input, menu pointer state, and callbacks).
- `engine/system/quest_vr_assets.h`, `engine/system/quest_vr_assets.cpp`: Condensed procedural 3D meshes, math helpers, and GLES2 shaders (Hyrule Dungeon Sanctum with Triforce and carved gold-and-stone VR emblem, Link arms/gauntlets/sword/shield, 8 3D held items, laser pointer, and comfort vignette).
- `engine/system/quest_xr.h`, `engine/system/quest_xr.cpp`: Full OpenXR 1.0/1.1 Android + GLES2 runtime, Quest 3 extension probing (90 Hz, dynamic FFR, Rec.709, sustained high clocks), stereo eye swapchains + depth FBOs, recenterable 6DoF room-scale origin, world-locked floating cinema screen & lazy-follow HUD Quad Layer, direct-touch + laser menu raycasting, 6DoF motion gestures, Oculus Touch Plus action bindings, comfort presets, FP/3P toggle, and contextual haptics.
- `engine/draw/graphics.h`, `engine/draw/graphics.cpp`: External OpenXR swapchain FBO push/pop support (`push_external_target` / `pop_external_target`) with GLES2 state-cache invalidation (`sent_.nothing = true`) for clean per-eye rendering.
- `engine/view/camera.h`, `engine/view/camera.cpp`: Asymmetric OpenXR per-eye perspective frustum + Y-down corrected head-roll matrix support in `TiltedCamera::projection()` and `TiltedCamera::ground()`.
- `engine/view/hd_view.cpp`: Forces centered Behind-Link 3D view (`wish.shoulder = -1`) in VR, applies zero-latency OpenXR head orientation and full 6DoF positional translation + true 3D stereo IPD, hides Link's hero sprite in First-Person, reports Quest 3 eye resolution in `shown_size()`, disables flat DoF blur, and routes 2D HUD overlays to the HUD Quad Layer.
- `engine/system/controllers.h`, `engine/system/controllers.cpp`, `engine/system/input.cpp`: Virtual `"Quest Touch"` controller on slot 0, disables phone touch overlay in VR, routes direct-touch and laser menu hits into `Pointers::follow_finger`, forwards rumble to OpenXR haptics, and handles "Press any key" prompts.
- `engine/app/screen.cpp`: Hooks OpenXR frame lifecycle and blits 2D menus/title screens onto the floating Quad Layer.
- `engine/CMakeLists.txt`: Adds `-DBEYOND_QUEST_VR=ON` and `-DBEYOND_OPENXR_DIR=...`.
- `platforms/quest/AndroidManifest.xml`, `platforms/quest/make.sh`, `.github/workflows/quest-vr.yml`: Quest 3 VR manifest (`com.oculus.intent.category.VR`, `quest3|quest3s`), APK packager/signer, and cloud CI workflow.
