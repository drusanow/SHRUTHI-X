// SHRUTHI X firmware: page-based editor.

#include "bass/editor.h"

#include <string.h>

#include "avrlib/op.h"
#include "avrlib/time.h"
#include "bass/engine.h"
#include "bass/patch.h"
#include "bass/presets.h"
#include "shruthi/display.h"

namespace bass {

using namespace avrlib;
using shruthi::display;

#define OFS(field) static_cast<uint8_t>(__builtin_offsetof(Patch, field))

static const uint8_t kNumPages = 15;
static const uint8_t kLoadPage = kNumPages - 1;

// Page names are drawn full screen (big font below): 4 letters at most.
static const PageDef pages[kNumPages] PROGMEM = {
  { 0, "OSC1", {
    { OFS(osc[0].shape), PT_SHAPE, 0, kNumShapes - 1, "shp" },
    { OFS(osc[0].param), PT_UNSIGNED, 0, 127, "prm" },
    { OFS(osc[0].range), PT_SIGNED, -24, 24, "rng" },
    { OFS(osc[0].detune), PT_SIGNED, -64, 63, "det" } } },
  { 0, "OSC2", {
    { OFS(osc[1].shape), PT_SHAPE, 0, kNumShapes - 1, "shp" },
    { OFS(osc[1].param), PT_UNSIGNED, 0, 127, "prm" },
    { OFS(osc[1].range), PT_SIGNED, -24, 24, "rng" },
    { OFS(osc[1].detune), PT_SIGNED, -64, 63, "det" } } },
  { 0, "OSC3", {
    { OFS(osc[2].shape), PT_SHAPE, 0, kNumShapes - 1, "shp" },
    { OFS(osc[2].param), PT_UNSIGNED, 0, 127, "prm" },
    { OFS(osc[2].range), PT_SIGNED, -24, 24, "rng" },
    { OFS(osc[2].detune), PT_SIGNED, -64, 63, "det" } } },
  { 1, "MIX", {
    { OFS(osc[0].level), PT_UNSIGNED, 0, 127, "os1" },
    { OFS(osc[1].level), PT_UNSIGNED, 0, 127, "os2" },
    { OFS(osc[2].level), PT_UNSIGNED, 0, 127, "os3" },
    { OFS(sub_level), PT_UNSIGNED, 0, 127, "sub" } } },
  { 1, "OPS", {
    { OFS(osc_operator), PT_OPERATOR, 0, OP_LAST - 1, "op2" },
    { OFS(osc3_sync), PT_SYNC3, 0, SYNC3_LAST - 1, "sy3" },
    { OFS(noise_level), PT_UNSIGNED, 0, 127, "noi" },
    { OFS(sub_shape), PT_SUB_SHAPE, 0, 5, "sbw" } } },
  { 1, "DIRT", {
    { OFS(drive), PT_UNSIGNED, 0, 127, "drv" },
    { OFS(fold), PT_UNSIGNED, 0, 127, "fld" },
    { OFS(dirt_shape), PT_DIRT, 0, DIRT_LAST - 1, "shp" },
    { OFS(bits), PT_BITS, 0, 7, "bit" } } },
  { 2, "FILT", {
    { OFS(cutoff), PT_UNSIGNED, 0, 127, "cut" },
    { OFS(resonance), PT_UNSIGNED, 0, 127, "res" },
    { OFS(filter_env), PT_SIGNED, -63, 63, "env" },
    { OFS(keytrack), PT_UNSIGNED, 0, 127, "trk" } } },
  { 2, "PVK", {
    { OFS(filter_mode), PT_FILTER_MODE, 0, FILTER_LAST - 1, "mod" },
    { OFS(filter_gain), PT_UNSIGNED, 0, 127, "gai" },
    { OFS(drive), PT_UNSIGNED, 0, 127, "drv" },
    { OFS(decimate), PT_UNSIGNED, 0, 15, "dec" } } },
  { 3, "AMP", {
    { OFS(amp_attack), PT_UNSIGNED, 0, 127, "atk" },
    { OFS(amp_decay), PT_UNSIGNED, 0, 127, "dec" },
    { OFS(amp_sustain), PT_UNSIGNED, 0, 127, "sus" },
    { OFS(amp_release), PT_UNSIGNED, 0, 127, "rel" } } },
  { 3, "FENV", {
    { OFS(flt_attack), PT_UNSIGNED, 0, 127, "atk" },
    { OFS(flt_decay), PT_UNSIGNED, 0, 127, "dec" },
    { OFS(flt_sustain), PT_UNSIGNED, 0, 127, "sus" },
    { OFS(flt_release), PT_UNSIGNED, 0, 127, "rel" } } },
  { 3, "PTCH", {
    { OFS(pitch_env), PT_SIGNED, -63, 63, "pen" },
    { OFS(pitch_decay), PT_UNSIGNED, 0, 127, "pdc" },
    { OFS(glide), PT_UNSIGNED, 0, 127, "gld" },
    { OFS(legato), PT_ON_OFF, 0, 1, "lgt" } } },
  { 4, "LFO", {
    { OFS(lfo[0].rate), PT_UNSIGNED, 0, 127, "rt1" },
    { OFS(lfo[0].shape), PT_LFO_SHAPE, 0, LFO_LAST - 1, "sh1" },
    { OFS(lfo[1].rate), PT_UNSIGNED, 0, 127, "rt2" },
    { OFS(lfo[1].shape), PT_LFO_SHAPE, 0, LFO_LAST - 1, "sh2" } } },
  { 4, "MOD", {
    { kOfsModSource, PT_MOD_SOURCE, 0, SRC_LAST - 1, "src" },
    { kOfsModDestination, PT_MOD_DESTINATION, 0, DST_LAST - 1, "dst" },
    { kOfsModAmount, PT_SIGNED, -63, 63, "amt" },
    { kOfsModSlot, PT_SLOT, 0, kNumModSlots - 1, "slt" } } },
  { 5, "VERB", {
    { OFS(reverb_mix), PT_UNSIGNED, 0, 127, "mix" },
    { OFS(reverb_decay), PT_UNSIGNED, 0, 127, "dcy" },
    { OFS(reverb_damp), PT_UNSIGNED, 0, 127, "dmp" },
    { OFS(drive), PT_UNSIGNED, 0, 127, "drv" } } },
  { 5, "LOAD", {
    { kOfsPreset, PT_PRESET, 0, kNumPresets - 1, "prs" },
    { kOfsPreset, PT_PRESET, 0, kNumPresets - 1, "prs" },
    { kOfsPreset, PT_PRESET, 0, kNumPresets - 1, "prs" },
    { kOfsPreset, PT_PRESET, 0, kNumPresets - 1, "prs" } } },
};

// ---- Custom characters (CGRAM), defined once at power-on -------------
// A 2-row big font in the style of the classic HD44780 big fonts: letters
// 3 cells wide (M, V 4; X 2) built from 8 custom segments plus the ROM full
// block. Rounded top corners, bars for the top, bottom and middle strokes,
// and two diagonals so that M, N, V, K and X read as letters. Printed as
// codes 8..15 (code 0 would end the string).
enum BigSegment {
  _S = ' ',
  FB = 0xff,  // full block (HD44780 ROM)
  LT = 8,     // rounded top-left corner
  UB,         // upper bar
  RT,         // rounded top-right corner
  LB,         // lower bar
  UM,         // upper bar + top half of the middle bar
  LM,         // bottom half of the middle bar + lower bar
  DL,         // diagonal, top-left to bottom-right
  DR,         // diagonal, top-right to bottom-left
};

static const prog_uint8_t glyphs[8 * 8] PROGMEM = {
  0x07, 0x0f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f,  // LT
  0x1f, 0x1f, 0x1f, 0x00, 0x00, 0x00, 0x00, 0x00,  // UB
  0x1c, 0x1e, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f,  // RT
  0x00, 0x00, 0x00, 0x00, 0x00, 0x1f, 0x1f, 0x1f,  // LB
  0x1f, 0x1f, 0x1f, 0x00, 0x00, 0x00, 0x1f, 0x1f,  // UM
  0x1f, 0x00, 0x00, 0x00, 0x00, 0x1f, 0x1f, 0x1f,  // LM
  0x18, 0x1c, 0x1c, 0x0e, 0x0e, 0x07, 0x07, 0x03,  // DL
  0x03, 0x07, 0x07, 0x0e, 0x0e, 0x1c, 0x1c, 0x18,  // DR
};

struct BigGlyph {
  char c;
  uint8_t width;
  uint8_t top[5];
  uint8_t bottom[5];
};

static const BigGlyph big_font[] PROGMEM = {
  { 'A', 3, { LT, UM, RT }, { FB, _S, FB } },
  { 'B', 3, { FB, UM, DL }, { FB, LM, DR } },
  { 'C', 3, { LT, UB, UB }, { FB, LB, LB } },
  { 'D', 3, { FB, UB, RT }, { FB, LB, FB } },
  { 'E', 3, { FB, UM, UM }, { FB, LM, LM } },
  { 'F', 3, { FB, UM, UM }, { FB, _S, _S } },
  { 'H', 3, { FB, LB, FB }, { FB, UB, FB } },
  { 'I', 3, { UB, FB, UB }, { LB, FB, LB } },
  { 'K', 3, { FB, LB, DR }, { FB, UB, DL } },
  { 'L', 3, { FB, _S, _S }, { FB, LB, LB } },
  { 'M', 4, { FB, DL, DR, FB }, { FB, _S, _S, FB } },
  { 'N', 3, { FB, DL, FB }, { FB, _S, FB } },
  { 'O', 3, { LT, UB, RT }, { FB, LB, FB } },
  { 'P', 3, { FB, UM, RT }, { FB, _S, _S } },
  { 'R', 3, { FB, UM, RT }, { FB, _S, DL } },
  { 'S', 3, { LT, UM, UM }, { LM, LM, FB } },
  { 'T', 3, { UB, FB, UB }, { _S, FB, _S } },
  { 'V', 4, { DL, _S, _S, DR }, { _S, DL, DR, _S } },
  { 'X', 2, { DL, DR }, { DR, DL } },
  { '1', 3, { UB, FB, _S }, { LB, FB, LB } },
  { '2', 3, { UM, UM, RT }, { LT, LM, LM } },
  { '3', 3, { UM, UM, RT }, { LM, LM, FB } },
};
static const uint8_t kNumBigGlyphs = sizeof(big_font) / sizeof(BigGlyph);

// Draws text in the big font, centred, into two 16-character lines.
static void DrawBig(const char* text, char* top, char* bottom) {
  uint8_t idx[4];
  uint8_t n = 0, width = 0;
  for (; n < 4 && text[n]; ++n) {
    idx[n] = 0;
    for (uint8_t g = 0; g < kNumBigGlyphs; ++g) {
      if (pgm_read_byte(&big_font[g].c) == text[n]) {
        idx[n] = g;
        break;
      }
    }
    width += pgm_read_byte(&big_font[idx[n]].width) + (n ? 1 : 0);
  }
  uint8_t col = width < 16 ? (16 - width) >> 1 : 0;
  for (uint8_t i = 0; i < n; ++i) {
    const BigGlyph* g = &big_font[idx[i]];
    uint8_t w = pgm_read_byte(&g->width);
    for (uint8_t x = 0; x < w && col < 16; ++x, ++col) {
      top[col] = pgm_read_byte(&g->top[x]);
      bottom[col] = pgm_read_byte(&g->bottom[x]);
    }
    ++col;  // gap
  }
}

static const prog_char shape_names[kNumShapes][5] PROGMEM = {
  "off", "saw", "sqr", "tri", "csaw", "mrph", "ssaw", "ssqr", "sfld", "3saw",
  "fm", "czrs", "vosm",
  // wavetables
  "wanl", "whrm", "wvoc", "wmtl", "wfld", "wdig",
  // SHRUTHI X 1.1: sync sweep, resonant sweep, strings, glass
  "wsyn", "wres", "wstr", "wgls",
};
static const prog_char sub_names[6][5] PROGMEM = {
  "sq1", "tr1", "pl1", "sq2", "tr2", "pl2",
};
static const prog_char filter_names[FILTER_LAST][5] PROGMEM = { "lp", "bp" };
static const prog_char lfo_names[LFO_LAST][5] PROGMEM = {
  "tri", "sin", "sqr", "sdn", "sup", "s&h",
};
static const prog_char source_names[SRC_LAST][5] PROGMEM = {
  "lf1", "lf2", "enf", "ena", "vel", "not", "whl", "aft", "bnd", "rnd",
  "noi", "ofs",
};
static const prog_char destination_names[DST_LAST][5] PROGMEM = {
  "off", "pit", "pt1", "pt2", "pt3", "prm", "pr1", "pr2", "pr3",
  "lv1", "lv2", "lv3", "sub", "noi", "cut", "res", "drv", "fld", "vca",
  "lr1", "lr2", "rvb",
};
static const prog_char on_off_names[2][5] PROGMEM = { "off", "on" };
static const prog_char operator_names[OP_LAST][5] PROGMEM = {
  "sum", "rng", "xor", "hsy", "ssy", "r+s",
};
static const prog_char sync3_names[SYNC3_LAST][5] PROGMEM = {
  "off", "hrd", "sft",
};
static const prog_char dirt_names[DIRT_LAST][5] PROGMEM = {
  "cub", "hrd", "tub", "rct", "sin", "fuz",
};
static const prog_char category_names[5][6] PROGMEM = {
  "bass", "lead", "pad", "drums", "",
};

/* static */ uint8_t Editor::page_;
/* static */ uint8_t Editor::focus_;
/* static */ uint8_t Editor::flash_;
/* static */ bool Editor::dirty_;
/* static */ PageDef Editor::current_;
/* static */ uint8_t Editor::slot_;
/* static */ uint8_t Editor::preset_;
/* static */ uint8_t Editor::loaded_preset_ = 0xff;
/* static */ uint8_t Editor::splash_frame_;

static uint32_t flash_until;
static uint32_t splash_start;
static bool splash;

static const uint16_t kSplashFrameMs = 20;
static const uint8_t kSplashFrames = 80;   // 1.6 s
static const uint16_t kPageNameMs = 500;

/* static */
void Editor::Init() {
  // Called before the audio interrupt starts: the slow CGRAM writes cannot
  // starve the audio buffer here.
  shruthi::lcd.SetCustomCharMapRes(glyphs, 8, 0);
  page_ = 0;
  focus_ = 0;
  LoadPage();
  flash_ = 0;
  splash = true;
  splash_frame_ = 0xff;
  splash_start = milliseconds();
}

/* static */
void Editor::EndSplash() {
  splash = false;
}

/* static */
void Editor::LoadPage() {
  memcpy_P(&current_, &pages[page_], sizeof(PageDef));
  flash_ = 1;
  flash_until = milliseconds() + kPageNameMs;
}

/* static */
void Editor::OnSwitch(uint8_t index) {
  EndSplash();
  // Same button: next page of the group (wrapping). Other button: first page
  // of that group.
  if (current_.group == index) {
    uint8_t next = page_ + 1;
    if (next >= kNumPages || pgm_read_byte(&pages[next].group) != index) {
      while (page_ > 0 && pgm_read_byte(&pages[page_ - 1].group) == index) {
        --page_;
      }
    } else {
      page_ = next;
    }
  } else {
    for (uint8_t i = 0; i < kNumPages; ++i) {
      if (pgm_read_byte(&pages[i].group) == index) {
        page_ = i;
        break;
      }
    }
  }
  focus_ = 0;
  LoadPage();
}

/* static */
uint8_t Editor::Get(uint8_t offset) {
  if (offset == kOfsModSlot) return slot_;
  if (offset == kOfsPreset) return preset_;
  if (offset >= kOfsModSource) {
    offset = kModMatrixOffset + slot_ * 3 + (offset - kOfsModSource);
  }
  return Engine::GetParameter(offset);
}

/* static */
void Editor::Set(uint8_t offset, uint8_t value) {
  if (offset == kOfsModSlot) {
    slot_ = value;
    return;
  }
  if (offset == kOfsPreset) {
    preset_ = value;
    return;
  }
  if (offset >= kOfsModSource) {
    offset = kModMatrixOffset + slot_ * 3 + (offset - kOfsModSource);
  }
  Engine::SetParameter(offset, value);
}

/* static */
void Editor::ChangeValue(uint8_t index, int16_t value) {
  const ParamDef& p = current_.params[index];
  if (value < p.min) value = p.min;
  if (value > p.max) value = p.max;
  Set(p.offset, static_cast<uint8_t>(value));
}

/* static */
void Editor::OnPot(uint8_t index, uint8_t value) {
  EndSplash();
  const ParamDef& p = current_.params[index];
  int16_t range = static_cast<int16_t>(p.max) - p.min + 1;
  ChangeValue(index, p.min + ((static_cast<int16_t>(value) * range) >> 7));
  focus_ = index;
  flash_ = 0;
}

/* static */
void Editor::OnEncoder(int8_t increment) {
  EndSplash();
  const ParamDef& p = current_.params[focus_];
  uint8_t raw = Get(p.offset);
  int16_t value = p.type == PT_SIGNED ? static_cast<int8_t>(raw) : raw;
  ChangeValue(focus_, value + increment);
  flash_ = 0;
}

/* static */
void Editor::OnClick(uint8_t long_press) {
  EndSplash();
  if (long_press) {
    Engine::Init();
    loaded_preset_ = 0xff;
  } else if (page_ == kLoadPage) {
    Engine::LoadPreset(preset_);
    loaded_preset_ = preset_;
  } else {
    focus_ = (focus_ + 1) & 3;
  }
  flash_ = 0;
}

/* static */
bool Editor::Tick(uint16_t idle_ms) {
  if (splash) {
    uint32_t t = milliseconds() - splash_start;
    uint8_t frame = t / kSplashFrameMs;
    if (frame >= kSplashFrames) {
      splash = false;
      return true;
    }
    if (frame != splash_frame_) {
      splash_frame_ = frame;
      return true;
    }
    return false;
  }
  if (dirty_ && idle_ms > 40) {
    dirty_ = false;
    return true;
  }
  if (flash_ && milliseconds() > flash_until) {
    flash_ = 0;
    return true;
  }
  return false;
}

/* static */
void Editor::FormatValue(const ParamDef& p, uint8_t raw, char* out) {
  const prog_char* name = NULL;
  switch (p.type) {
    case PT_SHAPE: name = shape_names[raw < kNumShapes ? raw : 0]; break;
    case PT_SUB_SHAPE: name = sub_names[raw < 6 ? raw : 0]; break;
    case PT_FILTER_MODE: name = filter_names[raw < FILTER_LAST ? raw : 0]; break;
    case PT_LFO_SHAPE: name = lfo_names[raw < LFO_LAST ? raw : 0]; break;
    case PT_ON_OFF: name = on_off_names[raw ? 1 : 0]; break;
    case PT_MOD_SOURCE: name = source_names[raw < SRC_LAST ? raw : 0]; break;
    case PT_MOD_DESTINATION:
      name = destination_names[raw < DST_LAST ? raw : 0];
      break;
    case PT_SLOT: raw += 1; break;  // shown as 1..8
    case PT_OPERATOR: name = operator_names[raw < OP_LAST ? raw : 0]; break;
    case PT_SYNC3: name = sync3_names[raw < SYNC3_LAST ? raw : 0]; break;
    case PT_DIRT: name = dirt_names[raw < DIRT_LAST ? raw : 0]; break;
    case PT_BITS:
      memset(out, ' ', 4);
      out[1] = '8' - (raw & 7);
      out[2] = 'b';
      return;
  }
  memset(out, ' ', 4);
  if (name) {
    for (uint8_t i = 0; i < 4; ++i) {
      char c = pgm_read_byte(name + i);
      if (!c) break;
      out[i] = c;
    }
    return;
  }
  int16_t v = p.type == PT_SIGNED ? static_cast<int8_t>(raw) : raw;
  bool negative = v < 0;
  if (negative) v = -v;
  // Right-aligned in 3 characters, sign in front.
  uint8_t pos = 2;
  do {
    out[pos] = '0' + (v % 10);
    v /= 10;
  } while (v && pos--);
  if (negative && pos) out[pos - 1] = '-';
}

// Splash: "SHRUTHI X v1.1". A block wipe crosses the screen and returns,
// revealing the name; then the big X flashes.
/* static */
void Editor::RefreshSplash() {
  char line[2][17];
  memcpy_P(line[0], PSTR("  SHRUTHI       "), 17);
  memcpy_P(line[1], PSTR("    v1.1        "), 17);
  uint8_t f = splash_frame_;
  bool show_x = f < 32 || f >= 56 || ((f - 32) & 4);
  if (show_x) {
    // DrawBig centres the (2-cell) X on columns 7-8; place it at 11-12.
    char top[17], bottom[17];
    DrawBig("X", top, bottom);
    for (uint8_t c = 0; c < 2; ++c) {
      line[0][11 + c] = top[7 + c];
      line[1][11 + c] = bottom[7 + c];
    }
  }
  if (f < 16) {
    // Wipe in: one column of full blocks per frame from the left.
    for (uint8_t c = 0; c < 16; ++c) {
      line[0][c] = line[1][c] = c <= f ? static_cast<char>(FB) : ' ';
    }
  } else if (f < 32) {
    // Wipe out from the left, revealing the name.
    for (uint8_t c = f - 16; c < 16; ++c) {
      line[0][c] = line[1][c] = static_cast<char>(FB);
    }
  }
  line[0][16] = line[1][16] = '\0';
  display.Print(0, line[0]);
  display.Print(1, line[1]);
}

/* static */
void Editor::RefreshBigName() {
  char top[17], bottom[17];
  memset(top, ' ', 16);
  memset(bottom, ' ', 16);
  top[16] = bottom[16] = '\0';
  DrawBig(current_.name, top, bottom);
  display.Print(0, top);
  display.Print(1, bottom);
}

/* static */
void Editor::RefreshLoadPage() {
  char line[17];
  line[16] = '\0';
  memset(line, ' ', 16);
  const prog_uint8_t* name = preset_data[preset_] + __builtin_offsetof(Patch, name);
  char c0 = pgm_read_byte(name), c1 = pgm_read_byte(name + 1);
  uint8_t cat = 4;
  if (c1 == '-') {
    cat = c0 == 'B' ? 0 : (c0 == 'L' ? 1 : (c0 == 'P' ? 2 : (c0 == 'D' ? 3 : 4)));
  }
  for (uint8_t i = 0; i < 5; ++i) {
    char c = pgm_read_byte(&category_names[cat][i]);
    if (!c) break;
    line[i] = c;
  }
  uint8_t n = preset_ + 1;
  line[11] = n >= 10 ? '0' + n / 10 : ' ';
  line[12] = '0' + n % 10;
  line[13] = '/';
  line[14] = '0' + kNumPresets / 10;
  line[15] = '0' + kNumPresets % 10;
  display.Print(0, line);
  memset(line, ' ', 16);
  line[0] = '>';
  for (uint8_t i = 0; i < 8; ++i) {
    line[1 + i] = pgm_read_byte(name + i);
  }
  memcpy_P(line + 10, preset_ == loaded_preset_ ? PSTR("loaded") : PSTR(" click"), 6);
  display.Print(1, line);
}

/* static */
void Editor::Refresh() {
  if (splash) {
    RefreshSplash();
    return;
  }
  if (flash_) {
    RefreshBigName();
    return;
  }
  if (page_ == kLoadPage) {
    RefreshLoadPage();
    return;
  }
  char line[17];
  line[16] = '\0';
  memset(line, ' ', 16);
  for (uint8_t i = 0; i < 4; ++i) {
    line[i * 4] = i == focus_ ? '>' : ' ';
    memcpy(line + i * 4 + 1, current_.params[i].label, 3);
  }
  display.Print(0, line);
  memset(line, ' ', 16);
  for (uint8_t i = 0; i < 4; ++i) {
    const ParamDef& p = current_.params[i];
    FormatValue(p, Get(p.offset), line + i * 4);
  }
  display.Print(1, line);
}

/* static */
uint8_t Editor::leds() {
  uint8_t pattern = 1 << current_.group;
  if (Engine::gate()) {
    pattern |= 0x80;  // write LED doubles as a gate indicator
  }
  return pattern;
}

}  // namespace bass
