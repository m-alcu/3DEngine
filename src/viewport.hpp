#pragma once

#include <SDL3/SDL.h>

// Largest rectangle with the aspect ratio of a srcW x srcH frame that fits,
// centered, in an outW x outH render output (letterbox / pillarbox).
inline SDL_FRect letterboxRect(int outW, int outH, int srcW, int srcH) {
  if (outW <= 0 || outH <= 0 || srcW <= 0 || srcH <= 0) {
    return SDL_FRect{0.0f, 0.0f, static_cast<float>(outW), static_cast<float>(outH)};
  }
  const float scale = SDL_min(static_cast<float>(outW) / srcW,
                              static_cast<float>(outH) / srcH);
  const float w = srcW * scale;
  const float h = srcH * scale;
  return SDL_FRect{(outW - w) * 0.5f, (outH - h) * 0.5f, w, h};
}
