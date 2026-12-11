#pragma once

#include <render3d/scene.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>


using namespace render3d;

struct AppState {
    std::unique_ptr<Scene> scene;
    std::map<int, bool> keys;
    bool closedWindow = false;
    int currentSceneIndex = 0;
    // Background picked by the user in the UI. When unset, each scene keeps
    // the background its YAML file defines.
    std::optional<BackgroundType> backgroundOverride;
    // Message from the last scene load that failed (shown in the UI).
    std::string sceneLoadError;
    uint64_t lastFrameTicksNs = 0;
};
