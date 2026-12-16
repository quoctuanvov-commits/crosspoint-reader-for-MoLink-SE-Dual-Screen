#pragma once

#include <cstdint>
#include <string>

namespace readingStats {

struct Summary {
  uint32_t bookSeconds = 0;
  uint32_t bookTimedSeconds = 0;
  uint32_t bookDeltaBp = 0;
  uint32_t bookPages = 0;
  uint32_t bookPageSeconds = 0;

  uint32_t globalSeconds = 0;
  uint32_t globalTimedSeconds = 0;
  uint32_t globalDeltaBp = 0;
  uint32_t globalPages = 0;
  uint32_t globalPageSeconds = 0;

  uint32_t todaySeconds = 0;
  uint32_t avgDailySeconds = 0;
  uint16_t activeDays = 0;
  uint16_t streakDays = 0;
  uint16_t dailyMinutes[14] = {};  // [0] = 13 days ago .. [13] = today

  bool hasClock = false;

  // Measured pages per minute (book first, then global), or 0 when no page-turn sessions exist yet.
  float pagesPerMinute() const;

  // Estimated remaining seconds to 100%, or -1 when unavailable.
  int32_t estimatedSecondsLeft(int currentProgressBp) const;
};

// Summarize /.crosspoint/reading_sessions.jsonl for the active book and overall habit metrics.
Summary compute(const std::string& activeBookPath, int64_t nowUtc, int localTzMinutes);

// Compact human duration (e.g. "2h15p", "42p", "0p").
std::string formatDurationShort(uint32_t seconds);

}  // namespace readingStats
