#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "RecentBooksStore.h"
#include "util/DashboardData.h"
#include "util/ReadingStats.h"

class GfxRenderer;

namespace dashboardRenderer {

enum class Action : uint8_t {
  ResumeBook = 0,
  BrowseFiles = 1,
  Library = 2,
  SyncWeather = 3,
  FileTransfer = 4,
  Settings = 5,
  COUNT = 6,
};

struct State {
  const RecentBook* activeBook = nullptr;
  int progressBp = -1;  // 0..10000, or -1 if unavailable
  readingStats::Summary stats;
  dashboardData::DashboardConfig config;
  dashboardData::WeatherInfo weather;
  dashboardData::Quote quote;
  std::vector<dashboardData::CountdownEvent> events;

  bool hasClock = false;
  int tmWday = 0;  // 0=Sunday .. 6=Saturday
  int day = 1;
  int month = 1;
  int year = 2026;
  int hour = 0;
  int minute = 0;

  bool isSleepScreen = false;
  uint8_t selectedIndex = 0;  // 0..Action::COUNT-1 (only used when !isSleepScreen)
  std::string statusBanner;
};

// Gather live SD/cache state (non-blocking, zero network I/O) into a State struct.
State collectState(const RecentBook* activeBook, int progressBp, uint16_t quoteSalt, bool isSleepScreen);

// Render the 480x800 portrait Dashboard into the renderer framebuffer.
void render(GfxRenderer& renderer, const State& state, bool clearScreenFirst = true);

}  // namespace dashboardRenderer
