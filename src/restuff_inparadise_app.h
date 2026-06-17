// restuff_inparadise - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <filesystem>

#include <rex/filesystem.h>
#include <rex/rex_app.h>
#include <rex/runtime.h>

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
