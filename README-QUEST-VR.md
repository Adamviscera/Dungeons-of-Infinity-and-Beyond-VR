# Dungeons of Infinity and Beyond — Meta Quest 3 VR Port

Native OpenXR **full 6DoF** stereoscopic VR build for Meta Quest 3 / Quest 3S with **First-Person VR** and **Directly-Behind-Link Third-Person VR** (toggleable on the fly), physical **6DoF leaning/crouching/peeking**, a **360° 3D Hyrule Dungeon Sanctum** startup VR room, **6DoF Link-themed arms, gauntlets, Master-inspired sword (with physical motion swing), and Hylian shield**, a **world-locked floating cinema screen** for menus/intros, and native **Touch Plus** controls with haptics.

## Touch Plus Controls

- **Headset (Full 6DoF):** Look around freely (±80° pitch, full 360° yaw & head roll) and physically lean, crouch, peek around dungeon corners, or step in room-scale
- **Right Hand Motion Swing (6DoF):** Physically swing your right hand during gameplay to slash Link's sword (with haptic kick)
- **Left Thumbstick:** Move Link / navigate menus
- **Right Thumbstick (Left/Right):** 30° comfort snap-turn
- **Right Thumbstick Click:** Toggle **Directly-Behind-Link 3P VR** ↔ **First-Person VR** (short right-hand haptic tick confirms switch)
- **Left Thumbstick Click:** Recenter forward view yaw, 6DoF room-scale origin, and floating screen (short left-hand haptic tick confirms)
- **A / B / X / Y:** Confirm/Interact, Sword/Back, Use Item, Map
- **Left / Right Triggers:** ZL (Lock-on) / ZR (Strafe)
- **Left / Right Grips:** L / R
- **Left Menu Button:** Start / Pause

## Hands-Off 1-Click Cloud Build (GitHub Actions)

No Android Studio, NDK, or local compilers required:

1. Fork [saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond](https://github.com/saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond) on GitHub.
2. Upload the VR port files over the repo root and push to your fork.
3. Open the **Actions** tab on your fork → select **Build Meta Quest 3 VR APK** → click **Run workflow**.
4. When it finishes (~3–4 minutes), download the `Dungeons-of-Infinity-Quest3-VR-APK` artifact and sideload `Dungeons-of-Infinity-Quest3-VR.apk` onto your Quest 3 via SideQuest or:
   ```bash
   adb install -r Dungeons-of-Infinity-Quest3-VR.apk
   ```

The APK uses package ID `io.github.saschb2b.beyond.vr`, so it installs cleanly side-by-side without overwriting the flat Android version.

## What Changed

- `engine/core/vr_state.h`, `engine/core/vr_state.cpp`: Dependency-free VR state bridge (full 6DoF stereo eye poses & rotated world offsets, camera mode, Touch Plus input, callbacks).
- `engine/system/quest_xr.h`, `engine/system/quest_xr.cpp`: Full OpenXR 1.0/1.1 Android + GLES2 runtime, stereo eye swapchains + depth FBOs, recenterable 6DoF room-scale origin, world-locked 1280×720 floating cinema screen & lazy-follow in-game HUD Quad Layer, 360° torchlit 3D Dungeon Sanctum startup room, 6DoF tracked Link arms/gauntlets/sword/shield, physical right-hand sword swing detection, Oculus Touch Plus action bindings, snap-turn, FP/3P toggle, and haptics.
- `engine/draw/graphics.h`, `engine/draw/graphics.cpp`: External OpenXR swapchain FBO push/pop support (`push_external_target` / `pop_external_target`) for clean stereo eye rendering.
- `engine/view/camera.h`, `engine/view/camera.cpp`: Asymmetric OpenXR per-eye perspective frustum + head-roll matrix support in `TiltedCamera::projection()`.
- `engine/view/hd_view.cpp`: Forces 3D Behind-Link view in VR, applies zero-latency direct OpenXR head orientation and full 6DoF positional head translation + true 3D stereo IPD (with floor-clip clamp), hides Link's hero sprite in First-Person, and routes 2D HUD overlays to the HUD Quad Layer.
- `engine/system/controllers.h`, `engine/system/controllers.cpp`, `engine/system/input.cpp`: Virtual `"Quest Touch"` controller on slot 0, disables touch overlay in VR, forwards rumble to OpenXR haptics, and handles "Press any key" prompts.
- `engine/app/screen.cpp`: Hooks OpenXR frame lifecycle and blits 2D menus/title screens onto the floating Quad Layer.
- `engine/CMakeLists.txt`: Adds `-DBEYOND_QUEST_VR=ON` and `-DBEYOND_OPENXR_DIR=...`.
- `platforms/quest/AndroidManifest.xml`, `platforms/quest/make.sh`, `.github/workflows/quest-vr.yml`: Quest 3 VR manifest (`com.oculus.intent.category.VR`, `quest3|quest3s`), APK packager/signer, and cloud CI workflow.
