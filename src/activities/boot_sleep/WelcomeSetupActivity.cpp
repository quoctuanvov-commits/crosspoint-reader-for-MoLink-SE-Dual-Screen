#include "WelcomeSetupActivity.h"

#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalDisplay.h>
#include <HalPowerManager.h>
#include <I18n.h>
#include <Memory.h>
#include <TrustedTime.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "activities/settings/ClockSyncActivity.h"
#include "activities/settings/LanguageSelectActivity.h"
#include "activities/settings/TimezonePickerActivity.h"
#include "components/UITheme.h"
#include "components/themes/BaseTheme.h"
#include "fontIds.h"
#include "images/Logo120.h"
#include "util/DashboardData.h"
#include "util/LunarCalendar.h"
#include "util/OledStatusController.h"
#include "util/Timezones.h"

namespace {

struct CityPreset {
  const char* name;
  double lat;
  double lon;
};

constexpr CityPreset kCityPresets[] = {
    {"Hà Nội", 21.0285, 105.8542},
    {"TP. Hồ Chí Minh", 10.8231, 106.6297},
    {"Đà Nẵng", 16.0544, 108.2022},
};
constexpr int kCityCount = static_cast<int>(sizeof(kCityPresets) / sizeof(kCityPresets[0]));

constexpr uint8_t kSleepOptions[] = {5, 10, 15, 30, CrossPointSettings::SLEEP_TIMEOUT_NEVER_MINUTES};
constexpr int kSleepOptionCount = static_cast<int>(sizeof(kSleepOptions) / sizeof(kSleepOptions[0]));

int daysInMonth(const int year, const int month) {
  static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) return 30;
  if (month == 2) {
    const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    return leap ? 29 : 28;
  }
  return kDays[month - 1];
}

int wrapRange(int val, int minVal, int maxVal) {
  const int span = maxVal - minVal + 1;
  return minVal + (((val - minVal) % span + span) % span);
}

}  // namespace

bool WelcomeSetupActivity::isVi() const { return I18N.getLanguage() == Language::VI; }

int WelcomeSetupActivity::stepRowCount() const {
  switch (_step) {
    case Step::Welcome:
      return 2;
    case Step::Language:
      return 4;
    case Step::Clock:
      return 5;
    case Step::Basics:
      return 6;
  }
  return 2;
}

void WelcomeSetupActivity::onEnter() {
  Activity::onEnter();
  loadCurrentCityIndex();
  _needsCleanRefresh = true;
  syncOled();
  requestUpdate();
}

void WelcomeSetupActivity::onExit() {
  Activity::onExit();
  oledController.clearMenuPreview();
}

void WelcomeSetupActivity::switchStep(const Step next, const int defaultSel) {
  _step = next;
  _selected = defaultSel;
  _editingDateTime = false;
  _needsCleanRefresh = true;
  syncOled();
  requestUpdate();
}

void WelcomeSetupActivity::syncOled() const {
  const bool vi = isVi();
  const char* hdr = vi ? "CHÀO MỪNG" : "SETUP";
  const char* detail = "MoLink SE v0.2";
  switch (_step) {
    case Step::Welcome:
      detail = vi ? "Chào mừng · Việt Nam" : "Welcome · MoLink SE";
      break;
    case Step::Language:
      detail = vi ? "Chọn ngôn ngữ" : "Select Language";
      break;
    case Step::Clock:
      detail = _editingDateTime ? (vi ? "Chỉnh ngày & giờ" : "Set Date & Time")
                                : (vi ? "Múi giờ & Giờ" : "Timezone & Clock");
      break;
    case Step::Basics:
      detail = vi ? "Thiết lập cơ bản" : "Basic Settings";
      break;
  }
  oledController.setMenuPreview(hdr, detail, static_cast<uint8_t>(_step), 4, "v0.2");
}

void WelcomeSetupActivity::loadCurrentCityIndex() {
  const auto cfg = dashboardData::loadConfig(false);
  _cityIndex = 0;
  for (int i = 0; i < kCityCount; ++i) {
    if (cfg.city == kCityPresets[i].name) {
      _cityIndex = i;
      return;
    }
  }
}

void WelcomeSetupActivity::applyCitySelection(const int cityIdx) {
  _cityIndex = (cityIdx % kCityCount + kCityCount) % kCityCount;
  dashboardData::setCityConfig(kCityPresets[_cityIndex].name, kCityPresets[_cityIndex].lat,
                               kCityPresets[_cityIndex].lon);
}

void WelcomeSetupActivity::beginManualClockEdit() {
  struct tm localTm {};
  if (halClock.localTime(localTm) && (localTm.tm_year + 1900) >= 2024) {
    _editDay = localTm.tm_mday;
    _editMonth = localTm.tm_mon + 1;
    _editYear = std::clamp(localTm.tm_year + 1900, 2024, 2035);
    _editHour = localTm.tm_hour;
    _editMinute = localTm.tm_min;
  } else {
    _editDay = 17;
    _editMonth = 12;
    _editYear = 2026;
    _editHour = 8;
    _editMinute = 0;
  }
  _editField = 0;
  _editingDateTime = true;
  _clockJustSynced = false;
  syncOled();
  requestUpdate();
}

void WelcomeSetupActivity::adjustClockField(const int delta) {
  switch (_editField) {
    case 0:
      _editDay = wrapRange(_editDay + delta, 1, daysInMonth(_editYear, _editMonth));
      break;
    case 1:
      _editMonth = wrapRange(_editMonth + delta, 1, 12);
      _editDay = std::min(_editDay, daysInMonth(_editYear, _editMonth));
      break;
    case 2:
      _editYear = wrapRange(_editYear + delta, 2024, 2035);
      _editDay = std::min(_editDay, daysInMonth(_editYear, _editMonth));
      break;
    case 3:
      _editHour = wrapRange(_editHour + delta, 0, 23);
      break;
    case 4:
      _editMinute = wrapRange(_editMinute + delta, 0, 59);
      break;
    default:
      break;
  }
  requestUpdate();
}

void WelcomeSetupActivity::commitManualClock() {
  timezones::applyToClock();
  struct tm tmLocal {};
  tmLocal.tm_year = _editYear - 1900;
  tmLocal.tm_mon = _editMonth - 1;
  tmLocal.tm_mday = _editDay;
  tmLocal.tm_hour = _editHour;
  tmLocal.tm_min = _editMinute;
  tmLocal.tm_sec = 0;
  tmLocal.tm_isdst = -1;
  const time_t epoch = mktime(&tmLocal);
  if (epoch > 0) {
    halClock.setUtcEpoch(epoch);
    trustedtime::adopt(static_cast<int64_t>(epoch));
    SETTINGS.clockHasBeenSynced = 1;
    SETTINGS.saveToFile();
    _clockJustSynced = true;
  }
  _editingDateTime = false;
  syncOled();
  requestUpdate();
}

void WelcomeSetupActivity::completeSetup() {
  SETTINGS.molinkWelcomeV1 = 1;
  SETTINGS.molinkSleepGalleryV2 = 1;
  SETTINGS.molinkPwrHomeV2 = 1;
  SETTINGS.saveToFile();
  UITheme::getInstance().reload();
  oledController.clearMenuPreview();
  finish();
}

void WelcomeSetupActivity::handleConfirm() {
  if (_step == Step::Clock && _editingDateTime) {
    if (_editField < 4) {
      ++_editField;
      requestUpdate();
    } else {
      commitManualClock();
    }
    return;
  }

  switch (_step) {
    case Step::Welcome:
      if (_selected == 0) {
        switchStep(Step::Language, 0);
      } else {
        completeSetup();
      }
      break;

    case Step::Language:
      if (_selected == 0) {
        I18N.setLanguage(Language::VI);
        SETTINGS.language = static_cast<uint8_t>(Language::VI);
        SETTINGS.saveToFile();
        switchStep(Step::Clock, 0);
      } else if (_selected == 1) {
        I18N.setLanguage(Language::EN);
        SETTINGS.language = static_cast<uint8_t>(Language::EN);
        SETTINGS.saveToFile();
        switchStep(Step::Clock, 0);
      } else if (_selected == 2) {
        if (auto act = makeUniqueNoThrow<LanguageSelectActivity>(renderer, mappedInput)) {
          startActivityForResult(std::move(act), [this](const ActivityResult&) {
            _selected = 3;
            _needsCleanRefresh = true;
            syncOled();
            requestUpdate();
          });
        }
      } else {
        switchStep(Step::Clock, 0);
      }
      break;

    case Step::Clock:
      if (_selected == 0) {
        if (auto act = makeUniqueNoThrow<TimezonePickerActivity>(renderer, mappedInput)) {
          startActivityForResult(std::move(act), [this](const ActivityResult&) {
            _needsCleanRefresh = true;
            syncOled();
            requestUpdate();
          });
        }
      } else if (_selected == 1) {
        beginManualClockEdit();
      } else if (_selected == 2) {
        if (auto act = makeUniqueNoThrow<ClockSyncActivity>(renderer, mappedInput, /*returnToWelcome=*/true)) {
          startActivityForResult(std::move(act), [this](const ActivityResult&) {
            _clockJustSynced = (SETTINGS.clockHasBeenSynced != 0);
            _needsCleanRefresh = true;
            syncOled();
            requestUpdate();
          });
        }
      } else if (_selected == 3) {
        SETTINGS.clockFormat = (SETTINGS.clockFormat + 1) % 2;
        SETTINGS.saveToFile();
        requestUpdate();
      } else {
        switchStep(Step::Basics, 0);
      }
      break;

    case Step::Basics:
      if (_selected == 0) {
        if (SETTINGS.uiTheme == CrossPointSettings::DASHBOARD) {
          SETTINGS.uiTheme = CrossPointSettings::CLASSIC;
        } else if (SETTINGS.uiTheme == CrossPointSettings::CLASSIC) {
          SETTINGS.uiTheme = CrossPointSettings::LYRA;
        } else {
          SETTINGS.uiTheme = CrossPointSettings::DASHBOARD;
        }
        SETTINGS.saveToFile();
        requestUpdate();
      } else if (_selected == 1) {
        applyCitySelection(_cityIndex + 1);
        requestUpdate();
      } else if (_selected == 2) {
        int curIdx = 1;
        for (int i = 0; i < kSleepOptionCount; ++i) {
          if (SETTINGS.sleepTimeoutMinutes == kSleepOptions[i]) {
            curIdx = i;
            break;
          }
        }
        SETTINGS.sleepTimeoutMinutes = kSleepOptions[(curIdx + 1) % kSleepOptionCount];
        SETTINGS.saveToFile();
        requestUpdate();
      } else if (_selected == 3) {
        SETTINGS.autoFlip180 = SETTINGS.autoFlip180 ? 0 : 1;
        SETTINGS.saveToFile();
        requestUpdate();
      } else if (_selected == 4) {
        SETTINGS.oledMode = (SETTINGS.oledMode + 1) % CrossPointSettings::OLED_MODE_COUNT;
        SETTINGS.saveToFile();
        requestUpdate();
      } else {
        completeSetup();
      }
      break;
  }
}

void WelcomeSetupActivity::handleBack() {
  if (_step == Step::Clock && _editingDateTime) {
    if (_editField > 0) {
      --_editField;
      requestUpdate();
    } else {
      _editingDateTime = false;
      syncOled();
      requestUpdate();
    }
    return;
  }

  switch (_step) {
    case Step::Welcome:
      break;
    case Step::Language:
      switchStep(Step::Welcome, 0);
      break;
    case Step::Clock:
      switchStep(Step::Language, 0);
      break;
    case Step::Basics:
      switchStep(Step::Clock, 0);
      break;
  }
}

void WelcomeSetupActivity::loop() {
  _nav.onPrevious([this]() {
    if (_step == Step::Clock && _editingDateTime) {
      adjustClockField(+1);
      return;
    }
    const int cnt = stepRowCount();
    _selected = ButtonNavigator::previousIndex(_selected, cnt);
    requestUpdate();
  });

  _nav.onNext([this]() {
    if (_step == Step::Clock && _editingDateTime) {
      adjustClockField(-1);
      return;
    }
    const int cnt = stepRowCount();
    _selected = ButtonNavigator::nextIndex(_selected, cnt);
    requestUpdate();
  });

  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    handleConfirm();
    return;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    handleBack();
    return;
  }
}

void WelcomeSetupActivity::drawShell(const int x, const int w, const int H) const {
  const bool vi = isVi();
  const int topY = 14;
  renderer.drawText(UI_10_FONT_ID, x, topY, "MoLink SE Dual Screen", true, EpdFontFamily::BOLD);

  char badge[32];
  snprintf(badge, sizeof(badge), "v0.2 · %d/4", static_cast<int>(_step) + 1);
  const int bw = renderer.getTextWidth(SMALL_FONT_ID, badge);
  const uint16_t pct = powerManager.getBatteryPercentage();
  char pctStr[10];
  snprintf(pctStr, sizeof(pctStr), "%u%%", pct);
  const int pw = renderer.getTextWidth(SMALL_FONT_ID, pctStr);

  const int rightEdge = x + w;
  renderer.drawText(SMALL_FONT_ID, rightEdge - pw, topY + 3, pctStr, true);
  renderer.drawText(SMALL_FONT_ID, rightEdge - pw - 14 - bw, topY + 3, badge, true);

  const int hdrLineY = topY + renderer.getLineHeight(UI_10_FONT_ID) + 8;
  renderer.drawLine(x, hdrLineY, x + w, hdrLineY, true);

  const int footLineY = H - 46;
  renderer.drawLine(x, footLineY, x + w, footLineY, true);

  const char* hint = nullptr;
  if (_step == Step::Clock && _editingDateTime) {
    hint = vi ? "▲/▼ Đổi số   ·   Giữa: Tiếp/Lưu   ·   Giữa×2: Hủy"
              : "Up/Down: Adjust   ·   Mid: Next/Save   ·   Mid×2: Cancel";
  } else if (_step == Step::Welcome) {
    hint = vi ? "▲/▼ Chọn   ·   Giữa: Xác nhận" : "Up/Down: Move   ·   Mid: Select";
  } else {
    hint = vi ? "▲/▼ Chọn   ·   Giữa: Xác nhận   ·   Giữa×2: Quay lại"
              : "Up/Down: Move   ·   Mid: Select   ·   Mid×2: Back";
  }
  const std::string truncHint = renderer.truncatedText(SMALL_FONT_ID, hint, w);
  const int hw = renderer.getTextWidth(SMALL_FONT_ID, truncHint.c_str());
  renderer.drawText(SMALL_FONT_ID, x + (w - hw) / 2, footLineY + 10, truncHint.c_str(), true);
}

void WelcomeSetupActivity::drawRow(const int y, const int x, const int w, const int h, const char* label,
                                   const char* value, const bool selected, const bool emphasized) const {
  if (selected) {
    renderer.fillRoundedRect(x, y, w, h, 8, Color::Black);
  } else {
    renderer.drawRoundedRect(x, y, w, h, emphasized ? 2 : 1, 8, true);
  }

  const bool textBlack = !selected;
  const int lblFont = UI_10_FONT_ID;
  const int valFont = SMALL_FONT_ID;
  const int lblStyle = (selected || emphasized) ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  const int lblY = y + (h - renderer.getLineHeight(lblFont)) / 2;
  const int valY = y + (h - renderer.getLineHeight(valFont)) / 2;

  int reservedRight = 14;
  if (value && value[0] != '\0') {
    const std::string valTrunc = renderer.truncatedText(valFont, value, w / 2 - 12);
    const int vw = renderer.getTextWidth(valFont, valTrunc.c_str());
    renderer.drawText(valFont, x + w - 14 - vw, valY, valTrunc.c_str(), textBlack);
    reservedRight = vw + 26;
  }

  const int maxLblW = std::max(40, w - 14 - reservedRight);
  const std::string lblTrunc =
      renderer.truncatedText(lblFont, label ? label : "", maxLblW, static_cast<EpdFontFamily::Style>(lblStyle));
  renderer.drawText(lblFont, x + 14, lblY, lblTrunc.c_str(), textBlack, static_cast<EpdFontFamily::Style>(lblStyle));
}

void WelcomeSetupActivity::drawSpinBox(const int x, const int y, const int w, const int h, const char* text,
                                       const char* caption, const bool active) const {
  if (active) {
    renderer.fillRoundedRect(x, y, w, h, 8, Color::Black);
  } else {
    renderer.drawRoundedRect(x, y, w, h, 1, 8, true);
  }
  const int tw = renderer.getTextWidth(UI_12_FONT_ID, text, EpdFontFamily::BOLD);
  const int ty = y + (h - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
  renderer.drawText(UI_12_FONT_ID, x + (w - tw) / 2, ty, text, !active, EpdFontFamily::BOLD);

  const int cw = renderer.getTextWidth(SMALL_FONT_ID, caption);
  renderer.drawText(SMALL_FONT_ID, x + (w - cw) / 2, y + h + 4, caption, true);
}

void WelcomeSetupActivity::renderWelcome(const int x, const int w, const int topY, const int bottomY) const {
  int y = topY + 6;
  renderer.drawImage(Logo120, x + (w - 120) / 2, y, 120, 120);
  y += 134;

  const char* headline = "Chào mừng đến với MoLink SE!";
  const auto headLines = renderer.wrappedText(UI_12_FONT_ID, headline, w, 2, EpdFontFamily::BOLD);
  const int headLh = renderer.getLineHeight(UI_12_FONT_ID);
  for (const auto& line : headLines) {
    const int lw = renderer.getTextWidth(UI_12_FONT_ID, line.c_str(), EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, x + (w - lw) / 2, y, line.c_str(), true, EpdFontFamily::BOLD);
    y += headLh + 2;
  }
  y += 10;

  const char* viMsg =
      "Đây là bản ROM được cook từ CrossPoint Reader bởi một người Việt Nam yêu chiếc máy MoLink SE Dual Screen.";
  const char* viSub =
      "Miễn phí & mã nguồn mở — tối ưu OLED phụ, Dashboard lịch âm/thời tiết, tự xoay 180° đổi tay và hỗ trợ font thẻ nhớ.";
  const char* enMsg =
      "An open-source CrossPoint ROM crafted with passion from Vietnam for MoLink SE Dual Screen.";

  const int cardPad = 14;
  const int textW = w - 2 * cardPad;
  const auto viLines = renderer.wrappedText(UI_10_FONT_ID, viMsg, textW, 4, EpdFontFamily::REGULAR);
  const auto subLines = renderer.wrappedText(SMALL_FONT_ID, viSub, textW, 4, EpdFontFamily::REGULAR);
  const auto enLines = renderer.wrappedText(SMALL_FONT_ID, enMsg, textW, 3, EpdFontFamily::REGULAR);

  const int uiLh = renderer.getLineHeight(UI_10_FONT_ID);
  const int smLh = renderer.getLineHeight(SMALL_FONT_ID);
  const int cardH = cardPad * 2 + static_cast<int>(viLines.size()) * (uiLh + 2) + 8 +
                    static_cast<int>(subLines.size()) * (smLh + 2) + 18 +
                    static_cast<int>(enLines.size()) * (smLh + 2);

  renderer.drawRoundedRect(x, y, w, cardH, 1, 10, true);
  int cy = y + cardPad;
  for (const auto& line : viLines) {
    renderer.drawText(UI_10_FONT_ID, x + cardPad, cy, line.c_str(), true);
    cy += uiLh + 2;
  }
  cy += 6;
  for (const auto& line : subLines) {
    renderer.drawText(SMALL_FONT_ID, x + cardPad, cy, line.c_str(), true);
    cy += smLh + 2;
  }
  cy += 6;
  renderer.drawLine(x + cardPad, cy, x + w - cardPad, cy, true);
  cy += 10;
  for (const auto& line : enLines) {
    renderer.drawText(SMALL_FONT_ID, x + cardPad, cy, line.c_str(), true);
    cy += smLh + 2;
  }

  constexpr int rowH = 50;
  constexpr int rowGap = 12;
  const int btnY = std::max(y + cardH + 14, bottomY - (2 * rowH + rowGap) - 8);
  drawRow(btnY, x, w, rowH, "Bắt đầu thiết lập / Start Setup", "→", _selected == 0, true);
  drawRow(btnY + rowH + rowGap, x, w, rowH, "Bỏ qua (Dùng mặc định) / Skip", "", _selected == 1);
}

void WelcomeSetupActivity::renderLanguage(const int x, const int w, const int topY, const int) const {
  const bool vi = isVi();
  int y = topY + 12;
  const char* heading = vi ? "Chọn ngôn ngữ hiển thị" : "Select Display Language";
  renderer.drawText(UI_12_FONT_ID, x, y, heading, true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(UI_12_FONT_ID) + 8;

  const char* desc =
      vi ? "Font hệ thống đã hỗ trợ sẵn tiếng Việt và quốc tế. Có thể chép thêm font riêng vào /fonts/ trên thẻ nhớ."
         : "Built-in Noto Sans & Ubuntu support Vietnamese and Latin scripts. Add extra fonts under /fonts/ on SD.";
  const int smLh = renderer.getLineHeight(SMALL_FONT_ID);
  for (const auto& line : renderer.wrappedText(SMALL_FONT_ID, desc, w, 4)) {
    renderer.drawText(SMALL_FONT_ID, x, y, line.c_str(), true);
    y += smLh + 2;
  }
  y += 22;

  const Language activeLang = I18N.getLanguage();
  const char* curLangName = I18N.getLanguageName(activeLang);
  constexpr int rowH = 54;
  constexpr int gap = 14;

  drawRow(y, x, w, rowH, "Tiếng Việt", activeLang == Language::VI ? "Đang chọn" : "Khuyên dùng", _selected == 0);
  y += rowH + gap;
  drawRow(y, x, w, rowH, "English", activeLang == Language::EN ? "Selected" : "", _selected == 1);
  y += rowH + gap;
  drawRow(y, x, w, rowH, vi ? "Ngôn ngữ khác (35 ngôn ngữ)..." : "Other Languages (35 total)...", curLangName,
          _selected == 2);
  y += rowH + gap;
  drawRow(y, x, w, rowH, vi ? "Tiếp tục" : "Continue", "→", _selected == 3, true);
}

void WelcomeSetupActivity::renderClock(const int x, const int w, const int topY, const int) const {
  const bool vi = isVi();
  int y = topY + 10;
  renderer.drawText(UI_12_FONT_ID, x, y, vi ? "Múi giờ & Ngày giờ" : "Timezone & Clock", true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(UI_12_FONT_ID) + 12;

  // Live Clock Preview Card
  constexpr int cardH = 124;
  renderer.drawRoundedRect(x, y, w, cardH, 1, 10, true);

  struct tm localTm {};
  const bool hasRtc = halClock.localTime(localTm) && (localTm.tm_year + 1900) >= 2024;
  char timeLine[32];
  char dateLine[64];
  if (hasRtc) {
    if (SETTINGS.clockFormat == 1) {
      const bool pm = localTm.tm_hour >= 12;
      int h12 = localTm.tm_hour % 12;
      if (h12 == 0) h12 = 12;
      snprintf(timeLine, sizeof(timeLine), "%d:%02d %s", h12, localTm.tm_min, pm ? "PM" : "AM");
    } else {
      snprintf(timeLine, sizeof(timeLine), "%02d:%02d", localTm.tm_hour, localTm.tm_min);
    }
    const auto lun = lunarCalendar::solarToLunar(localTm.tm_mday, localTm.tm_mon + 1, localTm.tm_year + 1900);
    snprintf(dateLine, sizeof(dateLine), "%02d/%02d/%04d  ·  %s %02d/%02d", localTm.tm_mday, localTm.tm_mon + 1,
             localTm.tm_year + 1900, vi ? "Âm" : "Lunar", lun.day, lun.month);
  } else {
    snprintf(timeLine, sizeof(timeLine), "--:--");
    snprintf(dateLine, sizeof(dateLine), "%s", vi ? "Chưa đặt ngày giờ" : "Clock not set yet");
  }

  const uint8_t tzIdx = timezones::activeIndex();
  char tzOffset[16];
  timezones::formatOffset(tzIdx, tzOffset, sizeof(tzOffset));
  char tzLine[96];
  snprintf(tzLine, sizeof(tzLine), "%s (%s)", timezones::table()[tzIdx].name, tzOffset);

  int cy = y + 14;
  const int tw = renderer.getTextWidth(UI_12_FONT_ID, timeLine, EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, x + (w - tw) / 2, cy, timeLine, true, EpdFontFamily::BOLD);
  cy += renderer.getLineHeight(UI_12_FONT_ID) + 8;

  const int dw = renderer.getTextWidth(UI_10_FONT_ID, dateLine);
  renderer.drawText(UI_10_FONT_ID, x + (w - dw) / 2, cy, dateLine, true);
  cy += renderer.getLineHeight(UI_10_FONT_ID) + 6;

  const std::string tzTrunc = renderer.truncatedText(SMALL_FONT_ID, tzLine, w - 24);
  const int tzw = renderer.getTextWidth(SMALL_FONT_ID, tzTrunc.c_str());
  renderer.drawText(SMALL_FONT_ID, x + (w - tzw) / 2, cy, tzTrunc.c_str(), true);

  y += cardH + 20;

  if (_editingDateTime) {
    const char* editHint =
        vi ? "Dùng ▲/▼ để chỉnh từng ô, nhấn nút Giữa để sang ô kế tiếp & lưu:" : "Adjust each box, Mid to advance & save:";
    const int smLh = renderer.getLineHeight(SMALL_FONT_ID);
    for (const auto& line : renderer.wrappedText(SMALL_FONT_ID, editHint, w, 2)) {
      renderer.drawText(SMALL_FONT_ID, x, y, line.c_str(), true);
      y += smLh + 2;
    }
    y += 18;

    char dBuf[8], mBuf[8], yBuf[8], hBuf[8], minBuf[8];
    snprintf(dBuf, sizeof(dBuf), "%02d", _editDay);
    snprintf(mBuf, sizeof(mBuf), "%02d", _editMonth);
    snprintf(yBuf, sizeof(yBuf), "%04d", _editYear);
    snprintf(hBuf, sizeof(hBuf), "%02d", _editHour);
    snprintf(minBuf, sizeof(minBuf), "%02d", _editMinute);

    constexpr int boxH = 56;
    constexpr int gap = 16;
    const int dayW = 104;
    const int monW = 104;
    const int yrW = 136;
    const int dateTotalW = dayW + monW + yrW + 2 * gap;
    const int dateStartX = x + (w - dateTotalW) / 2;

    drawSpinBox(dateStartX, y, dayW, boxH, dBuf, vi ? "Ngày" : "Day", _editField == 0);
    drawSpinBox(dateStartX + dayW + gap, y, monW, boxH, mBuf, vi ? "Tháng" : "Month", _editField == 1);
    drawSpinBox(dateStartX + dayW + monW + 2 * gap, y, yrW, boxH, yBuf, vi ? "Năm" : "Year", _editField == 2);

    y += boxH + 34;
    const int hmW = 118;
    const int hmTotalW = 2 * hmW + gap;
    const int hmStartX = x + (w - hmTotalW) / 2;
    drawSpinBox(hmStartX, y, hmW, boxH, hBuf, vi ? "Giờ" : "Hour", _editField == 3);
    drawSpinBox(hmStartX + hmW + gap, y, hmW, boxH, minBuf, vi ? "Phút (Lưu)" : "Min (Save)", _editField == 4);
    return;
  }

  constexpr int rowH = 50;
  constexpr int gap = 12;
  drawRow(y, x, w, rowH, vi ? "Múi giờ" : "Timezone", timezones::table()[tzIdx].name, _selected == 0);
  y += rowH + gap;

  char manualVal[24];
  if (hasRtc) {
    snprintf(manualVal, sizeof(manualVal), "%02d:%02d %02d/%02d", localTm.tm_hour, localTm.tm_min, localTm.tm_mday,
             localTm.tm_mon + 1);
  } else {
    snprintf(manualVal, sizeof(manualVal), "%s", vi ? "Chỉnh..." : "Set...");
  }
  drawRow(y, x, w, rowH, vi ? "Chỉnh ngày & giờ thủ công" : "Set Date & Time", manualVal, _selected == 1);
  y += rowH + gap;

  const char* syncVal = (_clockJustSynced || SETTINGS.clockHasBeenSynced) ? (vi ? "Đã đồng bộ" : "Synced") : "NTP";
  drawRow(y, x, w, rowH, vi ? "Đồng bộ qua Wi-Fi" : "Sync via Wi-Fi", syncVal, _selected == 2);
  y += rowH + gap;

  drawRow(y, x, w, rowH, vi ? "Định dạng giờ" : "Clock Format", SETTINGS.clockFormat == 1 ? "12h" : "24h",
          _selected == 3);
  y += rowH + gap;

  drawRow(y, x, w, rowH, vi ? "Tiếp tục" : "Continue", "→", _selected == 4, true);
}

void WelcomeSetupActivity::renderBasics(const int x, const int w, const int topY, const int) const {
  const bool vi = isVi();
  int y = topY + 10;
  renderer.drawText(UI_12_FONT_ID, x, y, vi ? "Thiết lập cơ bản" : "Basic Preferences", true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(UI_12_FONT_ID) + 6;

  const char* sub = vi ? "Bạn có thể điều chỉnh lại mọi mục này bất kỳ lúc nào trong Cài đặt."
                       : "You can customize all of these anytime in Settings.";
  const int smLh = renderer.getLineHeight(SMALL_FONT_ID);
  for (const auto& line : renderer.wrappedText(SMALL_FONT_ID, sub, w, 2)) {
    renderer.drawText(SMALL_FONT_ID, x, y, line.c_str(), true);
    y += smLh + 2;
  }
  y += 18;

  const char* themeVal = "Dashboard";
  if (SETTINGS.uiTheme == CrossPointSettings::CLASSIC) {
    themeVal = "Classic";
  } else if (SETTINGS.uiTheme == CrossPointSettings::LYRA) {
    themeVal = "Lyra";
  }

  char sleepVal[20];
  if (SETTINGS.sleepTimeoutMinutes >= CrossPointSettings::SLEEP_TIMEOUT_NEVER_MINUTES) {
    snprintf(sleepVal, sizeof(sleepVal), "%s", vi ? "Không tắt" : "Never");
  } else {
    snprintf(sleepVal, sizeof(sleepVal), "%u %s", SETTINGS.sleepTimeoutMinutes, vi ? "phút" : "min");
  }

  const char* flipVal = SETTINGS.autoFlip180 ? (vi ? "Bật" : "On") : (vi ? "Tắt" : "Off");

  const char* oledVal = vi ? "Đầy đủ" : "Full";
  if (SETTINGS.oledMode == CrossPointSettings::OLED_HOME_ONLY) {
    oledVal = vi ? "Ngoài sách" : "Home Only";
  } else if (SETTINGS.oledMode == CrossPointSettings::OLED_OFF) {
    oledVal = vi ? "Tắt" : "Off";
  }

  constexpr int rowH = 50;
  constexpr int gap = 12;
  drawRow(y, x, w, rowH, vi ? "Giao diện chính" : "Home Theme", themeVal, _selected == 0);
  y += rowH + gap;
  drawRow(y, x, w, rowH, vi ? "Thời tiết Dashboard" : "Weather City", kCityPresets[_cityIndex].name, _selected == 1);
  y += rowH + gap;
  drawRow(y, x, w, rowH, vi ? "Tự động ngủ" : "Auto-Sleep", sleepVal, _selected == 2);
  y += rowH + gap;
  drawRow(y, x, w, rowH, vi ? "Tự xoay 180° đổi tay" : "Auto-Flip 180°", flipVal, _selected == 3);
  y += rowH + gap;
  drawRow(y, x, w, rowH, vi ? "Màn hình phụ OLED" : "OLED Display", oledVal, _selected == 4);
  y += rowH + gap + 6;
  drawRow(y, x, w, rowH + 4, vi ? "Hoàn tất & Bắt đầu đọc!" : "Finish & Start Reading!", "✓", _selected == 5, true);
}

void WelcomeSetupActivity::render(RenderLock&&) {
  const Rect area = UITheme::getContentArea(renderer);
  const int H = renderer.getScreenHeight();
  constexpr int pad = 20;
  const int x = area.x + pad;
  const int w = area.width - 2 * pad;
  const int topY = area.y + 52;
  const int bottomY = H - 52;

  renderer.clearScreen();
  drawShell(x, w, H);

  switch (_step) {
    case Step::Welcome:
      renderWelcome(x, w, topY, bottomY);
      break;
    case Step::Language:
      renderLanguage(x, w, topY, bottomY);
      break;
    case Step::Clock:
      renderClock(x, w, topY, bottomY);
      break;
    case Step::Basics:
      renderBasics(x, w, topY, bottomY);
      break;
  }

  const auto mode = _needsCleanRefresh ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH;
  _needsCleanRefresh = false;
  renderer.displayBuffer(mode);
}
