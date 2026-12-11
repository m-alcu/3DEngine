# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Build Commands

```bash
# Configure (desktop). Defaults to Release when no build type is given.
cmake -S . -B build

# Develop against the sibling render3d checkout instead of the remote master branch
cmake -S . -B build -DFETCHCONTENT_SOURCE_DIR_RENDER3D=../render3d

# Build
cmake --build build

# Run (from repo root for resources/ path resolution)
./build/bin/3DEngine
```

The binary must be run from the repository root: `resources/` and `resources/scenes` are relative paths (`RES_PATH` / `SCENES_PATH` in `render3d/constants.hpp`). If no scene can be loaded, the app exits with an error. A post-build step also copies `resources/` next to the binary (only changed files).

Our own sources compile with `-Wall -Wextra` (`/W4` on MSVC); third-party code in `src/vendor/` is compiled with warnings disabled. Keep the build warning-free.

**WebAssembly:** `src/application.cpp` supports Emscripten through `src/emscripten_mainloop_stub.h`, but `CMakeLists.txt` has no Emscripten-specific setup (resource preloading, SDL port flags), so the WASM build is not functional yet.

## Testing

Unit tests use Google Test (fetched via FetchContent).

```bash
cmake --build build --target test_ecs
./build/bin/test_ecs                       # Linux/macOS
cd build && ctest --output-on-failure      # via CTest

# Disable tests during configuration
cmake -S . -B build -DBUILD_TESTS=OFF
```

- `tests/test_ecs.cpp` — app-side asset code (`PrefabFactory`: primitives, OBJ loading) against the render3d library. Fixture: `tests/fixtures/triangle.obj`.
- Math, transform and core ECS tests (`test_math`, `test_transform`, `test_ecs`) live in the render3d repository.

## Raspberry Pi / Linux Dependencies

When building on Raspberry Pi (Raspberry Pi OS / Debian), install the following X11 and system libraries before running CMake:

```bash
# Minimal (X11 + graphics)
sudo apt-get install -y \
    build-essential cmake pkg-config git \
    libx11-dev libxext-dev libxrender-dev \
    libxrandr-dev libxcursor-dev libxfixes-dev \
    libxi-dev libxss-dev libxtst-dev libxkbcommon-dev \
    libgl1-mesa-dev libegl1-mesa-dev libgles2-mesa-dev \
    libdrm-dev libgbm-dev \
    libudev-dev libdbus-1-dev

# Recommended (adds Wayland + audio + RPi GPU)
sudo apt-get install -y \
    libwayland-dev wayland-protocols libdecor-0-dev \
    libasound2-dev libpulse-dev \
    libraspberrypi-dev
```

Key packages: `libx11-dev` (X11 core), `libxrandr-dev` (display config), `libxcursor-dev` (cursor), `libxi-dev` (input), `libxkbcommon-dev` (keyboard), `libdrm-dev`/`libgbm-dev` (KMS/DRM), `libegl1-mesa-dev`/`libgles2-mesa-dev`/`libgl1-mesa-dev` (graphics APIs), `libudev-dev` (device enumeration), `libraspberrypi-dev` (VideoCore GPU).

## Architecture Overview

A software 3D renderer (no GPU/OpenGL). The project is split in two:

- **render3d** (separate repo, `https://github.com/m-alcu/render3d`, pulled with FetchContent from its `master` branch (`GIT_TAG master` in `CMakeLists.txt`); a local checkout usually sits at `../render3d`) — the renderer: math, ECS, rasterizer, effects, shadows, backgrounds. Pure compute: it performs **no file I/O**. Headers are included as `<render3d/...>` and everything is in `namespace render3d`.
- **3DEngine** (this repo) — the application: SDL3 window, Dear ImGui UI, input, and all asset loading (images, OBJ/ASC models, YAML scenes) that it injects into render3d.

### Application (`src/`)

| File | Role |
|------|------|
| `main.cpp`, `application.{hpp,cpp}` | `Application`: init, main loop (`processInput → UI → scene update → render → present`). Computes frame `dt` from `SDL_GetTicksNS` (clamped to 0.1 s). |
| `platform_resources.hpp` | RAII wrappers: `SdlContext`, `SdlWindow`, `SdlRenderer`, `SdlTexture`, `ImguiContext`. |
| `app_config.hpp` / `app_state.hpp` | Static config (title, `SCREEN_WIDTH`x`SCREEN_HEIGHT` frame, window scale) and mutable state (current scene, keys, user background override, last scene-load error). |
| `input_handler.hpp` | Keyboard camera, mouse orbit/zoom/picking. |
| `scene_ui.hpp` | ImGui panels; `SceneUI::tryLoadScene` (the only way to switch scenes). |
| `viewport.hpp` | `letterboxRect()` — where the frame is drawn in the window; shared by presentation and picking. |
| `scenes/scene_factory.*` | Scans `resources/scenes/*.yaml` (sorted by filename) and creates scenes by index. |
| `scenes/scene_loader.*` | YAML → `Scene` (entities + components). |
| `assets/prefab_factory.*` | Builds meshes/materials: cube, plane, torus, knot, world, amiga, tetrakis, icosahedron, test, OBJ, ASC. |
| `assets/texture_loader.*`, `cubemap_loader.hpp`, `background_factory.*` | Image loading (stb_image) and background construction. |

Auto-rotation speeds (`rotation_speed`, `incXangle/incYangle`) are degrees per 60 Hz frame and are scaled by `dt`, like orbits.

Frame presentation: render3d writes ARGB8888 pixels into `scene->pixels`; the app uploads them to a streaming SDL texture (nearest-neighbour scaling) and draws it letterboxed so the aspect ratio is preserved, then draws ImGui on top.

### render3d (library)

- **Scene** (`scene.hpp`) — entities + `Registry`, camera, pixel buffer, background, scene flags (`shadowsEnabled`, `blinnPhong`, `pcfRadius`, `useCubemapShadows`, `depthSortEnabled`, `showAxes`, ...). `setup()` points the camera orbit at the first entity; `update(dt)` runs orbits, rotations, transforms, light sync and shadow-map allocation.
- **ECS** (`ecs/`) — `Entity`, `ComponentStore<T>`, `Registry` with components `Transform`, `Mesh`, `Material`, `Render` (shading mode), `Light`, `Shadow`, `Name`, and stateless systems (`TransformSystem`, `MeshSystem`, `MaterialSystem`, `LightSystem`, `ShadowSystem`).
- **Renderer** (`renderer.hpp`) — owns one `Rasterizer<Effect>` per `Shading` mode plus a shadow rasterizer. Per frame: clear z-buffer, shadow pass per light, background, then each entity with the rasterizer for its `RenderComponent::shading`.
- **Rasterizer** (`rasterizer/`) — model→world transform, vertex shading, backface culling, Sutherland-Hodgman clipping, scanline rasterization with z-buffer.
- **Effects** (`effects/`) — each defines a vertex type plus vertex/geometry/pixel shaders: Flat, Gouraud, Phong (Blinn-Phong specular via `scene.blinnPhong`), textured variants, EnvironmentMap, shadow.
- **Projection** (`projection.hpp`) — clip → screen in 16.16 fixed point (`p_x`, `p_y`); also used by mouse picking.
- **Backgrounds** (`backgrounds/`) — Desert, Image PNG, Twister, Skybox (cubemap), HDR Panorama. Constructed by the app's `BackgroundFactory` and injected with `scene.setBackground()`.
- Math: `slib.hpp` (vec2/3/4, mat4), `smath.hpp` (perspective, lookAt, rotation, normalize, ...).

### Shading modes

`Shading` enum: Wireframe, Flat, Gouraud, Phong, TexturedFlat, TexturedGouraud, TexturedPhong, EnvironmentMap. Selectable per solid in the UI. Blinn-Phong is not a separate mode: it is a scene-wide flag that switches the Phong specular term.

### Lighting and shadows

Any entity with a `LightComponent` (Directional, Point or Spot: color, intensity, direction, radius, inner/outer cutoff) is a light; its position comes from its transform.

- `direction` is the direction the light **travels** (from the light towards the scene) for both directional and spot lights: `[0, -1, 0]` shines downwards.
- Brightness is linear in `intensity`: shaders use `color * intensity * attenuation * shadow`, and `Light::getAttenuation()` returns only the distance/cone falloff in [0, 1].
- Material colours (`Ka`, `Kd`, `Ks`, `Ke`) are in the 0..255 range. `Material::illum == 1` means an unlit emissive material (drawn with `Ke` by the Flat effect); the OBJ loader never sets it from MTL `illum`.
- Specular terms use the real view vector (`camera.pos - worldPos`). Textured effects add an ambient term `texture * Ka / 255`.
- Pixel shaders iterate `scene.frameLights` (built once per frame by `Scene::collectFrameLights()`), not the registry. Each light also gets a `ShadowComponent` with its own shadow map (cubemap shadows optional for point lights) and PCF filtering (radius 0/1/2). ImGui exposes shadows on/off, PCF radius, shadow map overlay, cubemap shadows, cube slope bias and per-light intensity.

## Scene YAML format

Scenes live in `resources/scenes/*.yaml` and appear in the "Scene" combo by filename. Load errors (unknown type, malformed YAML, unreadable OBJ/ASC) throw `std::runtime_error`; the app catches them, keeps the current scene and shows the error in red in the UI.

```yaml
scene:
  name: "Shadow Point Test"
  shadows_enabled: true
  use_cubemap_shadows: true
  pcf_radius: 1                 # 0, 1 (3x3), 2 (5x5)
  depth_sort_enabled: true
  show_axes: false
  blinn_phong: false            # scene-wide Blinn-Phong specular
  background: desert            # desert | image_png | twister | skybox | hdr_panorama
  skybox:                       # optional, for background: skybox
    px: "resources/skybox/1/px.png"   # also nx, py, ny, pz, nz (+X, -X, +Y, -Y, +Z, -Z)
  hdr_panorama:                 # optional, for background: hdr_panorama
    path: "resources/hdrs/HDR_artificial_planet.hdr"

  camera:
    position: [50.0, 100.0, 100.0]
    pitch: 0.0                  # also yaw, roll, forward, z_near, z_far,
                                # view_angle, speed, eagerness, sensitivity

  solids:
    - type: icosahedron         # cube | plane | torus | knot | world | amiga | tetrakis
                                # | icosahedron | test | obj_loader | asc_loader
      name: "Light"             # default for loaders: file stem
      position: [0.0, 0.0, -400.0]
      angles: [0.0, 0.0, 0.0]   # degrees
      zoom: 0.2
      shading: flat             # wireframe | flat | gouraud | phong | textured_flat
                                # | textured_gouraud | textured_phong
                                # (blinn_phong / textured_blinn_phong = phong + scene blinn_phong)
      rotation_enabled: false
      rotation_speed: [0.5, 0.5]
      emissive_color: [1.0, 0.0, 0.0]
      light:
        type: point             # directional | point | spot
        color: [1.0, 0.0, 0.0]
        intensity: 4.0          # linear
        # direction: [0.0, -1.0, 0.0]   # directional/spot: direction the light travels
      orbit:
        center: [0.0, 0.0, -400.0]
        radius: 400.0
        plane_normal: [1.0, 0.0, 0.0]
        omega: 1.0471975        # rad/s
        initial_phase: 0.0
```

Type-specific keys: `file` (obj_loader, asc_loader), `size` (plane, half-extent), `u_steps`/`v_steps`/`major_radius`/`minor_radius` (torus), `lobes`/`u_steps`/`v_steps`/`scale`/`tube_radius` (knot), `latitude`/`longitude` (world, amiga).

The scene's background comes from its YAML. Once the user picks a background in the UI, that choice (`AppState::backgroundOverride`) is applied to every scene loaded afterwards.

### Model loading

- **OBJ** (`PrefabFactory::buildObj`, tinyobjloader): triangulates, loads MTL materials (colours scaled from 0..1 to 0..255; `Ka` additionally scaled by 0.05 because exporters write `Ka 1`) and diffuse/specular/shininess textures (paths relative to the OBJ, backslashes normalized to `/`), flips V to match stb_image, generates planar UVs if missing, computes normals if missing, scales the model to radius 400. Returns whether the file had normals.
- **ASC** (`PrefabFactory::buildAsc`): 3D Studio ASCII "Vertex list / Face list" format; planar UVs; faces with out-of-range indices are skipped.

## Controls

- **Camera (Descent-style 6DOF, with inertia):** arrows / keypad 8-2-4-6 pitch and yaw, Q/E (keypad 7/9) roll, A forward, Z back. Movement depends on `dt`; `speed`, `sensitivity` and `eagerness` are per 60 Hz frame.
- **Right-drag:** orbit around the selected solid (the orbit starts from the current camera position; `Camera::applyOrbit()` is called on entry so pitch/yaw match the look-at view and roll is cleared). **Wheel:** zoom toward the orbit target. **Left-click:** select the nearest solid within 28 px of its projected center.
- **Esc:** quit. Keys are ignored while ImGui wants the keyboard: click on the scene to give the camera the keyboard back.

## Dependencies

- SDL3 `release-3.4.0` (FetchContent)
- render3d (FetchContent, `master` branch)
- Google Test v1.14.0 (FetchContent, tests only)
- Vendored in `src/vendor/`: Dear ImGui (+ SDL3/SDL_Renderer backends), stb_image, tinyobjloader, tiny_yaml (minimal YAML parser; its `YAML::Exception` derives from `std::runtime_error`)
- C++17
