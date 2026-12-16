#pragma once

#include <cstdint>
#include <string>
#include <vector>

class ActivityManager;
class GfxRenderer;

class OledStatusController {
  bool _initialized = false;
  uint16_t _strideBytes = 0;
  std::vector<uint8_t> _brightPlane;
  std::vector<uint8_t> _dimPlane;

  std::string _marqueeText;
  int _marqueeLoopSpan = 0;
  float _scrollPx = 0.0f;
  unsigned long _lastFrameMs = 0;
  unsigned long _lastActivityMs = 0;
  unsigned long _lastStatsRefreshMs = 0;

  // Cached habit summary for non-reader footer (avoids SD I/O on frame ticks)
  uint32_t _cachedTodaySec = 0;
  uint16_t _cachedStreakDays = 0;

  // Live reader session tracking
  bool _wasReader = false;
  bool _wasHome = false;
  bool _wasOverlay = false;
  bool _wasMenu = false;
  int _lastReaderPage = -1;
  int _lastReaderSpine = -1;
  int _lastReaderPercent = -1;
  bool _lastFlipped = false;
  unsigned long _readerStartMs = 0;
  unsigned long _readerWakeMs = 0;
  uint32_t _readerTurns = 0;
  int _readerLoopSpan = 0;
  float _readerScrollPx = 0.0f;
  std::string _readerScrollStr;
  std::string _lastReaderTitle;
  bool _readerSleeping = false;

  // Focused item on Home screen (shown prominently on OLED)
  std::string _homeFocusLabel;
  uint8_t _homeFocusIndex = 0;
  uint8_t _homeFocusCount = 0;
  bool _homeFocusDirty = false;

  // Contextual sub-menu / setting preview (Settings categories and rows)
  std::string _menuTitle;
  std::string _menuDetail;
  std::string _menuRightTag;
  int _menuLoopSpan = 0;
  float _menuScrollPx = 0.0f;
  unsigned long _menuChangedMs = 0;
  uint8_t _menuIndex = 0;
  uint8_t _menuCount = 0;
  bool _menuActive = false;
  bool _menuDirty = false;

  // Modal system overlay (e.g. Power Menu) overrides current OLED view temporarily
  std::string _overlayFooter;
  std::string _overlayLabel;
  uint8_t _overlayIndex = 0;
  uint8_t _overlayCount = 0;
  bool _overlayActive = false;

  void ensureStatsRefreshed(bool storageBusy);

 public:
  void begin();
  void reloadBanner();
  void noteUserActivity();
  void setHomeFocus(const char* label, uint8_t index, uint8_t count);
  void clearHomeFocus();
  void setMenuPreview(const char* title, const char* detail, uint8_t index, uint8_t count,
                      const char* rightTag = nullptr);
  void clearMenuPreview();
  void setOverlayFocus(const char* footerTag, const char* label, uint8_t index, uint8_t count);
  void clearOverlayFocus();
  void tick(GfxRenderer& renderer, const ActivityManager& activityManager, bool storageBusy);
};

extern OledStatusController oledController;
