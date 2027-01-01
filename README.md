<div align="center">

# Dungeons of Infinity and Beyond — Quest VR

**Step inside the HD-2D Zelda roguelike on Meta Quest 3 and Quest 3S.**

[![Status](https://img.shields.io/badge/Status-Early%20Alpha%20(v0.2.3--alpha)-d97706?style=for-the-badge)](#current-status)
[![Platform](https://img.shields.io/badge/Platform-Meta%20Quest%203%20%2F%203S-2563eb?style=for-the-badge)](#how-to-install)
[![Runtime](https://img.shields.io/badge/Runtime-Native%20OpenXR%206DoF-16a34a?style=for-the-badge)](#what-to-expect)
[![License](https://img.shields.io/badge/License-GPLv3-4b5563?style=for-the-badge)](LICENSE)

<br>

[What to Expect](#what-to-expect) &nbsp;·&nbsp;
[Controls](#controls) &nbsp;·&nbsp;
[How to Install](#how-to-install) &nbsp;·&nbsp;
[Current Status](#current-status) &nbsp;·&nbsp;
[Feedback](#feedback-and-bug-reports) &nbsp;·&nbsp;
[Credits & License](#credits-and-license)

<br>

<!-- Replace web/media/share.jpg with a Quest 3 VR screenshot or gameplay capture whenever ready -->
<img src="web/media/share.jpg" width="760" alt="Dungeons of Infinity and Beyond — Quest VR">

<br>

Step straight into Hyrule in first-person VR or switch to directly-behind-Link third-person at any time.<br>
Swing your sword with real hand motion, raise your shield to block, reach out to tap floating menus, and lean around dungeon corners in full virtual reality.

</div>

> [!NOTE]
> **Unofficial Fan Project:** This is a free, community-made VR port of [Dungeons of Infinity and Beyond](https://github.com/saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond). It is not affiliated with Nintendo, Meta, or the upstream maintainer, and it will always remain free. Please report VR bugs or share feedback in **this repository's Issues or Discussions tab** rather than the upstream project.

---

## What to Expect

<table>
<tr>
<td width="50%" valign="top">
<h3>Two Ways to Play</h3>
Explore in first-person VR right out of the box, or click the right thumbstick at any time to switch to third-person view right behind Link.
</td>
<td width="50%" valign="top">
<h3>Natural Motion Controls</h3>
Swing your right hand to slash your sword, raise your left arm to block with your shield, draw back with both hands to aim the bow, and throw bombs or slam the hammer naturally.
</td>
</tr>
<tr>
<td width="50%" valign="top">
<h3>Touch or Point Menus</h3>
Reach out and tap menu options right on the floating screen, or aim from a distance with the golden pointer and pull the right trigger.
</td>
<td width="50%" valign="top">
<h3>In-Headset VR Settings</h3>
Click both thumbsticks together anytime to open the dedicated VR Settings Menu—adjust camera mode, smooth or snap turning, comfort vignette, refresh rate (72 / 80 / 90 Hz), and controller layout without leaving VR.
</td>
</tr>
<tr>
<td colspan="2" valign="top">
<h3>Tuned for Quest 3 and 3S</h3>
Full-quality 1536×1536 per-eye stereo rendering at 90 Hz with frustum culling, stereo-converged particles and explosions, doorway look-through, and full 6DoF tracking so you can lean, crouch, and peek around dungeon corners.
</td>
</tr>
</table>

---

## Controls

### Button Controls (Meta Quest Touch Plus)

Both **VR Natural** (default) and **Classic** controller layouts can be selected in the VR Settings Menu.

| Input | Gameplay | Menus & Inventory |
| --- | --- | --- |
| Left Stick | Move Link | Navigate options |
| Right Stick (Left / Right) | Turn camera (Smooth Turn by default) | — |
| Right Stick Click | Switch First-Person ↔ Third-Person VR | — |
| Left Stick Click | Recenter your view and menu screen | Recenter menu screen |
| Both Sticks Click | Open / close VR Settings Menu | Open / close VR Settings Menu |
| A | Interact, talk, open chests | Confirm |
| B | Sword | Go back / Close |
| X | Use equipped item | Equip item |
| Y | Open map | — |
| Left Trigger / Right Trigger | Lock-on or Guard / Strafe | Right Trigger: Click with pointer |
| Left Grip / Right Grip | L / R | Switch inventory pages |
| Left Menu Button | Pause | Close |

### Motion Controls

- **Sword Slash:** Swing your right hand
- **Shield Block:** Raise your left arm
- **Bow, Bombs, and Items:** Draw with both hands for the bow, toss bombs, flick the boomerang, or swing overhead with the hammer
- **Menus:** Tap buttons directly on the floating screen, or point and pull the right trigger

---

## How to Install

1. Download the latest `Dungeons-of-Infinity-Quest3-VR.apk` file from the **Releases** page.
2. Install it onto your Meta Quest 3 or Quest 3S using [SideQuest](https://sidequestvr.com/) (or via ADB from a computer). Updating an existing install works in-place without wiping your saves.
3. On your headset, open your **App Library**, change the top filter to **Unknown Sources**, and launch the game.

<details>
<summary><strong>Prefer the command line? (ADB install command)</strong></summary>

<br>

Connect your Quest 3 / 3S with USB debugging enabled and run:

```bash
adb install -r Dungeons-of-Infinity-Quest3-VR.apk
```

</details>

**Good to know:**
- **Side-by-side install:** This VR version installs as its own app (`io.github.saschb2b.beyond.vr`), so it will not overwrite the standard Android version.
- **First launch:** No copyrighted game files are stored in this repository. The first time you open the app, it automatically downloads the free base game package from PortMaster over Wi-Fi. After that, you can play offline.

---

## Current Status

This port is currently in **early alpha (`v0.2.4-alpha`)** and is actively tested on Meta Quest 3.

<table>
<tr>
<td width="50%" valign="top">
<h3>Working Now</h3>
<ul>
<li>Full 6DoF VR in First-Person (default) and Third-Person views with barrier-locked FP camera</li>
<li>Free head movement, leaning, crouching, doorway look-through, coffered indoor stone ceilings, in-world chest opening with transparent floating dialogs, and seated or standing recentering</li>
<li>In-headset VR Settings Menu (camera mode, smooth/snap turning, vignette, 72/80/90 Hz, VR Natural/Classic controls, art tone)</li>
<li>Original 3D Vista main menu with themed startup splash, floating menu screen, and lazy-follow HUD</li>
<li>Tracked hands, sword, shield, motion gestures, touch or pointer menus, and damage/action haptics</li>
<li>Full-quality 1536×1536 @ 90 Hz Quest 3 rendering with stereo frustum culling and stereo-converged particles/explosions</li>
</ul>
</td>
<td width="50%" valign="top">
<h3>Coming Next</h3>
<ul>
<li>Reworked dark-fantasy art tone option (Original art tone is default while being refined)</li>
<li>Automatic 3D item switching as you change equipped gear in-game</li>
<li>3D-extruded sprite meshes and optional local <code>.glb</code> custom model overrides</li>
<li>A custom VR app icon and ongoing polish from playtesting</li>
</ul>
</td>
</tr>
</table>

---

## Feedback and Bug Reports

Found a bug or have an idea? Open an **Issue** or start a **Discussion** right here on this repository.

If you are reporting a bug, it helps a lot to include:
- Your headset model (Quest 3 or Quest 3S) and Quest software version
- Which version of the APK you installed (for example, `v0.2.4-alpha`)
- Whether you were in first-person or third-person view, and what happened right before the issue

---

## Looking for the Non-VR Version?

If you want to play on a browser, PC, Mac, Linux, Steam Deck, Switch, Xbox, iPhone, or standard Android, visit the upstream project:
- [saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond](https://github.com/saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond)

For developers who want technical details or want to build the APK from source using GitHub Actions, see [`README-QUEST-VR.md`](README-QUEST-VR.md).

---

## Credits and License

- **Upstream Engine:** [saschb2b](https://github.com/saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond) (*Dungeons of Infinity and Beyond*, GPLv3)
- **Original Game:** [Justin Bohemier](https://justinbohemier.wixsite.com/portfolio/game-design) (*Dungeons of Infinity*) and the [zdoi-devs](https://github.com/zdoi-devs/dungeons-of-infinity) community
- **PortMaster Package:** [t0b10, Shallow, JanTrueno, and Jeod](https://github.com/PortsMaster-MV/PortMaster-MV-New/tree/main/ports/zeldadoi)
- **OpenXR Loader:** The Khronos Group (Apache-2.0)
- **Additional Upstream Credits:** Kenney (Input Prompts, CC0), Timothy Lottes (CRT-Lottes, Public Domain), and Recompilaciones / `jajdp` ([Xbox UWP port](https://github.com/jajdp/zelda-dungeons-of-infinity-xbox))

Full third-party license notices and modified source file details are listed in [`THIRD-PARTY-LICENSES-VR.md`](THIRD-PARTY-LICENSES-VR.md).

The source code in this repository is free software under the [GNU General Public License, version 3](LICENSE). Game artwork, audio, characters, and names belong to their respective owners. *The Legend of Zelda* is a trademark of Nintendo. *Meta Quest* is a trademark of Meta Platforms, Inc.
