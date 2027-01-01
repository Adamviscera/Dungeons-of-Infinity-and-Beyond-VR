# Dungeons of Infinity and Beyond — Meta Quest 3 VR (`v3.2.0-quest-vr.1`)

Unofficial native **full 6DoF OpenXR VR** build for **Meta Quest 3 / Quest 3S**, based on upstream [`saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond`](https://github.com/saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond) `v3.2.0`.

## Highlights
- **Full 6DoF Across the Entire Game:** Zero-latency head rotation (±80° pitch, 360° yaw, full roll) plus physical room-scale translation (lean around dungeon corners, crouch down to the floor, step sideways/forward) and exact 3D stereo IPD in both VR modes.
- **Two VR Camera Modes (toggleable on the fly):** Directly-Behind-Link 3rd-Person VR and First-Person VR (hides Link's sprite and shows tracked 6DoF Link arms/hands).
- **6DoF Link Arms, Hands, Shield & Motion-Swing Sword:** Tracked Quest Touch Plus controllers render Link's green tunic sleeves, leather gauntlets, left-hand Hylian-inspired forearm shield, and right-hand Master-inspired sword—physically swing your right hand in gameplay to slash with haptic feedback.
- **3D Hyrule Dungeon Sanctum Startup Environment:** Launch into a torchlit 360° stone dungeon room with a golden Triforce wall crest instead of a black void.
- **World-Locked Floating Screen & Comfort HUD:** Intro/title screens float stationary in 3D space (eliminating head-locked motion sickness), and the in-game HUD gently lazy-follows your view.
- **Side-by-Side Install:** Uses package ID `io.github.saschb2b.beyond.vr` so it does not overwrite the flat Android APK.

## Controls (Touch Plus)
- **Headset (6DoF):** Look, lean, crouch, peek, and step naturally
- **Right Hand Swing (6DoF):** Physical sword slash during gameplay
- **Left Stick:** Move / menu navigation
- **Right Stick (Left/Right):** 30° comfort snap-turn
- **Right Stick Click:** Toggle Directly-Behind-Link 3P VR ↔ First-Person VR
- **Left Stick Click:** Recenter forward view, 6DoF origin, and floating screen
- **A / B / X / Y:** Confirm/Interact, Sword/Back, Use Item, Map
- **Triggers / Grips:** ZL (Lock-on) / ZR (Strafe) and L / R
- **Left Menu:** Start / Pause

## Installation
Sideload `Dungeons-of-Infinity-Quest3-VR.apk` via SideQuest or:
```bash
adb install -r Dungeons-of-Infinity-Quest3-VR.apk
```
Then launch **Dungeons of Infinity VR** from **Unknown Sources** in your Quest 3 app library.

## Bug Reports & Feedback
Please report Quest 3 VR bugs or suggestions on **this fork's Issues or Discussions tab** rather than the upstream repository.

## Credits & Licensing
- **Upstream Engine (GPLv3):** [saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond](https://github.com/saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond)
- **Original Game:** [*Dungeons of Infinity*](https://justinbohemier.wixsite.com/portfolio/game-design) by **Justin Bohemier** & the [zdoi-devs](https://github.com/zdoi-devs/dungeons-of-infinity) community project
- **Original Assets (PortMaster):** **t0b10**, **Shallow**, **JanTrueno**, and **Jeod**
- **VR Runtime Loader:** Khronos OpenXR Loader for Android (Apache-2.0) & SDL2 (zlib)
- **License:** GNU GPL v3.0 — full source code is available in this repository. Unofficial, strictly non-commercial fan project with no affiliation with Nintendo or Meta.
