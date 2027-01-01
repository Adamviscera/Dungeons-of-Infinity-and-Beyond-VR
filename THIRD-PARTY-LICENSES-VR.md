# Third-Party Licenses & Attribution (Meta Quest 3 VR Fork)

This repository is an **unofficial community VR fork** of [The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond](https://github.com/saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond) built for Meta Quest 3 / Quest 3S.

## Project Credits

- **Upstream Engine & HD-2D Port:** [saschb2b](https://github.com/saschb2b/The-Legend-of-Zelda-Dungeons-of-Infinity-and-Beyond) — licensed under the **GNU General Public License v3.0 (GPLv3)** (see [`LICENSE`](LICENSE)).
- **Original Game:** [*Dungeons of Infinity*](https://justinbohemier.wixsite.com/portfolio/game-design) by **Justin Bohemier** (source released and used upstream with permission), continued by the [zdoi-devs](https://github.com/zdoi-devs/dungeons-of-infinity) community project.
- **Original Assets Package (PortMaster):** [PortMaster `zeldadoi`](https://github.com/PortsMaster-MV/PortMaster-MV-New/tree/main/ports/zeldadoi) by **t0b10**, **Shallow**, **JanTrueno**, and **Jeod**.
- **Additional Upstream Credits:** **Kenney** (Input Prompts, CC0), **Timothy Lottes** (CRT-Lottes, Public Domain), and **Recompilaciones (`jajdp`)** (Xbox UWP port).
- **Fan Project & Trademark Notice:** Unofficial, strictly non-commercial fan project. *The Legend of Zelda* is a trademark of Nintendo; *Meta Quest* is a trademark of Meta Platforms, Inc. Not affiliated with, endorsed by, or associated with Nintendo or Meta. Free and stays free.

## Newly Added VR Dependency

### Khronos OpenXR Loader for Android (`libopenxr_loader.so`)
- **Copyright:** The Khronos Group Inc.
- **License:** Apache License, Version 2.0 (compatible with GPLv3)
- **Source:** https://github.com/KhronosGroup/OpenXR-SDK-Source
- **Notice:** Licensed under the Apache License, Version 2.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at http://www.apache.org/licenses/LICENSE-2.0. Unless required by applicable law or agreed to in writing, software distributed under the License is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.

## Existing Bundled Libraries

- **SDL2 (`libSDL2.so`):** Licensed under the zlib License (https://libsdl.org/).
- **stb_vorbis:** Public Domain / MIT (included in `engine/third_party/`).

## Summary of VR Fork Modifications (GPLv3 §5(a))

Modified and added files for Meta Quest 3 OpenXR VR support (2026):
- Added `engine/core/vr_state.h`, `engine/core/vr_state.cpp`
- Added `engine/system/quest_xr.h`, `engine/system/quest_xr.cpp`, `engine/system/quest_vr_assets.h`, `engine/system/quest_vr_assets.cpp`, `engine/system/quest_vr_menu.h`, `engine/system/quest_vr_menu.cpp`
- Modified `engine/draw/graphics.h`, `engine/draw/graphics.cpp`
- Modified `engine/view/body_shaders.h`, `engine/view/camera.h`, `engine/view/camera.cpp`, `engine/view/closed_walls.cpp`, `engine/view/door_drawing.cpp`, `engine/view/follower.h`, `engine/view/follower.cpp`, `engine/view/hd_view.h`, `engine/view/hd_view.cpp`, `engine/view/lens.cpp`, `engine/view/look.cpp`, `engine/view/mirror.cpp`, `engine/view/relief_shaders.h`, `engine/view/rooms.cpp`, `engine/view/rooms_beside.cpp`, `engine/view/scene.h`, `engine/view/scene.cpp`, `engine/view/shader_set.cpp`, `engine/view/storey_castle.cpp`, `engine/view/storey_fortress.cpp`, `engine/view/storey_mason.h`, `engine/view/structure.cpp`, `engine/view/upper_storey.cpp`, `engine/view/vista.cpp`
- Modified `engine/system/controllers.h`, `engine/system/controllers.cpp`, `engine/system/input.cpp`, `engine/system/sound_device.h`, `engine/system/sound_device.cpp`
- Modified `engine/app/screen.cpp`, `engine/CMakeLists.txt`
- Added `platforms/quest/AndroidManifest.xml`, `platforms/quest/make.sh`, `platforms/quest/vr_splash.png`, `.github/workflows/quest-vr.yml`
- Added `game/pictures/sNovaVRBadge.png` and modified `game/additions.txt`, `game/scripts/NovaLogo.gml` (prominent animated front-and-center VR title crest), `game/scripts/NovaPicture.gml` (transparent in-world dialog overlay in VR)
