// Shruthi BASS firmware: audio output and MIDI input buffers, shared with the
// hand-written sample ISR (main.cc). On the AVR, the buffers and the shaper
// tables sit at fixed, aligned addresses set in bass/makefile.
//
// The audio ring holds exactly 3 blocks (120 bytes) and the producer always
// writes whole 40-sample blocks at offsets 0/40/80, so a block never wraps:
// the engine can store a block with a plain pointer walk.

#ifndef BASS_AUDIO_IO_H_
#define BASS_AUDIO_IO_H_

#include "avrlib/base.h"

static const uint8_t kAudioRingSize = 120;
static const uint8_t kBlock = 40;

extern "C" {
extern uint8_t bass_audio_buf[kAudioRingSize];
extern volatile uint8_t bass_audio_rd;
extern volatile uint8_t bass_audio_wr;
extern volatile uint8_t bass_num_glitches_;
extern uint8_t bass_midi_buf[32];
extern volatile uint8_t bass_midi_rd;
extern volatile uint8_t bass_midi_wr;
// Waveshaper tables (engine.cc), 2 x 256, page-aligned.
extern uint8_t bass_shaper[2][256];
}

namespace bass {

// Free space in the ring is enough for one more block.
static inline __attribute__((always_inline)) uint8_t audio_writable_block() {
  int8_t free = static_cast<int8_t>(bass_audio_rd - bass_audio_wr - 1);
  if (free < 0) free += kAudioRingSize;
  return free >= kBlock;
}

// Destination of the next block (contiguous, 40 bytes).
static inline __attribute__((always_inline)) uint8_t* audio_block() {
  return bass_audio_buf + bass_audio_wr;
}

static inline __attribute__((always_inline)) void audio_commit_block() {
  uint8_t w = bass_audio_wr + kBlock;
  bass_audio_wr = w >= kAudioRingSize ? 0 : w;
}

}  // namespace bass

#endif  // BASS_AUDIO_IO_H_
