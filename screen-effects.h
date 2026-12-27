#pragma once

#include "esphome.h"
#include "dashboard-data.h"
#include "terminal-style.h"
#include "esphome/components/display/display_color_utils.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace pocket {
using esphome::Color;
using esphome::display::Display;

class EffectCanvas : public Display {
 public:
  static constexpr int width = 320, height = 240, cell = 8;

  bool allocate() {
    if (!pixels_) {
      esphome::RAMAllocator<uint16_t> allocator(esphome::RAMAllocator<uint16_t>::ALLOC_EXTERNAL);
      pixels_ = allocator.allocate(width * height);
    }
    return pixels_ != nullptr;
  }

  void update() override {}
  esphome::display::DisplayType get_display_type() override { return esphome::display::DISPLAY_TYPE_COLOR; }
  void fill(Color color) override { std::fill_n(pixels_, width * height, pack(color)); }
  void draw_pixel_at(int x, int y, Color color) override {
    if (x >= 0 && x < width && y >= 0 && y < height) pixels_[y * width + x] = pack(color);
  }
  void blit(Display &display) const {
    display.draw_pixels_at(0, 0, width, height, reinterpret_cast<const uint8_t *>(pixels_),
                           esphome::display::COLOR_BITNESS_565, true);
  }
  void phosphor(float p) {
    if (p < 0.f || p >= 1.f) return;
    constexpr int lead = 25, tail = 106;
    const int head = static_cast<int>(p * (height + lead + tail)) - lead;
    for (int y = std::max(0,head-tail); y < std::min(height,head+lead); ++y) {
      const float distance = std::abs(y-head) / float(y <= head ? tail : lead);
      const float falloff = 1.f - distance;
      const float gain = 1.f + .82f * falloff * falloff * (3.f - 2.f*falloff);
      auto *row = pixels_ + y*width;
      for (int x = 0; x < width; ++x) {
        const auto rgb = __builtin_bswap16(row[x]);
        const int r = (rgb >> 11) & 31, g = (rgb >> 5) & 63, b = rgb & 31;
        if (r + g + b < 9) continue;
        row[x] = __builtin_bswap16((std::min(31,int(r*gain)) << 11) | (std::min(63,int(g*gain)) << 5) | std::min(31,int(b*gain)));
      }
    }
  }
  void blit_changes(Display &display, EffectCanvas &previous) const {
    // Flush strips outside the driver's update(), so they do not merge into one full-screen rectangle.
    for (int top = 0; top < height; top += 16) {
      const int bottom = std::min(height, top + 16);
      int left = width, right = 0;
      for (int y = top; y < bottom; ++y) {
        const auto *next = pixels_ + y * width;
        const auto *old = previous.pixels_ + y * width;
        if (!std::memcmp(next, old, width * sizeof(uint16_t))) continue;
        int first = 0, last = width;
        while (next[first] == old[first]) ++first;
        while (next[last - 1] == old[last - 1]) --last;
        left = std::min(left, first);
        right = std::max(right, last);
      }
      if (left >= right) continue;
      left &= ~1;
      right = (right + 1) & ~1;
      display.draw_pixels_at(left, top, right - left, bottom - top, reinterpret_cast<const uint8_t *>(pixels_),
                             esphome::display::COLOR_BITNESS_565, true, left, top, width - right);
    }
    previous.copy_from(*this);
  }
  bool has_ink(int x, int y, Color background, Color panel) const {
    const auto blank = pack(background), surface = pack(panel);
    for (int dy = 0; dy < cell; ++dy) {
      for (int dx = 0; dx < cell; ++dx) {
        const auto pixel = pixels_[(y + dy) * width + x + dx];
        if (pixel != blank && pixel != surface) return true;
      }
    }
    return false;
  }
  void copy_from(const EffectCanvas &other) { std::memcpy(pixels_, other.pixels_, width * height * sizeof(uint16_t)); }
  void erase_cell(int x, int y, Color color) {
    const auto pixel = pack(color);
    for (int dy = 0; dy < cell; ++dy) std::fill_n(pixels_ + (y + dy) * width + x, cell, pixel);
  }
  void tint_cell(const EffectCanvas &source, int x, int y, Color background, Color panel, Color color) {
    const auto blank = pack(background), surface = pack(panel), tint = pack(color);
    for (int dy = 0; dy < cell; ++dy) {
      auto *dest = pixels_ + (y + dy) * width + x;
      const auto *original = source.pixels_ + (y + dy) * width + x;
      for (int dx = 0; dx < cell; ++dx) if (original[dx] != blank && original[dx] != surface) dest[dx] = tint;
    }
  }
  void fragment(const EffectCanvas &source, int x, int y, int dx, int dy, Color background, Color panel, Color ink) {
    const auto blank = pack(background), surface = pack(panel);
    for (int yy = 0; yy < cell; ++yy) {
      for (int xx = 0; xx < cell; ++xx) {
        const auto pixel = source.pixels_[(y + yy) * width + x + xx];
        if (pixel != blank && pixel != surface) {
          draw_pixel_at(dx + xx, dy + yy, ink);
        }
      }
    }
  }

 protected:
  int get_width_internal() override { return width; }
  int get_height_internal() override { return height; }

 private:
  static uint16_t pack(Color c) {
    return __builtin_bswap16(((c.r & 0xF8) << 8) | ((c.g & 0xFC) << 3) | (c.b >> 3));
  }
  uint16_t *pixels_ = nullptr;
};

enum class ScreenEffect : uint8_t { Flame, DoomFire, Sandstorm, Burn, Crumble, GlyphRain };

class ScreenEffects {
 public:
  void start(int page, int tab, int direction, ClearMode mode, int fixed, DisplayStyle style) {
    reset_reveal();
    if (mode == ClearMode::Off) return;
    const auto count = static_cast<size_t>(effect_count(style));
    if (order_count_ != count) {
      order_count_ = count;
      next_ = count;
      cycle_ %= count;
    }
    if (mode == ClearMode::Fixed) {
      effect_ = static_cast<ScreenEffect>(std::clamp(fixed, 0, static_cast<int>(count-1)));
    } else if (mode == ClearMode::Cycle) {
      effect_ = static_cast<ScreenEffect>(cycle_);
      cycle_ = (cycle_ + 1) % count;
    } else {
      if (next_ == count) shuffle();
      if (played_ && order_[next_] == effect_) {
        if (next_ + 1 == count) shuffle();
        else std::swap(order_[next_], order_[next_+1]);
      }
      effect_ = order_[next_++];
    }
    played_ = true;
    from_page_ = page;
    from_tab_ = tab;
    direction_ = direction;
    seed_ = esphome::random_uint32();
    frame_count_ = 0;
    running_ = true;
    captured_ = false;
  }
  bool running() const { return running_; }
  void cancel() { running_ = false; }
  void reset_reveal() { reveal_cached_ = reveal_ready_ = false; }

  void wake_light(float progress) { if (reveal_ready_) frame_.phosphor(progress); }

  template<class Render> bool capture_reveal(Display &display, Render render) {
    if (display.get_width() != width || display.get_height() != height || !source_.allocate() || !frame_.allocate()) return false;
    render(frame_);
    reveal_ready_ = true;
    return true;
  }

  void flush_reveal(Display &display) {
    if (!reveal_ready_) return;
    if (reveal_cached_) frame_.blit_changes(display, source_);
    else { frame_.blit(display); source_.copy_from(frame_); reveal_cached_ = true; }
    reveal_ready_ = false;
  }

  template<class Render> bool draw(Display &display, Color background, Color panel, Render render,
                                   DisplayStyle style, BaseFont *text, BaseFont *braille) {
    if (!running_) return false;
    if (!captured_) {
      if (display.get_width() != width || display.get_height() != height || !source_.allocate() || !frame_.allocate()) {
        cancel();
        return false;
      }
      render(source_, from_page_, from_tab_, -1);
      style_ = style;
      glyphs_ = style != DisplayStyle::Dashboard && terminal_canvas.has_grid();
      if (!glyphs_) {
        for (int i = 0; i < count; ++i) fuel_[i] = source_.has_ink(x(i), y(i), background, panel);
      }
      if (effect_ == ScreenEffect::Burn) seed_burn();
      heat_.fill(0);
      fire_step_ = 0;
      captured_ = true;
      start_ms_ = millis();
    }
    constexpr unsigned durations[] = {3600, 3200, 1900, 2350, 2500, 2000};
    const auto elapsed = millis() - start_ms_;
    const auto duration = durations[static_cast<int>(effect_)];
    if (elapsed >= duration) {
      if (elapsed) ESP_LOGI("screen_effects", "Effect %u: %.1f frames/s (%u frames)",
          static_cast<unsigned>(effect_), 1000.f * frame_count_ / elapsed, static_cast<unsigned>(frame_count_));
      cancel();
      return false;
    }
    ++frame_count_;
    const float progress = static_cast<float>(elapsed) / duration;
    if (glyphs_) clear_glyphs(terminal_background(style_,background), progress, text, braille);
    else {
      frame_.copy_from(source_);
      if (effect_ == ScreenEffect::DoomFire) doom_fire(terminal_background(style_,background), progress);
      else clear_cells(terminal_background(style_,background), panel, progress);
    }
    frame_.blit(display);
    return true;
  }

 private:
  static constexpr int width = EffectCanvas::width, height = EffectCanvas::height, cell = EffectCanvas::cell;
  static constexpr int cols = width / cell, rows = height / cell, count = cols * rows;
  static int x(int i) { return i % cols * cell; }
  static int y(int i) { return i / cols * cell; }

  void shuffle() {
    const auto last = effect_;
    for (size_t i = 0; i < order_count_; ++i) order_[i] = static_cast<ScreenEffect>(i);
    for (size_t i = order_count_ - 1; i > 0; --i) std::swap(order_[i], order_[esphome::random_uint32() % (i + 1)]);
    if (played_ && order_.front() == last) std::swap(order_.front(), order_[1 + esphome::random_uint32() % (order_count_ - 1)]);
    next_ = 0;
  }
  uint32_t noise(uint32_t bits) const {
    bits ^= seed_;
    bits ^= bits >> 16;
    bits *= 0x7feb352dU;
    bits ^= bits >> 15;
    return bits;
  }

  // A few tiny terminal symbols, with quarter-turns for larger windblown particles.
  void symbol(int px, int py, unsigned index, Color color, int turn = 0, int scale = 1) {
    static constexpr uint32_t shapes[] = {0x00001000, 0x00411040, 0x00427C84, 0x01151151, 0x00AE6EA0, 0x01FFFFFF};
    uint32_t bits = shapes[index % std::size(shapes)];
    color = terminal_tint(style_, color);
    for (int j = 0; bits; ++j, bits >>= 1) {
      if (!(bits & 1)) continue;
      const int a = j % 5, b = j / 5;
      const int rotation = turn & 3;
      const int xx = rotation == 0 ? a : rotation == 1 ? 4 - b : rotation == 2 ? 4 - a : b;
      const int yy = rotation == 0 ? b : rotation == 1 ? a : rotation == 2 ? 4 - b : 4 - a;
      for (int dy = 0; dy < scale; ++dy) for (int dx = 0; dx < scale; ++dx)
        frame_.draw_pixel_at(px + scale * xx + dx, py + scale * yy + dy, color);
    }
  }

  float cell_age(int i, float p, uint32_t bits) const {
    const float jitter = (bits & 255) / 255.f;
    if (effect_ == ScreenEffect::Flame) return (p - .16f * jitter) / (.62f + ((bits >> 8) & 255) * (.34f / 255.f) - .16f * jitter);
    if (effect_ == ScreenEffect::Burn) return (p - ignition_[i]) / .23f;
    if (effect_ == ScreenEffect::Sandstorm) {
      const float along = direction_ < 0 ? 1.f - x(i) / float(width) : x(i) / float(width);
      return (p - .40f * along - .12f * jitter) / .46f;
    }
    return (p - .32f * jitter) / .60f;
  }

  void seed_burn() {
    std::array<int, 3> origins{};
    const int seeds = 1 + noise(0x27d4eb2dU) % origins.size();
    static_assert(TerminalCanvas::cell_count <= count);
    const int cells = glyphs_ ? TerminalCanvas::cell_count : count;
    const auto fuel = [&](int i) { return glyphs_ ? terminal_canvas.occupied(i) : fuel_[i]; };
    const auto point_x = [&](int i) { return glyphs_ ? i % TerminalCanvas::cols * TerminalCanvas::cell_w : x(i); };
    const auto point_y = [&](int i) { return glyphs_ ? i / TerminalCanvas::cols * TerminalCanvas::cell_h : y(i); };
    int chosen = 0;
    for (int j = 0; j < seeds; ++j) {
      const int first = noise(1777 + j) % cells;
      for (int i = 0; i < cells; ++i) {
        const int candidate = (first + i * 17) % cells;
        if (!fuel(candidate)) continue;
        bool separated = true;
        for (int n = 0; n < chosen; ++n) {
          const int dx = point_x(candidate) - point_x(origins[n]), dy = point_y(candidate) - point_y(origins[n]);
          if (dx*dx + dy*dy < 38*38) separated = false;
        }
        if (!separated) continue;
        origins[chosen++] = candidate;
        break;
      }
    }
    float farthest = 1.f;
    for (int i = 0; i < cells; ++i) {
      float best = width + height;
      for (int j = 0; j < chosen; ++j) {
        const int dx = point_x(i) - point_x(origins[j]), dy = point_y(i) - point_y(origins[j]);
        const float angle = std::atan2(static_cast<float>(dy), static_cast<float>(dx));
        const float uneven = 1.f + .19f * std::sin(3 * angle + j) + .12f * std::sin(7 * angle - 2 * j);
        const float gap = std::hypot(static_cast<float>(dx), static_cast<float>(dy));
        best = std::min(best, gap * uneven + j * 12);
      }
      ignition_[i] = best * (.90f + (noise(i) & 255) * (.20f / 255.f));
      farthest = std::max(farthest, ignition_[i]);
    }
    for (int i = 0; i < cells; ++i) ignition_[i] = .035f + .70f * ignition_[i] / farthest;
    smoke_anchor_ = -1;
    if (glyphs_) {
      for (int i = 0; i < cells; ++i) {
        if (fuel(i) && point_y(i) >= 48 && (smoke_anchor_ < 0 || ignition_[i] < ignition_[smoke_anchor_])) smoke_anchor_ = i;
      }
    }
  }

  void clear_glyphs(Color background, float p, BaseFont *text, BaseFont *braille) {
    frame_.fill(background);
    if (effect_ == ScreenEffect::GlyphRain) { glyph_rain(p, background, text, braille); return; }
    for (int i = 0; i < TerminalCanvas::cell_count; ++i) {
      if (!terminal_canvas.occupied(i)) continue;
      const int x = i % TerminalCanvas::cols * TerminalCanvas::cell_w;
      const int y = i / TerminalCanvas::cols * TerminalCanvas::cell_h;
      const auto bits = noise(i);
      if (effect_ == ScreenEffect::Flame) {
        const bool letter = terminal_canvas.has_text(i);
        const float start = ((noise((i / TerminalCanvas::cols) * 17 + (i % TerminalCanvas::cols) / 4) & 255) / 255.f) * .45f;
        const float age = (p - start) / .48f;
        if (age < .04f) terminal_canvas.paint(frame_,text,braille,i,x,y);
        else if (age < .65f) {
          const Color flame = age < .23f ? Color(255,217,50) : age < .40f ? Color(255,135,30) : Color(219,48,36);
          if (letter) terminal_canvas.paint(frame_,text,braille,i,x,y,&flame,1.f-.55f*age);
          else terminal_canvas.paint(frame_,text,braille,i,x,y,nullptr,std::max(.12f,1.f-1.35f*age));
        } else if (letter && age < 1.f && bits % 7 == 0) {
          const float drift = (age-.65f) / .35f;
          const auto gray = static_cast<uint8_t>(154-105*drift);
          terminal_canvas.dust(frame_,braille,x+std::lround(std::sin(i+drift*4)*5*drift),
                               y-drift*(13+bits%15),drift<.45f,Color(gray,gray,gray));
        }
      } else if (effect_ == ScreenEffect::DoomFire) {
        const float edge = height+8-p*(height+65) + 13*std::sin(x*.037f+p*5) + 7*std::sin(x*.078f-p*4);
        const float depth = y-edge;
        if (depth < 0) terminal_canvas.paint(frame_,text,braille,i,x,y);
        else if (depth < 15.f) {
          const Color ember = depth < 6 ? Color(255,222,117) : Color(248,114,27);
          terminal_canvas.paint(frame_,text,braille,i,x,y,&ember,1.f-depth/40.f);
        } else if (depth < 48 && bits%3 != 0) {
          const float lift = (depth-15)/33.f;
          terminal_canvas.dust(frame_,braille,x+std::lround(std::sin(i+p*22)*4),y-lift*28,
              lift < .5f,Color(243-102*lift,108-63*lift,30));
        }
      } else if (effect_ == ScreenEffect::Sandstorm) {
        const float sweep = direction_ < 0 ? 1.f-x/float(width) : x/float(width);
        const float age = (p-.32f*sweep-(bits&255)*(.16f/255.f))/.49f;
        if (age < 0) { terminal_canvas.paint(frame_,text,braille,i,x,y); continue; }
        if (age >= 1.f) continue;
        const int dx = direction_ * (age*.23f+age*age) * (73+bits%150);
        const int dy = std::lround(std::sin(i*.67f+age*7)*age*(9+bits%12));
        const Color sand(249,177,87);
        if (age < .69f && (terminal_canvas.has_text(i) || bits%3 == 0)) {
          terminal_canvas.paint(frame_,text,braille,i,x+dx,y+dy,&sand,1.f-age*.55f);
        } else if (bits%3 == 0) {
          terminal_canvas.dust(frame_,braille,x+dx,y+dy,age<.78f,Color(190*(1.f-age),138*(1.f-age),54*(1.f-age)));
        }
      } else if (effect_ == ScreenEffect::Burn) {
        const float age = (p - ignition_[i]) / .23f;
        if (age < 0) {
          terminal_canvas.paint(frame_,text,braille,i,x,y);
        } else if (age < .74f) {
          const Color ember = age < .14f ? Color(255,251,234) : age < .31f ? Color(255,216,65) :
              age < .5f ? Color(255,131,30) : Color(211,51,21);
          terminal_canvas.paint(frame_,text,braille,i,x,y,&ember,age < .5f ? 1.f : std::max(.18f,1.f-age));
        }
      } else {
        // Adjacent glyphs often fall together, but keep the clusters sparse and recognizable.
        const auto group = noise((i / TerminalCanvas::cols) * 73 + (i % TerminalCanvas::cols) / 3);
        const float start = .09f + (group & 255) * (.43f / 255.f) + (bits % 11) * .002f;
        if (p < start) { terminal_canvas.paint(frame_,text,braille,i,x,y); continue; }
        const float fall = std::min(1.f,(p-start)/(.23f + (group % 9)*.008f));
        const int floor_y = height - TerminalCanvas::cell_h - bits % 6;
        const int drift = (static_cast<int>((group >> 8) % 9)-4) * fall;
        const int dest_y = y + (floor_y - y)*fall*fall;
        if (fall < 1.f) terminal_canvas.paint(frame_,text,braille,i,x+drift,dest_y,nullptr,1.f-.4f*fall);
        else if (bits % 3 == 0 && p < .93f) {
          const float vacuum = std::clamp((p - .72f)/.21f,0.f,1.f);
          const uint8_t gray = 124 - 83*vacuum;
          terminal_canvas.dust(frame_,braille,x+drift+(width/2-x)*vacuum*vacuum,
                               dest_y+24*vacuum*vacuum,false,Color(gray,gray,gray));
        }
      }
    }
    // Paint smoke over all the glyphs; it lives almost a second after ignition.
    if (effect_ != ScreenEffect::Burn) return;
    for (int i = 0; i < TerminalCanvas::cell_count; ++i) {
      const auto bits = noise(i + 0x1244U);
      const int y = i / TerminalCanvas::cols * TerminalCanvas::cell_h;
      if ((i != smoke_anchor_ && bits % 21 != 0) || y < 24 || ignition_[i] > .49f || !terminal_canvas.occupied(i)) continue;
      const float drift = (p - ignition_[i] - .068f) / .43f;
      if (drift < 0 || drift >= 1.f) continue;
      const int x = i % TerminalCanvas::cols * TerminalCanvas::cell_w;
      const int sway = std::lround(std::sin(i + drift * 3.5f) * 8 * drift);
      terminal_canvas.smoke(frame_,braille,x+sway,y-smoke_rise(drift,bits),drift);
    }
  }

  void glyph_rain(float p, Color background, BaseFont *text, BaseFont *braille) {
    constexpr char symbols[] = "0123456789+*#:-=";
    for (int c=0; c<TerminalCanvas::cols; ++c) {
      const auto grain = noise(c * 137U);
      const float delay = (grain & 255) * (.24f / 255.f);
      const float head = (p-delay) * (TerminalCanvas::rows+7) / .69f;
      for (int r=0; r<TerminalCanvas::rows; ++r) {
        const int i=r*TerminalCanvas::cols+c, x=c*TerminalCanvas::cell_w, y=r*TerminalCanvas::cell_h;
        const float distance = head-r;
        if (distance < 0.f) {
          if (terminal_canvas.occupied(i)) terminal_canvas.paint(frame_,text,braille,i,x,y);
        } else if (distance < 5.f && head >= 0.f && noise(i)%5 != 0) {
          const float glow = 1.f-distance/5.f;
          const auto color = terminal_tint(style_,Color(95*glow,250*glow,165*glow));
          const auto bits = noise(i + static_cast<int>(p*29) * 1374);
          const char glyph[] = {symbols[bits % (sizeof(symbols)-1)],0};
          text->print(x,y,&frame_,color,glyph,background);
        }
      }
    }
  }

  void clear_cells(Color background, Color panel, float p) {
    static constexpr Color flame[] = {{255,217,50}, {255,135,30}, {231,49,36}, {113,31,27}};
    for (int i = 0; i < count; ++i) {
      const float age = cell_age(i, p, noise(i));
      if (effect_ == ScreenEffect::Flame && fuel_[i] && age >= .10f && age < .70f) {
        const int stage = age < .27f ? 0 : age < .43f ? 1 : age < .59f ? 2 : 3;
        frame_.tint_cell(source_, x(i), y(i), background, panel, terminal_tint(style_, flame[stage]));
      } else if (effect_ == ScreenEffect::Burn && fuel_[i] && age >= 0.f && age < .40f) {
        const auto tint = age < .15f ? Color(255, 245, 209) : age < .27f ? Color(255, 218, 59) : Color(255, 123, 23);
        frame_.tint_cell(source_, x(i), y(i), background, panel, tint);
      } else if (age >= (effect_ == ScreenEffect::Flame ? .70f : effect_ == ScreenEffect::Burn ? .40f : 0.f)) {
        frame_.erase_cell(x(i), y(i), background);
      }
    }
    for (int i = 0; i < count; ++i) {
      if (!fuel_[i]) continue;
      const auto bits = noise(i);
      const float age = cell_age(i, p, bits);
      if (age < 0 || age >= 1) continue;
      const int px = x(i) + 1, py = y(i) + 1;
      switch (effect_) {
        case ScreenEffect::Flame: {
          if (age < .70f) break;
          const float drift = (age - .70f) / .30f;
          const uint8_t gray = 176 - 105 * drift;
          symbol(px + std::lround(std::sin(i + p * 28) * drift * 5), py - drift * (8 + bits % 17),
                 2 - static_cast<int>(drift * 2), Color(gray, gray, gray));
          break;
        }
        case ScreenEffect::Burn: {
          if (age >= .40f && age < .72f && bits % 3 != 0) {
            symbol(px, py, age < .56f ? 3 : 1, age < .56f ? Color(221, 58, 24) : Color(137, 30, 39));
          }
          break;
        }
        case ScreenEffect::Sandstorm: {
          const int drift = direction_ * age * age * (72 + bits % 180);
          const int sway = std::lround(std::sin(i + p * 19) * age * 13);
          const uint8_t glow = 228 - age * 132;
          const bool tumble = bits % 5 == 0;
          symbol(px + drift, py + sway, tumble ? 3 : 1, Color(glow, glow * .75f, glow * .43f),
                 tumble ? static_cast<int>(age * 10) : 0, bits % 7 == 0 ? 1 : 2);
          break;
        }
        case ScreenEffect::Crumble: {
          if (bits % 3 != 0) break;
          const float fall = std::min(1.f, age / .54f);
          const int pile = height - 7 - bits % 8;
          const float vacuum = std::max(0.f, (p - .64f) / .30f);
          const int dx = (width / 2 - px) * vacuum * vacuum;
          const int yy = py + (pile - py) * fall * fall + vacuum * vacuum * 58;
          const uint8_t gray = 185 - 83 * age;
          const Color charcoal(gray, gray, gray);
          if (age < .50f) frame_.fragment(source_, x(i), y(i), px + dx, yy, background, panel, charcoal);
          else if (bits % 2 == 0 && age < .74f) symbol(px + dx, yy, 1, charcoal);
          break;
        }
        default: break;
      }
    }
    if (effect_ != ScreenEffect::Burn) return;
    for (int i = 0; i < count; ++i) {
      const auto bits = noise(i + 0x1244U);
      if (!fuel_[i] || bits % 21 != 0 || y(i) < 24 || ignition_[i] > .49f) continue;
      const float drift = (p - ignition_[i] - .068f) / .43f;
      if (drift < 0 || drift >= 1.f) continue;
      const uint8_t gray = 169 * (1.f - drift * drift);
      const int sway = std::lround(std::sin(i + drift * 3.5f) * 8 * drift);
      symbol(x(i)+sway,y(i)-smoke_rise(drift,bits),drift < .48f ? 1 : 0,Color(gray,gray,gray));
    }
  }

  static int smoke_rise(float drift, uint32_t bits) {
    // Ease out so the hot plume rises quickly before drifting away as it cools.
    return std::lround(drift*(2.f-drift)*(53+bits%30));
  }

  void doom_fire(Color background, float p) {
    static constexpr Color colors[] = {{150,39,18}, {226,61,24}, {255,119,30}, {255,181,47}, {255,231,145}};
    const int tick = static_cast<int>(p * 116.f);
    // A shared rising edge, with wide curls and a little cell jitter instead of independent burns.
    const auto front = [&](int col, int time) {
      return rows + 2.f - time * .42f + 1.55f * std::sin(col * .23f + time * .078f) +
          .92f * std::sin(col * .54f - time * .11f);
    };
    while (fire_step_ < tick) {
      ++fire_step_;
      std::array<uint8_t, count> next;
      for (int i = 0; i < count; ++i) {
        const auto bits = noise(i + count * fire_step_);
        const int neighbor = std::clamp(i % cols + static_cast<int>(bits % 3) - 1, 0, cols - 1);
        const int below = std::min(rows - 1, i / cols + 1) * cols + neighbor;
        const float depth = i / cols - front(i % cols, fire_step_);
        const int cooling = 2 + static_cast<int>((bits >> 8) % 3);
        int heat = std::max(heat_[i] - 3, heat_[below] - cooling);
        if (depth >= 0 && depth < 3.5f && fire_step_ < 85) {
          heat = std::max(heat, fuel_[i] ? 25 + static_cast<int>(bits % 5) : 13 + static_cast<int>(bits % 7));
        }
        next[i] = std::max(0, heat);
      }
      heat_ = next;
    }
    for (int i = 0; i < count; ++i) {
      if (i / cols >= front(i % cols, tick)) frame_.erase_cell(x(i), y(i), background);
      const int heat = heat_[i] * std::min(1.f, (1.f - p) * 4);
      if (heat < 3) continue;
      const int stage = std::min(4, heat / 6);
      symbol(x(i) + 1, y(i) + 1, stage + 1, colors[stage]);
    }
  }

  EffectCanvas source_, frame_;
  std::array<bool, count> fuel_{};
  std::array<uint8_t, count> heat_{};
  std::array<float, count> ignition_{};
  std::array<ScreenEffect, std::size(effect_names)> order_{};
  size_t next_ = 0, order_count_ = 0;
  size_t cycle_ = 0;
  uint32_t start_ms_ = 0, seed_ = 0, frame_count_ = 0;
  int from_page_ = 0, from_tab_ = 0, direction_ = 1, fire_step_ = 0, smoke_anchor_ = -1;
  ScreenEffect effect_ = ScreenEffect::Flame;
  DisplayStyle style_ = DisplayStyle::Dashboard;
  bool glyphs_ = false;
  bool running_ = false, captured_ = false, played_ = false, reveal_cached_ = false, reveal_ready_ = false;
};

inline ScreenEffects screen_effects;
}  // namespace pocket
