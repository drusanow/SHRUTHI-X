#!/bin/bash
# cap.sh <elf> <midi> <secs> <out.wav>
# Capture starts 100 ms after the last MIDI event; <secs> is total simulated time (event times are in ms).
E=$1; FAB=$(avr-nm -C $E | awk '/ FillAudioBuffer\(\)/{print $1}'); G=$(avr-nm -C $E | awk '/num_glitches_/{print $1}' | sed 's/^0080//')
RAW=cap.raw ./fw_driver $E $FAB $G $2 $3 2>/dev/null | grep -o "glitches=[0-9]*"
python3 -c "
import wave,sys
d=open('cap.raw','rb').read()
w=wave.open('$4','wb'); w.setnchannels(1); w.setsampwidth(1); w.setframerate(39062); w.writeframes(d); w.close(); print(len(d),'samples')"
