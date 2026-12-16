#pragma once

#include <cstdint>

#include "components/OptionPopup.h"

class GfxRenderer;
class HalDisplay;
class MappedInputManager;

// Modal power-action overlay opened by long-pressing the hardware power button.
// Runs directly from the main loop so it works uniformly from any activity
// without modifying every screen's input handler.
class PowerMenu {
 public:
  enum class Action : uint8_t {
    None = 0,
    Sleep,
    Restart,
    PowerOff,
  };

  bool isOpen() const { return openState; }

  // Opens the modal menu, replacing any prior pending action.
  void open();

  // Dismisses the menu without running an action.
  void closeWithoutAction();

  // Returns and clears any action chosen by the user.
  Action consumeAction();

  // Processes input while open; returns true while modal owns input/display.
  // Sets `outClosed` when the user dismissed/cancelled or picked an action.
  bool handleInput(MappedInputManager& input, bool& outClosed);

  // Syncs the currently highlighted option to the secondary OLED when changed.
  void syncOledFocus() const;

  // Renders pending popup updates onto `renderer` under RenderLock.
  void renderIfNeeded(GfxRenderer& renderer, HalDisplay& display, const MappedInputManager& input);

 private:
  OptionPopup popup;
  Action pendingAction = Action::None;
  bool openState = false;
  bool needsRender = false;
  mutable int lastSyncedIndex = -1;
};
