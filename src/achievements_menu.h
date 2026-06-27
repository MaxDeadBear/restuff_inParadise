// restuff_inparadise - bridge the guest "Achievements" menu to the SDK overlay.
//
// The game's Achievements menu (A to select) opens the SDK achievements overlay;
// the player closes it with B, like backing out of a menu. All overlay toggling
// routes through the SDK's `bind_achievements` keybind (default F7) -- ReXApp
// owns the overlay privately -- so this keeps a shadow of the open state to make
// A = open-only and B = close-only.
#pragma once

#include <atomic>
#include <memory>

namespace rex {
namespace ui {
class ImGuiDrawer;
class Window;
class WindowedAppContext;
}  // namespace ui
namespace input {
class InputSystem;
}  // namespace input
}  // namespace rex

namespace restuff {

class AchievementsInputWatcher;  // per-frame B poller, defined in the .cpp

class AchievementsMenu {
 public:
  AchievementsMenu();
  ~AchievementsMenu();

  // Provide live UI objects. Call once setup completes (window/context from
  // OnPostSetup); the input system is polled for the controller close button.
  void Bind(rex::ui::Window* window, rex::ui::WindowedAppContext* context,
            rex::input::InputSystem* input_system);

  // Register the per-frame input watcher with the ImGui drawer (OnCreateDialogs).
  void AttachWatcher(rex::ui::ImGuiDrawer* drawer);

  // From the guest XamShowAchievementsUI hook (guest thread): open the overlay.
  void OpenFromGuest();

  // From the watcher each UI frame: close the overlay when B is pressed.
  void PollForClose();

  // Left-stick Y in [-1, 1] (up positive) while the overlay is open, else 0.
  // Used to scroll the achievement list with the controller.
  float LeftStickY();

  // True while our achievements overlay is up (drives scrolling / scroll-read).
  bool IsOverlayOpen() const { return open_.load(); }

  // True while the guest's controller input must be locked: the overlay is open,
  // OR we are still swallowing the B press that closed it (until B is released)
  // so it doesn't leak through and back the game's menu out.
  bool ShouldSuppressGuestInput() const { return open_.load() || lock_until_b_release_.load(); }

 private:
  void ToggleOverlayBindOnUIThread();

  rex::ui::Window* window_ = nullptr;
  rex::ui::WindowedAppContext* context_ = nullptr;
  rex::input::InputSystem* input_ = nullptr;
  std::unique_ptr<AchievementsInputWatcher> watcher_;
  std::atomic<bool> open_{false};
  std::atomic<bool> lock_until_b_release_{false};
  bool prev_b_down_ = false;
};

// Process-wide instance shared between the guest hook and the app.
AchievementsMenu& Achievements();

}  // namespace restuff
