// restuff_inparadise - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <filesystem>

#include <imgui.h>

#include <rex/filesystem.h>
#include <rex/input/input_system.h>
#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>

#include "achievements_menu.h"
#include "audio/xaudio2_audio_system.h"

class RestuffInparadiseApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<RestuffInparadiseApp>(new RestuffInparadiseApp(ctx, "restuff_inparadise",
        PPCImageConfig));
  }

  // Replace the SDK's default SDL audio backend with an XAudio2 backend.
  // The SDL driver paces the guest's audio worker thread off SDL's resampling
  // callback, whose cadence drifts when the output device isn't native
  // 48kHz/6ch -> the guest is throttled below realtime and audio slows down.
  // XAudio2 releases the pacing semaphore from OnBufferEnd (hardware clock),
  // so the guest submits at exact realtime.
  void OnPreSetup(rex::RuntimeConfig& config) override {
    config.audio_factory = [](rex::runtime::FunctionDispatcher* fd) {
      return xaudio2::XAudio2AudioSystem::Create(fd);
    };

    // The new SDK extracted Xenos GPU emulation into a runtime-loaded plugin
    // (rexgpu-xenos). This project renders through that emulated GPU rather
    // than its own renderer, so the plugin must be loaded. config.gpu_plugin is
    // pre-populated from the `gpu_plugin` cvar (CLI / restuff_inparadise.toml),
    // so only default it here when nothing set it -- the recomp then renders
    // even with no config file present. CMake stages rexgpu-xenos next to the
    // exe (see GPU_PLUGINS xenos in CMakeLists.txt).
    if (config.gpu_plugin.empty()) {
      config.gpu_plugin = "xenos";
    }
  }

  // Register the per-frame achievements input watcher (closes the overlay on
  // controller B). The ImGui drawer is live here; the input system is supplied
  // later in OnPostSetup. See achievements_menu.cpp.
  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    restuff::Achievements().AttachWatcher(drawer);
  }

  // Bridge the guest "Achievements" menu (XamShowAchievementsUI, intercepted in
  // achievements_menu.cpp) to the SDK's built-in achievements overlay: guest
  // A opens it, controller B closes it. Wired here because window(),
  // app_context() and the input system are all live after setup.
  void OnPostSetup() override {
    auto* input_sys = static_cast<rex::input::InputSystem*>(runtime()->input_system());
    restuff::Achievements().Bind(window(), &app_context(), input_sys);

    // Keep guest input "active" while our achievements overlay is open so the
    // B-watcher / left-stick reads see the real controller regardless of mouse
    // position (the SDK otherwise zeroes input reads when the mouse captures an
    // overlay). The guest itself stays locked via the input hooks in
    // achievements_menu.cpp; outside our overlay, fall back to the SDK's
    // mouse-capture gating so its own overlays behave as before.
    if (input_sys) {
      input_sys->SetActiveCallback([this]() {
        if (restuff::Achievements().ShouldSuppressGuestInput()) {
          return true;
        }
        auto* drawer = imgui_drawer();
        return !drawer || !drawer->GetIO().WantCaptureMouse;
      });
    }
  }

  // Default the game data root to the project's assets folder when
  // --game_data_root isn't passed on the command line. The SDK leaves
  // paths.game_data_root empty if no CLI arg / cvar supplied it.
  void OnConfigurePaths(rex::PathConfig& paths) override {
    if (!paths.game_data_root.empty()) {
      return;  // honor an explicit --game_data_root
    }

    // Search for an "assets" folder without hardcoding any machine path.
    // Start from the working directory and the executable's folder, then walk
    // up the parent directories of each so the exe finds assets whether it's
    // launched from the project root, out/build/<preset>, or Visual Studio.
    std::error_code ec;
    for (std::filesystem::path base :
         {std::filesystem::current_path(ec), rex::filesystem::GetExecutableFolder()}) {
      for (; !base.empty(); base = base.parent_path()) {
        std::filesystem::path candidate = base / "assets";
        if (std::filesystem::exists(candidate / "default.xex")) {
          paths.game_data_root = candidate;
          return;
        }
        if (base == base.parent_path()) {
          break;  // reached the filesystem root
        }
      }
    }
  }

  // Override other virtual hooks for customization:
  // void OnPostInitLogging() override {}
  // void OnPreSetup(rex::RuntimeConfig& config) override {}
  // void OnLoadXexImage(std::string& xex_image) override {}
  // void OnPostSetup() override {}
  // void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {}
  // void OnShutdown() override {}
};
