// Shruthi-1 digital board emulator core (ATmega644p @ 20MHz) on top of avr8js.
// Works in Node and the browser: pass in the avr8js module namespace.

export function parseHex(text) {
  const flash = new Uint8Array(65536).fill(0xff);
  let base = 0;
  for (const raw of text.split('\n')) {
    const line = raw.trim();
    if (!line.startsWith(':')) continue;
    const n = parseInt(line.substr(1, 2), 16);
    const addr = parseInt(line.substr(3, 4), 16);
    const type = parseInt(line.substr(7, 2), 16);
    if (type === 0) {
      for (let i = 0; i < n; i++) flash[base + addr + i] = parseInt(line.substr(9 + 2 * i, 2), 16);
    } else if (type === 2) {
      base = parseInt(line.substr(9, 4), 16) << 4;
    } else if (type === 4) {
      base = parseInt(line.substr(9, 4), 16) << 16;
    }
  }
  return new Uint16Array(flash.buffer);
}

export const F_CPU = 20000000;
export const SAMPLE_PERIOD = 510;            // timer 2 phase-correct overflow (2 x 255)
export const SAMPLE_RATE = F_CPU / SAMPLE_PERIOD;

// ATmega644p interrupt vectors (word addresses; 2 words per vector).
const V = (n) => 2 * n;

export class Shruthi {
  constructor(avr, program, opts = {}) {
    this.avr = avr;
    const cpu = (this.cpu = new avr.CPU(program, 4096));
    const t0 = { ...avr.timer0Config, compAInterrupt: V(16), compBInterrupt: V(17), ovfInterrupt: V(18),
                 compPortA: avr.portBConfig.PORT, compPinA: 3, compPortB: avr.portBConfig.PORT, compPinB: 4 };
    const t1 = { ...avr.timer1Config, captureInterrupt: V(12), compAInterrupt: V(13), compBInterrupt: V(14), ovfInterrupt: V(15),
                 compPortA: avr.portDConfig.PORT, compPinA: 5, compPortB: avr.portDConfig.PORT, compPinB: 4 };
    const t2 = { ...avr.timer2Config, compAInterrupt: V(9), compBInterrupt: V(10), ovfInterrupt: V(11),
                 compPortA: avr.portDConfig.PORT, compPinA: 7, compPortB: avr.portDConfig.PORT, compPinB: 6 };
    // Timers. avr8js models a prescaler of 1 with a clock event on every CPU
    // cycle for each timer (~60M callbacks per emulated second; half the
    // emulator's time). Firmware that only needs the sample interrupt
    // (timer 2 overflow, every 510 cycles) and the UI-poll trick (timer 1
    // overflow, enabled from the sample ISR) can use opts.fastTimers: the run
    // loop raises those two interrupts itself. PWM compare values are read
    // straight from the OCR registers either way.
    this.fastTimers = !!opts.fastTimers;
    if (!this.fastTimers) {
      this.timers = [new avr.AVRTimer(cpu, t0), new avr.AVRTimer(cpu, t1), new avr.AVRTimer(cpu, t2)];
    }
    this.nextT2 = SAMPLE_PERIOD;
    this.nextT1 = SAMPLE_PERIOD + (SAMPLE_PERIOD >> 1);
    this.t2Pending = false;
    this.t1Pending = false;
    this.portA = new avr.AVRIOPort(cpu, avr.portAConfig);
    this.portB = new avr.AVRIOPort(cpu, avr.portBConfig);
    this.portC = new avr.AVRIOPort(cpu, avr.portCConfig);
    this.portD = new avr.AVRIOPort(cpu, avr.portDConfig);
    this.usart = new avr.AVRUSART(cpu, { ...avr.usart0Config, rxCompleteInterrupt: V(20),
      dataRegisterEmptyInterrupt: V(21), txCompleteInterrupt: V(22) }, F_CPU);
    this.spi = new avr.AVRSPI(cpu, { ...avr.spiConfig, spiInterrupt: V(19) }, F_CPU);
    this.adc = new avr.AVRADC(cpu, { ...avr.adcConfig, adcInterrupt: V(24) });
    this.twi = new avr.AVRTWI(cpu, { ...avr.twiConfig, twiInterrupt: V(26) }, F_CPU);
    this.eeprom = new avr.AVREEPROM(cpu, new avr.EEPROMMemoryBackend(2048),
      { ...avr.eepromConfig, eepromReadyInterrupt: V(25) });

    // No external EEPROM on the I2C bus: NACK everything.
    const twi = this.twi;
    twi.eventHandler = {
      start() { twi.completeStart(); },
      stop() { twi.completeStop(); },
      connectToSlave() { twi.completeConnect(false); },
      writeByte() { twi.completeWrite(false); },
      readByte() { twi.completeRead(0xff); },
    };

    // avrlib starts I2C transfers by setting TWSTA while TWINT is already 0;
    // real silicon acts on that, avr8js only on an explicit TWINT write.
    const twcrHook = cpu.writeHooks[avr.twiConfig.TWCR];
    cpu.writeHooks[avr.twiConfig.TWCR] = (value, ...rest) => {
      if ((value & 0x04) && (value & 0x30) && !(value & 0x80)) value |= 0x80;
      return twcrHook(value, ...rest);
    };

    // Front panel: the switches are read through a shift register over SPI.
    // Bits are active low (1 = released).
    this.switchByte = 0xff;
    // LEDs: the last byte shifted out while the I/O enable line (PD2) is low
    // is latched into the LED shift register when PD2 goes high again.
    // The byte before it goes to the filter board's mode register (Polivoks:
    // bit 2 = low-pass, else band-pass).
    this.leds = 0;
    this.filterByte = 0;
    this.ioActive = false; this.ioCount = 0; this.ioLast = 0; this.ioPrev = 0;
    this.spi.onByte = (value) => {
      if (this.ioActive) { this.ioCount++; this.ioPrev = this.ioLast; this.ioLast = value; }
      cpu.addClockEvent(() => this.spi.completeTransfer(this.switchByte), this.spi.transferCycles);
    };
    this.portD.addListener((value, old) => {
      const was = old & 0x04, now = value & 0x04;
      if (was && !now) { this.ioActive = true; this.ioCount = 0; }
      else if (!was && now) {
        if (this.ioActive && this.ioCount) this.leds = this.ioLast;
        if (this.ioActive && this.ioCount >= 2) this.filterByte = this.ioPrev;
        this.ioActive = false;
      }
    });
    // Encoder A/B and click idle high (pull-ups).
    this.encoderState = 0;
    this.portB.setPin(0, true);
    this.portB.setPin(1, true);
    this.portB.setPin(2, true);
    // Pots: steady mid-scale, so the firmware never sees them move.
    for (let i = 0; i < 8; i++) this.adc.channelValues[i] = 2.5;

    // HD44780 in 4-bit mode on PORTC: RS = PC2, E = PC3, D4..D7 = PC4..PC7.
    this.lcd = { ddram: new Uint8Array(128).fill(32), cgram: new Uint8Array(64), addr: 0,
                 cgMode: false, fourBit: false, nibble: null, dirty: true };
    this.portC.addListener((value, old) => {
      if ((old & 0x08) && !(value & 0x08)) this.lcdStrobe((value >> 4) & 0x0f, (value >> 2) & 1);
    });

    // Audio capture: the oscillator signal is OCR1B (OC1B, pin PD4).
    this.audio = [];
    this.capture = false;
    const tick = () => {
      if (this.capture) this.audio.push(cpu.data[0x8a]);
      cpu.addClockEvent(tick, SAMPLE_PERIOD);
    };
    cpu.addClockEvent(tick, SAMPLE_PERIOD);

    // Control voltages for the analog side, sampled every 20000 cycles (1kHz)
    // from the run loop: filter cutoff (OC2B, PD6), resonance (OC2A, PD7) and
    // VCA (OC1A, PD5; the fast-PWM build disconnects that pin to close the
    // VCA completely).
    this.controls = [];
    this.nextControlCycle = 0;

    this.midiQueue = [];
    this.nextMidiCycle = 0;
  }

  lcdStrobe(nib, rs) {
    const L = this.lcd;
    if (!L.fourBit) {
      // 8-bit mode: only the high nibble is wired. 0x2x switches to 4-bit.
      if (!rs && nib === 0x2) L.fourBit = true;
      return;
    }
    if (L.nibble === null) { L.nibble = nib; return; }
    const byte = (L.nibble << 4) | nib;
    L.nibble = null;
    if (rs) {
      if (L.cgMode) { L.cgram[L.addr & 63] = byte; L.addr = (L.addr + 1) & 63; }
      else { L.ddram[L.addr & 127] = byte; L.addr = (L.addr + 1) & 127; }
      L.dirty = true;
    } else if (byte & 0x80) { L.cgMode = false; L.addr = byte & 0x7f; }
    else if (byte & 0x40) { L.cgMode = true; L.addr = byte & 0x3f; }
    else if (byte === 0x01) { L.ddram.fill(32); L.addr = 0; L.cgMode = false; L.dirty = true; }
    else if ((byte & 0xfe) === 0x02) { L.addr = 0; L.cgMode = false; }
    else if ((byte & 0xf0) === 0x20 || (byte & 0xf0) === 0x30) { /* function set */ }
  }

  lcdLines() {
    const d = this.lcd.ddram;
    return [Array.from(d.slice(0, 16)), Array.from(d.slice(64, 80))];
  }

  midi(bytes) { for (const b of bytes) this.midiQueue.push(b & 0xff); }

  // Encoder: one detent = a full quadrature cycle, polled at 2kHz by the UI.
  encoder(direction, steps = 4) { this.encoderSteps = (this.encoderSteps || 0) + direction * steps; }

  run(cycles) {
    const { cpu, avr } = this;
    const end = cpu.cycles + cycles;
    while (cpu.cycles < end) {
      if (this.midiQueue.length && cpu.cycles >= this.nextMidiCycle && !this.usart.rxBusy) {
        this.usart.writeByte(this.midiQueue.shift());
        this.nextMidiCycle = cpu.cycles + 6400;   // 31250 baud
      }
      if (this.encoderSteps && cpu.cycles >= (this.nextEncoderCycle || 0)) {
        const dir = Math.sign(this.encoderSteps);
        this.encoderState = (this.encoderState - dir + 4) & 3;
        const gray = [0, 1, 3, 2][this.encoderState];
        this.portB.setPin(1, !(gray & 1));
        this.portB.setPin(0, !(gray & 2));
        this.encoderSteps -= dir;
        this.nextEncoderCycle = cpu.cycles + 30000;  // 1.5ms per quadrature step
      }
      if (cpu.cycles >= this.nextControlCycle) {
        this.nextControlCycle += 20000;
        if (this.capture) {
          const vcaOn = cpu.data[0x80] & 0x80;
          this.controls.push(cpu.data[0xb4], cpu.data[0xb3], vcaOn ? cpu.data[0x88] : 0);
        }
      }
      const stop = Math.min(end, cpu.cycles + 2048);
      if (!this.fastTimers) {
        while (cpu.cycles < stop) {
          avr.avrInstruction(cpu);
          cpu.tick();
        }
        continue;
      }
      const data = cpu.data;
      while (cpu.cycles < stop) {
        avr.avrInstruction(cpu);
        cpu.tick();
        if (cpu.cycles >= this.nextT2) {
          this.nextT2 += SAMPLE_PERIOD;
          if (data[0x70] & 1) this.t2Pending = true;        // TIMSK2.TOIE2
        }
        if (cpu.cycles >= this.nextT1) {
          this.nextT1 += SAMPLE_PERIOD;
          if (data[0x6f] & 1) this.t1Pending = true;        // TIMSK1.TOIE1
        }
        if ((this.t2Pending || this.t1Pending) && (data[0x5f] & 0x80)) {
          // Lower vector = higher priority: timer 2 OVF (11) before timer 1 OVF (15).
          if (this.t2Pending) { this.t2Pending = false; avr.avrInterrupt(cpu, V(11)); }
          else { this.t1Pending = false; avr.avrInterrupt(cpu, V(15)); }
        }
      }
    }
  }
}
