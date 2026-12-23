#pragma once
// Random order for the Bilderrahmen in which every photo is shown once before any is repeated. A round is a random seed;
// the photos follow each other by hash(seed, name). Only the seed and the hash of the photo shown last have to be kept,
// so the round survives a restart, and photos may be added or deleted in between. No Arduino code: tools/test_shuffle.cpp.
#include <stdint.h>
#include <string.h>

struct Shuffle {
  uint32_t seed = 0, pos = 0;  // pos: hash of the photo shown last in this round, 0 = none yet

  static uint32_t hash(uint32_t seed, const char *s) {
    uint32_t h = 2166136261u ^ seed;  // FNV-1a, then mixed (murmur3), else similar names stay neighbours
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    h ^= h >> 16; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
    return h ? h : 1;
  }
  // index of the photo that follows in this round, -1 = all shown
  template <class List> int following(const List &names) const {
    int best = -1;
    uint32_t bh = 0;
    for (int i = 0; i < (int)names.size(); i++) {
      uint32_t h = hash(seed, names[i].c_str());
      if (h > pos && (best < 0 || h < bh)) { best = i; bh = h; }
    }
    return best;
  }
  // index of the next photo; starts a new round when all were shown, not with the photo shown last. -1 = no photos
  template <class List, class Rnd> int next(const List &names, Rnd rnd) {
    if (names.size() == 0) return -1;
    int k = following(names);
    if (k >= 0) return k;
    int last = -1;
    for (int i = 0; i < (int)names.size(); i++) if (hash(seed, names[i].c_str()) == pos) last = i;
    pos = 0;
    for (int tries = 0; tries < 50; tries++) {
      seed = rnd();
      k = following(names);
      if (k != last) break;
    }
    return k;
  }
  // the photo is on the display; false = nothing to save (not the one whose turn it is, e.g. just uploaded)
  template <class List> bool shown(const List &names, int i) {
    if (i < 0 || i >= (int)names.size() || i != following(names)) return false;
    pos = hash(seed, names[i].c_str());
    return true;
  }
};
