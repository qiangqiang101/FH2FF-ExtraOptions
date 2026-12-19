# FF Extra Options

[Extra Options](https://github.com/RokkuDayo/ForzaHorizon2_ExtraOptions)' features for **Forza Horizon 2 Presents Fast & Furious**, as an [FH2 Mod Platform](https://github.com/Trinculo54/fh2-mod-platform) mod. Extra Options patches Forza Horizon 2's exe and doesn't run in Fast & Furious; each feature here is its FH2 counterpart, with Fast & Furious's addresses and checks.

## Install

Unzip the release next to `azimuth.exe`: `FFExtraOptions.dll` and `FFWeatherControl.dll` go in `fh2ff-mods`, and the FH2 Mod Platform it needs (2.10.0 or later, for Fast & Furious) comes with it, as `DWrite.dll` and `d3dcompiler_47.dll`. If you already have a newer platform than the zip's (`fh2ff-mods\platform.log`'s first line says which), keep yours and don't copy those two. Each feature is switched on and off on its page in the MODS tab (Pause > MODS, or Pause > Settings > MODS), and saved in `fh2ff-mods\FFExtraOptions.ini`.

## Features

| Feature | Extra Options' | Setting (`FFExtraOptions.ini`) |
|---|---|---|
| Skip the intro videos: the game starts at PRESS (A) TO START | Skip for the developer opening videos | `[SkipIntro] On=1`, `Keep=0` |
| The minimap follows the camera, looking round or back | Minimap follows the orbit camera | `[MinimapCamera] On=1` |
| FOV sliders for the chase, far chase, driver, hood and bumper cameras | FOV sliders for every camera | `[CameraFOV]` |
| Drift camera: in a slide the camera looks where the car is going | Drift camera | `[DriftCamera] Mode=1` (driver's view only), sliders |
| Skill counter shake, speed zone vignette, vignette: each can be turned off | Presentation switches | `[Presentation]` |
| Smooth sun shadows (every cascade every frame) | Real-time shadows | `[SunShadows] On=0` |
| Photo Mode samples (up to 4096), and the full picture kept while it saves | Photo Mode samples | `[PhotoSamples] Samples=0`, `Keep=1` (restart) |
| Driver: The Stig drives your car | Driver model selector | `[Driver] Model=0` |
| Return to garage: X in the pause menu, after a Yes / No | Return to garage | `[ReturnGarage] On=1` |
| Photo Mode: unrestricted camera (with its altitude shown), RB hides the driver | Unrestricted Photo Mode, photo driver visibility | `[PhotoMode] FreeCamera=1`, `DriverButton=1` |
| Photo Mode in the garage: View once you've picked a car in the garage, in the car view and on the paint screen | Showroom Photo Mode | `[GaragePhoto] On=1` |
| Power in hp, PS or kW (the car select) | Display units | `[Units] Power=0` |
| Master volume; the game's audio sliders silent at 0 | Audio volume | `[Audio] MasterVolume=100`, `SilentAtZero=1` |
| Multiplayer and user-content privileges allowed | Parental checks | `[Unlocks] Privileges=0` |

**FF Weather Control** (`FFWeatherControl.dll`, a separate mod under GPL-3.0, from the `weather` folder): lock the time of day at an hour, and choose free roam's weather (Sunny, Wet, Rain, Storm). It's Extra Options' Weather Control plugin, adapted from *Set Time & Weather FH2* by Pantsedit; see `weather/CREDITS.md` and `weather/LICENSE`.

Not in Fast & Furious, so not here: the upgrade shop's features (engine and transmission swaps, the engine rev, rim sizes), the Autoshow's, the Cars tab, festivals and Storm Island, DLC and Marketplace unlocks, the clubs and rivals tabs, tuning (aero tuning, spring-rate units), wheelspins, skill points and VIP (their switches and unlock), and FH2's lines for Ben's photo dialogue and Ashley's garage greeting. Lights, indicators, hazards and doors are FH2 ANNA's in Fast & Furious.

Each feature checks the game's code before it changes anything; one that finds it different stays off and says so in `fh2ff-mods\platform.log`.

## Build

CMake and a C++20 compiler (MSVC, or llvm-mingw as the platform builds with). The FH2 Mod Platform's source is a submodule in `external/fh2-mod-platform` (or use `-DFFEO_PLATFORM=<path>`):

```
git submodule update --init
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=external/fh2-mod-platform/cmake/mingw-w64-x86_64.cmake
cmake --build build
```

## Credits

The features, and what's known about the game behind them, are Extra Options' (RokkuDayo and contributors).
