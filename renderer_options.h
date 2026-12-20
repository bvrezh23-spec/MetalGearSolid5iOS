// Metal renderer options Metal Gear Solid V uses on every host.
#pragma once

#include <cstdlib>
#include <string>

namespace mgs5 {

// Prebuild recorded pipelines in both modes. For unseen effects the default
// waits for an accurate draw. Background compilation may use a stand-in.
// Explicit developer options follow the saved preference.
inline constexpr bool kBackgroundByDefault = false;

inline void ConfigureShaders(bool background = kBackgroundByDefault) {
  std::string options = "--async_shader_compilation=";
  options += background ? "true" : "false";
  options += " --metal_prebuild_stored_pipelines=true";
  if (const char* given = std::getenv("REX_METAL_OPTIONS"); given && *given) {
    options += std::string(" ") + given;
  }
  setenv("REX_METAL_OPTIONS", options.c_str(), 1);
}

void SetFrameRate(int fps);  // game_fixes.cpp: 30 or 60, 0 for no limit; applied at once

}  // namespace mgs5
