#pragma once
#include <Arduino.h>
// Kept in a header so the Arduino prototype generator sees them before the functions that use them.
struct Quote {
  String title, symbol;
  bool has; unsigned long okMs; String err;
  double price, prev; uint8_t n; float pts[40];
  String cur;  // currency from Yahoo, e.g. EUR
};

// One departure board row: a stop platform (fixes the direction) and a line
struct Stop { String id, line, name, to; };
struct Departures { bool has = false; unsigned long okMs = 0; String err; uint8_t n = 0; time_t t[4]; };

struct DslData { bool has = false; float down = 0, up = 0; unsigned long okMs = 0; String err; };
const int WX_DAYS = 5;
struct WxData {
  bool has = false; unsigned long okMs = 0; String err;
  float temp = 0, feel = 0, wind = 0; int code = 0; bool isDay = true;  // feel: apparent temperature, wind in km/h
  time_t dayT[5] = {}; int dayCode[5] = {}; float dayHi[5] = {}, dayLo[5] = {}; int dayPop[5] = {};  // today and the next four days
  time_t rainT0 = 0; uint8_t rainN = 0; uint8_t rain[96];  // precipitation per 15 min in 0.1 mm
};
struct WasteData { bool has = false; unsigned long okMs = 0; String err; long day[3][2] = {}; };
struct NetData {
  bool has = false; unsigned long okMs = 0; String err;
  int ms = -1; uint8_t n = 0; uint16_t hist[40];  // latency history, oldest first
  bool online = true; time_t since = 0;           // since: start of the current connection (or of the outage)
  time_t lastOut = 0; long lastOutSecs = -1;      // last outage seen by JADE itself, with duration (-1 unknown)
};
struct NewsData { bool has = false; unsigned long okMs = 0; String err; String title[3], time[3], text[3]; uint8_t n = 0; };
struct BreakData {  // tagesschau Eilmeldung
  bool has = false; unsigned long okMs = 0; String err;
  bool active = false, test = false; unsigned long since = 0;
  String id, title, text, time;
};

struct NinaData {  // NINA warning (Bundesamt für Bevölkerungsschutz) for the configured district
  bool has = false; unsigned long okMs = 0; String err;
  bool active = false, test = false; uint8_t n = 0;  // n = number of current warnings
  String id, key, head, text, sev, provider, time;
};

// touch gesture state
struct Touch { bool down = false; int x0 = 0, y0 = 0, x = 0, y = 0; unsigned long t0 = 0; };

// ---- speech output ----
#include "mp3dec.h"  // libhelix MP3 decoder, part of the ESP32 core (for the fallback voice)
typedef size_t (*PcmSource)(int16_t *dst, size_t max, void *ctx);  // delivers 44.1 kHz mono samples, 0 at the end
struct WavSrc { const int16_t *p; size_t n; };
struct Mp3Src {
  HMP3Decoder dec;
  int chunk = -1;           // piece being decoded
  uint8_t *ptr = nullptr;
  int left = 0;
  int16_t pcm[2304];
  int pcmN = 0, pcmPos = 0, rate = 24000, ch = 1;
  float frac = 1.0f;        // position between the samples a and b
  int16_t a = 0, b = 0;
  // speech tempo (WSOLA): faster speech at the same pitch
  float speed = 1.0f;
  static const int ST_HS = 256, ST_N = 512, ST_TOL = 128, ST_BUF = 4096;
  int16_t stBuf[ST_BUF];    // decoded samples, stBuf[0] = absolute sample stStart
  long stStart = 0, stEnd = -1, stPrev = -1;  // stEnd: end of the speech (once known)
  int stLen = 0;
  double stAna = 0;         // ideal read position
  float stOla[ST_N] = {};
  int16_t stOut[ST_HS];
  int stOutN = 0, stOutPos = 0;
};
