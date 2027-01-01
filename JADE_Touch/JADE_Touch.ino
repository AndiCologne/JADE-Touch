// JADE Touch – Just another DevicE, for the Freenove ESP32-S3 Display FNK0104B
// (2.8" 320x240 ILI9341, FT6336U capacitive touch, ES8311 audio codec with speaker).
// Same pages as JADE on the ESP8266: DSL line speed (FRITZ!Box UPnP), internet latency and last outage, current
// weather, 3-day forecast, rain countdown (Open-Meteo), sun, public transport departures (Transitous / MOTIS),
// waste collection dates (AWB Köln), world news (tagesschau), QR code to the settings page, three shares and
// three ETFs (Yahoo Finance), joke of the day, quote of the day, celebrity birthdays with photo, Tic-Tac-Toe against JADE,
// NINA warnings, clock, "Heute vor 25 / 50 / 100 Jahren" (Wikipedia), air quality (Open-Meteo). New: swipe between pages, "Vorlesen" button reads the page aloud
// (Google Translate voice, optionally a neural voice from the JADE speech service on the local network, see README).
// Web settings at http://jade-touch.local (iOS Settings style). WLAN setup via hotspot "JADE-Touch-Setup".
// Firmware updates over WLAN with ArduinoOTA (password in secrets.h).

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include "shuffle.h"
#include <Wire.h>
#include <SD_MMC.h>
#include <vector>
#include <algorithm>
#include <ESP_I2S.h>
#include <LovyanGFX.hpp>
#include <U8g2lib.h>  // font data only
#include <time.h>
#include "es8311.h"
#include "types.h"
#include "web.h"
#include "jokes.h"
#include "quotes.h"
#include "promis.h"
#include "tunes.h"
#if __has_include("secrets.h")
#include "secrets.h"  // not in git: #define OTA_PASSWORD "..."
#endif
#ifndef OTA_PASSWORD
#define OTA_PASSWORD ""
#endif

// ---------------- hardware ----------------
#define TFT_MOSI 11
#define TFT_SCLK 12
#define TFT_MISO 13
#define TFT_CS   10
#define TFT_DC   46
#define TFT_BL   45
#define I2C_SDA  16
#define I2C_SCL  15
#define TP_RST   18
#define TP_ADDR  0x38
#define I2S_MCK  4
#define I2S_BCK  5
#define I2S_WS   7
#define I2S_DOUT 8
#define I2S_DIN  6   // microphone (ES8311 ADC)
#define AMP_EN   1   // LOW = amplifier on
#define LED_PIN  42
#define SD_CLK   38  // microSD slot, SD_MMC bus with 4 data lines
#define SD_CMD   40
#define SD_D0    39
#define SD_D1    41
#define SD_D2    48
#define SD_D3    47

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 panel;
  lgfx::Bus_SPI bus;
  lgfx::Light_PWM light;
public:
  LGFX() {
    { auto c = bus.config();
      c.spi_host = SPI2_HOST; c.spi_mode = 0; c.freq_write = 40000000; c.freq_read = 16000000;
      c.pin_sclk = TFT_SCLK; c.pin_mosi = TFT_MOSI; c.pin_miso = TFT_MISO; c.pin_dc = TFT_DC;
      c.dma_channel = SPI_DMA_CH_AUTO;
      bus.config(c); panel.setBus(&bus); }
    { auto c = panel.config();
      c.pin_cs = TFT_CS; c.pin_rst = -1; c.pin_busy = -1; c.panel_width = 240; c.panel_height = 320;
      c.invert = true; c.rgb_order = false; c.readable = true; c.bus_shared = false;
      panel.config(c); }
    { auto c = light.config();
      c.pin_bl = TFT_BL; c.invert = false; c.freq = 20000; c.pwm_channel = 7;
      light.config(c); panel.setLight(&light); }
    setPanel(&panel);
  }
};

LGFX tft;
LGFX_Sprite sA(&tft), sB(&tft);
LGFX_Sprite *cur = &sA, *nxt = &sB;  // cur = what the screen shows, nxt = page being slid in
LGFX_Sprite *G = &sA;                // drawing target
I2SClass i2s;
WebServer server(80);
Preferences prefs;
SemaphoreHandle_t mtx;
struct Lock { Lock() { xSemaphoreTakeRecursive(mtx, portMAX_DELAY); } ~Lock() { xSemaphoreGiveRecursive(mtx); } };

// Screen size and layout measures; they change with the orientation (see setOrientation)
int W = 320, H = 240;
int XR = 306, LW = 292, XC = 160, DY = 0;  // right text edge, line width, centre, extra height in portrait / 2
bool PT = false;                            // portrait
extern int FOOT_Y;                          // top of the footer (dots, button), see setOrientation
const char *HOSTNAME = "jade-touch";
const char *AP_NAME = "JADE-Touch-Setup";
const char *FW_VERSION = "1.7.3";
const char *TZ_BERLIN = "CET-1CEST,M3.5.0,M10.5.0/3";
const unsigned long DSL_EVERY = 10UL * 60000, WX_EVERY = 10UL * 60000, QUOTE_EVERY = 2UL * 60000, DEP_EVERY = 60000, WASTE_EVERY = 3UL * 3600000,
                    NET_EVERY = 30000, NEWS_EVERY = 15UL * 60000, RETRY = 60000;
const char *NEWS_URL = "https://www.tagesschau.de/ausland/index~rss2.xml";  // world news, editorial order
// Breaking news: the small "new stories" check of the tagesschau app (about 260 bytes). Its "breakingNews" list is empty
// unless there is an Eilmeldung. The tagesschau API allows at most 60 requests an hour, private use only.
const char *BREAK_URL = "https://www.tagesschau.de/api2u/newStoriesCount?state=";
const char *HOME_URL = "https://www.tagesschau.de/api2u/homepage";  // only read when there is breaking news
const unsigned long BREAK_EVERY = 2UL * 60000, BREAK_HOLD = 60000, BREAK_MAX = 3UL * 3600000;
// NINA warnings of the Federal Office of Civil Protection (BBK) for one district (Kreis): MoWaS, KATWARN, BIWAPP, police,
// flood centres and optionally severe weather from the DWD. The dashboard file is small and served from a CDN.
const char *NINA_URL = "https://warnung.bund.de/api31/";
const unsigned long NINA_EVERY = 2UL * 60000;
// air quality of Open-Meteo (CAMS model, values per hour): every 30 minutes is plenty
const unsigned long AIR_EVERY = 30UL * 60000;
// "Heute vor ...": Wikipedia once a day, cached on the card; every 30 minutes only checks whether the day has changed
const unsigned long HIST_EVERY = 30UL * 60000, HIST_RETRY = 10UL * 60000;
const int NEWS_N = 3;
const int MAX_STOPS = 3;

// New pages go at the end of the enum so saved keys stay valid; the display order is cfg.order.
enum { P_DSL, P_NET, P_RAIN, P_DEP, P_WASTE, P_NEWS1, P_NEWS2, P_NEWS3, P_QR, P_CLOCK, P_SUN, P_BREAK,
       P_STOCKS, P_ETFS, P_JOKE, P_NINA, P_TTT, P_QUOTE, P_PROMI, P_PHOTO, P_WX, P_HIST, P_AIR, P_COUNT };
const char *const PAGE_KEY[P_COUNT] = {"dsl", "net", "rain", "dep", "waste", "news1", "news2", "news3", "qr",
                                       "clock", "sun", "break", "stocks", "etfs", "joke", "nina", "ttt", "quote", "promi", "photo", "wx",
                                       "hist", "air"};
const char *const PAGE_NAME[P_COUNT] = {"DSL-Leitung", "Internet", "Regen", "Abfahrten",
                                        "Müllabfuhr", "Nachricht 1", "Nachricht 2", "Nachricht 3", "QR-Code für Einstellungen",
                                        "Uhrzeit und Datum", "Sonne", "Eilmeldung", "Aktien", "ETFs", "Witz des Tages", "Warnung (NINA)",
                                        "Tic-Tac-Toe", "Zitat des Tages", "Geburtstag", "Bilderrahmen", "Wetter (Übersicht)",
                                        "Heute vor 25 / 50 / 100 Jahren", "Luftqualität"};
const uint8_t DEFAULT_ORDER[P_COUNT] = {P_NINA, P_BREAK, P_CLOCK, P_DSL, P_NET, P_WX, P_RAIN, P_AIR, P_SUN, P_DEP, P_WASTE,
                                        P_NEWS1, P_NEWS2, P_NEWS3, P_STOCKS, P_ETFS, P_JOKE, P_QUOTE, P_PROMI, P_HIST, P_TTT, P_PHOTO, P_QR};
// the shares and ETFs on the pages "Aktien" and "ETFs" (Yahoo Finance symbols, Xetra listings in euros), changeable in the web interface
const int LIST_N = 6;
const char *const LIST_SYM[LIST_N] = {"NVD.DE", "APC.DE", "MSF.DE", "EUNL.DE", "VWCE.DE", "SXR8.DE"};
const char *const LIST_NAME[LIST_N] = {"NVIDIA", "Apple", "Microsoft", "MSCI World", "All-World", "S&P 500"};
const int WASTE_N = 3;
const char *const WASTE_TYPE[WASTE_N] = {"grey", "wertstoff", "blue"};  // AWB Köln bin types
const char *const WASTE_NAME[WASTE_N] = {"Restmüll", "Gelbe Tonne", "Altpapier"};
const char *const WDAY[7] = {"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"};
const char *const WDAY_LONG[7] = {"Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag"};
const char *const MONTH[12] = {"Januar", "Februar", "März", "April", "Mai", "Juni", "Juli", "August", "September", "Oktober", "November", "Dezember"};

// voices offered by the JADE speech service (jade_tts.py)
const char *const VOICE_ID[] = {"de-DE-TanjaNeural", "en-US-AvaMultilingualNeural", "en-US-EmmaMultilingualNeural", "de-AT-IngridNeural",
                                "de-CH-LeniNeural"};
const char *const VOICE_NAME[] = {"Tanja", "Ava (mehrsprachig)", "Emma (mehrsprachig)", "Ingrid (Österreich)", "Leni (Schweiz)"};
const int VOICE_N = 5;

// ---------------- colours and fonts (iOS weather style: blue gradient) ----------------
// C_TOP/C_BOT: the background gradient from top to bottom (bgAt(y)), C_INK: dark text on light badges and the photo backdrop,
// C_SEC/C_TXT: secondary text, C_TER: inactive marks, C_CELL: tiles, C_CELL2: lines and the button,
// C_BLUE: filled accents (button while speaking, progress), C_SKY: accents drawn on the gradient (rain, X, waves)
const uint32_t C_TOP = 0x122C5C, C_BOT = 0x264A84, C_INK = 0x000000, C_LBL = 0xFFFFFF, C_SEC = 0xBED2F0, C_TXT = 0xD2E1F5,
               C_TER = 0x5C7EB4, C_CELL = 0x34598F, C_CELL2 = 0x46699E, C_BLUE = 0x0A84FF, C_SKY = 0x78BEFF, C_GREEN = 0x30D158,
               C_RED = 0xFF453A, C_YELLOW = 0xFFD60A, C_ORANGE = 0xFF9F0A, C_CLOUD = 0xD1D1D6, C_MOON = 0xE5E5EA;
static const lgfx::U8g2font fR11(u8g2_font_fur11_tf), fR14(u8g2_font_fur14_tf), fR17(u8g2_font_fur17_tf), fR20(u8g2_font_fur20_tf),
    fB11(u8g2_font_fub11_tf), fB14(u8g2_font_fub14_tf), fB17(u8g2_font_fub17_tf), fB20(u8g2_font_fub20_tf), fB25(u8g2_font_fub25_tf),
    fB30(u8g2_font_fub30_tf), fB35(u8g2_font_fub35_tf), fB42(u8g2_font_fub42_tf), fN49(u8g2_font_fub49_tn),
    fClock(u8g2_font_logisoso78_tn);

// ---------------- configuration ----------------
struct Config {
  bool pages[P_COUNT];
  uint8_t order[P_COUNT];
  uint8_t secs[P_COUNT];             // display time per page in seconds, 2..60
  uint8_t contrast = 200;            // backlight 0..255
  String place = "Köln";
  float lat = 50.941, lon = 6.958;   // Köln, city centre (change in the web interface)
  String router = "";                // empty = default gateway (FRITZ!Box)
  Stop stops[MAX_STOPS];
  uint8_t nStops = 0;
  bool night = true;
  uint8_t nightFrom = 22, nightTo = 6, nightBr = 10;
  bool nightOff = false;
  String depTitle = "";
  String wStreet = "", wNo = "", wAdd = "", wLabel = "";
  String tts = "";                   // JADE speech service, e.g. http://raspberrypi.local:8765
  String voice = "de-DE-TanjaNeural";
  uint8_t vol = 70;                  // 0..100
  uint8_t rate = 115;                // speech tempo of the Google voice in percent, 100..150
  bool autoRead = false;             // read every page aloud when it appears
  bool fallback = true;              // Google voice from the internet when the speech service is unreachable
  bool sby = true;                   // standby: display off after the pages were shown cfg.cycles times
  uint8_t sens = 7;                  // microphone wake-up sensitivity 0 (off, touch only) .. 10
  uint8_t cycles = 1;                // runs through all pages before standby, 1..10
  bool alarm = true;                 // rising warning tone for breaking news (never at night)
  bool alertRead = true;             // read breaking news and NINA warnings aloud after the tone
  uint8_t orient = 0;                // 0 landscape, 1 landscape turned, 2 portrait, 3 portrait turned
  bool analog = false;               // page "Uhrzeit und Datum": station clock instead of digits
  uint8_t alarmVol = 1;              // loudness of warning tone and siren: 0 quiet, 1 medium, 2 loud
  String sym[LIST_N], symName[LIST_N];  // shares (0..2) and ETFs (3..5)
  String ninaArs = "053150000000";   // official regional key of the district (Köln)
  String ninaName = "Köln";
  bool ninaAlarm = true;             // siren for new warnings (at night only for severe dangers)
  bool ninaDwd = false;              // include severe weather warnings of the DWD
  uint8_t walk = 5, buf = 1;         // Abfahrten: minutes on foot to the stop and spare minutes
  String aqPlace = "Köln";           // Luftqualität: place name and coordinates (own setting, independent of the weather)
  float aqLat = 50.94, aqLon = 6.96;
  bool aqLed = false;                // rear LED shows the colour of the air quality index
} cfg;

void stopsFromJson(JsonArrayConst a) {
  cfg.nStops = 0;
  for (JsonObjectConst o : a) {
    if (cfg.nStops >= MAX_STOPS) break;
    String id = o["id"] | "";
    if (!id.length() || id.length() > 80) continue;
    Stop &s = cfg.stops[cfg.nStops++];
    s.id = id;
    s.line = String(o["line"] | "").substring(0, 6);
    s.name = String(o["name"] | "").substring(0, 32);
    s.to = String(o["to"] | "").substring(0, 60);
  }
}

void stopsToJson(JsonArray a) {
  for (int i = 0; i < cfg.nStops; i++) {
    JsonObject o = a.add<JsonObject>();
    o["id"] = cfg.stops[i].id; o["line"] = cfg.stops[i].line; o["name"] = cfg.stops[i].name; o["to"] = cfg.stops[i].to;
  }
}

int pageByKey(const String &k) {
  for (int i = 0; i < P_COUNT; i++) if (k == PAGE_KEY[i]) return i;
  return -1;
}

// "clock,dsl,..." -> cfg.order; unknown keys are ignored, pages missing from the list keep their default place
void setOrder(const String &keys) {
  uint8_t out[P_COUNT];
  bool used[P_COUNT] = {};
  int n = 0;
  for (int a = 0; a < (int)keys.length();) {
    int b = keys.indexOf(',', a);
    if (b < 0) b = keys.length();
    String k = keys.substring(a, b);
    k.trim();
    int p = pageByKey(k);
    if (p >= 0 && !used[p]) { out[n++] = p; used[p] = true; }
    a = b + 1;
  }
  for (int i = 0; i < P_COUNT; i++) {
    int p = DEFAULT_ORDER[i];
    if (used[p]) continue;
    int at = 0;
    if (i > 0)
      for (int j = 0; j < n; j++) if (out[j] == DEFAULT_ORDER[i - 1]) at = j + 1;
    for (int j = n; j > at; j--) out[j] = out[j - 1];
    out[at] = p; n++; used[p] = true;
  }
  memcpy(cfg.order, out, sizeof out);
}

void loadConfig() {
  for (int i = 0; i < P_COUNT; i++) { cfg.secs[i] = 7; cfg.pages[i] = true; cfg.order[i] = DEFAULT_ORDER[i]; }
  cfg.secs[P_WX] = 12;  // more to read than on the other pages
  cfg.secs[P_HIST] = 8;  // per period (25, 50, 100 years); long texts get more time
  for (int i = 0; i < LIST_N; i++) { cfg.sym[i] = LIST_SYM[i]; cfg.symName[i] = LIST_NAME[i]; }
  prefs.begin("jade", true);
  String s = prefs.getString("cfg", "");
  prefs.end();
  JsonDocument d;
  if (!s.length() || deserializeJson(d, s)) return;
  for (int i = 0; i < P_COUNT; i++) cfg.pages[i] = d["pages"][PAGE_KEY[i]] | true;
  for (int i = 0; i < P_COUNT; i++) cfg.secs[i] = constrain((int)(d["secs"][PAGE_KEY[i]] | (int)cfg.secs[i]), 2, 60);
  if (d["order"].is<JsonArray>()) {
    String keys;
    for (JsonVariantConst k : d["order"].as<JsonArrayConst>()) keys += String(k.as<const char *>()) + ",";
    setOrder(keys);
  }
  cfg.contrast = d["contrast"] | cfg.contrast;
  cfg.place = d["place"] | cfg.place.c_str();
  cfg.lat = d["lat"] | cfg.lat;
  cfg.lon = d["lon"] | cfg.lon;
  cfg.router = d["router"] | cfg.router.c_str();
  stopsFromJson(d["stops"]);
  cfg.night = d["night"] | cfg.night;
  cfg.nightFrom = (d["nightFrom"] | (int)cfg.nightFrom) % 24;
  cfg.nightTo = (d["nightTo"] | (int)cfg.nightTo) % 24;
  cfg.nightBr = d["nightBr"] | cfg.nightBr;
  cfg.nightOff = d["nightOff"] | cfg.nightOff;
  cfg.depTitle = d["depTitle"] | "";
  cfg.wStreet = d["wStreet"] | ""; cfg.wNo = d["wNo"] | ""; cfg.wAdd = d["wAdd"] | ""; cfg.wLabel = d["wLabel"] | "";
  cfg.tts = d["tts"] | "";
  cfg.voice = d["voice"] | cfg.voice.c_str();
  cfg.vol = d["vol"] | cfg.vol;
  cfg.autoRead = d["autoRead"] | false;
  cfg.fallback = d["fallback"] | cfg.fallback;
  cfg.sby = d["sby"] | cfg.sby;
  cfg.sens = min(10, (int)(d["sens"] | (int)cfg.sens));
  cfg.cycles = constrain((int)(d["cycles"] | (int)cfg.cycles), 1, 10);
  cfg.alarm = d["alarm"] | cfg.alarm;
  cfg.alertRead = d["alertRead"] | cfg.alertRead;
  cfg.alarmVol = min(2, (int)(d["alarmVol"] | (int)cfg.alarmVol));
  cfg.orient = min(3, (int)(d["orient"] | (int)cfg.orient));
  cfg.analog = d["analog"] | cfg.analog;
  cfg.rate = constrain((int)(d["rate"] | (int)cfg.rate), 100, 150);
  for (int i = 0; i < LIST_N && i < (int)d["qs"].size(); i++) {
    String sy = d["qs"][i]["s"] | "";
    if (sy.length()) { cfg.sym[i] = sy; cfg.symName[i] = d["qs"][i]["n"] | sy.c_str(); }
  }
  cfg.ninaArs = d["ninaArs"] | cfg.ninaArs.c_str();
  cfg.ninaName = d["ninaName"] | cfg.ninaName.c_str();
  cfg.ninaAlarm = d["ninaAlarm"] | cfg.ninaAlarm;
  cfg.ninaDwd = d["ninaDwd"] | cfg.ninaDwd;
  cfg.walk = min(60, (int)(d["walk"] | (int)cfg.walk));
  cfg.buf = min(30, (int)(d["buf"] | (int)cfg.buf));
  cfg.aqPlace = d["aqPlace"] | cfg.aqPlace.c_str();
  cfg.aqLat = d["aqLat"] | cfg.aqLat;
  cfg.aqLon = d["aqLon"] | cfg.aqLon;
  cfg.aqLed = d["aqLed"] | cfg.aqLed;
}

void saveConfig() {
  JsonDocument d;
  for (int i = 0; i < P_COUNT; i++) d["pages"][PAGE_KEY[i]] = cfg.pages[i];
  for (int i = 0; i < P_COUNT; i++) d["secs"][PAGE_KEY[i]] = cfg.secs[i];
  for (int i = 0; i < P_COUNT; i++) d["order"].add(PAGE_KEY[cfg.order[i]]);
  d["contrast"] = cfg.contrast;
  d["place"] = cfg.place; d["lat"] = cfg.lat; d["lon"] = cfg.lon; d["router"] = cfg.router;
  stopsToJson(d["stops"].to<JsonArray>());
  d["night"] = cfg.night; d["nightFrom"] = cfg.nightFrom; d["nightTo"] = cfg.nightTo;
  d["nightBr"] = cfg.nightBr; d["nightOff"] = cfg.nightOff;
  d["depTitle"] = cfg.depTitle;
  d["wStreet"] = cfg.wStreet; d["wNo"] = cfg.wNo; d["wAdd"] = cfg.wAdd; d["wLabel"] = cfg.wLabel;
  d["tts"] = cfg.tts; d["voice"] = cfg.voice; d["vol"] = cfg.vol; d["autoRead"] = cfg.autoRead; d["fallback"] = cfg.fallback;
  d["sby"] = cfg.sby; d["sens"] = cfg.sens; d["cycles"] = cfg.cycles; d["alarm"] = cfg.alarm; d["alertRead"] = cfg.alertRead; d["rate"] = cfg.rate; d["alarmVol"] = cfg.alarmVol; d["orient"] = cfg.orient; d["analog"] = cfg.analog;
  for (int i = 0; i < LIST_N; i++) { d["qs"][i]["s"] = cfg.sym[i]; d["qs"][i]["n"] = cfg.symName[i]; }
  d["ninaArs"] = cfg.ninaArs; d["ninaName"] = cfg.ninaName; d["ninaAlarm"] = cfg.ninaAlarm; d["ninaDwd"] = cfg.ninaDwd;
  d["walk"] = cfg.walk; d["buf"] = cfg.buf;
  d["aqPlace"] = cfg.aqPlace; d["aqLat"] = cfg.aqLat; d["aqLon"] = cfg.aqLon; d["aqLed"] = cfg.aqLed;
  String s;
  serializeJson(d, s);
  prefs.begin("jade", false);
  prefs.putString("cfg", s);
  prefs.end();
}

// ---------------- data (written by the fetch task, read by the UI; guarded by mtx) ----------------
DslData dsl;
WxData wx;
Quote quotes[LIST_N];  // the shares and ETFs of the lists, same index as cfg.sym
Departures deps[MAX_STOPS];
WasteData waste;
NetData net;
NewsData news;
BreakData brk;
bool sdOk = false, sd4bit = false;  // microSD card mounted, with 4 data lines
const char *PHOTO_DIR = "/Photos";  // Bilderrahmen: the JPEGs in this folder of the card, in name order
std::vector<String> photos;
int photoShow = 0;                  // photo shown, moves on each time the page appears
Shuffle photoMix;                   // random order, every photo once per round; kept in the flash
uint32_t photosVer = 0;             // changes whenever the list changes (for the picture cache)
uint32_t memBlockMin = UINT32_MAX;  // smallest "largest free block" since the start (for /api/state)
NinaData nina;
HistData hist;
AirData air;
volatile unsigned long nextHist = 6000, nextAir = 2000;
struct TttGame {
  bool on = false;
  int8_t b[9] = {};                 // 0 free, 1 you, 2 JADE
  int8_t turn = 1, result = 0, line = -1;  // result: 0 running, 1 you won, 2 JADE won, 3 draw
  bool youFirst = true, overlay = false;  // overlay: the result panel is shown
  unsigned long lastAt = 0, cpuAt = 0, endAt = 0;
  String msg, think;
  uint16_t won = 0, lost = 0, drawn = 0;
} ttt;
volatile bool ninaAlert = false;
unsigned long ninaTestAt = 0;  // a new NINA warning has arrived: show it, sound the siren
volatile bool brkAlert = false;  // a new breaking news item has arrived: show it, sound the tone
int detailPage = -1;             // news page whose detail view (teaser text) is open
volatile unsigned long nextBreak = 5000, nextNet = 0, nextNews = 0, nextDsl = 0, nextWx = 0, nextWaste = 0, nextQuote[LIST_N] = {}, nextDep[MAX_STOPS] = {0, 0, 0},
                       nextNina = 3000;

bool clockValid() { return time(nullptr) > 1700000000; }
String hhmm(time_t t) { char b[6]; strftime(b, sizeof b, "%H:%M", localtime(&t)); return b; }

long xmlLong(const String &s, const char *tag) {
  String open = String("<") + tag + ">";
  int i = s.indexOf(open);
  return i < 0 ? -1 : s.substring(i + open.length()).toInt();
}

String urlEncode(const String &s) {
  String o;
  for (char ch : s) {
    if (isalnum((unsigned char)ch) || strchr("-_.~:", ch)) o += ch;
    else { char b[4]; snprintf(b, sizeof b, "%%%02X", (uint8_t)ch); o += b; }
  }
  return o;
}

String routerHost() { Lock l; return cfg.router.length() ? cfg.router : WiFi.gatewayIP().toString(); }

// FRITZ!Box UPnP (IGD) call without login. Returns the response body, or "" with err set.
String soap(const char *control, const char *service, const char *action, String &err) {
  WiFiClient c;
  HTTPClient h;
  h.setTimeout(5000);
  if (!h.begin(c, "http://" + routerHost() + ":49000/igdupnp/control/" + control)) { err = "Adresse ungültig"; return ""; }
  h.addHeader("Content-Type", "text/xml; charset=\"utf-8\"");
  h.addHeader("SoapAction", String(service) + "#" + action);
  int code = h.POST(String("<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                           "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:") +
                    action + " xmlns:u=\"" + service + "\"/></s:Body></s:Envelope>");
  if (code != 200) { err = "HTTP " + String(code); h.end(); return ""; }
  String r = h.getString();
  h.end();
  return r;
}

// Latency: time of a TCP handshake to Cloudflare's 1.1.1.1 (one round trip, WLAN included); best of three.
int measureLatency() {
  int best = -1;
  for (int k = 0; k < 3; k++) {
    WiFiClient c;
    unsigned long t0 = micros();
    if (c.connect(IPAddress(1, 1, 1, 1), 80, 1500)) {
      int ms = (micros() - t0 + 500) / 1000;
      if (best < 0 || ms < best) best = ms;
    }
    c.stop();
    delay(5);
  }
  return best;
}

bool fetchNet() {
  int ms = measureLatency();
  String err, r = soap("WANIPConn1", "urn:schemas-upnp-org:service:WANIPConnection:1", "GetStatusInfo", err);
  Lock l;
  net.ms = ms;
  if (ms >= 0) {
    if (net.n == 40) { memmove(net.hist, net.hist + 1, 39 * sizeof net.hist[0]); net.n--; }
    net.hist[net.n++] = ms;
  }
  if (!r.length()) { net.err = err; net.has = ms >= 0; if (net.has) net.okMs = millis(); return false; }
  bool online = r.indexOf("<NewConnectionStatus>Connected<") >= 0;
  long up = xmlLong(r, "NewUptime");
  time_t now = clockValid() ? time(nullptr) : 0;
  if (now) {
    if (online && up >= 0) {
      time_t since = now - up;
      if (!net.online) { net.lastOut = net.since; net.lastOutSecs = since - net.since; }
      else if (net.since && since > net.since + 120) { net.lastOut = since; net.lastOutSecs = -1; }
      net.since = since;
    } else if (!online && net.online) net.since = now;
  }
  net.online = online;
  net.has = true; net.okMs = millis(); net.err = "";
  return true;
}

// The fonts cover Latin-1 only
void typographyToLatin1(String &t) {
  const char *const from[] = {"„", "“", "”", "‚", "‘", "’", "–", "—", "…", "\xC2\xA0", "&quot;", "&amp;", "&apos;", "&#39;", "&lt;", "&gt;"};
  const char *const to[] = {"\"", "\"", "\"", "'", "'", "'", "-", "-", "...", " ", "\"", "&", "'", "'", "<", ">"};
  for (unsigned k = 0; k < sizeof from / sizeof from[0]; k++) t.replace(from[k], to[k]);
  t.trim();
}

// After typographyToLatin1, for texts from anywhere (Wikipedia names: Dvořák, Ceaușescu, Łódź): letters of Latin
// Extended-A lose their accent, a few signs are spelled out, everything else outside Latin-1 is left out. Umlauts,
// ß, é etc. are Latin-1 and stay as they are (UTF-8, which LovyanGFX decodes for the U8g2 fonts).
void fontSafe(String &t) {
  static const char EXT_A[] = "AaAaAaCcCcCcCcDd" "DdEeEeEeEeEeGgGg" "GgGgHhHhIiIiIiIi" "IiJjJjKkkLlLlLlL"
                              "lLlNnNnNnnNnOoOo" "OoOoRrRrRrSsSsSs" "SsTtTtTtUuUuUuUu" "UuUuWwYyYZzZzZzs";  // U+0100..U+017F
  String o;
  o.reserve(t.length());
  const char *s = t.c_str();
  unsigned n = t.length();
  for (unsigned i = 0; i < n;) {
    uint8_t c = s[i];
    unsigned len = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
    if (!len || i + len > n) { i++; continue; }  // broken UTF-8
    uint32_t cp = len == 1 ? c : len == 2 ? (c & 0x1F) : len == 3 ? (c & 0x0F) : (c & 0x07);
    for (unsigned k = 1; k < len; k++) cp = cp << 6 | (s[i + k] & 0x3F);
    if (cp < 0x20 || cp == 0x7F) o += ' ';                              // line breaks, tabs
    else if (cp == 0xAD) {}                                             // soft hyphen
    else if (cp == 0xB5) o += 'u';                                      // micro sign: the only Latin-1 letter the fonts lack
    else if (cp < 0x100) o.concat(s + i, len);                          // ASCII and Latin-1: in the fonts
    else if (cp < 0x180) o += EXT_A[cp - 0x100];
    else if (cp >= 0x218 && cp <= 0x21B) o += "SsTt"[cp - 0x218];      // Romanian Ș ș Ț ț
    else if ((cp >= 0x2010 && cp <= 0x2015) || cp == 0x2212) o += '-';  // dashes, minus
    else if ((cp >= 0x2000 && cp <= 0x200A) || cp == 0x202F) o += ' ';  // thin and other spaces
    else if (cp == 0x2018 || cp == 0x2019 || cp == 0x201A || cp == 0x2032 || cp == 0x02BB || cp == 0x02BC) o += '\'';
    else if (cp == 0x201C || cp == 0x201D || cp == 0x201E || cp == 0x2033) o += '"';
    else if (cp == 0x2026) o += "...";
    else if (cp == 0x20AC) o += "Euro";
    i += len;
  }
  while (o.indexOf("  ") >= 0) o.replace("  ", " ");
  o.trim();
  t = o;
}

template <class T> bool fail(T &d, const String &err) { Lock l; d.err = err; return false; }

// Reads a stream in blocks for ArduinoJson (which asks for one byte at a time: slow on TLS and on the card). Used for
// every JSON download.
// Waits for data itself: on the TLS client readBytes() gives up at once when nothing has arrived yet (read() returns -1),
// which would look like the end of the answer in the middle of a large download.
struct BlockReader {
  Stream &s;
  uint8_t b[1024];
  int n = 0, i = 0;
  unsigned long timeoutMs;
  explicit BlockReader(Stream &st, unsigned long to = 15000) : s(st), timeoutMs(to) {}
  int read() {
    if (i >= n) {
      i = n = 0;
      for (unsigned long t0 = millis(); n <= 0;) {
        int a = s.available();
        if (a > 0) n = s.readBytes(b, min(a, (int)sizeof b));  // only what is there: no waiting inside
        if (n <= 0) {
          n = 0;
          if (millis() - t0 > timeoutMs) return -1;  // nothing more: end of the stream
          delay(2);
        }
      }
    }
    return b[i++];
  }
  size_t readBytes(char *dst, size_t len) {
    size_t k = 0;
    for (int c; k < len && (c = read()) >= 0;) dst[k++] = (char)c;
    return k;
  }
};

bool fetchNews() {
  WiFiClientSecure c;
  c.setInsecure();  // public, read-only data
  HTTPClient h;
  h.useHTTP10(true);
  h.setTimeout(10000);
  h.setUserAgent("JADE/2 (+https://github.com/AndiCologne/JADE)");
  if (!h.begin(c, NEWS_URL)) return fail(news, "Adresse ungültig");
  int code = h.GET();
  if (code != 200) { h.end(); return fail(news, "HTTP " + String(code)); }
  auto *st = h.getStreamPtr();
  String title[NEWS_N], tm[NEWS_N], text[NEWS_N], tag, buf;
  int n = 0, capture = 0;  // 1 = title, 2 = pubDate, 3 = description (teaser)
  bool inItem = false, inTag = false;
  unsigned long deadline = millis() + 15000;
  uint8_t b[256];
  while (n < NEWS_N && (long)(millis() - deadline) < 0 && (st->connected() || st->available())) {
    int len = st->available();
    if (len <= 0) { delay(2); continue; }
    len = st->read(b, min(len, (int)sizeof b));
    for (int i = 0; i < len && n < NEWS_N; i++) {
      char ch = b[i];
      if (inTag) {
        if (ch == '>') {
          inTag = false;
          if (tag == "item") inItem = true;
          else if (tag == "/item") { if (inItem && title[n].length()) n++; inItem = false; }
          else if (inItem && tag == "title") { capture = 1; buf = ""; }
          else if (inItem && tag == "pubDate") { capture = 2; buf = ""; }
          else if (inItem && tag == "description") { capture = 3; buf = ""; }
          else if (tag == "/description" && capture == 3) { text[n] = buf; capture = 0; }
          else if (tag == "/title" && capture == 1) { title[n] = buf; capture = 0; }
          else if (tag == "/pubDate" && capture == 2) { int k = buf.indexOf(':'); if (k >= 2) tm[n] = buf.substring(k - 2, k + 3); capture = 0; }
        } else if (tag.length() < 12) tag += ch;
      } else if (ch == '<') { inTag = true; tag = ""; }
      else if (capture && buf.length() < (capture == 3 ? 900u : 300u)) buf += ch;
    }
  }
  h.end();
  if (n == 0) return fail(news, "Keine Meldungen");
  Lock l;
  for (int k = 0; k < n; k++) {
    typographyToLatin1(title[k]); typographyToLatin1(text[k]);
    int von = text[k].lastIndexOf(". Von ");  // the author ("Von M. Behrendt.") is left out
    if (von > 0 && text[k].length() - von < 50) text[k] = text[k].substring(0, von + 1);
    news.title[k] = title[k]; news.time[k] = tm[k]; news.text[k] = text[k];
  }
  news.n = n; news.has = true; news.okMs = millis(); news.err = "";
  return true;
}

String firstStr(JsonVariantConst o, std::initializer_list<const char *> keys) {
  for (const char *k : keys) { const char *v = o[k].as<const char *>(); if (v && *v) return v; }
  return "";
}

// The fields of the "breakingNews" entries are not documented. So the item marked breakingNews in the homepage feed
// is preferred (documented fields); the entry itself is the fallback.
bool fetchBreakingDetails(String &id, String &title, String &text, String &tm) {
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.useHTTP10(true);
  h.setTimeout(15000);
  h.setUserAgent("JADE/2 (+https://github.com/AndiCologne/JADE)");
  if (!h.begin(c, HOME_URL)) return false;
  if (h.GET() != 200) { h.end(); return false; }
  JsonDocument filter;
  JsonObject f = filter["news"].add<JsonObject>();
  for (const char *k : {"sophoraId", "title", "firstSentence", "date", "breakingNews"}) f[k] = true;
  JsonDocument d;
  BlockReader br(h.getStream());
  DeserializationError e = deserializeJson(d, br, DeserializationOption::Filter(filter));
  h.end();
  if (e) return false;
  for (JsonObjectConst o : d["news"].as<JsonArrayConst>()) {
    if (!(o["breakingNews"] | false)) continue;
    id = firstStr(o, {"sophoraId"}); title = firstStr(o, {"title"}); text = firstStr(o, {"firstSentence"});
    String dt = firstStr(o, {"date"});
    tm = dt.length() >= 16 ? dt.substring(11, 16) : "";
    return title.length() > 0;
  }
  return false;
}

// The breaking news entry links its own small details file (about 3 KB): title, time, first sentence and the text paragraphs.
bool fetchBreakingFromDetails(const String &url, String &title, String &text, String &tm) {
  if (!url.startsWith("https://www.tagesschau.de/")) return false;
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.useHTTP10(true);
  h.setTimeout(10000);
  h.setUserAgent("JADE/2 (+https://github.com/AndiCologne/JADE)");
  if (!h.begin(c, url)) return false;
  if (h.GET() != 200) { h.end(); return false; }
  JsonDocument filter;
  for (const char *k : {"title", "date", "firstSentence"}) filter[k] = true;
  filter["content"][0]["type"] = true; filter["content"][0]["value"] = true;
  JsonDocument d;
  BlockReader br(h.getStream());
  DeserializationError e = deserializeJson(d, br, DeserializationOption::Filter(filter));
  h.end();
  if (e) return false;
  title = firstStr(d.as<JsonVariantConst>(), {"title"});
  String dt = firstStr(d.as<JsonVariantConst>(), {"date"});
  tm = dt.length() >= 16 ? dt.substring(11, 16) : "";
  text = "";
  for (JsonObjectConst o : d["content"].as<JsonArrayConst>()) {
    if (strcmp(o["type"] | "", "text")) continue;
    String t = stripHtml(o["value"] | "");
    t.trim();
    if (!t.length()) continue;
    if (text.length() + t.length() > 1500) break;
    text += (text.length() ? " " : "") + t;
  }
  if (!text.length()) text = firstStr(d.as<JsonVariantConst>(), {"firstSentence"});
  return title.length() > 0;
}

bool fetchBreaking() {
  static String lastKey;  // the raw list, so the homepage is only read once per breaking news item
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.useHTTP10(true);
  h.setTimeout(10000);
  h.setUserAgent("JADE/2 (+https://github.com/AndiCologne/JADE)");
  if (!h.begin(c, BREAK_URL)) return fail(brk, "Adresse ungültig");
  int code = h.GET();
  if (code != 200) { h.end(); return fail(brk, "HTTP " + String(code)); }
  JsonDocument filter;
  filter["breakingNews"] = true;
  JsonDocument d;
  BlockReader br(h.getStream());
  DeserializationError e = deserializeJson(d, br, DeserializationOption::Filter(filter));
  h.end();
  if (e) return fail(brk, "Antwort unlesbar");
  JsonArrayConst list = d["breakingNews"].as<JsonArrayConst>();
  if (list.isNull() || list.size() == 0) {
    Lock l;
    if (!brk.test) brk.active = false;
    lastKey = "";
    brk.has = true; brk.okMs = millis(); brk.err = "";
    return true;
  }
  String key;
  serializeJson(list, key);
  if (key == lastKey) { Lock l; brk.has = true; brk.okMs = millis(); brk.err = ""; return true; }
  JsonVariantConst first = list[0];
  String id, title, text, tm, details;
  if (first.is<const char *>()) id = first.as<const char *>();
  else {
    // the id stays the same whether the text could be loaded or not, so a later retry does not sound the tone again
    id = firstStr(first, {"externalId", "sophoraId", "id", "shareURL", "url"});
    details = firstStr(first, {"details"});
    title = firstStr(first, {"title", "headline", "topline", "text"});
    text = firstStr(first, {"firstSentence", "shorttext", "teaser", "description"});
    String dt = firstStr(first, {"date", "timestamp", "time"});
    if (dt.length() >= 16) tm = dt.substring(11, 16);
  }
  String ht, hx, htm, hid;
  if (fetchBreakingFromDetails(details, ht, hx, htm) || fetchBreakingDetails(hid, ht, hx, htm)) {
    title = ht; text = hx;
    if (htm.length()) tm = htm;
  }
  bool complete = title.length() > 0;
  if (!complete) { title = "Eilmeldung"; text = "Der Text wird geladen ..."; }
  if (!id.length()) id = details.length() ? details : title;
  typographyToLatin1(title); typographyToLatin1(text);
  if (complete) lastKey = key;  // otherwise try again at the next check (in 2 minutes)
  Preferences pr;  // remember which item was announced, so a restart does not sound the tone again
  pr.begin("jade", false);
  bool isNew = pr.getString("brk", "") != id;
  if (isNew) pr.putString("brk", id);
  pr.end();
  Lock l;
  if (!brk.active || brk.id != id) brk.since = millis();
  brk.id = id; brk.title = title; brk.text = text; brk.time = tm.length() ? tm : (clockValid() ? hhmm(time(nullptr)) : String(""));
  brk.active = true; brk.test = false;
  brk.has = true; brk.okMs = millis(); brk.err = "";
  if (isNew) brkAlert = true;
  return true;
}

// ---- NINA warnings ----
String stripHtml(const String &t) {  // <br/> and other tags become spaces
  String o;
  bool tag = false;
  for (char ch : t) {
    if (ch == '<') { tag = true; o += ' '; }
    else if (ch == '>') tag = false;
    else if (!tag) o += (ch == '\n' || ch == '\r' || ch == '\t') ? ' ' : ch;
  }
  while (o.indexOf("  ") >= 0) o.replace("  ", " ");
  o.replace(" .", ".");
  typographyToLatin1(o);
  return o;
}

int sevRank(const String &s) { return s == "Extreme" ? 4 : s == "Severe" ? 3 : s == "Moderate" ? 2 : s == "Minor" ? 1 : 0; }

String ninaProvider(const String &p) {
  if (p == "MOWAS") return "MoWaS";
  if (p == "POLICE") return "Polizei";
  if (p == "LHP") return "Hochwasser";
  return p;  // KATWARN, BIWAPP, DWD
}

bool ninaGet(const String &url, JsonDocument &d, JsonDocument &filter, int &code) {
  WiFiClientSecure c;
  c.setInsecure();  // public, read-only data
  HTTPClient h;
  h.useHTTP10(true);
  h.setTimeout(10000);
  h.setUserAgent("JADE/2 (+https://github.com/AndiCologne/JADE)");
  code = -1;
  if (!h.begin(c, url)) return false;
  code = h.GET();
  if (code != 200) { h.end(); return false; }
  BlockReader br(h.getStream());
  DeserializationError e = deserializeJson(d, br, DeserializationOption::Filter(filter));
  h.end();
  return !e;
}

bool fetchNina() {
  String ars;
  bool dwd;
  { Lock l; ars = cfg.ninaArs; dwd = cfg.ninaDwd; }
  if (ars.length() != 12) return fail(nina, "Keine Region");
  JsonDocument f, d;
  f[0]["id"] = true; f[0]["sent"] = true; f[0]["payload"]["version"] = true;
  for (const char *k : {"headline", "provider", "severity", "msgType"}) f[0]["payload"]["data"][k] = true;
  int code;
  if (!ninaGet(String(NINA_URL) + "dashboard/" + ars + ".json", d, f, code))
    return fail(nina, code == 200 ? String("Antwort unlesbar") : "HTTP " + String(code));
  // the most severe current warning (newest first among equals); all-clear messages and minor weather warnings are left out
  JsonObjectConst best;
  int bestRank = -1, n = 0;
  String bestSent;
  for (JsonObjectConst w : d.as<JsonArrayConst>()) {
    JsonObjectConst dt = w["payload"]["data"];
    String prov = dt["provider"] | "", sev = dt["severity"] | "", type = dt["msgType"] | "";
    if (type == "Cancel") continue;
    if (prov == "DWD" && (!dwd || sevRank(sev) < 3)) continue;
    n++;
    int r = sevRank(sev);
    String sent = w["sent"] | "";
    if (r > bestRank || (r == bestRank && sent > bestSent)) { best = w; bestRank = r; bestSent = sent; }
  }
  if (!n) {
    Lock l;
    if (!nina.test) { nina.active = false; nina.n = 0; nina.key = ""; }
    nina.has = true; nina.okMs = millis(); nina.err = "";
    return true;
  }
  String id = best["id"] | "", key = id + "/" + String(best["payload"]["version"] | 0);
  JsonObjectConst bd = best["payload"]["data"];
  String head = bd["headline"] | "Warnung", sev = bd["severity"] | "", prov = bd["provider"] | "";
  String tm;
  if (bestSent.length() >= 16) {  // "2026-11-27T14:11:49+01:00", local time: clock time today, the date otherwise
    long day = daysFromCivil(bestSent.substring(0, 4).toInt(), bestSent.substring(5, 7).toInt(), bestSent.substring(8, 10).toInt());
    tm = clockValid() && day == today() ? bestSent.substring(11, 16)
                                        : String(bestSent.substring(8, 10).toInt()) + "." + bestSent.substring(5, 7).toInt() + ".";
  }
  String text, oldKey;
  { Lock l; oldKey = nina.key; text = nina.text; }
  if (key != oldKey) {  // details (description, what to do) only when the warning is new or was updated
    JsonDocument f2, d2;
    f2["info"][0]["description"] = true; f2["info"][0]["instruction"] = true;
    text = "";
    if (ninaGet(String(NINA_URL) + "warnings/" + urlEncode(id) + ".json", d2, f2, code)) {
      String desc = stripHtml(d2["info"][0]["description"] | ""), ins = stripHtml(d2["info"][0]["instruction"] | "");
      text = desc;
      if (ins.length()) text += (text.length() ? " " : "") + ins;
      if (text.length() > 1200) text = text.substring(0, 1200);
    }
  }
  typographyToLatin1(head);
  Preferences pr;  // remember which warning was announced, so a restart does not sound the siren again
  pr.begin("jade", false);
  bool isNew = pr.getString("nina", "") != id;
  if (isNew) pr.putString("nina", id);
  pr.end();
  Lock l;
  nina.id = id; nina.key = key; nina.head = head; nina.text = text; nina.sev = sev; nina.provider = ninaProvider(prov); nina.time = tm;
  nina.n = n; nina.active = true; nina.test = false;
  nina.has = true; nina.okMs = millis(); nina.err = "";
  if (isNew) ninaAlert = true;
  return true;
}

bool fetchDsl() {
  String err, r = soap("WANCommonIFC1", "urn:schemas-upnp-org:service:WANCommonInterfaceConfig:1", "GetCommonLinkProperties", err);
  if (!r.length()) return fail(dsl, err);
  long down = xmlLong(r, "NewLayer1DownstreamMaxBitRate"), up = xmlLong(r, "NewLayer1UpstreamMaxBitRate");
  if (down <= 0 || up <= 0) return fail(dsl, "keine Werte");
  Lock l;
  dsl.down = down / 1e6; dsl.up = up / 1e6; dsl.has = true; dsl.okMs = millis(); dsl.err = "";
  return true;
}

bool fetchWeather() {
  float lat, lon;
  { Lock l; lat = cfg.lat; lon = cfg.lon; }
  WiFiClient c;
  HTTPClient h;
  h.setTimeout(8000);
  h.useHTTP10(true);
  String url = "http://api.open-meteo.com/v1/forecast?latitude=" + String(lat, 4) + "&longitude=" + String(lon, 4) +
               "&current=temperature_2m,apparent_temperature,wind_speed_10m,weather_code,is_day"
               "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
               "&minutely_15=precipitation&forecast_minutely_15=96&forecast_days=5&timezone=Europe%2FBerlin&timeformat=unixtime";
  if (!h.begin(c, url)) return fail(wx, "Adresse ungültig");
  int code = h.GET();
  if (code != 200) { h.end(); return fail(wx, "HTTP " + String(code)); }
  JsonDocument f;
  f["current"]["temperature_2m"] = true; f["current"]["weather_code"] = true; f["current"]["is_day"] = true;
  f["current"]["apparent_temperature"] = true; f["current"]["wind_speed_10m"] = true;
  f["daily"]["time"] = true; f["daily"]["weather_code"] = true; f["daily"]["temperature_2m_max"] = true;
  f["daily"]["temperature_2m_min"] = true; f["daily"]["precipitation_probability_max"] = true;
  f["minutely_15"]["time"] = true; f["minutely_15"]["precipitation"] = true;
  JsonDocument d;
  BlockReader br(h.getStream());
  DeserializationError e = deserializeJson(d, br, DeserializationOption::Filter(f));
  h.end();
  if (e || d["current"]["temperature_2m"].isNull()) return fail(wx, "Antwort unlesbar");
  WxData w;
  w.temp = d["current"]["temperature_2m"];
  w.code = d["current"]["weather_code"] | 0;
  w.isDay = (d["current"]["is_day"] | 1) == 1;
  w.feel = d["current"]["apparent_temperature"] | w.temp;
  w.wind = d["current"]["wind_speed_10m"] | 0.0f;  // km/h
  for (int i = 0; i < WX_DAYS; i++) {
    w.dayT[i] = d["daily"]["time"][i] | 0L;
    w.dayCode[i] = d["daily"]["weather_code"][i] | 0;
    w.dayHi[i] = d["daily"]["temperature_2m_max"][i] | 0.0f;
    w.dayLo[i] = d["daily"]["temperature_2m_min"][i] | 0.0f;
    w.dayPop[i] = d["daily"]["precipitation_probability_max"][i] | 0;
  }
  w.rainT0 = d["minutely_15"]["time"][0] | 0L;
  w.rainN = 0;
  for (JsonVariant v : d["minutely_15"]["precipitation"].as<JsonArray>()) {
    if (w.rainN >= 96) break;
    float mm = v | 0.0f;
    w.rain[w.rainN++] = (uint8_t)constrain(lroundf(mm * 10), 0L, 255L);
  }
  w.has = true; w.okMs = millis(); w.err = "";
  Lock l;
  wx = w;
  return true;
}

bool fetchQuote(int i) {
  Quote &q = quotes[i];
  { Lock l; q.symbol = cfg.sym[i]; q.title = cfg.symName[i]; }
  if (!q.symbol.length()) return fail(q, "Kein Kürzel");
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.useHTTP10(true);
  h.setTimeout(10000);
  h.setUserAgent("Mozilla/5.0 (JADE)");
  String url = "https://query1.finance.yahoo.com/v8/finance/chart/" + urlEncode(q.symbol) + "?range=1d&interval=15m";
  if (!h.begin(c, url)) return fail(q, "Adresse ungültig");
  int code = h.GET();
  if (code != 200) { h.end(); return fail(q, code == 404 ? String("Kürzel unbekannt") : "HTTP " + String(code)); }
  JsonDocument f;
  f["chart"]["result"][0]["meta"]["regularMarketPrice"] = true;
  f["chart"]["result"][0]["meta"]["chartPreviousClose"] = true;
  f["chart"]["result"][0]["meta"]["currency"] = true;
  f["chart"]["result"][0]["indicators"]["quote"][0]["close"] = true;
  JsonDocument d;
  BlockReader br(h.getStream());
  DeserializationError e = deserializeJson(d, br, DeserializationOption::Filter(f));
  h.end();
  JsonVariant r = d["chart"]["result"][0];
  double p = r["meta"]["regularMarketPrice"] | 0.0, prev = r["meta"]["chartPreviousClose"] | 0.0;
  if (e || p <= 0 || prev <= 0) return fail(q, "Antwort unlesbar");
  String cur = r["meta"]["currency"] | "";
  float tmp[100]; int n = 0;
  for (JsonVariant v : r["indicators"]["quote"][0]["close"].as<JsonArray>()) { if (!v.isNull() && n < 100) tmp[n++] = v.as<float>(); }
  int start = n > 40 ? n - 40 : 0;
  Lock l;
  q.n = 0;
  for (int k = start; k < n; k++) q.pts[q.n++] = tmp[k];
  q.price = p; q.prev = prev; q.cur = cur; q.has = true; q.okMs = millis(); q.err = "";
  return true;
}

long daysFromCivil(int Y, int M, int D) {  // H. Hinnant
  Y -= M <= 2;
  long era = (Y >= 0 ? Y : Y - 399) / 400;
  long yoe = Y - era * 400, doy = (153 * (M + (M > 2 ? -3 : 9)) + 2) / 5 + D - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

time_t parseIsoUtc(const char *s) {
  int Y, M, D, h, m, sec = 0;
  if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) < 5) return 0;
  return (time_t)daysFromCivil(Y, M, D) * 86400 + h * 3600 + m * 60 + sec;
}

long today() {
  time_t t = time(nullptr);
  struct tm l;
  localtime_r(&t, &l);
  return daysFromCivil(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday);
}

// Witz des Tages: the day number walks through the list with a step coprime to its length, so no joke repeats within JOKE_N days
void jokeToday(String &a, String &b) {
  long d = clockValid() ? today() : 0;
  auto gcd = [](int x, int y) { while (y) { int t = x % y; x = y; y = t; } return x; };
  int step = 37;
  while (gcd(step, JOKE_N) != 1) step++;
  int i = (int)((d % JOKE_N) * step % JOKE_N);
  String j = JOKES[i];
  int k = j.indexOf('|');
  a = j.substring(0, k);
  b = j.substring(k + 1);
}

// Zitat des Tages: same idea as the joke, with another step so joke and quote do not run in parallel
void quoteToday(String &q, String &src) {
  long d = clockValid() ? today() : 0;
  auto gcd = [](int x, int y) { while (y) { int t = x % y; x = y; y = t; } return x; };
  int step = 53;
  while (gcd(step, QUOTE_N) != 1) step++;
  int i = (int)((d % QUOTE_N) * step % QUOTE_N);
  String j = QUOTES[i];
  int k = j.indexOf('|');
  q = j.substring(0, k);
  src = j.substring(k + 1);
}

// Geburtstag: the best-known living people born on this day (promis.h, made by tools/promis.py from Wikipedia and
// Wikidata), each with a photo from Wikimedia Commons. The page shows the next person every time it appears.
const int PROMI_MAX = 5;
const char *WIKI_UA = "JADE-Touch/1.3 (https://github.com/AndiCologne/JADE-Touch)";  // Wikimedia asks for a telling user agent
struct PromiData { long day = -1; uint8_t n = 0; uint8_t *img[PROMI_MAX] = {}; size_t len[PROMI_MAX] = {}; uint8_t tries[PROMI_MAX] = {};
                   unsigned long okMs = 0; String err; } promi;
int promiShow = 0;  // entry of the day being shown
volatile unsigned long nextPromi = 4000;

int dayIndex() {  // 0 = 1 January, 59 = 29 February, 365 = 31 December, the same in every year
  static const int START[12] = {0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335};
  time_t t = time(nullptr);
  struct tm l;
  localtime_r(&t, &l);
  return START[l.tm_mon] + l.tm_mday - 1;
}
int promiFirst() { return PROMI_DAY[dayIndex()]; }
int promiCount() { if (!clockValid()) return 0; int d = dayIndex(); return min(PROMI_MAX, (int)PROMI_DAY[d + 1] - (int)PROMI_DAY[d]); }
String promiField(int i, int k) {  // field k of entry i: 0 year of birth, 1 name, 2 description, 3 picture
  String s = PROMIS[i];
  int a = 0;
  for (int j = 0; j < k && a >= 0; j++) { a = s.indexOf('|', a); if (a >= 0) a++; }
  if (a < 0) return "";
  int b = s.indexOf('|', a);
  return s.substring(a, b < 0 ? s.length() : b);
}
int promiAge(int i) {
  time_t t = time(nullptr);
  struct tm l;
  localtime_r(&t, &l);
  return l.tm_year + 1900 - promiField(i, 0).toInt();
}

uint8_t *httpsGetBytes(const String &url, size_t &len, size_t maxLen, int &code) {  // whole body in PSRAM, nullptr on failure
  len = 0;
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.setConnectTimeout(5000);
  h.setTimeout(10000);
  h.useHTTP10(true);
  if (!h.begin(c, url)) { code = -100; return nullptr; }
  h.setUserAgent(WIKI_UA);
  code = h.GET();
  int size = h.getSize();
  uint8_t *buf = nullptr;
  if (code == 200 && size > 0 && (size_t)size <= maxLen && (buf = (uint8_t *)ps_malloc(size))) {
    auto *st = h.getStreamPtr();
    unsigned long last = millis();
    while ((int)len < size && millis() - last < 8000) {
      int a = st->available();
      if (a <= 0) { delay(2); continue; }
      len += st->read(buf + len, min(a, size - (int)len));
      last = millis();
    }
    if ((int)len < size) { free(buf); buf = nullptr; len = 0; }
  }
  h.end();
  return buf;
}

// loads one missing photo per call; returns when to call again
unsigned long fetchPromi() {
  if (!clockValid()) return 5000;
  long d = today();
  if (promi.day != d) {  // a new day, new people
    Lock l;
    for (int k = 0; k < PROMI_MAX; k++) { free(promi.img[k]); promi.img[k] = nullptr; promi.len[k] = 0; promi.tries[k] = 0; }
    promi.day = d; promi.n = promiCount(); promi.err = ""; promi.okMs = millis();
    promiShow = 0;
  }
  for (int k = 0; k < promi.n; k++) {
    if (promi.img[k] || promi.tries[k] >= 3) continue;
    promi.tries[k]++;
    String path = promiField(promiFirst() + k, 3);
    size_t len;
    int code;
    uint8_t *buf = path.length() ? httpsGetBytes("https://upload.wikimedia.org/wikipedia/commons/thumb/" + path, len, 400000, code) : nullptr;
    Lock l;
    if (!buf) { promi.err = code > 0 ? "Foto: HTTP " + String(code) : String("Foto nicht geladen"); return RETRY; }
    promi.img[k] = buf; promi.len[k] = len; promi.err = ""; promi.okMs = millis();
    return 1500;
  }
  return 10UL * 60000;
}

// Collection calendar of the Abfallwirtschaftsbetriebe Köln; this and the next two months.
bool fetchWaste() {
  if (!clockValid()) return fail(waste, "Uhrzeit fehlt");
  String st, no, add;
  { Lock l; st = cfg.wStreet; no = cfg.wNo; add = cfg.wAdd; }
  time_t t = time(nullptr);
  struct tm l;
  localtime_r(&t, &l);
  int y0 = l.tm_year + 1900, m0 = l.tm_mon + 1, m1 = (m0 + 1) % 12 + 1, y1 = m1 < m0 ? y0 + 1 : y0;
  WiFiClient c;
  HTTPClient h;
  h.setTimeout(8000);
  h.useHTTP10(true);
  String url = "http://www.awbkoeln.de/api/calendar?building_number=" + urlEncode(no) + "&building_number_addition=" + urlEncode(add) +
               "&street_code=" + urlEncode(st) + "&start_year=" + y0 + "&end_year=" + y1 + "&start_month=" + m0 + "&end_month=" + m1 + "&form=json";
  if (!h.begin(c, url)) return fail(waste, "Adresse ungültig");
  int code = h.GET();
  if (code != 200) { h.end(); return fail(waste, "HTTP " + String(code)); }
  JsonDocument d;
  BlockReader br(h.getStream());
  DeserializationError e = deserializeJson(d, br);
  h.end();
  if (e || !d["data"].is<JsonArray>()) return fail(waste, "Antwort unlesbar");
  long now = today();
  WasteData w;
  for (JsonObject o : d["data"].as<JsonArray>()) {
    long day = daysFromCivil(o["year"] | 0, o["month"] | 0, o["day"] | 0);
    if (day < now) continue;
    for (int k = 0; k < WASTE_N; k++) {
      if (strcmp(o["type"] | "", WASTE_TYPE[k])) continue;
      long *n = w.day[k];
      if (!n[0] || day < n[0]) { n[1] = n[0]; n[0] = day; }
      else if (day != n[0] && (!n[1] || day < n[1])) n[1] = day;
    }
  }
  w.has = true; w.okMs = millis(); w.err = "";
  Lock lk;
  waste = w;
  return true;
}

long nextCollection(int k) {
  long now = today();
  for (int i = 0; i < 2; i++) if (waste.day[k][i] >= now) return waste.day[k][i];
  return 0;
}

String collectionText(long day) {  // "Heute", "Morgen" or "Fr 4.12."
  if (!day) return "-";
  long diff = day - today();
  if (diff == 0) return "Heute";
  if (diff == 1) return "Morgen";
  time_t t = (time_t)day * 86400 + 12 * 3600;
  struct tm g;
  gmtime_r(&t, &g);
  return String(WDAY[g.tm_wday]) + " " + g.tm_mday + "." + (g.tm_mon + 1) + ".";
}

// Live departures from Transitous (MOTIS). The stop id is a single platform, which fixes the direction.
bool fetchDepartures(int i) {
  Stop s;
  { Lock l; if (i >= cfg.nStops) return false; s = cfg.stops[i]; }
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.useHTTP10(true);
  h.setTimeout(10000);
  h.setUserAgent("JADE/2 (+https://github.com/AndiCologne/JADE)");
  String url = "https://api.transitous.org/api/v1/stoptimes?stopId=" + urlEncode(s.id) + "&n=10&radius=0&exactRadius=true";
  if (!h.begin(c, url)) return fail(deps[i], "Adresse ungültig");
  int code = h.GET();
  if (code != 200) { h.end(); return fail(deps[i], "HTTP " + String(code)); }
  JsonDocument f;
  f["stopTimes"][0]["place"]["departure"] = true;
  f["stopTimes"][0]["routeShortName"] = true;
  f["stopTimes"][0]["cancelled"] = true;
  f["stopTimes"][0]["tripCancelled"] = true;
  JsonDocument d;
  BlockReader br(h.getStream());
  DeserializationError e = deserializeJson(d, br, DeserializationOption::Filter(f));
  h.end();
  if (e || !d["stopTimes"].is<JsonArray>()) return fail(deps[i], "Antwort unlesbar");
  Departures D;
  for (JsonObject st : d["stopTimes"].as<JsonArray>()) {
    if (st["cancelled"] | false || st["tripCancelled"] | false) continue;
    if (s.line.length() && !s.line.equalsIgnoreCase(st["routeShortName"] | "")) continue;
    time_t t = parseIsoUtc(st["place"]["departure"] | "");
    if (!t) continue;
    bool dup = false;  // the timetable data sometimes lists the same departure twice (two trip ids)
    for (int m = 0; m < D.n; m++) dup |= D.t[m] == t;
    if (dup) continue;
    int k = D.n < DEP_MAX ? D.n++ : DEP_MAX;
    while (k > 0 && D.t[k - 1] > t) { if (k < DEP_MAX) D.t[k] = D.t[k - 1]; k--; }
    if (k < DEP_MAX) D.t[k] = t;
  }
  D.has = true; D.okMs = millis(); D.err = "";
  Lock l;
  deps[i] = D;
  return true;
}

// next n departure clock times of stop i
int depTimes(int i, time_t *out, int max) {
  if (!deps[i].has || !clockValid()) return 0;
  time_t now = time(nullptr);
  int n = 0;
  for (int k = 0; k < deps[i].n && n < max; k++)
    if (deps[i].t[k] >= now - 30) out[n++] = deps[i].t[k];
  return n;
}

// Walk to the stop: a departure is reachable if it leaves at least walk + spare minutes from now
long depLead() { return ((long)cfg.walk + cfg.buf) * 60; }
bool depReach(time_t t, time_t now) { return t >= now + depLead(); }

// the departures shown for stop i (at most max): only those you still catch when you leave now (walk + spare time);
// one that leaves before you can be at the stop is of no use
int depShown(int i, time_t *out, int max) {
  time_t all[DEP_MAX];
  int n = depTimes(i, all, DEP_MAX), k = 0;
  time_t now = time(nullptr);
  for (int j = 0; j < n && k < max; j++)
    if (depReach(all[j], now)) out[k++] = all[j];
  return k;
}

// the next departure that can still be reached, over all stops; false if there is none
bool nextLeave(time_t &t, int &stop) {
  time_t now = time(nullptr);
  stop = -1;
  for (int i = 0; i < cfg.nStops; i++) {
    time_t all[DEP_MAX];
    int n = depTimes(i, all, DEP_MAX);
    for (int k = 0; k < n; k++)
      if (depReach(all[k], now)) {
        if (stop < 0 || all[k] < t) { t = all[k]; stop = i; }
        break;
      }
  }
  return stop >= 0;
}

String depText(int i, const char *sep = "  ") {
  time_t t[2];
  int n = depShown(i, t, 2);
  if (!n) return "-";
  return n == 1 ? hhmm(t[0]) : hhmm(t[0]) + sep + hhmm(t[1]);
}

// ---- Heute vor 25 / 50 / 100 Jahren: events of the day from the German Wikipedia ("Was geschah am ...", the
// Wikimedia "On this day" feed). The feed is large (about 750 KB with all the linked articles); a filter keeps only
// year and text of each event (about 20 KB), in PSRAM. The result goes to the card (/history/MM-DD.json) so it is
// fetched once a day. Without internet: the last download for this day, else /history/fallback.txt (MM-DD|year|text,
// made by tools/build_history.py).
const int HIST_AGO[HIST_N] = {25, 50, 100};
const char *HIST_DIR = "/history";
int histPos = 0;          // screen of the page being shown (period and text part), see histScreens

struct PsramAllocator : ArduinoJson::Allocator {  // JsonDocument memory in PSRAM instead of the internal heap
  void *allocate(size_t n) override { return ps_malloc(n); }
  void deallocate(void *p) override { free(p); }
  void *reallocate(void *p, size_t n) override { return ps_realloc(p, n); }
  static Allocator *instance() { static PsramAllocator a; return &a; }
};

bool histDownload(int mon, int mday, JsonDocument &d, int &code) {
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.setConnectTimeout(5000);
  h.setTimeout(15000);
  h.useHTTP10(true);
  char url[96];
  snprintf(url, sizeof url, "https://api.wikimedia.org/feed/v1/wikipedia/de/onthisday/events/%02d/%02d", mon, mday);
  if (!h.begin(c, url)) { code = -100; return false; }
  h.setUserAgent(WIKI_UA);  // Wikimedia asks for a telling user agent
  code = h.GET();
  if (code != 200) { h.end(); return false; }
  JsonDocument f;
  f["events"][0]["year"] = true;
  f["events"][0]["text"] = true;
  BlockReader r(h.getStream());
  DeserializationError e = deserializeJson(d, r, DeserializationOption::Filter(f), DeserializationOption::NestingLimit(20));
  h.end();
  if (e || !d["events"].is<JsonArray>() || !d["events"].size()) { code = -200; return false; }
  return true;
}

bool histLoad(const String &path, JsonDocument &d) {
  File f = SD_MMC.open(path);
  if (!f) return false;
  BlockReader r(f);
  bool ok = !deserializeJson(d, r) && d["events"].is<JsonArray>() && d["events"].size();
  f.close();
  return ok;
}

void histSave(const String &path, const JsonDocument &d) {
  if (!SD_MMC.exists(HIST_DIR)) SD_MMC.mkdir(HIST_DIR);
  File f = SD_MMC.open(path, FILE_WRITE);
  if (!f) return;
  serializeJson(d, f);
  f.close();
}

// the lines "MM-DD|year|text" for one day from /history/fallback.txt (sorted by date, several MB):
// binary search on the file position for the first line of the day, then read on line by line
bool histFallback(const char *mmdd, JsonDocument &d) {
  File f = SD_MMC.open(String(HIST_DIR) + "/fallback.txt");
  if (!f) return false;
  size_t lo = 0, hi = f.size();  // lo: start of a line before the day (or 0)
  while (hi - lo > 4096) {
    size_t mid = lo + (hi - lo) / 2;
    f.seek(mid);
    f.readStringUntil('\n');
    size_t at = f.position();
    if (at >= hi) { hi = mid; continue; }
    if (f.readStringUntil('|').compareTo(mmdd) < 0) lo = at;
    else hi = mid;
  }
  f.seek(lo);
  JsonArray ev = d["events"].to<JsonArray>();
  while (f.available()) {
    String line = f.readStringUntil('\n');
    if (line.length() < 8 || line[5] != '|') continue;
    int c = line.substring(0, 5).compareTo(mmdd);
    if (c < 0) continue;
    if (c > 0) break;
    int bar = line.indexOf('|', 6);
    if (bar < 0) continue;
    line.trim();  // \r of Windows line ends
    JsonObject o = ev.add<JsonObject>();
    o["year"] = line.substring(6, bar).toInt();
    o["text"] = line.substring(bar + 1);
  }
  f.close();
  return ev.size() > 0;
}

// per period: an event in exactly that year (of several the shortest text, it fits the display best);
// without one the period is left out (year 0)
void histPick(JsonArrayConst ev, int yearNow, HistData &h) {
  for (int k = 0; k < HIST_N; k++) {
    int want = yearNow - HIST_AGO[k];
    size_t bestLen = 0;
    const char *best = nullptr;
    for (JsonObjectConst o : ev) {
      const char *t = o["text"] | "";
      size_t len = strlen(t);
      if ((o["year"] | 0) != want || !len) continue;
      if (!best || len < bestLen) { bestLen = len; best = t; }
    }
    h.text[k] = best ? String(best) : String("");
    h.year[k] = best ? want : 0;
    typographyToLatin1(h.text[k]);
    fontSafe(h.text[k]);
  }
}

bool fetchHistory() {
  if (!clockValid()) return fail(hist, "Uhrzeit fehlt");
  time_t now = time(nullptr);
  struct tm l;
  localtime_r(&now, &l);
  long day = today();
  { Lock lk; if (hist.has && hist.day == day && !hist.offline) return true; }  // done for today
  char mmdd[6], stamp[11];
  snprintf(mmdd, sizeof mmdd, "%02d-%02d", l.tm_mon + 1, l.tm_mday);
  strftime(stamp, sizeof stamp, "%Y-%m-%d", &l);
  String cache = String(HIST_DIR) + "/" + mmdd + ".json", src, err;
  JsonDocument d(PsramAllocator::instance());
  bool fresh = sdOk && histLoad(cache, d) && String(d["d"] | "") == stamp;  // already downloaded today (restart)
  if (fresh) src = "Wikipedia, von der Karte";
  else {
    d.clear();
    int code = 0;
    if (histDownload(l.tm_mon + 1, l.tm_mday, d, code)) {
      fresh = true;
      src = "Wikipedia";
      d["d"] = stamp;
      if (sdOk) histSave(cache, d);
    } else {
      err = code == -200 ? String("Antwort unlesbar") : code > 0 ? "HTTP " + String(code) : String("Wikipedia nicht erreichbar");
      d.clear();
      if (sdOk && histLoad(cache, d)) src = "Karte, Download vom " + String(d["d"] | "?");
      else {
        d.clear();
        if (sdOk && histFallback(mmdd, d)) src = "Karte, fallback.txt";
      }
    }
  }
  if (!src.length()) return fail(hist, sdOk ? err : err + ", keine Karte");
  HistData h;
  histPick(d["events"].as<JsonArrayConst>(), l.tm_year + 1900, h);
  h.has = true; h.okMs = millis(); h.day = day; h.offline = !fresh; h.src = src;
  h.err = fresh ? String("") : err;
  Lock lk;
  hist = h;
  return fresh;  // offline: try Wikipedia again in HIST_RETRY
}

// ---- Luftqualität: European Air Quality Index (EAQI) and pollutants from Open-Meteo (CAMS Europe), plain HTTP
// like the weather (no TLS memory needed)
const int AQI_N = 6;
const int AQI_TOP[AQI_N - 1] = {20, 40, 60, 80, 100};  // upper end of each class, the last one is open
const char *const AQI_TEXT[AQI_N] = {"Gut", "Mittel", "Mäßig", "Schlecht", "Sehr schlecht", "Extrem schlecht"};
const uint32_t AQI_COL[AQI_N] = {0x50F0E6, 0x50CCAA, 0xF0E641, 0xFF5050, 0x960032, 0x7D2181};  // colours of the EEA
int aqiClass(int a) { int k = 0; while (k < AQI_N - 1 && a > AQI_TOP[k]) k++; return k; }

bool fetchAir() {
  float lat, lon;
  { Lock l; lat = cfg.aqLat; lon = cfg.aqLon; }
  WiFiClient c;
  HTTPClient h;
  h.setTimeout(8000);
  h.useHTTP10(true);
  String url = "http://air-quality-api.open-meteo.com/v1/air-quality?latitude=" + String(lat, 4) + "&longitude=" + String(lon, 4) +
               "&current=european_aqi,pm2_5,pm10,nitrogen_dioxide,ozone&timezone=Europe%2FBerlin";
  if (!h.begin(c, url)) return fail(air, "Adresse ungültig");
  int code = h.GET();
  if (code != 200) { h.end(); return fail(air, "HTTP " + String(code)); }
  JsonDocument f;
  for (const char *k : {"time", "european_aqi", "pm2_5", "pm10", "nitrogen_dioxide", "ozone"}) f["current"][k] = true;
  JsonDocument d;
  BlockReader br(h.getStream());
  DeserializationError e = deserializeJson(d, br, DeserializationOption::Filter(f));
  h.end();
  JsonObjectConst cur = d["current"];
  if (e || cur["european_aqi"].isNull()) return fail(air, "Antwort unlesbar");
  AirData a;
  a.aqi = cur["european_aqi"] | -1;
  a.pm25 = cur["pm2_5"] | 0.0f; a.pm10 = cur["pm10"] | 0.0f;
  a.no2 = cur["nitrogen_dioxide"] | 0.0f; a.o3 = cur["ozone"] | 0.0f;
  String t = cur["time"] | "";
  a.time = t.length() >= 16 ? t.substring(11, 16) : String("");  // "2026-12-22T11:00"
  a.has = true; a.okMs = millis(); a.err = "";
  Lock l;
  air = a;
  return true;
}

// ---------------- formatting ----------------
String fmtNum(double v, int dec, bool thousands) {
  char buf[24];
  dtostrf(fabs(v), 0, dec, buf);
  String s(buf), out;
  int dot = s.indexOf('.');
  String ip = dot < 0 ? s : s.substring(0, dot), fp = dot < 0 ? "" : s.substring(dot + 1);
  for (unsigned i = 0; i < ip.length(); i++) {
    out += ip[i];
    int rem = ip.length() - 1 - i;
    if (thousands && rem > 0 && rem % 3 == 0) out += '.';
  }
  if (dec > 0) out += "," + fp;
  bool zero = true;
  for (char ch : out) if (ch >= '1' && ch <= '9') zero = false;
  if (v < 0 && !zero) out = "-" + out;
  return out;
}

String deg(float v) { return String(lroundf(v)) + "°"; }
String duration(long secs) {  // h:mm, rounded up to the minute
  long m = (secs + 59) / 60;
  char b[12]; snprintf(b, sizeof b, "%ld:%02ld", m / 60, m % 60);
  return b;
}
double pct(const Quote &q) { return (q.price - q.prev) / q.prev * 100.0; }
String pctText(double p) { String s = fmtNum(p, 2, false); if (s[0] != '-') s = "+" + s; return s + " %"; }

const char *weatherText(int c) {
  if (c == 0) return "Klar";
  if (c == 1) return "Meist klar";
  if (c == 2) return "Teils bewölkt";
  if (c == 3) return "Bedeckt";
  if (c == 45 || c == 48) return "Nebel";
  if (c >= 51 && c <= 57) return "Nieselregen";
  if (c >= 61 && c <= 67) return "Regen";
  if (c >= 71 && c <= 77) return "Schnee";
  if (c >= 80 && c <= 82) return "Schauer";
  if (c == 85 || c == 86) return "Schneeschauer";
  if (c >= 95) return "Gewitter";
  return "";
}

// rain state: -1 no data, 0 dry for the forecast window, 1 rain starts at `at`, 2 raining (ends at `at`, or at = 0)
int rainState(time_t &at) {
  at = 0;
  if (!wx.has || wx.rainN == 0 || !clockValid()) return -1;
  time_t now = time(nullptr);
  long c = (now - wx.rainT0) / 900;
  if (c < 0) c = 0;
  if (c >= wx.rainN) return -1;
  if (wx.rain[c] >= 1) {
    for (int i = c + 1; i < wx.rainN; i++) if (wx.rain[i] == 0) { at = wx.rainT0 + i * 900L; return 2; }
    return 2;
  }
  for (int i = c + 1; i < wx.rainN; i++) if (wx.rain[i] >= 1) { at = wx.rainT0 + i * 900L; return 1; }
  return 0;
}

// "Heute 04:46", "Gestern 22:10", "Fr 27.11."
String whenText(time_t t) {
  struct tm l;
  localtime_r(&t, &l);
  long d = daysFromCivil(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday), diff = today() - d;
  if (diff == 0) return "Heute " + hhmm(t);
  if (diff == 1) return "Gestern " + hhmm(t);
  return String(WDAY[l.tm_wday]) + " " + l.tm_mday + "." + (l.tm_mon + 1) + ".";
}

String spanText(long secs) {  // "3:48 Std." or "2 Tagen"
  if (secs < 86400) return duration(secs) + " Std.";
  long d = secs / 86400;
  return String(d) + (d == 1 ? " Tag" : " Tagen");
}

int isoWeek(const struct tm &t) {
  auto len = [](int y) { return (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) ? 366 : 365; };
  int y = t.tm_year + 1900, thu = t.tm_yday - (t.tm_wday + 6) % 7 + 3;
  if (thu < 0) thu += len(y - 1);
  else if (thu >= len(y)) thu -= len(y);
  return thu / 7 + 1;
}

// Sunrise and sunset for a local date (days since 1970); about a minute off at most. False on polar day or night.
bool sunTimes(long day, float lat, float lon, time_t &rise, time_t &set) {
  const double R = PI / 180;
  double j = day - 10957 + 0.0008 - lon / 360.0;
  double m = fmod(357.5291 + 0.98560028 * j, 360) * R;
  double c = 1.9148 * sin(m) + 0.02 * sin(2 * m) + 0.0003 * sin(3 * m);
  double l = fmod(m / R + c + 180 + 102.9372, 360) * R;
  double transit = j + 0.0053 * sin(m) - 0.0069 * sin(2 * l);
  double dec = asin(sin(l) * sin(23.4397 * R)), ph = lat * R;
  double cw = (sin(-0.833 * R) - sin(ph) * sin(dec)) / (cos(ph) * cos(dec));
  if (cw < -1 || cw > 1) return false;
  double w = acos(cw) / R / 360;
  rise = (time_t)llround((transit - w + 10957.5) * 86400);
  set = (time_t)llround((transit + w + 10957.5) * 86400);
  return true;
}

// ---------------- speech texts for "Vorlesen" ----------------
String sayTime(time_t t) { return hhmm(t) + " Uhr"; }
String sayDur(long secs) {  // "1 Stunde und 15 Minuten"
  long m = (secs + 59) / 60, h = m / 60;
  m %= 60;
  String s;
  if (h) s = String(h) + (h == 1 ? " Stunde" : " Stunden");
  if (m) s += (h ? " und " : "") + String(m) + (m == 1 ? " Minute" : " Minuten");
  return s.length() ? s : String("weniger als einer Minute");
}
String sayDeg(float v) { long d = lroundf(v); return String(d) + (abs(d) == 1 ? " Grad" : " Grad"); }
String sayDay(long day) {
  long diff = day - today();
  if (diff == 0) return "heute";
  if (diff == 1) return "morgen";
  time_t t = (time_t)day * 86400 + 12 * 3600;
  struct tm g;
  gmtime_r(&t, &g);
  return String("am ") + WDAY_LONG[g.tm_wday] + ", den " + g.tm_mday + ". " + MONTH[g.tm_mon];
}

String speechText(int p) {
  Lock l;
  time_t now = time(nullptr);
  struct tm lt;
  localtime_r(&now, &lt);
  switch (p) {
    case P_CLOCK:
      if (!clockValid()) return "Die Uhrzeit wird noch geladen.";
      return "Es ist " + sayTime(now) + ". Heute ist " + WDAY_LONG[lt.tm_wday] + ", der " + lt.tm_mday + ". " + MONTH[lt.tm_mon] + " " +
             (lt.tm_year + 1900) + ", Kalenderwoche " + isoWeek(lt) + ".";
    case P_DSL:
      if (!dsl.has) return "Die Werte der DSL-Leitung fehlen noch.";
      return "Die DSL-Leitung schafft " + fmtNum(dsl.down, 1, false) + " Megabit pro Sekunde im Download und " + fmtNum(dsl.up, 1, false) +
             " Megabit pro Sekunde im Upload.";
    case P_NET: {
      if (!net.has) return "Der Zustand der Internetverbindung wird noch ermittelt.";
      if (!net.online) return "Das Internet ist nicht erreichbar" + (net.since ? ", seit " + sayTime(net.since) : String("")) + ".";
      String s = "Die Internetverbindung steht.";
      if (net.ms >= 0) s += " Die Antwortzeit beträgt " + String(net.ms) + " Millisekunden.";
      if (clockValid() && net.since) {
        long up = now - net.since;
        s += up < 86400 ? " Online seit " + sayDur(up) + "." : " Online seit " + String(up / 86400) + (up < 172800 ? " Tag." : " Tagen.");
      }
      return s;
    }
    case P_WX: {
      if (!wx.has) return "Die Wetterdaten werden noch geladen.";
      String s = "In " + cfg.place + " sind es jetzt " + sayDeg(wx.temp) + ", " + weatherText(wx.code) + ", gefühlt " + sayDeg(wx.feel) +
                 ". Wind " + String(lroundf(wx.wind)) + " Kilometer pro Stunde. Heute höchstens " + String(lroundf(wx.dayHi[0])) +
                 " und mindestens " + sayDeg(wx.dayLo[0]);
      if (wx.dayPop[0] >= 10) s += ", Regenwahrscheinlichkeit " + String(wx.dayPop[0]) + " Prozent";
      s += ". ";
      for (int i = 1; i < 3; i++) {
        struct tm d;
        localtime_r(&wx.dayT[i], &d);
        s += (i == 1 ? String("Morgen") : String(WDAY_LONG[d.tm_wday])) + ": " + weatherText(wx.dayCode[i]) + ", " +
             String(lroundf(wx.dayHi[i])) + " bis " + sayDeg(wx.dayLo[i]) + ". ";
      }
      return s;
    }
    case P_RAIN: {
      time_t at;
      int st = rainState(at);
      if (st < 0) return "Die Regendaten werden noch geladen.";
      if (st == 0) return "Kein Regen in den nächsten 24 Stunden.";
      if (st == 1) return "Regen erwartet in " + sayDur(at - now) + ", gegen " + sayTime(at) + ".";
      if (at == 0) return "Es regnet, und ein Ende ist in den nächsten 24 Stunden nicht in Sicht.";
      return "Es regnet. Der Regen hört in " + sayDur(at - now) + " auf, gegen " + sayTime(at) + ".";
    }
    case P_SUN: {
      time_t rise, set;
      if (!clockValid() || !sunTimes(today(), cfg.lat, cfg.lon, rise, set)) return "Die Sonnenzeiten sind gerade nicht verfügbar.";
      if (now > set) {
        sunTimes(today() + 1, cfg.lat, cfg.lon, rise, set);
        return "Die Sonne ist untergegangen. Morgen geht sie um " + sayTime(rise) + " auf und um " + sayTime(set) + " unter.";
      }
      String s = "Die Sonne geht heute um " + sayTime(rise) + " auf und um " + sayTime(set) + " unter.";
      if (now >= rise) s += " Es bleibt noch " + sayDur(set - now) + " hell.";
      return s;
    }
    case P_DEP: {
      if (cfg.nStops == 0) return "Es ist keine Haltestelle eingerichtet.";
      String s = "Die nächsten Abfahrten. ";
      time_t lt0;
      int ls;
      if (depLead() > 0 && clockValid() && nextLeave(lt0, ls)) {  // "Losgehen in 3 Minuten, für die Linie 13 um 14:05."
        long m = (lt0 - depLead() - now) / 60;
        s = (m <= 0 ? String("Jetzt losgehen") : "Losgehen in " + String(m) + (m == 1 ? " Minute" : " Minuten")) + ", für " +
            (cfg.stops[ls].line.length() ? "die Linie " + cfg.stops[ls].line : String("die Bahn")) + " um " + sayTime(lt0) + ". " + s;
      }
      for (int i = 0; i < cfg.nStops; i++) {
        time_t t[2];
        int n = depShown(i, t, 2);  // only departures that can still be reached
        const Stop &st = cfg.stops[i];
        s += (st.line.length() ? "Linie " + st.line : String("")) + " ab " + st.name + ": ";
        if (!n) s += "keine erreichbare Abfahrt bekannt. ";
        else if (n == 1) s += "um " + sayTime(t[0]) + ". ";
        else s += "um " + sayTime(t[0]) + " und um " + sayTime(t[1]) + ". ";
      }
      return s;
    }
    case P_WASTE: {
      if (!cfg.wStreet.length()) return "Es ist keine Adresse für die Müllabfuhr eingerichtet.";
      if (!waste.has) return "Die Abfuhrtermine werden noch geladen.";
      String s = "Die nächsten Abfuhrtermine. ";
      for (int k = 0; k < WASTE_N; k++) {
        long d = nextCollection(k);
        s += String(WASTE_NAME[k]) + ": " + (d ? sayDay(d) : String("kein Termin bekannt")) + ". ";
      }
      return s;
    }
    case P_NEWS1: case P_NEWS2: case P_NEWS3: {
      int k = p - P_NEWS1;
      if (!news.has || k >= news.n) return "Die Nachrichten werden noch geladen.";
      String t = "Nachricht " + String(k + 1) + (news.time[k].length() ? ", von " + news.time[k] + " Uhr" : String("")) + ". " + news.title[k];
      if (p == detailPage && news.text[k].length()) t += ". " + news.text[k];
      return t;
    }
    case P_BREAK:
      if (!brk.active) return "Zurzeit gibt es keine Eilmeldung.";
      return "Eilmeldung" + (brk.time.length() ? " von " + brk.time + " Uhr" : String("")) + ". " + brk.title + ". " + brk.text;
    case P_NINA: {
      if (!nina.active) return "Zurzeit gibt es keine Warnung für " + cfg.ninaName + ".";
      String s = String(sevRank(nina.sev) >= 3 ? "Achtung, Warnung" : "Warnung") + " für " + cfg.ninaName +
                 (nina.time.indexOf(':') > 0 ? " von " + nina.time + " Uhr" : String("")) + ". " + nina.head + ". " + nina.text;
      if (nina.n > 1) s += " Es gibt " + String(nina.n - 1) + (nina.n == 2 ? " weitere Warnung." : " weitere Warnungen.");
      return s;
    }
    case P_STOCKS: case P_ETFS: {
      int first = p == P_STOCKS ? 0 : 3;
      String s = p == P_STOCKS ? "Die Aktien. " : "Die ETFs. ";
      for (int k = first; k < first + 3; k++) {
        const Quote &q = quotes[k];
        String name = cfg.symName[k];
        if (!q.has) { s += name + ": noch kein Kurs. "; continue; }
        double c = pct(q);
        String cur = q.cur == "EUR" ? " Euro" : q.cur == "USD" ? " Dollar" : " " + q.cur;
        s += name + ": " + fmtNum(q.price, 2, true) + cur + ", " + (c >= 0 ? "plus " : "minus ") + fmtNum(fabs(c), 1, false) + " Prozent. ";
      }
      return s + "Jeweils gegenüber dem Vortag.";
    }
    case P_JOKE: {
      String a, b;
      jokeToday(a, b);
      return "Der Witz des Tages. " + a + " ... " + b;
    }
    case P_QUOTE: {
      String q, src;
      quoteToday(q, src);
      return "Das Zitat des Tages, von " + src + ": " + q;
    }
    case P_PROMI:
      return promiSpeech();
    case P_PHOTO:
      if (photos.empty()) return "Im Bilderrahmen sind keine Fotos.";
      return "Der Bilderrahmen zeigt Foto " + String(photoShow % (int)photos.size() + 1) + " von " + String(photos.size()) + ".";
    case P_TTT:
      if (ttt.on && !ttt.result) return ttt.turn == 1 ? "Du bist dran. Tippe auf ein freies Feld." : "Ich überlege noch.";
      return "Tic-Tac-Toe gegen JADE. Berühre das Display, und wir spielen." +
             (tttPlayed() ? " Bisher steht es " + String(ttt.won) + " zu " + String(ttt.lost) + (ttt.won > ttt.lost ? " für dich." : ttt.won < ttt.lost ? " für mich." : ".")
                          : String(""));
    case P_HIST: {
      if (!hist.has) return "Die Ereignisse des Tages werden noch geladen.";
      String s;
      for (int k = 0; k < HIST_N; k++) {
        if (!hist.year[k]) continue;
        int ago = lt.tm_year + 1900 - hist.year[k];
        s += String(s.length() ? "Vor " : "Heute vor ") + ago + " Jahren, " + hist.year[k] + ": " + hist.text[k] + " ";
      }
      return s.length() ? s : String("Für heute ist kein Ereignis bekannt.");
    }
    case P_AIR: {
      if (!air.has) return "Die Werte der Luftqualität werden noch geladen.";
      String q = AQI_TEXT[aqiClass(air.aqi)];
      q.toLowerCase();
      return "Die Luftqualität in " + cfg.aqPlace + " ist " + q + ", Index " + String(air.aqi) +
             ". Feinstaub PM 2,5: " + fmtNum(air.pm25, 1, false) + ", PM 10: " + fmtNum(air.pm10, 1, false) + ", Stickstoffdioxid " +
             fmtNum(air.no2, 0, false) + " und Ozon " + fmtNum(air.o3, 0, false) + " Mikrogramm pro Kubikmeter.";
    }
    case P_QR:
      return "Die Einstellungen öffnest du im Browser unter " + String(HOSTNAME) + " Punkt local, oder mit der Adresse " + WiFi.localIP().toString() +
             ". Oder scanne einfach den QR-Code mit dem Handy.";
  }
  return "";
}

// ---------------- speech output ----------------
volatile int ttsState = 0;        // 0 idle, 1 loading, 2 playing
volatile unsigned long ttsEndAt = 0;  // when the speaker last fell silent (the microphone ignores its echo)
volatile bool ttsStop = false;
String ttsText, ttsUrl, ttsVoice;
String toastText;
unsigned long toastUntil = 0;
bool redrawNow = false;
void toast(const String &t) { toastText = t; toastUntil = millis() + 3000; redrawNow = true; }

volatile int ttsAlert = 0;  // play a sound before the text: 1 rising tone (breaking news), 2 siren (NINA), 3..5 Tic-Tac-Toe tunes

// loudness of the warning tone and the siren, independent of the speech volume: quiet, medium, loud
const uint8_t ALARM_LEVEL[3] = {25, 45, 75};
int alarmLevel() { return ALARM_LEVEL[min(2, (int)cfg.alarmVol)]; }

// Rising two-tone warning (880 / 660 Hz, 0.3 s each), swelling from quiet to the set volume within 4 seconds; red LED flashes along.
void playAlert() {
  const int SR = EXAMPLE_SAMPLE_RATE, BLK = 512;
  const float NOTE = 0.3f, TOTAL = 16 * NOTE;
  int vol = alarmLevel();
  float peak = 25000.0f * vol * vol / 10000.0f;
  int16_t out[BLK];
  double ph = 0;
  digitalWrite(AMP_EN, LOW);
  size_t total = (size_t)(TOTAL * SR);
  for (size_t i = 0; i < total && !ttsStop; i += BLK) {
    float t0 = (float)i / SR, env = 0.08f + 0.92f * powf(min(1.0f, t0 / 4.0f), 1.6f);
    bool high = (int)(t0 / NOTE) % 2 == 0;
    for (int j = 0; j < BLK; j++) {
      float t = (float)(i + j) / SR, in = fmodf(t, NOTE);
      float f = (int)(t / NOTE) % 2 == 0 ? 880.0f : 660.0f;
      float edge = min(1.0f, min(in, NOTE - in) / 0.012f);  // soft note edges, no clicks
      ph += 2 * PI * f / SR;
      if (ph > 2 * PI) ph -= 2 * PI;
      float v = (sinf(ph) + 0.3f * sinf(2 * ph) + 0.12f * sinf(3 * ph)) / 1.42f;
      out[j] = i + j < total ? (int16_t)(v * peak * env * edge) : 0;
    }
    rgbLedWrite(LED_PIN, (int)(env * (high ? 140 : 40)), 0, 0);
    i2s.write((uint8_t *)out, sizeof out);
  }
  rgbLedWrite(LED_PIN, 0, 0, 0);
  memset(out, 0, sizeof out);
  for (int z = 0; z < 8; z++) i2s.write((uint8_t *)out, sizeof out);
  digitalWrite(AMP_EN, HIGH);
}

// Siren like a US police car: "wail" (slow rise and fall, 2 cycles), "yelp" (fast sweeps), then wail again; the sharp,
// horn-like sound comes from a soft-clipped sine. The LED flashes red and blue like a light bar. About 10 s.
void playSiren() {
  const int SR = EXAMPLE_SAMPLE_RATE, BLK = 512;
  const float TOTAL = 10.0f, WAIL1 = 5.0f, YELP = 8.4f;
  int vol = alarmLevel();
  float peak = 20000.0f * vol * vol / 10000.0f;
  int16_t out[BLK];
  double ph = 0;
  digitalWrite(AMP_EN, LOW);
  size_t total = (size_t)(TOTAL * SR);
  auto wail = [](float t) {  // 2.5 s per cycle: up in 1 s, down in 1.5 s, 600..1350 Hz
    float c = fmodf(t, 2.5f);
    float x = c < 1.0f ? sinf(c / 1.0f * PI / 2) : cosf((c - 1.0f) / 1.5f * PI / 2);
    return 600.0f + 750.0f * x;
  };
  for (size_t i = 0; i < total && !ttsStop; i += BLK) {
    for (int j = 0; j < BLK; j++) {
      float t = (float)(i + j) / SR, f;
      if (t < WAIL1) f = wail(t);
      else if (t < YELP) { float c = fmodf(t - WAIL1, 0.3f) / 0.3f; f = 700.0f + 750.0f * (c < 0.5f ? c * 2 : 2 - c * 2); }  // yelp, 0.3 s
      else f = wail(t - YELP + 1.0f);  // starts at the top of a wail and winds down
      float env = min(1.0f, t / 0.05f) * min(1.0f, (TOTAL - t) / 0.4f);
      ph += 2 * PI * f / SR;
      if (ph > 2 * PI) ph -= 2 * PI;
      float v = tanhf(2.2f * sinf(ph)) / tanhf(2.2f);  // horn-like: between sine and square
      out[j] = i + j < total ? (int16_t)(v * peak * env) : 0;
    }
    int phase = (i / (SR / 8)) % 4;  // red, red, blue, blue at 8 flashes a second
    float t0 = (float)i / SR, env = min(1.0f, (TOTAL - t0) / 0.4f);
    int lv = (int)(220 * env);
    if (phase == 0 || phase == 1) rgbLedWrite(LED_PIN, phase == 0 ? lv : 0, 0, 0);
    else rgbLedWrite(LED_PIN, 0, 0, phase == 2 ? lv : 0);
    i2s.write((uint8_t *)out, sizeof out);
  }
  rgbLedWrite(LED_PIN, 0, 0, 0);
  memset(out, 0, sizeof out);
  for (int z = 0; z < 8; z++) i2s.write((uint8_t *)out, sizeof out);
  digitalWrite(AMP_EN, HIGH);
}

// Tic-Tac-Toe tunes (tunes.h): computed completely in advance into PSRAM, then played like the speech, so the speaker never
// waits for the next samples. Volume as set for the speech.
void playJingle(int kind) {
  size_t n = tuneSamples(kind, EXAMPLE_SAMPLE_RATE);
  int16_t *buf = (int16_t *)ps_malloc(n * sizeof(int16_t));
  if (!buf) return;
  renderTune(kind, buf, n, EXAMPLE_SAMPLE_RATE);
  WavSrc w{buf, n};
  if (!ttsStop) playPcm(wavSource, &w);
  free(buf);
}

// Plays 44.1 kHz mono samples pulled from next() at the set volume; the LED on the back glows blue with the voice.
void playPcm(PcmSource next, void *ctx) {
  int32_t gain = cfg.vol * cfg.vol * 256 / 10000;  // perceived loudness is roughly quadratic
  const size_t BLK = 512;
  int16_t in[BLK], out[BLK];
  float env = 0;
  int lastLed = -1;
  size_t k;
  digitalWrite(AMP_EN, LOW);
  while (!ttsStop && (k = next(in, BLK, ctx)) > 0) {
    int64_t sq = 0;
    for (size_t j = 0; j < k; j++) { out[j] = (int16_t)constrain((in[j] * gain) >> 8, -32768, 32767); sq += (int32_t)in[j] * in[j]; }
    float lvl = min(1.0f, sqrtf((float)sq / k) / 6000.0f);  // speech RMS, independent of the volume setting
    env = lvl > env ? env + (lvl - env) * 0.6f : env + (lvl - env) * 0.12f;  // fast rise, slow fall
    int v = 6 + (int)(env * 90);
    if (v != lastLed) { rgbLedWrite(LED_PIN, v / 25, v / 2, v); lastLed = v; }
    i2s.write((uint8_t *)out, k * 2);
  }
  rgbLedWrite(LED_PIN, 0, 0, 0);
  memset(out, 0, sizeof out);
  for (int z = 0; z < 8; z++) i2s.write((uint8_t *)out, sizeof out);  // flush the DMA buffers with silence
  digitalWrite(AMP_EN, HIGH);
}

size_t wavSource(int16_t *dst, size_t max, void *ctx) {
  WavSrc &w = *(WavSrc *)ctx;
  size_t k = min(max, w.n);
  memcpy(dst, w.p, k * 2);
  w.p += k; w.n -= k;
  return k;
}

// ---- fallback voice: Google Translate speech (MP3, no account or key needed) when the speech service is unreachable ----
// The text is cut into pieces of at most 190 bytes (the service accepts about 200 characters). A second task downloads
// them while the first ones are already playing.
const int FB_MAX = 40;
String fbPart[FB_MAX];
uint8_t *fbBuf[FB_MAX];
size_t fbLen[FB_MAX];
volatile int fbN = 0, fbReady = 0;
volatile bool fbDone = true, fbFailed = false;
unsigned long piDownAt = 0;  // the speech service did not answer: skip it for a minute
bool piDown = false;

int fbSplit(const String &text) {
  String t = text;
  t.replace("\n", " ");
  t.trim();
  int n = 0;
  while (t.length() && n < FB_MAX) {
    int cut = t.length();
    if (cut > 190) {
      cut = -1;
      const char *marks[] = {". ", "! ", "? ", ": ", "; ", ", ", " "};
      for (const char *m : marks) {
        for (int i = 190 - (int)strlen(m); i > 40; i--)
          if (!strncmp(t.c_str() + i, m, strlen(m))) { cut = i + strlen(m) - 1; break; }
        if (cut > 0) break;
      }
      if (cut <= 0) { cut = 190; while (cut > 0 && ((uint8_t)t[cut] & 0xC0) == 0x80) cut--; }  // never split a UTF-8 character
    }
    String p = t.substring(0, cut);
    p.trim();
    if (p.length()) fbPart[n++] = p;
    t = t.substring(cut);
    t.trim();
  }
  return n;
}

uint8_t *fbFetch(const String &part, size_t &len) {
  len = 0;
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.setConnectTimeout(5000);
  h.setTimeout(10000);
  h.useHTTP10(true);  // plain body until the server closes, no chunked encoding
  if (!h.begin(c, "https://translate.google.com/translate_tts?ie=UTF-8&client=tw-ob&tl=de&q=" + urlEncode(part))) return nullptr;
  h.setUserAgent("Mozilla/5.0");
  uint8_t *buf = nullptr;
  if (h.GET() == 200) {
    size_t cap = 65536;
    buf = (uint8_t *)ps_malloc(cap);
    auto *st = h.getStreamPtr();
    unsigned long last = millis();
    while (buf && !ttsStop && millis() - last < 8000 && (st->connected() || st->available())) {
      int a = st->available();
      if (a <= 0) { delay(2); continue; }
      if (len + a > cap) {
        if (cap >= 1048576) break;
        uint8_t *nb = (uint8_t *)ps_realloc(buf, cap * 2);
        if (!nb) break;
        buf = nb; cap *= 2;
      }
      len += st->read(buf + len, min((size_t)a, cap - len));
      last = millis();
    }
    if (len < 200) { free(buf); buf = nullptr; len = 0; }  // too short for speech
  }
  h.end();
  return buf;
}

void fbDownloader(void *) {
  for (int i = 0; i < fbN && !ttsStop; i++) {
    fbBuf[i] = fbFetch(fbPart[i], fbLen[i]);
    if (!fbBuf[i]) { fbFailed = true; break; }
    fbReady = i + 1;
  }
  fbDone = true;
  vTaskDelete(nullptr);
}


bool mp3Sample(Mp3Src &m, int16_t &s) {  // next decoded sample at the MP3 sample rate
  while (m.pcmPos >= m.pcmN) {
    if (m.left <= 0) {
      if (m.chunk + 1 >= fbN) return false;
      while (fbReady <= m.chunk + 1 && !fbDone && !ttsStop) {  // piece still loading: keep the speaker fed with silence
        int16_t z[256] = {0};
        i2s.write((uint8_t *)z, sizeof z);
      }
      if (ttsStop || fbReady <= m.chunk + 1) return false;
      m.chunk++;
      m.ptr = fbBuf[m.chunk];
      m.left = fbLen[m.chunk];
    }
    int off = MP3FindSyncWord(m.ptr, m.left);
    if (off < 0) { m.left = 0; continue; }
    m.ptr += off; m.left -= off;
    int r = MP3Decode(m.dec, &m.ptr, &m.left, m.pcm, 0);
    if (r == ERR_MP3_INDATA_UNDERFLOW) { m.left = 0; continue; }
    if (r == ERR_MP3_MAINDATA_UNDERFLOW) continue;  // bit reservoir still filling
    if (r) { m.ptr++; m.left--; continue; }         // damaged frame: search the next one
    MP3FrameInfo fi;
    MP3GetLastFrameInfo(m.dec, &fi);
    m.rate = fi.samprate; m.ch = fi.nChans; m.pcmN = fi.outputSamps; m.pcmPos = 0;
  }
  if (m.ch == 2) { s = (m.pcm[m.pcmPos] + m.pcm[m.pcmPos + 1]) / 2; m.pcmPos += 2; }
  else s = m.pcm[m.pcmPos++];
  return true;
}

// ---- speech tempo: WSOLA (waveform similarity overlap-add). Frames of 512 samples (21 ms at 24 kHz) are read at
// speed x 256 sample steps but written at 256 sample steps with a Hann window. Each frame starts where it continues the
// previous one best (cross-correlation within +-128 samples), so the voice gets faster without getting higher.
bool stFill(Mp3Src &m, long upto) {  // makes the samples up to (not including) the absolute index upto available
  while (m.stStart + m.stLen < upto) {
    if (m.stLen >= Mp3Src::ST_BUF) return false;
    int16_t v = 0;
    if (m.stEnd < 0 && !mp3Sample(m, v)) { m.stEnd = m.stStart + m.stLen; v = 0; }
    m.stBuf[m.stLen++] = v;  // after the end: silence
  }
  return true;
}

bool stretchSample(Mp3Src &m, int16_t &out) {
  if (m.speed < 1.01f) return mp3Sample(m, out);
  const int HS = Mp3Src::ST_HS, N = Mp3Src::ST_N, TOL = Mp3Src::ST_TOL;
  static float hann[N];
  if (hann[1] == 0) for (int i = 0; i < N; i++) hann[i] = 0.5f - 0.5f * cosf(2 * PI * i / N);
  while (m.stOutPos >= m.stOutN) {
    if (m.stEnd >= 0 && (long)m.stAna >= m.stEnd + HS) return false;
    long ana = lround(m.stAna);
    if (!stFill(m, max(ana + TOL + N, m.stPrev + HS + N))) return false;
    if (ttsStop) return false;
    const int16_t *b = m.stBuf - m.stStart;  // b[absolute index]
    long pos = ana;
    if (m.stPrev >= 0) {
      long t0 = m.stPrev + HS;  // where the previous frame would naturally continue
      int64_t best = INT64_MIN;
      for (long p = max(m.stStart, ana - TOL); p <= ana + TOL; p++) {
        int64_t c = 0;
        for (int i = 0; i < HS; i += 2) c += (int32_t)b[t0 + i] * b[p + i];
        if (c > best) { best = c; pos = p; }
      }
    }
    for (int i = 0; i < N; i++) m.stOla[i] += b[pos + i] * hann[i];
    for (int i = 0; i < HS; i++) m.stOut[i] = (int16_t)constrain(lroundf(m.stOla[i]), -32768L, 32767L);
    memmove(m.stOla, m.stOla + HS, (N - HS) * sizeof(float));
    memset(m.stOla + (N - HS), 0, HS * sizeof(float));
    m.stOutN = HS; m.stOutPos = 0;
    m.stPrev = pos;
    m.stAna += HS * m.speed;
    long keep = min(lround(m.stAna) - TOL, m.stPrev + HS);  // what the next step still needs
    int drop = (int)(keep - m.stStart);
    if (drop > 1024) { memmove(m.stBuf, m.stBuf + drop, (m.stLen - drop) * sizeof(int16_t)); m.stLen -= drop; m.stStart += drop; }
  }
  out = m.stOut[m.stOutPos++];
  return true;
}

size_t mp3Source(int16_t *dst, size_t max, void *ctx) {  // tempo, then resampled linearly to 44.1 kHz
  Mp3Src &m = *(Mp3Src *)ctx;
  size_t n = 0;
  while (n < max) {
    while (m.frac >= 1.0f) {
      m.a = m.b;
      if (!stretchSample(m, m.b)) return n;
      m.frac -= 1.0f;
    }
    dst[n++] = m.a + (int16_t)((m.b - m.a) * m.frac);
    m.frac += (float)m.rate / EXAMPLE_SAMPLE_RATE;
  }
  return n;
}

// Speaks text with the fallback voice. Returns an error text, or "" when it was played (or stopped).
String speakFallback(const String &text) {
  fbN = fbSplit(text);
  if (!fbN) return "";
  fbReady = 0; fbFailed = false; fbDone = false;
  for (int i = 0; i < FB_MAX; i++) fbBuf[i] = nullptr;
  if (xTaskCreatePinnedToCore(fbDownloader, "ttsdl", 10240, nullptr, 2, nullptr, 1) != pdPASS) { fbDone = true; return "Zu wenig Speicher"; }
  while (!fbReady && !fbDone && !ttsStop) delay(10);
  String err;
  if (fbReady && !ttsStop) {
    Mp3Src *m = new (std::nothrow) Mp3Src;
    if (m) m->speed = cfg.rate / 100.0f;
    if (m && (m->dec = MP3InitDecoder())) {
      ttsState = 2;
      redrawNow = true;
      playPcm(mp3Source, m);
      MP3FreeDecoder(m->dec);
    } else err = "Zu wenig Speicher";
    delete m;
  } else if (!ttsStop) err = "Keine Stimme erreichbar";
  if (fbFailed && !ttsStop && !err.length() && fbReady < fbN) err = "Ausweichstimme abgebrochen";
  bool stop = ttsStop;
  ttsStop = true;  // let the downloader finish early
  while (!fbDone) delay(10);
  ttsStop = stop;
  for (int i = 0; i < FB_MAX; i++) { free(fbBuf[i]); fbBuf[i] = nullptr; }
  for (int i = 0; i < fbN; i++) fbPart[i] = String();
  return err;
}

void ttsRun(void *) {
  uint8_t *buf = nullptr;
  size_t len = 0;
  String err;
  if (ttsAlert) {
    ttsState = 2;
    redrawNow = true;
    if (ttsAlert == 2) playSiren(); else if (ttsAlert >= 3) playJingle(ttsAlert); else playAlert();
    ttsAlert = 0;
    if (ttsText.length() && !ttsStop) { ttsState = 1; redrawNow = true; delay(400); }
  }
  bool wasDown = piDown;
  bool usePi = ttsUrl.length() && (!cfg.fallback || !piDown || millis() - piDownAt > 60000);
  if (ttsText.length() && !ttsStop && usePi) {
    WiFiClient c;
    HTTPClient h;
    h.setConnectTimeout(3000);
    h.setTimeout(20000);
    h.useHTTP10(true);
    if (!h.begin(c, ttsUrl + "/tts?voice=" + urlEncode(ttsVoice) + "&text=" + urlEncode(ttsText))) err = "Adresse ungültig";
    else {
      int code = h.GET();
      int size = h.getSize();
      if (code != 200) err = code < 0 ? "Sprachdienst nicht erreichbar" : "Sprachdienst: Fehler " + String(code);
      else if (size <= 44 || size > 6000000) err = "Ungültige Antwort";
      else if (!(buf = (uint8_t *)ps_malloc(size))) err = "Zu wenig Speicher";
      else {
        auto *st = h.getStreamPtr();
        unsigned long last = millis();
        while ((int)len < size && !ttsStop && millis() - last < 8000) {
          int a = st->available();
          if (a <= 0) { delay(2); continue; }
          len += st->read(buf + len, min(a, size - (int)len));
          last = millis();
        }
        if ((int)len < size && !ttsStop) err = "Übertragung abgebrochen";
      }
      if (code < 0) { if (!piDown) Serial.println("Sprachdienst nicht erreichbar, Ausweichstimme"); piDown = true; piDownAt = millis(); }
      else if (!err.length()) piDown = false;
      h.end();
    }
  }
  // Google voice: the standard voice without a speech service, and the fallback when it is unreachable
  if (ttsText.length() && !ttsStop && (!ttsUrl.length() || (cfg.fallback && (!usePi || err.length())))) {
    if (err.length() && !wasDown) toast("Ausweichstimme aktiv");
    free(buf); buf = nullptr;
    err = speakFallback(ttsText);
  }
  if (err.length()) toast(err);
  if (buf && !err.length() && !ttsStop) {
    // find the "data" chunk of the RIFF/WAVE file (44.1 kHz, 16 bit, mono from the speech service)
    size_t pos = 12, dataAt = 0, dataLen = 0;
    while (pos + 8 <= len) {
      uint32_t sz = buf[pos + 4] | buf[pos + 5] << 8 | buf[pos + 6] << 16 | (uint32_t)buf[pos + 7] << 24;
      if (!memcmp(buf + pos, "data", 4)) { dataAt = pos + 8; dataLen = min((size_t)sz, len - dataAt); break; }
      pos += 8 + sz + (sz & 1);
    }
    if (dataAt) {
      ttsState = 2;
      redrawNow = true;
      WavSrc w{(const int16_t *)(buf + dataAt), dataLen / 2};
      playPcm(wavSource, &w);
    } else toast("Ungültige Antwort");
  }
  free(buf);
  ttsEndAt = millis();
  ttsState = 0;
  redrawNow = true;
  vTaskDelete(nullptr);
}

bool canSpeak() { return true; }  // the Google voice needs no setup

void speak(const String &text) {
  if (ttsState) { ttsStop = true; return; }  // second tap stops
  if (!canSpeak()) { toast("Kein Sprachdienst eingerichtet"); return; }
  if (WiFi.status() != WL_CONNECTED) { toast("Kein WLAN"); return; }
  ttsText = text; ttsUrl = cfg.tts; ttsVoice = cfg.voice;
  while (ttsUrl.endsWith("/")) ttsUrl.remove(ttsUrl.length() - 1);
  if (ttsUrl.length() && !ttsUrl.startsWith("http")) ttsUrl = "http://" + ttsUrl;
  ttsStop = false;
  ttsState = 1;
  redrawNow = true;
  xTaskCreatePinnedToCore(ttsRun, "tts", 8192, nullptr, 3, nullptr, 1);
}

void alertAndSpeak(const String &text, int kind) {  // warning tone (1), siren (2) or tune (3..5), then the text if there is one and a voice
  if (ttsState) return;
  bool say = text.length() && canSpeak() && WiFi.status() == WL_CONNECTED;
  ttsText = say ? text : String(""); ttsUrl = cfg.tts; ttsVoice = cfg.voice;
  while (ttsUrl.endsWith("/")) ttsUrl.remove(ttsUrl.length() - 1);
  if (ttsUrl.length() && !ttsUrl.startsWith("http")) ttsUrl = "http://" + ttsUrl;
  ttsStop = false;
  ttsAlert = kind;
  ttsState = 2;
  redrawNow = true;
  xTaskCreatePinnedToCore(ttsRun, "tts", 8192, nullptr, 3, nullptr, 1);
}

void stopSpeech() { if (ttsState) ttsStop = true; }

// ---------------- microphone: a noise wakes the display from standby ----------------
volatile float micMax = -96;           // loudest block since the web interface last asked, dB full scale
volatile unsigned long micLoudAt = 0;  // last time a noise crossed the wake threshold
float micThreshold() { return -16.0f - 5.0f * cfg.sens; }  // sensitivity 1 = loud noises only (-21 dB) .. 10 = very quiet (-66 dB); a quiet room is about -74 dB

void micTask(void *) {
  static int16_t s[1024];  // about 23 ms
  for (;;) {
    size_t n = i2s.readBytes((char *)s, sizeof s) / 2;
    if (!n) { delay(20); continue; }
    int64_t sum = 0, sq = 0;
    for (size_t i = 0; i < n; i++) { sum += s[i]; sq += (int32_t)s[i] * s[i]; }
    float mean = (float)sum / n, var = (float)sq / n - mean * mean;  // without the DC offset
    float db = 20 * log10f(sqrtf(max(var, 1.0f)) / 32768.0f);
    if (db > micMax) micMax = db;
    bool echo = ttsState || millis() - ttsEndAt < 1500;  // our own voice must not wake the display
    if (!echo && cfg.sens && db > micThreshold()) micLoudAt = millis();
  }
}

// ---------------- drawing helpers ----------------
int sc(float v, float s) { return (int)lroundf(v * s); }

uint32_t mixCol(uint32_t a, uint32_t b, float t) {
  int r = ((a >> 16) & 255) + lroundf((((b >> 16) & 255) - (int)((a >> 16) & 255)) * t);
  int g = ((a >> 8) & 255) + lroundf((((b >> 8) & 255) - (int)((a >> 8) & 255)) * t);
  int c = (a & 255) + lroundf(((b & 255) - (int)(a & 255)) * t);
  return (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)c;
}
uint32_t bgAt(int y) { return mixCol(C_TOP, C_BOT, constrain((float)y / (H - 1), 0.0f, 1.0f)); }  // background colour in row y
void fillBg(LGFX_Sprite *s) { for (int y = 0; y < H; y++) s->drawFastHLine(0, y, W, bgAt(y)); }
// C_AUTO as a colour behind something: the background gradient at that height
const uint32_t C_AUTO = 0xFFFFFFFF;
uint32_t under(uint32_t c, int y) { return c == C_AUTO ? bgAt(y) : c; }

void txt(const String &s, int x, int y, const lgfx::IFont *f, uint32_t col, textdatum_t d = textdatum_t::baseline_left) {
  G->setFont(f);
  G->setTextColor(col);
  G->setTextDatum(d);
  G->drawString(s.c_str(), x, y);
}
void txtC(const String &s, int cx, int y, const lgfx::IFont *f, uint32_t col) { txt(s, cx, y, f, col, textdatum_t::baseline_center); }
void txtR(const String &s, int rx, int y, const lgfx::IFont *f, uint32_t col) { txt(s, rx, y, f, col, textdatum_t::baseline_right); }
int tw(const String &s, const lgfx::IFont *f) { G->setFont(f); return G->textWidth(s.c_str()); }

void header(const String &title) {
  String clk = clockValid() ? hhmm(time(nullptr)) : String("--:--");
  txt(title, 14, 28, &fB17, C_LBL);
  if (tw(title, &fB17) + 12 + tw(clk, &fR17) <= LW) txtR(clk, XR, 28, &fR17, C_SEC);  // a long title (portrait) leaves out the time
}

void noData(const String &err) {
  txtC("Keine Daten", XC, 112 + DY, &fB20, C_LBL);
  txtC(err.length() ? err : String("wird geladen ..."), XC, 142 + DY, &fR14, C_SEC);
}

void ring(int x, int y, int r, int t, uint32_t col, uint32_t bg = C_AUTO) {  // degree sign etc.
  G->fillSmoothCircle(x, y, r, col);
  G->fillSmoothCircle(x, y, r - t, under(bg, y));
}

// SF-Symbols-like weather glyphs, base grid 16 x 16, scaled by s.
// ICON_BG: colour behind the icon (for the cut-outs), ICON_RAIN: colour of the rain strokes
uint32_t ICON_BG = C_AUTO, ICON_RAIN = C_SKY;
void cloud(int x, int y, float s, int pad, uint32_t col) {
  G->fillSmoothCircle(x + sc(4, s), y + sc(7, s), sc(3, s) + pad, col);
  G->fillSmoothCircle(x + sc(8.5, s), y + sc(4.5, s), sc(4.5, s) + pad, col);
  G->fillSmoothCircle(x + sc(12, s), y + sc(7, s), sc(3, s) + pad, col);
  G->fillRect(x + sc(4, s), y + sc(7, s) - pad, sc(8, s) + 1, sc(3, s) + 1 + 2 * pad, col);
}

void sun(int cx, int cy, float s) {
  int r = sc(2.6, s);
  G->fillSmoothCircle(cx, cy, r, C_YELLOW);
  for (int k = 0; k < 8; k++) {
    float a = k * PI / 4, c = cosf(a), n = sinf(a);
    float r1 = r + 1.6f * s, r2 = r1 + 1.8f * s;
    G->drawWideLine(cx + lroundf(c * r1), cy + lroundf(n * r1), cx + lroundf(c * r2), cy + lroundf(n * r2), max(0.8f, 0.35f * s), C_YELLOW);
  }
}

void moon(int cx, int cy, float s) {
  int r = sc(4.5, s);
  G->fillSmoothCircle(cx, cy, r, C_MOON);
  G->fillSmoothCircle(cx + sc(2.5, s), cy - sc(2, s), r, under(ICON_BG, cy));
}

void weatherIcon(int x, int y, float s, int code, bool day) {
  bool precip = (code >= 51 && code <= 67) || (code >= 80 && code <= 82);
  bool snow = (code >= 71 && code <= 77) || code == 85 || code == 86;
  bool storm = code >= 95, fog = code == 45 || code == 48;
  if (code <= 1) {
    if (day) sun(x + sc(8, s), y + sc(8, s), s); else moon(x + sc(8, s), y + sc(8, s), s);
    return;
  }
  if (code == 2) {  // sun behind cloud
    if (day) sun(x + sc(5.5, s), y + sc(5, s), s * 0.8f); else moon(x + sc(6, s), y + sc(5, s), s * 0.75f);
    cloud(x + sc(2, s), y + sc(4, s), s * 0.85f, max(2, sc(0.6, s)), under(ICON_BG, y + sc(9, s)));
    cloud(x + sc(2, s), y + sc(4, s), s * 0.85f, 0, C_CLOUD);
    return;
  }
  if (code == 3) { cloud(x, y + sc(3, s), s, 0, C_CLOUD); return; }
  cloud(x, y, s, 0, C_CLOUD);
  int y0 = y + sc(12, s), y1 = y + sc(15.5, s);
  float lw = max(1.0f, 0.45f * s);
  if (fog) {
    G->drawWideLine(x + sc(2, s), y0, x + sc(14, s), y0, lw, C_SEC);
    G->drawWideLine(x + sc(4, s), y1, x + sc(14, s), y1, lw, C_SEC);
  } else if (snow) {
    for (int i = 0; i < 3; i++) G->fillSmoothCircle(x + sc(4 + 4 * i, s), y + sc(i % 2 ? 14.5 : 13, s), max(1, sc(0.9, s)), C_LBL);
  } else if (storm) {
    int bx = x + sc(8, s);
    G->fillTriangle(bx + sc(1, s), y + sc(10, s), bx - sc(2.5, s), y + sc(14, s), bx + sc(0.5, s), y + sc(14, s), C_YELLOW);
    G->fillTriangle(bx + sc(1.5, s), y + sc(13, s), bx - sc(0.5, s), y + sc(13, s), bx - sc(1.5, s), y + sc(17, s), C_YELLOW);
  } else if (precip) {
    for (int i = 0; i < 3; i++) {
      int lx = x + sc(4.5 + 4 * i, s);
      G->drawWideLine(lx, y0, lx - sc(1.5, s), y1, lw, ICON_RAIN);
    }
  }
}

void arrowGlyph(int x, int base, bool up, uint32_t col) {  // 26 x 32 px arrow
  int top = base - 32;
  if (up) { G->fillTriangle(x, top + 14, x + 26, top + 14, x + 13, top, col); G->fillRect(x + 9, top + 13, 9, 19, col); }
  else { G->fillTriangle(x, base - 14, x + 26, base - 14, x + 13, base, col); G->fillRect(x + 9, top, 9, 19, col); }
}

// ---------------- pages ----------------
void rateRow(int base, bool up, float mbit) {
  arrowGlyph(14, base, up, up ? C_GREEN : C_SKY);
  String v = fmtNum(mbit, 1, false);
  txt(v, 54, base, &fB42, C_LBL);
  int ux = 54 + tw(v, &fB42) + 10;
  if (ux + tw("Mbit/s", &fR17) <= XR) txt("Mbit/s", ux, base, &fR17, C_SEC);
  else txt("Mbit/s", 54, base + 24, &fR17, C_SEC);  // narrow (portrait): unit below the number
}

void pageDsl() {
  header("DSL-Leitung");
  if (!dsl.has) return noData(dsl.err);
  rateRow(PT ? 120 : 105, false, dsl.down);
  rateRow(PT ? 220 : 178, true, dsl.up);
}

// ---- weather overview: current weather, details and the next four days on a blue gradient ----

// first font of the list in which s fits into w pixels (else the last one)
const lgfx::IFont *fitFont(const String &s, int w, const lgfx::IFont *a, const lgfx::IFont *b) { return tw(s, a) <= w ? a : b; }

void wxTile(int x, int y, int w, int h, int day) {
  G->fillSmoothRoundRect(x, y, w, h, 8, C_CELL);
  ICON_BG = C_CELL;
  struct tm d;
  localtime_r(&wx.dayT[day], &d);
  String name = WDAY[d.tm_wday], hi = deg(wx.dayHi[day]), lo = deg(wx.dayLo[day]);
  // icon left, day name above the high, the low beside it (if there is room)
  weatherIcon(x + 5, y + (h - 24) / 2 - 1, 1.5f, wx.dayCode[day], true);
  int tx = x + 33;
  txt(name, tx, y + (PT ? 15 : 17), &fB11, C_SEC);
  const lgfx::IFont *fh = fitFont(hi, x + w - 4 - tx, &fB14, &fB11);
  int yb = y + (PT ? 32 : 35);
  txt(hi, tx, yb, fh, C_LBL);
  int lx = tx + tw(hi, fh) + 6;
  if (lx + tw(lo, &fR14) <= x + w - 6) txt(lo, lx, yb, &fR14, C_SEC);
}

void pageWx() {
  String clk = clockValid() ? hhmm(time(nullptr)) : String("--:--");
  txt(cfg.place, 14, 28, &fB17, C_LBL);
  if (tw(cfg.place, &fB17) + 12 + tw(clk, &fR17) <= LW) txtR(clk, XR, 28, &fR17, C_SEC);
  if (clockValid()) {
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    txt(String(WDAY_LONG[t.tm_wday]) + ", " + t.tm_mday + ". " + MONTH[t.tm_mon], 14, PT ? 50 : 46, &fR11, C_SEC);
  }
  if (!wx.has) {
    txtC("Keine Daten", XC, 112 + DY, &fB20, C_LBL);
    txtC(wx.err.length() ? wx.err : String("wird geladen ..."), XC, 142 + DY, &fR14, C_SEC);
    return;
  }
  // current weather: icon left, big temperature right of it
  int iy = PT ? 62 : 54, tx = PT ? 96 : 104, tb = PT ? 112 : 104;
  weatherIcon(14, iy, 4.0f, wx.code, wx.isDay);
  String v = String(lroundf(wx.temp));
  txt(v, tx, tb, &fN49, C_LBL);
  ring(tx + tw(v, &fN49) + 10, tb - 42, 7, 3, C_LBL);
  String wt = weatherText(wx.code), feel = "gefühlt " + deg(wx.feel);
  String rain = wx.dayPop[0] >= 10 ? "Regen " + String(wx.dayPop[0]) + " %" : String("");
  String wind = "Wind " + String(lroundf(wx.wind)) + " km/h";
  String hilo = "H " + deg(wx.dayHi[0]) + "  T " + deg(wx.dayLo[0]);
  if (PT) {
    txt(wt, 14, 150, fitFont(wt, LW, &fB17, &fB14), C_LBL);
    String l1 = feel + "   " + hilo, l2 = rain.length() ? rain + "   " + wind : wind;
    txt(l1, 14, 172, fitFont(l1, LW, &fR14, &fR11), C_TXT);
    txt(l2, 14, 192, fitFont(l2, LW, &fR14, &fR11), C_SEC);
  } else {
    txt(wt, tx + 2, 128, fitFont(wt, XR - tx - 2, &fB14, &fB11), C_LBL);
    // "gefühlt" and wind right-aligned beside the temperature, if the temperature leaves room
    int colW = max(tw(feel, &fR14), tw(wind, &fR14));
    bool side = tx + tw(v, &fN49) + 30 <= XR - colW;
    if (side) {
      txtR(feel, XR, 78, &fR14, C_TXT);
      txtR(wind, XR, 100, &fR14, C_SEC);
    }
    String line = hilo;
    if (rain.length()) line += "   " + rain;
    if (!side) {
      if (tw(line + "   " + feel, &fR11) <= LW) line += "   " + feel;
      if (tw(line + "   " + wind, &fR11) <= LW) line += "   " + wind;
    }
    txt(line, 14, 148, &fR11, C_SEC);
  }
  // the next four days as tiles: landscape in a row, portrait 2 x 2
  if (PT) {
    int w = (LW - 6) / 2, h = 37, y0 = 202;
    for (int i = 0; i < 4; i++) wxTile(14 + (i % 2) * (w + 6), y0 + (i / 2) * (h + 4), w, h, i + 1);
  } else {
    int w = (LW - 3 * 6) / 4, h = 42, y0 = 156;
    for (int i = 0; i < 4; i++) wxTile(14 + i * (w + 6), y0, w, h, i + 1);
  }
  ICON_BG = C_AUTO;
}

// precipitation of the next 6 hours as bars (15 min each)
void rainBars(int x0, int y1, int w, int h) {
  if (!wx.has || !clockValid()) return;
  long c = max(0L, (long)((time(nullptr) - wx.rainT0) / 900));
  const int N = 24;
  int bw = w / N;
  for (int i = 0; i < N && c + i < wx.rainN; i++) {
    int v = wx.rain[c + i];
    int bh = v ? max(3, min(h, v * h / 30)) : 1;  // 3 mm per 15 min fills the chart
    G->fillRect(x0 + i * bw, y1 - bh, bw - 2, bh, v ? C_SKY : C_TER);
  }
  txt("jetzt", x0, y1 + 14, &fR11, C_SEC);
  txtR("+6 Std.", x0 + w - 2, y1 + 14, &fR11, C_SEC);
}

void pageRain() {
  header("Regen");
  time_t at;
  int st = rainState(at);
  if (st < 0) return noData(wx.err);
  if (st == 0) {
    txt("Trocken", 14, 90, &fB35, C_LBL);
    txt("Kein Regen in den", 14, 128, PT ? &fR14 : &fR17, C_SEC);
    txt("nächsten 24 Stunden", 14, 152, PT ? &fR14 : &fR17, C_SEC);
    if (PT) weatherIcon(XC - 40, 176, 5.0f, wx.code <= 2 ? wx.code : 3, wx.isDay);
    else weatherIcon(222, 44, 5.0f, wx.code <= 2 ? wx.code : 3, wx.isDay);
    return;
  }
  if (st == 2 && at == 0) {
    txt("Es regnet", 14, 90, &fB35, C_LBL);
    txt("Kein Ende in den", 14, 128, PT ? &fR14 : &fR17, C_SEC);
    txt("nächsten 24 Stunden", 14, 152, PT ? &fR14 : &fR17, C_SEC);
    if (PT) weatherIcon(XC - 40, 176, 5.0f, 61, true);
    else weatherIcon(222, 44, 5.0f, 61, true);
    return;
  }
  txt(st == 1 ? "Regen erwartet in" : "Regen hört auf in", 14, 62, &fR17, C_SEC);
  String d = duration(at - time(nullptr));
  txt(d, 14, 112, &fB42, C_LBL);
  txt("Std.", 14 + tw(d, &fB42) + 8, 112, &fR17, C_SEC);
  txt("ca. " + hhmm(at) + " Uhr", 14, 144, &fR17, C_LBL);
  if (PT) { weatherIcon(XC - 34, 160, 4.2f, st == 1 ? 61 : 2, true); rainBars(14, 262, LW, 24); }
  else { weatherIcon(236, 48, 4.2f, st == 1 ? 61 : 2, true); rainBars(14, 184, 292, 24); }
}

void pageDep() {
  if (cfg.depTitle.length()) {  // operator name as a logo badge
    int w = tw(cfg.depTitle, &fB17) + 16;
    G->fillSmoothRoundRect(14, 8, w, 28, 6, C_RED);
    txt(cfg.depTitle, 22, 29, &fB17, C_LBL);
    txtR(clockValid() ? hhmm(time(nullptr)) : String("--:--"), XR, 28, &fR17, C_SEC);
  } else header("Abfahrten");
  if (cfg.nStops == 0) {
    txtC("Keine Haltestelle", XC, 112 + DY, &fB20, C_LBL);
    txtC("in " + String(HOSTNAME) + ".local einrichten", XC, 142 + DY, &fR14, C_SEC);
    return;
  }
  bool any = false;
  for (int i = 0; i < cfg.nStops; i++) any |= deps[i].has;
  if (!any) return noData(deps[0].err);
  // with a walk to the stop: "Losgehen in 3 Min." for the next departure that can still be reached, below the title
  bool walk = depLead() > 0 && clockValid();
  if (walk) {
    time_t t;
    int st;
    if (nextLeave(t, st)) {
      long m = (t - depLead() - time(nullptr)) / 60;
      String go = m <= 0 ? String("Jetzt losgehen!") : "Losgehen in " + String(m) + " Min.";
      // which train: "· 9 um 13:33", narrow (portrait) "· Linie 9" or "· 13:33"
      const String &ln = cfg.stops[st].line;
      String full = go + "  \xC2\xB7  " + (ln.length() ? ln + " um " : String("um ")) + hhmm(t);
      String mid = go + "  \xC2\xB7  " + (ln.length() ? "Linie " + ln : hhmm(t));
      if (tw(full, &fB14) + 20 <= LW) go = full;
      else if (tw(mid, &fB14) + 20 <= LW) go = mid;
      bool now = m <= 1;  // hurry: orange
      G->fillSmoothRoundRect(14, 38, tw(go, &fB14) + 20, 24, 12, now ? C_ORANGE : C_CELL2);
      txt(go, 24, 55, &fB14, now ? C_INK : C_LBL);
    }
  }
  // portrait: name on the first line, departure times on the second; the "Losgehen" line pushes the rows down a little
  int gap, top;
  if (PT) { gap = cfg.nStops <= 2 ? 96 : walk ? 72 : 78; top = cfg.nStops <= 2 ? (walk ? 110 : 96) : walk ? 94 : 80; }
  else { gap = cfg.nStops <= 2 ? 62 : walk ? 50 : 52; top = cfg.nStops <= 2 ? (walk ? 100 : 92) : walk ? 90 : 82; }
  for (int i = 0; i < cfg.nStops; i++) {
    int base = top + i * gap;
    const Stop &s = cfg.stops[i];
    String ln = s.line.length() ? s.line : String("?");
    int bw = max(40, tw(ln, &fB20) + 14);
    G->fillSmoothRoundRect(14, base - 26, bw, 34, 6, C_LBL);
    txtC(ln, 14 + bw / 2, base, &fB20, C_INK);
    time_t t[2];
    int n = depShown(i, t, 2);  // the next two you still catch when you leave now
    String t1 = n ? hhmm(t[0]) : String(deps[i].has ? "-" : "?"), t2 = n > 1 ? hhmm(t[1]) : String("");
    const uint32_t c1 = C_LBL, c2 = C_SEC;
    int w2 = t2.length() ? tw(t2, &fR17) + 10 : 0;
    int w1 = tw(t1, &fB20);
    if (PT) {
      txt(t1, 14 + bw + 8, base + 32, &fB20, c1);
      if (w2) txt(t2, 14 + bw + 8 + w1 + 12, base + 31, &fR17, c2);
      w1 = w2 = 0;  // the name gets the whole line
    } else {
      if (w2) txtR(t2, XR, base - 1, &fR17, c2);
      txtR(t1, XR - w2, base, &fB20, c1);
    }
    // stop name, abbreviated with a period if it does not fit
    String nm = s.name;
    int room = XR - w2 - w1 - 10 - (14 + bw + 8);
    const lgfx::IFont *nf = tw(nm, &fR17) <= room ? &fR17 : &fR14;  // long names: smaller font first
    if (tw(nm, nf) > room) {
      while (nm.length() > 1 && tw(nm + ".", nf) > room) {
        int cut = nm.length() - 1;
        while (cut > 0 && (nm[cut] & 0xC0) == 0x80) cut--;
        nm = nm.substring(0, cut);
        nm.trim();
      }
      if (!nm.endsWith(".")) nm += ".";
    }
    txt(nm, 14 + bw + 8, base - 1, nf, C_LBL);
  }
}

void binGlyph(int x, int base, uint32_t col) {  // 22 x 28 px waste bin
  int top = base - 28;
  G->fillRect(x + 7, top, 8, 3, col);                     // handle
  G->fillSmoothRoundRect(x, top + 3, 22, 5, 2, col);      // lid
  G->fillSmoothRoundRect(x + 2, top + 9, 18, 19, 3, col); // body
  G->fillRect(x + 7, top + 12, 2, 12, bgAt(top + 18));
  G->fillRect(x + 13, top + 12, 2, 12, bgAt(top + 18));
}

void pageWaste() {
  header("Müllabfuhr");
  if (!cfg.wStreet.length()) {
    txtC("Keine Adresse", XC, 112 + DY, &fB20, C_LBL);
    txtC("in " + String(HOSTNAME) + ".local einrichten", XC, 142 + DY, &fR14, C_SEC);
    return;
  }
  if (!waste.has) return noData(waste.err);
  const uint32_t BIN_COL[WASTE_N] = {0x8E8E93, C_YELLOW, C_SKY};
  for (int k = 0; k < WASTE_N; k++) {
    int base = PT ? 78 + k * 76 : 86 + k * 50;
    binGlyph(14, base, BIN_COL[k]);
    txt(WASTE_NAME[k], 48, base - 4, &fR17, C_LBL);
    long day = nextCollection(k);
    String t = collectionText(day);
    int w = tw(t, &fB20);
    bool soon = day && day - today() <= 1;  // today / tomorrow: pill as a reminder
    if (PT) {  // portrait: the date below the name
      if (soon) { G->fillSmoothRoundRect(40, base + 4, w + 20, 34, 17, C_ORANGE); txt(t, 50, base + 29, &fB20, C_INK); }
      else txt(t, 48, base + 30, &fB20, C_LBL);
    } else if (soon) {
      G->fillSmoothRoundRect(XR - w - 20, base - 30, w + 20, 34, 17, C_ORANGE);
      txtR(t, XR - 10, base - 5, &fB20, C_INK);
    } else txtR(t, XR, base - 4, &fB20, C_LBL);
  }
}

void labelValue(int base, const char *label, const String &value) {
  if (tw(label, &fR14) + 12 + tw(value, &fB17) > LW) {  // too narrow (portrait): label above the value
    txt(label, 14, base - 20, &fR14, C_SEC);
    txt(value, 14, base, &fB17, C_LBL);
    return;
  }
  txt(label, 14, base, &fR14, C_SEC);
  txtR(value, XR, base, &fB17, C_LBL);
}

void pageNet() {
  header("Internet");
  if (!net.has) return noData(net.err);
  if (!net.online) {
    txt("Offline", 14, 100, &fB35, C_RED);
    labelValue(150 + DY, "seit", net.since ? hhmm(net.since) + " Uhr" : String("?"));
    return;
  }
  String v = net.ms >= 0 ? String(net.ms) : String("-");
  txt(v, 14, 104, &fN49, C_LBL);
  txt("ms", 14 + tw(v, &fN49) + 8, 104, &fR17, C_SEC);
  if (net.n > 1) {  // last 30 measurements (15 minutes)
    // landscape: beside the number; portrait: a full-width chart below it
    int first = net.n > 30 ? net.n - 30 : 0, y1 = PT ? 178 : 104, hgt = PT ? 56 : 54, step = PT ? 7 : 5;
    uint16_t hi = 30;
    for (int i = first; i < net.n; i++) hi = max(hi, net.hist[i]);
    for (int i = first; i < net.n; i++) {
      int x = XR - 4 - (net.n - 1 - i) * step;
      int bh = max(2, (int)net.hist[i] * hgt / hi);
      G->fillRect(x, y1 - bh + 1, step - 1, bh, net.hist[i] > 80 ? C_ORANGE : C_GREEN);
    }
  }
  if (clockValid() && net.since) {
    time_t out = net.lastOut ? net.lastOut : net.since;
    labelValue(PT ? 224 : 150, "Letzter Ausfall", whenText(out));
    labelValue(PT ? 270 : 184, "Online seit", spanText(time(nullptr) - net.since));
  }
}

// word wrap into at most maxLines lines of width w; words may break after a hyphen.
// Returns false if the text did not fit (also when a single piece is wider than the line).
bool wrap(const String &text, int w, int maxLines, String *lines, int &count, const lgfx::IFont *f) {
  auto Wd = [&](const String &t) { return tw(t, f); };
  count = 0;
  String line;
  bool fits = true;
  int i = 0, n = text.length();
  while (i < n) {
    while (i < n && text[i] == ' ') i++;
    if (i >= n) break;
    int j = i;
    while (j < n && text[j] != ' ') j++;
    String word = text.substring(i, j);
    i = j;
    bool glue = false;  // piece continues the previous one without a space
    while (word.length()) {
      String piece = word;
      int h = word.indexOf('-');
      if (Wd(word) > w && h > 0 && h < (int)word.length() - 1) piece = word.substring(0, h + 1);
      word = word.substring(piece.length());
      if (Wd(piece) > w) fits = false;
      String t = line.length() ? line + (glue ? "" : " ") + piece : piece;
      if (Wd(t) <= w || !line.length()) line = t;
      else {
        if (count == maxLines - 1) {  // last line: cut with "..."
          while (line.length() && Wd(line + " ...") > w) {
            int sp = line.lastIndexOf(' ');
            line = sp > 0 ? line.substring(0, sp) : String("");
          }
          lines[count++] = line + " ...";
          return false;
        }
        lines[count++] = line;
        line = piece;
      }
      glue = true;
    }
  }
  if (line.length() && count < maxLines) lines[count++] = line;
  return fits;
}

void pageNews(int k) {
  txt("Welt", 14, 28, &fB17, C_LBL);
  String right = String(k + 1) + "/" + NEWS_N + (k < news.n && news.time[k].length() ? "   " + news.time[k] : String(""));
  txtR(right, XR, 28, &fR17, C_SEC);
  if (!news.has || k >= news.n) return noData(news.err);
  // the largest font in which the whole headline fits, extra height spread as line spacing, block centred
  static const lgfx::IFont *const FONTS[] = {&fB30, &fB25, &fB20, &fB17, &fB14};
  const int NF = 5, TOP = 40, BOTTOM = H - 42;
  String lines[8];
  int n = 0, asc = 0, lh = 0;
  for (int f = 0; f < NF; f++) {
    G->setFont(FONTS[f]);
    int fh = G->fontHeight();
    asc = fh * 3 / 4;
    lh = fh + 4;
    int maxLines = min(8, (BOTTOM - TOP + 4) / lh);
    if (maxLines < 1) continue;
    if (wrap(news.title[k], LW, maxLines, lines, n, FONTS[f]) || f == NF - 1) {
      int block = (n - 1) * lh + fh, spare = BOTTOM - TOP - block;
      if (n > 1 && spare > 0) { int add = min(spare / (n - 1), lh / 3); lh += add; spare -= add * (n - 1); }
      int y = TOP + max(0, spare / 2) + asc;
      for (int i = 0; i < n; i++, y += lh) txt(lines[i], 14, y, FONTS[f], C_LBL);
      return;
    }
  }
}

// headline (bold) and text (regular) in the largest font pair that fits between top and bottom
bool fitBlock(const String &head, const String &body, const lgfx::IFont *const *hf, const lgfx::IFont *const *bf, int nf, int top, int bottom,
              uint32_t headCol, uint32_t bodyCol) {
  String hl[6], bl[16];
  for (int f = 0; f < nf; f++) {
    // u8g2 fonts report the full glyph box (accents, descenders): 80 % of it is a comfortable line pitch
    G->setFont(hf[f]); int hh = G->fontHeight(), hlh = hh * 4 / 5 + 1;
    G->setFont(bf[f]); int bh = G->fontHeight(), blh = bh * 4 / 5;
    int nh = 0, nb = 0;
    bool ok = wrap(head, LW, PT ? 6 : 4, hl, nh, hf[f]);
    int used = nh * hlh, gap = body.length() ? 8 : 0;
    int maxB = min(16, (bottom - top - used - gap) / blh);
    if (body.length()) ok = ok && maxB > 0 && wrap(body, LW, max(1, maxB), bl, nb, bf[f]);
    if (!ok && f < nf - 1) continue;
    int total = used + (nb ? gap + nb * blh : 0);
    int y = top + max(0, (bottom - top - total) / 3);  // a little above the middle
    for (int i = 0; i < nh; i++) txt(hl[i], 14, y + hlh * 3 / 4 + i * hlh, hf[f], headCol);
    y += used + gap;
    for (int i = 0; i < nb; i++) txt(bl[i], 14, y + blh * 3 / 4 + i * blh, bf[f], bodyCol);
    return ok;  // false: the text was cut
  }
  return false;
}

void pageNewsDetail(int k) {  // after a tap on a headline: headline and teaser of the article
  txt("Welt", 14, 28, &fB17, C_LBL);
  txtR(String(k + 1) + "/" + NEWS_N + (news.time[k].length() ? "   " + news.time[k] : String("")), XR, 28, &fR17, C_SEC);
  static const lgfx::IFont *const HF[] = {&fB20, &fB17, &fB14, &fB14, &fB11};
  static const lgfx::IFont *const BF[] = {&fR17, &fR17, &fR17, &fR14, &fR11};
  String body = news.text[k].length() ? news.text[k] : String("Zu dieser Meldung gibt es keinen weiteren Text.");
  fitBlock(news.title[k], body, HF, BF, 5, 40, H - 42, C_LBL, C_SEC);
}

// Breaking news and warnings: when the text does not fit next to the headline, a text view shows all of it in parts.
bool brkCut = false, ninaCut = false;
int textPart = 0;  // part of the text view being shown (detailPage == the page)
const int TEXT_TOP = 44, TEXT_MAX = 96;
int textBottom() { return H - 38; }

int textLines(const String &t, String *lines) {
  int n;
  wrap(t, LW, TEXT_MAX, lines, n, &fR14);
  return n;
}
int textPitch() { G->setFont(&fR14); return G->fontHeight() * 4 / 5 + 2; }
int textParts(const String &t) {  // called often from the loop: remembers the last result
  static String lines[TEXT_MAX], lastT;
  static int lastN = 1, lastW = 0;
  if (t == lastT && W == lastW) return lastN;
  int per = (textBottom() - TEXT_TOP) / textPitch();
  lastT = t; lastW = W;
  lastN = max(1, (textLines(t, lines) + per - 1) / per);
  return lastN;
}
void textView(const String &t, int part) {  // part 0.., "2/3" goes into the header
  static String lines[TEXT_MAX];
  int n = textLines(t, lines), lh = textPitch(), per = (textBottom() - TEXT_TOP) / lh;
  for (int i = part * per, y = TEXT_TOP + lh * 3 / 4; i < n && i < (part + 1) * per; i++, y += lh) txt(lines[i], 14, y, &fR14, C_LBL);
}
// the beginning of a long text for the headline view: whole sentences up to about 150 bytes, so it stays large
String lead(const String &t) {
  const int MAX = 150;
  if (t.length() <= MAX) return t;
  int cut = -1;
  for (int i = 30; i < MAX && i < (int)t.length() - 1; i++)
    if ((t[i] == '.' || t[i] == '!' || t[i] == '?') && t[i + 1] == ' ') cut = i + 1;
  if (cut > 0) return t.substring(0, cut);
  int sp = t.lastIndexOf(' ', MAX - 10);
  return t.substring(0, sp > 0 ? sp : MAX - 10) + " ...";
}

String partLabel(const String &t) { int n = textParts(t); return n > 1 ? String(textPart + 1) + "/" + n : String(""); }

void pageBreaking() {
  int w = tw("EILMELDUNG", &fB14) + 20;
  G->fillSmoothRoundRect(14, 10, w, 26, 7, C_RED);
  txt("EILMELDUNG", 24, 29, &fB14, C_LBL);
  txtR(detailPage == P_BREAK ? partLabel(brk.text) : brk.time, XR, 29, &fR17, C_SEC);
  if (!brk.active) { txtC("Keine Eilmeldung", XC, 120 + DY, &fB20, C_SEC); return; }
  static const lgfx::IFont *const HF[] = {&fB25, &fB20, &fB17, &fB14, &fB11};
  static const lgfx::IFont *const BF[] = {&fR17, &fR17, &fR14, &fR14, &fR11};
  if (detailPage == P_BREAK && brk.text.length()) { textView(brk.text, textPart); return; }
  String ld = lead(brk.text);
  brkCut = !fitBlock(brk.title, ld, HF, BF, 5, 46, H - 42, C_LBL, C_SEC) || ld.length() < brk.text.length();
}

void pageNina() {
  int r = sevRank(nina.sev);
  uint32_t col = r >= 3 ? C_RED : r == 2 ? C_ORANGE : C_YELLOW;
  String badge = r == 4 ? "AKUTE GEFAHR" : r >= 2 ? "WARNUNG" : "HINWEIS";
  int w = tw(badge, &fB14) + 20;
  G->fillSmoothRoundRect(14, 10, w, 26, 7, col);
  txt(badge, 24, 29, &fB14, r >= 3 ? C_LBL : C_INK);
  if (!nina.active) { txtC("Keine Warnung", XC, 120 + DY, &fB20, C_SEC); return; }
  String right = detailPage == P_NINA ? partLabel(nina.text) : nina.time;
  if (nina.n > 1) right = "+" + String(nina.n - 1) + "   " + right;
  String src = nina.provider;
  if (tw(src + "  " + right, &fR14) + w + 24 > LW) src = "";
  txtR((src.length() ? src + "  " : String("")) + right, XR, 29, &fR14, C_SEC);
  static const lgfx::IFont *const HF[] = {&fB20, &fB17, &fB14, &fB14, &fB11};
  static const lgfx::IFont *const BF[] = {&fR17, &fR14, &fR14, &fR11, &fR11};
  if (detailPage == P_NINA && nina.text.length()) { textView(nina.text, textPart); return; }
  String ld = lead(nina.text);
  ninaCut = !fitBlock(nina.head, ld, HF, BF, 5, 44, H - 40, C_LBL, C_SEC) || ld.length() < nina.text.length();
}

// portrait: name and price, symbol and change, below them the intraday chart over the full width
void listRowPortrait(const Quote &q, int k, int top) {
  if (k % 3) G->drawFastHLine(14, top - 4, LW, C_CELL2);
  String price = q.has ? fmtNum(q.price, 2, true) : String("");
  int room = LW - (price.length() ? tw(price, &fB17) + 10 : 0);
  String nm = cfg.symName[k];
  const lgfx::IFont *nf = tw(nm, &fB17) <= room ? &fB17 : &fB14;
  while (nm.length() > 1 && tw(nm, nf) > room) { nm.remove(nm.length() - 1); nm.trim(); }
  txt(nm, 14, top + 16, nf, C_LBL);
  txt(cfg.sym[k] + (q.cur.length() ? "  " + q.cur : String("")), 14, top + 34, &fR11, C_SEC);
  if (!q.has) { txtR(q.err.length() ? q.err : String("lädt ..."), XR, top + 34, &fR14, C_SEC); return; }
  double c = pct(q);
  uint32_t col = c >= 0 ? C_GREEN : C_RED;
  txtR(price, XR, top + 16, &fB17, C_LBL);
  String ct = pctText(c);
  int cw = tw(ct, &fR14);
  if (c >= 0) G->fillTriangle(XR - cw - 15, top + 33, XR - cw - 5, top + 33, XR - cw - 10, top + 25, col);
  else G->fillTriangle(XR - cw - 15, top + 25, XR - cw - 5, top + 25, XR - cw - 10, top + 33, col);
  txtR(ct, XR, top + 34, &fR14, col);
  sparkline(q, 14, top + 42, LW, 28, col);
}

// three shares or ETFs: name and symbol, intraday chart, price and change since yesterday
void pageList(int p) {
  header(p == P_STOCKS ? "Aktien" : "ETFs");
  int first = p == P_STOCKS ? 0 : 3;
  bool any = false;
  for (int k = first; k < first + 3; k++) any |= quotes[k].has;
  if (!any) return noData(quotes[first].err);
  for (int k = first; k < first + 3; k++) {
    const Quote &q = quotes[k];
    if (PT) { listRowPortrait(q, k, 42 + (k - first) * 80); continue; }
    int top = 42 + (k - first) * 54;
    if (k > first) G->drawFastHLine(14, top - 2, LW, C_CELL2);
    String nm = cfg.symName[k];
    const int ROOM = 118;
    const lgfx::IFont *nf = tw(nm, &fB17) <= ROOM ? &fB17 : &fB14;
    while (nm.length() > 1 && tw(nm, nf) > ROOM) { nm.remove(nm.length() - 1); nm.trim(); }
    txt(nm, 14, top + 22, nf, C_LBL);
    txt(cfg.sym[k] + (q.cur.length() ? "  " + q.cur : String("")), 14, top + 42, &fR11, C_SEC);
    if (!q.has) { txtR(q.err.length() ? q.err : String("lädt ..."), 306, top + 30, &fR14, C_SEC); continue; }
    double c = pct(q);
    uint32_t col = c >= 0 ? C_GREEN : C_RED;
    sparkline(q, 140, top + 6, 70, 38, col);
    txtR(fmtNum(q.price, 2, true), 306, top + 22, &fB17, C_LBL);
    String ct = pctText(c);
    int cw = tw(ct, &fR14);
    if (c >= 0) G->fillTriangle(306 - cw - 15, top + 41, 306 - cw - 5, top + 41, 306 - cw - 10, top + 33, col);
    else G->fillTriangle(306 - cw - 15, top + 33, 306 - cw - 5, top + 33, 306 - cw - 10, top + 41, col);
    txtR(ct, 306, top + 42, &fR14, col);
  }
}

void pageJoke() {
  header("Witz des Tages");
  String a, b;
  jokeToday(a, b);
  static const lgfx::IFont *const HF[] = {&fR20, &fR17, &fR17, &fR14, &fR11};
  static const lgfx::IFont *const BF[] = {&fB20, &fB17, &fB14, &fB14, &fB11};
  fitBlock(a, b, HF, BF, 5, 42, H - 40, C_LBL, C_YELLOW);
}

void pageQuote() {
  header("Zitat des Tages");
  String q, src;
  quoteToday(q, src);
  static const lgfx::IFont *const HF[] = {&fR20, &fR17, &fR17, &fR14, &fR11};
  static const lgfx::IFont *const BF[] = {&fR14, &fR14, &fR11, &fR11, &fR11};
  fitBlock("\xC2\xBB" + q + "\xC2\xAB", src, HF, BF, 5, 42, H - 40, C_LBL, C_SEC);  // »quote«
}

// ---- Geburtstag ----
LGFX_Sprite photo(&tft);  // the decoded photo, kept until another person or orientation is shown
long photoKey = -1;

bool jpgSize(const uint8_t *b, size_t n, int &w, int &h) {  // from the frame header (SOF0..SOF2)
  for (size_t i = 2; i + 9 < n;) {
    if (b[i] != 0xFF) return false;
    uint8_t m = b[i + 1];
    int len = b[i + 2] << 8 | b[i + 3];
    if (m >= 0xC0 && m <= 0xC2) { h = b[i + 5] << 8 | b[i + 6]; w = b[i + 7] << 8 | b[i + 8]; return w > 0 && h > 0; }
    i += 2 + len;
  }
  return false;
}

// the photo fills the box (cut at the sides or below, faces are usually in the upper part); without one: the initials
void promiPhoto(int k, int i, int x, int y, int w, int h) {
  long key = ((promi.day % 100000) * 8 + k) * 4 + (PT ? 1 : 0) + (promi.img[k] ? 2 : 0);
  if (photoKey != key || photo.width() != w) {
    photo.deleteSprite();
    photo.setPsram(true);
    photo.setColorDepth(16);
    if (!photo.createSprite(w, h)) { photoKey = -1; return; }
    photo.fillScreen(C_CELL);
    int iw, ih;
    bool ok = false;
    if (promi.img[k] && jpgSize(promi.img[k], promi.len[k], iw, ih)) {
      float z = max((float)w / iw, (float)h / ih);
      int dx = (w - (int)lroundf(iw * z)) / 2, dy = -(int)lroundf((ih * z - h) * 0.2f);
      ok = photo.drawJpg(promi.img[k], promi.len[k], dx, dy, 0, 0, 0, 0, z, z);
    }
    if (!ok) {  // initials on a grey card
      String nm = promiField(i, 1), ini;
      ini += nm[0];
      int sp = nm.lastIndexOf(' ');
      if (sp > 0 && sp + 1 < (int)nm.length()) ini += nm[sp + 1];
      photo.setFont(&fB35);
      photo.setTextColor(C_SEC);
      photo.setTextDatum(textdatum_t::middle_center);
      photo.drawString(ini.c_str(), w / 2, h / 2);
    }
    photoKey = key;
  }
  photo.pushSprite(G, x, y);
  // rounded corners: cover the corners of the picture with the background
  const int r = 10;
  for (int c = 0; c < 4; c++) {
    int cx = c & 1 ? x + w - r : x + r - 1, cy = c & 2 ? y + h - r : y + r - 1;
    for (int yy = 0; yy < r; yy++)
      for (int xx = 0; xx < r; xx++) {
        int px = c & 1 ? cx + xx : cx - xx, py = c & 2 ? cy + yy : cy - yy;
        if (xx * xx + yy * yy > r * r) G->drawPixel(px, py, bgAt(py));
      }
  }
}

void pagePromi() {
  int n = promiCount();
  txt("Geburtstag", 14, 28, &fB17, C_LBL);
  if (n > 1) txtR(String(promiShow % n + 1) + "/" + n, XR, 28, &fR17, C_SEC);
  if (!clockValid()) return noData("");
  if (!n) { txtC("Heute keine Promis", XC, 120 + DY, &fB20, C_SEC); return; }
  int k = promiShow % n, i = promiFirst() + k;
  String name = promiField(i, 1), desc = promiField(i, 2), age = "wird heute " + String(promiAge(i));
  String nl[2], dl[4];
  int nn, nd;
  if (PT) {  // photo on top, centred; name, age and description below
    const int pw = 128, ph = 160;
    promiPhoto(k, i, XC - pw / 2, 40, pw, ph);
    const lgfx::IFont *nf = tw(name, &fB17) <= LW ? &fB17 : &fB14;
    wrap(name, LW, 2, nl, nn, nf);
    int y = 222;
    for (int j = 0; j < nn; j++, y += 18) txtC(nl[j], XC, y, nf, C_LBL);
    txtC(age, XC, y + 1, &fR14, C_YELLOW);
    y += 19;
    wrap(desc, LW, nn > 1 ? 1 : 2, dl, nd, &fR11);
    for (int j = 0; j < nd; j++, y += 15) txtC(dl[j], XC, y, &fR11, C_SEC);
    return;
  }
  const int pw = 120, ph = 152, tx = 148, tw0 = XR - tx;  // landscape: photo left, text right
  promiPhoto(k, i, 14, 42, pw, ph);
  const lgfx::IFont *nf = tw(name, &fB20) <= tw0 ? &fB20 : &fB17;
  wrap(name, tw0, 2, nl, nn, nf);
  int y = 64;
  for (int j = 0; j < nn; j++, y += 24) txt(nl[j], tx, y, nf, C_LBL);
  txt(age, tx, y + 2, &fR17, C_YELLOW);
  y += 28;
  const lgfx::IFont *df = &fR14;
  if (!wrap(desc, tw0, nn > 1 ? 3 : 4, dl, nd, df)) { df = &fR11; wrap(desc, tw0, nn > 1 ? 4 : 5, dl, nd, df); }
  for (int j = 0; j < nd; j++, y += df == &fR14 ? 19 : 16) txt(dl[j], tx, y, df, C_SEC);
}

// ---- Bilderrahmen ----
LGFX_Sprite frame(&tft);  // the decoded photo, kept while it is shown
long frameKey = -1;
String frameErr;

// The photo fills the whole screen (no page dots, no "Vorlesen" button). If its shape is far from the screen's (a landscape photo on the portrait
// display), it is shown whole with black edges instead of losing most of it.
void pagePhoto() {
  int n = photos.size();
  if (!n) {
    header("Bilderrahmen");
    txtC(sdOk ? "Keine Fotos" : "Keine Speicherkarte", XC, 112 + DY, &fB20, C_LBL);
    txtC(sdOk ? "im Ordner Photos" : "eingesteckt", XC, 142 + DY, &fR14, C_SEC);
    return;
  }
  int k = photoShow % n, w = W, h = H;  // the whole screen: this page has no footer
  long key = ((long)(photosVer % 100000) * 1000 + k) * 2 + (PT ? 1 : 0);
  if (key != frameKey || frame.width() != w || frame.height() != h) {
    frameKey = key;
    frameErr = "";
    if (frame.width() != w || frame.height() != h) {
      frame.deleteSprite();
      frame.setPsram(true);
      frame.setColorDepth(16);
      if (!frame.createSprite(w, h)) { frameKey = -1; return; }
    }
    frame.fillScreen(C_INK);
    uint8_t *buf = nullptr;
    size_t len = 0;
    File f = SD_MMC.open(String(PHOTO_DIR) + "/" + photos[k]);
    if (!f) frameErr = "Foto nicht lesbar";
    else if (f.size() > 6UL * 1048576) frameErr = "Foto zu groß";
    else if (!(buf = (uint8_t *)ps_malloc(f.size()))) frameErr = "Zu wenig Speicher";
    else len = f.read(buf, f.size());
    if (f) f.close();
    int iw, ih;
    if (buf && !frameErr.length()) {
      if (!jpgSize(buf, len, iw, ih)) frameErr = "Kein JPEG";
      else {
        float ri = (float)iw / ih, rb = (float)w / h, q = ri > rb ? ri / rb : rb / ri;
        float z = q < 1.35f ? max((float)w / iw, (float)h / ih) : min((float)w / iw, (float)h / ih);  // fill or fit
        int dx = (w - (int)lroundf(iw * z)) / 2, dy = (h - (int)lroundf(ih * z)) / 2;
        if (!frame.drawJpg(buf, len, dx, dy, 0, 0, 0, 0, z, z)) frameErr = "Format nicht lesbar (progressives JPEG?)";
      }
    }
    free(buf);
  }
  if (frameErr.length()) {
    header("Bilderrahmen");
    txtC(photos[k], XC, 112 + DY, &fB20, C_LBL);
    txtC(frameErr, XC, 142 + DY, &fR14, C_SEC);
    return;
  }
  frame.pushSprite(G, 0, 0);
}

String promiSpeech() {
  int n = promiCount();
  if (!n) return "Heute hat kein bekannter Mensch aus meiner Liste Geburtstag.";
  int i = promiFirst() + promiShow % n;
  String d = promiField(i, 2);
  int a;
  while ((a = d.indexOf(" (")) >= 0) { int b = d.indexOf(')', a); if (b < 0) break; d.remove(a, b - a + 1); }  // without (party, years)
  d.replace(" ...", "");
  if (d.length() && d[0] >= 'a' && d[0] <= 'z') d[0] = d[0] - 32;
  return "Heute hat " + promiField(i, 1) + " Geburtstag und wird " + String(promiAge(i)) + ". " + d + ".";
}

// ---- Tic-Tac-Toe: you (X, blue) against JADE (O, orange). JADE plays well, but not perfectly: now and then it
// overlooks a threat, so you can win. Who starts alternates. A win gets a fanfare, a loss a sad trombone.
int tttJingle = 0;  // tune still to be played (3 win, 4 loss, 5 draw)
const int8_t TTT_LINES[8][3] = {{0, 1, 2}, {3, 4, 5}, {6, 7, 8}, {0, 3, 6}, {1, 4, 7}, {2, 5, 8}, {0, 4, 8}, {2, 4, 6}};
const char *const TTT_WIN[] = {
  "Glückwunsch! Ich habe dich natürlich gewinnen lassen.",
  "Gewonnen! Ich war abgelenkt, die Börse hat gerade angerufen.",
  "Respekt! Ich gehe kurz in die Ecke und schäme mich.",
  "Du hast gewonnen. Das bleibt aber unter uns, ja?",
  "Na gut, Sieg für dich. Ich verlange eine Revanche!",
};
const char *const TTT_LOSE[] = {
  "Ich habe gewonnen. Mein Prozessor glüht vor Stolz.",
  "Sieg für JADE! Nimm's nicht so schwer, ich rechne 240 Millionen Takte pro Sekunde.",
  "Gewonnen! Das erzähle ich heute Abend allen Geräten im WLAN.",
  "Ich gewinne. Soll ich beim nächsten Mal mit geschlossenen Augen spielen?",
  "Mensch gegen Maschine: eins zu null für die Maschine.",
};
const char *const TTT_DRAW[] = {
  "Unentschieden. Wie immer, wenn Profis spielen.",
  "Remis. Wir sind einfach zu gut füreinander.",
  "Keiner gewinnt. Das nennt man wohl Diplomatie.",
};
const char *const TTT_THINK[] = {"JADE überlegt ...", "Hmm, Moment ...", "Ich rechne ...", "Gleich, gleich ...", "Aha! Ich sehe was ..."};

int tttWinner(const int8_t *b, int8_t *line = nullptr) {
  for (int l = 0; l < 8; l++) {
    int a = TTT_LINES[l][0];
    if (b[a] && b[a] == b[TTT_LINES[l][1]] && b[a] == b[TTT_LINES[l][2]]) { if (line) *line = l; return b[a]; }
  }
  return 0;
}
int tttCompletes(const int8_t *b, int who) {  // a free cell that completes a line for who, or -1
  for (int c = 0; c < 9; c++) {
    if (b[c]) continue;
    int8_t t[9];
    memcpy(t, b, 9);
    t[c] = who;
    if (tttWinner(t) == who) return c;
  }
  return -1;
}
int tttCpuMove() {
  int m = tttCompletes(ttt.b, 2);
  if (m >= 0 && random(100) < 95) return m;  // its own win: hardly ever missed
  m = tttCompletes(ttt.b, 1);
  if (m >= 0 && random(100) < 72) return m;  // your threat: overlooked now and then
  if (!ttt.b[4] && random(100) < 70) return 4;
  int corner[4], nc = 0, any[9], na = 0;
  for (int c : {0, 2, 6, 8}) if (!ttt.b[c]) corner[nc++] = c;
  for (int c = 0; c < 9; c++) if (!ttt.b[c]) any[na++] = c;
  if (nc && random(100) < 70) return corner[random(nc)];
  return na ? any[random(na)] : -1;
}
void tttNewGame() {
  memset(ttt.b, 0, sizeof ttt.b);
  ttt.on = true; ttt.result = 0; ttt.line = -1; ttt.overlay = false;
  ttt.turn = ttt.youFirst ? 1 : 2;
  ttt.youFirst = !ttt.youFirst;
  ttt.lastAt = millis();
  ttt.think = TTT_THINK[random(sizeof TTT_THINK / sizeof TTT_THINK[0])];
  ttt.cpuAt = millis() + 900;
}
void tttCheckEnd() {
  int w = tttWinner(ttt.b, &ttt.line);
  bool full = true;
  for (int c = 0; c < 9; c++) full &= ttt.b[c] != 0;
  if (!w && !full) return;
  ttt.result = w ? w : 3;
  ttt.endAt = millis();
  if (ttt.result == 1) { ttt.won++; ttt.msg = TTT_WIN[random(sizeof TTT_WIN / sizeof TTT_WIN[0])]; tttJingle = 3; }
  else if (ttt.result == 2) { ttt.lost++; ttt.msg = TTT_LOSE[random(sizeof TTT_LOSE / sizeof TTT_LOSE[0])]; tttJingle = 4; }
  else { ttt.drawn++; ttt.msg = TTT_DRAW[random(sizeof TTT_DRAW / sizeof TTT_DRAW[0])]; tttJingle = 5; }
}
void tttGeom(int &x0, int &y0, int &c) {
  if (PT) { c = 66; x0 = (W - 3 * c) / 2; y0 = 62; }
  else { c = 52; x0 = 14; y0 = 42; }
}
void tttTap(int x, int y) {
  ttt.lastAt = millis();
  if (!ttt.on || (ttt.result && millis() - ttt.endAt > 1200)) { stopSpeech(); tttNewGame(); return; }
  if (ttt.result || ttt.turn != 1) return;
  int x0, y0, c;
  tttGeom(x0, y0, c);
  if (x < x0 || y < y0 || x >= x0 + 3 * c || y >= y0 + 3 * c) return;
  int cell = (y - y0) / c * 3 + (x - x0) / c;
  if (ttt.b[cell]) return;
  ttt.b[cell] = 1;
  tttCheckEnd();
  if (!ttt.result) {
    ttt.turn = 2;
    ttt.think = TTT_THINK[random(sizeof TTT_THINK / sizeof TTT_THINK[0])];
    ttt.cpuAt = millis() + 600 + random(700);
  }
}
bool tttStep() {  // JADE's move and the tune; true if the page must be redrawn
  if (tttJingle) {
    if (ttsState) stopSpeech();
    else {
      bool say = !isNight();
      alertAndSpeak(say ? ttt.msg : String(""), tttJingle);
      tttJingle = 0;
    }
  }
  if (ttt.on && ttt.result && !ttt.overlay && millis() - ttt.endAt > 1800) { ttt.overlay = true; return true; }  // result panel
  if (!ttt.on || ttt.result || ttt.turn != 2 || (long)(millis() - ttt.cpuAt) < 0) return false;
  int m = tttCpuMove();
  if (m >= 0) ttt.b[m] = 2;
  tttCheckEnd();
  if (!ttt.result) ttt.turn = 1;
  return true;
}

void tttX(int cx, int cy, int s, uint32_t col) {
  float t = max(2.0f, s * 0.06f);
  G->drawWideLine(cx - s, cy - s, cx + s, cy + s, t, col);
  G->drawWideLine(cx + s, cy - s, cx - s, cy + s, t, col);
}
void tttBoard(const int8_t *b, int x0, int y0, int c, int line) {
  for (int k = 1; k <= 2; k++) {
    G->fillSmoothRoundRect(x0 + k * c - 2, y0 + 3, 4, 3 * c - 6, 2, C_TER);
    G->fillSmoothRoundRect(x0 + 3, y0 + k * c - 2, 3 * c - 6, 4, 2, C_TER);
  }
  for (int i = 0; i < 9; i++) {
    int cx = x0 + (i % 3) * c + c / 2, cy = y0 + (i / 3) * c + c / 2;
    if (b[i] == 1) tttX(cx, cy, c * 27 / 100, C_SKY);
    else if (b[i] == 2) ring(cx, cy, c * 31 / 100, max(3, c * 9 / 100), C_ORANGE);
  }
  if (line >= 0) {
    int a = TTT_LINES[line][0], e = TTT_LINES[line][2];
    float ax = x0 + (a % 3) * c + c / 2, ay = y0 + (a / 3) * c + c / 2, ex = x0 + (e % 3) * c + c / 2, ey = y0 + (e / 3) * c + c / 2;
    float dx = (ex - ax) / 6, dy = (ey - ay) / 6;  // a little beyond the outer marks
    G->drawWideLine(ax - dx, ay - dy, ex + dx, ey + dy, 3.0f, C_LBL);
  }
}

void tttOverlay() {
  uint32_t col = ttt.result == 1 ? C_GREEN : ttt.result == 2 ? C_RED : C_YELLOW;
  String title = ttt.result == 1 ? "Gewonnen!" : ttt.result == 2 ? "Verloren!" : "Unentschieden";
  int w = W - 28;
  String lines[4];
  int n;
  wrap(ttt.msg, w - 28, 4, lines, n, &fR14);
  int lh = 20, h = 46 + n * lh + 30, y = max(40, (FOOT_Y - h) / 2 + 12);
  G->fillSmoothRoundRect(14, y, w, h, 14, C_CELL2);
  G->fillSmoothRoundRect(15, y + 1, w - 2, h - 2, 13, C_CELL);
  txtC(title, XC, y + 32, &fB20, col);
  for (int j = 0; j < n; j++) txtC(lines[j], XC, y + 56 + j * lh, &fR14, C_LBL);
  txtC("Nochmal? Einfach berühren.", XC, y + h - 12, &fR11, C_SEC);
}

String tttScore() { return "Du " + String(ttt.won) + "  \xC2\xB7  JADE " + String(ttt.lost) + "  \xC2\xB7  Remis " + String(ttt.drawn); }
bool tttPlayed() { return ttt.won + ttt.lost + ttt.drawn > 0; }

void pageTtt() {
  if (!ttt.on) {  // invitation
    header("Tic-Tac-Toe");
    static const int8_t DEMO[9] = {1, 2, 0, 0, 1, 0, 2, 0, 0};
    String hint = "Zum Spielen berühren";
    if (PT) {
      tttBoard(DEMO, XC - 66, 50, 44, -1);
      if (tw(hint, &fB20) <= LW) txtC(hint, XC, 216, &fB20, C_LBL);
      else { txtC("Zum Spielen", XC, 208, &fB20, C_LBL); txtC("berühren", XC, 234, &fB20, C_LBL); }
      txtC(tttPlayed() ? tttScore() : String("Du (X) gegen JADE (O)"), XC, 262, &fR11, C_SEC);
    } else {
      tttBoard(DEMO, 14, 48, 42, -1);
      const int tx = 154;
      const lgfx::IFont *hf = tw("Zum Spielen", &fB20) <= XR - tx ? &fB20 : &fB17;
      txt("Zum Spielen", tx, 92, hf, C_LBL);
      txt("berühren", tx, 118, hf, C_LBL);
      txt("Du (X) gegen JADE (O)", tx, 146, &fR11, C_SEC);
      if (tttPlayed()) {
        txt("Du " + String(ttt.won) + "   JADE " + String(ttt.lost), tx, 174, &fR14, C_SEC);
        txt("Remis " + String(ttt.drawn), tx, 194, &fR11, C_SEC);
      }
    }
    return;
  }
  int x0, y0, c;
  tttGeom(x0, y0, c);
  String st = ttt.result ? String("") : ttt.turn == 1 ? String("Du bist dran") : ttt.think;
  uint32_t scol = ttt.turn == 1 ? C_SKY : C_ORANGE;
  header("Tic-Tac-Toe");
  if (PT) {
    txtC(st, XC, 52, &fR14, scol);
    txtC(tttScore(), XC, 278, &fR11, C_SEC);
  } else {
    String l[3];
    int n;
    wrap(st, XR - 184, 3, l, n, &fR14);
    for (int j = 0; j < n; j++) txt(l[j], 184, 66 + j * 20, &fR14, scol);
    txt("Du", 184, 150, &fR14, C_SEC); txtR(String(ttt.won), XR, 150, &fR14, C_LBL);
    txt("JADE", 184, 172, &fR14, C_SEC); txtR(String(ttt.lost), XR, 172, &fR14, C_LBL);
    txt("Remis", 184, 194, &fR14, C_SEC); txtR(String(ttt.drawn), XR, 194, &fR14, C_LBL);
  }
  tttBoard(ttt.b, x0, y0, c, ttt.result == 1 || ttt.result == 2 ? ttt.line : -1);
  if (ttt.result && (ttt.overlay || millis() - ttt.endAt > 1800)) tttOverlay();
}

// ---- analog clock in the style of a station clock: white face, black bars, red second hand with a disc ----
const uint32_t C_FACE = 0xFFFFFF, C_HAND = 0x141414, C_SECHAND = 0xD8141E, C_RIM = 0xC9D3E0;

// a bar from fraction a to fraction e of the radius r in the direction of angle deg (0 = 12 o'clock, clockwise),
// half widths w0 at the start and w1 at the end
void clockBar(int cx, int cy, int r, float deg, float a, float e, float w0, float w1, uint32_t col) {
  float t = deg * PI / 180, sx = sinf(t), sy = -cosf(t);
  G->drawWedgeLine(cx + lroundf(sx * a * r), cy + lroundf(sy * a * r), cx + lroundf(sx * e * r), cy + lroundf(sy * e * r),
                   w0 * r, w1 * r, col);
}

void analogClock(int cx, int cy, int r, const struct tm &l) {
  G->fillSmoothCircle(cx, cy, r + max(3, r / 22), C_RIM);  // light metal rim
  G->fillSmoothCircle(cx, cy, r, C_FACE);
  for (int m = 0; m < 60; m++) {
    if (m % 5) clockBar(cx, cy, r, m * 6, 0.83f, 0.93f, 0.013f, 0.013f, C_HAND);  // minutes: thin and short
    else clockBar(cx, cy, r, m * 6, 0.66f, 0.93f, 0.037f, 0.037f, C_HAND);        // hours: broad and long
  }
  // the minute hand jumps from minute to minute, the hour hand moves on with it
  clockBar(cx, cy, r, (l.tm_hour % 12) * 30 + l.tm_min * 0.5f, -0.22f, 0.62f, 0.056f, 0.046f, C_HAND);
  clockBar(cx, cy, r, l.tm_min * 6, -0.22f, 0.90f, 0.046f, 0.034f, C_HAND);
  // second hand: thin red bar with the red disc near its tip
  float sd = l.tm_sec * 6, t = sd * PI / 180;
  clockBar(cx, cy, r, sd, -0.30f, 0.62f, 0.012f, 0.012f, C_SECHAND);
  G->fillSmoothCircle(cx + lroundf(sinf(t) * 0.62f * r), cy - lroundf(cosf(t) * 0.62f * r), max(4, sc(0.095f, r)), C_SECHAND);
  G->fillSmoothCircle(cx, cy, max(2, sc(0.028f, r)), C_SECHAND);
}

void pageClock() {
  if (!clockValid()) {
    txtC("Uhrzeit", XC, 112 + DY, &fB20, C_LBL);
    txtC("wird geladen ...", XC, 142 + DY, &fR14, C_SEC);
    return;
  }
  time_t now = time(nullptr);
  struct tm l;
  localtime_r(&now, &l);
  if (cfg.analog) {  // station clock, below it the weekday and the date
    String date = String(WDAY_LONG[l.tm_wday]) + ", " + l.tm_mday + ". " + MONTH[l.tm_mon];
    const lgfx::IFont *df = PT ? &fB20 : &fB17;  // "Donnerstag, 30. September" needs a smaller font in portrait
    if (tw(date, df) > LW) df = &fB17;
    if (tw(date, df) > LW) df = &fB14;
    if (PT) { analogClock(XC, 124, 102, l); txtC(date, XC, 262, df, C_LBL); }
    else { analogClock(XC, 92, 80, l); txtC(date, XC, 196, df, C_LBL); }
    return;
  }
  char hm[6], ss[3];
  strftime(hm, sizeof hm, "%H:%M", &l);
  strftime(ss, sizeof ss, "%S", &l);
  int w1 = tw(hm, &fClock), w2 = tw(ss, &fB25), x = (W - w1 - 8 - w2) / 2;
  if (PT) {  // portrait: the seconds below the time
    txtC(hm, XC, 136, &fClock, C_LBL);
    txtC(ss, XC, 176, &fB25, C_SEC);
  } else {
    txt(hm, x, 112, &fClock, C_LBL);
    txt(ss, x + w1 + 8, 112, &fB25, C_SEC);
  }
  String date = String(WDAY_LONG[l.tm_wday]) + ", " + l.tm_mday + ". " + MONTH[l.tm_mon];
  const lgfx::IFont *df = &fB20;  // "Donnerstag, 30. September" is too wide for the large font
  if (tw(date, df) > LW) df = &fB17;
  if (tw(date, df) > LW) df = &fB14;
  if (tw(date, df) > LW) df = &fR14;
  txtC(date, XC, PT ? 222 : 156, df, C_LBL);
  String yr = String(l.tm_year + 1900) + "  ·  Kalenderwoche " + isoWeek(l);
  if (tw(yr, &fR17) > LW) yr = String(l.tm_year + 1900) + "  ·  KW " + isoWeek(l);
  txtC(yr, XC, PT ? 256 : 188, &fR17, C_SEC);
}

void pageSun() {
  header("Sonne");
  time_t now = time(nullptr), rise, set;
  if (!clockValid()) return noData("");
  long d = today();
  if (!sunTimes(d, cfg.lat, cfg.lon, rise, set)) return noData("Polartag oder -nacht");
  bool tomorrow = now > set;
  if (tomorrow && !sunTimes(d + 1, cfg.lat, cfg.lon, rise, set)) return noData("Polartag oder -nacht");
  const int cx = XC, hy = PT ? 170 : 132, rx = PT ? 88 : 120, ry = PT ? 100 : 80;
  for (int a = 0; a <= 180; a += 5) {  // day arc, dotted
    float r = a * PI / 180;
    G->fillSmoothCircle(cx - lroundf(rx * cos(r)), hy - lroundf(ry * sin(r)), 1, C_SEC);
  }
  if (!tomorrow && now >= rise) {  // daylight part of the arc, solid
    float f = float(now - rise) / float(set - rise);
    int px = cx - rx, py = hy;
    for (float a = 0; a <= f * 180; a += 2) {
      float r = a * PI / 180;
      int x = cx - lroundf(rx * cos(r)), y = hy - lroundf(ry * sin(r));
      G->drawWideLine(px, py, x, y, 1.5f, C_ORANGE);
      px = x; py = y;
    }
  }
  G->drawFastHLine(14, hy, LW, C_SEC);
  if (!tomorrow && now >= rise) {
    float f = float(now - rise) / float(set - rise), r = f * PI;
    int sx = cx - lroundf(rx * cos(r)), sy = hy - lroundf(ry * sin(r));
    G->fillSmoothCircle(sx, sy, 18, bgAt(sy));
    sun(sx, sy, 4.0f);
  }
  String r1 = hhmm(rise), s1 = hhmm(set);
  const int ty = hy + 36;  // times below the horizon
  G->fillTriangle(14, ty - 2, 34, ty - 2, 24, ty - 14, C_ORANGE);
  const lgfx::IFont *tf = PT ? &fB20 : &fB25;
  txt(r1, 42, ty, tf, C_LBL);
  int ws = tw(s1, tf);
  txtR(s1, XR, ty, tf, C_LBL);
  G->fillTriangle(XR - ws - 28, ty - 14, XR - ws - 8, ty - 14, XR - ws - 18, ty - 2, C_ORANGE);
  String foot;
  if (tomorrow) foot = "Morgen " + duration(set - rise) + " Std. hell";
  else if (now < rise) foot = "Heute " + duration(set - rise) + " Std. hell";
  else foot = "Noch " + duration(set - now) + " Std. hell";
  txtC(foot, XC, hy + 64, &fR17, C_SEC);
}

void pageQr() {
  String url = "http://" + WiFi.localIP().toString() + "/";
  const int size = PT ? 120 : 132;
  if (PT) {  // portrait: the code on top, the text below
    int qx = XC - (size + 12) / 2;
    G->fillSmoothRoundRect(qx, 44, size + 12, size + 12, 8, C_LBL);
    G->qrcode(url.c_str(), qx + 6, 50, size, 2);
    txtC("Einstellungen", XC, 200, &fB14, C_LBL);
    txtC("QR scannen oder öffnen:", XC, 222, &fR14, C_SEC);
    txtC(String(HOSTNAME) + ".local", XC, 244, &fR14, C_LBL);
    txtC(WiFi.localIP().toString(), XC, 264, &fR14, C_LBL);
    return;
  }
  G->fillSmoothRoundRect(14, 46, size + 12, size + 12, 8, C_LBL);  // light background with quiet zone
  G->qrcode(url.c_str(), 20, 52, size, 2);
  int x = 172;
  txt("Einstellungen", x, 66, &fB14, C_LBL);
  txt("QR scannen", x, 98, &fR14, C_SEC);
  txt("oder öffnen:", x, 118, &fR14, C_SEC);
  txt(String(HOSTNAME) + ".local", x, 152, &fR14, C_LBL);
  txt(WiFi.localIP().toString(), x, 176, &fR14, C_LBL);
}

// ---- Heute vor 25 / 50 / 100 Jahren: one period per screen, periods without an event are left out (and the whole page
// when there is none). A text that does not fit even in the small font is split into parts ("1/2"). The screens follow
// each other on their own, sliding like pages; a tap or a swipe goes to the next one. A part that goes on ends with "...".
const int HIST_TOP = 46;
int histBottom() { return H - 40; }
static const lgfx::IFont *const HIST_FONT[] = {&fR20, &fR17, &fR14};
int histPitch(const lgfx::IFont *f) { G->setFont(f); return G->fontHeight() * 4 / 5 + 2; }
// line buffer of histScreens and pageHist (never used at the same time), in PSRAM: internal RAM is scarce
String *histLineBuf() {
  static String *b = nullptr;
  if (!b && (b = (String *)ps_malloc(sizeof(String) * TEXT_MAX)))
    for (int i = 0; i < TEXT_MAX; i++) new (&b[i]) String();
  return b;
}

// lines of period k in the largest font in which the whole text fits on one screen, else in the smallest one (parts)
int histLines(int k, String *lines, int &font) {
  int n = 0;
  for (font = 0; font < 3; font++) {
    int per = (histBottom() - HIST_TOP) / histPitch(HIST_FONT[font]);
    if (wrap(hist.text[k], LW, font < 2 ? per : TEXT_MAX, lines, n, HIST_FONT[font]) && n <= per) return n;
  }
  // parts: every part but the last fills the screen and ends with "..."; the next one starts with the first word left out
  font = 2;
  int per = (histBottom() - HIST_TOP) / histPitch(HIST_FONT[font]), total = 0;
  String rest = hist.text[k];
  while (rest.length() && total + per <= TEXT_MAX) {
    bool all = wrap(rest, LW, per, lines + total, n, HIST_FONT[font]);
    total += n;
    if (all || n < per || !lines[total - 1].endsWith(" ...")) break;
    int shown = -3, i = 0;  // characters shown, without spaces and without the "..."
    for (int l = total - n; l < total; l++)
      for (unsigned c = 0; c < lines[l].length(); c++) shown += lines[l][c] != ' ';
    if (shown <= 0) break;
    for (; i < (int)rest.length() && shown > 0; i++) shown -= rest[i] != ' ';
    rest = rest.substring(i);
    rest.trim();
  }
  return total;
}

// the screens of the page: period, part and display time. Remembers the result until the text or the size changes.
const HistScreens &histScreens() {
  static HistScreens s;
  static unsigned long lastOk = 1;
  static int lastW = 0, lastSecs = 0;
  if (hist.okMs == lastOk && W == lastW && cfg.secs[P_HIST] == lastSecs) return s;
  lastOk = hist.okMs; lastW = W; lastSecs = cfg.secs[P_HIST];
  s.n = 0;
  String *lines = histLineBuf();
  for (int k = 0; k < HIST_N && hist.has && lines; k++) {
    if (!hist.year[k]) continue;  // no event in exactly that year
    int font, n = histLines(k, lines, font), per = (histBottom() - HIST_TOP) / histPitch(HIST_FONT[font]);
    int parts = max(1, (n + per - 1) / per);
    for (int p = 0; p < parts && s.n < HIST_SCR; p++, s.n++) {
      s.k[s.n] = k; s.part[s.n] = p; s.parts[s.n] = parts;
      // as long as it takes to read this part (about 180 words a minute), at least its share of the set time
      int words = 0;
      for (int i = p * per; i < min(n, (p + 1) * per); i++) {
        words++;
        for (unsigned c = 0; c < lines[i].length(); c++) words += lines[i][c] == ' ';
      }
      s.ms[s.n] = max(max(5000UL, cfg.secs[P_HIST] * 1000UL / parts), words * 60000UL / 180 + 2000);
    }
  }
  if (!s.n) { s.n = 1; s.k[0] = 0; s.part[0] = 0; s.parts[0] = 1; s.ms[0] = cfg.secs[P_HIST] * 1000UL; }
  return s;
}
unsigned long histMsBefore(int pos) {  // display time of the screens before pos
  const HistScreens &s = histScreens();
  unsigned long t = 0;
  for (int i = 0; i < pos && i < s.n; i++) t += s.ms[i];
  return t;
}

void pageHist() {
  if (!hist.has) { header("Heute vor ... Jahren"); return noData(hist.err); }
  const HistScreens &s = histScreens();
  int pos = constrain(histPos, 0, s.n - 1), k = s.k[pos], year = hist.year[k];
  time_t now = time(nullptr);
  struct tm l;
  localtime_r(&now, &l);
  String right = year ? String(year) : String("");
  if (s.parts[pos] > 1) right += "  " + String(s.part[pos] + 1) + "/" + s.parts[pos];
  int room = LW - tw(right, &fR17) - 12 - 20;  // for the label text, beside year and part
  String badge = String(pos ? "VOR " : "HEUTE VOR ") + HIST_AGO[k] + " JAHREN";
  const lgfx::IFont *bf = &fB14;
  if (tw(badge, bf) > room) badge = "VOR " + String(HIST_AGO[k]) + " JAHREN";
  if (tw(badge, bf) > room) bf = &fB11;
  int w = tw(badge, bf) + 20;
  G->fillSmoothRoundRect(14, 10, w, 26, 7, C_BLUE);
  txt(badge, 24, bf == &fB14 ? 29 : 28, bf, C_LBL);
  txtR(right, XR, 29, &fR17, C_SEC);
  String *lines = histLineBuf();
  if (!year || !lines) { txtC("Heute kein Ereignis", XC, 120 + DY, &fB20, C_SEC); return; }  // page is hidden then
  int font, n = histLines(k, lines, font), lh = histPitch(HIST_FONT[font]), per = (histBottom() - HIST_TOP) / lh;
  int first = s.part[pos] * per, cnt = min(per, n - first);
  // a short text sits a little above the middle, like the joke and the quote
  int y = HIST_TOP + (s.parts[pos] > 1 ? 0 : max(0, (histBottom() - HIST_TOP - cnt * lh) / 3)) + lh * 3 / 4;
  for (int i = first; i < first + cnt; i++, y += lh) txt(lines[i], 14, y, HIST_FONT[font], C_LBL);
}

// "µg/m³" at x (baseline y); returns the width. FreeUniversal has every Latin-1 character except µ (U+00B5), so it is
// drawn: a "u" whose left stem goes on below the baseline (a copy of the middle of the stem, clipped to the left half)
int ugm3(int x, int y, const lgfx::IFont *f, uint32_t col) {
  txt("u", x, y, f, col);
  G->setFont(f);
  int uw = G->textWidth("u"), s = max(3, (int)G->fontHeight() / 4), d = max(2, s / 2 + 1);
  int32_t cx, cy, cw, ch;
  G->getClipRect(&cx, &cy, &cw, &ch);
  G->setClipRect(x, y + 1, max(1, uw / 2 - 1), d);
  txt("u", x, y + s, f, col);
  G->setClipRect(cx, cy, cw, ch);
  txt("g/m\xC2\xB3", x + uw, y, f, col);
  return uw + tw("g/m\xC2\xB3", f);
}

// ---- Luftqualität: index as a number, traffic light bar with the six classes, class name, the four pollutants
void pageAir() {
  header("Luftqualität " + cfg.aqPlace);
  if (!air.has) return noData(air.err);
  int cls = aqiClass(air.aqi);
  uint32_t col = AQI_COL[cls];
  String v = String(air.aqi);
  txt(v, 14, PT ? 104 : 98, &fN49, C_LBL);
  // class name in a pill of its colour: beside the number, in portrait below it
  String name = AQI_TEXT[cls];
  int px = PT ? 14 : 14 + tw(v, &fN49) + 16, py = PT ? 112 : 52;
  const lgfx::IFont *nf = tw(name, &fB17) + 24 <= XR - px ? &fB17 : &fB14;  // "Extrem schlecht" beside 3 digits: smaller
  G->fillSmoothRoundRect(px, py, tw(name, nf) + 24, 30, 15, col);
  txt(name, px + 12, py + (nf == &fB17 ? 22 : 21), nf, cls <= 2 ? C_INK : C_LBL);
  // what the number is, and the time of the values: as long as fits
  String at = air.time.length() ? "  \xC2\xB7  " + air.time + " Uhr" : String("");
  String cap = "Europäischer Luftqualitätsindex" + at;
  if (tw(cap, &fR11) > XR - px) cap = "Europ. Luftqualitätsindex" + at;
  if (tw(cap, &fR11) > XR - px) cap = "Luftqualitätsindex" + at;
  if (tw(cap, &fR11) > XR - px) cap = "EAQI" + at;
  txt(cap, px, PT ? 160 : py + 46, &fR11, C_SEC);
  // traffic light: six segments 0..120, the marker at the value
  int by = PT ? 172 : 112, seg = (LW - 5 * 3) / AQI_N;
  for (int c = 0; c < AQI_N; c++) G->fillSmoothRoundRect(14 + c * (seg + 3), by, seg, 8, 3, c == cls ? AQI_COL[c] : mixCol(AQI_COL[c], bgAt(by), 0.6f));
  int mx = 14 + min(AQI_N * (seg + 3) - 4, (int)lroundf(min(air.aqi, 120) / 20.0f * (seg + 3)));
  G->fillTriangle(mx - 6, by - 9, mx + 6, by - 9, mx, by - 1, C_LBL);
  // pollutants: landscape four columns, portrait 2 x 2
  const char *const LBL[4] = {"PM2,5", "PM10", "NO2", "O3"};
  float val[4] = {air.pm25, air.pm10, air.no2, air.o3};
  for (int i = 0; i < 4; i++) {
    int cw = PT ? LW / 2 : LW / 4, x = 14 + (PT ? i % 2 : i) * cw, y = PT ? 204 + (i / 2) * 48 : 148;
    txt(LBL[i], x, y, &fR14, C_SEC);
    String s = fmtNum(val[i], val[i] < 100 ? 1 : 0, false);
    txt(s, x, y + 24, &fB20, C_LBL);
    if (PT) ugm3(x + tw(s, &fB20) + 4, y + 24, &fR11, C_SEC);
  }
  if (!PT) {  // landscape: the unit once, below the columns
    txt("Schadstoffe in ", 14, 194, &fR11, C_SEC);
    ugm3(14 + tw("Schadstoffe in ", &fR11), 194, &fR11, C_SEC);
  }
}

void sparkline(const Quote &q, int x0, int y0, int w, int h, uint32_t col) {
  if (q.n < 2) return;
  float lo = q.prev, hi = q.prev;
  for (int i = 0; i < q.n; i++) { lo = min(lo, q.pts[i]); hi = max(hi, q.pts[i]); }
  if (hi - lo < 1e-3f) hi = lo + 1;
  auto Y = [&](float v) { return y0 + h - 1 - (int)lroundf((v - lo) / (hi - lo) * (h - 1)); };
  int yp = Y(q.prev);
  for (int x = x0; x < x0 + w; x += 6) G->drawFastHLine(x, yp, 3, C_SEC);  // previous close, dashed
  int slots = max((int)q.n, 34);
  int px = -1, py = 0;
  for (int i = 0; i < q.n; i++) {
    int x = x0 + i * (w - 1) / (slots - 1), y = Y(q.pts[i]);
    if (px >= 0) G->drawWideLine(px, py, x, y, 1.2f, col);
    px = x; py = y;
  }
}

void drawPage(int i) {
  switch (i) {
    case P_DSL: pageDsl(); break;
    case P_WX: pageWx(); break;
    case P_RAIN: pageRain(); break;
    case P_NET: pageNet(); break;
    case P_DEP: pageDep(); break;
    case P_NEWS1: case P_NEWS2: case P_NEWS3:
      if (i == detailPage && i - P_NEWS1 < news.n) pageNewsDetail(i - P_NEWS1); else pageNews(i - P_NEWS1);
      break;
    case P_BREAK: pageBreaking(); break;
    case P_QR: pageQr(); break;
    case P_CLOCK: pageClock(); break;
    case P_SUN: pageSun(); break;
    case P_WASTE: pageWaste(); break;
    case P_STOCKS: case P_ETFS: pageList(i); break;
    case P_JOKE: pageJoke(); break;
    case P_NINA: pageNina(); break;
    case P_TTT: pageTtt(); break;
    case P_QUOTE: pageQuote(); break;
    case P_PROMI: pagePromi(); break;
    case P_PHOTO: pagePhoto(); break;
    case P_HIST: pageHist(); break;
    case P_AIR: pageAir(); break;
  }
}

// ---------------- footer: page dots and the "Vorlesen" button ----------------
int BTN_X = 196, BTN_Y = 204, BTN_W = 116;
const int BTN_H = 30, BTN_TX = 42;  // BTN_TX: where the label starts, right of the speaker
int FOOT_Y = 200;                   // the footer (dots, button) stays in place while the page slides
bool orientChanged = false;  // set by the web interface, applied in the loop

// rotation of the panel per setting: landscape, landscape turned by 180°, portrait, portrait turned by 180°
const uint8_t ROTATION[4] = {1, 3, 0, 2};
void setOrientation() {
  int rot = ROTATION[min(3, (int)cfg.orient)];
  tft.setRotation(rot);
  PT = rot % 2 == 0;
  int w = PT ? 240 : 320, h = PT ? 320 : 240;
  if (w != W || h != H || !sA.getBuffer()) {
    W = w; H = h;
    for (auto *s : {&sA, &sB}) { s->deleteSprite(); s->setPsram(true); s->setColorDepth(16); s->createSprite(W, H); }
  }
  XR = W - 14; LW = W - 28; XC = W / 2; DY = (H - 240) / 2;
  // the button is as wide as its longest label needs
  tft.setFont(&fR14);
  int lw = max(tft.textWidth("Vorlesen"), max(tft.textWidth("Stumm"), tft.textWidth("Lädt ...")));
  BTN_W = BTN_TX + lw + 14;
  BTN_X = W - 8 - BTN_W; BTN_Y = H - 36; FOOT_Y = BTN_Y - 2;
}
bool pageOn(int p);

void speakerGlyph(int x, int cy, uint32_t col, bool waves) {
  G->fillRect(x, cy - 4, 5, 8, col);
  G->fillTriangle(x + 3, cy, x + 11, cy - 8, x + 11, cy + 8, col);
  if (waves) {
    G->drawArc(x + 11, cy, 6, 5, 300, 60, col);
    G->drawArc(x + 11, cy, 11, 10, 300, 60, col);
  }
}

void footer(int page) {
  if (millis() < toastUntil) {
    txt(toastText, 14, H - 15, &fR14, C_ORANGE);
  } else {
    int n = 0;
    for (int o = 0; o < P_COUNT; o++) n += pageOn(cfg.order[o]);
    int x = 18, step = n > 1 ? min(11, (BTN_X - 12 - x) / (n - 1)) : 11;  // the dots must not run into the button
    for (int o = 0; o < P_COUNT; o++) {
      int p = cfg.order[o];
      if (!pageOn(p)) continue;
      int r = step < 8 ? 2 : 3;  // many pages in portrait: smaller dots
      G->fillSmoothCircle(x, H - 21, p == page ? r + 1 : r, p == page ? C_LBL : C_TER);
      x += step;
    }
  }
  int st = ttsState;
  G->fillSmoothRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 15, st ? C_BLUE : C_CELL2);
  if (st == 2) {  // speaking: the button mutes
    speakerGlyph(BTN_X + 14, BTN_Y + 15, C_LBL, false);
    G->drawWideLine(BTN_X + 29, BTN_Y + 10, BTN_X + 37, BTN_Y + 20, 1.2f, C_LBL);
    G->drawWideLine(BTN_X + 37, BTN_Y + 10, BTN_X + 29, BTN_Y + 20, 1.2f, C_LBL);
  } else speakerGlyph(BTN_X + 14, BTN_Y + 15, !st && cfg.autoRead ? C_SKY : C_LBL, !st && cfg.autoRead);  // blue waves: automatic reading on
  txt(st == 2 ? "Stumm" : st == 1 ? "Lädt ..." : "Vorlesen", BTN_X + BTN_TX, BTN_Y + 21, &fR14, C_LBL);
}

void renderFrame(LGFX_Sprite *s, int page) {
  G = s;
  Lock l;
  if (page == P_PHOTO && !photos.empty()) s->fillScreen(C_INK);  // the picture frame: photo on black
  else fillBg(s);
  drawPage(page);
  if (page != P_PHOTO || photos.empty()) footer(page);  // the picture frame shows only the photo
}

void message(const char *l1, const char *l2 = "", const char *l3 = "", const char *l4 = "") {
  G = cur;
  fillBg(cur);
  txt(l1, 14, 40, &fB20, C_LBL);
  txt(l2, 14, 90, &fR17, C_SEC);
  txt(l3, 14, 120, &fR17, C_SEC);
  txt(l4, 14, 150, &fR17, C_SEC);
  cur->pushSprite(0, 0);
}

// composite of the shown page and the neighbour: off = how far the shown page moved (negative = left)
// only the page area moves, the footer below FOOT_Y stays where it is
void composite(int off) {
  tft.startWrite();
  tft.setClipRect(0, 0, W, FOOT_Y);
  cur->pushSprite(off, 0);
  if (off) nxt->pushSprite(off < 0 ? off + W : off - W, 0);
  tft.clearClipRect();
  tft.endWrite();
}

// after a page change: the footer of the new page (dots, button)
void pushFooter() {
  tft.startWrite();
  tft.setClipRect(0, FOOT_Y, W, H - FOOT_Y);
  cur->pushSprite(0, 0);
  tft.clearClipRect();
  tft.endWrite();
}

// animate from offset `from` to `to`; ease-out cubic
void animate(int from, int to) {
  const int FRAMES = 10;
  for (int f = 1; f <= FRAMES; f++) {
    float t = (float)f / FRAMES, e = 1 - (1 - t) * (1 - t) * (1 - t);
    composite(from + (int)lroundf(e * (to - from)));
  }
}

// ---------------- night mode and backlight ----------------
bool isNight() {
  if (!cfg.night || !clockValid() || cfg.nightFrom == cfg.nightTo) return false;
  time_t t = time(nullptr);
  struct tm l;
  localtime_r(&t, &l);
  int h = l.tm_hour;
  return cfg.nightFrom > cfg.nightTo ? (h >= cfg.nightFrom || h < cfg.nightTo) : (h >= cfg.nightFrom && h < cfg.nightTo);
}

unsigned long wakeUntil = 0;  // a touch lights the display for a while at night
bool displayDark = false;
uint8_t cyclesLeft = 1;       // runs through all pages until standby, set in setup()
bool asleep = false;          // standby: backlight off, the LED breathes, a noise or a touch wakes the display
void applyBrightness(bool force) {
  static int last = -1;
  // with standby the display is only lit after a wake-up, so "off at night" then means: lit as if touched
  bool night = isNight() && (long)(millis() - wakeUntil) >= 0 && !(cfg.sby && cfg.nightOff);
  int want = asleep ? 0 : night ? (cfg.nightOff ? 0 : max(1, (int)cfg.nightBr)) : max(4, (int)cfg.contrast);
  displayDark = want == 0;
  if (!force && want == last) return;
  last = want;
  tft.setBrightness(want);
}

// ---------------- touch ----------------
int touchRaw[4] = {-1, -1, -1, -1};  // last raw and mapped touch point, for /api/state (checking the orientation)
bool readTouch(int &x, int &y) {
  Wire.beginTransmission(TP_ADDR);
  Wire.write(0x02);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(TP_ADDR, 5) != 5) return false;
  uint8_t d[5];
  for (auto &b : d) b = Wire.read();
  if ((d[0] & 0x0F) == 0) return false;
  int rx = ((d[1] & 0x0F) << 8) | d[2], ry = ((d[3] & 0x0F) << 8) | d[4];
  touchRaw[0] = rx; touchRaw[1] = ry;
  switch (tft.getRotation() & 3) {  // raw values of the touch controller, converted per display rotation
    case 0: x = 239 - rx; y = 319 - ry; break;  // measured: a tap at the bottom right gives raw 57/21
    case 1: x = 319 - ry; y = rx; break;
    case 2: x = rx; y = ry; break;              // measured: a tap at the bottom right gives raw 187/298
    default: x = ry; y = 239 - rx; break;
  }
  touchRaw[2] = x; touchRaw[3] = y;
  return true;
}

// ---------------- web interface ----------------
String ago(unsigned long okMs) {
  unsigned long m = (millis() - okMs) / 60000;
  if (m == 0) return "gerade aktualisiert";
  if (m < 60) return "vor " + String(m) + " Min.";
  return "vor " + String(m / 60) + " Std.";
}

void pageSummary(int i, String &value, String &status, bool &error) {
  bool has; unsigned long okMs; String err;
  if (i == P_DSL) { has = dsl.has; okMs = dsl.okMs; err = dsl.err; }
  else if (i == P_NET) { has = net.has; okMs = net.okMs; err = net.err; }
  else if (i == P_QR) { status = "http://" + WiFi.localIP().toString(); error = false; value = ""; return; }
  else if (i == P_CLOCK || i == P_SUN) {
    error = false; value = "";
    if (!clockValid()) { status = "Uhrzeit wird geladen …"; return; }
    status = "";
    time_t now = time(nullptr);
    struct tm l;
    localtime_r(&now, &l);
    if (i == P_CLOCK) {
      value = String(WDAY_LONG[l.tm_wday]) + ", " + l.tm_mday + ". " + MONTH[l.tm_mon] + " " + (l.tm_year + 1900) + "  ·  KW " + isoWeek(l);
      return;
    }
    time_t rise, set;
    if (!sunTimes(today(), cfg.lat, cfg.lon, rise, set)) { value = "Kein Auf- oder Untergang heute"; return; }
    value = "Aufgang " + hhmm(rise) + "  ·  Untergang " + hhmm(set) + "  ·  " + duration(set - rise) + " Std. hell";
    return;
  }
  else if (i >= P_NEWS1 && i <= P_NEWS3) { has = news.has && i - P_NEWS1 < news.n; okMs = news.okMs; err = news.err; }
  else if (i == P_BREAK) {
    error = brk.err.length() > 0;
    status = error ? "Fehler: " + brk.err : brk.has ? ago(brk.okMs) : String("Wird geprüft …");
    value = brk.active ? (brk.time.length() ? brk.time + "  " : String("")) + brk.title : String("Keine Eilmeldung, Seite erscheint nur bei Bedarf");
    return;
  }
  else if (i == P_NINA) {
    error = nina.err.length() > 0;
    status = error ? "Fehler: " + nina.err : nina.has ? ago(nina.okMs) : String("Wird geprüft …");
    value = nina.active ? (nina.time.length() ? nina.time + "  " : String("")) + nina.head + (nina.n > 1 ? " (+" + String(nina.n - 1) + ")" : String(""))
                        : "Keine Warnung für " + cfg.ninaName + ", Seite erscheint nur bei Bedarf";
    return;
  }
  else if (i == P_JOKE) { String a, b; jokeToday(a, b); value = a; status = ""; error = false; return; }
  else if (i == P_HIST) {
    error = !hist.has && hist.err.length();
    status = !hist.has ? (error ? "Fehler: " + hist.err : String("Wird geladen …"))
                       : hist.src + (hist.offline ? " (offline: " + hist.err + ")" : String("")) + ", " + ago(hist.okMs);
    value = "";
    for (int k = 0; k < HIST_N && hist.has; k++)
      if (hist.year[k]) { value = String(hist.year[k]) + ": " + hist.text[k]; break; }
    if (hist.has && !value.length()) value = "Heute kein Ereignis vor genau 25, 50 oder 100 Jahren, Seite erscheint nicht";
    return;
  }
  else if (i == P_QUOTE) { String q, src; quoteToday(q, src); value = q + " (" + src + ")"; status = ""; error = false; return; }
  else if (i == P_TTT) {
    value = tttPlayed() ? tttScore() : String("Noch kein Spiel");
    status = ttt.on && !ttt.result ? "Es wird gerade gespielt" : "Zum Spielen das Display berühren";
    error = false;
    return;
  }
  else if (i == P_PHOTO) {
    error = false;
    value = photos.empty() ? String("") : String(photos.size()) + " Fotos  \xC2\xB7  gerade " + photos[photoShow % (int)photos.size()];
    status = !sdOk ? "Keine Speicherkarte" : photos.empty() ? "Keine Fotos im Ordner Photos, Seite erscheint erst mit Fotos" : "";
    return;
  }
  else if (i == P_PROMI) {
    int n = promiCount(), got = 0;
    for (int k = 0; k < n; k++) {
      int e = promiFirst() + k;
      if (k) value += "  \xC2\xB7  ";
      value += promiField(e, 1) + " (" + promiAge(e) + ")";
      got += promi.img[k] != nullptr;
    }
    if (!clockValid()) value = "";
    else if (!n) value = "Heute keine Promis";
    error = promi.err.length() > 0;
    status = error ? "Fehler: " + promi.err : n ? String(got) + " von " + n + " Fotos geladen" : String("");
    return;
  }
  else if (i == P_STOCKS || i == P_ETFS) {
    int first = i == P_STOCKS ? 0 : 3;
    has = false; okMs = millis();
    for (int k = first; k < first + 3; k++) {
      if (quotes[k].has) { has = true; if ((long)(quotes[k].okMs - okMs) < 0) okMs = quotes[k].okMs; }
      if (!err.length() && quotes[k].err.length()) err = cfg.symName[k] + ": " + quotes[k].err;
    }
  }
  else if (i == P_RAIN || i == P_WX) { has = wx.has; okMs = wx.okMs; err = wx.err; }
  else if (i == P_AIR) { has = air.has; okMs = air.okMs; err = air.err; }
  else if (i == P_DEP) {
    if (cfg.nStops == 0) { status = "Keine Haltestelle eingerichtet"; error = false; value = ""; return; }
    has = false; okMs = millis();
    for (int k = 0; k < cfg.nStops; k++) {
      if (deps[k].has) { has = true; if ((long)(deps[k].okMs - okMs) < 0) okMs = deps[k].okMs; }
      if (!err.length() && deps[k].err.length()) err = deps[k].err;
    }
  }
  else if (i == P_WASTE) {
    if (!cfg.wStreet.length()) { status = "Keine Adresse eingerichtet"; error = false; value = ""; return; }
    has = waste.has; okMs = waste.okMs; err = waste.err;
  }
  else { has = false; okMs = 0; }
  error = err.length() > 0;
  status = error ? "Fehler: " + err + (has ? ", letzter Wert " + ago(okMs) : String("")) : has ? ago(okMs) : String("Wird geladen …");
  value = "";
  if (!has) return;
  switch (i) {
    case P_DSL: value = fmtNum(dsl.down, 1, false) + " ↓  " + fmtNum(dsl.up, 1, false) + " ↑ Mbit/s"; break;
    case P_NET:
      if (!net.online) { value = "Offline seit " + (net.since ? hhmm(net.since) : String("?")); break; }
      value = (net.ms >= 0 ? String(net.ms) + " ms" : String("Latenz unbekannt"));
      if (clockValid() && net.since)
        value += "  ·  letzter Ausfall " + whenText(net.lastOut ? net.lastOut : net.since) +
                 (net.lastOutSecs >= 0 ? " (" + spanText(net.lastOutSecs) + ")" : String(""));
      break;
    case P_NEWS1: case P_NEWS2: case P_NEWS3: {
      int k = i - P_NEWS1;
      value = (news.time[k].length() ? news.time[k] + "  " : String("")) + news.title[k];
      break;
    }
    case P_AIR:
      value = cfg.aqPlace + ": " + AQI_TEXT[aqiClass(air.aqi)] + " (" + air.aqi + ")  ·  PM2,5 " + fmtNum(air.pm25, 1, false) + "  ·  PM10 " +
              fmtNum(air.pm10, 1, false) + "  ·  NO2 " + fmtNum(air.no2, 0, false) + "  ·  O3 " + fmtNum(air.o3, 0, false) + " µg/m³";
      break;
    case P_WX: value = fmtNum(wx.temp, 1, false) + " °C, " + weatherText(wx.code) + ", gefühlt " + deg(wx.feel) + ", Wind " + String(lroundf(wx.wind)) + " km/h"; break;
    case P_RAIN: {
      time_t at;
      int st = rainState(at);
      if (st == 0) value = "Kein Regen in den nächsten 24 Std.";
      else if (st == 1) value = "Regen in " + duration(at - time(nullptr)) + " Std. (ca. " + hhmm(at) + " Uhr)";
      else if (st == 2) value = at ? "Regnet noch " + duration(at - time(nullptr)) + " Std." : String("Es regnet, kein Ende in Sicht");
      break;
    }
    case P_DEP:
      for (int k = 0; k < cfg.nStops; k++) {
        if (k) value += "  ·  ";
        value += (cfg.stops[k].line.length() ? cfg.stops[k].line : cfg.stops[k].name) + ": " + (deps[k].has ? depText(k, ", ") : String("?"));
      }
      break;
    case P_WASTE:
      for (int k = 0; k < WASTE_N; k++) {
        if (k) value += "  ·  ";
        value += String(WASTE_NAME[k]) + " " + collectionText(nextCollection(k));
      }
      break;
    case P_STOCKS: case P_ETFS: {
      int first = i == P_STOCKS ? 0 : 3;
      for (int k = first; k < first + 3; k++) {
        if (k > first) value += "  ·  ";
        value += cfg.symName[k] + " " + (quotes[k].has ? pctText(pct(quotes[k])) : String("?"));
      }
      break;
    }
    default: break;
  }
}

void sendState() {
  JsonDocument d;
  {
    Lock l;
    JsonArray pages = d["pages"].to<JsonArray>();
    for (int o = 0; o < P_COUNT; o++) {
      int i = cfg.order[o];
      String v, s; bool e;
      pageSummary(i, v, s, e);
      JsonObject p = pages.add<JsonObject>();
      p["k"] = PAGE_KEY[i]; p["n"] = PAGE_NAME[i]; p["on"] = cfg.pages[i]; p["t"] = cfg.secs[i]; p["v"] = v; p["s"] = s; p["e"] = e;
    }
    JsonObject c = d["cfg"].to<JsonObject>();
    c["br"] = cfg.contrast; c["place"] = cfg.place;
    c["lat"] = String(cfg.lat, 4); c["lon"] = String(cfg.lon, 4); c["router"] = cfg.router;
    stopsToJson(c["stops"].to<JsonArray>());
    c["dt"] = cfg.depTitle; c["ws"] = cfg.wStreet; c["wn"] = cfg.wNo; c["wa"] = cfg.wAdd; c["wl"] = cfg.wLabel;
    c["nt"] = cfg.night; c["nf"] = cfg.nightFrom; c["ne"] = cfg.nightTo; c["nb"] = cfg.nightBr; c["noff"] = cfg.nightOff;
    c["tts"] = cfg.tts; c["voice"] = cfg.voice; c["vol"] = cfg.vol; c["auto"] = cfg.autoRead; c["fb"] = cfg.fallback;
    c["sby"] = cfg.sby; c["sens"] = cfg.sens; c["cyc"] = cfg.cycles; c["thr"] = (int)lroundf(micThreshold());
    c["alarm"] = cfg.alarm; c["alertRead"] = cfg.alertRead; c["rate"] = cfg.rate; c["alarmVol"] = cfg.alarmVol; c["orient"] = cfg.orient; c["analog"] = cfg.analog;
    for (int k = 0; k < LIST_N; k++) { c["qs"][k]["s"] = cfg.sym[k]; c["qs"][k]["n"] = cfg.symName[k]; }
    c["ninaArs"] = cfg.ninaArs; c["ninaName"] = cfg.ninaName; c["ninaAlarm"] = cfg.ninaAlarm; c["ninaDwd"] = cfg.ninaDwd;
    c["walk"] = cfg.walk; c["buf"] = cfg.buf;
    c["aqPlace"] = cfg.aqPlace; c["aqLat"] = String(cfg.aqLat, 4); c["aqLon"] = String(cfg.aqLon, 4); c["aqLed"] = cfg.aqLed;
    JsonArray vs = c["voices"].to<JsonArray>();
    for (int k = 0; k < VOICE_N; k++) { JsonObject v = vs.add<JsonObject>(); v["id"] = VOICE_ID[k]; v["n"] = VOICE_NAME[k]; }
  }
  JsonObject s = d["sys"].to<JsonObject>();
  s["ver"] = FW_VERSION; s["ota"] = strlen(OTA_PASSWORD) > 0; s["night"] = isNight();
  s["ip"] = WiFi.localIP().toString(); s["gw"] = WiFi.gatewayIP().toString(); s["rssi"] = WiFi.RSSI();
  s["heap"] = ESP.getFreeHeap(); s["heapMin"] = ESP.getMinFreeHeap(); s["heapBlock"] = ESP.getMaxAllocHeap();
  s["heapBlockMin"] = memBlockMin == UINT32_MAX ? ESP.getMaxAllocHeap() : memBlockMin;
  { JsonArray t = s["touch"].to<JsonArray>(); for (int v : touchRaw) t.add(v); s["rot"] = tft.getRotation(); }
  s["psram"] = ESP.getFreePsram(); s["reset"] = (int)esp_reset_reason(); s["up"] = millis() / 1000; s["ssid"] = WiFi.SSID(); s["host"] = HOSTNAME; s["speaking"] = ttsState;
  s["asleep"] = asleep; s["cycLeft"] = cyclesLeft;
  s["sd"] = sdOk ? String(sdType()) + ", " + String((uint32_t)(SD_MMC.cardSize() / 1048576ULL)) + " MB" : String("keine Karte");
  String out;
  serializeJson(d, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}

void handleConfig() {
  bool wxChanged = false, routerChanged = false, wasteChanged = false, stopsChanged = false, ninaChanged = false, qsChanged = false,
       airChanged = false, ledOff = false;
  {
    Lock l;
    float oldLat = cfg.lat, oldLon = cfg.lon;
    String oldRouter = cfg.router;
    for (int i = 0; i < P_COUNT; i++) {
      String k = String("p_") + PAGE_KEY[i];
      if (server.hasArg(k)) cfg.pages[i] = server.arg(k) == "1";
      String t = String("t_") + PAGE_KEY[i];
      if (server.hasArg(t)) cfg.secs[i] = constrain(server.arg(t).toInt(), 2, 60);
    }
    if (server.hasArg("order")) setOrder(server.arg("order"));
    if (server.hasArg("sec"))
      for (int i = 0; i < P_COUNT; i++) cfg.secs[i] = constrain(server.arg("sec").toInt(), 2, 60);
    if (server.hasArg("br")) cfg.contrast = constrain(server.arg("br").toInt(), 0, 255);
    if (server.hasArg("nt")) cfg.night = server.arg("nt") == "1";
    if (server.hasArg("nf")) cfg.nightFrom = constrain(server.arg("nf").toInt(), 0, 23);
    if (server.hasArg("ne")) cfg.nightTo = constrain(server.arg("ne").toInt(), 0, 23);
    if (server.hasArg("nb")) cfg.nightBr = constrain(server.arg("nb").toInt(), 0, 255);
    if (server.hasArg("noff")) cfg.nightOff = server.arg("noff") == "1";
    if (server.hasArg("dt")) { cfg.depTitle = server.arg("dt"); cfg.depTitle.trim(); cfg.depTitle = cfg.depTitle.substring(0, 8); }
    if (server.hasArg("ws")) {
      cfg.wStreet = server.arg("ws").substring(0, 10);
      cfg.wNo = server.arg("wn").substring(0, 10);
      cfg.wAdd = server.arg("wa").substring(0, 10);
      cfg.wLabel = server.arg("wl").substring(0, 60);
      wasteChanged = true;
    }
    if (server.hasArg("stops")) {
      JsonDocument s;
      if (!deserializeJson(s, server.arg("stops")) && s.is<JsonArray>()) { stopsFromJson(s.as<JsonArrayConst>()); stopsChanged = true; }
    }
    if (server.hasArg("place")) { String p = server.arg("place"); p.trim(); if (p.length()) cfg.place = p.substring(0, 20); }
    if (server.hasArg("lat") || server.hasArg("lon")) {
      String la = server.hasArg("lat") ? server.arg("lat") : String(cfg.lat, 4), lo = server.hasArg("lon") ? server.arg("lon") : String(cfg.lon, 4);
      la.replace(',', '.'); lo.replace(',', '.');
      float lat = la.toFloat(), lon = lo.toFloat();
      if (lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180 && (lat != 0 || lon != 0)) { cfg.lat = lat; cfg.lon = lon; }
    }
    if (server.hasArg("router")) { cfg.router = server.arg("router"); cfg.router.trim(); }
    if (server.hasArg("tts")) { cfg.tts = server.arg("tts"); cfg.tts.trim(); cfg.tts = cfg.tts.substring(0, 80); }
    if (server.hasArg("voice")) cfg.voice = server.arg("voice").substring(0, 48);
    if (server.hasArg("vol")) cfg.vol = constrain(server.arg("vol").toInt(), 0, 100);
    if (server.hasArg("auto")) { cfg.autoRead = server.arg("auto") == "1"; if (!cfg.autoRead) stopSpeech(); }
    if (server.hasArg("fb")) cfg.fallback = server.arg("fb") == "1";
    if (server.hasArg("sby")) cfg.sby = server.arg("sby") == "1";
    if (server.hasArg("sens")) cfg.sens = constrain(server.arg("sens").toInt(), 0, 10);
    if (server.hasArg("cyc")) { cfg.cycles = constrain(server.arg("cyc").toInt(), 1, 10); cyclesLeft = cfg.cycles; }
    if (server.hasArg("alarm")) cfg.alarm = server.arg("alarm") == "1";
    if (server.hasArg("alertRead")) cfg.alertRead = server.arg("alertRead") == "1";
    if (server.hasArg("orient")) { cfg.orient = constrain(server.arg("orient").toInt(), 0, 3); orientChanged = true; }
    if (server.hasArg("analog")) cfg.analog = server.arg("analog") == "1";
    if (server.hasArg("alarmVol")) cfg.alarmVol = constrain(server.arg("alarmVol").toInt(), 0, 2);
    if (server.hasArg("rate")) cfg.rate = constrain(server.arg("rate").toInt(), 100, 150);
    if (server.hasArg("qs")) {  // [{"n":"SAP","s":"SAP.DE"}, ...]
      JsonDocument q;
      if (!deserializeJson(q, server.arg("qs")) && q.is<JsonArray>())
        for (int k = 0; k < LIST_N && k < (int)q.size(); k++) {
          String sy = q[k]["s"] | "", nm = q[k]["n"] | "";
          sy.trim(); sy.toUpperCase(); nm.trim();
          if (!sy.length() || sy.length() > 20) continue;
          if (!nm.length()) nm = sy;
          if (sy != cfg.sym[k]) { quotes[k].has = false; quotes[k].err = ""; quotes[k].cur = ""; qsChanged = true; }
          cfg.sym[k] = sy; cfg.symName[k] = nm.substring(0, 20);
        }
    }
    if (server.hasArg("ninaArs")) {
      String a = server.arg("ninaArs");
      a.trim();
      if (a.length() == 5) a += "0000000";  // district key
      bool ok = a.length() == 12;
      for (char ch : a) ok = ok && isdigit((unsigned char)ch);
      if (ok && a != cfg.ninaArs) {
        cfg.ninaArs = a;
        cfg.ninaName = server.hasArg("ninaName") ? server.arg("ninaName").substring(0, 40) : a;
        nina = NinaData();
        ninaChanged = true;
      }
    }
    if (server.hasArg("ninaAlarm")) cfg.ninaAlarm = server.arg("ninaAlarm") == "1";
    if (server.hasArg("ninaDwd")) { bool v = server.arg("ninaDwd") == "1"; if (v != cfg.ninaDwd) { cfg.ninaDwd = v; ninaChanged = true; } }
    if (server.hasArg("walk")) cfg.walk = constrain(server.arg("walk").toInt(), 0, 60);
    if (server.hasArg("buf")) cfg.buf = constrain(server.arg("buf").toInt(), 0, 30);
    if (server.hasArg("aqPlace")) { String p = server.arg("aqPlace"); p.trim(); if (p.length()) cfg.aqPlace = p.substring(0, 20); }
    if (server.hasArg("aqLat") || server.hasArg("aqLon")) {
      String la = server.hasArg("aqLat") ? server.arg("aqLat") : String(cfg.aqLat, 4), lo = server.hasArg("aqLon") ? server.arg("aqLon") : String(cfg.aqLon, 4);
      la.replace(',', '.'); lo.replace(',', '.');
      float lat = la.toFloat(), lon = lo.toFloat();
      if (lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180 && (lat != 0 || lon != 0) && (lat != cfg.aqLat || lon != cfg.aqLon)) {
        cfg.aqLat = lat; cfg.aqLon = lon; air = AirData(); airChanged = true;
      }
    }
    if (server.hasArg("aqLed")) {
      bool v = server.arg("aqLed") == "1";
      ledOff = cfg.aqLed && !v;
      if (v && !cfg.aqLed && !air.has) airChanged = true;  // the LED needs the values even when the page is off
      cfg.aqLed = v;
    }
    saveConfig();
    wxChanged = cfg.lat != oldLat || cfg.lon != oldLon;
    routerChanged = cfg.router != oldRouter;
    if (wxChanged) wx.has = false;
    if (routerChanged) { dsl.has = false; net.since = 0; }
    if (wasteChanged) { waste.has = false; waste.err = ""; }
    if (stopsChanged) for (int k = 0; k < MAX_STOPS; k++) deps[k] = Departures();
  }
  if (wxChanged) nextWx = millis();
  if (routerChanged) { nextDsl = millis(); nextNet = millis(); }
  if (wasteChanged) nextWaste = millis();
  if (stopsChanged) for (int k = 0; k < MAX_STOPS; k++) nextDep[k] = millis();
  if (ninaChanged) nextNina = millis();
  if (qsChanged) for (int k = 0; k < LIST_N; k++) nextQuote[k] = millis();
  if (airChanged) nextAir = millis();
  if (ledOff && !ttsState && !asleep) rgbLedWrite(LED_PIN, 0, 0, 0);
  applyBrightness(true);
  redrawNow = true;
  sendState();
}

void handleScreen() {  // PNG of the page currently shown, or of page ?p=<key> (&more=1: news detail or text view, &part=n, &demo=1: sample message)
  size_t len = 0;
  LGFX_Sprite *src = cur;
  int p = server.hasArg("p") ? pageByKey(server.arg("p")) : -1;
  if (p >= 0) {
    int keep = detailPage, keepPart = textPart;
    if (server.hasArg("more")) { detailPage = p; textPart = max(0, (int)server.arg("part").toInt() - 1); }  // &part=2: second text part
    TttGame keepTtt = ttt;
    int keepShow = promiShow;
    if (p == P_TTT && server.hasArg("more")) {  // a game in progress (&part=2: won, with the result panel)
      static const int8_t B1[9] = {1, 2, 0, 0, 1, 0, 2, 0, 0}, B2[9] = {1, 2, 0, 2, 1, 0, 2, 0, 1};
      bool end = server.arg("part") == "2";
      memcpy(ttt.b, end ? B2 : B1, 9);
      ttt.on = true; ttt.turn = 1; ttt.result = end ? 1 : 0; ttt.line = end ? 6 : -1; ttt.overlay = end;
      ttt.endAt = millis() - 5000; ttt.msg = TTT_WIN[1];
      if (!tttPlayed()) { ttt.won = 2; ttt.lost = 3; ttt.drawn = 1; }
    }
    int keepPhoto = photoShow;
    if (p == P_PROMI && server.hasArg("n")) promiShow = server.arg("n").toInt();  // &n=2: third person of the day
    if (p == P_PHOTO && server.hasArg("n")) photoShow = server.arg("n").toInt();  // &n=2: third photo
    int keepHist = histPos;
    if (p == P_HIST) histPos = server.hasArg("n") ? server.arg("n").toInt() : 0;  // &n=1: second screen
    // &demo=1 on "Eilmeldung" or "Warnung (NINA)": the sample message, silently (for screenshots, no tone or siren)
    bool demo = server.hasArg("demo") && (p == P_BREAK || p == P_NINA);
    BreakData keepBrk;
    NinaData keepNina;
    if (demo) {
      Lock l;
      keepBrk = brk; keepNina = nina;
      if (p == P_BREAK) {
        brk.time = clockValid() ? hhmm(time(nullptr)) : String("");
        brk.title = "Probe: So sieht eine Eilmeldung auf JADE Touch aus";
        brk.text = "Echte Eilmeldungen kommen von tagesschau.de. Diese Testmeldung verschwindet nach drei Minuten.";
        typographyToLatin1(brk.title); typographyToLatin1(brk.text);
        brk.active = true;
      } else {
        nina.time = clockValid() ? hhmm(time(nullptr)) : String("");
        nina.head = "Probe: So sieht eine Warnung auf JADE Touch aus";
        nina.text = "Echte Warnungen kommen von der Warn-App NINA des Bundesamts für Bevölkerungsschutz. Diese Probe verschwindet nach drei Minuten.";
        nina.sev = "Severe"; nina.provider = "Probe"; nina.n = 1; nina.active = true;
      }
    }
    renderFrame(nxt, p);
    if (demo) { Lock l; brk = keepBrk; nina = keepNina; }
    ttt = keepTtt; promiShow = keepShow; photoShow = keepPhoto; histPos = keepHist;
    detailPage = keep; textPart = keepPart;
    src = nxt;
  }
  void *png = src->createPng(&len, 0, 0, W, H);
  if (!png) { server.send(500, "text/plain", "no memory"); return; }
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "image/png", (const char *)png, len);
  free(png);
}

int curPage = -1;
void handleSpeak() {  // POST /api/speak [text=...]: read the given text or the current page
  String t = server.hasArg("text") ? server.arg("text").substring(0, 1500) : speechText(curPage < 0 ? P_CLOCK : curPage);
  if (ttsState) stopSpeech();
  else speak(t);
  server.send(200, "text/plain", "ok");
}

void handleRestart() {
  server.send(200, "text/plain", "ok");
  delay(500);
  ESP.restart();
}

void handleWifiReset() {
  server.send(200, "text/plain", "ok");
  delay(500);
  WiFiManager wm;
  wm.resetSettings();
  ESP.restart();
}

// ---------------- microSD card (read only so far) ----------------
bool sdMount() {  // also later: a card may be put in while JADE is running
  if (sdOk && SD_MMC.cardType() != CARD_NONE) return true;
  SD_MMC.end();
  sdOk = false;
  if (!SD_MMC.setPins(SD_CLK, SD_CMD, SD_D0, SD_D1, SD_D2, SD_D3)) return false;
  if (SD_MMC.begin("/sdcard", false, false, SDMMC_FREQ_DEFAULT)) sd4bit = true;
  else {
    SD_MMC.end();
    SD_MMC.setPins(SD_CLK, SD_CMD, SD_D0);
    if (!SD_MMC.begin("/sdcard", true, false, SDMMC_FREQ_DEFAULT)) return false;
    sd4bit = false;
  }
  sdOk = SD_MMC.cardType() != CARD_NONE;
  return sdOk;
}
const char *sdType() {
  switch (SD_MMC.cardType()) { case CARD_MMC: return "MMC"; case CARD_SD: return "SD"; case CARD_SDHC: return "SDHC/SDXC"; default: return "keine"; }
}
void handleSd() {  // GET /api/sd[?dir=/pfad]: card and directory listing
  JsonDocument d;
  bool ok = sdMount();
  d["ok"] = ok;
  if (ok) {
    d["type"] = sdType(); d["bus"] = sd4bit ? "4 Bit" : "1 Bit";
    d["sizeMB"] = (uint32_t)(SD_MMC.cardSize() / 1048576ULL);
    d["totalMB"] = (uint32_t)(SD_MMC.totalBytes() / 1048576ULL);
    d["usedMB"] = (uint32_t)(SD_MMC.usedBytes() / 1048576ULL);
    String dir = server.hasArg("dir") ? server.arg("dir") : String("/");
    File root = SD_MMC.open(dir);
    JsonArray files = d["files"].to<JsonArray>();
    if (root && root.isDirectory()) {
      int n = 0;
      for (File f = root.openNextFile(); f && n < 200; f = root.openNextFile(), n++) {
        JsonObject o = files.add<JsonObject>();
        o["n"] = String(f.name()); o["d"] = f.isDirectory();
        if (!f.isDirectory()) o["s"] = (uint32_t)f.size();
        f.close();
      }
    } else d["err"] = "Ordner nicht gefunden";
  }
  String out;
  serializeJson(d, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}

// ---- Bilderrahmen: photos on the card ----
bool photoName(const String &n) {  // a JPEG, not a hidden file (the Mac leaves "._001.jpg" files on the card)
  String l = n;
  l.toLowerCase();
  return !l.startsWith(".") && (l.endsWith(".jpg") || l.endsWith(".jpeg"));
}
void nextPhoto() {  // choose the photo for the next time the page appears
  Lock l;
  photoShow = max(0, photoMix.next(photos, esp_random));
}
void photoShown() {  // the photo is on the display: remember it, also across a restart
  Lock l;
  if (!photoMix.shown(photos, photoShow)) return;
  Preferences pr;
  pr.begin("jade", false);
  pr.putULong64("photoMix", (uint64_t)photoMix.seed << 32 | photoMix.pos);
  pr.end();
}
void loadPhotoMix() {
  Preferences pr;
  pr.begin("jade", true);
  uint64_t v = pr.getULong64("photoMix", 0);
  pr.end();
  photoMix.seed = v ? (uint32_t)(v >> 32) : esp_random();
  photoMix.pos = (uint32_t)v;
}
void scanPhotos() {
  std::vector<String> list;
  if (sdMount()) {
    File dir = SD_MMC.open(PHOTO_DIR);
    if (dir && dir.isDirectory())
      for (File f = dir.openNextFile(); f && list.size() < 1000; f = dir.openNextFile()) {
        String n = f.name();
        int sl = n.lastIndexOf('/');
        if (sl >= 0) n = n.substring(sl + 1);
        if (!f.isDirectory() && photoName(n)) list.push_back(n);
        f.close();
      }
  }
  std::sort(list.begin(), list.end(), [](const String &a, const String &b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
  Lock l;
  photos = list;
  photosVer++;
  nextPhoto();
}
bool safePhoto(const String &n) { return n.length() && n.length() < 64 && n.indexOf('/') < 0 && n.indexOf("..") < 0 && photoName(n); }

void handlePhotoList() {  // GET /api/photos: card, photos, the one shown
  if (!sdOk) scanPhotos();  // a card put in later
  JsonDocument d;
  d["sd"] = sdOk ? String(sdType()) + ", " + String((uint32_t)(SD_MMC.usedBytes() / 1048576ULL)) + " von " +
                       String((uint32_t)(SD_MMC.totalBytes() / 1048576ULL)) + " MB belegt"
                 : String("Keine Speicherkarte");
  d["ok"] = sdOk;
  JsonArray a = d["files"].to<JsonArray>();
  { Lock l; for (auto &n : photos) a.add(n); d["cur"] = photos.size() ? photoShow % (int)photos.size() : -1; }
  String out;
  serializeJson(d, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}
void handlePhotoFile() {  // GET /photo?f=001.jpg
  String n = server.arg("f");
  if (!sdOk || !safePhoto(n)) { server.send(404, "text/plain", "not found"); return; }
  File f = SD_MMC.open(String(PHOTO_DIR) + "/" + n);
  if (!f) { server.send(404, "text/plain", "not found"); return; }
  server.sendHeader("Cache-Control", "no-cache");
  server.streamFile(f, "image/jpeg");
  f.close();
}
// upload (POST /api/photo, multipart): stored as the next number, e.g. 032.jpg. The web interface shrinks the photos
// in the browser first (640 px, baseline JPEG); here only the size and the JPEG format are checked.
File upFile;
String upName, upErr;
size_t upSize = 0;
String nextPhotoName() {
  int mx = 0;
  { Lock l; for (auto &n : photos) mx = max(mx, (int)n.toInt()); }
  char b[16];
  snprintf(b, sizeof b, "%03d.jpg", mx + 1);
  return b;
}
int jpgKind(File &f) {  // 0 baseline JPEG, 1 progressive or other kind the decoder cannot read, -1 no JPEG
  uint8_t h[4];
  f.seek(0);
  if (f.read(h, 2) != 2 || h[0] != 0xFF || h[1] != 0xD8) return -1;
  for (int k = 0; k < 64; k++) {
    if (f.read(h, 4) != 4 || h[0] != 0xFF) return -1;
    uint8_t m = h[1];
    if (m == 0xC0 || m == 0xC1) return 0;
    if (m >= 0xC2 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) return 1;
    if (!f.seek(f.position() + ((h[2] << 8) | h[3]) - 2)) return -1;
  }
  return -1;
}
void handlePhotoUpload() {
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    upErr = ""; upSize = 0;
    if (!sdMount()) { upErr = "Keine Speicherkarte"; return; }
    if (!SD_MMC.exists(PHOTO_DIR)) SD_MMC.mkdir(PHOTO_DIR);
    upName = nextPhotoName();
    upFile = SD_MMC.open(String(PHOTO_DIR) + "/" + upName, FILE_WRITE);
    if (!upFile) upErr = "Speichern nicht möglich";
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (!upFile || upErr.length()) return;
    upSize += up.currentSize;
    if (upSize > 4UL * 1048576) { upErr = "Foto zu groß"; return; }
    if (upFile.write(up.buf, up.currentSize) != up.currentSize) upErr = "Karte voll?";
  } else if (up.status == UPLOAD_FILE_END || up.status == UPLOAD_FILE_ABORTED) {
    if (!upFile) return;
    if (up.status == UPLOAD_FILE_ABORTED) upErr = "Übertragung abgebrochen";
    if (!upErr.length()) {
      upFile.close();
      upFile = SD_MMC.open(String(PHOTO_DIR) + "/" + upName, FILE_READ);
      int k = upFile ? jpgKind(upFile) : -1;
      if (k) upErr = k > 0 ? "Progressives JPEG, kann das Display nicht zeigen" : "Kein JPEG";
    }
    upFile.close();
    if (upErr.length()) SD_MMC.remove(String(PHOTO_DIR) + "/" + upName);
  }
}
void handlePhotoUploadDone() {
  if (upErr.length()) { server.send(400, "text/plain", upErr); return; }
  scanPhotos();
  { Lock l; for (int i = 0; i < (int)photos.size(); i++) if (photos[i] == upName) photoShow = i; }  // show the new one next
  server.send(200, "text/plain", upName);
}
// upload of the offline file for "Heute vor ..." (POST /api/history, multipart, built by tools/build_history.py):
// written to /history/fallback.tmp, checked (starts with a line "MM-DD|year|text") and then renamed to fallback.txt,
// so a broken transfer keeps the old file.
//   curl -F f=@history/fallback.txt http://jade-touch.local/api/history
File hiFile;
String hiErr;
size_t hiSize = 0;
void handleHistUpload() {
  HTTPUpload &up = server.upload();
  String tmp = String(HIST_DIR) + "/fallback.tmp";
  if (up.status == UPLOAD_FILE_START) {
    hiErr = ""; hiSize = 0;
    if (!sdMount()) { hiErr = "Keine Speicherkarte"; return; }
    if (!SD_MMC.exists(HIST_DIR)) SD_MMC.mkdir(HIST_DIR);
    hiFile = SD_MMC.open(tmp, FILE_WRITE);
    if (!hiFile) hiErr = "Speichern nicht möglich";
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (!hiFile || hiErr.length()) return;
    if (!hiSize) {  // first block: "MM-DD|" at the start
      const uint8_t *b = up.buf;
      if (up.currentSize < 7 || !isdigit(b[0]) || !isdigit(b[1]) || b[2] != '-' || !isdigit(b[3]) || !isdigit(b[4]) || b[5] != '|') {
        hiErr = "Keine fallback.txt (Zeilen MM-DD|Jahr|Text)"; return;
      }
    }
    hiSize += up.currentSize;
    if (hiSize > 32UL * 1048576) { hiErr = "Datei zu groß"; return; }
    if (hiFile.write(up.buf, up.currentSize) != up.currentSize) hiErr = "Karte voll?";
  } else if (up.status == UPLOAD_FILE_END || up.status == UPLOAD_FILE_ABORTED) {
    if (!hiFile) return;
    if (up.status == UPLOAD_FILE_ABORTED) hiErr = "Übertragung abgebrochen";
    if (!hiErr.length() && !hiSize) hiErr = "Leere Datei";
    hiFile.close();
    if (!hiErr.length()) {
      String dst = String(HIST_DIR) + "/fallback.txt";
      SD_MMC.remove(dst);
      if (!SD_MMC.rename(tmp, dst)) hiErr = "Umbenennen nicht möglich";
    }
    if (hiErr.length()) SD_MMC.remove(tmp);
  }
}
void handleHistUploadDone() {
  if (!hiErr.length() && !hiSize) hiErr = "Keine Datei";
  if (hiErr.length()) { server.send(400, "text/plain", hiErr); return; }
  server.send(200, "text/plain", "fallback.txt gespeichert, " + String(hiSize) + " Bytes");
}
void handlePhotoDelete() {  // POST /api/photo/del f=001.jpg
  String n = server.arg("f");
  if (!sdOk || !safePhoto(n) || !SD_MMC.remove(String(PHOTO_DIR) + "/" + n)) { server.send(404, "text/plain", "not found"); return; }
  scanPhotos();
  redrawNow = true;
  server.send(200, "text/plain", "ok");
}

// ---------------- firmware update over WLAN ----------------
void otaScreen(const char *title, const String &line, int pct) {
  G = cur;
  fillBg(cur);
  txt(title, 14, 60, &fB25, C_LBL);
  txt(line, 14, 110, &fR17, C_SEC);
  if (pct >= 0) {
    cur->fillSmoothRoundRect(14, 140, LW, 16, 8, C_CELL2);
    if (pct > 0) cur->fillSmoothRoundRect(14, 140, max(16, pct * LW / 100), 16, 8, C_BLUE);
  }
  cur->pushSprite(0, 0);
}

volatile bool otaBusy = false;  // a firmware update is running: fetchTask pauses
void setupOta() {
  ArduinoOTA.setHostname(HOSTNAME);
  // wait up to 10 s for the next piece instead of 1 s: WLAN often stalls longer (Bluetooth shares the radio,
  // a busy access point); with 1 s the update broke off with "Connection reset by peer"
  ArduinoOTA.setTimeout(10000);
  if (strlen(OTA_PASSWORD)) ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([] {
    otaBusy = true;  // no more downloads (fetchTask)
    stopSpeech();
    tft.setBrightness(max(4, (int)cfg.contrast));
    otaScreen("Update", "Neue Firmware wird geladen", 0);
  });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    static int lastPct = -1;
    int p = total ? done * 100 / total : 0;
    if (p != lastPct) { lastPct = p; otaScreen("Update", String(p) + " %", p); }
  });
  ArduinoOTA.onEnd([] { otaScreen("Update fertig", "JADE startet neu ...", 100); });
  ArduinoOTA.onError([](ota_error_t e) {
    otaBusy = false;
    const char *why = e == OTA_AUTH_ERROR ? "Falsches Passwort" : e == OTA_BEGIN_ERROR ? "Kein Platz" :
                      e == OTA_CONNECT_ERROR ? "Verbindung" : e == OTA_RECEIVE_ERROR ? "Empfang" : "Abschluss";
    otaScreen("Update fehlgeschlagen", why, -1);
    delay(3000);
    applyBrightness(true);
    redrawNow = true;
  });
  ArduinoOTA.begin();
}

// ---------------- background fetching (core 0) ----------------
bool due(unsigned long t) { return (long)(millis() - t) >= 0; }
bool needWeather() { return cfg.pages[P_RAIN] || cfg.pages[P_WX]; }

bool pageOn(int p) {
  if (!cfg.pages[p]) return false;
  if (p == P_DEP) return cfg.nStops > 0;
  if (p == P_WASTE) return cfg.wStreet.length() > 0;
  if (p >= P_NEWS1 && p <= P_NEWS3) return !news.has || p - P_NEWS1 < news.n;
  if (p == P_BREAK) return brk.active && millis() - brk.since < BREAK_MAX;  // only while there is breaking news
  if (p == P_NINA) return nina.active;                                     // only while there is a warning
  if (p == P_PHOTO) return !photos.empty();                                 // only with photos on the card
  if (p == P_HIST) return !hist.has || hist.year[0] || hist.year[1] || hist.year[2];  // not on days without an event
  return true;
}

void fetchOne() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (cfg.pages[P_BREAK] && due(nextBreak)) { nextBreak = millis() + (fetchBreaking() ? BREAK_EVERY : 2 * RETRY); return; }
  if (cfg.pages[P_NINA] && due(nextNina)) { nextNina = millis() + (fetchNina() ? NINA_EVERY : RETRY); return; }
  if (cfg.pages[P_NET] && due(nextNet)) { nextNet = millis() + (fetchNet() ? NET_EVERY : RETRY); return; }
  bool wantNews = cfg.pages[P_NEWS1] || cfg.pages[P_NEWS2] || cfg.pages[P_NEWS3];
  if (wantNews && due(nextNews)) { nextNews = millis() + (fetchNews() ? NEWS_EVERY : 5 * RETRY); return; }
  if (cfg.pages[P_DSL] && due(nextDsl)) { nextDsl = millis() + (fetchDsl() ? DSL_EVERY : RETRY); return; }
  if (needWeather() && due(nextWx)) { nextWx = millis() + (fetchWeather() ? WX_EVERY : RETRY); return; }
  if (cfg.pages[P_DEP])
    for (int i = 0; i < cfg.nStops; i++)
      if (due(nextDep[i])) { nextDep[i] = millis() + (fetchDepartures(i) ? DEP_EVERY : RETRY); return; }
  if (pageOn(P_WASTE) && due(nextWaste)) { nextWaste = millis() + (fetchWaste() ? WASTE_EVERY : 5 * RETRY); return; }
  for (int i = 0; i < LIST_N; i++) {
    int pg = i < 3 ? P_STOCKS : P_ETFS;
    if (cfg.pages[pg] && due(nextQuote[i])) { nextQuote[i] = millis() + (fetchQuote(i) ? QUOTE_EVERY : RETRY); return; }
  }
  if (cfg.pages[P_PROMI] && due(nextPromi)) { nextPromi = millis() + fetchPromi(); return; }
  if ((cfg.pages[P_AIR] || cfg.aqLed) && due(nextAir)) { nextAir = millis() + (fetchAir() ? AIR_EVERY : RETRY); return; }
  if (cfg.pages[P_HIST] && due(nextHist)) {  // without any events yet (time not set after the start): again in a minute
    bool ok = fetchHistory();
    nextHist = millis() + (ok ? HIST_EVERY : hist.has ? HIST_RETRY : RETRY);
    return;
  }
}

// Downloads begin 15 s after the start and pause during a firmware update: right after a restart there is enough
// internal RAM for an update over WLAN (build.sh ota restarts the display first), the downloads would take it
const unsigned long FETCH_START = 15000;
void fetchTask(void *) {
  for (;;) {
    if (!otaBusy && millis() > FETCH_START) fetchOne();
    delay(100);
  }
}

// ---------------- audio ----------------
void setupAudio() {
  pinMode(AMP_EN, OUTPUT);
  digitalWrite(AMP_EN, HIGH);  // amplifier off until something is spoken
  i2s.setPins(I2S_BCK, I2S_WS, I2S_DOUT, I2S_DIN, I2S_MCK);
  if (!i2s.begin(I2S_MODE_STD, EXAMPLE_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) Serial.println("I2S init failed");
  else if (es8311_codec_init() != ESP_OK) Serial.println("ES8311 init failed");
  else xTaskCreatePinnedToCore(micTask, "mic", 4096, nullptr, 1, nullptr, 1);
}

// ---------------- main ----------------
// next / previous page in display order; cur < 0 starts at the top
int stepPage(int from, int dir) {
  int pos = -1;
  for (int o = 0; o < P_COUNT; o++) if (cfg.order[o] == from) pos = o;
  if (pos < 0 && dir < 0) pos = 0;
  for (int k = 1; k <= P_COUNT; k++) {
    int p = cfg.order[((pos + dir * k) % P_COUNT + P_COUNT) % P_COUNT];
    if (pageOn(p)) return p;
  }
  return P_CLOCK;
}

void setup() {
  Serial.begin(115200);
  mtx = xSemaphoreCreateRecursiveMutex();
  rgbLedWrite(LED_PIN, 0, 0, 0);
  tft.init();
  loadConfig();
  cyclesLeft = cfg.cycles;
  setOrientation();
  applyBrightness(true);
  Wire.begin(I2C_SDA, I2C_SCL, 400000);
  pinMode(TP_RST, OUTPUT); digitalWrite(TP_RST, LOW); delay(10); digitalWrite(TP_RST, HIGH);
  setupAudio();
  loadPhotoMix();
  scanPhotos();
  Serial.println(sdOk ? String("microSD: ") + sdType() + ", " + (uint32_t)(SD_MMC.cardSize() / 1048576ULL) + " MB, " + (sd4bit ? "4 Bit" : "1 Bit")
                           : String("microSD: keine Karte"));
  message("JADE", "Verbinde mit WLAN ...");

  WiFi.setHostname(HOSTNAME);
  WiFiManager wm;
  wm.setHostname(HOSTNAME);
  // after an update the router sometimes needs a while to accept the board again: several attempts, and the setup
  // hotspot gives up after 3 minutes (restart, try again) instead of waiting forever
  wm.setConnectTimeout(30);
  wm.setConnectRetries(3);
  wm.setConfigPortalTimeout(180);
  wm.setWiFiAutoReconnect(true);
  wm.setAPCallback([](WiFiManager *) {
    Serial.println("Setup-Hotspot aktiv: " + String(AP_NAME));
    G = cur;
    fillBg(cur);
    txt("WLAN einrichten", 14, 34, &fB20, C_LBL);
    cur->fillSmoothRoundRect(14, 50, 132, 132, 8, C_LBL);
    cur->qrcode((String("WIFI:S:") + AP_NAME + ";T:nopass;;").c_str(), 20, 56, 120, 2);
    int tx = PT ? 14 : 160, ty = PT ? 130 : 0;  // portrait: the text below the code
    txt("1. QR scannen oder", tx, 70 + ty, &fR14, C_SEC);
    txt("mit dem WLAN", tx, 92 + ty, &fR14, C_SEC);
    txt(AP_NAME, tx, 114 + ty, &fB14, C_LBL);
    txt("verbinden", tx, 136 + ty, &fR14, C_SEC);
    txt("2. 192.168.4.1", tx, 168 + ty, &fR14, C_SEC);
    txt("öffnen", tx + 16, 190 + ty, &fR14, C_SEC);
    cur->pushSprite(0, 0);
  });
  if (!wm.autoConnect(AP_NAME)) ESP.restart();
  WiFi.setSleep(false);  // snappier web interface and audio download

  configTzTime(TZ_BERLIN, "de.pool.ntp.org", "pool.ntp.org");
  setupOta();  // also starts mDNS
  MDNS.addService("http", "tcp", 80);
  server.on("/", HTTP_GET, [] {  // never from the browser cache: after an update the page must match the firmware
    server.sendHeader("Cache-Control", "no-cache");
    server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
  });
  server.on("/api/state", HTTP_GET, sendState);
  server.on("/api/config", HTTP_POST, handleConfig);
  server.on("/api/speak", HTTP_POST, handleSpeak);
  server.on("/screen", HTTP_GET, handleScreen);
  server.on("/api/breaking", HTTP_POST, [] {  // test: show a sample breaking news item with the warning tone (optional title=, text=)
    if (!cfg.pages[P_BREAK]) { server.send(409, "text/plain", "page off"); return; }
    {
      Lock l;
      brk.id = "test"; brk.time = clockValid() ? hhmm(time(nullptr)) : String("");
      brk.title = server.hasArg("title") ? server.arg("title").substring(0, 200) : String("Probe: So sieht eine Eilmeldung auf JADE Touch aus");
      brk.text = server.hasArg("text") ? server.arg("text").substring(0, 1500)
                                       : String("Echte Eilmeldungen kommen von tagesschau.de. Diese Testmeldung verschwindet nach drei Minuten.");
      typographyToLatin1(brk.title); typographyToLatin1(brk.text);
      brk.active = true; brk.test = true; brk.since = millis();
    }
    brkAlert = true;
    server.send(200, "text/plain", "ok");
  });
  server.on("/api/nina", HTTP_POST, [] {  // test: show a sample NINA warning with the siren
    if (!cfg.pages[P_NINA]) { server.send(409, "text/plain", "page off"); return; }
    {
      Lock l;
      nina.id = "test"; nina.key = "test"; nina.time = clockValid() ? hhmm(time(nullptr)) : String("");
      nina.head = "Probe: So sieht eine Warnung auf JADE Touch aus";
      nina.text = "Echte Warnungen kommen von der Warn-App NINA des Bundesamts für Bevölkerungsschutz. Diese Probe verschwindet nach drei Minuten.";
      nina.sev = "Severe"; nina.provider = "Probe"; nina.n = 1;
      nina.active = true; nina.test = true;
    }
    ninaTestAt = millis();
    ninaAlert = true;
    server.send(200, "text/plain", "ok");
  });
  server.on("/api/mic", HTTP_GET, [] {  // level meter for the sensitivity setting
    float m = micMax; micMax = -96;
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", String("{\"l\":") + (int)lroundf(m) + ",\"t\":" + (int)lroundf(micThreshold()) + ",\"s\":" + asleep + "}");
  });
  server.on("/api/tune", HTTP_POST, [] {  // test: play a Tic-Tac-Toe tune (k=3 win, 4 loss, 5 draw) without speech
    int k = server.hasArg("k") ? constrain(server.arg("k").toInt(), 3, 5) : 3;
    if (ttsState) { server.send(409, "text/plain", "busy"); return; }
    alertAndSpeak("", k);
    server.send(200, "text/plain", "ok");
  });
  server.on("/api/sd", HTTP_GET, handleSd);
  server.on("/api/photos", HTTP_GET, handlePhotoList);
  server.on("/photo", HTTP_GET, handlePhotoFile);
  server.on("/api/photo", HTTP_POST, handlePhotoUploadDone, handlePhotoUpload);
  server.on("/api/history", HTTP_POST, handleHistUploadDone, handleHistUpload);
  server.on("/api/photo/del", HTTP_POST, handlePhotoDelete);
  server.on("/wifi", HTTP_POST, handleWifiReset);
  server.on("/api/restart", HTTP_POST, handleRestart);
  server.begin();

  String ip = WiFi.localIP().toString();
  Serial.println("WLAN verbunden, IP " + ip + ", http://" + HOSTNAME + ".local");
  message("WLAN verbunden", "Einstellungen im Browser:", (String(HOSTNAME) + ".local").c_str(), ip.c_str());
  xTaskCreatePinnedToCore(fetchTask, "fetch", 16384, nullptr, 1, nullptr, 0);
  delay(3000);
}

Touch touch;
bool wakeFromStandby = false;
int pendingRead = -1;  // page to read aloud as soon as the speech output is free

unsigned long brkHoldUntil = 0;  // a new breaking news item or warning stays at least BREAK_HOLD
int alertPending = -1;           // page whose warning sound is still to be played

unsigned long pageMs(int p) {  // how long a page stays
  if (p == detailPage && p >= P_NEWS1 && p <= P_NEWS3) {  // average reading speed, about 180 words a minute
    String t = news.title[p - P_NEWS1] + " " + news.text[p - P_NEWS1];
    int words = 1;
    for (unsigned i = 0; i < t.length(); i++) if (t[i] == ' ') words++;
    return constrain(words * 60000UL / 180 + 2000, 6000UL, 45000UL);
  }
  if (p == P_BREAK || p == P_NINA) {  // as long as it takes to read, at least the set time
    String t = p == P_BREAK ? brk.title + " " + brk.text : nina.head + " " + nina.text;
    int words = 1;
    for (unsigned i = 0; i < t.length(); i++) if (t[i] == ' ') words++;
    unsigned long parts = (p == P_BREAK && brkCut) || (p == P_NINA && ninaCut) ? textParts(p == P_BREAK ? brk.text : nina.text) + 1 : 1;
    return max(max(cfg.secs[p] * 1000UL, parts * 6000UL), constrain(words * 60000UL / 180 + 2000, 6000UL, 60000UL));
  }
  if (p == P_HIST) { Lock l; return histMsBefore(HIST_SCR); }  // all screens of the page (periods and text parts)
  return cfg.secs[p] * 1000UL;
}

bool textManual = false;     // the text view of breaking news / a warning was changed by a tap: no more automatic switching
unsigned long textStart = 0;

// screen of "Heute vor ..." next to the one being shown, -1: none (then a swipe changes the page)
int histNeighbour(int dir) {
  if (curPage != P_HIST || !hist.has) return -1;
  Lock l;
  int to = histPos + dir;
  return to >= 0 && to < histScreens().n ? to : -1;
}

void slideHist() {  // the screen histPos slides in like a new page
  renderFrame(nxt, P_HIST);
  animate(0, -W);
  std::swap(cur, nxt);
  pushFooter();
}

void pageShown(int p) {  // called whenever a new page appears
  static int last = -1;
  if (last == P_PROMI && p != P_PROMI && promiCount() > 0) promiShow = (promiShow + 1) % promiCount();  // next time the next person
  if (last == P_PHOTO && p != P_PHOTO) nextPhoto();  // and the next photo
  if (p == P_PHOTO) photoShown();
  last = p;
  if (p != P_TTT) ttt.on = false;  // leaving the game ends it
  if (p != detailPage) detailPage = -1;
  if (p == P_HIST) histPos = 0;
  textManual = false; textStart = millis();
  if (cfg.autoRead && !isNight() && canSpeak() && p != P_PHOTO) pendingRead = p;
}

// ---- standby ----
unsigned long sleptAt = 0;

void breathe() {  // the rear LED breathes calmly while the display sleeps (about 12 breaths a minute)
  static int last = -1;
  float t = (millis() - sleptAt) % 5000 / 5000.0f, v = 0.5f - 0.5f * cosf(t * 2 * PI);
  int b = (int)lroundf(v * v * 28);
  if (b != last) { rgbLedWrite(LED_PIN, 0, b / 3, b); last = b; }
}

void goToSleep() {
  stopSpeech();
  pendingRead = -1;
  asleep = true;
  sleptAt = millis();
  applyBrightness(true);
}

void setAutoRead(bool on) {
  { Lock l; cfg.autoRead = on; saveConfig(); }
  toast(on ? "Automatisch vorlesen: ein" : "Automatisch vorlesen: aus");
}

// ---- memory care: the free heap drops for a few seconds during every HTTPS download (about 45 KB for TLS) and then
// recovers. Over days the heap can still fragment until no block is large enough for a TLS connection. Checked every
// minute: if the largest free block stays too small for 10 minutes, JADE Touch restarts (only when nothing is being
// spoken or announced). As prevention it also restarts at 4:00 in the morning after 3 days of uptime.
const uint32_t MEM_MIN_BLOCK = 40000, MEM_MIN_FREE = 60000;
int memLow = 0;                 // minutes in a row with too little memory

bool memBusy() {  // a restart now would interrupt something
  bool alert;
  { Lock l; alert = (brk.active && !brk.test) || (nina.active && !nina.test); }
  return ttsState || alertPending >= 0 || (long)(millis() - brkHoldUntil) < 0 || (alert && !isNight());
}

void memRestart(const char *why) {
  Serial.printf("Neustart (%s): frei %u, größter Block %u\n", why, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  Serial.flush();
  delay(100);
  ESP.restart();
}

void memCheck() {
  static unsigned long last = 0;
  if (millis() - last < 60000) return;
  last = millis();
  uint32_t freeH = ESP.getFreeHeap(), block = ESP.getMaxAllocHeap();
  memBlockMin = min(memBlockMin, block);
  memLow = (block < MEM_MIN_BLOCK || freeH < MEM_MIN_FREE) ? memLow + 1 : 0;
  if (memLow >= 10 && !memBusy()) memRestart("zu wenig Speicher");
  time_t t = time(nullptr);
  struct tm l;
  localtime_r(&t, &l);
  if (l.tm_year > 124 && l.tm_hour == 4 && l.tm_min < 10 && millis() > 3UL * 86400000UL && !memBusy())
    memRestart("vorbeugend nach 3 Tagen");
}

// Luftqualität on the rear LED (setting "LED in Ampelfarbe"): softly in the colour of the index class while the display
// is on; not at night, and not while the voice, the warning tone or the siren use the LED
void aqiLed() {
  if (!cfg.aqLed || ttsState || alertPending >= 0) return;
  uint32_t c = 0;
  { Lock l; if (air.has && air.aqi >= 0 && !isNight()) c = AQI_COL[aqiClass(air.aqi)]; }
  const int LV = 28;  // like the breathing in standby
  rgbLedWrite(LED_PIN, (c >> 16) * LV / 255, ((c >> 8) & 255) * LV / 255, (c & 255) * LV / 255);
}

void loop() {
  ArduinoOTA.handle();
  memCheck();
  server.handleClient();
  if (orientChanged) {  // new orientation from the web interface: redraw at once
    orientChanged = false;
    setOrientation();
    tft.fillScreen(C_TOP);
    if (curPage >= 0) { renderFrame(cur, curPage); cur->pushSprite(0, 0); }
  }

  static unsigned long shownAt = 0, lastDraw = 0;
  static int dragDir = 0;     // neighbour rendered into nxt: +1 next, -1 previous
  static bool dragging = false;

  // ---- touch: swipe to change pages, tap the button to read aloud ----
  int x, y;
  bool down = readTouch(x, y);
  if (down && !touch.down) {
    touch = {true, x, y, x, y, millis()};
    dragging = false; dragDir = 0;
    cyclesLeft = cfg.cycles;  // someone is using the display: the standby countdown starts again
    if (asleep) {             // the first touch only wakes the display
      wakeFromStandby = true;
      touch.down = false;
      while (readTouch(x, y)) delay(20);
      return;
    }
    if (displayDark || (isNight() && (long)(millis() - wakeUntil) >= 0 && cfg.nightOff)) {  // first touch at night only wakes
      wakeUntil = millis() + 30000;
      applyBrightness(true);
      touch.down = false;
      while (readTouch(x, y)) delay(20);
      return;
    }
    if (isNight()) { wakeUntil = millis() + 30000; applyBrightness(true); }
  } else if (down && touch.down) {
    touch.x = x; touch.y = y;
    int dx = x - touch.x0, dy = y - touch.y0;
    if (!dragging && abs(dx) > 12 && abs(dx) > abs(dy)) dragging = true;
    if (dragging) {
      int dir = dx < 0 ? 1 : -1;
      if (dir != dragDir) {
        dragDir = dir;
        int keep = histPos, to = histNeighbour(dir);  // "Heute vor ...": its screens are swiped through like pages
        if (to >= 0) histPos = to;
        else if (curPage != P_HIST) keep = histPos = 0;  // the page always starts with its first screen
        renderFrame(nxt, to >= 0 ? curPage : stepPage(curPage, dir));
        histPos = keep;
      }
      composite(constrain(dx, -W, W));
    }
  } else if (!down && touch.down) {
    touch.down = false;
    int dx = touch.x - touch.x0, dy = touch.y - touch.y0;
    unsigned long dt = millis() - touch.t0;
    if (dragging) {
      dragging = false;
      if (abs(dx) > 80 || (abs(dx) > 30 && dt < 300)) {  // far enough or a quick flick: change page
        stopSpeech();
        animate(dx, dx < 0 ? -W : W);
        std::swap(cur, nxt);
        int to = histNeighbour(dragDir);
        if (to >= 0) {  // stays on the page, the remaining screens keep their time
          pushFooter();
          Lock l;
          histPos = to;
          textStart = shownAt = millis() - histMsBefore(histPos);
          lastDraw = millis();
          return;
        }
        curPage = stepPage(curPage, dragDir);
        pushFooter();
        pageShown(curPage);
      } else animate(dx, 0);  // snap back
      shownAt = lastDraw = millis();
      return;
    }
    if (abs(dx) < 15 && abs(dy) < 15 && touch.x0 >= BTN_X - 10 && touch.y0 >= BTN_Y - 14 && curPage != P_PHOTO) {  // the button
      pendingRead = -1;
      if (dt >= 700) {  // long press: switch automatic reading on or off
        setAutoRead(!cfg.autoRead);
        if (!cfg.autoRead) stopSpeech();
        else if (!ttsState) speak(speechText(curPage));
      } else if (ttsState) {  // "Stumm": stop, and end automatic reading
        stopSpeech();
        if (cfg.autoRead) setAutoRead(false);
      } else speak(speechText(curPage));
      shownAt = millis();
      redrawNow = true;
    } else if (abs(dx) < 15 && abs(dy) < 15 && curPage == P_TTT) {  // Tic-Tac-Toe: start a game, set a mark
      pendingRead = -1;
      tttTap(touch.x0, touch.y0);
      renderFrame(cur, curPage);
      cur->pushSprite(0, 0);
      shownAt = lastDraw = millis();
    } else if (abs(dx) < 15 && abs(dy) < 15 && curPage == P_PROMI && promiCount() > 1) {  // birthday: the next person
      stopSpeech();
      promiShow = (promiShow + 1) % promiCount();
      renderFrame(cur, curPage);
      cur->pushSprite(0, 0);
      shownAt = lastDraw = millis();
    } else if (abs(dx) < 15 && abs(dy) < 15 && curPage == P_PHOTO && photos.size() > 1) {  // picture frame: the next photo
      stopSpeech();
      photoShown();  // also if it came by swiping or an alert
      nextPhoto();
      photoShown();
      renderFrame(cur, curPage);
      cur->pushSprite(0, 0);
      shownAt = lastDraw = millis();
    } else if (abs(dx) < 15 && abs(dy) < 15 && curPage == P_CLOCK) {  // clock: tap switches analog <-> digital, kept in the flash
      { Lock l; cfg.analog = !cfg.analog; saveConfig(); }
      renderFrame(cur, curPage);
      cur->pushSprite(0, 0);
      lastDraw = millis();
    } else if (abs(dx) < 15 && abs(dy) < 15 && curPage == P_HIST && hist.has) {  // history: the next period or text part
      {
        Lock l;
        histPos = (histPos + 1) % histScreens().n;
        textStart = shownAt = millis() - histMsBefore(histPos);  // the remaining screens keep their time
      }
      slideHist();
      lastDraw = millis();
    } else if (abs(dx) < 15 && abs(dy) < 15 && (curPage == P_BREAK || curPage == P_NINA)) {
      // tap on breaking news or a warning: headline view <-> whole text (speech goes on)
      // tap: headline -> text part 1 -> part 2 ... -> headline
      int parts = textParts(curPage == P_BREAK ? brk.text : nina.text);
      if (detailPage != curPage) { detailPage = curPage; textPart = 0; }
      else if (++textPart >= parts) detailPage = -1;
      textManual = true;
      renderFrame(cur, curPage);
      cur->pushSprite(0, 0);
      lastDraw = millis();
    } else if (abs(dx) < 15 && abs(dy) < 15 && curPage >= P_NEWS1 && curPage <= P_NEWS3 && curPage - P_NEWS1 < news.n) {
      // tap on a headline: more about it (tap again: back to the headline)
      stopSpeech();
      detailPage = detailPage == curPage ? -1 : curPage;
      pendingRead = detailPage >= 0 && cfg.autoRead && canSpeak() ? curPage : -1;
      renderFrame(cur, curPage);
      cur->pushSprite(0, 0);
      shownAt = lastDraw = millis();
    }
  }
  if (touch.down) return;  // keep the finger in control

  // ---- breaking news: interrupt everything, wake up, warning tone ----
  if (brk.test && millis() - brk.since > 180000) { Lock l; brk.test = false; brk.active = false; }
  if (nina.test && millis() - ninaTestAt > 180000) { Lock l; nina = NinaData(); nextNina = millis(); }
  int alertPage = -1;
  if (ninaAlert) { ninaAlert = false; if (pageOn(P_NINA)) alertPage = P_NINA; }
  else if (brkAlert) { brkAlert = false; if (pageOn(P_BREAK)) alertPage = P_BREAK; }
  if (alertPage >= 0) {
    {
      stopSpeech();
      pendingRead = -1;
      detailPage = -1;
      textManual = false; textStart = millis();
      if (asleep) { asleep = false; rgbLedWrite(LED_PIN, 0, 0, 0); }
      cyclesLeft = cfg.cycles;
      wakeUntil = millis() + BREAK_HOLD;  // full brightness at night, too
      curPage = alertPage;
      renderFrame(cur, curPage);
      cur->pushSprite(0, 0);
      applyBrightness(true);
      brkHoldUntil = millis() + BREAK_HOLD;
      shownAt = lastDraw = millis();
      alertPending = alertPage;
    }
  }
  if (alertPending >= 0 && !ttsState) {
    int pg = alertPending;
    alertPending = -1;
    bool night = isNight();
    // breaking news is quiet at night; the siren sounds at night only for severe and extreme dangers
    bool tone = pg == P_NINA ? cfg.ninaAlarm && (!night || sevRank(nina.sev) >= 3) : cfg.alarm && !night;
    bool readIt = (cfg.autoRead || cfg.alertRead) && canSpeak() && (!night || (pg == P_NINA && tone));
    if (tone) alertAndSpeak(readIt ? speechText(pg) : String(""), pg == P_NINA ? 2 : 1);
    else if (readIt) speak(speechText(pg));
  }

  // ---- standby: wait for a noise, a touch or speech ----
  if (asleep) {
    if (wakeFromStandby || !cfg.sby || ttsState || (long)(micLoudAt - sleptAt) > 500) {
      wakeFromStandby = false;
      asleep = false;
      rgbLedWrite(LED_PIN, 0, 0, 0);
      cyclesLeft = cfg.cycles;
      curPage = stepPage(-1, 1);  // start again with the first page
      renderFrame(cur, curPage);
      cur->pushSprite(0, 0);
      applyBrightness(true);
      pageShown(curPage);
      shownAt = lastDraw = millis();
    } else {
      breathe();
      delay(20);
    }
    return;
  }

  static int lastTts = 0;  // after reading aloud the page gets its full display time again
  if (lastTts && !ttsState) shownAt = millis();
  lastTts = ttsState;

  // ---- Tic-Tac-Toe: JADE's move, the tune; a game holds the page until nobody has touched it for a minute,
  // after the end of a game for 20 seconds (then the other pages go on) ----
  if (curPage == P_TTT && tttStep()) redrawNow = true;
  if (ttt.on && (ttt.result ? millis() - ttt.lastAt > 20000 && millis() - ttt.endAt > 20000 : millis() - ttt.lastAt > 60000)) {
    ttt.on = false;
    shownAt = millis() - pageMs(P_TTT);  // straight on to the next page
  }

  // ---- automatic page change (paused while reading aloud) ----
  bool hold = ((curPage == P_BREAK || curPage == P_NINA) && (long)(millis() - brkHoldUntil) < 0) || (curPage == P_TTT && ttt.on);
  if (curPage < 0 || (!ttsState && !hold && millis() - shownAt >= pageMs(curPage)) || !pageOn(curPage)) {
    int nx = stepPage(curPage, 1);
    if (cfg.sby && curPage >= 0 && nx == stepPage(-1, 1)) {  // one run through all pages is complete
      if (cyclesLeft <= 1) { goToSleep(); return; }
      cyclesLeft--;
    }
    if (nx == P_HIST) histPos = 0;  // before drawing, otherwise the last screen of the previous time slides in
    if (curPage < 0 || nx == curPage) { renderFrame(cur, nx); cur->pushSprite(0, 0); }
    else { renderFrame(nxt, nx); dragDir = 1; animate(0, -W); std::swap(cur, nxt); pushFooter(); }
    curPage = nx;
    pageShown(curPage);
    shownAt = lastDraw = millis();
    return;
  }

  // breaking news or a warning with more text than fits: after half the display time show the whole text
  // the display time is shared by the headline view and the text parts
  if (!textManual && ((curPage == P_BREAK && brkCut) || (curPage == P_NINA && ninaCut))) {
    int parts = textParts(curPage == P_BREAK ? brk.text : nina.text);
    unsigned long seg = max(6000UL, pageMs(curPage) / (parts + 1));
    int want = min(parts, (int)((millis() - textStart) / seg));  // 0 = headline view
    int now = detailPage == curPage ? textPart + 1 : 0;
    if (want != now) { detailPage = want ? curPage : -1; textPart = max(0, want - 1); redrawNow = true; }
  }

  // "Heute vor ...": the screens (periods, text parts) follow each other within the display time of the page
  if (curPage == P_HIST && !touch.down) {
    int want = 0;
    {
      Lock l;
      const HistScreens &hs = histScreens();
      unsigned long e = millis() - textStart;
      while (want < hs.n - 1 && e >= hs.ms[want]) { e -= hs.ms[want]; want++; }
    }
    if (want != histPos) { histPos = want; slideHist(); lastDraw = millis(); }
  }

  if (pendingRead >= 0 && !ttsState) {  // automatic reading of the page just shown
    if (pendingRead == curPage) speak(speechText(curPage));
    pendingRead = -1;
  }

  if (redrawNow || millis() - lastDraw >= 1000) {  // clock, countdowns, button state, night mode
    redrawNow = false;
    applyBrightness(false);
    aqiLed();
    renderFrame(cur, curPage);
    cur->pushSprite(0, 0);
    lastDraw = millis();
  }
  delay(5);
}
