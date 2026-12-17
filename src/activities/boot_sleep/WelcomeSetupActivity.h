#pragma once

#include <cstdint>

#include "activities/Activity.h"
#include "util/ButtonNavigator.h"

class WelcomeSetupActivity final : public Activity {
 public:
  enum class Step : uint8_t { Welcome = 0, Language = 1, Clock = 2, Basics = 3 };

  explicit WelcomeSetupActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, Step initialStep = Step::Welcome)
      : Activity("WelcomeSetup", renderer, mappedInput), _step(initialStep) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return true; }

 private:
  ButtonNavigator _nav;
  Step _step = Step::Welcome;
  int _selected = 0;
  int _cityIndex = 0;
  bool _needsCleanRefresh = true;
  bool _clockJustSynced = false;

  // Inline offline Date/Time editor state (Step::Clock)
  bool _editingDateTime = false;
  int _editField = 0;  // 0=day, 1=month, 2=year, 3=hour, 4=minute
  int _editDay = 17;
  int _editMonth = 12;
  int _editYear = 2026;
  int _editHour = 8;
  int _editMinute = 0;

  bool isVi() const;
  int stepRowCount() const;
  void switchStep(Step next, int defaultSel = 0);
  void syncOled() const;
  void loadCurrentCityIndex();
  void applyCitySelection(int cityIdx);
  void beginManualClockEdit();
  void adjustClockField(int delta);
  void commitManualClock();
  void completeSetup();

  void handleConfirm();
  void handleBack();

  void drawShell(int x, int w, int H) const;
  void drawRow(int y, int x, int w, int h, const char* label, const char* value, bool selected,
               bool emphasized = false) const;
  void drawSpinBox(int x, int y, int w, int h, const char* text, const char* caption, bool active) const;

  void renderWelcome(int x, int w, int topY, int bottomY) const;
  void renderLanguage(int x, int w, int topY, int bottomY) const;
  void renderClock(int x, int w, int topY, int bottomY) const;
  void renderBasics(int x, int w, int topY, int bottomY) const;
};
