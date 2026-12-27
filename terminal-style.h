#pragma once

#include "esphome.h"
#include "dashboard-data.h"
#include "terminal-reveal.h"
#include <algorithm>
#include <cstring>

namespace pocket {
using esphome::Color;
using esphome::display::BaseFont;
using esphome::display::Display;

inline bool terminal_mono(DisplayStyle style) {
  return style == DisplayStyle::Amber || style == DisplayStyle::Green;
}

inline Color terminal_background(DisplayStyle style, Color background) {
  return terminal_mono(style) ? Color(8, 9, 8) : background;
}

inline Color terminal_tint(DisplayStyle style, Color source) {
  if (!terminal_mono(style)) return source;
  // Thresholds preserve the dashboard's visual hierarchy instead of weighting RGB luminance.
  const float high = std::max({source.r,source.g,source.b});
  float level = high / 255.f;
  if (source.r <= 66 && source.g <= 80 && source.b <= 96) level *= 0.65f; // grid and frames
  else if (source.r > 220 && source.g >= 142 && source.g < 190 && source.b < 100) level = 1.f; // measured trace
  else if (source.r <= 92 && source.g >= 155 && source.b >= 190) level *= 0.72f; // blue forecast/secondary trace
  else if (source.r >= 165 && source.r <= 183 && source.g >= 180 && source.g <= 193 && source.b <= 200) level *= 0.77f;
  const Color base = style == DisplayStyle::Amber ? Color(255,178,51) : Color(110,255,125);
  return Color(base.r * level, base.g * level, base.b * level);
}

// Render the existing pages onto one character grid. Coordinates and tap targets
// stay in screen pixels; geometry is quantized to the eight dots of a Braille cell.
class TerminalCanvas : public Display {
 public:
  static constexpr int cell_w = 6, cell_h = 12, cols = 53, rows = 20;

  static constexpr int cell_count = cols * rows;

  bool ready(Color background, Color surface, DisplayStyle style) {
    if (!cells_) {
      esphome::RAMAllocator<Cell> allocator(esphome::RAMAllocator<Cell>::ALLOC_EXTERNAL);
      cells_ = allocator.allocate(cols * rows);
    }
    blank_ = pack(background);
    panel_ = pack(surface);
    style_ = style;
    return cells_ != nullptr;
  }

  void update() override {}
  esphome::display::DisplayType get_display_type() override { return esphome::display::DISPLAY_TYPE_COLOR; }
  void fill(Color color) override {
    std::fill_n(cells_, cols * rows, Cell{});
    background_ = terminal_background(style_, color);
  }

  void draw_pixel_at(int x, int y, Color color) override {
    if (x < 0 || y < 0 || x >= cols * cell_w || y >= rows * cell_h || is_point_clipped(x,y)) return;
    // Unicode Braille places the first six bits in columns and the last two in the bottom row.
    static constexpr uint8_t bits[4][2] = {{1,8},{2,16},{4,32},{64,128}};
    const auto dot = bits[(y % cell_h) / 3][(x % cell_w) / 3];
    auto &cell = cells_[y / cell_h * cols + x / cell_w];
    const auto tint = pack(color);
    if (tint == blank_ || tint == panel_) {
      cell.mask &= ~dot;
      cell.heat &= ~dot;
      cell.cool &= ~dot;
      return;
    }
    if (tint == pack(thermostat_heat_fill) || tint == pack(thermostat_cool_fill)) {
      const bool heat = tint == pack(thermostat_heat_fill);
      const int gx = x / 3, gy = y / 3;
      // Dense area textures, not separated columns. Mono cooling keeps diagonal cutouts.
      if (!terminal_mono(style_) || (heat ? (gx + 2 * gy) % 5 != 0 : (gx + gy) % 3 != 0)) {
        (heat ? cell.heat : cell.cool) |= dot;
      }
      return;
    }
    cell.mask |= dot;
    cell.dot_color = tint;
    if (color.w == 0xA1 || tint == pack(plotter_trace_color) || tint == pack(plotter_head_color)) cell.plot = true;
  }

  void put(int x, int y, const char *text, Color color) {
    if (y < 0 || y >= rows * cell_h) return;
    int column = (x + cell_w / 2) / cell_w;
    for (auto c = text; *c && column < cols; ++column) {
      const char *end = next(c);
      if (column >= 0 && !is_point_clipped(column * cell_w + 1, y)) {
        auto &cell = cells_[y / cell_h * cols + column];
        std::memset(cell.text, 0, sizeof(cell.text));
        std::memcpy(cell.text, c, std::min<size_t>(end - c, sizeof(cell.text) - 1));
        cell.text_color = pack(color);
      }
      c = end;
    }
  }

  bool has_grid() const { return cells_ != nullptr; }
  bool has_text(int i) const { return cells_[i].text[0] && cells_[i].text[0] != ' '; }
  bool occupied(int i) const {
    const auto &cell = cells_[i];
    return cell.text[0] ? cell.text[0] != ' ' : (cell.mask | cell.heat | cell.cool) != 0;
  }

  void paint(Display &screen, BaseFont *text, BaseFont *braille, int i, int x, int y,
             const Color *override = nullptr, float brightness = 1.f) const {
    const auto &cell = cells_[i];
    const bool textual = cell.text[0] != 0;
    Color color = override ? *override : unpack(textual ? cell.text_color : cell.dot_color);
    if (!override && textual && (cell.text_color == blank_ || cell.text_color == panel_)) color = {235,240,245};
    if (!override && !textual && cell.mask == 0xFF) brightness *= .68f;
    const auto tone = terminal_tint(style_, color);
    color = Color(tone.r * brightness, tone.g * brightness, tone.b * brightness);
    if (textual) {
      text->print(x, y, &screen, color, cell.text, background_);
      return;
    }
    const auto area = [&](uint8_t mask, Color tint) {
      mask &= ~cell.mask;
      if (!mask) return;
      const auto shade = terminal_tint(style_, override ? *override : tint);
      const float intensity = brightness * (override ? .65f : .85f);
      draw_braille(screen,braille,x,y,mask,Color(shade.r*intensity,shade.g*intensity,shade.b*intensity));
    };
    area(cell.heat,thermostat_heat_fill);
    area(cell.cool,thermostat_cool_fill);
    if (cell.mask) draw_braille(screen, braille, x, y, cell.mask, color);
  }

  void dust(Display &screen, BaseFont *font, int x, int y, bool plume, Color color) const {
    draw_braille(screen, font, x, y, plume ? 0x14 : 0x40, terminal_tint(style_, color));
  }

  void smoke(Display &screen, BaseFont *font, int x, int y, float drift) const {
    const float fade = 1.f - drift * drift;
    const Color plume(169 * fade, 179 * fade, 189 * fade);
    const Color trail(106 * fade, 116 * fade, 126 * fade);
    draw_braille(screen,font,x,y,drift < .48f ? 0x2a : 0x14,terminal_tint(style_,plume));
    if (drift > .18f) draw_braille(screen,font,x+2,y+8,0x14,terminal_tint(style_,trail));
  }

  void show(Display &screen, BaseFont *text, BaseFont *braille, int elapsed_ms = -1) const {
    screen.fill(background_);
    for (int r = 0; r < rows; ++r) {
      const float interval = 14.f / reveal_line_speed(terminal_reveal.seed, r);
      const int delay = r * 8 + reveal_hash(terminal_reveal.seed ^ static_cast<uint32_t>(r)) % 35;
      for (int c = 0; c < cols; ++c) {
        const int i = r * cols + c, x = c * cell_w, y = r * cell_h;
        if (!occupied(i)) continue;
        if (elapsed_ms >= 0 && !cells_[i].plot) {
          const int age = elapsed_ms - (delay + static_cast<int>(c * interval));
          if (age < 0) continue;
          if (age < 70) {
            const auto bits = reveal_hash(terminal_reveal.seed + i * 521U + age / glitch_frame_ms);
            const auto flash = terminal_tint(style_, Color(247,251,255));
            if (cells_[i].text[0]) {
              static constexpr char choices[] = "!@#%&*+=:;<>0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
              const char glyph[] = {choices[bits % (sizeof(choices) - 1)], 0};
              text->print(x,y,&screen,flash,glyph,background_);
            } else {
              draw_braille(screen,braille,x,y,static_cast<uint8_t>((bits & 0x7F) | 0x01),flash);
            }
            continue;
          }
          if (age < 210) {
            const float blend = (age - 70) / 140.f;
            const auto &cell = cells_[i];
            auto settle = unpack(cell.text[0] ? cell.text_color : cell.dot_color);
            if (!cell.text[0] && !cell.mask) settle = cell.heat ? thermostat_heat_fill : thermostat_cool_fill;
            if (cell.text[0] && (cell.text_color == blank_ || cell.text_color == panel_)) settle = {235,240,245};
            const float glow = 1.f - blend * blend * (3.f - 2.f * blend);
            const Color tint(settle.r + (255 - settle.r) * glow, settle.g + (255 - settle.g) * glow, settle.b + (255 - settle.b) * glow);
            paint(screen,text,braille,i,x,y,&tint);
            continue;
          }
        }
        paint(screen,text,braille,i,x,y);
      }
    }
  }

  static const char *next(const char *c) {
    do { ++c; } while ((static_cast<unsigned char>(*c) & 0xC0) == 0x80);
    return c;
  }

 protected:
  int get_width_internal() override { return 320; }
  int get_height_internal() override { return 240; }

 private:
  void draw_braille(Display &screen, BaseFont *font, int x, int y, uint8_t mask, Color color) const {
    const int unicode = 0x2800 + mask;
    const char glyph[] = {static_cast<char>(0xE0 | (unicode >> 12)), static_cast<char>(0x80 | ((unicode >> 6) & 63)),
                          static_cast<char>(0x80 | (unicode & 63)), 0};
    font->print(x, y, &screen, color, glyph, background_);
  }
  struct Cell { uint16_t text_color = 0, dot_color = 0; uint8_t mask = 0, heat = 0, cool = 0; char text[5]{}; bool plot = false; };
  static uint16_t pack(Color c) { return ((c.r & 0xF8) << 8) | ((c.g & 0xFC) << 3) | (c.b >> 3); }
  static Color unpack(uint16_t c) { return Color((c >> 8) & 0xF8, (c >> 3) & 0xFC, (c << 3) & 0xF8); }
  Cell *cells_ = nullptr;
  Color background_{};
  DisplayStyle style_ = DisplayStyle::TerminalColor;
  uint16_t blank_ = 0, panel_ = 0;
};

class TerminalGridFont : public BaseFont {
 public:
  explicit TerminalGridFont(TerminalCanvas &canvas) : canvas_(canvas) {}
  void measure(const char *text, int *w, int *x, int *baseline, int *h) override {
    *w = 0;
    for (const char *c = text; *c; c = TerminalCanvas::next(c)) *w += TerminalCanvas::cell_w;
    *x = 0;
    *baseline = 9;
    *h = TerminalCanvas::cell_h;
  }
  void print(int x, int y, Display *, Color color, const char *text, Color) override { canvas_.put(x, y, text, color); }
 private:
  TerminalCanvas &canvas_;
};

inline TerminalCanvas terminal_canvas;
}  // namespace pocket
