#include "PowerMenu.h"

#include <HalDisplay.h>
#include <I18n.h>

#include "CrossPointSettings.h"
#include "GfxRenderer.h"
#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"
#include "util/OledStatusController.h"

namespace {
constexpr int kOptionSleep = 0;
constexpr int kOptionRestart = 1;
constexpr int kOptionPowerOff = 2;
constexpr int kOptionCancel = 3;
constexpr int kOptionCount = 4;
}  // namespace

void PowerMenu::open() {
  static constexpr StrId kOptionIds[kOptionCount] = {
      StrId::STR_POWER_ACTION_SLEEP,
      StrId::STR_POWER_ACTION_RESTART,
      StrId::STR_POWER_ACTION_POWER_OFF,
      StrId::STR_CANCEL,
  };
  pendingAction = Action::None;
  openState = true;
  needsRender = true;
  lastSyncedIndex = -1;

  popup.show(StrId::STR_POWER_MENU_TITLE, kOptionIds, kOptionCount, kOptionSleep, [this](const int index) {
    switch (index) {
      case kOptionSleep:
        pendingAction = Action::Sleep;
        break;
      case kOptionRestart:
        pendingAction = Action::Restart;
        break;
      case kOptionPowerOff:
        pendingAction = Action::PowerOff;
        break;
      case kOptionCancel:
      default:
        pendingAction = Action::None;
        break;
    }
    openState = false;
    needsRender = false;
  });

  syncOledFocus();
}

void PowerMenu::closeWithoutAction() {
  if (!openState && !popup.isActive()) return;
  popup.dismiss();
  pendingAction = Action::None;
  openState = false;
  needsRender = false;
  lastSyncedIndex = -1;
  oledController.clearOverlayFocus();
}

PowerMenu::Action PowerMenu::consumeAction() {
  const Action act = pendingAction;
  pendingAction = Action::None;
  return act;
}

bool PowerMenu::handleInput(MappedInputManager& input, bool& outClosed) {
  outClosed = false;
  if (!openState) return false;

  if (input.powerSleepClick() || input.wasPowerSingleClick()) {
    closeWithoutAction();
    outClosed = true;
    return true;
  }

  popup.handleInput(input, [this]() { needsRender = true; });
  if (!popup.isActive()) {
    openState = false;
    needsRender = false;
    lastSyncedIndex = -1;
    outClosed = true;
    if (pendingAction == Action::None) {
      oledController.clearOverlayFocus();
    }
    return true;
  }

  syncOledFocus();
  return true;
}

void PowerMenu::syncOledFocus() const {
  if (!openState || !popup.isActive()) return;
  const int idx = popup.selected();
  if (idx == lastSyncedIndex || idx < 0 || idx >= kOptionCount) return;
  lastSyncedIndex = idx;
  oledController.setOverlayFocus("NGUỒN", popup.optionLabel(idx), static_cast<uint8_t>(idx), kOptionCount);
}

void PowerMenu::renderIfNeeded(GfxRenderer& renderer, HalDisplay& display, const MappedInputManager& input) {
  if (!openState || !needsRender || !popup.isActive()) return;
  needsRender = false;

  RenderLock lock;
  display.setInverted(SETTINGS.screenInverted != 0);
  display.setFlipped180(SETTINGS.screenFlip180 != 0);
  popup.processRender(renderer, input);
}
