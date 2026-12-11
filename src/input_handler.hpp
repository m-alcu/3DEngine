#pragma once

#include <render3d/projection.hpp>
#include <render3d/scene.hpp>
#include "vendor/imgui/imgui.h"
#include "vendor/imgui/imgui_impl_sdl3.h"
#include "viewport.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <render3d/effects/vertex_shaders.hpp>


using namespace render3d;

class InputHandler {
public:
  InputHandler(SDL_Window* win, SDL_Renderer* ren, std::map<int, bool>& keyMap)
      : window(win), renderer(ren), keys(keyMap) {}

  // Process keyboard input for camera movement (Descent-style 6DOF).
  // dt is the frame time in seconds; tuning constants (speed, sensitivity,
  // eagerness) are expressed per 60 Hz frame so the feel is unchanged at 60 FPS
  // and stays the same at any other frame rate.
  void processKeyboardInput(std::unique_ptr<Scene>& scene, float dt) {
    auto pressed = [&](int key) { auto it = keys.find(key); return it != keys.end() && it->second; };

    bool up    = pressed(SDLK_UP)    || pressed(SDLK_KP_8);
    bool down  = pressed(SDLK_DOWN)  || pressed(SDLK_KP_2);
    bool left  = pressed(SDLK_LEFT)  || pressed(SDLK_KP_4);
    bool right = pressed(SDLK_RIGHT) || pressed(SDLK_KP_6);
    bool rleft = pressed(SDLK_Q)     || pressed(SDLK_KP_7);
    bool rright= pressed(SDLK_E)     || pressed(SDLK_KP_9);
    bool fwd   = pressed(SDLK_A);
    bool back  = pressed(SDLK_Z);

    float yawInput = scene->camera.sensitivity * (left - right);
    float pitchInput = scene->camera.sensitivity * (up - down);
    float rollInput = scene->camera.sensitivity * (rleft - rright);
    float moveInput = (fwd - back) * scene->camera.speed;

    if (scene->orbiting) {
      scene->camera.forward = smath::normalize(scene->camera.orbitTarget - scene->camera.pos);
    } else {
      constexpr float kReferenceFps = 60.0f;
      const float frames = dt * kReferenceFps;
      const float eagerness = std::clamp(scene->camera.eagerness, 0.0f, 1.0f);
      // Exponential smoothing factor equivalent to `eagerness` per 60 Hz frame.
      const float alpha = 1.0f - std::pow(1.0f - eagerness, frames);

      rotationMomentum.x += (pitchInput - rotationMomentum.x) * alpha;
      rotationMomentum.y += (yawInput - rotationMomentum.y) * alpha;
      rotationMomentum.z += (rollInput - rotationMomentum.z) * alpha;
      movementMomentum =
          movementMomentum + (scene->camera.forward * moveInput - movementMomentum) * alpha;

      scene->camera.pitch -= rotationMomentum.x * frames;
      scene->camera.yaw -= rotationMomentum.y * frames;
      scene->camera.roll += rotationMomentum.z * frames;
      scene->camera.pos += movementMomentum * frames;

      float cosPitch = std::cos(scene->camera.pitch);
      float sinPitch = std::sin(scene->camera.pitch);
      float cosYaw = std::cos(scene->camera.yaw);
      float sinYaw = std::sin(scene->camera.yaw);
      slib::vec3 zaxis = {sinYaw * cosPitch, -sinPitch, -cosPitch * cosYaw};
      scene->camera.forward = zaxis;

    }
  }

  // Process all pending SDL events
  // Returns true if window close was requested
  bool processEvents(std::unique_ptr<Scene>& scene) {
    for (SDL_Event ev; SDL_PollEvent(&ev);) {
      ImGui_ImplSDL3_ProcessEvent(&ev);

      switch (ev.type) {
      case SDL_EVENT_QUIT:
        keys[SDLK_ESCAPE] = true;
        break;
      case SDL_EVENT_KEY_DOWN:
        // Keys typed into ImGui widgets must not move the camera or quit.
        if (!ImGui::GetIO().WantCaptureKeyboard) {
          keys[ev.key.key] = true;
        }
        break;
      case SDL_EVENT_KEY_UP:
        keys[ev.key.key] = false;
        break;
      case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        if (ev.window.windowID == SDL_GetWindowID(window)) {
          return true; // Window close requested
        }
        break;
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
        handleMouseButtonDown(ev, scene);
        break;
      case SDL_EVENT_MOUSE_BUTTON_UP:
        handleMouseButtonUp(ev, scene);
        break;
      case SDL_EVENT_MOUSE_WHEEL:
        handleMouseWheel(ev, scene);
        break;
      case SDL_EVENT_MOUSE_MOTION:
        handleMouseMotion(ev, scene);
        break;
      }
    }
    return false;
  }

private:
  using PickVertex = vertex::Flat;

  SDL_Window* window;
  SDL_Renderer* renderer;
  std::map<int, bool>& keys;
  float lastMouseX = 0;
  float lastMouseY = 0;
  slib::vec3 rotationMomentum{};
  slib::vec3 movementMomentum{};

  void handleMouseButtonDown(const SDL_Event& ev,
                             std::unique_ptr<Scene>& scene) {
    if (ev.button.button == SDL_BUTTON_RIGHT) {
      // Respect ImGui focus: do not orbit if ImGui wants the mouse
      if (!ImGui::GetIO().WantCaptureMouse) {
        scene->orbiting = true;
        // The camera may have moved since the orbit was last set up: start
        // the orbit from where the camera is now instead of jumping back.
        syncOrbitWithCamera(*scene);
        // Align pitch/yaw/roll with the orbit (look-at) view right away, so the
        // background and the view after releasing the button match it.
        scene->camera.applyOrbit();
        rotationMomentum = slib::vec3{0.0f, 0.0f, 0.0f};
        movementMomentum = slib::vec3{0.0f, 0.0f, 0.0f};
        SDL_GetMouseState(&lastMouseX, &lastMouseY);
        SDL_SetWindowRelativeMouseMode(window, true);
      }
    }

    if (ev.button.button == SDL_BUTTON_LEFT) {
      if (!ImGui::GetIO().WantCaptureMouse && !scene->entities.empty()) {
        pickSolid(ev, scene);
      }
    }
  }

  static void syncOrbitWithCamera(Scene& scene) {
    // setOrbitFromCurrent divides by the distance to the target.
    if (smath::distance(scene.camera.pos - scene.camera.orbitTarget) > 1e-4f) {
      scene.camera.setOrbitFromCurrent();
    }
  }

  void pickSolid(const SDL_Event& ev, std::unique_ptr<Scene>& scene) {
    // Mouse events are in window coordinates (points); the frame is drawn in
    // render-output pixels, letterboxed. Convert points -> pixels -> scene.
    int windowW = 0, windowH = 0;
    int outW = 0, outH = 0;
    SDL_GetWindowSize(window, &windowW, &windowH);
    if (!SDL_GetCurrentRenderOutputSize(renderer, &outW, &outH) ||
        windowW <= 0 || windowH <= 0 || outW <= 0 || outH <= 0) {
      return;
    }

    const SDL_FRect view = letterboxRect(outW, outH, scene->screen.width,
                                         scene->screen.height);
    const float px = ev.button.x * outW / windowW - view.x;
    const float py = ev.button.y * outH / windowH - view.y;
    if (px < 0.0f || py < 0.0f || px >= view.w || py >= view.h) {
      return; // clicked on the letterbox bars
    }

    // Convert mouse to 16.16 fixed-point in scene coordinates
    constexpr int32_t FP = 65536; // 1<<16
    int32_t mouseXFP = static_cast<int32_t>(
        (px * scene->screen.width / view.w + 0.5f) * FP);
    int32_t mouseYFP = static_cast<int32_t>(
        (py * scene->screen.height / view.h + 0.5f) * FP);

    // Pick radius in 16.16 fixed-point (28 pixels)
    constexpr int64_t pickRadiusFP = 28 * FP;
    int64_t bestDist2 = pickRadiusFP * pickRadiusFP;
    int bestIndex = -1;

    for (size_t i = 0; i < scene->entities.size(); ++i) {
      slib::vec3 worldCenter = scene->getWorldCenter(scene->entities[i]);
      PickVertex pv;
      pv.clip = slib::vec4(worldCenter, 1.0f) * scene->spaceMatrix;

      if (!Projection<PickVertex>::view(scene->screen.width,
                                        scene->screen.height, pv)) {
        continue;
      }

      int64_t dx = pv.p_x - mouseXFP;
      int64_t dy = pv.p_y - mouseYFP;
      int64_t dist2 = dx * dx + dy * dy;

      if (dist2 < bestDist2) {
        bestDist2 = dist2;
        bestIndex = static_cast<int>(i);
      }
    }

    if (bestIndex >= 0) {
      scene->selectedEntityIndex = bestIndex;
      scene->camera.orbitTarget =
          scene->getWorldCenter(scene->entities[bestIndex]);
      scene->camera.setOrbitFromCurrent();
    }
  }

  void handleMouseButtonUp(const SDL_Event& ev,
                           std::unique_ptr<Scene>& scene) {
    if (ev.button.button == SDL_BUTTON_RIGHT && scene->orbiting) {
      scene->orbiting = false;
      SDL_SetWindowRelativeMouseMode(window, false);
    }
  }

  void handleMouseWheel(const SDL_Event& ev, std::unique_ptr<Scene>& scene) {
    if (!ImGui::GetIO().WantCaptureMouse) {
      if (!scene->orbiting) {
        syncOrbitWithCamera(*scene);
      }
      float zoomStep = 0.9f;
      if (ev.wheel.y > 0)
        scene->camera.orbitRadius *= zoomStep;
      if (ev.wheel.y < 0)
        scene->camera.orbitRadius /= zoomStep;
      scene->camera.orbitRadius = std::max(0.1f, scene->camera.orbitRadius);
      scene->camera.applyOrbit();
    }
  }

  void handleMouseMotion(const SDL_Event& ev, std::unique_ptr<Scene>& scene) {
    if (scene->orbiting) {
      float dx = static_cast<float>(ev.motion.xrel);
      float dy = static_cast<float>(ev.motion.yrel);

      const float orbitYawSpeed = 0.0035f;
      const float orbitPitchSpeed = 0.0035f;

      scene->camera.orbitAzimuth -= dx * orbitYawSpeed;
      scene->camera.orbitElevation -= dy * orbitPitchSpeed;
      scene->camera.applyOrbit();
    }
  }
};
