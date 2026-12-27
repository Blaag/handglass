#pragma once

#include "esphome.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <string_view>

namespace pocket {

struct Energy30 {
  static constexpr int days = 30;
  std::string first, last;
  float house = NAN, solar = NAN, imported = NAN, exported = NAN;
  float peak = NAN, offpeak = NAN, gas = NAN, gas_cost = NAN;
  int energy_days = 0, priced_days = 0, gas_days = 0;
  std::array<float, days> costs;

  Energy30() { costs.fill(NAN); }

  void read_totals(const std::string &packet) {
    std::string_view fields(packet);
    const auto start = take(fields), end = take(fields);
    if (!date_field(start) || !date_field(end) || start > end) return;
    float values[11];
    for (auto &value : values) if (!number(take(fields), value)) return;
    if (!fields.empty()) return;
    for (int i : {4, 7, 10}) {
      const float count = values[i];
      if (!std::isfinite(count) || count < 0 || count > days || count != std::floor(count)) return;
    }
    const bool first_report = last != end;
    first.assign(start);
    last.assign(end);
    house = values[0]; solar = values[1]; imported = values[2]; exported = values[3]; energy_days = values[4];
    peak = values[5]; offpeak = values[6]; priced_days = values[7];
    gas = values[8]; gas_cost = values[9]; gas_days = values[10];
    if (first_report) ESP_LOGI("energy30", "Accepted %d priced days through %s", priced_days, last.c_str());
  }

  void read_costs(const std::string &packet) { read_series(packet, costs); }

  static void read_series(const std::string &packet, std::array<float, days> &dest) {
    std::array<float, days> next;
    std::string_view fields(packet);
    for (auto &value : next) if (!number(take(fields), value)) return;
    if (!fields.empty()) return;
    dest = next;
  }

  static std::string_view take(std::string_view &fields) {
    const auto comma = fields.find(',');
    const auto item = fields.substr(0, comma);
    fields.remove_prefix(comma == std::string_view::npos ? fields.size() : comma + 1);
    return item;
  }

  static bool date_field(std::string_view s) {
    if (s.size() != 10 || s[4] != '-' || s[7] != '-') return false;
    for (int i : {0, 1, 2, 3, 5, 6, 8, 9}) if (s[i] < '0' || s[i] > '9') return false;
    return true;
  }

  static bool number(std::string_view field, float &value) {
    if (field == "nan" || field == "None" || field == "null") {
      value = NAN;
      return true;
    }
    const std::string text(field);
    char *end = nullptr;
    value = std::strtof(text.c_str(), &end);
    return !text.empty() && end == text.c_str() + text.size() && std::isfinite(value) && value >= 0;
  }
};

inline Energy30 energy30;

struct Gas30 {
  std::string first, last;
  float therms = NAN, cost = NAN, downstairs = NAN, upstairs = NAN, water = NAN, fixed = NAN;
  int covered = 0, priced = 0, inferred = 0;
  std::array<float, Energy30::days> usage_days, cost_days;

  Gas30() { usage_days.fill(NAN); cost_days.fill(NAN); }

  void read_totals(const std::string &packet) {
    std::string_view fields(packet);
    const auto start = Energy30::take(fields), end = Energy30::take(fields);
    if (!Energy30::date_field(start) || !Energy30::date_field(end) || start > end) return;
    float values[9];
    for (auto &value : values) if (!Energy30::number(Energy30::take(fields), value)) return;
    if (!fields.empty()) return;
    for (int i : {5, 6, 7}) {
      if (!std::isfinite(values[i]) || values[i] > Energy30::days || std::floor(values[i]) != values[i]) return;
    }
    if (values[7] > values[6] || values[6] > values[5]) return;
    first.assign(start); last.assign(end);
    therms = values[0]; cost = values[1]; downstairs = values[2]; upstairs = values[3]; water = values[4];
    covered = values[5]; priced = values[6]; inferred = values[7]; fixed = values[8];
  }
};

inline Gas30 gas30;

inline const Gas30 &demo_gas30() {
  static const auto values = [] {
    Gas30 sample;
    sample.first = "2026-11-24"; sample.last = "2026-12-23";
    sample.downstairs = 21.4f; sample.upstairs = 2.5f; sample.water = 9.1f;
    sample.therms = 33.f; sample.cost = 28.97f; sample.fixed = 13.82f;
    sample.covered = sample.priced = sample.inferred = 7;
    const float example[] = {3.2f, 4.5f, 3.7f, 4.1f, 5.f, 5.1f, 7.4f};
    for (int i = 0; i < 7; ++i) {
      sample.usage_days[23 + i] = example[i];
      sample.cost_days[23 + i] = example[i] * .878f;
    }
    return sample;
  }();
  return values;
}

inline const Energy30 &demo_energy30() {
  static const auto values = [] {
    Energy30 sample;
    sample.first = "2026-11-24";
    sample.last = "2026-12-23";
    sample.house = 1264.8f; sample.solar = 329.3f; sample.imported = 1018.4f; sample.exported = 68.1f;
    sample.energy_days = 30; sample.priced_days = 30; sample.gas_days = 7;
    sample.gas = 40.1f; sample.gas_cost = NAN;
    float total = 0;
    for (size_t i = 0; i < sample.costs.size(); ++i) {
      sample.costs[i] = 2.5f + 1.3f * std::sin(i * .81f) + .7f * std::sin(i * 1.3f) + (i == 20 ? 4.4f : 0.f);
      total += sample.costs[i];
    }
    sample.peak = 12.45f;
    sample.offpeak = total - sample.peak;
    return sample;
  }();
  return values;
}
}  // namespace pocket
