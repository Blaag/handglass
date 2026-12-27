#pragma once

#include "esphome.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>

namespace esphome {
inline uint32_t capture_clock = 0;
inline uint32_t capture_seed = 0;
inline uint32_t capture_millis() { return capture_clock; }
inline uint32_t capture_random() {
  capture_seed = capture_seed * 1664525U + 1013904223U;
  return capture_seed;
}
}

#define millis capture_millis
#define random_uint32 capture_random
using esphome::capture_millis;
#include "screens.h"
#include "screen-effects.h"
#include "xcel-live.h"
#undef random_uint32
#undef millis

namespace handglass_capture {
using namespace pocket;

class Framebuffer : public Display {
 public:
  static constexpr int width = 320, height = 240;
  void update() override {}
  esphome::display::DisplayType get_display_type() override { return esphome::display::DISPLAY_TYPE_COLOR; }
  void draw_pixel_at(int x, int y, Color c) override {
    if (x < 0 || x >= width || y < 0 || y >= height || !clip(x, y)) return;
    auto *pixel = rgb_.data() + (y * width + x) * 3;
    pixel[0] = (c.r & 248) | (c.r >> 5);
    pixel[1] = (c.g & 252) | (c.g >> 6);
    pixel[2] = (c.b & 248) | (c.b >> 5);
  }
  void write(std::ostream &file) const {
    file.write(reinterpret_cast<const char *>(rgb_.data()), rgb_.size());
  }

 protected:
  int get_width_internal() override { return width; }
  int get_height_internal() override { return height; }

 private:
  std::array<uint8_t, width * height * 3> rgb_{};
};

struct View { const char *name; int page, tab; };
inline constexpr View views[] = {
    {"home",0,0}, {"xcel-live",0,1}, {"electricity",0,2}, {"gas",0,3},
    {"weather-hourly",1,0}, {"weather-five-day",1,1},
    {"batteries",2,0}, {"powerwall",2,1}, {"bluetti",2,2}, {"model-y",2,3},
    {"thermostats",3,0}, {"downstairs-control",3,1}, {"upstairs-control",3,2},
    {"downstairs-history",3,3}, {"upstairs-history",3,4},
    {"settings",4,0}, {"device-battery",4,1}, {"effects",4,2}, {"display-style",4,3},
    {"offline-demo",5,0}, {"missing-history",5,1},
};
inline constexpr const char *styles[] = {"graphic", "terminal-color", "terminal-amber", "terminal-green"};
inline constexpr const char *clears[] = {"flame", "doom-fire", "sandstorm", "burn", "crumble", "glyph-rain"};
inline constexpr int fps = 24;

struct Capture {
  Framebuffer framebuffer;
  BaseFont *regular, *large, *dots, *text, *braille;
  DisplayStyle style = DisplayStyle::Dashboard;
  Settings prefs;
  float plot_progress = 1;

  void page(Display &canvas, int page, int tab, int elapsed, BaseFont *small, BaseFont *big) {
    RevealFont small_reveal(small, elapsed), big_reveal(big, elapsed);
    small = &small_reveal;
    big = &big_reveal;
    auto now = ESPTime::from_epoch_utc(1798119720);  // 2026-12-24, 1:42 p.m. display time.
    const bool settings = page == 4;
    const auto setting = settings ? static_cast<SettingsPage>(tab) : SettingsPage::Main;
    const bool offline = page == 5 && tab == 0;
    const bool missing = page == 5 && tab == 1;
    frame(canvas, small, missing ? 3 : page < 4 ? page : 0, missing ? 3 : page < 4 ? tab : 0,
          !offline, true, 82, now, settings, setting);
    if (settings) {
      switch (setting) {
        case SettingsPage::Main: settings_page(canvas, small, prefs); break;
        case SettingsPage::Battery: {
          DeviceBatteryEstimate battery;
          for (int i = 0; i <= 60; ++i) battery.sample(92.f - i / 6.f, false, false);
          device_battery_page(canvas, small, big, battery, 82, false, false);
          break;
        }
        case SettingsPage::Effects: effects_settings(canvas, small, prefs); break;
        case SettingsPage::Style: display_style_settings(canvas, small, prefs); break;
      }
    } else if (missing) {
      thermostat_expanded(canvas, small, big, Zone{69.3f,70,40,90,1.f,"heat","idle"}, ThermostatTrace{});
    } else if (page == 0 && tab == 1) {
      draw_xcel_live(canvas, small, big, dots, true, true, plot_progress);
    } else if (page == 0 && tab == 2) {
      energy30_screen(canvas, small, big, demo_energy30(), plot_progress);
    } else if (page == 0 && tab == 3) {
      gas30_screen(canvas, small, big, demo_gas30(), plot_progress);
    } else if (page == 3 && (tab == 1 || tab == 2)) {
      const Zone down{69.3f,70,40,90,1.f,"heat","heating",Hold::Temporary};
      const Zone up{67.5f,68,50,90,1.f,"heat","idle"};
      thermostat_control(canvas, small, big, tab == 1 ? down : up, true);
    } else {
      demo(canvas, small, big, page == 5 ? 0 : page, tab, plot_progress);
    }
  }

  void render(Display &canvas, int screen, int tab, int elapsed) {
    if (style == DisplayStyle::Dashboard) {
      page(canvas, screen, tab, elapsed, regular, large);
    } else {
      if (!terminal_canvas.ready(bg, panel, style)) std::exit(1);
      TerminalGridFont mono(terminal_canvas);
      page(terminal_canvas, screen, tab, -1, &mono, &mono);
      terminal_canvas.show(canvas, text, braille, elapsed);
    }
  }

  void clock(int frame_index) { esphome::capture_clock = 1000 + frame_index * 1000 / fps; }

  void transition(std::ostream &file, const View &from, const View &to, int clear,
                  bool reveal, bool plot, bool wake, int hold, int lead = fps / 2,
                  std::optional<DisplayStyle> destination = std::nullopt) {
    esphome::capture_seed = 117;
    plot_progress = 1;
    render(framebuffer, from.page, from.tab, -1);
    for (int i = 0; i < lead; ++i) framebuffer.write(file);

    int frame_index = 0;
    clock(frame_index);
    auto draw = [this](Display &canvas, int screen, int tab, int elapsed) { render(canvas, screen, tab, elapsed); };
    if (clear >= 0) {
      screen_effects.start(from.page, from.tab, 1, ClearMode::Fixed, clear, style);
      while (screen_effects.draw(framebuffer, bg, panel, draw, style, text, braille)) {
        framebuffer.write(file);
        clock(++frame_index);
      }
    }

    if (destination) style = *destination;
    screen_effects.reset_reveal();
    terminal_reveal.start(reveal, style != DisplayStyle::Dashboard);
    dashboard_motion.open_plot(plot, reveal, to.page, to.tab);
    dashboard_motion.start_wake(wake);
    do {
      const int elapsed = terminal_reveal.frame();
      plot_progress = dashboard_motion.plot_frame();
      const float glow = dashboard_motion.wake_frame();
      if (!screen_effects.capture_reveal(framebuffer, [&](Display &canvas) { draw(canvas, to.page, to.tab, elapsed); }))
        std::exit(1);
      screen_effects.wake_light(glow);
      screen_effects.flush_reveal(framebuffer);
      framebuffer.write(file);
      clock(++frame_index);
    } while (terminal_reveal.pending || dashboard_motion.plot || dashboard_motion.wake);
    for (int i = 0; i < hold; ++i) framebuffer.write(file);
  }

  void save(const std::string &path, auto &&draw) {
    std::ofstream file(path + ".rgb", std::ios::binary);
    draw(file);
    file.close();
    if (!file) std::exit(1);
  }

  void showcase(std::ostream &file, int hold) {
    // Graphic clears work on pixels. Switch to Terminal after those clears and
    // use only the framebuffer glow on the Terminal arrivals.
    constexpr int burn = static_cast<int>(ScreenEffect::Burn);
    constexpr int crumble = static_cast<int>(ScreenEffect::Crumble);
    style = DisplayStyle::Dashboard;
    transition(file, views[0], views[4], burn, false, true, false, hold);
    transition(file, views[4], views[7], crumble, false, true, false, hold);
    transition(file, views[9], views[1], -1, false, false, true, hold, hold + fps/2, DisplayStyle::TerminalColor);
    transition(file, views[1], views[13], -1, false, false, true, hold + fps/2, fps/2, DisplayStyle::Amber);
  }

  void run(const std::string &dir, const std::string &selection) {
    for (int i = 0; i < std::size(styles); ++i) {
      style = prefs.style = static_cast<DisplayStyle>(i);
      const std::string prefix = std::string(styles[i]) + '-';
      const auto make = [&](const std::string &name, auto &&draw) {
        if (selection.empty() || name == selection) save(dir + '/' + name, draw);
      };
      for (const auto &view : views) {
        make(prefix + view.name, [&](auto &file) {
          render(framebuffer, view.page, view.tab, -1);
          framebuffer.write(file);
        });
      }
      if (i > 1) continue;
      for (int effect = 0; effect < effect_count(style); ++effect) {
        make(prefix + clears[effect] + "-effect", [&](auto &file) {
          transition(file, views[0], views[4], effect, false, false, false, fps);
        });
      }
      make(prefix + "reveal-effect", [&](auto &file) { transition(file, views[0], views[13], -1, true, false, false, fps); });
      make(prefix + "plotter-effect", [&](auto &file) { transition(file, views[4], views[0], -1, false, true, false, fps); });
      make(prefix + "phosphor-wake-effect", [&](auto &file) { transition(file, views[0], views[0], -1, false, false, true, fps); });
    }
    if (selection.empty() || selection == "showcase") {
      save(dir + "/teaser", [&](auto &file) { showcase(file, fps); });
      save(dir + "/showcase", [&](auto &file) { showcase(file, fps * 2); });
    }
  }
};
}
