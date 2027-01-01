# Dungeons of Infinity and Beyond — Meta Quest 3 VR Port

Native OpenXR stereoscopic VR build for Meta Quest 3 / Quest 3S with **First-Person VR** and **Directly-Behind-Link Third-Person VR** (toggleable on the fly), native **Touch Plus** controls, controller haptics, and a floating compositor **HUD Quad Layer**.

## Touch Plus Controls

- **Left Thumbstick:** Move Link / navigate menus
- **Right Thumbstick (Left/Right):** 30° comfort snap-turn
- **Right Thumbstick Click:** Toggle **Directly-Behind-Link 3P VR** ↔ **First-Person VR** (short right-hand haptic tick confirms switch)
- **Left Thumbstick Click:** Recenter forward view yaw (short left-hand haptic tick confirms)
- **A / B / X / Y:** GameMaker Face Buttons 1–4 (Sword, Item, Interact, Roll/Action)
- **Left / Right Triggers:** ZL / ZR
- **Left / Right Grips:** L / R
- **Left Menu Button:** Start / Pause

## Hands-Off 1-Click Cloud Build (GitHub Actions)

No Android Studio, NDK, or local compilers required:

1. Fork [saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond](https://github.com/saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond) on GitHub.
2. Apply `quest3-vr.patch` (or copy the `files/` folder straight over the repo root) and push to your fork.
3. Open the **Actions** tab on your fork → select **Build Meta Quest 3 VR APK** → click **Run workflow**.
4. When it finishes (~3–4 minutes), download the `Dungeons-of-Infinity-Quest3-VR-APK` artifact and sideload `Dungeons-of-Infinity-Quest3-VR.apk` onto your Quest 3 via SideQuest or:
   ```bash
   adb install -r Dungeons-of-Infinity-Quest3-VR.apk
   ```

The APK uses package ID `io.github.saschb2b.beyond.vr`, so it installs cleanly side-by-side without overwriting the flat Android version.

## What Changed

- `engine/core/vr_state.h`, `engine/core/vr_state.cpp`: Dependency-free VR state bridge (stereo poses, camera mode, Touch Plus input, callbacks).
- `engine/system/quest_xr.h`, `engine/system/quest_xr.cpp`: Full OpenXR 1.0/1.1 Android + GLES2 runtime, stereo eye swapchains + depth FBOs, 1280×720 floating HUD Quad Layer, Oculus Touch Plus action bindings, snap-turn, FP/3P toggle, and haptics.
- `engine/view/camera.h`, `engine/view/camera.cpp`: Asymmetric OpenXR per-eye perspective frustum + head-roll matrix support in `TiltedCamera::projection()`.
- `engine/view/hd_view.cpp`: Forces 3D Behind-Link view in VR, centers directly behind Link (`shoulder = 0`) or places camera at Link's eyes in First-Person (hiding Link's hero sprite), renders left/right stereo eye passes, and routes 2D HUD overlays to the HUD Quad Layer.
- `engine/system/controllers.h`, `engine/system/controllers.cpp`, `engine/system/input.cpp`: Virtual `"Quest Touch"` controller on slot 0, disables touch overlay in VR, and forwards rumble to OpenXR haptics.
- `engine/app/screen.cpp`: Hooks OpenXR frame lifecycle and blits 2D menus/title screens onto the floating Quad Layer.
- `engine/CMakeLists.txt`: Adds `-DBEYOND_QUEST_VR=ON` and `-DBEYOND_OPENXR_DIR=...`.
- `platforms/quest/AndroidManifest.xml`, `platforms/quest/make.sh`, `.github/workflows/quest-vr.yml`: Quest 3 VR manifest (`com.oculus.intent.category.VR`, `quest3|quest3s`), APK packager/signer, and cloud CI workflow.
