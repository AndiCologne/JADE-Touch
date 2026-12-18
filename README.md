# JADE Touch – JADE mit Farbdisplay, Touch und Sprachausgabe

JADE Touch ist ein Infodisplay mit 2,8-Zoll-Farbdisplay, Touchscreen, Lautsprecher und Mikrofon auf Basis des **Freenove ESP32-S3 Display (FNK0104B)**. Es zeigt im Wechsel Uhrzeit, DSL-Geschwindigkeit und Internetverbindung, Wetter, Regen, Sonne, Abfahrten von Bus und Bahn, die Müllabfuhr, Nachrichten, Aktien und ETFs, einen Witz und ein Zitat des Tages und wer heute Geburtstag hat, mit Foto. Gegen JADE Touch kann man Tic-Tac-Toe spielen. Man blättert per Wischen, lässt sich jede Seite vorlesen, bei einer Eilmeldung der tagesschau ertönt ein Warnton und bei einer amtlichen Warnung für deine Region (NINA) eine Sirene. Eingestellt wird alles über eine Weboberfläche im Stil der iOS-Einstellungen.

> **Die kleine Schwester:** JADE Touch ist aus **[JADE](https://github.com/AndiCologne/JADE)** entstanden, dem Infodisplay für einen ESP8266 mit 0,96-Zoll-OLED. Seiten, Datenquellen und Weboberfläche sind weitgehend gleich, Hardware, Sketch, Bibliotheken und Installation aber verschieden.

![Die Seiten von JADE Touch](docs/bilder/touch-uebersicht.png)

## Was JADE Touch anzeigt

| Seite | Inhalt | Quelle |
|---|---|---|
| **Uhrzeit und Datum** | Große Uhr mit Sekunden, Wochentag, Datum, Kalenderwoche; wahlweise analog im Stil einer Bahnhofsuhr mit rotem Sekundenzeiger, darunter Wochentag und Datum | Zeitserver (NTP) |
| **DSL-Leitung** | Synchronisierte Leitungsgeschwindigkeit im Down- und Upload | FRITZ!Box (UPnP, ohne Passwort) |
| **Internet** | Latenz in Millisekunden mit Verlauf der letzten 15 Minuten, letzter Ausfall, Dauer der aktuellen Verbindung | FRITZ!Box (UPnP) und eigene Messung |
| **Wetter (Übersicht)** | Alles zum Wetter auf einer Seite mit blauem Verlauf: Temperatur, Symbol, Beschreibung, gefühlte Temperatur, Wind, Tageshöchst- und Tiefstwert, Regenwahrscheinlichkeit und die nächsten vier Tage als Kacheln | [Open-Meteo](https://open-meteo.com) |
| **Wetter aktuell** | Temperatur, Wettersymbol, Beschreibung, Tageshöchst- und Tiefstwert | [Open-Meteo](https://open-meteo.com) |
| **3-Tage-Vorhersage** | Heute und die nächsten zwei Tage mit Symbol, Höchst- und Tiefstwert, Regenwahrscheinlichkeit | Open-Meteo |
| **Regen** | „Regen erwartet in 5:11 Std.“ oder, wenn es schon regnet, wann er aufhört | Open-Meteo, 15-Minuten-Raster für 24 Stunden |
| **Sonne** | Sonnenauf- und -untergang am Wetter-Standort, Tagbogen mit dem aktuellen Sonnenstand, verbleibende Helligkeit; nach Sonnenuntergang die Zeiten für morgen | Eigene Berechnung, ohne Internet |
| **Abfahrten** | Bis zu drei Linien an deinen Haltestellen, jeweils in einer Richtung: nächste und übernächste Abfahrt als Uhrzeit, mit Verspätung, ausgefallene Fahrten werden ausgelassen | [Transitous](https://transitous.org) (offene Fahrplandaten mit Echtzeit) |
| **Müllabfuhr** | Nächster Termin für Restmüll, Gelbe Tonne und Altpapier; „Morgen“ und „Heute“ werden hervorgehoben | Abfallkalender der [AWB Köln](https://www.awbkoeln.de) (nur Köln) |
| **Nachricht 1–3** | Die drei Top-Meldungen aus dem Ausland, jede auf einer eigenen Seite; Antippen zeigt den Anreißertext | [tagesschau.de](https://www.tagesschau.de/ausland), RSS |
| **Aktien** | Drei Aktien auf einer Seite (voreingestellt NVIDIA, Apple, Microsoft an Xetra in Euro): Kurs, Veränderung zum Vortag, Tagesverlauf; in der Weboberfläche änderbar | Yahoo Finance |
| **ETFs** | Drei ETFs auf einer Seite (voreingestellt MSCI World, FTSE All-World, S&P 500), wie Aktien | Yahoo Finance |
| **Witz des Tages** | Jeden Tag ein anderer Witz, die Pointe hervorgehoben; über 90 Witze, keiner kommt doppelt, bevor alle dran waren | Im Sketch, ohne Internet |
| **Zitat des Tages** | Jeden Tag ein anderes Zitat mit Quelle, über 100 Zitate, nur gut belegte (keine Internet-Zitate, die der angebliche Urheber nie gesagt hat) | Im Sketch, ohne Internet |
| **Geburtstag** | Bekannte Menschen, die heute Geburtstag haben, mit Foto, Alter und Kurzbeschreibung; bis zu fünf pro Tag, bei jedem Erscheinen der Seite der nächste, Antippen blättert weiter | Liste im Sketch aus [Wikipedia](https://de.wikipedia.org) und [Wikidata](https://www.wikidata.org), Fotos von [Wikimedia Commons](https://commons.wikimedia.org) |
| **Tic-Tac-Toe** | „Zum Spielen berühren“: du (X) gegen JADE (O). Gewinnst du, gibt es einen Glockenlauf, verlierst du, eine traurige Posaune, dazu einen frechen Spruch | – |
| **Bilderrahmen** | Eigene Fotos von der microSD-Karte (Ordner `Photos`), bei jedem Durchlauf das nächste; Antippen blättert weiter. Hochladen direkt vom Handy über die Weboberfläche | microSD-Karte |
| **QR-Code** | Code zum Abscannen, öffnet die Weboberfläche auf dem Handy | – |
| **Eilmeldung** | Erscheint nur, wenn die tagesschau eine Eilmeldung herausgibt, mit Warnton | [tagesschau.de](https://www.tagesschau.de), API |
| **Warnung (NINA)** | Erscheint nur, wenn für deinen Kreis eine amtliche Warnung vorliegt (Katastrophenschutz, Polizei, Hochwasser, auf Wunsch Unwetter), mit Sirene wie bei der US-Polizei | [NINA](https://warnung.bund.de) des Bundesamts für Bevölkerungsschutz |

Jede Seite lässt sich in der Weboberfläche ein- und ausschalten, hat eine eigene Anzeigedauer, und die Reihenfolge ist frei wählbar.

Seit Version 1.5 haben alle Seiten den blauen Farbverlauf der Wetter-Übersicht. Nur der Bilderrahmen zeigt Fotos weiter auf Schwarz, und der QR-Code bleibt auf Weiß, damit er sich gut scannen lässt.

Seit Version 1.4 ersetzt die **Wetter-Übersicht** die Seiten „Wetter aktuell“ und „3-Tage-Vorhersage“: Beim ersten Start nach dem Update ist sie eingeschaltet (12 Sekunden), die beiden alten Seiten sind aus. Wer sie lieber einzeln möchte, schaltet sie in der Weboberfläche wieder ein.

<p>
<img src="docs/bilder/touch-clock.png" alt="Uhrzeit" width="260">
<img src="docs/bilder/touch-clock-analog.png" alt="Uhrzeit analog (Bahnhofsuhr)" width="260">
<img src="docs/bilder/touch-wetter.png" alt="Wetter (Übersicht)" width="260">
<img src="docs/bilder/touch-now.png" alt="Wetter aktuell" width="260">
<img src="docs/bilder/touch-dep.png" alt="Abfahrten" width="260">
<img src="docs/bilder/touch-waste.png" alt="Müllabfuhr" width="260">
<img src="docs/bilder/touch-eilmeldung.png" alt="Eilmeldung (Probemeldung)" width="260">
<img src="docs/bilder/touch-aktien.png" alt="Aktien" width="260">
<img src="docs/bilder/touch-etfs.png" alt="ETFs" width="260">
<img src="docs/bilder/touch-witz.png" alt="Witz des Tages" width="260">
<img src="docs/bilder/touch-zitat.png" alt="Zitat des Tages" width="260">
<img src="docs/bilder/touch-geburtstag.png" alt="Geburtstag" width="260">
<img src="docs/bilder/touch-tictactoe.png" alt="Tic-Tac-Toe" width="260">
<img src="docs/bilder/touch-bilderrahmen.png" alt="Bilderrahmen (Musterbild)" width="260">
<img src="docs/bilder/touch-nina.png" alt="Warnung (NINA, Probewarnung)" width="260">
</p>

<sub>Foto auf der Seite „Geburtstag“: Steffen Prößdorf, [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0), via Wikimedia Commons. Das Bild im Bilderrahmen und die Vorschaubilder der Weboberfläche sind gezeichnete Musterbilder.</sub>

## Was anders ist als bei JADE

| | [JADE](https://github.com/AndiCologne/JADE) | JADE Touch |
|---|---|---|
| Board | ideaspark NodeMCU ESP8266 mit 0,96" OLED | Freenove ESP32-S3 Display FNK0104B |
| Display | 128 × 64, einfarbig | 320 × 240, Farbe (ILI9341) |
| Bedienung | nur über die Weboberfläche | zusätzlich **Wischen** zwischen den Seiten |
| Ton | – | **Vorlesen** jeder Seite auf Knopfdruck oder automatisch, ohne Zusatzgerät |
| Nachrichten | Überschrift | Antippen zeigt **mehr zur Meldung**; **Eilmeldungen** der tagesschau mit Warnton |
| Standby | – | Display geht nach einigen Durchläufen aus; ein **Geräusch** (Mikrofon) oder eine Berührung weckt es |
| Datenabruf | zwischen zwei Seiten, nacheinander | in einer eigenen Aufgabe auf dem zweiten Prozessorkern, das Display bleibt immer flüssig |
| Grafikbibliothek | U8g2 | LovyanGFX (mit U8g2-Schriften) |
| Adresse im Netz | `jade.local`, Hotspot „JADE-Setup“ | `jade-touch.local`, Hotspot „JADE-Touch-Setup“ |

Beide Geräte können gleichzeitig im selben Netz laufen.

## Bedienung am Display

- **Wischen** nach links blättert weiter, nach rechts zurück. Die Seite folgt dem Finger wie auf dem iPhone. Ein kurzer, schneller Wisch reicht auch.
- **Vorlesen** (Taste unten rechts): liest die gezeigte Seite in ganzen Sätzen vor, zum Beispiel „In Köln sind es jetzt 6 Grad, bedeckt. Heute höchstens 6 und mindestens 2 Grad.“ Solange vorgelesen wird, bleibt die Seite stehen.
- **Leuchte auf der Rückseite:** Während vorgelesen wird, leuchtet die RGB-LED hinten am Board sanft blau auf die Wand (im [Gehäuse](#gehäuse) durch ein Loch im Deckel). Ihre Helligkeit folgt der Lautstärke der Stimme.
- **Stumm:** Während die Stimme spricht, wird aus „Vorlesen“ die Taste „Stumm“. Ein Tipp beendet die Ansage.
- **Automatisch vorlesen:** Ist der Schalter in der Weboberfläche an, liest JADE Touch jede neue Seite vor. Im Nachtmodus bleibt es still. Am Display schaltet ein **langer Druck** auf die Taste das automatische Vorlesen ein oder aus. Ist es an, ist das Lautsprecher-Symbol blau. „Stumm“ schaltet es ebenfalls ab.
- **Mehr zur Nachricht:** Tippen auf eine Nachricht zeigt die Überschrift mit dem Anreißertext der tagesschau (zwei bis vier Sätze, eine Seite). Die Seite bleibt so lange stehen, wie man im Schnitt zum Lesen braucht (etwa 180 Wörter pro Minute, 6 bis 45 Sekunden), danach geht es zur nächsten Nachricht. Erneutes Tippen führt zurück zur Überschrift. „Vorlesen“ liest dann auch den Text vor.
- **Eilmeldung:** Gibt die tagesschau eine Eilmeldung heraus, unterbricht JADE Touch die Anzeige, weckt das Display auch aus dem Standby und zeigt die Meldung mit rotem Etikett mindestens eine Minute lang. Dazu ertönt ein anschwellender Doppelton (880/660 Hz, in 4 Sekunden anschwellend; Lautstärke in drei Stufen einstellbar, unabhängig von der Stimme), die LED blinkt rot. Nachts bleibt der Ton aus. Danach wird die Meldung vorgelesen (Schalter „Meldung vorlesen“, auch für NINA-Warnungen; nachts nicht). Der Text kommt aus der Detaildatei der Eilmeldung und ist vollständig. Passt er nicht neben die Überschrift, zeigt die Seite erst Überschrift und ersten Satz und blättert dann von selbst durch den ganzen Text („2/5“ oben rechts); Antippen blättert weiter. Die Seite bleibt so lange stehen, wie man zum Lesen braucht. Anschließend bleibt die Seite in der Seitenfolge, bis die tagesschau die Eilmeldung zurücknimmt (höchstens drei Stunden). Ohne Eilmeldung ist die Seite unsichtbar.
- **Tic-Tac-Toe:** Auf der Seite „Tic-Tac-Toe“ startet eine Berührung ein Spiel. Du bist X (blau) und tippst auf ein freies Feld, JADE ist O (orange) und überlegt kurz („Hmm, Moment …“). Wer anfängt, wechselt von Spiel zu Spiel. JADE spielt gut, übersieht aber ab und zu eine Drohung, du kannst also gewinnen. Bei deinem Sieg erklingt ein heller Glockenlauf ; gewinnt JADE, klagt eine Posaune („wah, wah, wah, waaah“), bei Unentschieden zuckt JADE mit den Schultern. Danach sagt JADE einen Spruch dazu (nachts nur Musik). Während des Spiels bleibt die Seite stehen. Nach Spielende geht es nach 20 Sekunden ohne Berührung mit den anderen Seiten weiter, ein angefangenes Spiel wartet eine Minute. Der Spielstand zählt bis zum nächsten Neustart. Die Musik spielt in der Lautstärke der Stimme.
- **Geburtstag:** Antippen zeigt die nächste Person des Tages.
- **Bilderrahmen:** Das Foto füllt den ganzen Bildschirm, Seitenpunkte und „Vorlesen“ sind hier ausgeblendet. Weicht sein Seitenverhältnis stark ab (Querformat-Foto auf dem Display im Hochformat), wird es ganz gezeigt, mit schwarzem Rand. Antippen zeigt das nächste Foto. Ohne Karte oder ohne Fotos ist die Seite unsichtbar.
- Die **Punkte unten links** zeigen, auf welcher Seite du bist.
- **Nachts** ist das Display gedimmt oder aus; eine Berührung macht es 30 Sekunden lang hell.
- **Warnung (NINA):** Liegt für den eingestellten Kreis eine neue Warnung vor, unterbricht JADE Touch die Anzeige wie bei einer Eilmeldung, weckt das Display und heult etwa 10 Sekunden wie ein US-Polizeiauto („Wail“, schnelles „Yelp“, wieder „Wail“; Lautstärke wie beim Warnton: leise, mittel oder laut), die LED blinkt abwechselnd rot und blau. Das Etikett zeigt die Schwere: gelb „HINWEIS“, orange „WARNUNG“, rot „WARNUNG“ oder „AKUTE GEFAHR“. Darunter stehen Überschrift, Beschreibung und Handlungsempfehlung, rechts oben Quelle, Uhrzeit und die Zahl weiterer Warnungen. Nachts heult die Sirene nur bei schweren und extremen Gefahren. Mit einer Entwarnung verschwindet die Seite.
- **Standby:** Nach einer einstellbaren Zahl von Durchläufen durch alle Seiten (1 bis 10) geht das Display aus. Wie lange es an bleibt, ergibt sich also aus den Anzeigezeiten der Seiten. Im Standby atmet die LED auf der Rückseite ruhig blau. Ein **Geräusch** oder eine **Berührung** weckt das Display, es beginnt dann wieder mit der ersten Seite. Die eigene Stimme beim Vorlesen weckt es nicht.
- Ohne Berührung wechseln die Seiten von selbst.

Das **Mikrofon** dient nur zum Aufwecken aus dem Standby. Die Firmware misst lediglich die Lautstärke (etwa alle 23 ms) und vergleicht sie mit der Weckschwelle; es wird nichts aufgezeichnet, gespeichert oder übertragen. Die Empfindlichkeit stellst du in der Weboberfläche ein (0 = Mikrofon aus, 1 = nur laute Geräusche, 10 = sehr empfindlich). Eine Live-Pegelanzeige mit Markierung der Schwelle hilft dabei. Ein ruhiger Raum liegt bei etwa −74 dB, Stufe 7 (Voreinstellung) weckt ab −51 dB.

## Weboberfläche

![Weboberfläche im hellen und dunklen Modus](docs/bilder/web-hell-dunkel.png)

Erreichbar unter **http://jade-touch.local** (oder über die IP-Adresse auf der Seite „QR-Code“). Hell oder dunkel richtet sich nach der Einstellung des Handys oder Rechners. Einzeln in voller Größe: [hell](docs/bilder/web-hell.png), [dunkel](docs/bilder/web-dunkel.png).

- **Live-Ansicht** des Displays mit Seitenpunkten und Vorlesen-Taste
- **Seiten** ein- und ausschalten, jede mit eigener **Anzeigedauer**, Reihenfolge per Griff ≡ verschieben
- **Anzeige:** Ausrichtung (Querformat oder Hochformat, jeweils auch um 180° gedreht, wirkt sofort; im Hochformat „USB-C unten“ lässt sich das Display über einen kurzen USB-C-Adapter direkt auf eine Powerbank stecken), Uhr (digital oder analog als Bahnhofsuhr) und Helligkeit
- **Standby** mit Durchläufen, Mikrofon-Empfindlichkeit und Live-Pegel
- **Vorlesen:** automatisch vorlesen, Lautstärke, Sprechtempo, Probehören
- **Bilderrahmen:** Belegung der Speicherkarte, „Fotos hinzufügen“ öffnet auf dem Handy die Fotomediathek (mehrere auf einmal). Der Browser verkleinert jedes Foto vor dem Hochladen auf 640 Pixel Kantenlänge, dreht es richtig herum und speichert es als JPEG; aus Fotos von 3 MB werden so etwa 60 KB. JADE Touch legt sie fortlaufend nummeriert ab (`032.jpg`, `033.jpg` …). Darunter Vorschaubilder aller Fotos mit Löschtaste; blau umrandet ist das, das als Nächstes kommt.
- **Eilmeldungen und Warnungen:** Warnton (tagesschau) und Sirene (NINA) ein oder aus, Lautstärke (leise, mittel, laut), Meldung vorlesen, NINA-Region per Ort oder Postleitzahl, Unwetterwarnungen des DWD, Probemeldung und Probewarnung
- **Aktien und ETFs:** Name und Kürzel (Yahoo Finance) der jeweils drei Werte
- **Nachtmodus:** Zeitraum, Nachthelligkeit oder Display ganz aus
- **Abfahrten, Müllabfuhr, Wetter-Standort** wie bei JADE
- **Netzwerk:** FRITZ!Box, WLAN, Signal, Laufzeit, Firmware
- **JADE neu starten** und **WLAN neu einrichten**

Die Bilder zeigen Beispieldaten.

## Hardware

- **Freenove ESP32-S3 Display FNK0104B** (2,8", 240 × 320, kapazitiver Touch). ESP32-S3 mit 16 MB Flash und 8 MB PSRAM, Audio-Codec ES8311 mit Verstärker, Lautsprecher am PH1.25-Anschluss.
- USB-C-Kabel und Netzteil
- Für die Sprachausgabe ist nichts weiter nötig, JADE Touch spricht mit der [Stimme von Google Translate](#die-stimme). Optional liefert ein Rechner im Heimnetz mit dem [JADE-Sprachdienst](#der-jade-sprachdienst-optional) natürlicher klingende Stimmen.

Die Variante FNK0104A (ohne Touch) zeigt die Seiten auch, kann aber nicht wischen und nicht vorlesen.

| Funktion | Pins |
|---|---|
| Display (SPI) | MOSI 11, SCLK 12, MISO 13, CS 10, DC 46, Hintergrundlicht 45 |
| Touch FT6336U (I²C `0x38`) | SDA 16, SCL 15, Reset 18 |
| Audio ES8311 (I²C `0x18`, I²S) | MCLK 4, BCLK 5, WS 7, DOUT 8, DIN 6 (Mikrofon); Verstärker an GPIO 1 (LOW = an) |
| RGB-LED (WS2812, Rückseite) | GPIO 42 |

## Gehäuse

<p>
<img src="gehaeuse/rendering-vorne.png" alt="JADE Touch im Gehäuse, Vorderseite (Rendering)" width="400">
<img src="gehaeuse/rendering-hinten.png" alt="JADE Touch im Gehäuse, Rückseite mit Schrauben und LED-Loch (Rendering)" width="400">
</p>

<sub>Renderings aus dem Druckmodell, keine Fotos.</sub>

Im Ordner [`gehaeuse/`](gehaeuse) liegt ein Gehäuse zum 3D-Drucken als Bambu-Studio-Projekt (`jade-touch-gehaeuse.3mf`, Gehäuse und Deckel auf einer Platte, 0,2 mm Schichthöhe, PLA oder PETG). Platz ist für einen LiPo-Akku bis 35 × 35 × 15 mm, Lautsprecher und Mikrofon sind berücksichtigt, RESET und BOOT erreicht man mit einem Stift.

Gegenüber der Vorlage geändert:

- **Verschraubt statt gesteckt:** In den vier Ecken des Deckels sind Durchgangslöcher (Ø 2,3 mm) mit 4 mm tiefer Senkung für den Schraubenkopf (Ø 4,2 mm), im Gehäuse Kernlöcher (Ø 1,6 mm, 8 mm tief). Passend sind **M2 × 12** (M2 × 10 geht auch) mit selbstschneidendem Gewinde. Beim ersten Mal langsam eindrehen und nicht zu fest anziehen.
- **Loch für die RGB-LED:** Ø 5 mm im Deckel genau über der LED, damit ihr Licht nach hinten auf die Wand fällt.

**Vorlage:** [Housing for Freenove 2.8" ESP32 Display](https://makerworld.com/de/models/3625163-housing-for-freenove-2-8-esp32-display#profileId-4156258) von **KS** ([@user_1815138091](https://makerworld.com/de/@user_1815138091)) auf MakerWorld. Vielen Dank für das schöne Gehäuse! Die Vorlage steht unter [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/), die geänderte Fassung im Ordner `gehaeuse/` deshalb ebenfalls.

## Installation

Getestet mit `arduino-cli` 1.6 auf einem Raspberry Pi 5.

**0. Repository holen**

```bash
git clone https://github.com/AndiCologne/JADE-Touch.git
cd JADE-Touch
```

**1. ESP32-Unterstützung installieren**

```bash
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@3.3.13
```

Getestet mit Core 3.3.13. Die Version 4.0 ist noch nicht getestet.

**2. Bibliotheken installieren**

```bash
arduino-cli lib install LovyanGFX U8g2 WiFiManager ArduinoJson
```

Getestete Versionen: LovyanGFX 1.3.0, U8g2 2.36 (nur für die Schriften), WiFiManager 2.0.17, ArduinoJson 7.4. Der Treiber für den Audio-Codec (`es8311.cpp`, Apache-2.0, von Espressif) liegt im Sketch-Ordner. Er ist so angepasst, dass er über `Wire` spricht. Der Originaltreiber aus den Freenove-Beispielen bringt das Board mit Core 3.x in eine Neustart-Schleife („CONFLICT! driver_ng“).

**3. Passwort für Updates per WLAN** (optional): `JADE_Touch/secrets.h` anlegen:

```c
#pragma once
#define OTA_PASSWORD "ein-langes-zufälliges-passwort"
```

**4. Kompilieren und per USB hochladen**

```bash
FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi"
arduino-cli compile --fqbn "$FQBN" --upload -p /dev/ttyACM0 JADE_Touch
```

Das Board meldet sich über seine eingebaute USB-Schnittstelle, unter Linux als `/dev/ttyACM0`, auf dem Mac als `/dev/cu.usbmodem…`. Klappt das Hochladen nicht, die Taste BOOT gedrückt halten und kurz RESET drücken.

**5. Weitere Updates per WLAN**

```bash
arduino-cli compile --fqbn "$FQBN" --output-dir build JADE_Touch
python3 ~/.arduino15/packages/esp32/hardware/esp32/3.3.13/tools/espota.py \
  -i jade-touch.local -a "DEIN-OTA-PASSWORT" -f build/JADE_Touch.ino.bin
```

## Erste Einrichtung

1. Beim ersten Start zeigt das Display **„WLAN einrichten“** mit einem QR-Code. Scanne ihn mit dem iPhone, oder verbinde dich von Hand mit dem WLAN **„JADE-Touch-Setup“**.
2. Die Einrichtungsseite öffnet sich meist von selbst, sonst im Browser `192.168.4.1` aufrufen. Dort WLAN wählen und Passwort eingeben.
3. Danach ist die Weboberfläche unter **http://jade-touch.local** erreichbar. Alle Einstellungen funktionieren wie bei [JADE](https://github.com/AndiCologne/JADE#erste-einrichtung): Abfahrten, Müllabfuhr, Wetter-Standort, FRITZ!Box, Nachtmodus, Reihenfolge der Seiten.
4. Im Abschnitt **Vorlesen** mit „Probehören“ die Stimme testen. Wer den optionalen Sprachdienst betreibt, trägt seine Adresse wie unten beschrieben ein.

## Die Stimme

JADE Touch liest mit der Sprachausgabe von Google Translate vor. Die braucht weder Konto noch Schlüssel und kein weiteres Gerät, nur Internet. Zu Google geht nur der vorgelesene Text. Die Schnittstelle ist inoffiziell und könnte sich ändern: Dann meldet das Display „Keine Stimme erreichbar“.

Technisch: Google liefert MP3 (24 kHz, mono) für höchstens etwa 200 Zeichen pro Abruf. JADE Touch teilt den Text an Satzzeichen in Stücke, eine zweite Aufgabe lädt sie, während die ersten schon laufen. Den MP3-Decoder (libhelix) bringt der ESP32-Core mit, die Abtastrate wird linear auf 44,1 kHz umgerechnet.

## Der JADE-Sprachdienst (optional)

Wer eine natürlicher klingende Stimme möchte, kann einen kleinen Dienst im Heimnetz betreiben (`sprachdienst/jade_tts.py`) und seine Adresse eintragen. Die Weboberfläche hat dafür kein Feld, eingetragen wird über die Schnittstelle:

```bash
curl -d 'tts=http://raspberrypi.local:8765' -d 'voice=de-DE-TanjaNeural' -d 'fb=1' http://jade-touch.local/api/config
curl -d 'tts=' http://jade-touch.local/api/config   # wieder abschalten, zurück zur Google-Stimme
```

`fb=1` schaltet die **Ausweichstimme** ein: Ist der Sprachdienst nicht erreichbar, spricht die Google-Stimme, auf dem Display erscheint kurz „Ausweichstimme aktiv“, und JADE Touch fragt den Sprachdienst eine Minute lang nicht mehr. JADE Touch schickt ihm den Text der Seite und bekommt eine fertige WAV-Datei zurück (44,1 kHz, 16 Bit, mono). Die lädt es in den PSRAM und spielt sie ab.

Für die Stimmen nutzt der Dienst die Neural-Stimmen von Microsoft Edge über die Bibliothek [edge-tts](https://github.com/rany2/edge-tts). Das ist kostenlos und braucht keinen Schlüssel, aber eine Internetverbindung. Zu Microsoft geht nur der vorgelesene Text. Zur Auswahl stehen (Wert für `voice`):

| Stimme | |
|---|---|
| Tanja | Deutsch (Deutschland), Standard |
| Ava, Emma | mehrsprachig, sehr natürlich, sprechen auch Deutsch |
| Ingrid, Leni | Deutsch aus Österreich bzw. der Schweiz |

**Installation auf einem Raspberry Pi** (oder einem anderen Linux-Rechner mit Python 3 und ffmpeg):

```bash
sudo apt install ffmpeg python3-venv
mkdir -p ~/jade-tts && cp sprachdienst/* ~/jade-tts/
python3 -m venv ~/jade-tts/venv
~/jade-tts/venv/bin/pip install -r ~/jade-tts/requirements.txt
~/jade-tts/venv/bin/python ~/jade-tts/jade_tts.py     # Test, läuft auf Port 8765
```

Testen im Browser: `http://<rechner>:8765/tts?text=Hallo` spielt eine WAV-Datei ab.

Damit der Dienst nach jedem Neustart automatisch läuft, gibt es eine systemd-Unit. Sie geht vom Benutzer `pi` und dem Ordner `~/jade-tts` aus. Bei einem anderen Benutzer passt du `User=` und die Pfade in der Datei an.

```bash
sudo cp ~/jade-tts/jade-tts.service /etc/systemd/system/
sudo systemctl enable --now jade-tts
```

Der Dienst hält die letzten 40 Ansagen im Speicher, Wiederholungen kommen deshalb sofort. Eine neue Ansage dauert etwa 2 bis 4 Sekunden.

## Projektstruktur

```
JADE-Touch/
├── JADE_Touch/          Sketch (der Ordner muss so heißen wie die .ino-Datei)
│   ├── JADE_Touch.ino   Firmware: Seiten, Touch, Vorlesen, Standby, Eilmeldungen, Datenabruf, Webserver
│   ├── web.h            Weboberfläche
│   ├── jokes.h          Witze für den Witz des Tages
│   ├── quotes.h         Zitate für das Zitat des Tages
│   ├── promis.h         Geburtstage bekannter Menschen (erzeugt von tools/promis.py)
│   ├── tunes.h          Tic-Tac-Toe-Melodien
│   ├── types.h          Datenstrukturen
│   ├── es8311.*         Treiber für den Audio-Codec (Espressif, angepasst)
│   └── secrets.h        OTA-Passwort, nur lokal (nicht im Repository)
├── tools/
│   └── promis.py        erzeugt promis.h aus Wikipedia und Wikidata
├── gehaeuse/            3D-Druck-Gehäuse (Bambu Studio, CC BY-SA 4.0) und Renderings
├── sprachdienst/
│   ├── jade_tts.py        Sprachdienst (Text → WAV)
│   ├── jade-tts.service   systemd-Unit
│   └── requirements.txt
└── docs/bilder/         Bilder für diese Anleitung
```

## Schnittstellen

Wie bei JADE (`/`, `/api/state`, `/api/config`, `/wifi`), dazu:

| Adresse | Methode | Zweck |
|---|---|---|
| `/screen` | GET | Aktueller Bildschirminhalt als PNG (320 × 240) |
| `/screen?p=<Seite>` | GET | Eine bestimmte Seite als PNG, z. B. `?p=rain` |
| `/api/speak` | POST | Aktuelle Seite vorlesen; mit `text=…` einen eigenen Text; während des Vorlesens: stoppen |
| `/api/breaking` | POST | Probe-Eilmeldung mit Warnton anzeigen (verschwindet nach drei Minuten); optional eigener `title=` und `text=` |
| `/api/nina` | POST | Probewarnung mit Sirene anzeigen (verschwindet nach drei Minuten) |
| `/screen?p=news1&more=1` | GET | Nachricht in der Detailansicht als PNG; bei `break` und `nina` die Textansicht, mit `&part=2` der zweite Teil |
| `/screen?p=ttt&more=1` | GET | Tic-Tac-Toe mitten im Spiel als PNG, mit `&part=2` mit Siegmeldung (nur Ansicht, der echte Spielstand bleibt) |
| `/screen?p=promi&n=2` | GET | Die dritte Person des Tages als PNG (gezählt ab 0) |
| `/api/tune?k=3` | POST | Tic-Tac-Toe-Melodie zum Probehören: `3` Sieg, `4` Niederlage, `5` Unentschieden |
| `/api/sd?dir=/Photos` | GET | Speicherkarte: Typ, Größe, Belegung und Inhalt eines Ordners |
| `/api/photos` | GET | Fotos des Bilderrahmens und welches als Nächstes kommt |
| `/photo?f=001.jpg` | GET | Ein Foto von der Karte |
| `/api/photo` | POST | Foto hochladen (multipart, Feld `f`, Baseline-JPEG bis 4 MB), wird als nächste Nummer gespeichert |
| `/api/photo/del` | POST | Foto löschen, `f=001.jpg` |
| `/api/restart` | POST | JADE Touch neu starten (Einstellungen bleiben erhalten) |
| `/api/mic` | GET | Lautester Mikrofonpegel seit der letzten Abfrage in dB, Weckschwelle, Standby-Zustand (`{"l":-73,"t":-51,"s":1}`) |

Zusätzliche Felder für `/api/config`: `tts` (Adresse des optionalen Sprachdienstes, leer = Google-Stimme), `voice` (z. B. `de-DE-TanjaNeural`), `vol` (Lautstärke 0–100), `auto` (Seiten automatisch vorlesen, `1`/`0`), `fb` (Google-Stimme, wenn der Sprachdienst nicht erreichbar ist, `1`/`0`), `sby` (Standby, `1`/`0`), `cyc` (Durchläufe bis Standby, 1–10), `sens` (Mikrofon-Empfindlichkeit 0–10), `alarm` (Warnton bei Eilmeldungen, `1`/`0`), `alertRead` (Eilmeldungen und Warnungen nach dem Ton vorlesen, `1`/`0`), `rate` (Sprechtempo der Google-Stimme in Prozent, 100–150), `alarmVol` (Lautstärke von Warnton und Sirene: `0` leise, `1` mittel, `2` laut), `orient` (Ausrichtung: `0` Querformat, `1` Querformat gedreht, `2` Hochformat mit USB-C oben, `3` Hochformat mit USB-C unten), `analog` (Uhr analog, `1`/`0`), `qs` (Aktien und ETFs als JSON, `[{"n":"SAP","s":"SAP.DE"}, …]`, erst drei Aktien, dann drei ETFs), `ninaArs` (Regionalschlüssel des Kreises, 5 oder 12 Ziffern, z. B. `05315` für Köln) mit `ninaName`, `ninaAlarm` (Sirene, `1`/`0`), `ninaDwd` (Unwetterwarnungen, `1`/`0`).

```bash
curl -d 'text=Der Kaffee ist fertig.' http://jade-touch.local/api/speak
```

## Technische Details

- **Bildaufbau:** Jede Seite wird in einen Bildspeicher (Sprite, 320 × 240, 16 Bit, im PSRAM) gezeichnet und dann als Ganzes zum Display geschickt. Für das Wischen liegen zwei Sprites nebeneinander und werden versetzt ausgegeben. Der SPI-Bus läuft mit 40 MHz.
- **Schriften:** FreeUniversal und Logisoso aus der U8g2-Sammlung, mit Umlauten. LovyanGFX kann U8g2-Schriften direkt nutzen. Formen und Symbole werden kantengeglättet gezeichnet.
- **Datenabruf:** Eine eigene FreeRTOS-Aufgabe auf Kern 0 holt die Daten, ein Mutex schützt sie beim Zeichnen. Touch und Animation laufen auf Kern 1 und bleiben so immer flüssig, auch während eines langsamen HTTPS-Abrufs.
- **Touch:** Der FT6336U wird direkt per I²C abgefragt (Register `0x02` bis `0x06`). Für das Querformat gilt `x = 319 − y_roh`, `y = x_roh`.
- **Ton:** I²S mit 44,1 kHz, MCLK = 256 × fs für den ES8311. Die Lautstärke wird in Software eingestellt. Der Verstärker ist nur während einer Ansage eingeschaltet, damit es dazwischen nicht rauscht.
- **Eilmeldungen:** Alle 2 Minuten fragt JADE Touch die kleine Statusabfrage `api2u/newStoriesCount` der tagesschau ab (etwa 260 Byte), die auch die tagesschau-App nutzt. Ihre Liste `breakingNews` ist leer, solange es keine Eilmeldung gibt. Ist sie gefüllt, enthält jeder Eintrag nur eine ID und den Link `details` auf eine kleine Datei der Meldung (etwa 3 KB) mit Titel, Zeit und den Textabsätzen. Die liest JADE Touch (bis 1500 Zeichen). Klappt das nicht, sucht es die Meldung mit `breakingNews: true` im Nachrichten-Feed `api2u/homepage`; fehlt der Text trotzdem, versucht es JADE Touch bei der nächsten Abfrage erneut, ohne zweiten Warnton. Welche Meldung schon angekündigt wurde, merkt sich das Board im Flash, damit ein Neustart nicht erneut Alarm gibt. Die Nutzungsbedingungen der tagesschau-API erlauben höchstens 60 Abrufe pro Stunde und nur die private Nutzung.
- **NINA-Warnungen:** Alle 2 Minuten liest JADE Touch `warnung.bund.de/api31/dashboard/<Regionalschlüssel>.json`, die Warnliste des Kreises, die auch die NINA-App nutzt (klein, aus einem CDN). Entwarnungen (`msgType: Cancel`) und Wetterwarnungen des DWD unterhalb von „Unwetter“ werden ausgelassen; angezeigt wird die schwerste, bei gleicher Schwere die neueste Warnung. Beschreibung und Handlungsempfehlung kommen aus `api31/warnings/<id>.json`, nur wenn die Warnung neu ist oder sich geändert hat. Den Regionalschlüssel ermittelt die Weboberfläche im Browser über die [OpenPLZ API](https://www.openplzapi.org) aus Ort oder Postleitzahl. Welche Warnung schon angekündigt wurde, merkt sich das Board im Flash.
- **Witz des Tages:** Die Tagesnummer läuft mit einer zur Anzahl teilerfremden Schrittweite durch die Liste in `jokes.h`. So kommt jeden Tag ein anderer Witz, und keiner wiederholt sich, bevor alle dran waren.
- **Zitat des Tages:** wie der Witz, mit anderer Schrittweite durch `quotes.h`, damit Witz und Zitat nicht im Gleichschritt wechseln.
- **Geburtstag:** Die Liste `promis.h` erzeugt `tools/promis.py` auf einem Rechner mit Python 3, ohne Zusatzpakete (`python3 tools/promis.py`, dauert etwa eine Stunde, Zwischenstände landen in einem Cache). Für jeden Tag des Jahres liest es die Geburtenliste der deutschen Wikipedia (Feed „On this day“ von Wikimedia), fragt bei Wikidata ab, wer noch lebt und ein Foto hat, und ordnet nach den Aufrufen des deutschen Wikipedia-Artikels in den letzten zwölf Monaten, also danach, wer hierzulande bekannt ist. Diktatoren, Terroristen und für schwere Verbrechen Verurteilte stehen auf einer Ausschlussliste (`BLOCK` in `tools/promis.py`), dazu ein paar Namen nach eigener Wahl; wer will, ergänzt sie und lässt das Skript neu laufen. Übernommen werden die ersten fünf, deren Vorschaubild (250 Pixel breit) ein Baseline-JPEG ist; progressive JPEGs kann der Decoder auf dem ESP32 nicht lesen. Die Fotos lädt JADE Touch einmal am Tag von `upload.wikimedia.org` (je 15 bis 40 KB, im PSRAM) und zeichnet sie formatfüllend mit abgerundeten Ecken. Fehlt ein Foto, stehen dort die Initialen. Die Liste ist ein Schnappschuss: Wer seit dem letzten Lauf gestorben ist, steht noch darin, daher das Skript ab und zu neu laufen lassen.
- **Speicherkarte:** microSD über den SD_MMC-Bus mit 4 Datenleitungen (CLK 38, CMD 40, D0–D3 39/41/48/47), FAT32. Die Karte wird beim Start eingebunden und, falls sie erst später eingesteckt wird, beim nächsten Aufruf der Weboberfläche. Der Decoder auf dem ESP32 (TJpgDec) liest nur Baseline-JPEGs; progressive JPEGs lehnt das Hochladen ab, auf der Karte liegende zeigt die Seite mit einem Hinweis. Große Fotos direkt auf der Karte gehen auch, das Entpacken dauert dann aber bis zu zwei Sekunden. Versteckte Dateien des Mac (`._001.jpg`) werden übersprungen.
- **Tic-Tac-Toe-Musik:** Wird wie der Warnton auf dem Board berechnet. Die Melodien werden vorab komplett in den PSRAM gerechnet (`tunes.h`) und dann wie die Stimme abgespielt, so geht dem Lautsprecher nie der Nachschub aus. Der Sieg ist ein heller Glockenlauf (C-E-G-C, fast reiner Sinus, klingt aus wie angeschlagen), die Niederlage eine Posaune mit Grundton und vier Obertönen. Bei der Posaune wird der Klang in jedem Ton geöffnet und geschlossen („wah“), die Töne sacken leicht ab und der letzte wackelt mit 6 Hz.
- **Warnton:** wird auf dem Board berechnet (Sinus mit zwei Obertönen, weiche Tonübergänge), kein Sprachdienst nötig. Die Sirene ebenso: ein weich übersteuerter Sinus (klingt wie ein Sirenenlautsprecher), dessen Tonhöhe beim „Wail“ in 2,5 Sekunden zwischen 600 und 1350 Hz auf- und abschwillt und beim „Yelp“ alle 0,3 Sekunden.
- **Sprechtempo:** Die Google-Stimme lässt sich auf 115, 130 oder 145 % beschleunigen (Standard 115 %), ohne dass sie höher klingt. JADE Touch rafft sie mit WSOLA: Rahmen von 512 Samples werden im Abstand von Tempo × 256 gelesen und mit Hann-Fenster im Abstand von 256 überlagert, jeder Rahmen an der Stelle, die per Kreuzkorrelation am besten an den vorigen anschließt. Für den optionalen Sprachdienst gilt das Tempo nicht.
- **Hochformat:** Alle Seiten haben ein eigenes Layout für 240 × 320 Pixel. Wo die Breite nicht reicht, rutschen Werte in eine zweite Zeile (Abfahrtszeiten, Abholtermine, Tiefsttemperaturen, Sekunden der Uhr), Diagramme gehen über die ganze Breite. Der Touch-Controller meldet in den Koordinaten des Panels; JADE Touch rechnet sie passend zur Drehung um.
- **Speicherpflege:** Jeder HTTPS-Abruf belegt kurz etwa 45 KB, danach ist der Speicher wieder frei. Damit sich der Speicher über Tage nicht so zersplittert, dass keine verschlüsselte Verbindung mehr passt, prüft JADE Touch jede Minute den größten freien Block. Liegt er 10 Minuten lang unter 40 KB (oder der freie Speicher unter 60 KB), startet es neu, aber nie während einer Ansage oder einer frischen Meldung. Vorbeugend startet es nach 3 Tagen Laufzeit um 4 Uhr morgens neu. `/api/state` zeigt unter `sys` die Werte `heap`, `heapMin`, `heapBlock`, `heapBlockMin`, `psram` und `reset` (Grund des letzten Neustarts).
- **Mikrofon:** Derselbe I²S-Bus liest parallel den ADC des ES8311 (eigener Empfangskanal, eigene Aufgabe). Pro Block von 1024 Samples wird der Effektivwert ohne Gleichanteil berechnet und in dB umgerechnet. Während einer Ansage und 1,5 Sekunden danach wird der Pegel ignoriert.

## Lizenz

[MIT](LICENSE). Ausnahmen: `es8311.cpp`, `es8311.h` und `es8311_reg.h` stehen unter Apache-2.0 (Espressif Systems). Das Gehäuse im Ordner `gehaeuse/` steht unter [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/), nach der [Vorlage von KS](https://makerworld.com/de/models/3625163-housing-for-freenove-2-8-esp32-display#profileId-4156258).
