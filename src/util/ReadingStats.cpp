#include "ReadingStats.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace readingStats {
namespace {

constexpr char LOG_PATH[] = "/.crosspoint/reading_sessions.jsonl";
constexpr size_t MAX_LINE = 512;
constexpr int64_t MIN_VALID_EPOCH = 946684800;  // 2000-01-01
constexpr uint32_t MAX_SESSION_SECS = 7 * 86400;

int32_t localDayIndex(const int64_t utcEpoch, const int tzMinutes) {
  const int64_t localSec = utcEpoch + static_cast<int64_t>(tzMinutes) * 60;
  if (localSec < 0) return -1;
  return static_cast<int32_t>(localSec / 86400);
}

bool readLine(HalFile& file, size_t& offset, char* line, const size_t size) {
  size_t next = offset;
  bool overlong = false;
  while (file.seek(next)) {
    const int got = file.read(line, size - 1);
    if (got <= 0) return false;
    if (const void* newline = memchr(line, '\n', got)) {
      const size_t len = static_cast<const char*>(newline) - line;
      line[overlong ? 0 : len] = '\0';
      offset = next + len + 1;
      return true;
    }
    if (static_cast<size_t>(got) < size - 1) return false;
    overlong = true;
    next += got;
  }
  return false;
}

}  // namespace

float Summary::pagesPerMinute() const {
  if (bookPages > 0 && bookPageSeconds >= 10) {
    return (static_cast<float>(bookPages) * 60.0f) / static_cast<float>(bookPageSeconds);
  }
  if (globalPages > 0 && globalPageSeconds >= 10) {
    return (static_cast<float>(globalPages) * 60.0f) / static_cast<float>(globalPageSeconds);
  }
  return 0.0f;
}

int32_t Summary::estimatedSecondsLeft(const int currentProgressBp) const {
  if (currentProgressBp < 0 || currentProgressBp >= 10000) {
    return currentProgressBp >= 10000 ? 0 : -1;
  }
  const uint32_t remainingBp = static_cast<uint32_t>(10000 - currentProgressBp);
  double secPerBp = 0.0;
  if (bookDeltaBp >= 5 && bookTimedSeconds >= 15) {
    secPerBp = static_cast<double>(bookTimedSeconds) / static_cast<double>(bookDeltaBp);
  } else if (globalDeltaBp >= 10 && globalTimedSeconds >= 30) {
    secPerBp = static_cast<double>(globalTimedSeconds) / static_cast<double>(globalDeltaBp);
  } else {
    return -1;
  }
  const double est = static_cast<double>(remainingBp) * secPerBp;
  if (est > 3599999.0) return 3599999;  // clamp < 1000h
  return static_cast<int32_t>(est + 0.5);
}

Summary compute(const std::string& activeBookPath, const int64_t nowUtc, const int localTzMinutes) {
  Summary s;
  s.hasClock = nowUtc >= MIN_VALID_EPOCH;
  const int32_t todayDay = s.hasClock ? localDayIndex(nowUtc, localTzMinutes) : -1;

  if (!Storage.exists(LOG_PATH)) return s;
  HalFile file = Storage.open(LOG_PATH);
  if (!file) return s;

  const auto lineBuf = makeUniqueNoThrow<char[]>(MAX_LINE + 1);
  if (!lineBuf) {
    file.close();
    return s;
  }

  std::vector<int32_t> activeDaysList;
  activeDaysList.reserve(64);
  uint32_t heatSecs[14] = {};

  size_t offset = 0;
  JsonDocument entry;
  while (readLine(file, offset, lineBuf.get(), MAX_LINE + 1)) {
    if (lineBuf[0] == '\0') continue;
    entry.clear();
    if (deserializeJson(entry, lineBuf.get()) != DeserializationError::Ok) continue;

    const int64_t start = entry["start"] | static_cast<int64_t>(0);
    const uint32_t secs = entry["secs"] | static_cast<uint32_t>(0);
    if (secs == 0 || secs > MAX_SESSION_SECS) continue;

    const int tz = std::clamp(entry["tz"] | localTzMinutes, -720, 840);
    const uint16_t fromBp = entry["from"] | static_cast<uint16_t>(0);
    const uint16_t toBp = entry["to"] | static_cast<uint16_t>(0);
    const uint16_t pages = entry["pages"] | static_cast<uint16_t>(0);
    const char* path = entry["path"] | "";

    s.globalSeconds += secs;
    if (toBp > fromBp && toBp <= 10000) {
      s.globalDeltaBp += static_cast<uint32_t>(toBp - fromBp);
      s.globalTimedSeconds += secs;
    }
    if (pages > 0) {
      s.globalPages += pages;
      s.globalPageSeconds += secs;
    }

    if (!activeBookPath.empty() && strcmp(path, activeBookPath.c_str()) == 0) {
      s.bookSeconds += secs;
      if (toBp > fromBp && toBp <= 10000) {
        s.bookDeltaBp += static_cast<uint32_t>(toBp - fromBp);
        s.bookTimedSeconds += secs;
      }
      if (pages > 0) {
        s.bookPages += pages;
        s.bookPageSeconds += secs;
      }
    }

    if (start >= MIN_VALID_EPOCH) {
      const int32_t day = localDayIndex(start, tz);
      if (day >= 0) {
        if (std::find(activeDaysList.begin(), activeDaysList.end(), day) == activeDaysList.end()) {
          activeDaysList.push_back(day);
        }
        if (todayDay >= 0) {
          if (day == todayDay) s.todaySeconds += secs;
          const int32_t age = todayDay - day;
          if (age >= 0 && age < 14) {
            heatSecs[13 - age] += secs;
          }
        }
      }
    }
  }
  file.close();

  for (int i = 0; i < 14; ++i) {
    s.dailyMinutes[i] = static_cast<uint16_t>(std::min<uint32_t>(65535, (heatSecs[i] + 30) / 60));
  }

  s.activeDays = static_cast<uint16_t>(activeDaysList.size());
  if (s.activeDays > 0) {
    s.avgDailySeconds = s.globalSeconds / s.activeDays;
  }

  if (todayDay >= 0 && !activeDaysList.empty()) {
    std::sort(activeDaysList.begin(), activeDaysList.end());
    int32_t cursor = todayDay;
    const bool hasToday = std::binary_search(activeDaysList.begin(), activeDaysList.end(), todayDay);
    if (!hasToday) cursor = todayDay - 1;
    uint16_t streak = 0;
    while (std::binary_search(activeDaysList.begin(), activeDaysList.end(), cursor)) {
      ++streak;
      --cursor;
    }
    s.streakDays = streak;
  }

  return s;
}

std::string formatDurationShort(const uint32_t seconds) {
  char buf[24];
  const uint32_t totalMins = (seconds + 30) / 60;
  const uint32_t hours = totalMins / 60;
  const uint32_t mins = totalMins % 60;
  if (hours == 0) {
    snprintf(buf, sizeof(buf), "%lup", static_cast<unsigned long>(totalMins));
  } else if (mins == 0) {
    snprintf(buf, sizeof(buf), "%luh", static_cast<unsigned long>(hours));
  } else {
    snprintf(buf, sizeof(buf), "%luh%02lup", static_cast<unsigned long>(hours), static_cast<unsigned long>(mins));
  }
  return std::string(buf);
}

}  // namespace readingStats
