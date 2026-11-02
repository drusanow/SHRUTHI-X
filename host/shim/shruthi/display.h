// Host shim: a plain 2x16 text buffer standing in for the LCD.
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
  char* text() { return text_; }
  char status_;
 private:
  char text_[34];
};
extern Display display;
}
#endif
