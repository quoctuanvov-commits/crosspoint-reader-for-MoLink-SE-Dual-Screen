#pragma once

#include <cstdint>
#include <string>

namespace lunarCalendar {

struct LunarDate {
  int day;
  int month;
  int year;
  bool leap;
  int32_t jd;
};

// Convert Gregorian (dd, mm, yyyy) -> Vietnamese Lunar Date (Ho Ngoc Duc algorithm, UTC+7 default).
LunarDate solarToLunar(int dd, int mm, int yyyy, double timeZone = 7.0);

// Convert Vietnamese Lunar Date -> Julian Day Number (local midnight).
int32_t lunarToJd(int lunarDay, int lunarMonth, int lunarYear, bool lunarLeap = false, double timeZone = 7.0);

// Julian Day Number (at 00:00) for Gregorian date.
int32_t solarToJd(int dd, int mm, int yyyy);

// Can-Chi year string in Vietnamese, e.g. "Bính Ngọ".
std::string yearCanChi(int lunarYear);

// Can-Chi day string in Vietnamese from Julian Day Number.
std::string dayCanChi(int32_t jd);

// Vietnamese weekday label from struct tm::tm_wday (0=CN..6=Thứ Bảy).
const char* weekdayVi(int tmWday);

}  // namespace lunarCalendar
