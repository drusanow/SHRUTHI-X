// Editor / storage test on the host build (same editor, engine and storage
// source as the firmware): page LEDs, LOAD and SAVE pages, user slots in
// EEPROM, MIDI channel, program change, settings persistence.
//   make -C host ui_test && host/ui_test
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>

extern "C" {
void bass_init();
const uint8_t* bass_render();
void bass_midi(uint8_t);
void bass_switch(uint8_t);
void bass_pot(uint8_t, uint8_t);
void bass_encoder(int8_t);
void bass_click(uint8_t);
uint8_t bass_leds();
uint8_t bass_vca();
uint8_t bass_gate();
uint8_t bass_cutoff();
uint8_t bass_pvk();
const uint8_t* bass_cgram();
uint8_t bass_get(uint8_t);
const char* bass_lcd();
uint8_t* bass_eeprom_data();
uint8_t* bass_ext_eeprom_data();
uint16_t bass_eeprom_count();
}

static int failures = 0;
static void Run(int blocks) { for (int i = 0; i < blocks; ++i) bass_render(); }
static void Lcd(const char* tag) {
  printf("[%s]\n", tag);
  for (const char* p = bass_lcd(); *p; ++p) {
    unsigned char c = *p;
    if (c >= 8 && c < 16) printf("%c", '0' + c - 8); else if (c == 0xff) printf("#"); else putchar(c);
  }
  printf("\n");
}
static void Expect(bool ok, const char* what) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++failures;
}
static bool LcdHas(const char* s) { return strstr(bass_lcd(), s) != nullptr; }
// Press a button and wait out the page-name flash.
static void Press(uint8_t sw) { bass_switch(sw); Run(600); }

int main() {
  memset(bass_eeprom_data(), 0xff, 2048);
  memset(bass_ext_eeprom_data(), 0x5a, 8192);  // e.g. old YAM data
  bass_init();
  Run(1200);  // splash, X showing
  Lcd("splash");
  Expect(bass_lcd()[11] == 8 && bass_lcd()[17 + 11] == 9 && bass_cgram()[3] == 0x11 &&
         bass_cgram()[8] == 0x04, "splash: tall X from CGRAM pair 0");
  Run(500);
  Expect(bass_eeprom_data()[0] == 'X', "EEPROM formatted at boot");
  Expect(bass_ext_eeprom_data()[0x1ff0] == 'X' && bass_ext_eeprom_data()[68] == 0xff &&
         bass_ext_eeprom_data()[55 * 82 + 68] == 0xff, "external EEPROM formatted at boot");

  // LEDs: OSC1 left, OSC2 right, OSC3 both, then one LED per button.
  Expect(bass_leds() == 0x01, "OSC1 lights LED 1");
  bass_switch(0); Run(200); Lcd("OSC2 name");
  Expect(strncmp(bass_lcd() + 4, "\x08 \x0a \x0c \x0e", 7) == 0 &&
         bass_cgram()[6 * 8 + 1] == 0x1e && bass_cgram()[7 * 8 + 6] == 0x1f,
         "OSC2 drawn in the tall font, centred");
  Run(400);
  Expect(bass_leds() == 0x02, "OSC2 lights LED 2");
  Press(0); Expect(bass_leds() == 0x03, "OSC3 lights LEDs 1+2");
  Press(0); Expect(bass_leds() == 0x01, "back to OSC1");
  Press(1); Expect(bass_leds() == 0x04, "MIX lights LED 3");
  Press(2); Expect(bass_leds() == 0x08, "FILT lights LED 4");
  Press(2); Expect(bass_leds() == 0x10, "PVK lights LED 5");
  Press(3); Expect(bass_leds() == 0x20, "AMP lights LED 6");
  Press(4); Expect(bass_leds() == 0x40, "LFO lights the mode LED");
  Press(4); Press(4); Lcd("FX");
  Expect(LcdHas("mix") && LcdHas("dcy") && LcdHas("dmp") && LcdHas("typ") && LcdHas("rvb"),
         "FX is the third page of button 5, reverb labels");
  Press(5); Expect(bass_leds() == 0x80, "LOAD lights the write LED");

  // LOAD: category in capitals, no prefix.
  Lcd("LOAD");
  Expect(LcdHas("BASS") && LcdHas(">Sub ") && LcdHas("01/44"), "LOAD shows BASS / Sub");
  bass_encoder(12); Run(60); Lcd("LOAD +12");
  Expect(LcdHas("LEAD") && LcdHas(">Metal"), "preset 13 is LEAD Metal");
  bass_click(0); Run(10);
  uint8_t metal_shape = bass_get(0);
  bass_pot(0, 127); Run(60); Lcd("LOAD last");
  Expect(LcdHas("USER") && LcdHas("U80/80") && LcdHas("(empty)"), "user slots after the presets");

  // SAVE: rename to "Metal2" and store in U03.
  Press(5); Lcd("SAVE");
  Expect(LcdHas("SAVE TO U01  new"), "SAVE suggests the first free slot");
  bass_pot(0, 4); Run(10);
  bass_pot(1, 5 * 16 + 4); Run(10);   // cursor 5
  bass_encoder(55); Run(10);           // focus is chr: blank + 55 = "2"
  Lcd("SAVE edited");
  bass_click(0);
  Run(200);  // background EEPROM writes
  Lcd("after save");
  Expect(LcdHas("U03/80") && LcdHas("saved") && LcdHas(">Metal"), "saved to U03, back on LOAD");
  const uint8_t* ee = bass_eeprom_data() + 16 + 2 * 82;
  Expect(ee[0] == metal_shape && memcmp(ee + 68, "Metal", 5) == 0, "slot 3 in EEPROM");
  printf("     name in EEPROM: '%.8s'\n", (const char*)ee + 68);

  // Load something else, then the user slot by program change.
  bass_midi(0xc0); bass_midi(0); Run(10);
  Expect(bass_get(0) == 1, "program change 0 loads Sub");
  bass_midi(0xc0); bass_midi(44 + 2); Run(10);
  Expect(bass_get(0) == metal_shape && memcmp(ee + 68, "Metal", 5) == 0, "program change 46 loads U03");
  bass_midi(0xc0); bass_midi(44 + 5); Run(10);
  Expect(bass_get(0) == metal_shape, "program change to an empty slot is ignored");

  // External slot: save the current sound (Metal2 from U03) to U30.
  Press(5);  // SAVE
  bass_pot(0, 29 * 128 / 80 + 1); Run(80); Lcd("SAVE U30");
  Expect(LcdHas("SAVE TO U30  new"), "U30 is free");
  bass_click(0); Run(200); Lcd("after save U30");
  const uint8_t* ex = bass_ext_eeprom_data() + 5 * 82;
  Expect(ex[0] == metal_shape && memcmp(ex + 68, "Metal", 5) == 0, "U30 in the external EEPROM");
  Expect(LcdHas("U30/80") && LcdHas("saved"), "LOAD shows U30 saved");
  bass_midi(0xc0); bass_midi(0); Run(10);
  bass_midi(0xc0); bass_midi(44 + 29); Run(10);
  Expect(bass_get(0) == metal_shape, "program change 73 loads U30");
  bass_encoder(1); Run(80); Lcd("U31");
  Expect(LcdHas("U31/80") && LcdHas("(empty)"), "U31 empty");
  bass_encoder(-1); Run(80); Lcd("U30 browse");
  Expect(LcdHas(">Metal"), "U30 name read back");
  Press(5); Press(5); Press(5);  // SAVE MIDI SET -> LOAD
  Press(5);

  // MIDI page: channel 2 ignores channel 1.
  Press(5); Press(5); Lcd("MIDI");
  Expect(bass_leds() == 0x80 && LcdHas("chn") && LcdHas("omn"), "MIDI page, omni");
  bass_pot(0, 2 * 128 / 17 + 1); Run(10); Lcd("chn 2");
  Expect(LcdHas("  2"), "channel 2");
  bass_midi(0x90); bass_midi(48); bass_midi(100); Run(400);
  Expect(bass_gate() == 0, "note on channel 1 ignored");
  bass_midi(0x91); bass_midi(48); bass_midi(100); Run(400);
  Expect(bass_gate() == 1, "note on channel 2 plays");
  bass_midi(0x81); bass_midi(48); bass_midi(0); Run(10);
  bass_pot(1, 127); Run(10);  // thru on
  Lcd("thru");
  Expect(LcdHas("thr"), "thru on");
  Run(100);
  Expect(bass_eeprom_data()[2] == 2 && bass_eeprom_data()[3] == 1, "settings saved to EEPROM");

  // SET page.
  Press(5); Lcd("SET");
  Expect(LcdHas("tun") && LcdHas("oct") && LcdHas("jmp"), "SET page");

  // Pot pick-up: the cutoff only follows the pot after crossing its value.
  bass_pot(2, 127); Run(10); Lcd("pot snp");
  Expect(LcdHas("snp"), "pot mode snap");
  Press(2);  // FILT
  uint8_t cut = bass_get(20);
  bass_pot(0, 127); Run(10);
  Expect(bass_get(20) == cut, "snap: pot far above the value does nothing");
  bass_pot(0, cut > 10 ? cut - 10 : 0); Run(10);
  Expect(bass_get(20) == (cut > 10 ? cut - 10 : 0), "snap: crossing the value picks it up");
  bass_pot(0, 120); Run(10);
  Expect(bass_get(20) == 120, "snap: then it follows");
  Press(5); Press(5); Press(5); Press(5);  // LOAD SAVE MIDI SET
  bass_pot(2, 0); Run(100);

  // MIDI CC (YAM numbers): cutoff 74 and 14, osc 3 shape 16, amp attack 73.
  Press(2);  // FILT
  bass_midi(0xb1); bass_midi(74); bass_midi(127); Run(60);  // channel 2 (set above)
  Expect(bass_get(20) == 127, "CC74 sets the cutoff");
  bass_midi(0xb1); bass_midi(14); bass_midi(0); Run(60);
  Expect(bass_get(20) == 0, "CC14 sets the cutoff");
  Lcd("FILT after CC");
  bass_midi(0xb1); bass_midi(16); bass_midi(127); Run(10);
  Expect(bass_get(10) == 20, "CC16 sets osc 3 shape (scaled to the last shape)");
  bass_midi(0xb1); bass_midi(73); bass_midi(64); Run(10);
  Expect(bass_get(25) == 64, "CC73 sets amp attack");
  bass_midi(0xb1); bass_midi(22); bass_midi(0); Run(10);
  Expect((int8_t)bass_get(2) == -24, "CC22 sets osc 1 range (signed)");

  // FX type (CC94) shares the bits byte with the bit reduction (CC48).
  Press(4); Press(4); Press(4);  // LFO MOD FX
  bass_midi(0xb1); bass_midi(48); bass_midi(127); Run(10);
  bass_midi(0xb1); bass_midi(94); bass_midi(127); Run(60); Lcd("FX echo");
  Expect(bass_get(81) == 0x37 && LcdHas("tim") && LcdHas("fbk") && LcdHas("ech"),
         "CC94 sets the echo, labels follow, bits kept");
  bass_midi(0xb1); bass_midi(94); bass_midi(40); Run(60); Lcd("FX chorus");
  Expect(bass_get(81) == 0x17 && LcdHas("rat") && LcdHas("dep") && LcdHas("cho"),
         "chorus labels");
  bass_midi(0xb1); bass_midi(48); bass_midi(0); Run(10);
  Expect(bass_get(81) == 0x10, "CC48 changes only the bits");
  // Chorus, flanger and echo make sound (a held note, mix up).
  for (uint8_t t = 0; t < 4; ++t) {
    bass_midi(0xb1); bass_midi(94); bass_midi(t * 32 + 1);
    bass_midi(0xb1); bass_midi(91); bass_midi(100);
    bass_midi(0x91); bass_midi(48); bass_midi(100);
    int peak = 0, changes = 0; uint8_t last = 128;
    for (int i = 0; i < 400; ++i) {
      const uint8_t* b = bass_render();
      for (int j = 0; j < 40; ++j) {
        int v = b[j] - 128; if (v < 0) v = -v; if (v > peak) peak = v;
        changes += b[j] != last; last = b[j];
      }
    }
    bass_midi(0x81); bass_midi(48); bass_midi(0); Run(200);
    char what[64]; snprintf(what, sizeof what, "FX type %u: audible (peak %d)", t, peak);
    Expect(peak > 30 && changes > 1000, what);
  }
  bass_midi(0xb1); bass_midi(91); bass_midi(0); Run(10);

  // Polivoks modes (CC85): bit 0 BP, bit 1 overdrive, bit 2 FM; the
  // routing byte's bits 1/0 are active-low.
  bass_midi(0xb1); bass_midi(85); bass_midi(127); Run(10);
  Expect(bass_get(24) == 7 && bass_pvk() == 0, "bpOF: BP, overdrive and FM on");
  bass_midi(0xb1); bass_midi(85); bass_midi(16); Run(10);
  Expect(bass_get(24) == 1 && bass_pvk() == 3, "bp: extras off");
  bass_midi(0xb1); bass_midi(85); bass_midi(32); Run(10);
  Expect(bass_get(24) == 2 && bass_pvk() == 5, "lpOD: overdrive on");

  // AudioIn preset (program 42): oscillators off, VCA held open by the
  // "aud" slot with no note playing, LFO moving the cutoff.
  bass_midi(0xc1); bass_midi(42); Run(300);
  Expect(bass_get(0) == 0 && bass_get(5) == 0 && bass_get(10) == 0, "AudioIn: oscillators off");
  Expect(bass_gate() == 0 && bass_vca() == 255, "AudioIn: VCA open without a note");
  {
    uint8_t lo = 255, hi = 0;
    for (int i = 0; i < 8000; ++i) { bass_render(); uint8_t c = bass_cutoff(); if (c < lo) lo = c; if (c > hi) hi = c; }
    printf("     cutoff range over 8 s: %u..%u\n", lo, hi);
    Expect(hi - lo > 40, "AudioIn: LFO sweeps the cutoff");
  }
  bass_midi(0xc1); bass_midi(0); Run(300);
  Expect(bass_vca() == 0, "Sub (no aud slot, no reverb): VCA closed without a note");

  // Power cycle: settings and user slot survive.
  bass_init();
  Run(1700);
  Press(5); Press(5); Press(5); Lcd("MIDI after reboot");
  Expect(LcdHas("  2") && LcdHas("thr"), "settings kept after reboot");
  printf("EEPROM writes: %u\n", bass_eeprom_count());
  printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
  return failures != 0;
}
