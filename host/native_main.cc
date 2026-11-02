// Native test runner: plays a sim scenario (<ms> <hex bytes> per line) and
// writes the 8-bit output stream, for comparison with sim/cap.sh captures.
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <vector>
#include <string>
extern "C" {
void bass_init();
const uint8_t* bass_render();
void bass_midi(uint8_t);
void bass_shed(uint8_t);
uint8_t bass_cutoff();
uint8_t bass_vca();
const char* bass_lcd();
}
int main(int argc, char** argv) {
  if (argc == 4 && std::string(argv[1]) == "--trace") {
    // Replay a sim/fw_driver TRACE log: B = render a block, M xx = MIDI byte.
    FILE* t = fopen(argv[2], "r");
    FILE* o = fopen(argv[3], "wb");
    bass_init();
    char l[64];
    while (fgets(l, sizeof l, t)) {
      if (l[0] == 'B') { bass_shed(l[1] == 'S'); fwrite(bass_render(), 1, 40, o); }
      else if (l[0] == 'M') bass_midi(strtol(l + 2, 0, 16));
    }
    fclose(o);
    return 0;
  }
  if (argc < 4) { fprintf(stderr, "usage: %s scenario.txt secs out.raw\n", argv[0]); return 1; }
  FILE* f = fopen(argv[1], "r");
  std::vector<std::pair<double, std::vector<uint8_t>>> ev;
  char line[1024];
  while (fgets(line, sizeof line, f)) {
    char* p = line; double ms = strtod(p, &p);
    if (p == line) continue;
    std::vector<uint8_t> b;
    while (true) { char* q; long v = strtol(p, &q, 16); if (q == p) break; b.push_back(v); p = q; }
    ev.push_back({ms, b});
  }
  double secs = atof(argv[2]);
  FILE* o = fopen(argv[3], "wb");
  FILE* cv = argc > 4 && argv[4][0] != '-' ? fopen(argv[4], "wb") : nullptr;
  bass_init();
  // argv[5]: boot offset in blocks (the AVR spends a while in Init before
  // audio starts); MIDI bytes are spaced by 320 us as on the wire.
  double boot_ms = argc > 5 ? atof(argv[5]) : 0;
  std::vector<std::pair<double, uint8_t>> bytes;
  for (auto& e : ev) for (size_t j = 0; j < e.second.size(); ++j) bytes.push_back({e.first + 0.32 * (j + 1), e.second[j]});
  size_t k = 0;
  long blocks = (long)(secs * 20e6 / 510 / 40);
  for (long n = 0; n < blocks; ++n) {
    double ms = n * 40 * 510 / 20000.0 + boot_ms;
    while (k < bytes.size() && bytes[k].first <= ms) { bass_midi(bytes[k].second); ++k; }
    fwrite(bass_render(), 1, 40, o);
    if (cv) { uint8_t c[2] = {bass_cutoff(), bass_vca()}; fwrite(c, 1, 2, cv); }
  }
  fclose(o);
  printf("%s", bass_lcd()); printf("\n");
}
