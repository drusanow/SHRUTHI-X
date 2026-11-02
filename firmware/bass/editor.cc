// Shruthi BASS firmware: page-based editor.

#include "bass/editor.h"

#include <string.h>

#include "avrlib/op.h"
#include "avrlib/time.h"
#include "bass/engine.h"
#include "bass/patch.h"
#include "shruthi/display.h"

namespace bass {

using namespace avrlib;
using shruthi::display;

#define OFS(field) static_cast<uint8_t>(__builtin_offsetof(Patch, field))

static const uint8_t kNumPages = 15;

static const PageDef pages[kNumPages] PROGMEM = {
  { 0, "osc 1", {
    { OFS(osc[0].shape), PT_SHAPE, 0, kNumShapes - 1, "shp" },
    { OFS(osc[0].param), PT_UNSIGNED, 0, 127, "prm" },
    { OFS(osc[0].range), PT_SIGNED, -24, 24, "rng" },
    { OFS(osc[0].detune), PT_SIGNED, -64, 63, "det" } } },
  { 0, "osc 2", {
    { OFS(osc[1].shape), PT_SHAPE, 0, kNumShapes - 1, "shp" },
    { OFS(osc[1].param), PT_UNSIGNED, 0, 127, "prm" },
    { OFS(osc[1].range), PT_SIGNED, -24, 24, "rng" },
    { OFS(osc[1].detune), PT_SIGNED, -64, 63, "det" } } },
  { 0, "osc 3", {
    { OFS(osc[2].shape), PT_SHAPE, 0, kNumShapes - 1, "shp" },
    { OFS(osc[2].param), PT_UNSIGNED, 0, 127, "prm" },
    { OFS(osc[2].range), PT_SIGNED, -24, 24, "rng" },
    { OFS(osc[2].detune), PT_SIGNED, -64, 63, "det" } } },
  { 1, "mix", {
    { OFS(osc[0].level), PT_UNSIGNED, 0, 127, "os1" },
    { OFS(osc[1].level), PT_UNSIGNED, 0, 127, "os2" },
    { OFS(osc[2].level), PT_UNSIGNED, 0, 127, "os3" },
    { OFS(sub_level), PT_UNSIGNED, 0, 127, "sub" } } },
  { 1, "dirt", {
    { OFS(noise_level), PT_UNSIGNED, 0, 127, "noi" },
    { OFS(drive), PT_UNSIGNED, 0, 127, "drv" },
    { OFS(fold), PT_UNSIGNED, 0, 127, "fld" },
    { OFS(sub_shape), PT_SUB_SHAPE, 0, 5, "sbw" } } },
  { 2, "filter", {
    { OFS(cutoff), PT_UNSIGNED, 0, 127, "cut" },
    { OFS(resonance), PT_UNSIGNED, 0, 127, "res" },
    { OFS(filter_env), PT_SIGNED, -63, 63, "env" },
    { OFS(keytrack), PT_UNSIGNED, 0, 127, "trk" } } },
  { 2, "filt 2", {
    { OFS(filter_mode), PT_FILTER_MODE, 0, FILTER_LAST - 1, "mod" },
    { OFS(cutoff), PT_UNSIGNED, 0, 127, "cut" },
    { OFS(resonance), PT_UNSIGNED, 0, 127, "res" },
    { OFS(drive), PT_UNSIGNED, 0, 127, "drv" } } },
  { 3, "amp env", {
    { OFS(amp_attack), PT_UNSIGNED, 0, 127, "atk" },
    { OFS(amp_decay), PT_UNSIGNED, 0, 127, "dec" },
    { OFS(amp_sustain), PT_UNSIGNED, 0, 127, "sus" },
    { OFS(amp_release), PT_UNSIGNED, 0, 127, "rel" } } },
  { 3, "flt env", {
    { OFS(flt_attack), PT_UNSIGNED, 0, 127, "atk" },
    { OFS(flt_decay), PT_UNSIGNED, 0, 127, "dec" },
    { OFS(flt_sustain), PT_UNSIGNED, 0, 127, "sus" },
    { OFS(flt_release), PT_UNSIGNED, 0, 127, "rel" } } },
  { 3, "pitch", {
    { OFS(pitch_env), PT_SIGNED, -63, 63, "pen" },
    { OFS(pitch_decay), PT_UNSIGNED, 0, 127, "pdc" },
    { OFS(glide), PT_UNSIGNED, 0, 127, "gld" },
    { OFS(legato), PT_ON_OFF, 0, 1, "lgt" } } },
  { 4, "lfos", {
    { OFS(lfo[0].rate), PT_UNSIGNED, 0, 127, "rt1" },
    { OFS(lfo[0].shape), PT_LFO_SHAPE, 0, LFO_LAST - 1, "sh1" },
    { OFS(lfo[1].rate), PT_UNSIGNED, 0, 127, "rt2" },
    { OFS(lfo[1].shape), PT_LFO_SHAPE, 0, LFO_LAST - 1, "sh2" } } },
  { 4, "matrix", {
    { kOfsModSource, PT_MOD_SOURCE, 0, SRC_LAST - 1, "src" },
    { kOfsModDestination, PT_MOD_DESTINATION, 0, DST_LAST - 1, "dst" },
    { kOfsModAmount, PT_SIGNED, -63, 63, "amt" },
    { kOfsModSlot, PT_SLOT, 0, kNumModSlots - 1, "slt" } } },
  { 5, "reverb", {
    { OFS(reverb_mix), PT_UNSIGNED, 0, 127, "mix" },
    { OFS(reverb_decay), PT_UNSIGNED, 0, 127, "dcy" },
    { OFS(reverb_damp), PT_UNSIGNED, 0, 127, "dmp" },
    { OFS(drive), PT_UNSIGNED, 0, 127, "drv" } } },
  { 5, "dirt 2", {
    { OFS(drive), PT_UNSIGNED, 0, 127, "drv" },
    { OFS(fold), PT_UNSIGNED, 0, 127, "fld" },
    { OFS(noise_level), PT_UNSIGNED, 0, 127, "noi" },
    { OFS(sub_level), PT_UNSIGNED, 0, 127, "sub" } } },
  { 5, "patch", {
    { OFS(reverb_mix), PT_UNSIGNED, 0, 127, "rvb" },
    { OFS(cutoff), PT_UNSIGNED, 0, 127, "cut" },
    { OFS(resonance), PT_UNSIGNED, 0, 127, "res" },
    { OFS(drive), PT_UNSIGNED, 0, 127, "drv" } } },
};

static const prog_char shape_names[kNumShapes][5] PROGMEM = {
  "off", "saw", "sqr", "tri", "csaw", "mrph", "ssaw", "ssqr", "sfld", "3saw",
  "fm", "czrs", "vosm",
  // wavetables
  "wanl", "whrm", "wvoc", "wmtl", "wfld", "wdig",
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

/* static */ uint8_t Editor::page_;
/* static */ uint8_t Editor::focus_;
/* static */ uint8_t Editor::flash_;
/* static */ bool Editor::dirty_;
/* static */ PageDef Editor::current_;
/* static */ uint8_t Editor::slot_;

static uint32_t flash_until;

/* static */
void Editor::Init() {
  page_ = 0;
  focus_ = 0;
  LoadPage();
}

/* static */
void Editor::LoadPage() {
  memcpy_P(&current_, &pages[page_], sizeof(PageDef));
  flash_ = 1;
  flash_until = milliseconds() + 450;
}

/* static */
void Editor::OnSwitch(uint8_t index) {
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
  const ParamDef& p = current_.params[index];
  int16_t range = static_cast<int16_t>(p.max) - p.min + 1;
  ChangeValue(index, p.min + ((static_cast<int16_t>(value) * range) >> 7));
  focus_ = index;
  flash_ = 0;
}

/* static */
void Editor::OnEncoder(int8_t increment) {
  const ParamDef& p = current_.params[focus_];
  uint8_t raw = Get(p.offset);
  int16_t value = p.type == PT_SIGNED ? static_cast<int8_t>(raw) : raw;
  ChangeValue(focus_, value + increment);
  flash_ = 0;
}

/* static */
void Editor::OnClick(uint8_t long_press) {
  if (long_press) {
    Engine::Init();
  } else {
    focus_ = (focus_ + 1) & 3;
  }
  flash_ = 0;
}

/* static */
bool Editor::Tick(uint16_t idle_ms) {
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

/* static */
void Editor::Refresh() {
  char line[17];
  line[16] = '\0';
  memset(line, ' ', 16);
  if (flash_) {
    for (uint8_t i = 0; i < 8 && current_.name[i]; ++i) {
      line[i] = current_.name[i];
    }
    const char* n = Engine::patch().name;
    for (uint8_t i = 0; i < 8; ++i) {
      line[8 + i] = n[i];
    }
  } else {
    for (uint8_t i = 0; i < 4; ++i) {
      line[i * 4] = i == focus_ ? '>' : ' ';
      memcpy(line + i * 4 + 1, current_.params[i].label, 3);
    }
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
