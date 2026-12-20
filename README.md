# MetalGearSolid5iOS

**Metal Gear Solid V: The Phantom Pain for Xbox 360, statically recompiled to native ARM64 for iOS with direct Metal rendering.**

ReXGlue translates the game's executable. The app reads everything else from the player's own disc image and install packages. This repository contains the build scripts, host code and patches. Keep the images, generated sources, compiled app, signing material and shader recordings private.

## Contents

[Status](#status) · [How it works](#how-it-works) · [What you need](#what-you-need) · [Build](#build) · [Install and run](#install-and-run) · [Controls](#controls-hud-and-settings) · [Performance](#performance) · [Technical notes](#technical-notes) · [Repository layout](#repository-layout) · [License](#license)

## Status

| Area | State | Tested on |
| --- | --- | --- |
| First launch, language, brightness, title | Works | macOS |
| New Game | Plays from the opening credits into the hospital prologue. A script then took it through the prologue's first half, partly by skipping ahead. After a game over it starts again from the checkpoint | macOS |
| Episode 1, Phantom Limbs | Opened by script and played in part, on horseback and on foot; a script stepped through its 14 scenes | macOS |
| Free roam in Afghanistan and Africa | Opens and draws correctly: Afghanistan by day and by night, Africa by day | macOS |
| iPhone Duo | The app installs, and the disc files' sizes were checked there. The game itself has not been played on a phone | iPhone Duo |
| Metal Gear Online | Not supported. It is a separate executable on the disc (`mgo_x360.xex`) | |

Work on this port has stopped at this point.

### Known issues

- The game crashed once while loading, when a script pushed the prologue past the avatar editor for the second time in one session (a null read in `sub_82CE8F20`). The cause is not known.
- Opening a second mission by script over a running one sometimes never finishes loading. The cause is not known.
- The recorded shaders cover the prologue's first half, Episode 1 and a few places in free roam. Elsewhere new effects pause the game the first time they appear.
- Continuing from a save after a relaunch, and anything after Episode 1, were not tested.

## How it works

```mermaid
flowchart LR
  D2[Disc 2: the game] --> V[Verify and stage]
  V --> X[default.xex]
  X --> R[ReXGlue] --> C[C++] --> A[ARM64 app]
  D1[Disc 1: four install packages] --> A
  D2 --> A
  A --> M[XeniOS Metal renderer]
```

| Component | Role |
| --- | --- |
| CPU | ReXGlue 0.13.1 translates PowerPC functions ahead of time |
| GPU | The Metal driver translates Xbox 360 shaders and records pipelines |
| System | The patched runtime handles guest memory, files, content packages and input. RemoteIO plays sound on iOS |

## What you need

Use an Apple Silicon Mac with Xcode, the iPhoneOS SDK, CMake 3.25 or later, Ninja, Python 3, the ReXGlue 0.13.1 ARM64 SDK, MoltenVK and a Release Ninja build of XeniOS. The Metal driver requires iOS 26 or later. Use your own development signing identity and provisioning profile.

You need both discs. On a console Disc 1 installs four packages with the game's data, and Disc 2 then runs.

### Verified disc revision

| Disc | Title ID | Media ID | Version |
| --- | --- | --- | --- |
| Disc 2, the game | 4B4E085E | 1395B6F2 | 0.0.0.17 |
| Disc 1, the install disc | 4B4E085E | 1FF1D358 | 0.0.0.16 |

[disc-manifest.json](disc-manifest.json) pins Disc 2's executable. [extract_install_content.py](tools/extract_install_content.py) checks each package's size and SHA-256 as it copies it.

## Build

Run from the project root. Use a private working directory under `local/`.

### 1. Translate the game code

```sh
rexglue_sdk='/path/to/extracted/rexglue-sdk'
iso='/path/to/Metal Gear Solid V.iso'     # Disc 2
python3 stage.py "$iso"
(cd local && "$rexglue_sdk/bin/rexglue" codegen mgs5_manifest.toml)
```

`stage.py` verifies the disc and extracts `default.xex`. Codegen translates about 121,400 functions.

### 2. Copy Disc 1's packages

```sh
python3 tools/extract_install_content.py '/path/to/Disc 1.iso' local/hd
```

This writes `4B4E085E0F0000A1` to `4B4E085E0F0000A4`, 5.9 GB together.

### 3. Build the iOS runtime

The released ReXGlue 0.13.1 libraries target macOS, so the runtime is built from source with the [runtime patches](runtime-patches) applied. Set `moltenvk_ios` to the full path of `static/MoltenVK.xcframework/ios-arm64/libMoltenVK.a` in the MoltenVK package.

```sh
git clone --branch v0.13.1 --recurse-submodules \
  https://github.com/rexglue/rexglue-sdk.git local/rexglue-source
for patch in runtime-patches/*.patch; do
  git -C local/rexglue-source apply "$PWD/$patch" || exit 1
done
moltenvk_ios='/path/to/ios-arm64/libMoltenVK.a'
ios_sdk=$(xcrun --sdk iphoneos --show-sdk-path)
cmake -S local/rexglue-source -B local/rexglue-source/out/build/ios-arm64 -G Ninja \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=18.0 \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_MACOSX_BUNDLE=OFF \
  -DCMAKE_BUILD_TYPE=Release -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF \
  -DIconv_IS_BUILT_IN=OFF -DIconv_LIBRARY="$ios_sdk/usr/lib/libiconv.tbd" \
  -DREXGLUE_IOS_MOLTENVK_LIBRARY="$moltenvk_ios"
cmake --build local/rexglue-source/out/build/ios-arm64 --parallel 8 --target \
  rexapp rexxam rexxbdm rexfilesystem rexapu rexhid rexui rexgpu-xenos-vulkan \
  rexapu-sdl3 rexhid-sdl3 rexui-sdl3
```

The app expects the finished `.dylib` files in `local/rexglue-source/out/ios-arm64`.

### 4. Build the Metal driver

Build XeniOS for iOS first. The driver applies the [renderer patches](metal-driver/patches) to local copies of the affected source files. When Xcode has replaced the SDK version the XeniOS build was configured with, the scripts use the installed SDK.

```sh
XENIOS_SOURCE='/path/to/XeniOS' \
XENIOS_BUILD='/path/to/XeniOS/ios-release-build' \
REXGLUE_SDK="$rexglue_sdk" \
  metal-driver/build-ios.sh
```

The result is `local/xenios-gpu/ios/librexgpu-xenos-metal.dylib`.

### 5. Build the app

```sh
cmake -S ios-app -B local/build-ios -G Ninja \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=18.0 \
  -DCMAKE_BUILD_TYPE=Release -DREXGLUE_RECOMP_OPTIMIZATION=O1 \
  -DREXGLUE_SDK="$rexglue_sdk" -DREXGLUE_IOS_SOURCE="$PWD/local/rexglue-source" \
  -DMGS5_METAL_DRIVER="$PWD/local/xenios-gpu/ios/librexgpu-xenos-metal.dylib"
cmake --build local/build-ios --parallel 8
```

Place your own recorded `4B4E085E.xsh` and `4B4E085E.metal.xpso` in `local/shader-store/` before configuring to bundle them. Without recordings the app builds each pipeline on first use. See [Shader compilation](#shader-compilation).

### Windowed macOS build for testing

Build XeniOS for macOS with Ninja and LTO disabled. Set `XENIOS_SOURCE` and `XENIOS_BUILD` to the source and Mac build directories, respectively.

```sh
REXGLUE_SDK="$rexglue_sdk" sh metal-driver/build-mac.sh
cmake -S local -B local/build-mac -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DREXGLUE_RECOMP_OPTIMIZATION=O1 \
  -Drexglue_DIR="$rexglue_sdk/lib/cmake/rexglue"
cmake --build local/build-mac --parallel 8
cp local/xenios-gpu/librexgpu-xenos-metal.dylib local/build-mac/
mkdir -p local/mac-run && ln -s "$PWD"/local/hd/* local/mac-run/
local/build-mac/mgs5 --app.root="$PWD/local/mac-run" --title.game_root="$iso" \
  --gpu.driver=metal --apu.mute=true --ui.fullscreen=false --hid.shared_pads=true \
  --kernel.headless=true
```

`MGS5_INPUT=<file>` attaches a scripted gamepad that plays the commands written to that file ([input_script.cpp](mac-app/input_script.cpp)). A line `cmd lua <code>` runs Lua in the game's own script state ([test_commands.cpp](mac-app/test_commands.cpp)).

## Install and run

Sign the libraries in `local/build-ios/mgs5.app/Frameworks` first. Embed a development profile for `org.mgs5recomp.ios` and sign the app with matching entitlements. Install the signed app on the provisioned device. Use Finder file sharing to put these files in the app's Documents folder, with exactly these names:

| File | Contents |
| --- | --- |
| `Metal Gear Solid V.iso` | Disc 2 |
| `4B4E085E0F0000A1` to `4B4E085E0F0000A4` | The four packages from Disc 1 |

Nothing is installed from them: the app reads all files where they are.

## Controls, HUD and settings

Use a gamepad or the touch controls. The overlay includes a movable control layout, Fit and Fill modes, frame rate, memory and thermal status.

In Settings, **Frame Rate** chooses 30 FPS (the default) or up to 60 FPS; it applies at once. **Background shader compilation** takes effect after fully closing and reopening the game. It defaults to off. Turning it on can reduce pauses when new effects appear, but some draws still have to wait and effects can briefly look wrong. Both modes prebuild recorded pipelines at launch.

## Performance

All figures are from an Apple Silicon Mac (M5 Max) that was running several other games and builds at the same time, with **Frame Rate** at 30 FPS, in windows of 300 frames:

| Session | Windows | Mean | At 29.5 FPS or more | GPU busy, at most |
| --- | --- | --- | --- | --- |
| Free roam in Afghanistan and other missions opened by script | 101 | 27.2 FPS | 34 | 16% |
| A new game through the prologue, 35 minutes | 147 | 23.0 FPS | 17 | 16% |

The slower windows hold loading, the first use of new shaders and the time other programs took. The process used at most 2.7 GB in the second session.

The store of recorded shaders holds 1,422 pipelines and 461 shaders.

## Technical notes

The [manifest](mgs5_manifest.toml) maps the register save and restore routines (`setjmp` at `0x84037380`, `longjmp` at `0x84037060`) and translates `vexptefp` exactly. [game_fixes.cpp](game_fixes.cpp) holds the hooks into the game's code.

### The install disc

The game expects its data from Disc 1 as installed content. [install_content.h](install_content.h) registers the four packages with the runtime's content manager at every start and leaves them where they are. Opening them reads about 8,400 hash blocks spread over the files, so on a slow external disk the start can take more than a minute on macOS.

### Waiting for the GPU

The Direct3D library asks whether the GPU has caught up in a loop without a pause (`sub_83C33948`). The check now yields for the first millisecond of a wait and then sleeps 0.1 ms at a time.

### Job threads

The engine's four job threads look for work and call `SwitchToThread` when there is none. On macOS each kept about 31% of a core busy in a still menu. A wait now yields for its first 0.1 ms and then sleeps 50 microseconds at a time, which brought the four threads to 6 to 8% of a core each in the same menu.

### Frame rate

The game measures how long each frame took and runs at the same speed at any frame rate. It asks Direct3D to show each picture as soon as it is ready. Left alone, the rate swings with the scene. The port holds the main loop to the **Frame Rate** setting and sets the presentation interval to match: two refreshes of the 60 Hz display at 30 FPS. Before that second step, 230 to 270 of 300 pictures stayed up for exactly two refreshes on macOS; with it, 300 of 300 do when the game keeps up. A `Pacing:` line in the log counts them.

### Opening packages and naming threads

The runtime opens a package after `XContentCreate` has returned, and reads the drive name only then, although that name lies in the caller's stack frame. A hook waits until the package is open. The game also names threads from outside right after starting them, while the runtime stores the thread's first name; a name that arrives before the thread has started is dropped, because the two together can free a string twice.

### Missions by script

The retail executable still contains the Lua compiler and the game's script library. The macOS build uses this to open missions for shader recording: it sets `vars.missionCode` and `vars.locationCode`, then calls `TppMission.Load`. `TppSequence.SetNextSequence` moves on within a mission, and `DemoDaemon.SkipAll` skips a film. Jumping to a sequence whose data is not loaded ends the game.

### Shader compilation

The app merges bundled recordings into its cache and displays **Preparing shaders** while Metal builds stored pipelines. A previously unseen shader can pause the game on first use. On macOS the store is under `~/Library/Caches/rexgpu-xenos-metal/shaders/shareable/`. Use [the merge tool](tools/merge_shader_store.py) with only this title's recordings. Keep the files private because they contain game code.

### Leaving the app

iOS refuses GPU work from an app in the background. The app therefore finishes the submitted work and holds the renderer when it loses the foreground, and goes on when it returns. On macOS the same call was tested in play for 5, 0.2 and 0.1 seconds; each time the GPU was idle and the picture was right afterwards.

### Runtime patches

| Patch | Purpose |
| --- | --- |
| [0001](runtime-patches/0001-darwin-vm-region.patch) | Memory region queries on Darwin |
| [0002](runtime-patches/0002-ios-runtime-build.patch) | Build the runtime libraries for iPhoneOS |
| [0003](runtime-patches/0003-ios-metal-presentation.patch) | Present through the UIKit window's Metal layer |
| [0004](runtime-patches/0004-ios-guest-memory.patch) | Guest memory backing on iOS |
| [0005](runtime-patches/0005-stream-large-disc-images.patch) | Read large disc images in chunks when a whole-file mapping fails |
| [0006](runtime-patches/0006-ios-gpu-timing.patch) | GPU timing for the HUD |
| [0007](runtime-patches/0007-sdl-display-pixel-density.patch) | Selectable output pixel density |
| [0008](runtime-patches/0008-integer-resolve-destinations.patch) | Correct integer-format render-target copies |
| [0009](runtime-patches/0009-readback-size-limit.patch) | `gpu.xenos.readback_resolve_max_kb` |
| [0010](runtime-patches/0010-idle-yield-sleep.patch) | Idle workers sleep instead of spinning |
| [0011](runtime-patches/0011-guest-memory-uploads-at-submission-start.patch) | `gpu.vulkan.upload_guest_memory_at_submission_start` |
| [0012](runtime-patches/0012-pause-gpu-while-inactive.patch) | Stop GPU work while the app is not active |
| [0013](runtime-patches/0013-resolve-to-texture.patch) | `gpu.xenos.resolve_to_texture` |
| [0014](runtime-patches/0014-no-placeholder-pipelines.patch) | No render-thread stalls for shader compilation |
| [0015](runtime-patches/0015-reset-gpu-ring-on-initialization.patch) | Reset both GPU ring positions when a ring is initialized again |
| [0016](runtime-patches/0016-memexport-readback-changed-words.patch) | Copy back only the words a shader export changed |
| [0017](runtime-patches/0017-stream-large-packages.patch) | Read large STFS packages in chunks when a whole-file mapping fails |

Patches 0008, 0009 and 0011–0016 apply to the Vulkan fallback. On Metal, the app calls `RexMetalSetPaused` when it loses foreground access.

## Repository layout

| Path | Contents |
| --- | --- |
| `install_content.h`, `game_fixes.cpp` | Disc 1's packages and hooks into the game's code, shared by both hosts |
| `ios-app/`, `ios-cpu/` | UIKit host, controls, audio and CPU build |
| `mac-app/` | Windowed test host, scripted SDL gamepad and test commands |
| `metal-driver/` | Renderer adapter, patches and build scripts |
| `tools/`, `templates/` | Disc verification, package extraction, shader merging and registration template |
| `local/` | Ignored private build files |

## License

The runtime patches and registration template retain the [ReXGlue license](third-party/ReXGlue-LICENSE). The driver headers mirror XeniOS and Xenia interfaces and retain their [license notice](third-party/XeniOS-LICENSE). The game and its assets belong to their respective owners.
