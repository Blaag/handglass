#pragma once

#include "dashboard-data.h"
#include "energy-30-days.h"
#include <cstdio>

namespace pocket {
using esphome::Color;
using esphome::display::BaseFont;
using esphome::display::Display;
using esphome::display::TextAlign;

inline const Color bg(18, 23, 29), panel(27, 34, 43), ink(235, 240, 245), muted(175, 187, 199), grid(62, 75, 89);
inline const Color gold(245, 166, 58), blue(82, 178, 250), green(105, 219, 148), red(248, 115, 103);

inline std::string reading(float value, const char *unit, int digits = 1) {
  if (!std::isfinite(value)) return "--";
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%.*f%s", digits, value, unit);
  return buffer;
}

inline constexpr const char *battery_titles[] = {"Powerwall", "Bluetti AC180", "Model Y"};

inline void frame(Display &d, BaseFont *f, int page, int tab, bool online, bool demo, float battery, ESPTime now,
                  bool settings = false, SettingsPage settings_page = SettingsPage::Main) {
  static constexpr const char *titles[] = {"Home", "Weather", "Batteries", "Thermostats"};
  d.fill(bg);
  auto time = now.is_valid() ? now.strftime("%I:%M %p") : "--:--";
  if (demo) time += "  DEMO";
  else if (!online) time += "  Offline";
  d.print(8, 7, f, online ? muted : gold, time.c_str());
  d.print(161, 7, f, ink, TextAlign::TOP_CENTER,
          settings ? (settings_page == SettingsPage::Battery ? "Device battery" : settings_page == SettingsPage::Effects ? "Effects" :
                      settings_page == SettingsPage::Style ? "Display style" : "Settings") : tab ?
          (page == 0 ? (tab == 1 ? "Xcel Live" : tab == 2 ? "30-day Electricity" : "30-day Gas") :
           page == 1 ? "Five-day forecast" : page == 2 ? battery_titles[tab-1] :
           tab == 1 ? "Downstairs" : tab == 2 ? "Upstairs" : tab == 3 ? "Downstairs history" : "Upstairs history") : titles[page]);
  d.print(267, 7, f, muted, TextAlign::TOP_RIGHT, reading(battery, "%", 0).c_str());
  d.rectangle(272, 10, 16, 9, muted);
  d.line(288, 13, 288, 15, muted);
  if (std::isfinite(battery)) {
    const int n = std::lround(14 * std::clamp(battery / 100.f, 0.f, 1.f));
    if (n > 0) d.filled_rectangle(273, 11, n, 7, battery < 20 ? red : green);
  }
  d.circle(306, 14, 6, muted);
  d.circle(306, 14, 2, muted);
  for (int j = 0; j < 8; j++) {
    const float angle = j * 0.785398f;
    d.line(306 + std::lround(6 * std::cos(angle)), 14 + std::lround(6 * std::sin(angle)),
           306 + std::lround(9 * std::cos(angle)), 14 + std::lround(9 * std::sin(angle)), muted);
  }
  d.line(8, 26, 311, 26, grid);
}

struct Plot {
  int x, y, width, height;
  float low, high;

  int row(float value) const {
    return y + height - std::lround(height * std::clamp((value - low) / (high - low), 0.f, 1.f));
  }

  template<size_t N> void draw(Display &d, const Series<N> &values, Color color, bool dashed = false,
                               size_t begin = 0, size_t end = N, bool bold = false, bool stepped = false) const {
    int px = -1, py = 0;
    for (size_t i = begin; i < end; i++) {
      if (!std::isfinite(values[i])) { px = -1; continue; }
      const int nx = x + width * (i - begin) / (end - begin - 1), ny = row(values[i]);
      if (px < 0) d.draw_pixel_at(nx, ny, color);
      else if (stepped) {
        d.line(px, py, nx, py, color);
        d.line(nx, py, nx, ny, color);
      } else if (!dashed) {
        d.line(px, py, nx, ny, color);
        if (bold && py < y + height && ny < y + height) d.line(px, py + 1, nx, ny + 1, color);
      } else {
        const int span = std::max(1, std::max(nx - px, std::abs(ny - py)));
        for (int p = 0; p <= span; p++) {
          const int dx = px + (nx - px) * p / span;
          const int dy = py + (ny - py) * p / span;
          if (((dx - x) + std::abs(dy - py) / 2) % 8 < 4) d.draw_pixel_at(dx, dy, color);
        }
      }
      px = nx;
      py = ny;
    }
  }

  template<size_t N> void trace(Display &d, const Series<N> &values, float progress, bool bold = false, Color settled = gold,
                                bool dashed = false, int begin = 0, int end = N, bool stepped = false) const {
    if (progress >= 1.f) { draw(d, values, settled, dashed, begin, end, bold, stepped); return; }
    if (progress <= 0.f || end - begin < 2) return;
    int last = end - 1;
    while (last >= begin && !std::isfinite(values[last])) --last;
    if (last < begin) return;
    const float head = begin + (last - begin) * progress;
    const auto column = [&](float i) { return x + static_cast<int>(width * (i - begin) / (end - begin - 1)); };
    const auto tint = plotter_ink(settled);
    const auto segment = [&](int x0, int y0, int x1, int y1) {
      if (stepped) {
        d.line(x0, y0, x1, y0, tint);
        d.line(x1, y0, x1, y1, tint);
        return;
      }
      if (!dashed) {
        d.line(x0, y0, x1, y1, tint);
        if (bold && y0 < y+height && y1 < y+height) d.line(x0,y0+1,x1,y1+1,tint);
        return;
      }
      const int span = std::max({1, x1-x0, std::abs(y1-y0)});
      for (int i = 0; i <= span; ++i) {
        const int px = x0+(x1-x0)*i/span, py = y0+(y1-y0)*i/span;
        if (((px-x)+std::abs(py-y0)/2)%8 < 4) d.draw_pixel_at(px,py,tint);
      }
    };
    const int whole = static_cast<int>(head);
    for (int i = begin; i <= whole; ++i) {
      if (!std::isfinite(values[i])) continue;
      const int at = column(i), cy = row(values[i]);
      if (i > begin && std::isfinite(values[i-1])) {
        const int previous = row(values[i-1]);
        segment(column(i-1), previous, at, cy);
      } else d.draw_pixel_at(at,cy,tint);
    }
    if (!std::isfinite(values[whole])) return;
    const float part = head - whole;
    float value = values[whole];
    if (part > 0) {
      if (whole >= last || !std::isfinite(values[whole+1])) return;
      if (!stepped) value += part * (values[whole+1] - value);
      segment(column(whole),row(values[whole]),column(head),row(value));
    }
    d.filled_circle(column(head), row(value), 2, plotter_head_color);
  }
};

template<size_t N> void extend(const Series<N> &values, float &low, float &high) {
  for (float v : values) if (std::isfinite(v)) { low = std::min(low, v); high = std::max(high, v); }
}

inline void rounded(Display &d, int x, int y, int w, int h, Color fill, Color stroke, int radius = 7) {
  d.filled_rectangle(x, y+radius, w, h-2*radius, fill);
  for (int i = 0; i < radius; ++i) {
    const int dy = radius-i;
    const int inset = radius - std::lround(std::sqrt(static_cast<float>(radius*radius-dy*dy)));
    d.line(x+inset, y+i, x+w-1-inset, y+i, i == 0 ? stroke : fill);
    d.line(x+inset, y+h-1-i, x+w-1-inset, y+h-1-i, i == 0 ? stroke : fill);
    for (int yy : {y+i,y+h-1-i}) {
      d.draw_pixel_at(x+inset, yy, stroke);
      d.draw_pixel_at(x+w-1-inset, yy, stroke);
    }
  }
  d.line(x, y+radius, x, y+h-1-radius, stroke);
  d.line(x+w-1, y+radius, x+w-1, y+h-1-radius, stroke);
}

inline void box(Display &d, int y, int height) {
  rounded(d, 8, y, 304, height, panel, grid);
}

inline std::string utility_money(float amount) {
  return std::isfinite(amount) ? "$" + reading(amount, "", 2) : "--";
}

inline void utility_bars(Display &d, const std::array<float, Energy30::days> &values, int baseline, int height, Color tint, float progress) {
  float max_value = 0;
  for (float value : values) if (std::isfinite(value)) max_value = std::max(max_value, value);
  const float sweep = progress * values.size();
  for (size_t day = 0; day < values.size(); ++day) {
    const int x = 10 + 10 * day;
    const float value = values[day];
    if (!std::isfinite(value)) { d.line(x, baseline-2, x + 6, baseline-2, grid); continue; }
    const float growth = std::clamp(sweep - day, 0.f, 1.f);
    if (growth <= 0) continue;
    const int bar = max_value > 0 ? std::max(2L, std::lround(height * value / max_value)) : 2;
    const int visible = std::max(1L, std::lround(bar * growth));
    d.filled_rectangle(x, baseline - visible, 7, visible, progress < 1.f ? plotter_ink(tint) : tint);
  }
}

inline void energy30_screen(Display &d, BaseFont *f, BaseFont *big, const Energy30 &energy, float progress = 1.f) {
  if (energy.last.empty()) {
    d.print(160, 110, f, muted, TextAlign::CENTER, "Waiting for Recorder totals");
    return;
  }
  d.printf(9, 31, f, muted, "%s to %s", energy.first.substr(5).c_str(), energy.last.substr(5).c_str());
  if (energy.energy_days < 30) d.printf(310, 31, f, gold, TextAlign::TOP_RIGHT, "%d/30 days", energy.energy_days);
  d.printf(9, 53, f, ink, "Home  %s", reading(energy.house, " kWh", 0).c_str());
  d.printf(310, 53, f, gold, TextAlign::TOP_RIGHT, "Solar  %s", reading(energy.solar, " kWh", 0).c_str());
  d.printf(9, 73, f, ink, "Import  %s", reading(energy.imported, " kWh", 0).c_str());
  d.printf(310, 73, f, blue, TextAlign::TOP_RIGHT, "Export  %s", reading(energy.exported, " kWh", 0).c_str());
  d.line(9, 94, 310, 94, grid);
  d.print(9, 99, f, muted, "Import cost");
  d.print(9, 115, big, ink, utility_money(energy.peak + energy.offpeak).c_str());
  d.printf(310, 103, f, muted, TextAlign::TOP_RIGHT, "Peak %s", utility_money(energy.peak).c_str());
  d.printf(310, 121, f, muted, TextAlign::TOP_RIGHT, "Off-peak %s", utility_money(energy.offpeak).c_str());
  utility_bars(d, energy.costs, 196, 50, blue, progress);
  d.print(9, 201, f, muted, "Daily cost");
  d.printf(310, 201, f, muted, TextAlign::TOP_RIGHT, "%d/30 priced", energy.priced_days);
  d.print(9, 222, f, muted, "Excludes fees, taxes and export credits");
}

inline void gas30_screen(Display &d, BaseFont *f, BaseFont *big, const Gas30 &gas, float progress = 1.f) {
  if (gas.last.empty()) {
    d.print(160, 110, f, muted, TextAlign::CENTER, "Waiting for gas history");
    return;
  }
  d.printf(9, 31, f, muted, "%s to %s", gas.first.substr(5).c_str(), gas.last.substr(5).c_str());
  d.printf(310, 31, f, gas.covered < 30 ? gold : muted, TextAlign::TOP_RIGHT, "%d/30 days covered", gas.covered);
  d.print(9, 48, big, ink, reading(gas.therms, " therms", 1).c_str());
  d.print(310, 48, big, ink, TextAlign::TOP_RIGHT, utility_money(gas.cost).c_str());
  d.print(9, 76, f, gold, "Daily therms");
  d.print(310, 76, f, muted, TextAlign::TOP_RIGHT, "Estimated");
  utility_bars(d, gas.usage_days, 117, 24, gold, progress);
  d.print(9, 121, f, blue, "Daily usage cost");
  d.printf(310, 121, f, muted, TextAlign::TOP_RIGHT, "%d/30 priced", gas.priced);
  utility_bars(d, gas.cost_days, 162, 24, blue, progress);
  d.line(9, 169, 310, 169, grid);
  d.printf(9, 174, f, muted, "Downstairs %s  |  Upstairs %s", reading(gas.downstairs, " th", 1).c_str(), reading(gas.upstairs, " th", 1).c_str());
  d.printf(9, 194, f, muted, "Water heater %s", reading(gas.water, " th", 1).c_str());
  if (std::isfinite(gas.fixed) && gas.fixed > 0) {
    d.printf(310, 194, f, muted, TextAlign::TOP_RIGHT, "Fixed %s/mo", utility_money(gas.fixed).c_str());
  }
  if (gas.inferred) d.printf(9, 216, f, muted, "%d days priced at last bill rate", gas.inferred);
}

inline void home(Display &d, BaseFont *f, BaseFont *big, float demand, float net, float solar_now, float today,
                 float estimate, float load, float used, const Series<samples> &grid_history,
                 const Series<samples> &actual, const Series<hours> &modeled, const Series<samples> &house_history,
                 float plot_progress = 1.f) {
  const auto card = [&](int y, const char *label, const std::string &value, const std::string &total, bool rolling) {
    box(d, y, 63);
    d.print(15, y + 3, f, muted, label);
    if (rolling) d.print(304, y + 3, f, muted, TextAlign::TOP_RIGHT, "Last 8h");
    d.print(15, y + 15, big, ink, value.c_str());
    d.print(304, y + 20, f, ink, TextAlign::TOP_RIGHT, total.c_str());
  };
  card(32, "Xcel power demand", reading(demand / 1000.f, " kW", 2), reading(net, " kWh net", 2), true);
  float low = 0, high = 1;
  extend(grid_history, low, high);
  const Plot demand_plot{14, 74, 291, 17, low, high};
  d.line(14, demand_plot.row(0), 305, demand_plot.row(0), grid);
  demand_plot.trace(d, grid_history, plot_progress, true);

  const auto solar_label = "Solar power | Est. " + reading(estimate, " kWh", 1);
  card(101, solar_label.c_str(), reading(solar_now, " kW", 2), reading(today, " kWh today", 2), false);
  low = 0; high = 0.5f;
  extend(actual, low, high);
  extend(modeled, low, high);
  const Plot sun{14, 143, 291, 17, 0, high};
  d.line(14, 160, 305, 160, grid);
  Series<hours + 2> edges;
  edges.front() = edges.back() = NAN;
  if (std::isfinite(estimate)) edges.front() = edges.back() = 0;
  std::copy(modeled.begin(), modeled.end(), edges.begin()+1);
  sun.trace(d, edges, plot_progress, false, blue, true);
  sun.trace(d, actual, plot_progress, true);
  card(170, "House load", reading(load, " kW", 2), reading(used, " kWh today", 2), true);
  low = 0; high = 0.5f;
  extend(house_history, low, high);
  const Plot house_plot{14, 212, 291, 17, 0, high};
  d.line(14, 229, 305, 229, grid);
  house_plot.trace(d, house_history, plot_progress, true);
}

inline const char *condition(const std::string &text) {
  if (text == "sunny") return "Sunny";
  if (text == "clear-night") return "Clear";
  if (text == "partlycloudy") return "Partly cloudy";
  if (text == "cloudy") return "Cloudy";
  if (text == "rainy" || text == "pouring") return "Rain";
  if (text == "hail") return "Hail";
  if (text == "snowy" || text == "snowy-rainy") return "Snow";
  if (text == "fog") return "Fog";
  if (text == "windy" || text == "windy-variant") return "Windy";
  if (text == "lightning" || text == "lightning-rainy") return "Thunderstorms";
  return "Conditions unavailable";
}

inline void weather_icon(Display &d, int x, int y, const std::string &state) {
  const bool some_sun = state == "partlycloudy", sun = state == "sunny";
  if (sun || some_sun) {
    const int cx = x - (some_sun ? 6 : 0), cy = y - (some_sun ? 5 : 0);
    d.filled_circle(cx, cy, 7, gold);
    for (int j = 0; j < 8; j++) {
      const float a = j * 0.785398f;
      d.line(cx + std::lround(9 * std::cos(a)), cy + std::lround(9 * std::sin(a)),
             cx + std::lround(13 * std::cos(a)), cy + std::lround(13 * std::sin(a)), gold);
    }
    if (sun) return;
  } else if (state == "clear-night") {
    d.filled_circle(x, y, 12, blue);
    d.filled_circle(x + 5, y - 5, 10, bg);
    return;
  } else if (state == "windy" || state == "windy-variant" || state == "fog") {
    for (int j = -1; j <= 1; j++) d.line(x - 14 + std::abs(j) * 5, y + j * 6, x + 13, y + j * 6, blue);
    return;
  } else if (state != "cloudy" && state != "rainy" && state != "pouring" && state != "snowy" &&
             state != "snowy-rainy" && state != "lightning" && state != "lightning-rainy" && state != "hail") return;
  d.filled_circle(x - 8, y + 2, 6, muted);
  d.filled_circle(x, y - 2, 9, muted);
  d.filled_circle(x + 8, y + 1, 7, muted);
  d.filled_rectangle(x - 8, y + 3, 17, 5, muted);
  if (state == "lightning" || state == "lightning-rainy") {
    d.filled_triangle(x + 1, y + 7, x - 4, y + 13, x + 5, y + 13, gold);
    d.filled_triangle(x - 1, y + 12, x + 6, y + 12, x - 3, y + 20, gold);
  } else if (state == "rainy" || state == "pouring" || state == "snowy-rainy" || state == "hail") {
    for (int dx = -8; dx <= 8; dx += 8) d.line(x + dx, y + 11, x + dx - 3, y + 16, blue);
  } else if (state == "snowy") {
    for (int dx = -8; dx <= 8; dx += 8) d.filled_circle(x + dx, y + 12 + (dx == 0 ? 3 : 0), 1, ink);
  }
}

inline void five_day_weather(Display &d, BaseFont *f, const DailyWeather &forecast, bool valid, float progress = 1.f) {
  if (!valid) {
    d.print(160, 116, f, muted, TextAlign::CENTER, "Daily forecast unavailable");
    return;
  }
  float low = forecast.days[0].low, high = forecast.days[0].high;
  for (const auto &day : forecast.days) { low = std::min(low, day.low); high = std::max(high, day.high); }
  const float range = high - low;
  const auto x = [&](float v) { return range > 0 ? 176 + std::lround(98 * (v - low) / range) : 225L; };
  const int sweep = progress > 0 ? 176 + static_cast<int>(98 * progress) : 175;
  rounded(d, 5, 30, 310, 194, panel, grid);
  for (size_t i = 0; i < forecast.days.size(); i++) {
    const auto &day = forecast.days[i];
    const int y = 35 + i * 38;
    if (i) d.line(10, y - 4, 310, y - 4, grid);
    d.print(10, y + 8, f, ink, day.name.c_str());
    weather_icon(d, 56, y + 13, day.condition);
    const std::string label = day.condition == "partlycloudy" ? "Partly cloudy" :
        day.condition.find("lightning") == 0 ? "Storms" : condition(day.condition);
    d.print(74, y + 8, f, muted, label == "Conditions unavailable" ? "--" : label.c_str());
    d.print(170, y + 8, f, muted, TextAlign::TOP_RIGHT, reading(day.low, "°", 0).c_str());
    d.print(310, y + 8, f, ink, TextAlign::TOP_RIGHT, reading(day.high, "°", 0).c_str());
    rounded(d, 174, y + 13, 103, 7, bg, grid, 3);
    const int start = x(day.low), end = x(day.high);
    for (int px = start; px <= std::min(end,sweep); px++) {
      const float p = (px - 176) / 98.f;
      const Color tint(75 + 166 * p, 163 + 21 * p, 245 - 185 * p);
      d.line(px, y + 14, px, y + 18, progress < 1.f ? plotter_ink(tint) : tint);
    }
    if (start == end && start <= sweep) d.draw_pixel_at(start, y + 13, progress < 1.f ? plotter_ink(ink) : ink);
  }
}

inline void weather(Display &d, BaseFont *f, BaseFont *big, const std::string &state, float temp, float breeze, float air,
                    const Series<hours> &temperatures, const Series<hours> &wind, const Series<hours> &gust,
                    float plot_progress = 1.f) {
  box(d, 31, 68);
  weather_icon(d, 34, 55, state);
  d.print(60, 37, big, ink, reading(temp, " F", 0).c_str());
  d.print(60, 65, f, ink, condition(state));
  if (std::isfinite(breeze)) d.printf(60, 82, f, blue, "Wind %.0f mph", breeze);
  if (std::isfinite(air)) {
    const int level = air <= 50 ? 0 : air <= 100 ? 1 : air <= 150 ? 2 : air <= 200 ? 3 : air <= 300 ? 4 : 5;
    const Color colors[] = {green, Color(251,223,86), gold, red, Color(198,141,245), Color(229,100,154)};
    const char *labels[] = {"Good", "Moderate", "Sensitive groups", "Unhealthy", "Very unhealthy", "Hazardous"};
    rounded(d, 190, 39, 112, 51, bg, colors[level], 6);
    d.printf(246, 46, f, colors[level], TextAlign::TOP_CENTER, "AQI %.0f", air);
    d.print(246, 67, f, colors[level], TextAlign::TOP_CENTER, labels[level]);
  } else d.print(296, 52, f, muted, TextAlign::TOP_RIGHT, "AQI --");

  float lo = 120, hi = -60, wind_lo = 0, wind_hi = 10;
  extend(temperatures, lo, hi);
  extend(wind, wind_lo, wind_hi);
  extend(gust, wind_lo, wind_hi);
  if (lo <= hi) {
    lo = std::floor(lo / 5) * 5;
    hi = std::max(lo + 10, std::ceil(hi / 5) * 5);
    wind_hi = std::ceil(wind_hi / 5) * 5;
    const Plot temp_plot{35, 112, 248, 82, lo, hi}, wind_plot{35, 112, 248, 82, 0, wind_hi};
    rounded(d, 32, 108, 255, 91, panel, grid, 5);
    for (int y : {112, 153, 194}) d.line(35, y, 283, y, grid);
    d.printf(31, 106, f, gold, TextAlign::TOP_RIGHT, "%.0f", hi);
    d.printf(31, 183, f, gold, TextAlign::TOP_RIGHT, "%.0f", lo);
    d.printf(287, 106, f, blue, "%.0f", wind_hi);
    d.print(287, 183, f, blue, "0");
    temp_plot.trace(d, temperatures, plot_progress, false, gold, false, 4, hours);
    wind_plot.trace(d, wind, plot_progress, false, blue, false, 4, hours);
    wind_plot.trace(d, gust, plot_progress, false, blue, true, 4, hours);
    d.print(35, 199, f, muted, "4 AM");
    d.print(283, 199, f, muted, TextAlign::TOP_RIGHT, "11 PM");
  } else d.print(160, 143, f, muted, TextAlign::CENTER, "Hourly forecast unavailable");
  d.print(79, 218, f, gold, TextAlign::TOP_CENTER, "Temp F");
  d.print(159, 218, f, blue, TextAlign::TOP_CENTER, "Wind mph");
  d.print(246, 218, f, blue, TextAlign::TOP_CENTER, "-- Gusts");
}

inline std::string duration_label(float minutes) {
  const int value = std::max(1, static_cast<int>(std::lround(minutes)));
  return value < 60 ? std::to_string(value) + "m" : std::to_string(value / 60) + "h " + std::to_string(value % 60) + "m";
}

inline void battery_trace(Display &d, const Series<samples> &history, int x, int y, int width, int height, Color tint, float progress) {
  rounded(d, x, y, width, height, bg, grid, 4);
  float lo = 100, hi = 0;
  extend(history, lo, hi);
  if (lo > hi) return;
  const Plot plot{x + 4,y + 4,width - 9,height - 9,std::max(0.f, lo-6.f),std::min(100.f, hi+6.f)};
  plot.trace(d, history, progress, true, tint);
}

inline void battery_row(Display &d, BaseFont *f, BaseFont *big, int y, const char *name, float soc, const std::string &detail,
                        Color tint, const Series<samples> &history, float progress) {
  box(d, y, 59);
  d.print(16, y + 8, f, ink, name);
  battery_trace(d, history, 141, y+5, 96, 26, tint, progress);
  d.print(16, y + 37, f, tint, detail.c_str());
  d.print(304, y + 3, big, tint, TextAlign::TOP_RIGHT, reading(soc, "%", 0).c_str());
}

inline void battery_detail_chart(Display &d, BaseFont *f, int tab, const Series<samples> &soc,
                                 const BatteryFlowHistory &flows, float progress) {
  const bool powerwall = tab == 1, bluetti = tab == 2;
  const auto &primary = powerwall ? flows.powerwall_kw : bluetti ? flows.bluetti_ac_in : flows.car_miles;
  float soc_lo = 100, soc_hi = 0, flow_lo = INFINITY, flow_hi = -INFINITY;
  extend(soc, soc_lo, soc_hi);
  extend(primary, flow_lo, flow_hi);
  if (bluetti) extend(flows.bluetti_ac_out, flow_lo, flow_hi);
  const bool have_soc = soc_lo <= soc_hi, have_flow = flow_lo <= flow_hi;
  const float floor = have_soc ? std::clamp(std::floor(soc_lo / 10) * 10, 0.f, 80.f) : 0;
  const float ceiling = have_soc ? std::max(floor + 20, std::ceil(soc_hi / 10) * 10) : 100;
  const float magnitude = have_flow ? std::max(std::abs(flow_lo), std::abs(flow_hi)) : 0;
  const float step = powerwall ? (magnitude <= 2 ? 1 : 2) : bluetti ? (magnitude <= 200 ? 50 : 200) : (magnitude <= 20 ? 5 : 20);
  const float limit = std::max(step, std::ceil(magnitude / step) * step);
  const Plot level{41, 115, 230, 85, floor, ceiling};
  const Plot flow{level.x, level.y, level.width, level.height, powerwall ? -limit : 0, limit};
  const int right = level.x + level.width;
  rounded(d, level.x-4, level.y-4, level.width+9, level.height+9, panel, grid, 5);
  d.print(33, 94, f, gold, TextAlign::TOP_RIGHT, "%");
  d.print(279, 94, f, blue, powerwall ? "kW" : bluetti ? "W" : "mi");
  for (int tick = 0; tick <= 2; ++tick) {
    const int y = level.y + level.height * tick / 2;
    d.line(level.x, y, right, y, grid);
    if (have_soc) d.printf(33, y-7, f, gold, TextAlign::TOP_RIGHT, "%.0f", ceiling - (ceiling-floor)*tick/2);
    if (have_flow) {
      const float value = limit - (limit-flow.low)*tick/2;
      if (powerwall && value != 0) d.printf(279, y-7, f, value < 0 ? blue : green, "%+.0f", value);
      else d.printf(279, y-7, f, blue, "%g", value);
    }
  }
  if (powerwall && have_flow) {
    auto charge = primary, discharge = primary;
    for (size_t i = 0; i < primary.size(); ++i) {
      if (!std::isfinite(primary[i])) continue;
      charge[i] = std::min(0.f, primary[i]);
      discharge[i] = std::max(0.f, primary[i]);
    }
    flow.trace(d, discharge, progress, false, green);
    flow.trace(d, charge, progress, false, blue, true);
  } else if (bluetti) {
    flow.trace(d, flows.bluetti_ac_out, progress, false, green);
    flow.trace(d, primary, progress, false, blue, true);
  } else {
    flow.trace(d, primary, progress, false, blue, false, 0, samples, true);
  }
  level.trace(d, soc, progress, true, gold);
  if (!have_soc && !have_flow) d.print(160, 155, f, muted, TextAlign::CENTER, "History unavailable");
  else if (!have_flow) d.print(160, 94, f, muted, TextAlign::TOP_CENTER, powerwall || bluetti ? "No power history" : "No mileage history");
  else if (!have_soc) d.print(160, 94, f, muted, TextAlign::TOP_CENTER, "No charge history");
  d.print(level.x, 205, f, muted, "24h ago");
  d.print(right, 205, f, muted, TextAlign::TOP_RIGHT, "Latest");
  d.print(16, 222, f, gold, "Charge %");
  if (powerwall || bluetti) {
    d.print(101, 222, f, blue, powerwall ? "-- Charging" : "-- AC in");
    d.print(216, 222, f, green, powerwall ? "Discharging" : "AC out");
  } else d.print(101, 222, f, blue, "Miles driven");
}

inline void batteries(Display &d, BaseFont *f, BaseFont *big, int tab, float power_soc, float power, float reserve,
                      float blu_soc, float input, float output, float ac_input, float ac_output, bool stale, float runtime, float car_soc, float range,
                      float miles, bool cached_range, const Series<samples> &powerwall_history,
                      const Series<samples> &bluetti_history, const Series<samples> &car_history,
                      const BatteryFlowHistory &flows, float plot_progress = 1.f) {
  const auto detail = [](float value, bool watts) -> std::string {
    if (!std::isfinite(value)) return "Rate unavailable";
    if (std::abs(value) < (watts ? 25.f : 0.05f)) return "Idle";
    return std::string(value < 0 ? "Charging " : "Discharging ") +
        (watts ? "~" : "") + reading(std::abs(value), watts ? " W" : " kW", watts ? 0 : 2);
  };
  const auto tint = [](float value, float threshold) {
    return !std::isfinite(value) || std::abs(value) < threshold ? muted : value < 0 ? green : gold;
  };
  const float net = stale ? NAN : output - input;
  std::string bluetti = stale ? "Bluetooth stale" : detail(net, true);
  if (!stale && std::isfinite(runtime) && runtime >= 0 && runtime <= 30000 && net > 0) {
    bluetti += " | ~" + duration_label(runtime) + " left";
  }
  const auto car = (cached_range ? "Last range " : "Est. range ") + reading(range, " mi", 0) +
      "  |  " + reading(miles, " mi today", 1);
  const auto pw_detail = detail(power, false);
  const Color pw_tint = tint(power, .05f), blu_tint = tint(net, 25), car_tint = blue;
  if (!tab) {
    battery_row(d, f, big, 34, battery_titles[0], power_soc, pw_detail, pw_tint, powerwall_history, plot_progress);
    battery_row(d, f, big, 102, battery_titles[1], blu_soc, bluetti, blu_tint, bluetti_history, plot_progress);
    battery_row(d, f, big, 170, battery_titles[2], car_soc, car, car_tint, car_history, plot_progress);
    return;
  }
  const auto &history = tab == 1 ? powerwall_history : tab == 2 ? bluetti_history : car_history;
  const Color color = tab == 1 ? pw_tint : tab == 2 ? blu_tint : car_tint;
  const float soc = tab == 1 ? power_soc : tab == 2 ? blu_soc : car_soc;
  d.print(12, 33, big, color, reading(soc,"%",0).c_str());
  d.print(306, 44, f, color, TextAlign::TOP_RIGHT, (tab == 1 ? pw_detail : tab == 2 ? bluetti : "Last reported charge").c_str());
  if (tab == 1) d.printf(12, 71, f, muted, "Backup reserve %s", reading(reserve,"%",0).c_str());
  else if (tab == 2) d.printf(12, 71, f, muted, "AC in %s  |  AC out %s", reading(stale ? NAN : ac_input," W",0).c_str(), reading(stale ? NAN : ac_output," W",0).c_str());
  else d.print(12, 71, f, muted, car.c_str());
  battery_detail_chart(d, f, tab, history, flows, plot_progress);
}

enum class Hold { Unknown, Temporary, Permanent };

inline Hold hold_kind(const std::string &preset, const std::string &permanent) {
  if (preset != "hold") return Hold::Unknown;
  if (permanent == "True" || permanent == "true" || permanent == "1") return Hold::Permanent;
  if (permanent == "False" || permanent == "false" || permanent == "0") return Hold::Temporary;
  return Hold::Unknown;
}

struct Zone {
  float room = NAN, target = NAN, low = NAN, high = NAN, step = 1;
  std::string mode, action;
  Hold hold = Hold::Unknown;
};

inline bool thermostat_available(const std::string &mode) {
  return !mode.empty() && mode != "unknown" && mode != "unavailable";
}

enum class ThermostatAction { None, Lower, Raise, Off, Heat, Cool };
constexpr int target_y = 97, modes_y = 160, thermostat_button_height = 52;
constexpr int lower_x = 12, raise_x = 230, target_button_width = 78;
constexpr int mode_left = 12, mode_pitch = 101, mode_width = 94;
constexpr const char *thermostat_modes[] = {"off", "heat", "cool"};
constexpr const char *thermostat_mode_labels[] = {"Off", "Heat", "Cool"};
constexpr ThermostatAction thermostat_mode_actions[] = {ThermostatAction::Off, ThermostatAction::Heat, ThermostatAction::Cool};

inline const char *requested_mode(ThermostatAction action) {
  for (int i = 0; i < 3; ++i) {
    if (action == thermostat_mode_actions[i]) return thermostat_modes[i];
  }
  return nullptr;
}

inline float adjusted(const Zone &zone, int delta) {
  if ((zone.mode != "heat" && zone.mode != "cool") || !std::isfinite(zone.target) ||
      !std::isfinite(zone.low) || !std::isfinite(zone.high) || !std::isfinite(zone.step) || zone.step <= 0) return NAN;
  const float next = zone.target + delta * zone.step;
  return next >= zone.low - 0.01f && next <= zone.high + 0.01f ? next : NAN;
}

inline const char *activity(const Zone &zone) {
  if (zone.mode == "off") return "Off";
  if (zone.mode == "unknown" || zone.mode == "unavailable" || zone.mode.empty()) return "Unavailable";
  if (zone.action == "heating" || zone.action.rfind("Heating", 0) == 0) return "Heating";
  if (zone.action == "cooling" || zone.action.rfind("Cooling", 0) == 0) return "Cooling";
  if (zone.action == "idle" || zone.action == "fan" || zone.action == "off") return "Idle";
  if (zone.action == "running") return "Running";
  return "On";
}

inline void key(Display &d, BaseFont *f, int x, int y, int w, int h, const char *label, bool active) {
  rounded(d, x, y, w, h, active ? blue : panel, grid);
  d.print(x + w/2, y + h/2, f, active ? bg : muted, TextAlign::CENTER, label);
}

inline void settings_page(Display &d, BaseFont *f, const Settings &prefs) {
  const auto row = [&](int y, const char *label, const std::string &value) {
    d.print(12, y + 9, f, ink, label);
    d.print(233, y + 9, f, ink, TextAlign::TOP_CENTER, value.c_str());
    key(d, f, 153, y, 38, 34, "-", true);
    key(d, f, 273, y, 38, 34, "+", true);
  };
  row(34, "USB brightness", std::to_string(prefs.usb) + "%");
  row(73, "Battery brightness", std::to_string(prefs.battery) + "%");
  row(112, "Battery timeout", prefs.timeout ? std::to_string(prefs.timeout) + " s" : "Always on");
  key(d, f, 10, 151, 146, 34, "Device battery", true);
  key(d, f, 164, 151, 147, 34, "Effects", true);
  key(d, f, 10, 190, 146, 39, "Display style", true);
  key(d, f, 164, 190, 147, 39, "Done", true);
}

inline int settings_button(int x, int y) {
  if (y >= 190 && y < 229) {
    if (x >= 164 && x < 311) return 7;
    if (x >= 10 && x < 156) return 8;
  }
  if (y >= 151 && y < 185) {
    if (x >= 10 && x < 156) return 10;
    if (x >= 164 && x < 311) return 11;
  }
  const int row = y >= 34 && y < 68 ? 1 : y >= 73 && y < 107 ? 2 : y >= 112 && y < 146 ? 3 : 0;
  if (x >= 153 && x < 191) return -row;
  if (x >= 273 && x < 311) return row;
  return 0;
}

inline constexpr const char *clear_mode_labels[] = {"Off", "Cycle", "Random", "Fixed"};

inline void effects_settings(Display &d, BaseFont *f, const Settings &prefs) {
  d.print(12, 34, f, muted, "Screen clearing");
  for (int i = 0; i < 4; ++i) {
    key(d, f, 10 + i * 77, 52, 69, 36, clear_mode_labels[i], static_cast<int>(prefs.clear) == i);
  }
  d.print(12, 94, f, muted, "Fixed effect");
  d.print(160, 115, f, prefs.clear == ClearMode::Fixed ? ink : muted, TextAlign::TOP_CENTER,
          effect_names[std::min(prefs.fixed,effect_count(prefs.style)-1)]);
  key(d, f, 10, 108, 58, 33, "<", prefs.clear == ClearMode::Fixed);
  key(d, f, 253, 108, 58, 33, ">", prefs.clear == ClearMode::Fixed);
  key(d, f, 10, 148, 96, 35, prefs.terminal_reveal ? "Reveal: On" : "Reveal: Off", prefs.terminal_reveal);
  key(d, f, 112, 148, 96, 35, prefs.plotter ? "Plotter: On" : "Plotter: Off", prefs.plotter);
  key(d, f, 214, 148, 97, 35, prefs.wake ? "Wake: On" : "Wake: Off", prefs.wake);
  key(d, f, 10, 190, 146, 39, "Preview", true);
  key(d, f, 164, 190, 147, 39, "Back", true);
}

inline int effects_button(int x, int y) {
  if (y >= 52 && y < 88 && x >= 10 && x < 310 && (x-10)%77 < 69) return 1 + (x-10)/77;
  if (y >= 108 && y < 141) {
    if (x >= 10 && x < 68) return 5;
    if (x >= 253 && x < 311) return 6;
  }
  if (y >= 148 && y < 183) {
    if (x >= 10 && x < 106) return 7;
    if (x >= 112 && x < 208) return 9;
    if (x >= 214 && x < 311) return 10;
  }
  if (y >= 190 && y < 229) {
    if (x >= 10 && x < 156) return 11;
    if (x >= 164 && x < 311) return 8;
  }
  return 0;
}

inline constexpr const char *style_labels[] = {"Graphic", "Terminal: Color", "Terminal: Amber", "Terminal: Green"};

inline void display_style_settings(Display &d, BaseFont *f, const Settings &prefs) {
  for (int i = 0; i < 4; ++i) {
    key(d, f, 10, 34 + 38 * i, 301, 34, style_labels[i], static_cast<int>(prefs.style) == i);
  }
  key(d, f, 10, 190, 301, 39, "Back", true);
}

inline int display_style_button(int x, int y) {
  if (x < 10 || x >= 311) return -1;
  if (y >= 34 && y < 186 && (y-34)%38 < 34) return (y-34)/38;
  return y >= 190 && y < 229 ? 4 : -1;
}

inline void device_battery_page(Display &d, BaseFont *f, BaseFont *big, const DeviceBatteryEstimate &status,
                                float percentage, bool usb, bool charging) {
  d.print(14, 43, big, ink, reading(percentage,"%",0).c_str());
  d.print(304, 50, f, usb ? green : muted, TextAlign::TOP_RIGHT, usb ? (charging ? "Charging" : "USB power") : "On battery");
  box(d, 86, 86);
  d.print(16, 92, f, muted, usb ? "Estimated time to full" : "Estimated time left");
  if (usb && percentage >= 100) d.print(16, 116, big, green, "Fully charged");
  else if (usb && !charging) d.print(16, 118, f, muted, "Not charging");
  else if (status.usb == usb && status.charging == charging && std::isfinite(status.minutes)) {
    d.print(16, 114, big, ink, ("~" + duration_label(status.minutes)).c_str());
    d.print(16, 148, f, muted, "Based on recent battery drift");
  } else d.print(16, 118, f, muted, "Collecting data");
  key(d, f, 10, 190, 301, 39, "Back", true);
}

inline const char *hold_label(const Zone &zone) {
  return zone.hold == Hold::Permanent ? "Holding setpoint" : zone.hold == Hold::Temporary ? "Temporary setpoint" : "Setpoint";
}

inline Color activity_color(const char *state) {
  return *state == 'H' ? gold : *state == 'C' ? blue : muted;
}

inline void thermostat_control(Display &d, BaseFont *f, BaseFont *big, const Zone &zone, bool can_control) {
  d.print(12, 36, f, muted, "Room temperature");
  d.print(12, 53, big, ink, reading(zone.room, " F").c_str());
  const auto *state = activity(zone);
  d.print(306, 50, f, activity_color(state), TextAlign::TOP_RIGHT, state);
  d.line(12, 87, 307, 87, grid);
  d.print(160, 99, f, muted, TextAlign::TOP_CENTER, hold_label(zone));
  d.print(160, 117, big, ink, TextAlign::TOP_CENTER, reading(zone.mode == "off" ? NAN : zone.target, " F").c_str());
  key(d, big, lower_x, target_y, target_button_width, thermostat_button_height, "-", can_control && std::isfinite(adjusted(zone, -1)));
  key(d, big, raise_x, target_y, target_button_width, thermostat_button_height, "+", can_control && std::isfinite(adjusted(zone, 1)));
  const bool available = can_control && thermostat_available(zone.mode);
  for (int i = 0; i < 3; ++i) {
    const int x = mode_left + mode_pitch * i;
    const bool selected = zone.mode == thermostat_modes[i];
    rounded(d, x, modes_y, mode_width, thermostat_button_height, selected ? (available ? blue : grid) : panel, grid, 11);
    d.print(x + mode_width / 2, modes_y + thermostat_button_height / 2, f, selected && available ? bg : available ? ink : muted,
            TextAlign::CENTER, thermostat_mode_labels[i]);
  }
}

inline void thermostat_trace(Display &d, BaseFont *f, const ThermostatTrace &trace, int x, int y, int width, int height,
                             bool numbers = false, float plot_progress = 1.f) {
    rounded(d, x-4, y-4, width+9, height+9, bg, grid, 5);
    float lo = 120, hi = -60;
    extend(trace.room, lo, hi);
    extend(trace.target, lo, hi);
    extend(trace.high, lo, hi);
    if (lo > hi) {
      d.print(x + width/2, y + height/2, f, muted, TextAlign::CENTER, "History unavailable");
      return;
    }
    lo = std::floor(lo / 2) * 2;
    hi = std::max(lo + 4, std::ceil(hi / 2) * 2);
    const Plot plot{x, y, width, height, lo, hi};
    if (trace.activity.size() == thermostat_samples) {
      for (int column = 0; column <= plot.width; ++column) {
        const int i = column * thermostat_samples / (plot.width + 1);
        const char state = trace.activity[i];
        if (state < '1' || state > '3' || !std::isfinite(trace.room[i])) continue;
        const float position = column * (thermostat_samples - 1.f) / plot.width;
        const int left = position, right = std::min(thermostat_samples - 1, left + 1);
        float room = trace.room[i];
        if (std::isfinite(trace.room[left]) && std::isfinite(trace.room[right])) {
          room = trace.room[left] + (trace.room[right] - trace.room[left]) * (position - left);
        }
        const bool heat = state == '1' || (state == '3' && column % 2 == 0);
        d.line(plot.x + column, plot.row(room), plot.x + column, plot.y + plot.height,
               heat ? thermostat_heat_fill : thermostat_cool_fill);
      }
    }
    d.line(plot.x, plot.y, plot.x + plot.width, plot.y, grid);
    d.line(plot.x, plot.y + plot.height, plot.x + plot.width, plot.y + plot.height, grid);
    if (numbers) {
      d.printf(x - 8, y - 4, f, muted, TextAlign::TOP_RIGHT, "%.0f", hi);
      d.printf(x - 8, y + height - 10, f, muted, TextAlign::TOP_RIGHT, "%.0f", lo);
      d.line(x, y + height/2, x + width, y + height/2, grid);
    }
    const auto steps = [&](const Series<thermostat_samples> &values) {
      for (int i = 1; i < thermostat_samples; i++) {
        if (!std::isfinite(values[i-1]) || !std::isfinite(values[i])) continue;
        const int start = plot.x + plot.width * (i - 1) / (thermostat_samples - 1);
        const int end = plot.x + plot.width * i / (thermostat_samples - 1);
        const int y = plot.row(values[i-1]), next_y = plot.row(values[i]);
        for (int x = start; x < end; x++) if ((x - plot.x) % 8 < 4) d.draw_pixel_at(x, y, muted);
        if (next_y != y) d.line(end, y, end, next_y, muted);
      }
    };
    steps(trace.target);
    steps(trace.high);
    plot.trace(d, trace.room, plot_progress);
}

inline void thermostat_overview(Display &d, BaseFont *f, BaseFont *big, const Zone &down, const Zone &up,
                               const ThermostatTrace &down_trace, const ThermostatTrace &up_trace, float plot_progress = 1.f) {
  const auto row = [&](int y, const char *name, const Zone &zone, const ThermostatTrace &trace) {
    box(d, y, 83);
    d.print(15, y + 4, f, ink, name);
    d.print(15, y + 19, big, ink, reading(zone.room, " F").c_str());
    const auto *state = activity(zone);
    d.print(15, y + 46, f, activity_color(state), state);
    if (zone.mode != "off" && std::isfinite(zone.target)) {
      const char *prefix = zone.hold == Hold::Permanent ? "Holding " : zone.hold == Hold::Temporary ? "Temporary " : "Setpoint ";
      d.printf(15, y + 63, f, muted, "%s%s", prefix, reading(zone.target, " F", zone.target == std::round(zone.target) ? 0 : 1).c_str());
    }
    thermostat_trace(d, f, trace, 157, y + 12, 140, 55, false, plot_progress);
  };
  row(32, "Downstairs", down, down_trace);
  row(122, "Upstairs", up, up_trace);
  d.print(12, 215, f, gold, "Room");
  d.print(61, 215, f, muted, "-- Setpoint");
  d.print(155, 215, f, muted, "24h ago");
  d.print(300, 215, f, muted, TextAlign::TOP_RIGHT, "Now");
}

inline void thermostat_expanded(Display &d, BaseFont *f, BaseFont *big, const Zone &zone, const ThermostatTrace &trace,
                                float plot_progress = 1.f) {
  d.print(10, 34, big, ink, reading(zone.room, " F").c_str());
  const auto *state = activity(zone);
  d.print(306, 44, f, activity_color(state), TextAlign::TOP_RIGHT, state);
  if (zone.mode != "off" && std::isfinite(zone.target)) d.printf(10, 65, f, muted, "%s %s", hold_label(zone), reading(zone.target," F").c_str());
  thermostat_trace(d, f, trace, 38, 95, 263, 103, true, plot_progress);
  d.print(38, 204, f, muted, "24h ago");
  d.print(301, 204, f, muted, TextAlign::TOP_RIGHT, "Now");
  d.print(10, 222, f, gold, "Room");
  d.print(59, 222, f, muted, "-- Setpoint");
  d.print(164, 222, f, red, "Heating");
  d.print(239, 222, f, blue, "Cooling");
}

inline ThermostatAction thermostat_button(int x, int y) {
  if (y >= target_y && y < target_y + thermostat_button_height) {
    if (x >= lower_x && x < lower_x + target_button_width) return ThermostatAction::Lower;
    if (x >= raise_x && x < raise_x + target_button_width) return ThermostatAction::Raise;
  } else if (y >= modes_y && y < modes_y + thermostat_button_height) {
    for (int i = 0; i < 3; ++i) {
      const int left = mode_left + mode_pitch * i;
      if (x >= left && x < left + mode_width) return thermostat_mode_actions[i];
    }
  }
  return ThermostatAction::None;
}

inline Series<samples> demo_curve(int kind) {
  Series<samples> values;
  for (int i = 0; i < samples; i++) {
    const float t = i / 95.f;
    switch (kind) {
      case 0: values[i] = 2.3f - t * 4.8f + 3.8f * std::exp(-std::pow((t - .75f) * 32.f, 2.f)) + .2f * std::sin(i * 1.47f); break;
      case 1: values[i] = t < .60f ? std::max(0.f, 4.9f * std::sin((t - .28f) * 7.9f)) * (t >= .28f) : NAN; break;
      case 2: values[i] = 68.7f + .8f * std::sin(i / 9.f) + .18f * std::sin(i * 1.19f); break;
      case 3: values[i] = 67.3f + 1.1f * std::sin(i / 11.f + .4f); break;
      default: values[i] = 37.f + 8.f * std::sin((t - .4f) * 5.f); break;
    }
  }
  return values;
}

inline void demo(Display &d, BaseFont *f, BaseFont *big, int page, int tab, float plot_progress = 1.f) {
  const Zone down{69.3f,70,40,90,1.f,"heat","heating",Hold::Temporary}, up{67.5f,68,50,90,1.f,"heat","idle"};
  if (page == 0) {
    Series<hours> sun;
    for (int i = 0; i < hours; i++) sun[i] = i >= 7 && i <= 17 ? 4.5f * std::sin((i-7)*3.14159f/10.f) : 0.f;
    auto house = demo_curve(0);
    for (auto &v : house) v = 1.1f + std::abs(v) * 0.7f;
    home(d, f, big, -2256, 31.92f, 3.02f, 6.84f, 18.5f, 1.81f, 27.64f, demo_curve(0), demo_curve(1), sun, house, plot_progress);
  } else if (page == 1) {
    if (tab) {
      static const DailyWeather example{{{{"Fri","partlycloudy",27,54}, {"Sat","sunny",26,43},
          {"Sun","cloudy",30,44}, {"Mon","snowy",18,38}, {"Tue","rainy",25,41}}}, 1};
      five_day_weather(d, f, example, true, plot_progress);
      return;
    }
    Series<hours> temp, wind, gust;
    for (int i = 0; i < hours; i++) {
      temp[i] = 41 + 12 * std::sin((i - 8.f) * .24f);
      wind[i] = 9 + 4 * std::sin(i * .44f);
      gust[i] = wind[i] + 4 + 3 * std::sin(i * .81f);
    }
    weather(d, f, big, "partlycloudy", 49, 9, 42, temp, wind, gust, plot_progress);
  } else if (page == 2) {
    static const auto example = [](int seed) {
      Series<samples> values;
      for (int i = 0; i < samples; ++i) values[i] = 74 + 10*std::sin((i+seed)*.075f) - seed*.15f;
      return values;
    };
    static const auto power = example(5), bluetti = example(33), car = example(44);
    static const auto flows = [] {
      BatteryFlowHistory result;
      for (int i = 0; i < samples; ++i) {
        result.powerwall_kw[i] = i > 76 ? -2.45f : i > 44 && i < 65 ? -3.f + std::sin(i*.6f) : .9f + std::sin(i*.19f)*.8f;
        result.bluetti_ac_in[i] = i < 37 || (i > 59 && i < 73) ? 310.f + 135.f * std::sin(i*.48f) : 0;
        result.bluetti_ac_out[i] = 145 + 55 * std::sin(i * .41f);
        result.car_miles[i] = i < 28 ? 0 : i < 38 ? (i-28)*1.8f : i < 72 ? 18 : 18 + std::min(i-72,12)*1.1f;
      }
      return result;
    }();
    batteries(d, f, big, tab, 74, -2.45f, 20, 58, 0, 151, 0, 151, false, 226, 67, 209.9f, 13.2f, false, power, bluetti, car, flows, plot_progress);
  } else {
    static const auto trace = [](bool upstairs) {
      ThermostatTrace result;
      const auto curve = demo_curve(upstairs ? 3 : 2);
      for (int i = 0; i < thermostat_samples; i++) {
        result.room[i] = curve[i * samples / thermostat_samples];
        result.target[i] = (upstairs ? 67 : 68) + (i >= 98 ? 2 : 0);
        result.activity += (i + (upstairs ? 12 : 0)) % 44 < 9 ? (upstairs ? '2' : '1') : '0';
      }
      return result;
    };
    static const auto down_trace = trace(false), up_trace = trace(true);
    if (tab == 0) thermostat_overview(d, f, big, down, up, down_trace, up_trace, plot_progress);
    else if (tab < 3) thermostat_control(d, f, big, tab == 1 ? down : up, false);
    else thermostat_expanded(d, f, big, tab == 3 ? down : up, tab == 3 ? down_trace : up_trace, plot_progress);
  }
}
}  // namespace pocket
