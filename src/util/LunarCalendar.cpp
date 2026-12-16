#include "LunarCalendar.h"

#include <cmath>

namespace lunarCalendar {
namespace {

constexpr double PI = 3.14159265358979323846;

int32_t INT(const double d) { return static_cast<int32_t>(std::floor(d)); }

// Compute Julian Day Number of the k-th new moon after Jan 1, 1900 13:51 GMT.
double newMoon(const int32_t k) {
  const double T = k / 1236.85;
  const double T2 = T * T;
  const double T3 = T2 * T;
  const double dr = PI / 180.0;
  double Jd1 = 2415020.75933 + 29.53058868 * k + 0.0001178 * T2 - 0.000000155 * T3;
  Jd1 = Jd1 + 0.00033 * std::sin((166.56 + 132.87 * T - 0.009173 * T2) * dr);
  const double M = 359.2242 + 29.10535608 * k - 0.0000333 * T2 - 0.00000347 * T3;
  const double Mpr = 306.0253 + 385.81691806 * k + 0.0107306 * T2 + 0.00001236 * T3;
  const double F = 21.2964 + 390.67050646 * k - 0.0016528 * T2 - 0.00000239 * T3;
  double C1 = (0.1734 - 0.000393 * T) * std::sin(M * dr) + 0.0021 * std::sin(2 * dr * M);
  C1 = C1 - 0.4068 * std::sin(Mpr * dr) + 0.0161 * std::sin(dr * 2 * Mpr);
  C1 = C1 - 0.0004 * std::sin(dr * 3 * Mpr);
  C1 = C1 + 0.0104 * std::sin(dr * 2 * F) - 0.0051 * std::sin(dr * (M + Mpr));
  C1 = C1 - 0.0074 * std::sin(dr * (M - Mpr)) + 0.0004 * std::sin(dr * (2 * F + M));
  C1 = C1 - 0.0004 * std::sin(dr * (2 * F - M)) - 0.0006 * std::sin(dr * (2 * F + Mpr));
  C1 = C1 + 0.0010 * std::sin(dr * (2 * F - Mpr)) + 0.0005 * std::sin(dr * (2 * Mpr + M));
  double deltat = 0.0;
  if (T < -11) {
    deltat = 0.001 + 0.000839 * T + 0.0002261 * T2 - 0.00000845 * T3 - 0.000000081 * T * T3;
  } else {
    deltat = -0.000278 + 0.000265 * T + 0.000262 * T2;
  }
  return Jd1 + C1 - deltat;
}

// Sun longitude at Julian Day (0..11 sections of 30 degrees).
double sunLongitude(const double jdn) {
  const double T = (jdn - 2451545.0) / 36525.0;
  const double T2 = T * T;
  const double dr = PI / 180.0;
  const double M = 357.52910 + 35999.05030 * T - 0.0001559 * T2 - 0.00000048 * T * T2;
  const double L0 = 280.46645 + 36000.76983 * T + 0.0003032 * T2;
  double DL = (1.914600 - 0.004817 * T - 0.000014 * T2) * std::sin(dr * M);
  DL = DL + (0.019993 - 0.000101 * T) * std::sin(dr * 2 * M) + 0.000290 * std::sin(dr * 3 * M);
  double L = (L0 + DL) * dr;
  L = L - PI * 2 * INT(L / (PI * 2));
  return L;
}

int getSunLongitude(const int32_t dayNumber, const double timeZone) {
  return INT(sunLongitude(dayNumber - 0.5 - timeZone / 24.0) / PI * 6.0);
}

int32_t getNewMoonDay(const int32_t k, const double timeZone) {
  return INT(newMoon(k) + 0.5 + timeZone / 24.0);
}

int32_t getLunarMonth11(const int yy, const double timeZone) {
  const int32_t off = solarToJd(31, 12, yy) - 2415021;
  const int32_t k = INT(off / 29.530588853);
  int32_t nm = getNewMoonDay(k, timeZone);
  const int sunLong = getSunLongitude(nm, timeZone);
  if (sunLong >= 9) {
    nm = getNewMoonDay(k - 1, timeZone);
  }
  return nm;
}

int getLeapMonthOffset(const int32_t a11, const double timeZone) {
  const int32_t k = INT((a11 - 2415021.076998695) / 29.530588853 + 0.5);
  int last = 0;
  int i = 1;
  int arc = getSunLongitude(getNewMoonDay(k + i, timeZone), timeZone);
  do {
    last = arc;
    ++i;
    arc = getSunLongitude(getNewMoonDay(k + i, timeZone), timeZone);
  } while (arc != last && i < 14);
  return i - 1;
}

}  // namespace

int32_t solarToJd(const int dd, const int mm, const int yyyy) {
  const int a = (14 - mm) / 12;
  const int y = yyyy + 4800 - a;
  const int m = mm + 12 * a - 3;
  int32_t jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045;
  if (jd < 2299161) {
    jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - 32083;
  }
  return jd;
}

LunarDate solarToLunar(const int dd, const int mm, const int yyyy, const double timeZone) {
  const int32_t dayNumber = solarToJd(dd, mm, yyyy);
  const int32_t k = INT((dayNumber - 2415021.076998695) / 29.530588853);
  int32_t monthStart = getNewMoonDay(k + 1, timeZone);
  if (monthStart > dayNumber) {
    monthStart = getNewMoonDay(k, timeZone);
  }
  int32_t a11 = getLunarMonth11(yyyy, timeZone);
  int32_t b11 = a11;
  int lunarYear = yyyy;
  if (a11 >= monthStart) {
    lunarYear = yyyy;
    a11 = getLunarMonth11(yyyy - 1, timeZone);
  } else {
    lunarYear = yyyy + 1;
    b11 = getLunarMonth11(yyyy + 1, timeZone);
  }
  const int lunarDay = static_cast<int>(dayNumber - monthStart + 1);
  const int diff = static_cast<int>((monthStart - a11) / 29);
  bool lunarLeap = false;
  int lunarMonth = diff + 11;
  if (b11 - a11 > 365) {
    const int leapMonthDiff = getLeapMonthOffset(a11, timeZone);
    if (diff >= leapMonthDiff) {
      lunarMonth = diff + 10;
      if (diff == leapMonthDiff) {
        lunarLeap = true;
      }
    }
  }
  if (lunarMonth > 12) lunarMonth -= 12;
  if (lunarMonth >= 11 && diff < 4) lunarYear -= 1;
  return {lunarDay, lunarMonth, lunarYear, lunarLeap, dayNumber};
}

int32_t lunarToJd(const int lunarDay, const int lunarMonth, const int lunarYear, const bool lunarLeap,
                  const double timeZone) {
  int32_t a11, b11;
  if (lunarMonth < 11) {
    a11 = getLunarMonth11(lunarYear - 1, timeZone);
    b11 = getLunarMonth11(lunarYear, timeZone);
  } else {
    a11 = getLunarMonth11(lunarYear, timeZone);
    b11 = getLunarMonth11(lunarYear + 1, timeZone);
  }
  const int32_t k = INT(0.5 + (a11 - 2415021.076998695) / 29.530588853);
  int off = lunarMonth - 11;
  if (off < 0) off += 12;
  if (b11 - a11 > 365) {
    const int leapOff = getLeapMonthOffset(a11, timeZone);
    int leapMonth = leapOff - 2;
    if (leapMonth < 0) leapMonth += 12;
    if (lunarLeap && lunarMonth != leapMonth) return 0;
    if (lunarLeap || off >= leapOff) off += 1;
  }
  const int32_t monthStart = getNewMoonDay(k + off, timeZone);
  return monthStart + lunarDay - 1;
}

std::string yearCanChi(const int lunarYear) {
  static constexpr const char* CAN[] = {"Giáp", "Ất", "Bính", "Đinh", "Mậu",
                                        "Kỷ",  "Canh", "Tân",  "Nhâm", "Quý"};
  static constexpr const char* CHI[] = {"Tý",  "Sửu", "Dần",  "Mão", "Thìn", "Tỵ",
                                        "Ngọ", "Mùi", "Thân", "Dậu", "Tuất", "Hợi"};
  const int canIdx = ((lunarYear + 6) % 10 + 10) % 10;
  const int chiIdx = ((lunarYear + 8) % 12 + 12) % 12;
  return std::string(CAN[canIdx]) + " " + CHI[chiIdx];
}

std::string dayCanChi(const int32_t jd) {
  static constexpr const char* CAN[] = {"Giáp", "Ất", "Bính", "Đinh", "Mậu",
                                        "Kỷ",  "Canh", "Tân",  "Nhâm", "Quý"};
  static constexpr const char* CHI[] = {"Tý",  "Sửu", "Dần",  "Mão", "Thìn", "Tỵ",
                                        "Ngọ", "Mùi", "Thân", "Dậu", "Tuất", "Hợi"};
  const int canIdx = ((jd + 9) % 10 + 10) % 10;
  const int chiIdx = ((jd + 1) % 12 + 12) % 12;
  return std::string(CAN[canIdx]) + " " + CHI[chiIdx];
}

const char* weekdayVi(const int tmWday) {
  static constexpr const char* DAYS[] = {"Chủ Nhật", "Thứ Hai",  "Thứ Ba", "Thứ Tư",
                                         "Thứ Năm",  "Thứ Sáu",  "Thứ Bảy"};
  return (tmWday >= 0 && tmWday < 7) ? DAYS[tmWday] : "";
}

}  // namespace lunarCalendar
