#pragma once

#include "esphome.h"
#include "dashboard-data.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace pocket {
using esphome::Color;
using esphome::display::BaseFont;
using esphome::display::Display;
using esphome::display::TextAlign;

struct XcelLive {
  static constexpr int count = 46;
  std::array<float, count> live{}, demo{};
  int next_live = 0, next_demo = 0, simulated_step = count;
  uint32_t reported_at = 0, cursor = 0, measured_ms = 0;
  float weighted_kw_ms = 0;
  float meter_kw = NAN, simulated_kw = 0;

  XcelLive() {
    live.fill(NAN);
    for (int i = 0; i < count; ++i) demo[i] = simulate(i);
    simulated_kw = demo.back();
  }

  void receive(float watts) {
    const auto now = millis();
    integrate(now);
    meter_kw = watts / 1000.f;
    reported_at = now;
  }

  float current(bool online, bool preview) const {
    if (preview) return simulated_kw;
    return online && millis() - reported_at <= 30000 ? meter_kw : NAN;
  }

  void sample(bool online) {
    integrate(millis());
    live[next_live] = online && measured_ms >= 15000 ? weighted_kw_ms / measured_ms : NAN;
    weighted_kw_ms = 0;
    measured_ms = 0;
    next_live = (next_live + 1) % count;
    simulated_kw = simulate(simulated_step++);
    demo[next_demo] = simulated_kw;
    next_demo = (next_demo + 1) % count;
  }

  float at(int i, bool preview) const {
    return preview ? demo[(next_demo + i) % count] : live[(next_live + i) % count];
  }

 private:
  void integrate(uint32_t now) {
    const uint32_t age = cursor - reported_at;
    if (std::isfinite(meter_kw) && age < 30000) {
      const uint32_t span = std::min(now - cursor, 30000 - age);
      weighted_kw_ms += meter_kw * span;
      measured_ms += span;
    }
    cursor = now;
  }

  static float simulate(int i) {
    const float baseline = 2.6f + 5.3f * std::sin(i * .19f) + 1.25f * std::sin(i * .58f);
    const int surge = i % 27;
    return baseline + (surge >= 17 && surge <= 20 ? 4.1f : 0.f);
  }
};

inline XcelLive xcel_live;

inline Color xcel_color(float fraction, bool exporting) {
  static constexpr Color imports[] = {{65, 255, 98}, {255, 242, 52}, {255, 145, 27}, {246, 36, 53}};
  static constexpr Color exports[] = {{64, 255, 243}, {64, 170, 255}, {182, 100, 255}};
  const auto *stops = exporting ? exports : imports;
  const int intervals = exporting ? 2 : 3;
  const float position = fraction * intervals;
  const int segment = std::min(static_cast<int>(position), intervals - 1);
  const float t = position - segment;
  const Color from = stops[segment], to = stops[segment + 1];
  return Color(std::lround(from.r + (to.r - from.r) * t), std::lround(from.g + (to.g - from.g) * t),
               std::lround(from.b + (to.b - from.b) * t));
}

inline void draw_xcel_live(Display &d, BaseFont *small, BaseFont *big, BaseFont *dots, bool online, bool preview,
                           float progress = 1.f) {
  constexpr int left = 34, right = 312, center = 142, rows = 5, cell_height = 12, levels = rows * 4;
  const Color ink(235, 240, 245), muted(175, 187, 199), grid(62, 75, 89);
  const float kw = xcel_live.current(online, preview);
  if (std::isfinite(kw)) d.printf(10, 35, big, ink, "%+.2f kW", kw == 0 ? 0.f : kw);
  else d.print(10, 43, small, muted, online ? "Meter unavailable" : "Home Assistant offline");
  d.print(right, 45, small, muted, TextAlign::TOP_RIGHT, "30s averages");
  d.print(30, center - 61, small, muted, TextAlign::TOP_RIGHT, "+10");
  d.print(30, center - 8, small, muted, TextAlign::TOP_RIGHT, "0");
  d.print(30, center + 51, small, muted, TextAlign::TOP_RIGHT, "-10");
  d.line(left, center, right, center, grid);
  d.print(right, 68, small, xcel_color(0, false), TextAlign::TOP_RIGHT, "Import");
  d.print(right, 204, small, xcel_color(0, true), TextAlign::TOP_RIGHT, "Export");
  static constexpr const char *glyphs[] = {"⠁", "⠂", "⠄", "⡀"};
  const int columns = std::min(XcelLive::count, static_cast<int>(std::ceil(progress * XcelLive::count)));
  for (int i = 0; i < columns; ++i) {
    const float sample = xcel_live.at(i, preview);
    if (!std::isfinite(sample) || sample == 0) continue;
    const bool exporting = sample < 0;
    const int height = std::max(1L, std::lround(std::min(std::abs(sample) / 10.f, 1.f) * levels));
    const int x = left + i * 6;
    const int nearest = center + (exporting ? -3 : -17);
    for (int level = 0; level < height; ++level) {
      const int dot = level % 4;
      const int y = nearest + (level / 4) * (exporting ? cell_height : -cell_height);
      const Color tint = xcel_color(static_cast<float>(level) / (levels - 1), exporting);
      const Color color = progress < 1.f ? plotter_ink(tint) : tint;
      d.print(x, y, dots, color, glyphs[exporting ? dot : 3 - dot]);
      d.print(x + 2, y, dots, color, glyphs[exporting ? dot : 3 - dot]);
    }
  }
  d.print(left, 224, small, muted, "22m 30s ago");
  d.print(right, 224, small, muted, TextAlign::TOP_RIGHT, "Now");
}
}  // namespace pocket
