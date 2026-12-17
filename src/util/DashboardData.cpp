#include "DashboardData.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>
#include <TrustedTime.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "LunarCalendar.h"
#include "WifiCredentialStore.h"
#include "network/HttpDownloader.h"

namespace dashboardData {
namespace {

constexpr char DASH_DIR[] = "/dashboard";
constexpr char CONFIG_PATH[] = "/dashboard/config.json";
constexpr char EVENTS_PATH[] = "/dashboard/events.json";
constexpr char QUOTES_PATH[] = "/dashboard/quotes.txt";
constexpr char OLED_PATH[] = "/dashboard/oled.txt";
constexpr char DEFAULT_OLED_BANNER[] = "Molink SE Dual Screen · CrossPoint Reader";
constexpr char CLIPPINGS_PATH[] = "/My Clippings.txt";
constexpr char WEATHER_CACHE_PATH[] = "/.crosspoint/weather_cache.json";

struct BuiltinQuote {
  const char* text;
  const char* author;
};

constexpr BuiltinQuote BUILTIN_QUOTES[] = {
    {"Không có gì quý hơn độc lập, tự do.", "Hồ Chí Minh"},
    {"Đem đại nghĩa để thắng hung tàn, lấy chí nhân để thay cường bạo.", "Nguyễn Trãi"},
    {"Chữ tâm kia mới bằng ba chữ tài.", "Nguyễn Du"},
    {"Phi trí bất hưng.", "Lê Quý Đôn"},
    {"Lương y như từ mẫu.", "Hải Thượng Lãn Ông"},
    {"Đọc một cuốn sách hay cũng như trò chuyện với một người bạn thông minh.", "Ngạn ngữ"},
    {"Tri thức là sức mạnh.", "Francis Bacon"},
    {"Hãy tự mình trở thành sự thay đổi mà bạn muốn thấy trên thế giới.", "Mahatma Gandhi"},
    {"Chúng ta không nhìn thế giới như nó vốn có, mà nhìn như chính chúng ta vốn là.", "Anaïs Nin"},
    {"Học không biết chán, dạy người không biết mỏi.", "Khổng Tử"},
    {"Hành trình vạn dặm bắt đầu từ một bước chân.", "Lão Tử"},
    {"Biết người là khôn, biết mình là sáng.", "Lão Tử"},
    {"Cuộc đời bạn được nhuộm màu bởi chính những suy nghĩ của bạn.", "Marcus Aurelius"},
    {"Không phải sự việc làm ta bận tâm, mà là cách ta nhìn nhận về sự việc ấy.", "Epictetus"},
    {"Chúng ta khổ trong tưởng tượng nhiều hơn là trong thực tế.", "Seneca"},
    {"Thời gian là thứ quý giá nhất mà một người có thể tiêu dùng.", "Theophrastus"},
    {"Trí tưởng tượng quan trọng hơn kiến thức.", "Albert Einstein"},
    {"Giữa mùa đông lạnh giá, tôi cuối cùng nhận ra trong mình có một mùa hè bất diệt.", "Albert Camus"},
    {"Một căn phòng không có sách giống như một cơ thể không có linh hồn.", "Cicero"},
    {"Đọc sách không chỉ để biết, mà để sống sâu sắc hơn.", "Khuyết danh"},
    {"Cách tốt nhất để dự đoán tương lai là kiến tạo nên nó.", "Peter Drucker"},
    {"Sự bình yên đến từ bên trong. Đừng tìm nó ở bên ngoài.", "Đức Phật"},
    {"Kẻ mạnh là kẻ biết tự chế ngự bản thân mình.", "Seneca"},
    {"Mỗi ngày đều là một trang giấy trắng để viết nên điều tử tế.", "Khuyết danh"},
    {"Những gì ta gieo trong tĩnh lặng sẽ nảy mầm trong hành động.", "Eckhart Tolle"},
    {"Càng đọc nhiều, bạn càng biết nhiều. Càng học nhiều, bạn càng đi xa.", "Dr. Seuss"},
    {"Hãy sống như thể ngày mai bạn sẽ chết. Hãy học như thể bạn sẽ sống mãi mãi.", "Mahatma Gandhi"},
    {"Tâm bất biến giữa dòng đời vạn biến.", "Ngạn ngữ"},
    {"Một cuốn sách thực sự hay là cuốn sách giúp bạn nhìn cuộc đời bằng đôi mắt mới.", "Marcel Proust"},
    {"Sự kiên nhẫn đắng nhưng quả của nó lại ngọt.", "Jean-Jacques Rousseau"},
    {"Nếu bạn chỉ đọc những cuốn sách mà ai cũng đọc, bạn sẽ chỉ nghĩ như mọi người nghĩ.", "Haruki Murakami"},
    {"Vẻ đẹp không nằm trên đôi má hồng của người thiếu nữ, mà trong ánh mắt của kẻ si tình.", "Immanuel Kant"},
    {"Hạnh phúc không phải đích đến, mà là hành trình ta đang đi.", "Ralph Waldo Emerson"},
    {"Người không biết đọc chẳng hơn gì người không biết chữ là bao.", "Mark Twain"},
    {"Ánh sáng của trí tuệ xua tan bóng tối của định kiến.", "Voltaire"},
    {"Thất bại chỉ là cơ hội để bắt đầu lại một cách thông minh hơn.", "Henry Ford"},
    {"Ở đâu có sách, ở đó có nền văn minh.", "Victor Hugo"},
    {"Tĩnh lặng là nơi sự sáng suốt lên tiếng.", "Khuyết danh"},
    {"Đừng đếm những ngày đã qua, hãy làm cho từng ngày đều trở nên đáng giá.", "Muhammad Ali"},
    {"Một giờ đọc sách giúp tâm trí lắng lại bằng cả ngày nghỉ ngơi.", "Khuyết danh"},
    {"Khi bạn muốn từ bỏ, hãy nhớ lý do bạn bắt đầu.", "Khuyết danh"},
    {"Giản dị là đỉnh cao của sự tinh tế.", "Leonardo da Vinci"},
    {"Ngôi sao không thể tỏa sáng nếu thiếu màn đêm.", "Ngạn ngữ"},
    {"Làm việc nhỏ với tình yêu lớn.", "Mẹ Teresa"},
};

void ensureDefaultFiles() {
  if (!Storage.exists(DASH_DIR)) {
    Storage.mkdir(DASH_DIR);
  }
  if (!Storage.exists(CONFIG_PATH)) {
    JsonDocument doc;
    doc["city"] = "Hà Nội";
    doc["lat"] = 21.0285;
    doc["lon"] = 105.8542;
    doc["dailyGoalMinutes"] = 30;
    doc["mixClippings"] = true;
    HalFile f;
    if (Storage.openFileForWrite("DASH", CONFIG_PATH, f)) {
      serializeJsonPretty(doc, f);
      f.close();
    }
  }
  if (!Storage.exists(EVENTS_PATH)) {
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    auto add = [&](const char* name, const char* type, int month, int day) {
      JsonObject o = arr.add<JsonObject>();
      o["name"] = name;
      o["type"] = type;
      o["month"] = month;
      o["day"] = day;
    };
    add("Tết Nguyên Đán", "lunar", 1, 1);
    add("Giỗ Tổ Hùng Vương", "lunar", 3, 10);
    add("Trung Thu", "lunar", 8, 15);
    add("Tết Dương lịch", "solar", 1, 1);
    add("Quốc Khánh", "solar", 9, 2);
    HalFile f;
    if (Storage.openFileForWrite("DASH", EVENTS_PATH, f)) {
      serializeJsonPretty(doc, f);
      f.close();
    }
  }
  if (!Storage.exists(OLED_PATH)) {
    HalFile f;
    if (Storage.openFileForWrite("DASH", OLED_PATH, f)) {
      f.write(reinterpret_cast<const uint8_t*>(DEFAULT_OLED_BANNER), sizeof(DEFAULT_OLED_BANNER) - 1);
      f.close();
    }
  }
}

void trimInPlace(std::string& s) {
  size_t a = 0;
  while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
  size_t b = s.size();
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
  s = s.substr(a, b - a);
}

std::vector<Quote> loadExtraQuotes(const bool mixClippings) {
  std::vector<Quote> extra;
  if (Storage.exists(QUOTES_PATH)) {
    std::string raw;
    if (Storage.readFileToString("DASH", QUOTES_PATH, 16 * 1024, raw)) {
      size_t start = 0;
      while (start < raw.size() && extra.size() < 64) {
        size_t end = raw.find('\n', start);
        if (end == std::string::npos) end = raw.size();
        std::string line = raw.substr(start, end - start);
        trimInPlace(line);
        if (!line.empty() && line[0] != '#') {
          size_t sep = line.find(" — ");
          size_t sepLen = 4;  // UTF-8 em-dash + spaces (" — ")
          if (sep == std::string::npos) {
            sep = line.find('|');
            sepLen = 1;
          }
          if (sep == std::string::npos) {
            sep = line.find(" - ");
            sepLen = 3;
          }
          Quote q;
          if (sep != std::string::npos) {
            q.text = line.substr(0, sep);
            q.author = line.substr(sep + sepLen);
            trimInPlace(q.text);
            trimInPlace(q.author);
          } else {
            q.text = std::move(line);
            q.author = "Sưu tầm";
          }
          if (!q.text.empty()) extra.push_back(std::move(q));
        }
        start = end + 1;
      }
    }
  }

  if (mixClippings && Storage.exists(CLIPPINGS_PATH)) {
    std::string raw;
    if (Storage.readFileToString("DASH", CLIPPINGS_PATH, 24 * 1024, raw)) {
      // Kindle My Clippings format separates entries by "=========="
      size_t pos = 0;
      while (pos < raw.size() && extra.size() < 96) {
        size_t blockEnd = raw.find("==========", pos);
        if (blockEnd == std::string::npos) blockEnd = raw.size();
        std::string block = raw.substr(pos, blockEnd - pos);
        size_t l1 = block.find('\n');
        if (l1 != std::string::npos) {
          std::string bookLine = block.substr(0, l1);
          trimInPlace(bookLine);
          size_t blank = block.find("\n\n", l1);
          if (blank == std::string::npos) blank = block.find("\r\n\r\n", l1);
          if (blank != std::string::npos) {
            std::string body = block.substr(blank);
            trimInPlace(body);
            if (body.size() >= 18 && body.size() <= 220) {
              extra.push_back({std::move(body), bookLine.empty() ? "Trích dẫn sách" : std::move(bookLine)});
            }
          }
        }
        if (blockEnd >= raw.size()) break;
        pos = blockEnd + 10;
      }
    }
  }
  return extra;
}

}  // namespace

DashboardConfig loadConfig(const bool createDefaultsIfMissing) {
  if (createDefaultsIfMissing) ensureDefaultFiles();
  DashboardConfig cfg;
  if (!Storage.exists(CONFIG_PATH)) return cfg;
  std::string raw;
  if (!Storage.readFileToString("DASH", CONFIG_PATH, 4 * 1024, raw)) return cfg;
  JsonDocument doc;
  if (deserializeJson(doc, raw) != DeserializationError::Ok) return cfg;
  if (const char* city = doc["city"].as<const char*>()) {
    if (city[0] != '\0') cfg.city = city;
  }
  if (doc["lat"].is<double>()) cfg.lat = doc["lat"].as<double>();
  if (doc["lon"].is<double>()) cfg.lon = doc["lon"].as<double>();
  if (doc["dailyGoalMinutes"].is<uint16_t>()) {
    cfg.dailyGoalMinutes = std::clamp<uint16_t>(doc["dailyGoalMinutes"].as<uint16_t>(), 5, 600);
  }
  if (doc["mixClippings"].is<bool>()) cfg.mixClippings = doc["mixClippings"].as<bool>();
  return cfg;
}

void setCityConfig(const char* city, const double lat, const double lon) {
  if (!city || city[0] == '\0') return;
  const DashboardConfig cur = loadConfig(true);
  JsonDocument doc;
  doc["city"] = city;
  doc["lat"] = lat;
  doc["lon"] = lon;
  doc["dailyGoalMinutes"] = cur.dailyGoalMinutes;
  doc["mixClippings"] = cur.mixClippings;
  HalFile f;
  if (Storage.openFileForWrite("DASH", CONFIG_PATH, f)) {
    serializeJsonPretty(doc, f);
    f.close();
  }
}

std::vector<CountdownEvent> loadUpcomingEvents(const int dd, const int mm, const int yyyy, const size_t maxCount) {
  std::vector<CountdownEvent> out;
  if (yyyy < 2000) return out;
  ensureDefaultFiles();

  const int32_t todayJd = lunarCalendar::solarToJd(dd, mm, yyyy);
  const auto todayLunar = lunarCalendar::solarToLunar(dd, mm, yyyy);

  auto parseAndAppend = [&](const JsonArrayConst& arr) {
    for (JsonVariantConst item : arr) {
      const char* name = item["name"] | "";
      if (name[0] == '\0') continue;
      const char* type = item["type"] | "solar";
      const bool isLunar = strcmp(type, "lunar") == 0;
      const int month = item["month"] | 0;
      const int day = item["day"] | 0;
      const int fixedYear = item["year"] | 0;
      const bool leap = item["leap"] | false;
      if (month < 1 || month > 12 || day < 1 || day > 31) continue;

      int32_t targetJd = 0;
      if (isLunar) {
        if (fixedYear > 0) {
          targetJd = lunarCalendar::lunarToJd(day, month, fixedYear, leap);
        } else {
          targetJd = lunarCalendar::lunarToJd(day, month, todayLunar.year, false);
          if (targetJd < todayJd) {
            targetJd = lunarCalendar::lunarToJd(day, month, todayLunar.year + 1, false);
          }
        }
      } else {
        if (fixedYear > 0) {
          targetJd = lunarCalendar::solarToJd(day, month, fixedYear);
        } else {
          targetJd = lunarCalendar::solarToJd(day, month, yyyy);
          if (targetJd < todayJd) {
            targetJd = lunarCalendar::solarToJd(day, month, yyyy + 1);
          }
        }
      }

      if (targetJd >= todayJd) {
        CountdownEvent ev;
        ev.name = name;
        ev.daysLeft = targetJd - todayJd;
        ev.isLunar = isLunar;
        ev.day = day;
        ev.month = month;
        out.push_back(std::move(ev));
      }
    }
  };

  std::string raw;
  if (Storage.exists(EVENTS_PATH) && Storage.readFileToString("DASH", EVENTS_PATH, 16 * 1024, raw)) {
    JsonDocument doc;
    if (deserializeJson(doc, raw) == DeserializationError::Ok && doc.is<JsonArray>()) {
      parseAndAppend(doc.as<JsonArrayConst>());
    }
  }

  std::sort(out.begin(), out.end(),
            [](const CountdownEvent& a, const CountdownEvent& b) { return a.daysLeft < b.daysLeft; });
  if (out.size() > maxCount) out.resize(maxCount);
  return out;
}

WeatherInfo loadCachedWeather() {
  WeatherInfo info;
  if (!Storage.exists(WEATHER_CACHE_PATH)) return info;
  std::string raw;
  if (!Storage.readFileToString("DASH", WEATHER_CACHE_PATH, 2048, raw)) return info;
  JsonDocument doc;
  if (deserializeJson(doc, raw) != DeserializationError::Ok) return info;
  info.valid = doc["valid"] | false;
  info.tempC = doc["tempC"] | 0.0f;
  info.feelsLikeC = doc["feelsLikeC"] | 0.0f;
  info.tempMin = doc["tempMin"] | 0;
  info.tempMax = doc["tempMax"] | 0;
  info.precipProb = doc["precipProb"] | 0;
  info.humidity = doc["humidity"] | 0;
  info.weatherCode = doc["weatherCode"] | 0;
  info.fetchedAt = doc["fetchedAt"] | static_cast<int64_t>(0);
  info.city = doc["city"] | "";
  return info;
}

bool fetchAndCacheWeather(const DashboardConfig& cfg) {
  char url[256];
  snprintf(url, sizeof(url),
           "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code"
           "&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max"
           "&timezone=auto&forecast_days=1",
           cfg.lat, cfg.lon);

  std::string response;
  const bool ok = HttpDownloader::fetchUrl(url, [&](const uint8_t* data, const size_t len) {
    if (response.size() + len > 8192) return false;
    response.append(reinterpret_cast<const char*>(data), len);
    return true;
  });
  if (!ok || response.empty()) {
    LOG_ERR("WTH", "Open-Meteo fetch failed (status=%d)", HttpDownloader::lastStatus());
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, response) != DeserializationError::Ok) {
    LOG_ERR("WTH", "Open-Meteo JSON parse failed");
    return false;
  }

  const JsonObjectConst cur = doc["current"];
  const JsonObjectConst daily = doc["daily"];
  if (cur.isNull()) return false;

  WeatherInfo info;
  info.valid = true;
  info.tempC = cur["temperature_2m"] | 0.0f;
  info.feelsLikeC = cur["apparent_temperature"] | info.tempC;
  info.humidity = cur["relative_humidity_2m"] | 0;
  info.weatherCode = cur["weather_code"] | 0;
  info.tempMax = static_cast<int>(daily["temperature_2m_max"][0] | (info.tempC + 2.0f));
  info.tempMin = static_cast<int>(daily["temperature_2m_min"][0] | (info.tempC - 2.0f));
  info.precipProb = daily["precipitation_probability_max"][0] | 0;
  info.fetchedAt = trustedtime::trustedNow();
  info.city = cfg.city;

  Storage.mkdir("/.crosspoint");
  JsonDocument cacheDoc;
  cacheDoc["valid"] = true;
  cacheDoc["tempC"] = info.tempC;
  cacheDoc["feelsLikeC"] = info.feelsLikeC;
  cacheDoc["tempMin"] = info.tempMin;
  cacheDoc["tempMax"] = info.tempMax;
  cacheDoc["precipProb"] = info.precipProb;
  cacheDoc["humidity"] = info.humidity;
  cacheDoc["weatherCode"] = info.weatherCode;
  cacheDoc["fetchedAt"] = info.fetchedAt;
  cacheDoc["city"] = info.city;

  HalFile f;
  if (!Storage.openFileForWrite("WTH", WEATHER_CACHE_PATH, f)) return false;
  serializeJson(cacheDoc, f);
  f.close();
  LOG_INF("WTH", "Weather cached: %.1fC (%s) code=%d", info.tempC, info.city.c_str(), info.weatherCode);
  return true;
}

bool syncWeatherAndTime(const bool keepWifiIfAlreadyConnected) {
  const DashboardConfig cfg = loadConfig(true);
  const bool wasConnected = WiFi.status() == WL_CONNECTED;
  bool startedWifi = false;

  if (!wasConnected) {
    WIFI_STORE.loadFromFile();
    if (WIFI_STORE.getCredentialCount() == 0) {
      LOG_INF("WTH", "No saved WiFi credentials");
      return false;
    }
    WiFi.mode(WIFI_STA);
    WiFi.persistent(false);
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);

    const std::string lastSsid = WIFI_STORE.getLastConnectedSsid();
    auto tryCred = [](const WifiCredential& cred) -> bool {
      WiFi.disconnect(true, true);
      delay(80);
      WiFi.begin(cred.ssid.c_str(), cred.password.c_str());
      const unsigned long deadline = millis() + 9000;
      while (WiFi.status() != WL_CONNECTED && millis() < deadline) {
        delay(100);
      }
      return WiFi.status() == WL_CONNECTED;
    };

    bool joined = false;
    if (!lastSsid.empty()) {
      if (const auto last = WIFI_STORE.findCredential(lastSsid)) {
        joined = tryCred(*last);
      }
    }
    for (size_t i = 0; !joined && i < WIFI_STORE.getCredentialCount(); ++i) {
      if (const auto cred = WIFI_STORE.getCredentialAt(i)) {
        if (cred->ssid == lastSsid) continue;
        joined = tryCred(*cred);
      }
    }
    if (!joined) {
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);
      return false;
    }
    startedWifi = true;
  }

  WiFi.setSleep(false);
  trustedtime::startSync();
  const bool weatherOk = fetchAndCacheWeather(cfg);

  if (startedWifi && !keepWifiIfAlreadyConnected) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }
  return weatherOk;
}

const char* weatherDescriptionVi(const int wmoCode) {
  if (wmoCode == 0) return "Trời quang";
  if (wmoCode == 1 || wmoCode == 2) return "Ít mây";
  if (wmoCode == 3) return "Nhiều mây";
  if (wmoCode == 45 || wmoCode == 48) return "Sương mù";
  if ((wmoCode >= 51 && wmoCode <= 67) || (wmoCode >= 80 && wmoCode <= 82)) return "Có mưa";
  if (wmoCode >= 71 && wmoCode <= 77) return "Mưa tuyết";
  if (wmoCode >= 95) return "Dông bão";
  return "Ổn định";
}

WeatherIcon weatherIconForCode(const int wmoCode) {
  if (wmoCode == 0) return WeatherIcon::Sun;
  if (wmoCode == 1 || wmoCode == 2) return WeatherIcon::PartCloud;
  if (wmoCode == 3) return WeatherIcon::Cloud;
  if (wmoCode == 45 || wmoCode == 48) return WeatherIcon::Fog;
  if (wmoCode >= 95) return WeatherIcon::Storm;
  return WeatherIcon::Rain;
}

Quote pickQuote(const int32_t todayJd, const uint16_t salt, const bool mixClippings) {
  constexpr size_t builtinCount = sizeof(BUILTIN_QUOTES) / sizeof(BUILTIN_QUOTES[0]);
  const std::vector<Quote> extra = loadExtraQuotes(mixClippings);
  const size_t total = builtinCount + extra.size();
  const uint32_t seed = static_cast<uint32_t>(todayJd > 0 ? todayJd : 2461000) * 2654435761u + salt;
  const size_t idx = seed % total;
  if (idx < builtinCount) {
    return {BUILTIN_QUOTES[idx].text, BUILTIN_QUOTES[idx].author};
  }
  return extra[idx - builtinCount];
}

std::string loadOledBanner() {
  ensureDefaultFiles();
  if (Storage.exists(OLED_PATH)) {
    std::string raw;
    if (Storage.readFileToString("DASH", OLED_PATH, 1024, raw)) {
      for (char& ch : raw) {
        if (ch == '\r' || ch == '\n') ch = ' ';
      }
      trimInPlace(raw);
      if (!raw.empty()) return raw;
    }
  }
  return DEFAULT_OLED_BANNER;
}

}  // namespace dashboardData
