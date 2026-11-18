// Shruthi BASS firmware: front panel scanning.

#include "bass/panel.h"

#include <string.h>

#include "bass/editor.h"
#include "bass/engine.h"

namespace bass {

using namespace avrlib;

/* static */ uint8_t Panel::switch_state_[PANEL_SW_LAST];
/* static */ uint32_t Panel::encoder_press_time_;
/* static */ bool Panel::inhibit_encoder_release_;
/* static */ uint8_t Panel::sub_clock_;
/* static */ uint8_t Panel::led_pattern_;
/* static */ uint8_t Panel::pot_address_;
/* static */ uint8_t Panel::adc_warm_up_cycles_;
/* static */ int16_t Panel::adc_values_[4];
/* static */ int8_t Panel::adc_thresholds_[4];
/* static */ EventQueue<16> Panel::queue_;
/* static */ Adc Panel::adc_;
/* static */ SpiMaster<IOEnableLine, MSB_FIRST, 4> Panel::io_;
/* static */ RotaryEncoder<EncoderALine, EncoderBLine, EncoderClickLine>
    Panel::encoder_;

Panel panel;

static const int8_t kAdcThresholdLocked = 32;
static const int8_t kAdcThresholdUnlocked = 8;
static const uint16_t kLongPressMs = 800;

/* static */
void Panel::Init() {
  io_.Init();
  encoder_.Init();
  shruthi::lcd.Init();
  shruthi::display.Init();
  queue_.Flush();
  memset(switch_state_, 0xff, sizeof(switch_state_));
  adc_.Init();
  adc_.set_reference(ADC_DEFAULT);
  adc_.set_alignment(ADC_RIGHT_ALIGNED);
  adc_.StartConversion(0);
  pot_address_ = 0;
  for (uint8_t i = 0; i < 4; ++i) {
    adc_values_[i] = -1;
    adc_thresholds_[i] = kAdcThresholdUnlocked;
  }
  adc_warm_up_cycles_ = 8;
  inhibit_encoder_release_ = false;
}

/* static */
void Panel::LockPotentiometers() {
  for (uint8_t i = 0; i < 4; ++i) {
    adc_thresholds_[i] = kAdcThresholdLocked;
  }
}

/* static */
void Panel::ScanPotentiometers() {
  adc_.Wait();
  uint8_t address = pot_address_;
  int16_t value = adc_.ReadOut();
  pot_address_ = (pot_address_ + 1) & 3;
  adc_.StartConversion(pot_address_);
  if (adc_warm_up_cycles_) {
    adc_values_[address] = value;
    if (address == 3) {
      --adc_warm_up_cycles_;
    }
    return;
  }
  int16_t delta = value - adc_values_[address];
  int16_t threshold = adc_thresholds_[address];
  if (delta > threshold || delta < -threshold) {
    adc_thresholds_[address] = kAdcThresholdUnlocked;
    queue_.AddEvent(CONTROL_POT, address, value >> 3);
    adc_values_[address] = value;
  }
}

/* static */
void Panel::WriteShiftRegister() {
  io_.Begin();
  io_.Send(Engine::pvk_routing_byte());
  io_.Send(led_pattern_);
  io_.End();
}

/* static */
void Panel::DebounceSwitches() {
  io_.Begin();
  io_.End();
  uint8_t data = io_.Receive();
  uint8_t mask = 0x20;
  for (uint8_t i = 0; i < PANEL_SW_ENCODER; ++i) {
    switch_state_[i] = (switch_state_[i] << 1) | (data & mask ? 1 : 0);
    mask >>= 1;
    if (switch_state_[i] == 0x80) {
      queue_.AddEvent(CONTROL_SWITCH, i, 0);
    }
  }
  switch_state_[PANEL_SW_ENCODER] = encoder_.ReadSwitch();
  uint8_t s = switch_state_[PANEL_SW_ENCODER];
  if (s == 0x80) {
    encoder_press_time_ = milliseconds();
    inhibit_encoder_release_ = false;
  } else if (s == 0x00) {
    if (!inhibit_encoder_release_ &&
        milliseconds() - encoder_press_time_ > kLongPressMs) {
      queue_.AddEvent(CONTROL_SWITCH, PANEL_SW_ENCODER, 1);
      inhibit_encoder_release_ = true;
    }
  } else if (s == 0x7f) {
    if (!inhibit_encoder_release_) {
      queue_.AddEvent(CONTROL_SWITCH, PANEL_SW_ENCODER, 0);
    }
    inhibit_encoder_release_ = false;
  }
}

/* static */
void Panel::DoEvents() {
  bool refresh = false;
  while (queue_.available()) {
    Event e = queue_.PullEvent();
    queue_.Touch();
    switch (e.control_type) {
      case CONTROL_ENCODER:
        Editor::OnEncoder(e.value);
        break;
      case CONTROL_SWITCH:
        if (e.control_id == PANEL_SW_ENCODER) {
          Editor::OnClick(e.value);
        } else {
          Editor::OnSwitch(e.control_id);
          LockPotentiometers();
        }
        break;
      case CONTROL_POT:
        Editor::OnPot(e.control_id, e.value);
        break;
    }
    refresh = true;
  }
  if (Editor::Tick(queue_.idle_time_ms())) {
    refresh = true;
  }
  if (refresh) {
    Editor::Refresh();
  }
  led_pattern_ = Editor::leds();
  shruthi::display.Tick();
}

}  // namespace bass
