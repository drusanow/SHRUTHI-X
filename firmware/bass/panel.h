// Shruthi BASS firmware: front panel scanning (switches, pots, encoder, LEDs)
// and the shift register that also carries the Polivoks mode bits.
// Derived from YAM's Ui, reduced to the stock 4-pot panel.

#ifndef BASS_PANEL_H_
#define BASS_PANEL_H_

#include "avrlib/adc.h"
#include "avrlib/devices/rotary_encoder.h"
#include "avrlib/spi.h"
#include "avrlib/time.h"
#include "avrlib/ui/event_queue.h"
#include "shruthi/display.h"
#include "shruthi/hardware_config.h"
#include "shruthi/shruthi.h"

namespace bass {

using namespace avrlib;
using shruthi::IOEnableLine;
using shruthi::EncoderALine;
using shruthi::EncoderBLine;
using shruthi::EncoderClickLine;

enum PanelSwitch {
  PANEL_SW_1,
  PANEL_SW_2,
  PANEL_SW_3,
  PANEL_SW_4,
  PANEL_SW_5,  // "mode"
  PANEL_SW_6,  // "load/save"
  PANEL_SW_ENCODER,
  PANEL_SW_LAST
};

class Panel {
 public:
  static void Init();
  static void DoEvents();

  // Called at 2 kHz from the Timer1 overflow ISR (same trick as YAM).
  static void Poll() {
    shruthi::lcd.Tick();
    int8_t increment = encoder_.ReadEncoder();
    if (increment != 0) {
      queue_.AddEvent(CONTROL_ENCODER, 0, increment);
    }
    sub_clock_ = (sub_clock_ + 1) & 7;
    if (sub_clock_ & 1) {
      TickSystemClock();
    } else {
      WriteShiftRegister();
    }
    if (sub_clock_ == 1) {
      ScanPotentiometers();
    }
    if (sub_clock_ == 3) {
      DebounceSwitches();
    }
  }

  static void LockPotentiometers();
  static void set_leds(uint8_t pattern) { led_pattern_ = pattern; }

 private:
  static void WriteShiftRegister();
  static void DebounceSwitches();
  static void ScanPotentiometers();

  static uint8_t switch_state_[PANEL_SW_LAST];
  static uint32_t encoder_press_time_;
  static bool inhibit_encoder_release_;
  static uint8_t sub_clock_;
  static uint8_t led_pattern_;
  static uint8_t pot_address_;
  static uint8_t adc_warm_up_cycles_;
  static int16_t adc_values_[4];
  static int8_t adc_thresholds_[4];

  static EventQueue<8> queue_;  // drained every main-loop pass; 8 is plenty (RAM)
  static Adc adc_;
  static SpiMaster<IOEnableLine, MSB_FIRST, 4> io_;
  static RotaryEncoder<EncoderALine, EncoderBLine, EncoderClickLine> encoder_;
};

extern Panel panel;

}  // namespace bass

#endif  // BASS_PANEL_H_
