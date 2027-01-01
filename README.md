# JADE Touch – JADE mit Farbdisplay, Touch und Sprachausgabe

JADE Touch ist ein Infodisplay mit 2,8-Zoll-Farbdisplay, Touchscreen, Lautsprecher und Mikrofon auf Basis des **Freenove ESP32-S3 Display (FNK0104B)**. Es zeigt im Wechsel Uhrzeit, DSL-Geschwindigkeit und Internetverbindung, Wetter, Regen, Luftqualität, Sonne, Abfahrten von Bus und Bahn (mit „Losgehen in 3 Min.“), die Müllabfuhr, Nachrichten, Aktien und ETFs, einen Witz und ein Zitat des Tages, wer heute Geburtstag hat, mit Foto, und was heute vor 25, 50 und 100 Jahren geschah. Gegen JADE Touch kann man Tic-Tac-Toe spielen. Man blättert per Wischen, lässt sich jede Seite vorlesen, bei einer Eilmeldung der tagesschau ertönt ein Warnton und bei einer amtlichen Warnung für deine Region (NINA) eine Sirene. Eingestellt wird alles über eine Weboberfläche im Stil der iOS-Einstellungen.

> **Die kleine Schwester:** JADE Touch ist aus **[JADE](https://github.com/AndiCologne/JADE)** entstanden, dem Infodisplay für einen ESP8266 mit 0,96-Zoll-OLED. Seiten, Datenquellen und Weboberfläche sind weitgehend gleich, Hardware, Sketch, Bibliotheken und Installation aber verschieden.

![Alle Seiten von JADE Touch: Uhr digital und analog, Wetter, Regen, Sonne, DSL, Internet, Abfahrten, Müllabfuhr, Nachrichten, Eilmeldung, NINA-Warnung, Aktien, ETFs, Witz, Zitat, Geburtstag, Tic-Tac-Toe, Bilderrahmen und QR-Code](docs/bilder/touch-uebersicht.png)

<sub>Abfahrten mit Beispiel-Haltestellen, Eilmeldung und Warnung sind Probemeldungen. Foto auf der Seite „Geburtstag“: Steffen Prößdorf, [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0), via Wikimedia Commons. Das Bild im Bilderrahmen und die Vorschaubilder der Weboberfläche sind gezeichnete Musterbilder.</sub>

## Was JADE Touch anzeigt

| Seite | Inhalt | Quelle |
|---|---|---|
| **Uhrzeit und Datum** | Große Uhr mit Sekunden, Wochentag, Datum, Kalenderwoche; wahlweise analog im Stil einer Bahnhofsuhr mit rotem Sekundenzeiger, darunter Wochentag und Datum. Antippen wechselt zwischen digital und analog | Zeitserver (NTP) |
| **DSL-Leitung** | Synchronisierte Leitungsgeschwindigkeit im Down- und Upload | FRITZ!Box (UPnP, ohne Passwort) |
| **Internet** | Latenz in Millisekunden mit Verlauf der letzten 15 Minuten, letzter Ausfall, Dauer der aktuellen Verbindung | FRITZ!Box (UPnP) und eigene Messung |
| **Wetter (Übersicht)** | Alles zum Wetter auf einer Seite mit blauem Verlauf: Temperatur, Symbol, Beschreibung, gefühlte Temperatur, Wind, Tageshöchst- und Tiefstwert, Regenwahrscheinlichkeit und die nächsten vier Tage als Kacheln | [Open-Meteo](https://open-meteo.com) |
| **Luftqualität** | Europäischer Luftqualitätsindex als Zahl mit Farbampel und Bewertung (gut, mittel, mäßig, schlecht, sehr schlecht, extrem schlecht), darunter Feinstaub PM2,5 und PM10, Stickstoffdioxid und Ozon in µg/m³; alle 30 Minuten neu. Auf Wunsch leuchtet die LED auf der Rückseite in der Farbe der Ampel | [Open-Meteo](https://open-meteo.com/en/docs/air-quality-api) (CAMS Europa) |
| **Regen** | „Regen erwartet in 5:11 Std.“ oder, wenn es schon regnet, wann er aufhört | Open-Meteo, 15-Minuten-Raster für 24 Stunden |
| **Sonne** | Sonnenauf- und -untergang am Wetter-Standort, Tagbogen mit dem aktuellen Sonnenstand, verbleibende Helligkeit; nach Sonnenuntergang die Zeiten für morgen | Eigene Berechnung, ohne Internet |
| **Abfahrten** | Bis zu drei Linien an deinen Haltestellen, jeweils in einer Richtung: nächste und übernächste Abfahrt als Uhrzeit, mit Verspätung, ausgefallene Fahrten werden ausgelassen. Mit Fußweg und Puffer nur Abfahrten, die du noch schaffst, wenn du jetzt losgehst, und oben „Losgehen in 3 Min.“ für die nächste davon | [Transitous](https://transitous.org) (offene Fahrplandaten mit Echtzeit) |
| **Müllabfuhr** | Nächster Termin für Restmüll, Gelbe Tonne und Altpapier; „Morgen“ und „Heute“ werden hervorgehoben | Abfallkalender der [AWB Köln](https://www.awbkoeln.de) (nur Köln) |
| **Nachricht 1–3** | Die drei Top-Meldungen aus dem Ausland, jede auf einer eigenen Seite; Antippen zeigt den Anreißertext | [tagesschau.de](https://www.tagesschau.de/ausland), RSS |
| **Aktien** | Drei Aktien auf einer Seite (voreingestellt NVIDIA, Apple, Microsoft an Xetra in Euro): Kurs, Veränderung zum Vortag, Tagesverlauf; in der Weboberfläche änderbar | Yahoo Finance |
| **ETFs** | Drei ETFs auf einer Seite (voreingestellt MSCI World, FTSE All-World, S&P 500), wie Aktien | Yahoo Finance |
| **Witz des Tages** | Jeden Tag ein anderer Witz, die Pointe hervorgehoben; über 90 Witze, keiner kommt doppelt, bevor alle dran waren | Im Sketch, ohne Internet |
| **Zitat des Tages** | Jeden Tag ein anderes Zitat mit Quelle, über 100 Zitate, nur gut belegte (keine Internet-Zitate, die der angebliche Urheber nie gesagt hat) | Im Sketch, ohne Internet |
| **Geburtstag** | Bekannte Menschen, die heute Geburtstag haben, mit Foto, Alter und Kurzbeschreibung; bis zu fünf pro Tag, bei jedem Erscheinen der Seite der nächste, Antippen blättert weiter | Liste im Sketch aus [Wikipedia](https://de.wikipedia.org) und [Wikidata](https://www.wikidata.org), Fotos von [Wikimedia Commons](https://commons.wikimedia.org) |
| **Heute vor 25 / 50 / 100 Jahren** | Je ein Ereignis, das heute vor 25, 50 und 100 Jahren geschah, nacheinander. Nur Ereignisse aus genau diesem Jahr; gibt es keins, entfällt der Zeitraum, an Tagen ganz ohne Treffer die ganze Seite. Lange Texte laufen auf der nächsten Seite weiter („...“ am Ende, oben „1/2“), Antippen oder Wischen blättert weiter | „Was geschah am …“ der [deutschen Wikipedia](https://de.wikipedia.org) (Wikimedia-Feed „On this day“), einmal am Tag, auf der Speicherkarte zwischengespeichert; ohne Internet aus einer Datei auf der Karte |
| **Tic-Tac-Toe** | „Zum Spielen berühren“: du (X) gegen JADE (O). Gewinnst du, gibt es einen Glockenlauf, verlierst du, eine traurige Posaune, dazu einen frechen Spruch | – |
| **Bilderrahmen** | Eigene Fotos von der microSD-Karte (Ordner `Photos`) in zufälliger Reihenfolge, jedes einmal, dann beginnt eine neue Runde; Antippen blättert weiter. Hochladen direkt vom Handy über die Weboberfläche | microSD-Karte |
| **QR-Code** | Code zum Abscannen, öffnet die Weboberfläche auf dem Handy | – |
| **Eilmeldung** | Erscheint nur, wenn die tagesschau eine Eilmeldung herausgibt, mit Warnton | [tagesschau.de](https://www.tagesschau.de), API |
| **Warnung (NINA)** | Erscheint nur, wenn für deinen Kreis eine amtliche Warnung vorliegt (Katastrophenschutz, Polizei, Hochwasser, auf Wunsch Unwetter), mit Sirene wie bei der US-Polizei | [NINA](https://warnung.bund.de) des Bundesamts für Bevölkerungsschutz |

Jede Seite lässt sich in der Weboberfläche ein- und ausschalten, hat eine eigene Anzeigedauer, und die Reihenfolge ist frei wählbar.

Seit Version 1.5 haben alle Seiten den blauen Farbverlauf der Wetter-Übersicht. Nur der Bilderrahmen zeigt Fotos weiter auf Schwarz, und der QR-Code bleibt auf Weiß, damit er sich gut scannen lässt.

Die **Wetter-Übersicht** (seit Version 1.4) zeigt das ganze Wetter auf einer Seite. Die früheren Seiten „Wetter aktuell“ und „3-Tage-Vorhersage“ gibt es seit Version 1.6 nicht mehr.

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
- **Uhr:** Antippen wechselt zwischen digitaler Uhr und Bahnhofsuhr. Die Wahl bleibt auch nach einem Neustart erhalten (wie die Einstellung „Uhr“ in der Weboberfläche).
- **Heute vor 25 / 50 / 100 Jahren:** Die drei Zeiträume erscheinen nacheinander, jeder mit blauer Marke („HEUTE VOR 25 JAHREN“) und dem Jahr rechts oben. Zeiträume ohne Ereignis im genauen Jahr werden übersprungen; gibt es heute keins für 25, 50 oder 100 Jahre, erscheint die Seite nicht. Passt ein Text nicht auf einen Bildschirm, geht er auf der nächsten Seite weiter: Der erste Teil endet mit „...“, oben steht „1/2“, und der zweite Teil schiebt sich wie eine neue Seite herein. Jeder Zeitraum bleibt mindestens die eingestellte Anzeigedauer stehen, lange Texte so lange, wie man zum Lesen braucht. Antippen oder Wischen springt zum nächsten Teil oder Zeitraum.
- **Abfahrten:** Ist ein Fußweg eingestellt, steht oben „Losgehen in 3 Min. · 13 um 14:05“ für die nächste Bahn, die du noch erreichst (Abfahrt minus Fußweg minus Puffer). Ab einer Minute wird der Hinweis orange („Jetzt losgehen!“). Die Liste zeigt nur Abfahrten, die du noch erreichst, wenn du jetzt losgehst (jetzt + Fußweg + Puffer); frühere Bahnen fallen weg.
- **LED in Ampelfarbe:** Ist der Schalter unter „Luftqualität“ an, leuchtet die LED auf der Rückseite schwach in der Farbe des Luftqualitätsindex, solange das Display an ist. Nachts bleibt sie aus; Vorlesen, Warnton und Sirene haben Vorrang.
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
- **Abfahrten** wie bei JADE, dazu **Fußweg zur Haltestelle** (0–30 Min., voreingestellt 5), **Puffer** (0–10 Min., voreingestellt 1); angezeigt werden nur noch erreichbare Abfahrten
- **Müllabfuhr, Wetter-Standort** wie bei JADE
- **Luftqualität:** eigener Ort mit Name, Breiten- und Längengrad (voreingestellt Köln, 50,94 / 6,96), „Wetter-Standort übernehmen“, LED in Ampelfarbe
- **Netzwerk:** FRITZ!Box, WLAN, Signal, Laufzeit, Firmware
- **JADE neu starten** und **WLAN neu einrichten**

Die Bilder zeigen Beispieldaten.

## Hardware

- **Freenove ESP32-S3 Display FNK0104B** (2,8", 240 × 320, kapazitiver Touch). ESP32-S3 mit 16 MB Flash und 8 MB PSRAM, Audio-Codec ES8311 mit Verstärker, Lautsprecher am PH1.25-Anschluss.
- USB-C-Kabel und Netzteil
- Für die Sprachausgabe ist nichts weiter nötig, JADE Touch spricht mit der [Stimme von Google Translate](#die-stimme). Optional liefert ein Rechner im Heimnetz mit dem [JADE-Sprachdienst](https://github.com/AndiCologne/JADE-Touch/wiki/Sprachdienst) natürlicher klingende Stimmen.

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

Wie man die Firmware baut und aufspielt (Arduino CLI, Bibliotheken, Hochladen per USB und Updates per WLAN), steht im Wiki: **[Installation](https://github.com/AndiCologne/JADE-Touch/wiki/Installation)**.

## Speicherkarte für „Heute vor …“

Die Seite „Heute vor 25 / 50 / 100 Jahren“ braucht keine Karte, nutzt sie aber, wenn eine steckt (FAT32):

- `/history/MM-DD.json`: Die Ereignisse des Tages von Wikipedia, legt JADE Touch selbst an. So wird jeder Tag nur einmal geladen, auch über Neustarts hinweg.
- `/history/fallback.txt` (optional): Ereignisse für alle 366 Tage, eine Zeile pro Ereignis im Format `MM-DD|Jahr|Text`, nach Datum sortiert. Die Datei nimmt JADE Touch, wenn Wikipedia nicht erreichbar ist und für den Tag noch nichts auf der Karte liegt. Erzeugen mit `python3 tools/build_history.py` (Python 3 ohne Zusatzpakete, holt dieselben Daten von Wikipedia, etwa 4,5 MB, landet in `history/fallback.txt`), dann über WLAN hochladen: `curl -F f=@history/fallback.txt http://jade-touch.local/api/history` (dauert etwa eine halbe Minute, eine alte Datei wird ersetzt). Oder die Karte in den Computer stecken und die Datei in den Ordner `history` kopieren.

## Erste Einrichtung

1. Beim ersten Start zeigt das Display **„WLAN einrichten“** mit einem QR-Code. Scanne ihn mit dem iPhone, oder verbinde dich von Hand mit dem WLAN **„JADE-Touch-Setup“**.
2. Die Einrichtungsseite öffnet sich meist von selbst, sonst im Browser `192.168.4.1` aufrufen. Dort WLAN wählen und Passwort eingeben.
3. Danach ist die Weboberfläche unter **http://jade-touch.local** erreichbar. Alle Einstellungen funktionieren wie bei [JADE](https://github.com/AndiCologne/JADE#erste-einrichtung): Abfahrten, Müllabfuhr, Wetter-Standort, FRITZ!Box, Nachtmodus, Reihenfolge der Seiten.
4. Im Abschnitt **Vorlesen** mit „Probehören“ die Stimme testen. Wer den optionalen Sprachdienst betreibt, trägt seine Adresse ein, wie im Wiki unter [Sprachdienst](https://github.com/AndiCologne/JADE-Touch/wiki/Sprachdienst) beschrieben.

## Die Stimme

JADE Touch liest mit der Sprachausgabe von Google Translate vor. Die braucht weder Konto noch Schlüssel und kein weiteres Gerät, nur Internet. Zu Google geht nur der vorgelesene Text. Die Schnittstelle ist inoffiziell und könnte sich ändern: Dann meldet das Display „Keine Stimme erreichbar“.

Technisch: Google liefert MP3 (24 kHz, mono) für höchstens etwa 200 Zeichen pro Abruf. JADE Touch teilt den Text an Satzzeichen in Stücke, eine zweite Aufgabe lädt sie, während die ersten schon laufen. Den MP3-Decoder (libhelix) bringt der ESP32-Core mit, die Abtastrate wird linear auf 44,1 kHz umgerechnet.

## Mehr im Wiki

- **[Der JADE-Sprachdienst](https://github.com/AndiCologne/JADE-Touch/wiki/Sprachdienst) (optional, für Bastler):** andere Stimmen über einen eigenen Rechner im Heimnetz; für den normalen Betrieb nicht nötig
- **[Schnittstellen](https://github.com/AndiCologne/JADE-Touch/wiki/Schnittstellen):** HTTP-Schnittstellen, z. B. für Screenshots, Vorlesen oder Automationen
- **[Technische Details](https://github.com/AndiCologne/JADE-Touch/wiki/Technische-Details):** wie JADE Touch unter der Haube funktioniert
- **[Projektstruktur](https://github.com/AndiCologne/JADE-Touch/wiki/Projektstruktur):** welche Datei wofür da ist

## Lizenz

[MIT](LICENSE). Ausnahmen: `es8311.cpp`, `es8311.h` und `es8311_reg.h` stehen unter Apache-2.0 (Espressif Systems). Das Gehäuse im Ordner `gehaeuse/` steht unter [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/), nach der [Vorlage von KS](https://makerworld.com/de/models/3625163-housing-for-freenove-2-8-esp32-display#profileId-4156258).
