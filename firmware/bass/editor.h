// SHRUTHI X firmware: page-based editor.
//
// Six buttons = six page groups; pressing a button again steps through the
// pages of its group, and each page announces itself with its name drawn
// full screen. The four pots always edit the four parameters shown on
// screen. The encoder nudges the focused parameter (the last pot moved);
// click moves the focus, long press reloads the init patch. The LOAD page
// browses the factory presets (pot or encoder to choose, click to load).
// At power-on a short splash animation shows the name and version.

#ifndef BASS_EDITOR_H_
#define BASS_EDITOR_H_

#include "avrlib/base.h"

namespace bass {

enum ParamType {
  PT_UNSIGNED,
  PT_SIGNED,
  PT_SHAPE,
  PT_SUB_SHAPE,
  PT_FILTER_MODE,
  PT_LFO_SHAPE,
  PT_ON_OFF,
  PT_MOD_SOURCE,
  PT_MOD_DESTINATION,
  PT_SLOT,
  PT_OPERATOR,
  PT_SYNC3,
  PT_DIRT,
  PT_BITS,
  PT_PRESET,
};

// Offsets >= 0xf0 are not patch bytes: they address the modulation slot
// selected on the matrix page (source / destination / amount), or the slot
// selector itself.
static const uint8_t kOfsModSource = 0xf0;
static const uint8_t kOfsModDestination = 0xf1;
static const uint8_t kOfsModAmount = 0xf2;
static const uint8_t kOfsModSlot = 0xff;
static const uint8_t kOfsPreset = 0xfe;   // LOAD page: preset selection

struct ParamDef {
  uint8_t offset;
  uint8_t type;
  int8_t min;
  int8_t max;
  char label[4];
};

struct PageDef {
  uint8_t group;
  char name[8];
  ParamDef params[4];
};

class Editor {
 public:
  static void Init();
  static void OnSwitch(uint8_t index);
  static void OnPot(uint8_t index, uint8_t value);
  static void OnEncoder(int8_t increment);
  static void OnClick(uint8_t long_press);
  static bool Tick(uint16_t idle_ms);
  static void Refresh();
  static uint8_t leds();
  // Values changed from outside the panel (MIDI): redraw at the next tick.
  static void MarkDirty() { dirty_ = true; }
  // A preset was loaded from outside the panel (MIDI program change).
  static void PresetLoaded(uint8_t index) {
    preset_ = loaded_preset_ = index;
    dirty_ = true;
  }

 private:
  static void LoadPage();
  static void ChangeValue(uint8_t index, int16_t value);
  static void FormatValue(const ParamDef& p, uint8_t raw, char* out);
  static uint8_t Get(uint8_t offset);
  static void Set(uint8_t offset, uint8_t value);
  static void RefreshSplash();
  static void RefreshBigName();
  static void RefreshLoadPage();
  static void EndSplash();
  static uint8_t slot_;
  static uint8_t preset_;
  static uint8_t loaded_preset_;
  static uint8_t splash_frame_;

  static uint8_t page_;
  static uint8_t focus_;
  static uint8_t flash_;
  static bool dirty_;
  static PageDef current_;
};

}  // namespace bass

#endif  // BASS_EDITOR_H_
