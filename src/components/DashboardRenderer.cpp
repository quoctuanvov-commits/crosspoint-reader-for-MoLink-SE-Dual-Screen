#include "DashboardRenderer.h"

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <TrustedTime.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>

#include "CrossPointSettings.h"
#include "components/UITheme.h"
#include "components/icons/folder.h"
#include "components/icons/library.h"
#include "components/icons/settings2.h"
#include "components/icons/transfer.h"
#include "fontIds.h"
#include "util/BookProgress.h"
#include "util/LunarCalendar.h"
#include "util/Timezones.h"

namespace dashboardRenderer {
namespace {

constexpr int64_t kMinValidEpoch = 1704067200LL;  // 2024-01-01 00:00:00 UTC

void drawTextRight(const GfxRenderer& renderer, int fontId, int rightX, int y, const char* text,
                   EpdFontFamily::Style style = EpdFontFamily::REGULAR, bool black = true) {
  if (!text || text[0] == '\0') return;
  const int tw = renderer.getTextWidth(fontId, text, style);
  renderer.drawText(fontId, rightX - tw, y, text, black, style);
}

void drawTextCenteredInRect(const GfxRenderer& renderer, int fontId, int x, int y, int w, const char* text,
                            EpdFontFamily::Style style = EpdFontFamily::REGULAR, bool black = true) {
  if (!text || text[0] == '\0') return;
  const int tw = renderer.getTextWidth(fontId, text, style);
  renderer.drawText(fontId, x + (w - tw) / 2, y, text, black, style);
}

int measureBigAsciiWidth(const GfxRenderer& renderer, int fontId, const char* text, int scale256) {
  if (!text || text[0] == '\0') return 0;
  int total = 0;
  for (const char* p = text; *p; ++p) {
    int32_t advFP = 0;
    int top = 0;
    if (renderer.getCodepointMetrics(fontId, static_cast<uint32_t>(static_cast<unsigned char>(*p)), EpdFontFamily::BOLD,
                                     advFP, top)) {
      total += ((advFP * scale256 / 256) + 8) >> 4;
    }
  }
  return total;
}

int drawBigAscii(const GfxRenderer& renderer, int fontId, int x, int topY, const char* text, int scale256) {
  if (!text || text[0] == '\0') return 0;
  int32_t refAdv = 0;
  int capTop = 0;
  if (!renderer.getCodepointMetrics(fontId, '8', EpdFontFamily::BOLD, refAdv, capTop) || capTop <= 0) {
    renderer.drawText(fontId, x, topY, text, true, EpdFontFamily::BOLD);
    return renderer.getTextWidth(fontId, text, EpdFontFamily::BOLD);
  }
  const int baselineY = topY + (capTop * scale256) / 256;
  int curX = x;
  for (const char* p = text; *p; ++p) {
    curX += renderer.drawScaledCodepoint(fontId, static_cast<uint32_t>(static_cast<unsigned char>(*p)),
                                         EpdFontFamily::BOLD, curX, baselineY, scale256);
  }
  return curX - x;
}

void drawBatteryRight(const GfxRenderer& renderer, int rightX, int topY) {
  const uint16_t pct = powerManager.getBatteryPercentage();
  constexpr int battW = 22;
  constexpr int battH = 12;
  const int battX = rightX - battW;
  const int textY = topY + 2;
  const int iconY = renderer.centerIconYToDigits(SMALL_FONT_ID, textY, battH, textY + 5);
  BaseTheme::drawBatteryOutline(renderer, battX, iconY, battW, battH);

  const bool charging = gpio.isUsbConnected();
  const int maxFillW = battW - 5;
  const int fillH = battH - 4;
  int filledW = (pct > 0) ? std::clamp<int>((pct * maxFillW + 50) / 100, 1, maxFillW) : 0;
  if (charging && filledW < maxFillW) {
    filledW = maxFillW;  // Full bar provides clean dark backdrop for white lightning bolt
  }
  if (filledW > 0) {
    renderer.fillRect(battX + 2, iconY + 2, filledW, fillH, true);
  }
  if (charging) {
    BaseTheme::drawBatteryLightningBolt(renderer, battX + (battW - 8) / 2, iconY + 2);
  }

  char pctBuf[10];
  snprintf(pctBuf, sizeof(pctBuf), "%u%%", pct);
  drawTextRight(renderer, SMALL_FONT_ID, battX - 5, topY + 2, pctBuf, EpdFontFamily::REGULAR, true);
}

// Draw clean crisp weather glyph inside box [x..x+size, y..y+size].
void drawWeatherGlyph(const GfxRenderer& renderer, dashboardData::WeatherIcon icon, int x, int y, int size) {
  const int cx = x + size / 2;
  const int cy = y + size / 2;
  const auto drawRing = [&](int rx, int ry, int r) {
    for (int deg = 0; deg < 360; deg += 6) {
      const float rad = deg * 0.01745329f;
      const int px = rx + static_cast<int>(std::lround(std::cos(rad) * r));
      const int py = ry + static_cast<int>(std::lround(std::sin(rad) * r));
      renderer.fillRect(px, py, 2, 2, true);
    }
  };
  const auto drawCloud = [&](int ox, int oy, int w, int h) {
    const int baseH = std::max(8, h * 5 / 9);
    const int baseY = oy + h - baseH;
    renderer.fillRoundedRect(ox, baseY, w, baseH, baseH / 2, Color::White);
    renderer.drawRoundedRect(ox, baseY, w, baseH, 2, baseH / 2, true);
    const int puffR = std::max(5, w / 4);
    renderer.fillRoundedRect(ox + w / 5, oy + h / 6, puffR * 2, puffR * 2, puffR, Color::White);
    renderer.drawRoundedRect(ox + w / 5, oy + h / 6, puffR * 2, puffR * 2, 2, puffR, true);
    const int puffR2 = std::max(4, w / 5);
    renderer.fillRoundedRect(ox + w / 2 - 2, oy + h / 4, puffR2 * 2, puffR2 * 2, puffR2, Color::White);
    renderer.drawRoundedRect(ox + w / 2 - 2, oy + h / 4, puffR2 * 2, puffR2 * 2, 2, puffR2, true);
    // Merge lower cloud cavity cleanly
    renderer.fillRoundedRect(ox + 2, baseY + 2, w - 4, baseH - 4, std::max(2, baseH / 2 - 2), Color::White);
  };
  const auto drawSunRays = [&](int rx, int ry, int rInner, int rOuter) {
    drawRing(rx, ry, rInner);
    for (int i = 0; i < 8; ++i) {
      const float ang = i * 0.785398f;
      const int x0 = rx + static_cast<int>(std::lround(std::cos(ang) * (rInner + 3)));
      const int y0 = ry + static_cast<int>(std::lround(std::sin(ang) * (rInner + 3)));
      const int x1 = rx + static_cast<int>(std::lround(std::cos(ang) * rOuter));
      const int y1 = ry + static_cast<int>(std::lround(std::sin(ang) * rOuter));
      renderer.drawLine(x0, y0, x1, y1, 2, true);
    }
  };

  switch (icon) {
    case dashboardData::WeatherIcon::Sun:
      drawSunRays(cx, cy, size / 5, size / 2 - 3);
      break;
    case dashboardData::WeatherIcon::PartCloud:
      drawSunRays(x + size * 2 / 3, y + size / 3, std::max(4, size / 7), size / 3);
      drawCloud(x + 2, y + size / 3, size - 6, size * 5 / 9);
      break;
    case dashboardData::WeatherIcon::Cloud:
      drawCloud(x + 2, y + size / 4, size - 4, size * 3 / 5);
      break;
    case dashboardData::WeatherIcon::Fog:
      drawCloud(x + 3, y + size / 8, size - 6, size / 2);
      for (int row = 0; row < 3; ++row) {
        const int fy = y + size * 2 / 3 + row * 5;
        renderer.drawLine(x + 4 + (row % 2) * 3, fy, x + size - 5 - ((row + 1) % 2) * 3, fy, 2, true);
      }
      break;
    case dashboardData::WeatherIcon::Rain:
      drawCloud(x + 2, y + 2, size - 4, size * 5 / 9);
      for (int d = 0; d < 3; ++d) {
        const int dx = x + size / 4 + d * (size / 4);
        const int dy = y + size * 2 / 3;
        renderer.drawLine(dx, dy, dx - 4, dy + size / 5, 2, true);
      }
      break;
    case dashboardData::WeatherIcon::Storm:
      drawCloud(x + 2, y + 2, size - 4, size / 2);
      {
        const int lx = cx - 1;
        const int ly = y + size / 2 + 2;
        renderer.drawLine(lx + 4, ly, lx - 3, ly + 8, 2, true);
        renderer.drawLine(lx - 3, ly + 8, lx + 3, ly + 8, 2, true);
        renderer.drawLine(lx + 3, ly + 8, lx - 2, ly + 16, 2, true);
      }
      break;
  }
}

void drawBookCover(const GfxRenderer& renderer, const RecentBook* book, int x, int y, int w, int h) {
  if (book && !book->coverBmpPath.empty()) {
    const std::string candidates[3] = {
        UITheme::getCoverThumbPath(book->coverBmpPath, 140),
        UITheme::getCoverThumbPath(book->coverBmpPath, 178),
        book->coverBmpPath,
    };
    for (const std::string& path : candidates) {
      if (path.empty()) continue;
      HalFile file;
      if (!Storage.openFileForRead("DASH", path, file)) continue;
      Bitmap bitmap(file);
      const bool ok = bitmap.parseHeaders() == BmpReaderError::Ok;
      if (ok) {
        if (bitmap.getWidth() <= w && bitmap.getHeight() <= h) {
          BaseTheme::drawCoverThumbFill(renderer, bitmap, Rect{x, y, w, h});
        } else {
          renderer.drawBitmap(bitmap, x, y, w, h);
        }
        file.close();
        renderer.drawRect(x, y, w, h, true);
        return;
      }
      file.close();
    }
  }
  BaseTheme::drawCoverPlaceholder(renderer, Rect{x, y, w, h});
}

std::string formatPercentBp(const int progressBp) {
  if (progressBp < 0) return "--%";
  const int tenths = (std::clamp(progressBp, 0, 10000) + 5) / 10;
  char buf[16];
  if (tenths % 10 == 0 || tenths >= 1000) {
    snprintf(buf, sizeof(buf), "%d%%", tenths / 10);
  } else {
    snprintf(buf, sizeof(buf), "%d.%d%%", tenths / 10, tenths % 10);
  }
  return buf;
}

}  // namespace

State collectState(const RecentBook* activeBook, const int progressBp, const uint16_t quoteSalt,
                   const bool isSleepScreen) {
  State s;
  s.activeBook = activeBook;
  s.progressBp = (activeBook && progressBp >= 0) ? progressBp : -1;
  s.isSleepScreen = isSleepScreen;

  const auto tzIdx = timezones::activeIndex();
  const int tzMinutes = static_cast<int>(timezones::table()[tzIdx].stdOffsetQ) * 15;

  struct tm localTm{};
  time_t utc = 0;
  if (halClock.utcNow(utc) && utc >= kMinValidEpoch && halClock.localTime(localTm) && (localTm.tm_year + 1900) >= 2024) {
    s.hasClock = true;
  } else {
    const int64_t trusted = trustedtime::trustedNow();
    if (trusted >= kMinValidEpoch) {
      time_t shifted = static_cast<time_t>(trusted + static_cast<int64_t>(tzMinutes) * 60LL);
      gmtime_r(&shifted, &localTm);
      s.hasClock = (localTm.tm_year + 1900) >= 2024;
      utc = static_cast<time_t>(trusted);
    }
  }

  if (s.hasClock) {
    s.tmWday = localTm.tm_wday;
    s.day = localTm.tm_mday;
    s.month = localTm.tm_mon + 1;
    s.year = localTm.tm_year + 1900;
    s.hour = localTm.tm_hour;
    s.minute = localTm.tm_min;
  }

  s.config = dashboardData::loadConfig(true);
  s.weather = dashboardData::loadCachedWeather();
  s.stats = readingStats::compute(activeBook ? activeBook->path : std::string(), static_cast<int64_t>(utc), tzMinutes);

  const int32_t todayJd = s.hasClock ? lunarCalendar::solarToJd(s.day, s.month, s.year) : 2461000;
  if (s.hasClock) {
    s.events = dashboardData::loadUpcomingEvents(s.day, s.month, s.year, 3);
  }
  s.quote = dashboardData::pickQuote(todayJd, quoteSalt, s.config.mixClippings);
  return s;
}

void render(GfxRenderer& renderer, const State& state, const bool clearScreenFirst) {
  if (clearScreenFirst) {
    renderer.clearScreen();
  }

  const Rect area = UITheme::getContentArea(renderer);
  constexpr int pad = 16;
  const int x = area.x + pad;
  const int w = area.width - 2 * pad;
  int curY = area.y + 8;

  // ---------------------------------------------------------------------------
  // Top Status Bar: Time + City left, Battery right
  // ---------------------------------------------------------------------------
  char topLeft[64];
  if (state.hasClock) {
    snprintf(topLeft, sizeof(topLeft), "%02d:%02d  ·  %s", state.hour, state.minute, state.config.city.c_str());
  } else {
    snprintf(topLeft, sizeof(topLeft), "--:--  ·  %s", state.config.city.c_str());
  }
  const std::string leftTrunc = renderer.truncatedText(UI_10_FONT_ID, topLeft, w - 110, EpdFontFamily::BOLD);
  renderer.drawText(UI_10_FONT_ID, x, curY, leftTrunc.c_str(), true, EpdFontFamily::BOLD);
  drawBatteryRight(renderer, x + w, curY + 1);
  curY += renderer.getLineHeight(UI_10_FONT_ID) + 5;
  renderer.drawLine(x, curY, x + w, curY, true);
  curY += 10;

  // ---------------------------------------------------------------------------
  // Zone 1: Active Book Hero (open borderless layout, zero overlap guarantee)
  // ---------------------------------------------------------------------------
  const int smallLh = renderer.getLineHeight(SMALL_FONT_ID);
  const bool bookSelected = !state.isSleepScreen && state.selectedIndex == 0;
  constexpr int covW = 88;
  constexpr int covH = 132;
  const int covX = x;
  const int covY = curY;
  if (bookSelected) {
    renderer.fillRoundedRect(x - 8, covY + 4, 4, covH - 8, 2, Color::Black);
  }
  drawBookCover(renderer, state.activeBook, covX, covY, covW, covH);

  const int infoX = covX + covW + 14;
  const int infoW = x + w - infoX;
  int infoY = covY;

  const int pillH = std::max(20, smallLh + 2);
  const int labelTextY = infoY + (pillH - smallLh) / 2;
  const char* bookTag = state.activeBook ? "ĐANG ĐỌC" : "THƯ VIỆN SÁCH";
  renderer.drawText(SMALL_FONT_ID, infoX, labelTextY, bookTag, true);
  if (!state.isSleepScreen && state.activeBook) {
    const char* actionTag = "ĐỌC TIẾP";
    const int tagW = renderer.getTextWidth(SMALL_FONT_ID, actionTag) + 18;
    const int tagX = x + w - tagW;
    if (bookSelected) {
      renderer.fillRoundedRect(tagX, infoY, tagW, pillH, 6, Color::Black);
      renderer.drawText(SMALL_FONT_ID, tagX + 9, labelTextY, actionTag, false);
    } else {
      renderer.drawRoundedRect(tagX, infoY, tagW, pillH, 1, 6, true);
      renderer.drawText(SMALL_FONT_ID, tagX + 9, labelTextY, actionTag, true);
    }
  }
  infoY += pillH + 5;

  if (state.activeBook) {
    // Anchor progress block cleanly at the bottom of the cover height.
    constexpr int pctBarH = 6;
    const int pctBarY = covY + covH - pctBarH;
    const int pctTextY = pctBarY - smallLh - 3;
    const int metaBottomLimit = pctTextY - 4;

    const int titleLh = renderer.getLineHeight(UI_12_FONT_ID);
    const int authorLh = renderer.getLineHeight(UI_10_FONT_ID);
    const bool hasAuthor = !state.activeBook->author.empty();
    const int availH = metaBottomLimit - infoY;
    const int maxTitleLines = (2 * titleLh <= availH) ? 2 : 1;

    const auto titleLines = renderer.wrappedText(UI_12_FONT_ID, state.activeBook->title.c_str(), infoW,
                                                 maxTitleLines, EpdFontFamily::BOLD);
    for (const auto& line : titleLines) {
      if (infoY + titleLh > metaBottomLimit) break;
      renderer.drawText(UI_12_FONT_ID, infoX, infoY, line.c_str(), true, EpdFontFamily::BOLD);
      infoY += titleLh;
    }
    if (hasAuthor && infoY + authorLh + 2 <= metaBottomLimit) {
      const std::string author = renderer.truncatedText(UI_10_FONT_ID, state.activeBook->author.c_str(), infoW);
      renderer.drawText(UI_10_FONT_ID, infoX, infoY + 2, author.c_str(), true);
    }

    const std::string pctStr = "Tiến độ: " + formatPercentBp(state.progressBp);
    renderer.drawText(SMALL_FONT_ID, infoX, pctTextY, pctStr.c_str(), true);

    const int32_t etaSec = state.stats.estimatedSecondsLeft(state.progressBp);
    if (etaSec > 0) {
      const std::string etaRight = "Còn ~" + readingStats::formatDurationShort(static_cast<uint32_t>(etaSec));
      drawTextRight(renderer, SMALL_FONT_ID, x + w, pctTextY, etaRight.c_str(), EpdFontFamily::REGULAR, true);
    }

    renderer.drawRoundedRect(infoX, pctBarY, infoW, pctBarH, 1, 3, true);
    if (state.progressBp > 0) {
      const int fillW = std::max(4, (infoW - 2) * std::clamp(state.progressBp, 0, 10000) / 10000);
      renderer.fillRoundedRect(infoX + 1, pctBarY + 1, fillW, pctBarH - 2, 2, Color::Black);
    }
  } else {
    renderer.drawText(UI_12_FONT_ID, infoX, infoY + 6, "Chưa có sách đang mở", true, EpdFontFamily::BOLD);
    const auto hintLines = renderer.wrappedText(UI_10_FONT_ID, "Chọn sách từ Thư viện hoặc Tệp bên dưới.", infoW, 2);
    int hy = infoY + renderer.getLineHeight(UI_12_FONT_ID) + 12;
    for (const auto& hl : hintLines) {
      renderer.drawText(UI_10_FONT_ID, infoX, hy, hl.c_str(), true);
      hy += renderer.getLineHeight(UI_10_FONT_ID);
    }
  }

  // Open 4-column metric strip directly below cover
  const int metricTop = covY + covH + 10;
  renderer.drawLine(x, metricTop, x + w, metricTop, true);
  const int colW = w / 4;
  const int lblY = metricTop + 6;
  const int valY = lblY + renderer.getLineHeight(SMALL_FONT_ID) + 2;
  const int valBottom = valY + renderer.getLineHeight(UI_10_FONT_ID);

  char paceBuf[24];
  const float ppm = state.stats.pagesPerMinute();
  if (ppm > 0.05f) {
    snprintf(paceBuf, sizeof(paceBuf), "%.1f tr/p", ppm);
  } else {
    snprintf(paceBuf, sizeof(paceBuf), "-- tr/p");
  }
  const int32_t etaSec = state.stats.estimatedSecondsLeft(state.progressBp);
  const std::string etaBuf = etaSec >= 0 ? readingStats::formatDurationShort(static_cast<uint32_t>(etaSec)) : "--";
  const std::string bookTimeBuf =
      state.stats.bookSeconds > 0 ? readingStats::formatDurationShort(state.stats.bookSeconds) : "0p";
  const std::string avgBuf =
      state.stats.avgDailySeconds > 0 ? readingStats::formatDurationShort(state.stats.avgDailySeconds) : "0p";

  const char* metricLabels[4] = {"Tốc độ", "Còn lại", "Đã đọc", "TB/ngày"};
  const std::string metricVals[4] = {paceBuf, etaBuf, bookTimeBuf, avgBuf};
  for (int c = 0; c < 4; ++c) {
    const int cx = x + c * colW;
    if (c > 0) {
      renderer.drawLine(cx, metricTop + 8, cx, valBottom - 2, true);
    }
    drawTextCenteredInRect(renderer, SMALL_FONT_ID, cx, lblY, colW, metricLabels[c]);
    const std::string vTrunc = renderer.truncatedText(UI_10_FONT_ID, metricVals[c].c_str(), colW - 6, EpdFontFamily::BOLD);
    drawTextCenteredInRect(renderer, UI_10_FONT_ID, cx, valY, colW, vTrunc.c_str(), EpdFontFamily::BOLD);
  }
  curY = valBottom + 8;
  renderer.drawLine(x, curY, x + w, curY, true);
  curY += 10;

  // ---------------------------------------------------------------------------
  // Zone 2: Calendar (left) & Countdowns (right) — open borderless split
  // ---------------------------------------------------------------------------
  constexpr int calBlockH = 148;
  constexpr int calW = 166;
  const int split1X = x + calW + 10;
  const int evX = split1X + 12;
  const int evW = x + w - evX;

  renderer.drawLine(split1X, curY + 2, split1X, curY + calBlockH - 4, true);

  const int wdPillH = std::max(20, smallLh + 3);
  if (state.hasClock) {
    renderer.fillRoundedRect(x + 10, curY, calW - 20, wdPillH, 6, Color::Black);
    drawTextCenteredInRect(renderer, SMALL_FONT_ID, x, curY + (wdPillH - smallLh) / 2, calW,
                           lunarCalendar::weekdayVi(state.tmWday), EpdFontFamily::BOLD, false);

    char dayStr[8];
    snprintf(dayStr, sizeof(dayStr), "%d", state.day);
    constexpr int dayScale = 384;  // ~29px tall crisp digits
    const int dayTopY = curY + wdPillH + 5;
    const int dayW = measureBigAsciiWidth(renderer, NOTOSANS_18_FONT_ID, dayStr, dayScale);
    drawBigAscii(renderer, NOTOSANS_18_FONT_ID, x + (calW - dayW) / 2, dayTopY, dayStr, dayScale);

    char monYr[24];
    snprintf(monYr, sizeof(monYr), "Tháng %d/%d", state.month, state.year);
    const int monY = dayTopY + 34;
    const int monFont = (renderer.getTextWidth(UI_10_FONT_ID, monYr) <= calW - 6) ? UI_10_FONT_ID : SMALL_FONT_ID;
    drawTextCenteredInRect(renderer, monFont, x, monY, calW, monYr, EpdFontFamily::REGULAR, true);

    const int divY = monY + renderer.getLineHeight(monFont) + 4;
    renderer.drawLine(x + 22, divY, x + calW - 22, divY, true);

    const auto lunar = lunarCalendar::solarToLunar(state.day, state.month, state.year);
    char lunDate[32];
    snprintf(lunDate, sizeof(lunDate), "Âm: %02d/%02d%s", lunar.day, lunar.month, lunar.leap ? " (nh)" : "");
    const int lunY = divY + 4;
    drawTextCenteredInRect(renderer, UI_10_FONT_ID, x, lunY, calW, lunDate, EpdFontFamily::BOLD, true);

    const std::string canChi = lunarCalendar::dayCanChi(lunar.jd) + " · " + lunarCalendar::yearCanChi(lunar.year);
    const std::string ccTrunc = renderer.truncatedText(SMALL_FONT_ID, canChi.c_str(), calW - 2);
    drawTextCenteredInRect(renderer, SMALL_FONT_ID, x, lunY + renderer.getLineHeight(UI_10_FONT_ID) - 1, calW,
                           ccTrunc.c_str(), EpdFontFamily::REGULAR, true);
  } else {
    renderer.fillRoundedRect(x + 10, curY, calW - 20, wdPillH, 6, Color::Black);
    drawTextCenteredInRect(renderer, SMALL_FONT_ID, x, curY + (wdPillH - smallLh) / 2, calW, "LỊCH HÔM NAY",
                           EpdFontFamily::BOLD, false);
    drawTextCenteredInRect(renderer, UI_12_FONT_ID, x, curY + 56, calW, "Chưa có giờ", EpdFontFamily::BOLD, true);
    drawTextCenteredInRect(renderer, SMALL_FONT_ID, x, curY + 88, calW, "Bấm Thời tiết để sync",
                           EpdFontFamily::REGULAR, true);
  }

  renderer.drawText(SMALL_FONT_ID, evX, curY + 2, "SỰ KIỆN SẮP TỚI", true);
  if (!state.hasClock || state.events.empty()) {
    const char* msg = state.hasClock ? "Chưa có sự kiện" : "Chưa đồng bộ ngày giờ";
    drawTextCenteredInRect(renderer, UI_10_FONT_ID, evX, curY + 62, evW, msg);
  } else {
    int ey = curY + smallLh + 6;
    const int rowH = std::max(38, (calBlockH - smallLh - 4) / 3);
    for (size_t i = 0; i < state.events.size() && i < 3; ++i) {
      const auto& ev = state.events[i];
      char badge[20];
      if (ev.daysLeft == 0) {
        snprintf(badge, sizeof(badge), "Hôm nay");
      } else {
        snprintf(badge, sizeof(badge), "%ld ngày", static_cast<long>(ev.daysLeft));
      }
      int rightReserve = 0;
      if (ev.daysLeft == 0) {
        const int pillW = renderer.getTextWidth(SMALL_FONT_ID, badge) + 12;
        const int pillX = evX + evW - pillW;
        renderer.fillRoundedRect(pillX, ey + 5, pillW, 20, 5, Color::Black);
        drawTextCenteredInRect(renderer, SMALL_FONT_ID, pillX, ey + 7, pillW, badge, EpdFontFamily::REGULAR, false);
        rightReserve = pillW + 8;
      } else {
        const int bw = renderer.getTextWidth(SMALL_FONT_ID, badge, EpdFontFamily::BOLD);
        drawTextRight(renderer, SMALL_FONT_ID, evX + evW, ey + 6, badge, EpdFontFamily::BOLD, true);
        rightReserve = bw + 8;
      }

      const int nameMaxW = evW - rightReserve;
      const std::string evName = renderer.truncatedText(SMALL_FONT_ID, ev.name.c_str(), nameMaxW, EpdFontFamily::BOLD);
      renderer.drawText(SMALL_FONT_ID, evX, ey, evName.c_str(), true, EpdFontFamily::BOLD);

      char sub[28];
      snprintf(sub, sizeof(sub), "%02d/%02d %s", ev.day, ev.month, ev.isLunar ? "Âm lịch" : "Dương lịch");
      renderer.drawText(SMALL_FONT_ID, evX, ey + smallLh - 2, sub, true);
      ey += rowH;
    }
  }
  curY += calBlockH + 8;
  renderer.drawLine(x, curY, x + w, curY, true);
  curY += 10;

  // ---------------------------------------------------------------------------
  // Zone 3: Weather (left) & Reading Habit (right) — calm open split
  // ---------------------------------------------------------------------------
  constexpr int midBlockH = 122;
  constexpr int wW = 216;
  const int split2X = x + wW + 10;
  const int hX = split2X + 12;
  const int hW = x + w - hX;

  renderer.drawLine(split2X, curY + 2, split2X, curY + midBlockH - 4, true);

  const std::string cityTrunc = renderer.truncatedText(UI_10_FONT_ID, state.config.city.c_str(), 116, EpdFontFamily::BOLD);
  renderer.drawText(UI_10_FONT_ID, x, curY, cityTrunc.c_str(), true, EpdFontFamily::BOLD);
  if (state.weather.valid) {
    drawTextRight(renderer, SMALL_FONT_ID, x + wW, curY + 2,
                  dashboardData::weatherDescriptionVi(state.weather.weatherCode));
  }

  if (state.weather.valid) {
    drawWeatherGlyph(renderer, dashboardData::weatherIconForCode(state.weather.weatherCode), x + 2, curY + 28, 38);

    char tempNum[12];
    snprintf(tempNum, sizeof(tempNum), "%d", static_cast<int>(std::lround(state.weather.tempC)));
    const int tx = x + 52;
    const int ty = curY + 28;
    constexpr int tempScale = 448;
    const int numW = drawBigAscii(renderer, NOTOSANS_18_FONT_ID, tx, ty, tempNum, tempScale);
    renderer.drawRoundedRect(tx + numW + 2, ty + 2, 6, 6, 1, 3, true);
    renderer.drawText(UI_12_FONT_ID, tx + numW + 10, ty + 2, "C", true, EpdFontFamily::BOLD);

    char rangeStr[48];
    snprintf(rangeStr, sizeof(rangeStr), "%d°–%d° · Cảm nhận %d°", state.weather.tempMin, state.weather.tempMax,
             static_cast<int>(std::lround(state.weather.feelsLikeC)));
    const std::string rTrunc = renderer.truncatedText(SMALL_FONT_ID, rangeStr, wW);
    renderer.drawText(SMALL_FONT_ID, x, curY + 78, rTrunc.c_str(), true);

    char humStr[40];
    snprintf(humStr, sizeof(humStr), "Mưa %d%% · Độ ẩm %d%%", state.weather.precipProb, state.weather.humidity);
    renderer.drawText(SMALL_FONT_ID, x, curY + 97, humStr, true);
  } else {
    drawWeatherGlyph(renderer, dashboardData::WeatherIcon::PartCloud, x + 2, curY + 32, 36);
    renderer.drawText(UI_10_FONT_ID, x + 46, curY + 32, "Chưa có thời tiết", true, EpdFontFamily::BOLD);
    const auto wLines =
        renderer.wrappedText(SMALL_FONT_ID, "Chọn Thời tiết bên dưới để cập nhật.", wW - 48, 3);
    int wy = curY + 56;
    for (const auto& wl : wLines) {
      renderer.drawText(SMALL_FONT_ID, x + 46, wy, wl.c_str(), true);
      wy += renderer.getLineHeight(SMALL_FONT_ID);
    }
  }

  // Right column: Streak + Goal Bar + Quiet 14-day Reading Bars
  char streakTitle[32];
  snprintf(streakTitle, sizeof(streakTitle), "CHUỖI %u NGÀY", state.stats.streakDays);
  renderer.drawText(SMALL_FONT_ID, hX, curY + 2, streakTitle, true);

  const uint16_t todayMin = static_cast<uint16_t>(state.stats.todaySeconds / 60);
  const uint16_t goalMin = std::max<uint16_t>(5, state.config.dailyGoalMinutes);
  char goalLabel[20];
  snprintf(goalLabel, sizeof(goalLabel), "%up/%up", todayMin, goalMin);
  drawTextRight(renderer, SMALL_FONT_ID, hX + hW, curY + 2, goalLabel);

  renderer.drawRoundedRect(hX, curY + 22, hW, 5, 1, 2, true);
  if (todayMin > 0) {
    const int gFill = std::clamp<int>(todayMin * (hW - 2) / goalMin, 3, hW - 2);
    renderer.fillRoundedRect(hX + 1, curY + 23, gFill, 3, 1, Color::Black);
  }

  renderer.drawText(SMALL_FONT_ID, hX, curY + 34, "14 ngày gần nhất", true);

  constexpr int nDays = 14;
  constexpr int barW = 10;
  constexpr int barGap = 4;
  const int chartTotalW = nDays * barW + (nDays - 1) * barGap;
  const int chartX0 = hX + (hW - chartTotalW) / 2;
  const int chartBaseY = curY + midBlockH - 14;
  constexpr int maxBarH = 52;

  uint16_t maxMin = goalMin;
  for (int i = 0; i < nDays; ++i) {
    maxMin = std::max(maxMin, state.stats.dailyMinutes[i]);
  }
  renderer.drawLine(chartX0, chartBaseY, chartX0 + chartTotalW, chartBaseY, true);
  for (int i = 0; i < nDays; ++i) {
    const int bx = chartX0 + i * (barW + barGap);
    const uint16_t mins = state.stats.dailyMinutes[i];
    if (mins > 0) {
      const int bh = std::clamp<int>(mins * maxBarH / maxMin, 5, maxBarH);
      if (mins >= goalMin) {
        renderer.fillRect(bx + 1, chartBaseY - bh, barW - 2, bh, true);
      } else {
        renderer.drawRect(bx + 1, chartBaseY - bh, barW - 2, bh, true);
        renderer.fillRect(bx + 3, chartBaseY - bh + 2, barW - 6, std::max(1, bh / 2), true);
      }
    } else {
      renderer.fillRect(bx + 3, chartBaseY - 2, barW - 6, 2, true);
    }
    if (i == nDays - 1) {
      renderer.fillRect(bx + 2, chartBaseY + 4, barW - 4, 3, true);
    }
  }
  curY += midBlockH + 8;
  renderer.drawLine(x, curY, x + w, curY, true);
  curY += 10;

  // ---------------------------------------------------------------------------
  // Zone 4: Daily Quote (open editorial block with left accent bar)
  // ---------------------------------------------------------------------------
  const int remainingBottom = area.y + area.height - curY;
  const int footerH = state.isSleepScreen ? 46 : 74;
  const int quoteBlockH = std::clamp(remainingBottom - footerH - 16, 86, 192);
  renderer.fillRoundedRect(x, curY + 2, 3, quoteBlockH - 6, 1, Color::Black);

  const int qx = x + 14;
  const int qw = w - 16;
  const int qLineH = renderer.getLineHeight(UI_10_FONT_ID);
  const int authorLineH = renderer.getLineHeight(UI_10_FONT_ID);
  const int maxQLines = std::max(2, (quoteBlockH - authorLineH - 12) / qLineH);
  const std::string qDisplay = "“" + state.quote.text + "”";
  const auto qLines = renderer.wrappedText(UI_10_FONT_ID, qDisplay.c_str(), qw, maxQLines);
  int qy = curY + 2;
  for (const auto& line : qLines) {
    renderer.drawText(UI_10_FONT_ID, qx, qy, line.c_str(), true);
    qy += qLineH;
  }

  const std::string authorLine = "— " + state.quote.author;
  const std::string aTrunc = renderer.truncatedText(UI_10_FONT_ID, authorLine.c_str(), qw, EpdFontFamily::BOLD);
  const int authorY = curY + quoteBlockH - authorLineH - 2;
  drawTextRight(renderer, UI_10_FONT_ID, x + w, authorY, aTrunc.c_str(), EpdFontFamily::BOLD);
  curY += quoteBlockH + 8;

  renderer.drawLine(x, curY, x + w, curY, true);
  curY += 8;

  // ---------------------------------------------------------------------------
  // Zone 5: Bottom Action Dock (Home) OR Calm Sleep Lock Strip (SleepScreen)
  // ---------------------------------------------------------------------------
  if (state.isSleepScreen) {
    const int stripH = std::min(36, std::max(28, area.y + area.height - curY - 4));
    const int textY = curY + (stripH - smallLh) / 2;
    const char* leftLabel = gpio.isUsbConnected() ? "MÀN CHỜ · ĐANG SẠC" : "MÀN HÌNH CHỜ";
    renderer.drawText(SMALL_FONT_ID, x, textY, leftLabel, true, EpdFontFamily::BOLD);
    drawTextRight(renderer, SMALL_FONT_ID, x + w, textY, "Nhấn Nguồn để mở");
    return;
  }

  constexpr int dockCount = 5;
  constexpr int dockGap = 4;
  const int tileW = (w - (dockCount - 1) * dockGap) / dockCount;
  const int tileH = 44;
  const int tileStartX = x + (w - (dockCount * tileW + (dockCount - 1) * dockGap)) / 2;

  struct DockSpec {
    Action action;
    const uint8_t* icon;
  };
  constexpr DockSpec kDock[dockCount] = {
      {Action::BrowseFiles, FolderIcon},
      {Action::Library, LibraryIcon},
      {Action::SyncWeather, nullptr},
      {Action::FileTransfer, TransferIcon},
      {Action::Settings, Settings2Icon},
  };

  for (int i = 0; i < dockCount; ++i) {
    const int tx = tileStartX + i * (tileW + dockGap);
    const bool selected = state.selectedIndex == static_cast<uint8_t>(kDock[i].action);
    if (selected) {
      // Crisp 2px rounded frame on pure White background; active icon name renders on OLED below
      renderer.drawRoundedRect(tx, curY, tileW, tileH, 2, 8, true);
      renderer.fillRect(tx + 14, curY + 2, tileW - 28, 3, true);
    }
    const int iconX = tx + (tileW - 32) / 2;
    const int iconY = curY + (tileH - 32) / 2;
    if (kDock[i].icon != nullptr) {
      renderer.drawIcon(kDock[i].icon, iconX, iconY, 32);
    } else {
      drawWeatherGlyph(renderer, dashboardData::WeatherIcon::PartCloud, iconX, iconY, 32);
    }
  }

  const int hintY = curY + tileH + 6;
  const char* footer = state.statusBanner.empty() ? "Lên/Xuống: Chọn · Giữa: Mở · ×2 Giữa: Đổi câu"
                                                  : state.statusBanner.c_str();
  const std::string fTrunc = renderer.truncatedText(SMALL_FONT_ID, footer, w);
  drawTextCenteredInRect(renderer, SMALL_FONT_ID, x, hintY, w, fTrunc.c_str());
}

}  // namespace dashboardRenderer
