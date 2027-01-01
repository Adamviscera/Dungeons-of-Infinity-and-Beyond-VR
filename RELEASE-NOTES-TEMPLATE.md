# Dungeons of Infinity and Beyond — Meta Quest 3 VR (`v0.2.4-alpha`)

Unofficial native **full 6DoF OpenXR VR** build for **Meta Quest 3 / Quest 3S**, based on upstream [`saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond`](https://github.com/saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond) `v3.2.0`.

## What's New in `v0.2.4-alpha`
- **Restored Full Quality Graphics (`1664×1664` per eye @ 90 Hz):** Crisp edges and full-quality rendering paired with zero-allocation frustum/distance actor culling and right-eye pass/uniform reuse for smooth performance.
- **Updated VR Defaults:** First-Person VR, Smooth Turn, 90 Hz refresh rate, and Original Art Tone are now enabled by default (all customizable anytime via the L3+R3 VR Settings Menu).
- **Clean Pitch-Black Start Menu & Prominent Animated VR Crest:** Removed rendered VR hands and the non-working pointer from the start menu, set a solid pitch-black backdrop behind the floating flatscreen menu, and replaced the tiny logo badge with a large front-and-center gold-and-emerald VR crest featuring an animated fade-in, ease-out settle, radiant aura glow, shimmer, and rising sparks.
- **Eliminated Startup & Transition Hangs:** Added live head-tracked XR loading-frame pumping during shader compilation and initial room construction so Quest Horizon OS never freezes a stuck frame with black sidebars during boot or VR world entry.
- **Stereo-Converged Particles & Explosions:** Fixed doubled bomb explosions, duplicated glowing dust/moths around torches, and doubled halos by projecting 2D screen-space effects through each eye's OpenXR stereo frustum.
- **First-Person Barrier Lock & Close-Up Visibility:** Eliminated forward camera coasting when hitting walls/barriers, pulled in the near-clip plane, and disabled First-Person thinning so nearby enemies, pots, torches, and consumables no longer disappear up close.
- **Doorway Next-Room Preview, Clean Archways, Seamless Ceilings & Crisp Optics:** Open doorways now show the lit next room instead of a black plug; removed the black rectangular cutout behind curved stone gate arches; raised non-storey indoor walls (such as the south wall) to meet the tightened coffered ceiling with zero gap; bumped per-eye resolution to `1664×1664`; and disabled VR tilt-shift blur while dialing back milky haze and bloom.
- **Lowered Indoor Walls & Coffered Stone Ceilings:** Capped excessively tall indoor castle/dungeon void walls right at the ornate stone cornice and sealed indoor rooms overhead with coffered stone-slab ceilings and cross-beams using the room's own wall stone palette—removing the black void overhead while reducing vertex and fill-rate overhead.
- **In-World Chest Opening & Transparent Floating Dialogs:** Opening chests and talking to NPCs no longer pops up an opaque black screen—dialog boxes now float transparently in 3D space right over the open chest, while the First-Person camera smoothly steps back to frame the glowing chest lid, light beams, and rising treasure.
- **Cleaner Doorway Transitions:** Eliminated floating flat-screen popups during room fades and opened 3D doorway tunnels when approaching open doorways so you can see into the next room in both First-Person and Third-Person.
- **Eliminated 5-Second GPU/OS Lockups:** Fixed from `v0.2.2-hotfix2` by keeping Android SurfaceView VSync/swap disabled while OpenXR owns display presentation.

## Highlights
- **Full 6DoF Across the Entire Game:** Zero-latency head rotation (±80° pitch, 360° yaw, full roll) plus physical room-scale translation (lean around dungeon corners, crouch down to the floor, step sideways/forward) and exact 3D stereo IPD.
- **Two VR Camera Modes (toggleable on the fly):** First-Person VR (default, with tracked 6DoF Link arms/hands) and Directly-Behind-Link Third-Person VR.
- **In-Headset VR Settings Menu (Both Sticks Click):** Toggle camera mode, Smooth / Snap turning, comfort vignette, 72 / 80 / 90 Hz refresh rate, VR Natural vs. Classic controls, and art tone live inside VR.
- **6DoF Motion Controls & Haptics:** Physically swing your right hand to slash, raise your left arm to block, draw the bow with both hands, and feel haptics on combat and damage.
- **Side-by-Side & In-Place Updates:** Uses package ID `io.github.saschb2b.beyond.vr` so it installs alongside the flat Android APK and updates cleanly in-place via SideQuest without losing saves.

## Controls (Touch Plus)
- **Headset (6DoF):** Look, lean, crouch, peek, and step naturally
- **Right Hand Swing (6DoF):** Physical sword slash during gameplay
- **Left Stick:** Move / menu navigation
- **Right Stick (Left/Right):** Smooth turn (configurable to 30°/45° snap in VR Settings)
- **Right Stick Click:** Toggle First-Person VR ↔ Directly-Behind-Link 3P VR
- **Left Stick Click:** Recenter forward view, 6DoF origin, and floating screen
- **Both Sticks Click:** Open / close VR Settings Menu
- **A / B / X / Y:** Confirm/Interact, Sword/Back, Use Item, Map
- **Triggers / Grips:** ZL (Lock-on) / ZR (Strafe) and L / R
- **Left Menu:** Start / Pause

## Installation
Sideload `Dungeons-of-Infinity-Quest3-VR.apk` via SideQuest (drag and drop works for both fresh installs and in-place updates) or via ADB:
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
