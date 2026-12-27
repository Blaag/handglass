#pragma once

#include "esphome.h"
#include <algorithm>
#include <cstring>

namespace pocket {
using esphome::Color;
using esphome::display::BaseFont;
using esphome::display::Display;

constexpr int text_reveal_ms = 1200;
constexpr int grid_reveal_ms = 1900;
constexpr int glitch_frame_ms = 33;

inline uint32_t reveal_hash(uint32_t bits) {
  bits ^= bits >> 16;
  bits *= 0x7feb352dU;
  bits ^= bits >> 15;
  return bits;
}

inline float reveal_line_speed(uint32_t seed, int row) {
  return .50f + (reveal_hash(seed ^ (0x9e3779b9U * (row + 1))) % 1001) * .001f;
}

struct TerminalReveal {
  bool pending = false;
  uint32_t started = 0, seed = 0, duration = text_reveal_ms;
  unsigned frames = 0;

  void start(bool enabled, bool grid = false) {
    pending = enabled;
    started = millis();
    frames = 0;
    duration = grid ? grid_reveal_ms : text_reveal_ms;
    if (enabled) seed = esphome::random_uint32();
  }

  int frame() {
    if (!pending) return -1;
    const auto elapsed = millis() - started;
    if (elapsed >= duration) {
      ESP_LOGI("screen_effects", "Terminal Reveal: %.1f frames/s (%u frames)", 1000.f * frames / elapsed, frames);
      pending = false;
      return -1;
    }
    ++frames;
    return static_cast<int>(elapsed);
  }
};

inline TerminalReveal terminal_reveal;

// The LilyGO's 450-baud effect. Keep each original character's advance and clip
// replacement glyphs to that space, so proportional text and alignment stay put.
class RevealFont : public BaseFont {
 public:
  RevealFont(BaseFont *font, int elapsed_ms) : font_(font), elapsed_ms_(elapsed_ms) {}

  void measure(const char *text, int *w, int *x, int *baseline, int *h) override {
    font_->measure(text, w, x, baseline, h);
  }

  void print(int x, int y, Display *screen, Color color, const char *text, Color background) override {
    if (elapsed_ms_ < 0) {
      font_->print(x, y, screen, color, text, background);
      return;
    }
    const int delay = std::max(y, 0) / 2;
    const int elapsed = elapsed_ms_ - delay;
    if (elapsed <= 0 || !*text) return;

    constexpr int glitch_cells = 3, settle_cells = 3;
    constexpr float settle_ms = 150.f;
    int length = 0;
    for (const char *c = text; *c; c = next_character(c)) length++;
    const uint32_t field = reveal_hash(terminal_reveal.seed + static_cast<uint32_t>(x) * 131U + static_cast<uint32_t>(y) * 313U);
    const float speed = reveal_line_speed(terminal_reveal.seed, std::max(y,0)/12);
    const float interval = std::min(20000.0f / (450.0f * speed),
        static_cast<float>(text_reveal_ms - delay) / (length + glitch_cells + settle_cells));
    const float step = elapsed / interval;
    if (elapsed >= (length - 1 + glitch_cells) * interval + settle_ms) {
      font_->print(x, y, screen, color, text, background);
      return;
    }

    const char *c = text;
    for (int i = 0; *c && i <= step; i++) {
      const char *next = next_character(c);
      char original[5]{};
      std::memcpy(original, c, std::min<size_t>(next - c, sizeof(original) - 1));
      int glyph_width, bearing, baseline, glyph_height;
      font_->measure(original, &glyph_width, &bearing, &baseline, &glyph_height);
      const int advance = glyph_width + bearing;
      const float age = step - i;
      if (*c != ' ' && advance > 0) {
        const uint32_t seed = reveal_hash(field + static_cast<uint32_t>(i));
        const float pulse_at = (glitch_cells + settle_cells + 1 + (seed >> 8) % 7) * interval;
        const float age_ms = elapsed - i * interval;
        const bool inline_pulse = step < length && seed % 20 == 0;
        const bool pulse = inline_pulse && age_ms >= pulse_at && age_ms < pulse_at + glitch_frame_ms;
        if (age < glitch_cells || pulse) {
          draw_glitch(*screen, x, y, advance, glyph_height, reveal_hash(seed ^ static_cast<uint32_t>(elapsed / glitch_frame_ms)), background);
        } else {
          const float since = inline_pulse && age_ms >= pulse_at + glitch_frame_ms ? age_ms - pulse_at - glitch_frame_ms :
                              age_ms - glitch_cells * interval;
          const float t = std::clamp(since / settle_ms, 0.0f, 1.0f);
          const float glow = 1.f - t * t * (3.f - 2.f * t);
          font_->print(x, y, screen, Color(color.r + (255 - color.r) * glow, color.g + (255 - color.g) * glow,
                       color.b + (255 - color.b) * glow), original, background);
        }
      }
      x += advance;
      c = next;
    }
  }

 private:
  static const char *next_character(const char *c) {
    do { c++; } while ((static_cast<unsigned char>(*c) & 0xC0) == 0x80);
    return c;
  }

  void draw_glitch(Display &screen, int x, int y, int advance, int glyph_height, uint32_t bits, Color background) {
    static constexpr char glyphs[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789@#%&*+-=<>:;!?/";
    const char glitch[] = {glyphs[bits % (sizeof(glyphs) - 1)], '\0'};
    int w, offset, baseline, h;
    font_->measure(glitch, &w, &offset, &baseline, &h);
    screen.start_clipping(x, y, x + advance, y + glyph_height);
    font_->print(x + (advance - w) / 2 - offset, y, &screen, Color(255, 255, 255), glitch, background);
    screen.end_clipping();
  }

  BaseFont *font_;
  int elapsed_ms_;
};
}  // namespace pocket
