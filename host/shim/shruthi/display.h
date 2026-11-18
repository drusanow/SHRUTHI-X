// Host shim: a plain 2x16 text buffer standing in for the LCD, and the
// LCD's custom character RAM.
#ifndef SHRUTHI_DISPLAY_H_
#define SHRUTHI_DISPLAY_H_
#include "avrlib/base.h"
namespace shruthi {
class Display {
 public:
  void Init() { for (uint8_t i = 0; i < 34; ++i) text_[i] = ' '; text_[16] = '\n'; text_[33] = 0; }
  void Print(uint8_t row, const char* s) {
    char* d = text_ + row * 17;
    for (uint8_t i = 0; i < 16 && s[i]; ++i) d[i] = s[i];
  }
  void set_status(char c) { status_ = c; }
  void Tick() { }
  static void ForceMoveCursor() { }
  char* text() { return text_; }
  char status_;
 private:
  char text_[34];
};
extern Display display;
// The HD44780 itself: only the custom character RAM (CGRAM) is modelled.
class Lcd {
 public:
  static void SetCustomCharMapRes(const uint8_t* data, uint8_t n, uint8_t first) {
    for (uint16_t i = 0; i < n * 8u; ++i) cgram_[(first * 8 + i) & 63] = data[i];
  }
  static void SetCustomCharMap(const uint8_t* data, uint8_t n, uint8_t first) {
    SetCustomCharMapRes(data, n, first);
  }
  // Queued writes, applied at once (the AVR sends them in the background).
  static uint8_t writable() { return 63; }
  static void WriteCommand(uint8_t c) { if ((c & 0xc0) == 0x40) address_ = c & 63; }
  static void WriteData(uint8_t d) { cgram_[address_] = d; address_ = (address_ + 1) & 63; }
  static uint8_t* cgram() { return cgram_; }
 private:
  static uint8_t cgram_[64];
  static uint8_t address_;
};
extern Lcd lcd;
}
#endif
