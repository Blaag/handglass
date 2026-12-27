#pragma once

#include "esphome.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace pocket {
using esphome::ESPTime;
constexpr int samples = 96;
constexpr int thermostat_samples = 240;
constexpr int hours = 24;

template<size_t N> using Series = std::array<float, N>;

template<size_t N> Series<N> missing() {
  Series<N> values;
  values.fill(NAN);
  return values;
}

inline int hex_value(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

template<size_t N, size_t Digits = 2> void decode(const std::string &packet, Series<N> &dest, float mul, float offset, size_t start = 0) {
  if (packet.size() != start + N * Digits) {
    dest.fill(NAN);
    return;
  }
  for (size_t i = 0; i < N; i++) {
    int value = 0;
    for (size_t digit = 0; digit < Digits; ++digit) {
      const int nibble = hex_value(packet[start + Digits * i + digit]);
      if (nibble < 0) { value = -1; break; }
      value = value * 16 + nibble;
    }
    dest[i] = value < 0 || value == (1 << (4 * Digits)) - 1 ? NAN : value * mul + offset;
  }
}

struct ThermostatTrace {
  Series<thermostat_samples> room = missing<thermostat_samples>();
  Series<thermostat_samples> target = missing<thermostat_samples>();
  Series<thermostat_samples> high = missing<thermostat_samples>();
  std::string activity;
};

inline constexpr esphome::Color thermostat_heat_fill(124, 58, 64), thermostat_cool_fill(48, 83, 139);

inline ThermostatTrace downstairs_history, upstairs_history;

inline int date_key(const ESPTime &t) { return t.year * 10000 + t.month * 100 + t.day_of_month; }

struct BatteryFlowHistory {
  Series<samples> powerwall_kw = missing<samples>(), bluetti_ac_in = missing<samples>(),
      bluetti_ac_out = missing<samples>(), car_miles = missing<samples>();
};

struct Dashboard {
  Series<samples> grid = missing<samples>(), solar = missing<samples>();
  Series<samples> house = missing<samples>();
  Series<samples> powerwall_battery = missing<samples>(), bluetti_battery = missing<samples>(), car_battery = missing<samples>();
  BatteryFlowHistory battery_flows;
  time_t solar_day = 0, house_at = 0;
  bool seen_hub = false;
  uint32_t last_hub = 0;

  static time_t decode_history(const std::string &packet, Series<samples> &series, float scale) {
    if (packet.size() != 11 + samples * 2 || packet[10] != ':') {
      series.fill(NAN);
      return 0;
    }
    char *end = nullptr;
    const auto stamp = std::strtoll(packet.c_str(), &end, 10);
    if (end != packet.c_str() + 10 || stamp <= 0) {
      series.fill(NAN);
      return 0;
    }
    decode(packet, series, scale, 0, 11);
    return stamp;
  }
};

struct Forecast {
  Series<hours> temperature = missing<hours>(), wind = missing<hours>(), gust = missing<hours>();
  Series<hours> solar = missing<hours>();
  Series<hours> east = missing<hours>();
  Series<hours> east_repeat = missing<hours>();
  Series<hours> air = missing<hours>();
  float kwh = NAN;
  int weather_day = 0, solar_day = 0, east_day = 0, air_day = 0;

  template<class Json> bool read_weather(Json root, const ESPTime &now) {
    auto hourly = root["hourly"];
    const auto time = hourly["time"];
    auto temp = missing<hours>(), breeze = missing<hours>(), gusts = missing<hours>();
    const int day = date_key(now);
    for (size_t i = 0; i < time.size(); i++) {
      const auto t = ESPTime::from_epoch_local(time[i].template as<time_t>());
      if (date_key(t) != day) continue;
      const auto a = hourly["temperature_2m"][i], b = hourly["wind_speed_10m"][i], c = hourly["wind_gusts_10m"][i];
      if (a.isNull() || b.isNull() || c.isNull()) continue;
      temp[t.hour] = a.template as<float>();
      breeze[t.hour] = b.template as<float>();
      gusts[t.hour] = c.template as<float>();
    }
    if (!std::any_of(temp.begin(), temp.end(), [](float v) { return std::isfinite(v); })) return false;
    temperature = temp;
    wind = breeze;
    gust = gusts;
    weather_day = day;
    return true;
  }

  template<class Json> bool read_air(Json root, const ESPTime &now) {
    auto hourly = root["hourly"];
    const auto time = hourly["time"];
    auto next = missing<hours>();
    const int day = date_key(now);
    for (size_t i = 0; i < time.size(); i++) {
      const auto t = ESPTime::from_epoch_local(time[i].template as<time_t>());
      const auto aq = hourly["us_aqi"][i];
      if (date_key(t) == day && !aq.isNull()) next[t.hour] = aq.template as<float>();
    }
    if (!std::any_of(next.begin(), next.end(), [](float v) { return std::isfinite(v); })) return false;
    air = next;
    air_day = day;
    return true;
  }

  template<class Json> bool read_solar(Json root, const ESPTime &now, bool west, float east_kw, float west_kw, float inverter_kw, float derate) {
    auto hourly = root["hourly"];
    const auto time = hourly["time"];
    const int day = date_key(now);
    auto irradiation = missing<hours>(), repeat = missing<hours>();
    int count = 0;
    for (size_t i = 0; i < time.size(); i++) {
      const auto t = ESPTime::from_epoch_local(time[i].template as<time_t>() - 1800);
      if (date_key(t) != day) continue;
      const auto watts = hourly["global_tilted_irradiance"][i];
      if (watts.isNull()) return false;
      auto &slot = std::isfinite(irradiation[t.hour]) ? repeat[t.hour] : irradiation[t.hour];
      slot = std::max(0.0f, watts.template as<float>());
      count++;
    }
    if (count < 23 || count > 25) return false;
    if (!west) {
      east = irradiation;
      east_repeat = repeat;
      east_day = day;
      return true;
    }
    if (east_day != day) return false;
    auto curve = missing<hours>();
    float total = 0;
    for (int i = 0; i < hours; i++) {
      if (std::isfinite(east[i]) != std::isfinite(irradiation[i]) ||
          std::isfinite(east_repeat[i]) != std::isfinite(repeat[i])) return false;
      if (!std::isfinite(east[i])) continue;
      // Same east/west GFS model, losses and shared AC cap as the Home dashboard.
      const auto kw = [=](float a, float b) { return std::min(inverter_kw, (a * east_kw + b * west_kw) * derate / 1000.0f); };
      curve[i] = kw(east[i], irradiation[i]);
      total += curve[i];
      if (std::isfinite(repeat[i])) {
        const float extra = kw(east_repeat[i], repeat[i]);
        total += extra;
        curve[i] = (curve[i] + extra) / 2;
      }
    }
    solar = curve;
    solar_day = day;
    kwh = total;
    return true;
  }
};

inline Dashboard dashboard;
inline Forecast forecast;

struct DailyWeather {
  struct Day { std::string name, condition; float low = NAN, high = NAN; };
  std::array<Day, 5> days;
  int issued = 0;

  void decode(const std::string &value) {
    std::array<Day, 5> next;
    int date = 0, offset = 0;
    if (std::sscanf(value.c_str(), "%8d;%n", &date, &offset) != 1 || offset != 9) return;
    for (auto &day : next) {
      char name[4]{}, condition[32]{};
      int size = 0;
      if (std::sscanf(value.c_str() + offset, "%3[A-Za-z],%31[a-z-],%f,%f;%n",
                      name, condition, &day.low, &day.high, &size) != 4 || !size ||
          !std::isfinite(day.low) || !std::isfinite(day.high) || day.low > day.high) return;
      day.name = name;
      day.condition = condition;
      offset += size;
    }
    days = std::move(next);
    issued = date;
  }
};

inline DailyWeather daily_weather;

enum class ClearMode : uint8_t { Off, Cycle, Random, Fixed };
enum class SettingsPage { Main, Battery, Effects, Style };
enum class DisplayStyle : uint8_t { Dashboard, TerminalColor, Amber, Green };
inline constexpr const char *effect_names[] = {"Flame", "Doom Fire", "Sandstorm", "Burn", "Crumble", "Glyph Rain"};
inline constexpr int effect_count(DisplayStyle style) {
  return std::size(effect_names) - (style == DisplayStyle::Dashboard ? 1 : 0);
}

struct Settings {
  int usb = 35, battery = 55, timeout = 30;
  bool terminal_reveal = true;
  ClearMode clear = ClearMode::Random;
  int fixed = 0;
  DisplayStyle style = DisplayStyle::Dashboard;
  bool plotter = true, wake = true;
  uint32_t pack() const {
    const int delay = timeout == 15 ? 1 : timeout == 30 ? 2 : timeout == 60 ? 3 : 0;
    return 0xF0000000U | usb | (battery << 7) | (delay << 14) |
        (plotter ? 1U << 16 : 0U) | (wake ? 1U << 17 : 0U) |
        (terminal_reveal ? 1U << 20 : 0U) | (static_cast<uint32_t>(clear) << 21) |
        (fixed << 23) | (static_cast<uint32_t>(style) << 26);
  }
  static Settings unpack(uint32_t packed) {
    const auto version = packed >> 24;
    Settings selected;
    const auto layout = packed >> 28;
    if (layout == 0xD || layout == 0xE || layout == 0xF) {
      selected.usb = packed & 127;
      selected.battery = (packed >> 7) & 127;
      constexpr int delays[] = {0, 15, 30, 60};
      selected.timeout = layout == 0xF ? delays[(packed >> 14) & 3] : (packed >> 14) & 63;
      selected.terminal_reveal = (packed & (1U << 20)) != 0;
      selected.clear = static_cast<ClearMode>((packed >> 21) & 3);
      selected.fixed = std::min<int>((packed >> 23) & 7, std::size(effect_names) - 1);
      selected.style = layout >= 0xE ? static_cast<DisplayStyle>((packed >> 26) & 3) :
          (packed & (1U << 26)) ? DisplayStyle::TerminalColor : DisplayStyle::Dashboard;
      if (layout == 0xF) {
        selected.plotter = (packed & (1U << 16)) != 0;
        selected.wake = (packed & (1U << 17)) != 0;
      }
    } else if (version == 0xC3 || version == 0xC4) {
      selected.usb = packed & 255;
      selected.battery = (packed >> 8) & 255;
      selected.timeout = (packed >> 16) & (version == 0xC3 ? 127 : 63);
      selected.terminal_reveal = (packed & 0x800000U) == 0;
      const bool clear = version == 0xC3 ? selected.terminal_reveal : (packed & 0x400000U) == 0;
      selected.clear = clear ? ClearMode::Random : ClearMode::Off;
    } else {
      return {};
    }
    const int usb = selected.usb, battery = selected.battery, timeout = selected.timeout;
    if (usb < 10 || usb > 100 || battery < 10 || battery > 100 ||
        (timeout != 15 && timeout != 30 && timeout != 60 && timeout != 0)) return {};
    return selected;
  }
  float brightness(bool powered) const { return (powered ? usb : battery) / 100.f; }
};

inline Settings settings_draft;
inline SettingsPage settings_page_open = SettingsPage::Main;

inline constexpr esphome::Color plotter_trace_color(246, 169, 57);
inline constexpr esphome::Color plotter_head_color(255, 217, 112);
// The RGB565 panel ignores white; Terminal uses it to keep Plotter cells out of text reveal.
inline esphome::Color plotter_ink(esphome::Color color) { color.w = 0xA1; return color; }

struct DashboardMotion {
  static constexpr uint32_t plot_duration = 750, wake_duration = 440;
  bool plot = false, wake = false, preview = false;
  uint32_t plot_since = 0, wake_since = 0, plot_delay = 0;
  void open_plot(bool enabled, bool reveal, int page, int tab) {
    plot = enabled && (page != 3 || tab == 0 || tab >= 3);
    plot_since = millis();
    plot_delay = reveal ? 240 : 0;
  }
  float plot_frame() {
    if (!plot) return 1.f;
    const auto elapsed = millis() - plot_since;
    if (elapsed >= plot_delay + plot_duration) { plot = false; return 1.f; }
    return elapsed < plot_delay ? 0.f : (elapsed - plot_delay) / static_cast<float>(plot_duration);
  }
  void start_wake(bool enabled) { wake = enabled; wake_since = millis(); }
  float wake_frame() {
    if (!wake) return -1.f;
    const auto elapsed = millis() - wake_since;
    if (elapsed >= wake_duration) { wake = false; return -1.f; }
    return elapsed / static_cast<float>(wake_duration);
  }
};

inline DashboardMotion dashboard_motion;

struct DeviceBatteryEstimate {
  static constexpr int count = 91;
  std::array<float, count> readings{};
  int next = 0, seen = 0;
  bool usb = false, charging = false;
  float percentage = NAN, minutes = NAN;

  void sample(float soc, bool powered, bool is_charging) {
    if (usb != powered || charging != is_charging || !std::isfinite(soc) || soc < 0 || soc > 100) {
      seen = next = 0;
    }
    usb = powered;
    charging = is_charging;
    percentage = soc;
    minutes = NAN;
    if (!std::isfinite(soc) || soc < 0 || soc > 100 || (powered && (!is_charging || soc >= 100))) return;
    readings[next] = soc;
    next = (next + 1) % count;
    seen = std::min(seen + 1, count);
    const int span = std::min(seen, powered ? 25 : count);
    if (span < 11) return;
    // Compare three readings at both ends of a continuous same-power session.
    float early = 0, late = 0;
    for (int i = 0; i < 3; ++i) {
      early += readings[(next + count - span + i) % count];
      late += readings[(next + count - 3 + i) % count];
    }
    const float change = (powered ? late - early : early - late) / 3.f;
    if (change < 1.5f) return;
    const float eta = (powered ? 100.f - soc : soc) * ((span - 3) * .5f) / change;
    if (eta >= 0 && eta < 24 * 60) minutes = eta;
  }
};

inline DeviceBatteryEstimate device_battery_estimate;

struct Gesture {
  int id = -1, start_x = 0, start_y = 0, end_x = 0, end_y = 0, travel = 0;
  bool ignored = false;
  void begin(int touch_id, int x, int y, bool ignore) {
    if (id >= 0) return;
    id = touch_id;
    start_x = end_x = x;
    start_y = end_y = y;
    travel = 0;
    ignored = ignore;
  }
  void update(int touch_id, int x, int y) {
    if (id != touch_id) return;
    end_x = x;
    end_y = y;
    travel = std::max({travel, std::abs(end_x-start_x), std::abs(end_y-start_y)});
  }
  void cancel() { ignored = true; }
  void clear() { id = -1; }
};

inline Gesture gesture;
}  // namespace pocket
