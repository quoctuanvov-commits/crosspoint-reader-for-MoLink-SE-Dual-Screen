#include "OledStatusController.h"

#include <BlePageTurner.h>
#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalGPIO.h>
#include <HalOled.h>
#include <HalPowerManager.h>
#include <TrustedTime.h>
#include <WiFi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "CrossPointSettings.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"
#include "fontIds.h"
#include "util/DashboardData.h"
#include "util/LunarCalendar.h"
#include "util/ReadingStats.h"
#include "util/ScreenshotInfo.h"
#include "util/Timezones.h"

OledStatusController oledController;

namespace {
constexpr uint16_t kOledW = HalOled::OLED_W;
constexpr uint16_t kOledH = HalOled::OLED_H;
constexpr int64_t kMinValidEpoch = 1704067200LL;
constexpr unsigned long kMarqueeFrameMs = 85;      // Calm ~12 FPS scroll so pixels hold full luminance
constexpr unsigned long kMarqueeIdleFrameMs = 115; // Gentle idle scroll
constexpr unsigned long kHomeFrameMs = 1000;       // Calm 1 Hz clock refresh on static Home focus view
constexpr unsigned long kReaderWakeMs = 15000;     // Keep OLED active 15s on reader entry/page/chapter change
constexpr unsigned long kReaderSleepPollMs = 200;  // Lightweight poll interval while reader OLED is off
constexpr unsigned long kIdleDimMs = 90000;        // Keep OLED full-bright longer before idle dim
constexpr float kScrollSpeedPxPerSec = 28.0f;

const char* translateActivityName(const std::string& raw, const bool storageBusy) {
  if (storageBusy || raw == "UsbDrive") return "Ổ CỨNG USB";
  if (raw == "Home") return "TRANG CHỦ";
  if (raw == "Library") return "THƯ VIỆN";
  if (raw == "FileBrowser") return "DUYỆT TỆP";
  if (raw.find("Settings") != std::string::npos) return "CÀI ĐẶT";
  if (raw.find("Transfer") != std::string::npos || raw.find("WebServer") != std::string::npos ||
      raw.find("Network") != std::string::npos || raw.find("Wifi") != std::string::npos) {
    return "TRUYỀN FILE";
  }
  if (raw.find("ReaderMenu") != std::string::npos || raw.find("Chapter") != std::string::npos) {
    return "MENU SÁCH";
  }
  return "MOLINK SE";
}

bool getLocalClock(int& hour, int& minute, int& day, int& month, int& year) {
  const auto tzIdx = timezones::activeIndex();
  const int tzMinutes = static_cast<int>(timezones::table()[tzIdx].stdOffsetQ) * 15;
  struct tm localTm{};
  time_t utc = 0;
  if (halClock.utcNow(utc) && utc >= kMinValidEpoch && halClock.localTime(localTm) &&
      (localTm.tm_year + 1900) >= 2024) {
    hour = localTm.tm_hour;
    minute = localTm.tm_min;
    day = localTm.tm_mday;
    month = localTm.tm_mon + 1;
    year = localTm.tm_year + 1900;
    return true;
  }
  const int64_t trusted = trustedtime::trustedNow();
  if (trusted >= kMinValidEpoch) {
    time_t shifted = static_cast<time_t>(trusted + static_cast<int64_t>(tzMinutes) * 60LL);
    gmtime_r(&shifted, &localTm);
    if ((localTm.tm_year + 1900) >= 2024) {
      hour = localTm.tm_hour;
      minute = localTm.tm_min;
      day = localTm.tm_mday;
      month = localTm.tm_mon + 1;
      year = localTm.tm_year + 1900;
      return true;
    }
  }
  return false;
}

// Draws battery (+ optional USB bolt, BLE remote, and Wi-Fi icons on bright plane).
// Returns the leftmost X coordinate occupied by the top-right status cluster.
int drawTopRightStatus(const GfxRenderer& renderer, int rightX, int topY, bool brightOnly) {
  const uint16_t pct = powerManager.getBatteryPercentage();
  constexpr int battW = 16;
  constexpr int battH = 8;
  const int battX = rightX - battW - 2;
  const int textY = topY - 1;
  const int battY = renderer.centerIconYToDigits(SMALL_FONT_ID, textY, battH, topY + 6);
  if (!brightOnly) {
    renderer.drawRect(battX, battY, battW, battH, true);
    renderer.fillRect(battX + battW, battY + 2, 2, 4, true);
    return battX;
  }

  const int fillMax = battW - 4;
  int fillW = static_cast<int>(pct) * fillMax / 100;
  if (pct > 0 && fillW < 1) fillW = 1;
  if (fillW > fillMax) fillW = fillMax;
  if (fillW > 0) renderer.fillRect(battX + 2, battY + 2, fillW, battH - 4, true);

  char pctStr[12];
  snprintf(pctStr, sizeof(pctStr), "%u%%", pct);
  const int pw = renderer.getTextWidth(SMALL_FONT_ID, pctStr);
  const int textX = battX - 3 - pw;
  renderer.drawText(SMALL_FONT_ID, textX, textY, pctStr, true);
  int leftX = textX;

  if (gpio.isUsbConnected()) {
    const int bx = textX - 7;
    const int by = battY;
    renderer.drawLine(bx + 3, by, bx + 1, by + 4, true);
    renderer.drawLine(bx + 1, by + 4, bx + 4, by + 4, true);
    renderer.drawLine(bx + 4, by + 4, bx + 2, by + 8, true);
    renderer.drawPixel(bx + 2, by + 3, true);
    renderer.drawPixel(bx + 3, by + 5, true);
    leftX = bx;
  }

  if (bleturner::status().connected) {
    constexpr int btW = 5;
    constexpr int btH = 9;
    const int bx = leftX - 4 - btW;
    const int by = renderer.centerIconYToDigits(SMALL_FONT_ID, textY, btH, topY + 5);
    renderer.drawLine(bx + 2, by, bx + 2, by + 8, true);
    renderer.drawLine(bx + 2, by, bx + 4, by + 2, true);
    renderer.drawLine(bx + 4, by + 2, bx, by + 6, true);
    renderer.drawLine(bx, by + 2, bx + 4, by + 6, true);
    renderer.drawLine(bx + 4, by + 6, bx + 2, by + 8, true);
    leftX = bx;
  }

  const wifi_mode_t wMode = WiFi.getMode();
  const bool wifiConnected = ((wMode & WIFI_MODE_STA) && WiFi.status() == WL_CONNECTED) || ((wMode & WIFI_MODE_AP) != 0);
  if (wifiConnected) {
    constexpr int wifiW = 8;
    constexpr int wifiH = 7;
    const int wx = leftX - 4 - wifiW;
    const int wy = renderer.centerIconYToDigits(SMALL_FONT_ID, textY, wifiH, topY + 7);
    renderer.drawLine(wx + 1, wy, wx + 6, wy, true);
    renderer.drawPixel(wx, wy + 1, true);
    renderer.drawPixel(wx + 7, wy + 1, true);
    renderer.drawLine(wx + 2, wy + 2, wx + 5, wy + 2, true);
    renderer.drawPixel(wx + 1, wy + 3, true);
    renderer.drawPixel(wx + 6, wy + 3, true);
    renderer.fillRect(wx + 3, wy + 5, 2, 2, true);
    leftX = wx;
  }

  return leftX;
}

void drawWrappedMarquee(const GfxRenderer& renderer, const int baseX, const int y, const std::string& text,
                        const int loopSpan, const float scrollPx) {
  const int x0 = baseX - static_cast<int>(std::lround(scrollPx));
  renderer.drawText(UI_10_FONT_ID, x0, y, text.c_str(), true, EpdFontFamily::BOLD);
  if (x0 + loopSpan < static_cast<int>(kOledW)) {
    renderer.drawText(UI_10_FONT_ID, x0 + loopSpan, y, text.c_str(), true, EpdFontFamily::BOLD);
  }
}
}  // namespace

void OledStatusController::begin() {
  if (!halOled.isPresent()) return;
  _strideBytes = static_cast<uint16_t>((BoardConfig::ACTIVE.displayWidth + 7) / 8);
  const size_t planeSize = static_cast<size_t>(_strideBytes) * kOledH;
  _brightPlane.assign(planeSize, 0xFF);
  _dimPlane.assign(planeSize, 0xFF);
  reloadBanner();
  _scrollPx = 0.0f;
  _marqueeLoopSpan = 0;
  _lastFrameMs = 0;
  _lastActivityMs = millis();
  _lastStatsRefreshMs = 0;
  _initialized = true;
}

void OledStatusController::reloadBanner() {
  _marqueeText = dashboardData::loadOledBanner() + "   •   ";
  _marqueeLoopSpan = 0;
}

void OledStatusController::noteUserActivity() { _lastActivityMs = millis(); }

void OledStatusController::setHomeFocus(const char* label, const uint8_t index, const uint8_t count) {
  const std::string nextLabel = label ? label : "";
  if (_homeFocusLabel == nextLabel && _homeFocusIndex == index && _homeFocusCount == count) {
    return;
  }
  _homeFocusLabel = nextLabel;
  _homeFocusIndex = index;
  _homeFocusCount = count;
  _homeFocusDirty = true;
  _lastFrameMs = 0;
  noteUserActivity();
}

void OledStatusController::clearHomeFocus() {
  if (_homeFocusLabel.empty() && _homeFocusCount == 0) return;
  _homeFocusLabel.clear();
  _homeFocusIndex = 0;
  _homeFocusCount = 0;
  _homeFocusDirty = true;
  _lastFrameMs = 0;
}

void OledStatusController::setMenuPreview(const char* title, const char* detail, const uint8_t index,
                                          const uint8_t count, const char* rightTag) {
  const std::string nextTitle = title ? title : "";
  const std::string nextDetail = detail ? detail : "";
  const std::string nextTag = rightTag ? rightTag : "";
  if (_menuActive && _menuTitle == nextTitle && _menuDetail == nextDetail && _menuRightTag == nextTag &&
      _menuIndex == index && _menuCount == count) {
    return;
  }
  const bool detailChanged = (_menuDetail != nextDetail);
  _menuTitle = nextTitle;
  _menuDetail = nextDetail;
  _menuRightTag = nextTag;
  _menuIndex = index;
  _menuCount = count;
  _menuActive = !nextDetail.empty();
  if (detailChanged) {
    _menuLoopSpan = 0;
    _menuScrollPx = 0.0f;
    _menuChangedMs = millis();
  }
  _menuDirty = true;
  _lastFrameMs = 0;
  noteUserActivity();
}

void OledStatusController::clearMenuPreview() {
  if (!_menuActive && _menuDetail.empty()) return;
  _menuActive = false;
  _menuTitle.clear();
  _menuDetail.clear();
  _menuRightTag.clear();
  _menuLoopSpan = 0;
  _menuScrollPx = 0.0f;
  _menuIndex = 0;
  _menuCount = 0;
  _menuDirty = true;
  _lastFrameMs = 0;
}

void OledStatusController::setOverlayFocus(const char* footerTag, const char* label, const uint8_t index,
                                           const uint8_t count) {
  const std::string nextFooter = footerTag ? footerTag : "";
  const std::string nextLabel = label ? label : "";
  if (_overlayActive && _overlayFooter == nextFooter && _overlayLabel == nextLabel &&
      _overlayIndex == index && _overlayCount == count) {
    return;
  }
  _overlayFooter = nextFooter;
  _overlayLabel = nextLabel;
  _overlayIndex = index;
  _overlayCount = count;
  _overlayActive = !nextLabel.empty();
  _homeFocusDirty = true;
  _lastFrameMs = 0;
  noteUserActivity();
}

void OledStatusController::clearOverlayFocus() {
  if (!_overlayActive && _overlayLabel.empty()) return;
  _overlayActive = false;
  _overlayFooter.clear();
  _overlayLabel.clear();
  _overlayIndex = 0;
  _overlayCount = 0;
  _homeFocusDirty = true;
  _lastFrameMs = 0;
}

void OledStatusController::ensureStatsRefreshed(const bool storageBusy) {
  if (storageBusy) return;
  const unsigned long now = millis();
  if (_lastStatsRefreshMs != 0 && (now - _lastStatsRefreshMs) < 30000) return;
  _lastStatsRefreshMs = now;

  const auto tzIdx = timezones::activeIndex();
  const int tzMinutes = static_cast<int>(timezones::table()[tzIdx].stdOffsetQ) * 15;
  time_t utc = 0;
  if (!halClock.utcNow(utc) || utc < kMinValidEpoch) {
    utc = static_cast<time_t>(trustedtime::trustedNow());
  }
  const auto summary = readingStats::compute(std::string(), static_cast<int64_t>(utc), tzMinutes);
  _cachedTodaySec = summary.todaySeconds;
  _cachedStreakDays = summary.streakDays;
}

void OledStatusController::tick(GfxRenderer& renderer, const ActivityManager& activityManager, const bool storageBusy) {
  if (!_initialized || !halOled.isPresent()) return;

  if (SETTINGS.oledMode == CrossPointSettings::OLED_OFF) {
    halOled.setPower(false);
    return;
  }

  const bool isOverlay = _overlayActive && !_overlayLabel.empty();
  const bool isReader = !isOverlay && activityManager.isForegroundReader();
  if (!isOverlay && SETTINGS.oledMode == CrossPointSettings::OLED_HOME_ONLY && isReader) {
    halOled.setPower(false);
    return;
  }

  std::string actName;
  if (!isReader && !isOverlay) {
    actName = activityManager.currentActivityName();
  }
  const bool isHomeFocus = !isOverlay && !isReader && !storageBusy && !_homeFocusLabel.empty() && actName == "Home";
  const bool isMenu = !isOverlay && !isReader && !isHomeFocus && !storageBusy && _menuActive &&
                      !_menuDetail.empty() && (actName == "SettingsList" || actName == "Settings");

  if (isReader != _wasReader || isHomeFocus != _wasHome || isOverlay != _wasOverlay || isMenu != _wasMenu) {
    const bool enteringReader = isReader && !_wasReader;
    _wasReader = isReader;
    _wasHome = isHomeFocus;
    _wasOverlay = isOverlay;
    _wasMenu = isMenu;
    if (enteringReader) {
      _readerStartMs = millis();
      _readerTurns = 0;
      _lastReaderPage = -1;
      _lastReaderSpine = -1;
      _lastReaderPercent = -1;
      _lastReaderTitle.clear();
      _readerWakeMs = millis();
      _readerSleeping = false;
      _readerLoopSpan = 0;
      _readerScrollPx = 0.0f;
      _readerScrollStr.clear();
    } else if (!isReader) {
      _readerSleeping = false;
    }
    _lastFrameMs = 0;  // Draw immediately on mode transition
  }

  const unsigned long now = millis();
  const bool idle = (now - _lastActivityMs) >= kIdleDimMs;
  const bool flipChanged = (SETTINGS.screenFlip180 != 0) != _lastFlipped;
  const bool menuFitsStatic = isMenu && _menuLoopSpan > 0 && _menuLoopSpan <= static_cast<int>(kOledW) - 8;
  const unsigned long minInterval = (isOverlay || isHomeFocus || menuFitsStatic)
                                        ? kHomeFrameMs
                                        : (isReader ? (_readerSleeping ? kReaderSleepPollMs : kMarqueeFrameMs)
                                                    : (idle ? kMarqueeIdleFrameMs : kMarqueeFrameMs));
  if (!flipChanged && !_homeFocusDirty && !_menuDirty && _lastFrameMs != 0 && (now - _lastFrameMs) < minInterval) {
    return;
  }

  RenderLock lock(RenderLock::Mode::Try);
  if (!lock.ownsLock()) return;

  ScreenshotInfo readerInfo;
  const bool wasReaderSleeping = _readerSleeping;
  bool wokeFromReaderSleep = false;
  if (isReader) {
    readerInfo = activityManager.getScreenshotInfo();
    std::string nextTitle;
    if (readerInfo.chapterTitle[0] != '\0') {
      nextTitle = readerInfo.chapterTitle;
    } else if (readerInfo.title[0] != '\0') {
      nextTitle = readerInfo.title;
    }

    const bool pageChanged = (_lastReaderPage >= 0 && readerInfo.currentPage != _lastReaderPage);
    const bool spineChanged =
        (_lastReaderSpine >= 0 && readerInfo.spineIndex >= 0 && readerInfo.spineIndex != _lastReaderSpine);
    const bool titleChanged = (!nextTitle.empty() && nextTitle != _lastReaderTitle);

    if (pageChanged) {
      ++_readerTurns;
      _lastActivityMs = now;
    }
    if (titleChanged) {
      _readerScrollPx = 0.0f;
      _readerLoopSpan = 0;
      _readerScrollStr.clear();
    }
    // Only wake the reader OLED on entering the book or moving to a new chapter (not on page turns).
    if (titleChanged || spineChanged || _readerWakeMs == 0) {
      _readerWakeMs = now;
      if (wasReaderSleeping) {
        wokeFromReaderSleep = true;
        _readerScrollPx = 0.0f;
      }
      _readerSleeping = false;
    }

    _lastReaderPage = readerInfo.currentPage;
    _lastReaderSpine = readerInfo.spineIndex;
    _lastReaderPercent = readerInfo.progressPercent;
    if (!nextTitle.empty()) {
      _lastReaderTitle = std::move(nextTitle);
    }

    if ((now - _readerWakeMs) >= kReaderWakeMs) {
      _readerSleeping = true;
      _lastFrameMs = now;
      _lastFlipped = (SETTINGS.screenFlip180 != 0);
      lock.unlock();
      halOled.setPower(false);
      return;
    }
  }

  const unsigned long prevMs = _lastFrameMs;
  _lastFrameMs = now;
  const bool flipped180 = SETTINGS.screenFlip180 != 0;
  _lastFlipped = flipped180;
  const bool focusChanged = _homeFocusDirty || _menuDirty;
  _homeFocusDirty = false;
  _menuDirty = false;

  if (isReader) {
    halOled.setContrast(0xF5, 0x0F);
  } else {
    halOled.setContrast(idle ? 0xE0 : 0xFF, 0x0F);
  }

  ensureStatsRefreshed(storageBusy);

  int hour = 0, minute = 0, day = 1, month = 1, year = 2026;
  const bool hasClock = getLocalClock(hour, minute, day, month, year);
  char clockLeft[40];
  if (hasClock) {
    const auto lun = lunarCalendar::solarToLunar(day, month, year);
    snprintf(clockLeft, sizeof(clockLeft), "%02d:%02d · Âm %02d/%02d", hour, minute, lun.day, lun.month);
  } else {
    snprintf(clockLeft, sizeof(clockLeft), "Molink SE");
  }

  const auto savedOrient = renderer.getOrientation();
  const auto savedClip = renderer.getClipRect();
  const auto savedMode = renderer.getRenderMode();
  renderer.setOrientation(GfxRenderer::LandscapeCounterClockwise);
  renderer.setClipRect(0, 0, kOledW, kOledH);
  renderer.setRenderMode(GfxRenderer::BW);

  if (isOverlay || isHomeFocus) {
    const std::string& focusLabel = isOverlay ? _overlayLabel : _homeFocusLabel;
    const uint8_t focusIndex = isOverlay ? _overlayIndex : _homeFocusIndex;
    const uint8_t focusCount = isOverlay ? _overlayCount : _homeFocusCount;
    const char* footerTag = isOverlay && !_overlayFooter.empty() ? _overlayFooter.c_str() : "TRANG CHỦ";

    const std::string heroTrunc =
        renderer.truncatedText(UI_10_FONT_ID, focusLabel.c_str(), kOledW - 12, EpdFontFamily::BOLD);
    const int heroW = renderer.getTextWidth(UI_10_FONT_ID, heroTrunc.c_str(), EpdFontFamily::BOLD);
    const int heroX = std::max(6, (static_cast<int>(kOledW) - heroW) / 2);
    constexpr int heroY = 14;

    // 1) Dim ambient plane: battery housing and inactive position dots
    renderer.beginStripTarget(_dimPlane.data(), 0, kOledH);
    renderer.clearScreen(0xFF);
    drawTopRightStatus(renderer, kOledW - 3, 1, false);
    if (focusCount > 1 && focusCount <= 8) {
      constexpr int inactiveW = 5;
      constexpr int activeW = 14;
      constexpr int gap = 5;
      const int totalDotsW = (focusCount - 1) * inactiveW + activeW + (focusCount - 1) * gap;
      int dx = (static_cast<int>(kOledW) - totalDotsW) / 2;
      for (uint8_t i = 0; i < focusCount; ++i) {
        const int dw = (i == focusIndex) ? activeW : inactiveW;
        if (i != focusIndex) {
          renderer.fillRect(dx, 48, dw, 3, true);
        }
        dx += dw + gap;
      }
    }
    renderer.endStripTarget();

    // 2) Bright plane: Clock, status icons, hero label, active pill & footer
    renderer.beginStripTarget(_brightPlane.data(), 0, kOledH);
    renderer.clearScreen(0xFF);
    const int statusLeftX = drawTopRightStatus(renderer, kOledW - 3, 1, true);
    const std::string clockTrunc =
        renderer.truncatedText(SMALL_FONT_ID, clockLeft, std::max(16, statusLeftX - 8));
    renderer.drawText(SMALL_FONT_ID, 4, 0, clockTrunc.c_str(), true);

    renderer.drawText(UI_10_FONT_ID, heroX, heroY, heroTrunc.c_str(), true, EpdFontFamily::BOLD);

    if (focusCount > 1 && focusCount <= 8) {
      constexpr int inactiveW = 5;
      constexpr int activeW = 14;
      constexpr int gap = 5;
      const int totalDotsW = (focusCount - 1) * inactiveW + activeW + (focusCount - 1) * gap;
      int dx = (static_cast<int>(kOledW) - totalDotsW) / 2;
      for (uint8_t i = 0; i < focusCount; ++i) {
        const int dw = (i == focusIndex) ? activeW : inactiveW;
        if (i == focusIndex) {
          renderer.fillRect(dx, 47, dw, 4, true);
        }
        dx += dw + gap;
      }
      char posBuf[12];
      snprintf(posBuf, sizeof(posBuf), "%u/%u", static_cast<unsigned>(focusIndex + 1),
               static_cast<unsigned>(focusCount));
      renderer.drawText(SMALL_FONT_ID, 4, 38, posBuf, true);
    } else {
      renderer.drawText(SMALL_FONT_ID, 4, 38, footerTag, true);
    }

    if (isOverlay && !_overlayFooter.empty()) {
      const int fw = renderer.getTextWidth(SMALL_FONT_ID, _overlayFooter.c_str());
      renderer.drawText(SMALL_FONT_ID, kOledW - 4 - fw, 38, _overlayFooter.c_str(), true);
    } else {
      char rightFoot[24];
      snprintf(rightFoot, sizeof(rightFoot), "%up · %un",
               static_cast<unsigned>(_cachedTodaySec / 60), static_cast<unsigned>(_cachedStreakDays));
      const int rw = renderer.getTextWidth(SMALL_FONT_ID, rightFoot);
      renderer.drawText(SMALL_FONT_ID, kOledW - 4 - rw, 38, rightFoot, true);
    }
    renderer.endStripTarget();
  } else if (isMenu) {
    // Sub-menu / setting preview while browsing Settings categories or rows
    const int detailW = renderer.getTextWidth(UI_10_FONT_ID, _menuDetail.c_str(), EpdFontFamily::BOLD);
    const std::string scrollStr = _menuDetail + "   ·   ";
    if (_menuLoopSpan <= 0) {
      _menuLoopSpan = (detailW <= static_cast<int>(kOledW) - 8)
                          ? detailW
                          : renderer.getTextWidth(UI_10_FONT_ID, scrollStr.c_str(), EpdFontFamily::BOLD);
    }
    const bool scrolls = detailW > static_cast<int>(kOledW) - 8;
    if (scrolls && prevMs != 0 && (now - _menuChangedMs) >= 1100) {
      const float dtSec = std::min(0.25f, static_cast<float>(now - prevMs) / 1000.0f);
      _menuScrollPx = std::fmod(_menuScrollPx + dtSec * (kScrollSpeedPxPerSec + 4.0f),
                                static_cast<float>(_menuLoopSpan));
    }

    // 1) Dim ambient plane: battery housing & inactive position dots
    renderer.beginStripTarget(_dimPlane.data(), 0, kOledH);
    renderer.clearScreen(0xFF);
    drawTopRightStatus(renderer, kOledW - 3, 1, false);
    if (_menuCount > 1 && _menuCount <= 8) {
      constexpr int inactiveW = 5;
      constexpr int activeW = 14;
      constexpr int gap = 5;
      const int totalDotsW = (_menuCount - 1) * inactiveW + activeW + (_menuCount - 1) * gap;
      int dx = (static_cast<int>(kOledW) - totalDotsW) / 2;
      for (uint8_t i = 0; i < _menuCount; ++i) {
        const int dw = (i == _menuIndex) ? activeW : inactiveW;
        if (i != _menuIndex) {
          renderer.fillRect(dx, 48, dw, 3, true);
        }
        dx += dw + gap;
      }
    }
    renderer.endStripTarget();

    // 2) Bright plane: Clock + Category Title, Sub-menu preview, Position + Footer tag
    renderer.beginStripTarget(_brightPlane.data(), 0, kOledH);
    renderer.clearScreen(0xFF);
    char topHdr[64];
    if (hasClock && !_menuTitle.empty()) {
      snprintf(topHdr, sizeof(topHdr), "%02d:%02d · %s", hour, minute, _menuTitle.c_str());
    } else if (!_menuTitle.empty()) {
      snprintf(topHdr, sizeof(topHdr), "%s", _menuTitle.c_str());
    } else {
      snprintf(topHdr, sizeof(topHdr), "%s", clockLeft);
    }
    const int statusLeftX = drawTopRightStatus(renderer, kOledW - 3, 1, true);
    const std::string topTrunc = renderer.truncatedText(SMALL_FONT_ID, topHdr, std::max(16, statusLeftX - 8));
    renderer.drawText(SMALL_FONT_ID, 4, 0, topTrunc.c_str(), true);

    constexpr int heroY = 14;
    if (!scrolls) {
      const int tx = std::max(4, (static_cast<int>(kOledW) - detailW) / 2);
      renderer.drawText(UI_10_FONT_ID, tx, heroY, _menuDetail.c_str(), true, EpdFontFamily::BOLD);
    } else {
      drawWrappedMarquee(renderer, 4, heroY, scrollStr, _menuLoopSpan, _menuScrollPx);
    }

    if (_menuCount > 1 && _menuCount <= 8) {
      constexpr int inactiveW = 5;
      constexpr int activeW = 14;
      constexpr int gap = 5;
      const int totalDotsW = (_menuCount - 1) * inactiveW + activeW + (_menuCount - 1) * gap;
      int dx = (static_cast<int>(kOledW) - totalDotsW) / 2;
      for (uint8_t i = 0; i < _menuCount; ++i) {
        const int dw = (i == _menuIndex) ? activeW : inactiveW;
        if (i == _menuIndex) {
          renderer.fillRect(dx, 47, dw, 4, true);
        }
        dx += dw + gap;
      }
    }

    if (_menuCount > 0) {
      char posBuf[12];
      snprintf(posBuf, sizeof(posBuf), "%u/%u", static_cast<unsigned>(_menuIndex + 1),
               static_cast<unsigned>(_menuCount));
      renderer.drawText(SMALL_FONT_ID, 4, 38, posBuf, true);
    }

    if (!_menuRightTag.empty()) {
      const std::string tagTrunc = renderer.truncatedText(SMALL_FONT_ID, _menuRightTag.c_str(), 90);
      const int tw = renderer.getTextWidth(SMALL_FONT_ID, tagTrunc.c_str());
      renderer.drawText(SMALL_FONT_ID, kOledW - 4 - tw, 38, tagTrunc.c_str(), true);
    }
    renderer.endStripTarget();
  } else if (!isReader) {
    if (_marqueeLoopSpan <= 0) {
      _marqueeLoopSpan = std::max<int>(kOledW, renderer.getTextWidth(UI_10_FONT_ID, _marqueeText.c_str(),
                                                                     EpdFontFamily::BOLD));
    }
    if (prevMs != 0) {
      const float dtSec = std::min(0.25f, static_cast<float>(now - prevMs) / 1000.0f);
      _scrollPx = std::fmod(_scrollPx + dtSec * kScrollSpeedPxPerSec, static_cast<float>(_marqueeLoopSpan));
    }

    // 1) Dim ambient plane: battery housing & equalizer tracks (avoid full-width row lines on SH1122)
    renderer.beginStripTarget(_dimPlane.data(), 0, kOledH);
    renderer.clearScreen(0xFF);
    drawTopRightStatus(renderer, kOledW - 3, 1, false);
    for (int b = 0; b < 5; ++b) {
      renderer.fillRect(3 + b * 3, 2, 2, 9, true);
    }
    renderer.endStripTarget();

    // 2) Bright plane: active equalizer bars, clock, scrolling marquee, context footer
    renderer.beginStripTarget(_brightPlane.data(), 0, kOledH);
    renderer.clearScreen(0xFF);

    const float phaseBase = static_cast<float>(now) * 0.009f;
    for (int b = 0; b < 5; ++b) {
      const float wave = 0.5f + 0.5f * std::sin(phaseBase + b * 1.15f);
      const int bh = 2 + static_cast<int>(std::lround(wave * 7.0f));
      renderer.fillRect(3 + b * 3, 11 - bh, 2, bh, true);
    }
    const int statusLeftX = drawTopRightStatus(renderer, kOledW - 3, 1, true);
    const std::string clockTrunc =
        renderer.truncatedText(SMALL_FONT_ID, clockLeft, std::max(16, statusLeftX - 24));
    renderer.drawText(SMALL_FONT_ID, 20, 0, clockTrunc.c_str(), true);

    constexpr int heroY = 14;
    drawWrappedMarquee(renderer, 0, heroY, _marqueeText, _marqueeLoopSpan, _scrollPx);

    const char* leftBadge = translateActivityName(actName, storageBusy);
    renderer.drawText(SMALL_FONT_ID, 4, 38, leftBadge, true);

    char rightFoot[36];
    snprintf(rightFoot, sizeof(rightFoot), "%up · Chuỗi %un",
             static_cast<unsigned>(_cachedTodaySec / 60), static_cast<unsigned>(_cachedStreakDays));
    const int rw = renderer.getTextWidth(SMALL_FONT_ID, rightFoot);
    renderer.drawText(SMALL_FONT_ID, kOledW - 4 - rw, 38, rightFoot, true);
    renderer.endStripTarget();
  } else {
    // Active 15s Reader HUD: continuously scroll chapter title horizontally on page/chapter wake
    const uint32_t elapsedSec = static_cast<uint32_t>((now - _readerStartMs) / 1000);
    const std::string title = _lastReaderTitle.empty() ? "Đang đọc sách" : _lastReaderTitle;
    if (_readerLoopSpan <= 0 || _readerScrollStr.empty()) {
      _readerScrollStr = title + "   ·   ";
      const int textW = renderer.getTextWidth(UI_10_FONT_ID, _readerScrollStr.c_str(), EpdFontFamily::BOLD);
      _readerLoopSpan = std::max<int>(kOledW, textW);
    }
    if (prevMs != 0 && !wokeFromReaderSleep) {
      const float dtSec = std::min(0.25f, static_cast<float>(now - prevMs) / 1000.0f);
      _readerScrollPx = std::fmod(_readerScrollPx + dtSec * kScrollSpeedPxPerSec,
                                  static_cast<float>(_readerLoopSpan));
    }

    // 1) Dim ambient plane: battery housing
    renderer.beginStripTarget(_dimPlane.data(), 0, kOledH);
    renderer.clearScreen(0xFF);
    drawTopRightStatus(renderer, kOledW - 3, 1, false);
    renderer.endStripTarget();

    // 2) Bright plane: Clock + Timer + Status Icons + Battery, scrolling Chapter Title, Page/Pace
    renderer.beginStripTarget(_brightPlane.data(), 0, kOledH);
    renderer.clearScreen(0xFF);

    char topLeft[24];
    if (hasClock) {
      snprintf(topLeft, sizeof(topLeft), "%02d:%02d", hour, minute);
    } else {
      snprintf(topLeft, sizeof(topLeft), "ĐANG ĐỌC");
    }
    renderer.drawText(SMALL_FONT_ID, 3, 0, topLeft, true);

    char timerStr[24];
    if (elapsedSec < 60) {
      snprintf(timerStr, sizeof(timerStr), "Phiên %us", static_cast<unsigned>(elapsedSec));
    } else if (elapsedSec < 3600) {
      snprintf(timerStr, sizeof(timerStr), "Phiên %up", static_cast<unsigned>(elapsedSec / 60));
    } else {
      snprintf(timerStr, sizeof(timerStr), "Phiên %uh%02up", static_cast<unsigned>(elapsedSec / 3600),
               static_cast<unsigned>((elapsedSec % 3600) / 60));
    }
    const int statusLeftX = drawTopRightStatus(renderer, kOledW - 3, 1, true);
    const int leftEnd = 3 + renderer.getTextWidth(SMALL_FONT_ID, topLeft) + 6;
    const int rightStart = statusLeftX - 6;
    const int tw = renderer.getTextWidth(SMALL_FONT_ID, timerStr);
    const int timerX = std::max(leftEnd, leftEnd + (rightStart - leftEnd - tw) / 2);
    renderer.drawText(SMALL_FONT_ID, timerX, 0, timerStr, true);

    drawWrappedMarquee(renderer, 4, 14, _readerScrollStr, _readerLoopSpan, _readerScrollPx);

    const int pct = std::clamp(readerInfo.progressPercent, 0, 100);
    char leftStat[32];
    if (readerInfo.totalPages > 0) {
      snprintf(leftStat, sizeof(leftStat), "Tr %d/%d (%d%%)", readerInfo.currentPage, readerInfo.totalPages, pct);
    } else {
      snprintf(leftStat, sizeof(leftStat), "Tiến độ: %d%%", pct);
    }
    renderer.drawText(SMALL_FONT_ID, 3, 38, leftStat, true);

    char rightStat[32];
    if (_readerTurns >= 2 && elapsedSec >= 20) {
      const float ppm = static_cast<float>(_readerTurns) / (static_cast<float>(elapsedSec) / 60.0f);
      snprintf(rightStat, sizeof(rightStat), "%.1f tr/phút", ppm);
    } else {
      snprintf(rightStat, sizeof(rightStat), "Hôm nay: %up",
               static_cast<unsigned>((_cachedTodaySec + elapsedSec) / 60));
    }
    const int rsw = renderer.getTextWidth(SMALL_FONT_ID, rightStat);
    renderer.drawText(SMALL_FONT_ID, kOledW - 3 - rsw, 38, rightStat, true);
    renderer.endStripTarget();
  }

  renderer.setRenderMode(savedMode);
  renderer.setOrientation(savedOrient);
  renderer.setClipRect(savedClip[0], savedClip[1], savedClip[2], savedClip[3]);
  lock.unlock();

  const bool forceFlush = flipChanged || focusChanged || wokeFromReaderSleep;
  halOled.presentMonoPlanes(_brightPlane.data(), _dimPlane.data(), _strideBytes, flipped180, forceFlush);
}
