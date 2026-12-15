#include "m3_evcc.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace esphome::m3_evcc {

using tessera::Font;
namespace ui = tessera::ui;

// ---------------------------------------------------------------------------------------------------------------------
// The model: which of the three modes the loadpoint is in, read from its mode select and the price switch.
// ---------------------------------------------------------------------------------------------------------------------

enum class Mode : uint8_t { NONE, UNAVAILABLE, OFF, GRID, SOLAR, PRICE };
enum class Plug : uint8_t { UNKNOWN, IN, OUT };

static constexpr uint32_t ICON_TOWER = 0xF0D3E;   // transmission-tower: charging from the grid
static constexpr uint32_t ICON_SUN = 0xF0599;     // weather-sunny: surplus solar only
static constexpr uint32_t ICON_CASH = 0xF0114;    // cash: the price mode, where a font lacks the euro sign
static constexpr uint32_t ICON_OFF = 0xF06A6;     // power-plug-off
static constexpr uint32_t ICON_STATION = 0xF05F1; // ev-station: no mode chosen yet
static const char *const EURO = "\xE2\x82\xAC";   // the euro sign, in the text fonts

// A number of a sensor's state, NAN for "unavailable", "unknown" or anything else that is no number.
static float number_of(const char *state) {
  if (!state || !*state) return NAN;
  char *end = nullptr;
  const float v = strtof(state, &end);
  return end != state && *end == 0 ? v : NAN;
}

static bool unusable(const char *state) {
  return !*state || strcmp(state, "unavailable") == 0 || strcmp(state, "unknown") == 0;
}

// ---------------------------------------------------------------------------------------------------------------------
// Drawing helpers
// ---------------------------------------------------------------------------------------------------------------------

static int lh(Font f) { return ui::line_height(f); }

static void show(lv_obj_t *o, bool on) {
  if (!o || on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
  if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void fill(lv_obj_t *o, lv_color_t c) {
  if (o && !lv_color_eq(lv_obj_get_style_bg_color(o, LV_PART_MAIN), c)) lv_obj_set_style_bg_color(o, c, 0);
}

static void ink(lv_obj_t *l, lv_color_t c) {
  if (l && !lv_color_eq(lv_obj_get_style_text_color(l, LV_PART_MAIN), c)) lv_obj_set_style_text_color(l, c, 0);
}

// "7.4" with the screen language's decimal sign.
static std::string tenths(const tessera::Plugin *plugin, float v) {
  char buf[16];
  snprintf(buf, sizeof(buf), "%.1f", v);
  std::string s = buf;
  const std::string sep = plugin->text("decimal");
  const size_t dot = s.find('.');
  if (dot != std::string::npos && !sep.empty()) s.replace(dot, 1, sep);
  return s;
}

// ---------------------------------------------------------------------------------------------------------------------
// The tile: a round well with the mode's icon, whether the car is plugged in, and its state of charge and the power.
// A tap steps the mode: grid, solar, price, grid again.
// ---------------------------------------------------------------------------------------------------------------------

class LoadpointTile : public tessera::Tile {
 public:
  explicit LoadpointTile(M3Evcc *plugin) : plugin_(plugin) {}

  void create(const tessera::TileContext &c) override {
    width_ = c.width;
    height_ = c.height;
    snprintf(mode_entity_, sizeof(mode_entity_), "%s", c.options["mode"] | "");
    snprintf(price_entity_, sizeof(price_entity_), "%s", c.options["price"] | "");
    has_soc_ = *(c.options["soc"] | "") != 0;
    has_power_ = *(c.options["power"] | "") != 0;
    has_plug_ = *(c.options["plug"] | "") != 0;
    snprintf(name_, sizeof(name_), "%s", c.name ? c.name : "");

    // The parts, made once: on_state and on_tick only paint.
    disc_ = ui::block(c.parent, theme::TRACK);
    lv_obj_set_style_radius(disc_, LV_RADIUS_CIRCLE, 0);
    icon_ = ui::label(disc_, Font::ICON_SMALL, theme::INK);
    lv_obj_set_style_text_align(icon_, LV_TEXT_ALIGN_CENTER, 0);
    euro_ = ui::label(disc_, Font::TITLE, theme::INK);
    lv_obj_set_style_text_align(euro_, LV_TEXT_ALIGN_CENTER, 0);
    name_l_ = ui::label(c.parent, Font::BODY, theme::MUTED);
    mode_l_ = ui::label(c.parent, Font::BODY, theme::INK);   // the plug's status, or what the tile lacks
    stats_l_ = ui::label(c.parent, Font::BODY, theme::MUTED);
    track_ = ui::block(c.parent, theme::TRACK);
    bar_ = ui::block(c.parent, theme::ACCENT);
    lay_out();
  }

  void on_state(JsonObjectConst data) override {
    JsonObjectConst e = data["entities"];
    // The mode: "now" is the grid, "smart" (or "pv", "minpv" of an older evcc) the sun, or the price while the
    // price switch is on.
    const char *mode = e["mode"]["state"] | "";
    const char *price = e["price"]["state"] | "";
    smart_word_[0] = 0;
    for (JsonVariantConst o : e["mode"]["attributes"]["options"].as<JsonArrayConst>()) {
      const char *v = o | "";
      if (strcmp(v, "smart") == 0 || (strcmp(v, "pv") == 0 && !smart_word_[0])) snprintf(smart_word_, sizeof(smart_word_), "%s", v);
    }
    if (!smart_word_[0]) snprintf(smart_word_, sizeof(smart_word_), "smart");
    price_usable_ = price_entity_[0] && !unusable(price);
    price_on_ = strcmp(price, "on") == 0;

    if (!mode_entity_[0]) mode_ = Mode::NONE;
    else if (unusable(mode)) mode_ = Mode::UNAVAILABLE;
    else if (strcmp(mode, "now") == 0) mode_ = Mode::GRID;
    else if (strcmp(mode, "off") == 0) mode_ = Mode::OFF;
    else mode_ = price_usable_ && price_on_ ? Mode::PRICE : Mode::SOLAR;   // smart, pv, minpv

    const char *plug = e["plug"]["state"] | "";
    plug_ = !has_plug_ || unusable(plug) ? Plug::UNKNOWN : strcmp(plug, "on") == 0 ? Plug::IN : Plug::OUT;

    soc_ = number_of(e["soc"]["state"] | "");
    power_ = number_of(e["power"]["state"] | "");
    const char *unit = e["power"]["attributes"]["unit_of_measurement"] | "W";
    if (std::isfinite(power_) && strcmp(unit, "kW") == 0) power_ *= 1000.0f;
    paint();
  }

  void on_tick(uint32_t) override {}

  void on_theme() override { paint(); }

  // One tap, one step: grid to solar, solar to price (when there is a price switch), price back to grid. Painted
  // from on_state alone: wish() shows the new mode there at once, and Home Assistant squares it.
  void on_tap() override {
    switch (mode_) {
      case Mode::NONE:
      case Mode::UNAVAILABLE:
        return;
      case Mode::GRID:
      case Mode::OFF:
        to_solar();
        return;
      case Mode::SOLAR:
        if (price_usable_) tessera::wish(price_entity_, tessera::Wish::ON_OFF, "on");
        else tessera::wish(mode_entity_, tessera::Wish::OPTION, "now");
        return;
      case Mode::PRICE:
        tessera::wish(mode_entity_, tessera::Wish::OPTION, "now");
        return;
    }
  }

 private:
  void to_solar() {
    tessera::wish(mode_entity_, tessera::Wish::OPTION, smart_word_);
    if (price_usable_ && price_on_) tessera::wish(price_entity_, tessera::Wish::ON_OFF, "off");
  }

  // Where the parts stand. Beside: the well at the left, the words to its right. Stacked, on a narrow tile: the
  // well on top, the words under it. The bar of the state of charge along the bottom when there is room.
  void lay_out() {
    const int gap = ui::px(8), bar_h = ui::px(6);
    const int least = lh(Font::ICON_SMALL) + ui::px(10);
    const bool stats = has_soc_ || has_power_;
    // The middle line: the plug's status, or the word that the tile lacks its mode.
    const bool middle = has_plug_ || !mode_entity_[0];
    const bool with_name = name_[0] != 0;
    const int room_h = height_ - (has_soc_ ? bar_h + gap : 0);   // what the hero has above the bar

    // Three sizes of the hero, the largest that fits first: a large tile reads from across the room.
    struct Size { Font name, mode, stats; int well, text_w; };
    const Size sizes[3] = {
        {Font::BODY_LARGE, Font::BODY_LARGE, Font::BODY_LARGE, ui::px(96), ui::px(150)},
        {Font::BODY, Font::BODY_LARGE, Font::BODY_LARGE, ui::px(68), ui::px(110)},
        {Font::BODY, Font::BODY, Font::BODY, ui::px(ui::large() ? 52 : 38), ui::px(72)},
    };
    auto text_h = [&](const Size &z, bool name) {
      return (middle ? lh(z.mode) : 0) + (stats ? lh(z.stats) : 0) + (name ? lh(z.name) : 0);
    };
    int pick = 2;
    for (int i = 0; i < 2; ++i)
      if (width_ - sizes[i].well - gap >= sizes[i].text_w && std::max(sizes[i].well, text_h(sizes[i], with_name)) <= room_h) {
        pick = i;
        break;
      }
    const Size &z = sizes[pick];
    f_name_ = z.name, f_mode_ = z.mode, f_stats_ = z.stats;
    const int lb = lh(f_name_), lt = lh(f_mode_), ls = lh(f_stats_);
    const int big = z.well;

    // How many lines of words, from the most to the fewest: the name, the plug, the numbers.
    bool name_on = with_name;
    int rows_text = text_h(z, name_on);

    // Beside, when the words keep at least about two short words' width next to the well.
    int d = std::min(big, height_);
    beside_ = width_ - d - gap >= ui::px(72);
    if (beside_) {
      if (rows_text > height_ && name_on) name_on = false, rows_text -= lb;
      d = std::max(least, std::min(big, height_));
      hero_h_ = std::max(d, rows_text);
    } else {
      d = std::max(least, std::min(big, height_ - rows_text - ui::px(6)));
      if (d + ui::px(6) + rows_text > height_ && name_on) {
        name_on = false, rows_text -= lb;
        d = std::max(least, std::min(big, height_ - rows_text - ui::px(6)));
      }
      hero_h_ = d + ui::px(6) + rows_text;
    }
    disc_d_ = d;
    bar_on_ = has_soc_ && hero_h_ + gap + bar_h <= height_ && height_ - hero_h_ >= ui::px(20);

    const int top = bar_on_ ? std::max(0, (height_ - bar_h - gap - hero_h_) / 2) : std::max(0, (height_ - hero_h_) / 2);
    int tx = 0, ty = 0, tw = width_;
    if (beside_) {
      lv_obj_set_pos(disc_, 0, top + (hero_h_ - d) / 2);
      tx = d + gap;
      tw = width_ - tx;
      ty = top + (hero_h_ - rows_text) / 2;
    } else {
      lv_obj_set_pos(disc_, 0, top);
      ty = top + d + ui::px(6);
    }
    text_w_ = tw;
    lv_obj_set_size(disc_, d, d);
    // The icon and the euro sign grow with the well: the large icon font where it fits with a margin.
    const Font icon_font = lh(Font::ICON) + ui::px(14) <= d ? Font::ICON : Font::ICON_SMALL;
    ui::set_font(icon_, icon_font);
    lv_obj_set_size(icon_, d, lh(icon_font));
    lv_obj_set_pos(icon_, 0, (d - lh(icon_font)) / 2);
    Font euro_font = Font::TITLE;
    for (Font f : {Font::VALUE, Font::HEADLINE, Font::TITLE})
      if (ui::covers(EURO, f) && lh(f) + ui::px(8) <= d) {
        euro_font = f;
        break;
      }
    euro_font_ = ui::covers(EURO, euro_font);
    ui::set_font(euro_, euro_font);
    lv_obj_set_size(euro_, d, lh(euro_font));
    lv_obj_set_pos(euro_, 0, (d - lh(euro_font)) / 2);

    show(name_l_, name_on);
    ui::set_font(name_l_, f_name_);
    lv_obj_set_pos(name_l_, tx, ty);
    lv_obj_set_size(name_l_, tw, lb);
    if (name_on) ty += lb;
    show(mode_l_, middle);
    ui::set_font(mode_l_, f_mode_);
    lv_obj_set_pos(mode_l_, tx, ty);
    lv_obj_set_size(mode_l_, tw, lt);
    if (middle) ty += lt;
    show(stats_l_, stats);
    ui::set_font(stats_l_, f_stats_);
    lv_obj_set_pos(stats_l_, tx, ty);
    lv_obj_set_size(stats_l_, tw, ls);

    show(track_, bar_on_);
    show(bar_, bar_on_);
    bar_y_ = height_ - bar_h;
    lv_obj_set_pos(track_, 0, bar_y_);
    lv_obj_set_size(track_, width_, bar_h);
    lv_obj_set_pos(bar_, 0, bar_y_);
    lv_obj_set_size(bar_, 0, bar_h);
    lv_obj_set_style_radius(track_, bar_h / 2, 0);
    lv_obj_set_style_radius(bar_, bar_h / 2, 0);
  }

  // Every text and colour again, from the model. ui::set_text writes only what changed.
  void paint() {
    // The icon says the mode; nothing else on the tile repeats it.
    theme::Role role = theme::MUTED;
    uint32_t glyph = ICON_STATION;
    switch (mode_) {
      case Mode::NONE: case Mode::UNAVAILABLE: break;
      case Mode::OFF: glyph = ICON_OFF; break;
      case Mode::GRID: glyph = ICON_TOWER, role = theme::MARK_BLUE; break;
      case Mode::SOLAR: glyph = ICON_SUN, role = theme::MARK_AMBER; break;
      case Mode::PRICE: glyph = ICON_CASH, role = theme::MARK_GREEN; break;
    }
    const bool euro = mode_ == Mode::PRICE && euro_font_;
    show(icon_, !euro);
    show(euro_, euro);
    ui::set_text(icon_, ui::icon(glyph));
    ui::set_text(euro_, EURO);

    // The well in the way the M3 cards draw one: the mode's colour washed over the card, the icon in that colour
    // deepened with the look's ink, so both looks read.
    fill(disc_, lv_color_mix(ui::color(role), ui::color(theme::CARD), 64));
    fill(track_, ui::color(theme::TRACK));   // a block keeps the look it was made in: paint it again
    const lv_color_t deep = lv_color_mix(ui::color(role), ui::color(theme::INK), 150);
    ink(icon_, deep);
    ink(euro_, deep);

    ui::set_text(name_l_, name_);

    // The middle line: whether the car is plugged in, or what keeps the tile from working.
    const char *status = "";
    bool strong = false;
    if (mode_ == Mode::NONE) status = "choose";
    else if (mode_ == Mode::UNAVAILABLE) status = "unavailable";
    else if (plug_ == Plug::IN) status = "plugged_in", strong = true;
    else if (plug_ == Plug::OUT) status = "unplugged";
    ui::set_text(mode_l_, *status ? plugin_->text(status) : std::string("\xE2\x80\x93"));
    ui::set_color(mode_l_, strong ? theme::INK : theme::MUTED);

    // The numbers: "62 % · 7.4 kW", green while the car charges.
    std::string line;
    if (has_soc_) line += std::isfinite(soc_) ? std::to_string(static_cast<int>(std::lround(soc_))) + " %" : "– %";
    if (has_power_) {
      if (!line.empty()) line += " \xC2\xB7 ";
      if (!std::isfinite(power_)) line += "– kW";
      else if (std::fabs(power_) >= 1000.0f) line += tenths(plugin_, power_ / 1000.0f) + " kW";
      else line += std::to_string(static_cast<int>(std::lround(power_))) + " W";
    }
    ui::set_text(stats_l_, line);
    const bool charging = std::isfinite(power_) && power_ >= 50.0f;
    ui::set_tone(stats_l_, charging ? tessera::Tone::GOOD : tessera::Tone::NORMAL, theme::MUTED);

    if (bar_on_) {
      const float soc = std::isfinite(soc_) ? std::clamp(soc_, 0.0f, 100.0f) : 0.0f;
      const int w = static_cast<int>(width_ * soc / 100.0f);
      show(bar_, w > 0);
      if (w > 0) lv_obj_set_size(bar_, std::max(w, ui::px(6)), ui::px(6));
      ui::set_fill(bar_, charging ? tessera::Tone::GOOD : tessera::Tone::NORMAL, theme::ACCENT);
    }
  }

  M3Evcc *plugin_;
  char mode_entity_[72] = "", price_entity_[72] = "", name_[48] = "", smart_word_[8] = "smart";
  Mode mode_ = Mode::NONE;
  float soc_ = NAN, power_ = NAN;
  Plug plug_ = Plug::UNKNOWN;
  bool has_plug_ = false, has_soc_ = false, has_power_ = false, price_usable_ = false, price_on_ = false;
  bool beside_ = true, bar_on_ = false, euro_font_ = false;
  int width_ = 0, height_ = 0, hero_h_ = 0, disc_d_ = 0, bar_y_ = 0, text_w_ = 0;
  Font f_name_ = Font::BODY, f_mode_ = Font::TITLE, f_stats_ = Font::BODY;
  lv_obj_t *disc_{}, *icon_{}, *euro_{}, *name_l_{}, *mode_l_{}, *stats_l_{}, *track_{}, *bar_{};
};

// ---------------------------------------------------------------------------------------------------------------------
// The plugin
// ---------------------------------------------------------------------------------------------------------------------

void M3Evcc::setup() {
  add_tile("loadpoint", [this]() { return new LoadpointTile(this); });
}

}  // namespace esphome::m3_evcc
