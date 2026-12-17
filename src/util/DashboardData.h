#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dashboardData {

struct DashboardConfig {
  std::string city = "Hà Nội";
  double lat = 21.0285;
  double lon = 105.8542;
  uint16_t dailyGoalMinutes = 30;
  bool mixClippings = true;
};

struct CountdownEvent {
  std::string name;
  int32_t daysLeft = 0;
  bool isLunar = false;
  int day = 0;
  int month = 0;
};

enum class WeatherIcon : uint8_t { Sun, PartCloud, Cloud, Fog, Rain, Storm };

struct WeatherInfo {
  bool valid = false;
  float tempC = 0.0f;
  float feelsLikeC = 0.0f;
  int tempMin = 0;
  int tempMax = 0;
  int precipProb = 0;
  int humidity = 0;
  int weatherCode = 0;
  int64_t fetchedAt = 0;
  std::string city;
};

struct Quote {
  std::string text;
  std::string author;
};

// Load dashboard config from /dashboard/config.json (creates sample files once if absent).
DashboardConfig loadConfig(bool createDefaultsIfMissing = true);

// Update city name and coordinates in /dashboard/config.json while preserving goal/clipping settings.
void setCityConfig(const char* city, double lat, double lon);

// Load upcoming countdown events (solar & lunar) sorted by daysLeft ascending.
std::vector<CountdownEvent> loadUpcomingEvents(int dd, int mm, int yyyy, size_t maxCount = 3);

// Load cached weather from /.crosspoint/weather_cache.json (zero network).
WeatherInfo loadCachedWeather();

// Fetch weather from Open-Meteo over an active Wi-Fi connection and save cache.
bool fetchAndCacheWeather(const DashboardConfig& cfg);

// Join saved Wi-Fi (bounded timeout), sync NTP clock + fetch Open-Meteo weather, then disconnect if we started Wi-Fi.
bool syncWeatherAndTime(bool keepWifiIfAlreadyConnected = true);

// Vietnamese short condition string and icon category for WMO weather codes.
const char* weatherDescriptionVi(int wmoCode);
WeatherIcon weatherIconForCode(int wmoCode);

// Deterministic quote for today + optional cycle offset (`salt`), merging built-in quotes, /dashboard/quotes.txt,
// and optionally highlights from /My Clippings.txt.
Quote pickQuote(int32_t todayJd, uint16_t salt = 0, bool mixClippings = true);

// Load secondary OLED marquee banner from /dashboard/oled.txt (creates default if absent).
std::string loadOledBanner();

}  // namespace dashboardData
