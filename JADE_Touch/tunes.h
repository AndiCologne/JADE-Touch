// Tic-Tac-Toe tunes, computed in advance into a buffer (float maths only, no double: the ESP32-S3 has no double FPU).
// kind 3 = bright chime running upwards (you won), 4 = "sad trombone" (JADE won), 5 = shrugging "dü-dü-düü" (draw).
// Plain C++ so it can be tested on a PC: renderTune() writes 16-bit mono samples, about half of full scale; the
// player applies the speech volume.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stddef.h>

struct TuneNote { float f, dur; };  // frequency in Hz (0 = rest), length in seconds

inline const TuneNote *tuneNotes(int kind, int &n) {
  static const TuneNote WIN[] = {{523.25f, 0.12f}, {659.25f, 0.12f}, {783.99f, 0.12f}, {1046.50f, 0.16f}, {783.99f, 0.12f}, {1046.50f, 1.10f}};
  static const TuneNote SAD[] = {{293.66f, 0.45f}, {0, 0.06f}, {277.18f, 0.45f}, {0, 0.06f}, {261.63f, 0.45f}, {0, 0.06f}, {246.94f, 1.70f}};
  static const TuneNote DRAW[] = {{392.00f, 0.16f}, {0, 0.07f}, {329.63f, 0.16f}, {0, 0.07f}, {349.23f, 0.50f}};
  if (kind == 3) { n = sizeof WIN / sizeof WIN[0]; return WIN; }
  if (kind == 4) { n = sizeof SAD / sizeof SAD[0]; return SAD; }
  n = sizeof DRAW / sizeof DRAW[0];
  return DRAW;
}

inline size_t tuneSamples(int kind, int sr) {
  int n;
  const TuneNote *s = tuneNotes(kind, n);
  size_t total = 0;
  for (int k = 0; k < n; k++) total += (size_t)(s[k].dur * sr);
  return total + sr / 20;  // 50 ms of silence at the end
}

inline size_t renderTune(int kind, int16_t *out, size_t max, int sr) {
  const float TWO_PI_F = 6.2831853f, AMP = 16000.0f;
  int n;
  const TuneNote *seq = tuneNotes(kind, n);
  size_t pos = 0;
  float ph = 0;
  for (int k = 0; k < n; k++) {
    const TuneNote &nt = seq[k];
    bool last = k == n - 1;
    size_t len = (size_t)(nt.dur * sr);
    for (size_t i = 0; i < len && pos < max; i++) {
      float t = (float)i / sr, v = 0;
      if (nt.f > 0) {
        float f = nt.f, env;
        if (kind == 3) {  // chime: almost a pure sine that dies away like a struck bell
          env = fminf(1.0f, t / 0.006f) * expf(-t * (last ? 2.6f : 6.0f)) * fmaxf(0.0f, fminf(1.0f, (nt.dur - t) / 0.05f));
          ph += TWO_PI_F * f / sr;
          if (ph >= TWO_PI_F) ph -= TWO_PI_F;
          v = (sinf(ph) + 0.22f * sinf(2 * ph) + 0.06f * sinf(3 * ph)) / 1.28f;
        } else {
          float bright = 0.4f;  // draw: soft
          if (kind == 4) {      // trombone: each note sags a little, "wah" by opening the sound, the last one wobbles
            f *= 1 - 0.035f * fminf(1.0f, t / nt.dur);
            if (last && t > 0.35f) f *= 1 + 0.035f * sinf(TWO_PI_F * 6.0f * (t - 0.35f));
            bright = 0.35f + 0.65f * sinf(3.1415927f * fminf(1.0f, t / fminf(nt.dur, 0.45f)));
          }
          env = fminf(1.0f, t / (kind == 4 ? 0.04f : 0.012f)) * fmaxf(0.0f, fminf(1.0f, (nt.dur - t) / (last ? 0.35f : 0.03f)));
          ph += TWO_PI_F * f / sr;
          if (ph >= TWO_PI_F) ph -= TWO_PI_F;
          v = (sinf(ph) + bright * (0.55f * sinf(2 * ph) + 0.38f * sinf(3 * ph) + 0.22f * sinf(4 * ph) + 0.12f * sinf(5 * ph))) / 2.27f;
        }
        v *= env;
      }
      out[pos++] = (int16_t)lroundf(v * AMP);
    }
  }
  while (pos < max) out[pos++] = 0;
  return pos;
}
