# Dungeons of Infinity and Beyond — Meta Quest 3 VR Technical & Build Guide

This document covers the technical architecture, Quest 3 optimizations, and cloud build instructions for the native OpenXR full-6DoF VR port (`v0.2.3-alpha`). For an overview and controls table, see the main [`README.md`](README.md).

## Quest 3 / 3S Platform Optimizations

- `XR_EXT_performance_settings`: Requests `SUSTAINED_HIGH` CPU/GPU performance levels.
- `XR_FB_display_refresh_rate`: Defaults to 90 Hz (72 / 80 / 90 Hz selectable live from the in-headset VR Settings Menu).
- `XR_FB_foveation` + `XR_FB_foveation_configuration`: Enables dynamic medium fixed foveated rendering on stereo eye swapchains.
- `XR_FB_color_space`: Configures `XR_COLOR_SPACE_REC709_FB` for accurate color reproduction.
- Full-quality VR rendering (`Quality::kFull`) with `1536×1536` stereo eye swapchains, `1600×900` HUD Quad Layer, flat-screen tilt-shift DoF blur disabled in VR, zero-allocation frustum/distance actor culling, right-eye uniform/pass reuse, and Android SurfaceView VSync/swap bypassed while OpenXR owns display presentation.

## Hands-Off Cloud Build (GitHub Actions)

No Android Studio, NDK, or local compilers required:

1. Fork or clone this repository on GitHub.
2. Open the **Actions** tab → select **Build Meta Quest 3 VR APK** → click **Run workflow**.
3. When the run finishes (~3–4 minutes), download the `Dungeons-of-Infinity-Quest3-VR-APK` artifact and sideload `Dungeons-of-Infinity-Quest3-VR.apk` onto your Quest 3 / 3S via SideQuest or:
   ```bash
   adb install -r Dungeons-of-Infinity-Quest3-VR.apk
   ```

The APK uses package ID `io.github.saschb2b.beyond.vr`, installing cleanly side-by-side without overwriting the flat Android build. With persistent signing secrets configured (`QUEST_KEYSTORE_B64`, `QUEST_KEYSTORE_PASS`, `QUEST_KEY_ALIAS`, `QUEST_KEY_PASS`), updated APKs install in-place via SideQuest or `adb install -r` while preserving saves.

## Architecture & What Changed

- `engine/core/vr_state.h`, `engine/core/vr_state.cpp`: Dependency-free VR state bridge (full 6DoF stereo eye poses & rotated world offsets, camera mode, smooth/snap turning, refresh rate, art tone, control scheme, equipped item/health slots, Touch Plus input, menu pointer state, and world-transition flags).
- `engine/system/quest_vr_assets.h`, `engine/system/quest_vr_assets.cpp`: Procedural 3D meshes, math helpers, and GLES2 shaders (Link arms/gauntlets/sword/shield, 8 3D held items, laser pointer, and comfort vignette).
- `engine/system/quest_vr_menu.h`, `engine/system/quest_vr_menu.cpp`: Native in-headset VR Settings Menu (L3+R3 toggle) with laser/touch interaction for camera mode, turning, vignette, refresh rate, control layout, and art tone.
- `engine/system/quest_xr.h`, `engine/system/quest_xr.cpp`: Full OpenXR 1.0/1.1 Android + GLES2 runtime, Quest 3 extension probing (90 Hz, dynamic FFR, Rec.709, sustained high clocks), `1536×1536` stereo eye swapchains + depth FBOs, themed startup splash handoff, recenterable 6DoF room-scale origin, world-locked floating menu screen & lazy-follow HUD Quad Layer, direct-touch + laser raycasting, 6DoF motion gestures, Oculus Touch Plus action bindings, and contextual haptics.
- `engine/draw/graphics.h`, `engine/draw/graphics.cpp`: External OpenXR swapchain FBO push/pop support (`push_external_target` / `pop_external_target`) with GLES2 state-cache invalidation (`sent_.nothing = true`) for clean per-eye rendering.
- `engine/view/camera.h`, `engine/view/camera.cpp`: Asymmetric OpenXR per-eye perspective frustum + Y-down corrected head-roll matrix support in `TiltedCamera::projection()`, `TiltedCamera::ground()`, and `TiltedCamera::on_screen()` (ensuring stereo-converged particles, explosions, and halos), plus pulled-in near-clip plane (`1.5` units) for close-up VR objects.
- `engine/view/hd_view.h`, `engine/view/hd_view.cpp`: Forces centered Behind-Link 3D view (`wish.shoulder = -1`) in VR, applies zero-latency OpenXR head orientation and full 6DoF positional translation + true 3D stereo IPD, locks First-Person camera directly to Link without barrier inertia, performs zero-alloc frustum & distance culling, routes 2D HUD overlays to the HUD Quad Layer, and renders clean black stereo frames during fade transitions.
- `engine/view/scene.h`, `engine/view/scene.cpp`: Disables `Thinning` in First-Person VR so nearby actors/items never fade out, and reuses unchanged world shader uniforms/passes on the right eye while keeping per-eye particle projection.
- `engine/view/door_drawing.cpp`: Opens 3D doorway tunnels when Link or the VR eye approaches open non-secret doorways so the adjacent room is visible in both FP and 3P.
- `engine/view/vista.cpp`: Renders the original 3D Vista main menu backdrop in VR and signals title-menu state for clean splash handoff.
- `engine/system/controllers.h`, `engine/system/controllers.cpp`, `engine/system/input.cpp`: Virtual `"Quest Touch"` controller on slot 0, disables phone touch overlay in VR, supports VR Natural and Classic layouts, routes direct-touch and laser menu hits into `Pointers::follow_finger`, forwards rumble to OpenXR haptics, and handles "Press any key" prompts.
- `engine/app/screen.cpp`, `engine/system/window.cpp`: Hooks OpenXR frame lifecycle, disables Android SurfaceView VSync/swap during OpenXR presentation, and blits 2D menus/title screens onto the floating Quad Layer.
- `engine/CMakeLists.txt`: Adds `-DBEYOND_QUEST_VR=ON` and `-DBEYOND_OPENXR_DIR=...`.
- `platforms/quest/AndroidManifest.xml`, `platforms/quest/make.sh`, `platforms/quest/vr_splash.png`, `.github/workflows/quest-vr.yml`: Quest 3 VR manifest (`com.oculus.intent.category.VR`, `quest3|quest3s|quest2|questpro`, OS splash metadata), APK packager/signer, and cloud CI workflow.
